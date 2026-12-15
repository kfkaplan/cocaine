// Integrated mode's native windows (COCAINE_INTEGRATED=1): each time a guest
// program flushes one of its windows, the window's own backing store, the
// pixels Leopard's controls were just drawn into, is copied into a shared
// file the viewer shows in a native macOS window. Moves update the same
// file, so a native window follows the guest's own window drags at once. The
// window server's composed desktop is never read.

#include "kernel/hooks.h"
#include "kernel/process.h"
#include "viewer/integrate.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

namespace {
struct Surface {
  IntegratedSurfaceHeader* header = nullptr;
  size_t mapped = 0;
};
struct Frame {
  u32 frame = 0, title = 0, parent = 0;
};
std::mutex g_mu;
std::map<u32, Surface> g_surfaces;
std::map<u32, Frame> g_frames;  // as the program's toolkit last described each window
thread_local int t_depth = 0;

bool enabled() {
  const char* e = getenv("COCAINE_INTEGRATED");
  return e && !strcmp(e, "1");
}

float as_float(u32 word) {
  float value;
  memcpy(&value, &word, 4);
  return value;
}

void begin_write(IntegratedSurfaceHeader* h) {
  __atomic_store_n(&h->sequence, h->sequence + 1, __ATOMIC_RELAXED);
  __atomic_thread_fence(__ATOMIC_RELEASE);
}
void end_write(IntegratedSurfaceHeader* h) {
  __atomic_store_n(&h->sequence, h->sequence + 1, __ATOMIC_RELEASE);
}

void apply_frame(IntegratedSurfaceHeader* h, const Frame& f) {
  h->frame = f.frame;
  h->title_height = f.title;
  h->parent = f.parent;
  h->flags |= kIntegratedSurfaceFramed;
}

void retire(Surface& s) {
  if (!s.header) return;
  begin_write(s.header);
  s.header->flags |= kIntegratedSurfaceRetired;
  end_write(s.header);
  munmap(s.header, s.mapped);
  s = {};
}

// The window's file with room for `bytes` of pixels, made or remade.
IntegratedSurfaceHeader* surface_for(Process& p, u32 window, size_t bytes, bool big) {
  Surface& s = g_surfaces[window];
  if (s.header && s.header->capacity >= bytes) return s.header;
  const std::string path = integrated_surface_path(p.session_name(), window);
  if (path.empty()) return nullptr;
  const size_t capacity = (bytes + 0xFFFF) & ~(size_t)0xFFFF;
  const size_t length = sizeof(IntegratedSurfaceHeader) + capacity;
  const std::string temporary = path + ".tmp" + std::to_string(getpid());
  const int fd = open(temporary.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0) {
    log_warn("cannot create integrated window surface: %s", strerror(errno));
    return nullptr;
  }
  void* map = ftruncate(fd, (off_t)length) == 0
                  ? mmap(nullptr, length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)
                  : MAP_FAILED;
  close(fd);
  if (map == MAP_FAILED) {
    log_warn("cannot map integrated window surface: %s", strerror(errno));
    unlink(temporary.c_str());
    return nullptr;
  }
  auto* h = (IntegratedSurfaceHeader*)map;
  int32_t x = 0, y = 0;
  if (s.header) {
    x = s.header->x;
    y = s.header->y;
  }
  h->magic = kIntegratedSurfaceMagic;
  h->window = window;
  h->flags = big ? kIntegratedSurfaceBigEndian : 0;
  h->capacity = (uint32_t)capacity;
  h->owner = (uint32_t)getpid();
  h->x = x;
  h->y = y;
  if (const auto f = g_frames.find(window); f != g_frames.end()) apply_frame(h, f->second);
  if (rename(temporary.c_str(), path.c_str()) != 0) {
    log_warn("cannot publish integrated window surface: %s", strerror(errno));
    unlink(temporary.c_str());
    munmap(map, length);
    return nullptr;
  }
  retire(s);
  s.header = h;
  s.mapped = length;
  return h;
}

// Copies a window's backing store (bounds in guest display points, pixels
// at `base`, `stride` bytes a row) into its file. A window drawn straight to
// the display (`direct`) has no pixels of its own: only where it is goes.
void copy_backing(GuestCall& c, u32 window, float fx, float fy, float fw, float fh,
                  u32 base, u32 stride, bool direct = false) {
  const bool sane = window && std::isfinite(fx) && std::isfinite(fy) && fw >= 1 && fh >= 1 &&
                    fw <= 8192 && fh <= 8192;
  if (!sane) return;
  const u32 width = (u32)fw, height = (u32)fh;
  if (direct) {
    std::lock_guard<std::mutex> lk(g_mu);
    IntegratedSurfaceHeader* h = surface_for(c.process, window, 0, c.powerpc);
    if (!h) return;
    begin_write(h);
    h->flags |= kIntegratedSurfaceDirect;
    h->width = width;
    h->height = height;
    h->x = (int32_t)std::lround(fx);
    h->y = (int32_t)std::lround(fy);
    end_write(h);
    return;
  }
  if (!base || stride < width * 4 ||
      !c.mem.range_ok(base, (u64)stride * (height - 1) + width * 4)) {
    log_debug("integrated window %u: backing 0x%x row %u not shown", window, base, stride);
    return;
  }
  std::lock_guard<std::mutex> lk(g_mu);
  IntegratedSurfaceHeader* h = surface_for(c.process, window, (size_t)width * height * 4, c.powerpc);
  if (!h) return;
  begin_write(h);
  h->flags &= ~kIntegratedSurfaceDirect;
  h->width = width;
  h->height = height;
  h->x = (int32_t)std::lround(fx);
  h->y = (int32_t)std::lround(fy);
  u8* to = (u8*)(h + 1);
  const u8* from = c.mem.host(base);
  for (u32 y = 0; y < height; y++)
    memcpy(to + (size_t)y * width * 4, from + (size_t)y * stride, (size_t)width * 4);
  end_write(h);
}

// Copies the window's backing store into its file.
void publish(GuestCall& c, u32 connection, u32 window) {
  static u32 lock, unlock, scratch;
  if (!lock) {
    lock = c.symbol("CGSLockWindowBackingStore");
    unlock = c.symbol("CGSUnlockWindowBackingStore");
    scratch = c.scratch(48);
    if (!lock || !unlock || !scratch) {
      log_warn("integrated windows: cannot find CoreGraphics' backing store functions");
      lock = 0;
      return;
    }
  }
  const u32 rect = scratch, display = scratch + 16, depth = scratch + 20;
  const u32 address = scratch + 24, row = scratch + 32;
  for (u32 at = scratch; at < scratch + 40; at += 4) c.mem.w32(at, 0);
  if (c.call(lock, {connection, window, rect, display, depth, address, row})) return;
  copy_backing(c, window, as_float(c.mem.r32(rect)), as_float(c.mem.r32(rect + 4)),
               as_float(c.mem.r32(rect + 8)), as_float(c.mem.r32(rect + 12)),
               c.mem.r32(address), c.mem.r32(row));
  c.call(unlock, {connection, window});
}

// Publishes a CoreGraphics client window record's backing store. Its
// caller may hold the window's lock, so the backing store is read from the
// record rather than locked again: the window id at +0x18, its display at
// +0x34 (0 for a buffered window, else it draws straight to that display),
// its bounds at +0x58, row bytes at +0xa8 and the pixels' address at +0xb0,
// as CGSLockWindowBackingStore reads them.
void publish_record(GuestCall& c, u32 record) {
  if (!record || !c.mem.range_ok(record, 0xb8)) return;
  const u32 window = c.mem.r32(record + 0x18);
  const float fx = as_float(c.mem.r32(record + 0x58)), fy = as_float(c.mem.r32(record + 0x5c));
  const float fw = as_float(c.mem.r32(record + 0x60)), fh = as_float(c.mem.r32(record + 0x64));
  copy_backing(c, window, fx, fy, fw, fh, c.mem.r32(record + 0xb0), c.mem.r32(record + 0xa8),
               c.mem.r32(record + 0x34) != 0);
}

// CoreGraphics' own __CGSFlushWindowRegion(connection, window record,
// region), which CGSFlushWindow and CGSFlushWindowContentRegion end in.
void region_flushed(GuestCall& c) {
  u32 w[6];
  for (u32& v : w) v = c.i();
  const u32 r = c.call(c.original(), {w[0], w[1], w[2], w[3], w[4], w[5]});
  if (!r) publish_record(c, w[1]);
  c.ret(r);
}

// CGSDeviceSynchronize(device, ...), where a window context's
// CGContextFlush (Cocoa's flushWindow, OpenGL's frames) flushes; the
// device's window record is at +0x14 on both CPUs.
void device_synchronized(GuestCall& c) {
  u32 w[4];
  for (u32& v : w) v = c.i();
  const u32 r = c.call(c.original(), {w[0], w[1], w[2], w[3]});
  if (!r && w[0] && c.mem.range_ok(w[0], 0x18)) publish_record(c, c.mem.r32(w[0] + 0x14));
  c.ret(r);
}

void list_flushed(GuestCall& c) {
  const u32 connection = c.i(), count = c.i(), list = c.i();
  const u32 r = c.call(c.original(), {connection, count, list});
  if (!r && !t_depth && count <= 4096 && c.mem.range_ok(list, (u64)count * 4)) {
    t_depth++;
    for (u32 k = 0; k < count; k++) publish(c, connection, c.mem.r32(list + 4 * k));
    t_depth--;
  }
  c.ret(r);
}

// CGSMoveWindow(connection, window, const CGPoint*): the guest moved its
// window, by its own title bar drag or in code.
void moved(GuestCall& c) {
  const u32 connection = c.i(), window = c.i(), point = c.i();
  const u32 r = c.call(c.original(), {connection, window, point});
  if (!r && c.mem.range_ok(point, 8)) {
    const float x = as_float(c.mem.r32(point)), y = as_float(c.mem.r32(point + 4));
    std::lock_guard<std::mutex> lk(g_mu);
    const auto found = g_surfaces.find(window);
    if (found != g_surfaces.end() && found->second.header && std::isfinite(x) && std::isfinite(y)) {
      IntegratedSurfaceHeader* h = found->second.header;
      begin_write(h);
      h->x = (int32_t)std::lround(x);
      h->y = (int32_t)std::lround(y);
      end_write(h);
    }
  }
  c.ret(r);
}

// CGSReleaseWindow(connection, window): the window is gone.
void released(GuestCall& c) {
  const u32 connection = c.i(), window = c.i();
  const u32 r = c.call(c.original(), {connection, window});
  std::lock_guard<std::mutex> lk(g_mu);
  const auto found = g_surfaces.find(window);
  if (found != g_surfaces.end()) {
    const std::string path = integrated_surface_path(c.process.session_name(), window);
    if (!path.empty()) unlink(path.c_str());
    retire(found->second);
    g_surfaces.erase(found);
  }
  g_frames.erase(window);
  c.ret(r);
}

const HookSpec kSpecs[] = {
    {"_CGSFlushWindowRegion", region_flushed, true},
    {"CGSDeviceSynchronize", device_synchronized, true},
    {"CGSFlushWindowList", list_flushed, true},
    {"CGSMoveWindow", moved, true},
    // AppKit's way to move a window (and the ones grouped with it): a drag's
    // picture, as it follows the mouse, was otherwise known only from the
    // window list, a tenth of a second or more behind (iMovie HD's clips).
    {"CGSMoveWindowWithGroup", moved, true, true},
    {"CGSReleaseWindow", released, true},
};
const HookLibrary kLibraries[] = {
    {"/CoreGraphics.framework/Versions/A/CoreGraphics", "", kSpecs, 6, true},
};
}  // namespace

void integrated_window_placed(u32 window, s32 x, s32 y) {
  std::lock_guard<std::mutex> lk(g_mu);
  const auto found = g_surfaces.find(window);
  if (found == g_surfaces.end() || !found->second.header) return;
  IntegratedSurfaceHeader* h = found->second.header;
  if (h->x == x && h->y == y) return;
  begin_write(h);
  h->x = x;
  h->y = y;
  end_write(h);
}

void integrated_window_framed(u32 window, u32 frame, u32 title_height, u32 parent) {
  std::lock_guard<std::mutex> lk(g_mu);
  const Frame f{frame, title_height, parent};
  g_frames[window] = f;
  const auto found = g_surfaces.find(window);
  if (found == g_surfaces.end() || !found->second.header) return;
  IntegratedSurfaceHeader* h = found->second.header;
  begin_write(h);
  apply_frame(h, f);
  end_write(h);
}

const HookLibrary* window_hook_libraries(size_t& n) {
  n = enabled() ? 1 : 0;
  return kLibraries;
}
