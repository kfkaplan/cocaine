#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"

#include <CoreGraphics/CoreGraphics.h>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>
#include <string>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace {
void put16(uint8_t* b, size_t p, uint16_t v) { b[p] = v >> 8; b[p + 1] = v; }
void put32(uint8_t* b, size_t p, uint32_t v) { put16(b, p, v >> 16); put16(b, p + 2, v); }
}

int main(int argc, char** argv) {
  assert(argc == 2);
  std::array<uint8_t, 104> p{};
  put16(p.data(), 0, 1); put32(p.data(), 2, 28); put32(p.data(), 6, 78);
  put16(p.data(), 32, 0x8002); put16(p.data(), 38, 1); put16(p.data(), 40, 4);
  put16(p.data(), 60, 4); put16(p.data(), 62, 1); put16(p.data(), 64, 4);
  put32(p.data(), 70, 80); p[78] = 0x01; p[79] = 0x7f;
  put16(p.data(), 86, 1);
  put16(p.data(), 88, 0); put16(p.data(), 90, 0xffff);
  put16(p.data(), 96, 15); put16(p.data(), 102, 0xffff);
  std::vector<uint8_t> fork(414);
  put32(fork.data(), 0, 256); put32(fork.data(), 4, 364);
  put32(fork.data(), 8, 108); put32(fork.data(), 12, 50);
  put32(fork.data(), 256, p.size());
  std::memcpy(fork.data() + 260, p.data(), p.size());
  put16(fork.data(), 364 + 24, 28); put16(fork.data(), 364 + 26, 50);
  put16(fork.data(), 364 + 28, 0);
  std::memcpy(fork.data() + 364 + 30, "ppat", 4);
  put16(fork.data(), 364 + 34, 0); put16(fork.data(), 364 + 36, 10);
  put16(fork.data(), 364 + 38, 128); put16(fork.data(), 364 + 40, 0xffff);
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  assert(library);
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using Unload = void (*)(InterfaceLib::Globals*);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto get = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetPixPat"));
  auto dispose = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposePixPat"));
  auto fill = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FillCRect"));
  auto pen = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PenPixPat"));
  auto paint = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PaintRect"));
  auto frame = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FrameRect"));
  auto back = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_BackPixPat"));
  auto erase = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_EraseRect"));
  auto resError = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ResError"));
  assert(load && unload && get && dispose && fill && pen && paint && frame &&
      back && erase && resError);
  GuestMemory memory;
  std::string error;
  assert(memory.init(true, error));
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  char path[] = "classix-pixpat-fixture-XXXXXX";
  const int fd = mkstemp(path);
  if (fd < 0) {
    std::perror("cannot create PixPat resource fixture");
    return 1;
  }
  struct Remove {
    const char* path;
    ~Remove() { if (path) unlink(path); }
  } remove{path};
  if (fsetxattr(fd, "com.apple.ResourceFork", fork.data(), fork.size(), 0, 0) != 0) {
    std::perror("cannot write PixPat resource fixture");
    close(fd);
    return 1;
  }
  if (close(fd) != 0) {
    std::perror("cannot close PixPat resource fixture");
    return 1;
  }
  managers.ResourceManager().LoadFileResources(path);
  if (unlink(path) != 0) {
    std::perror("cannot remove PixPat resource fixture");
    return 1;
  }
  remove.path = nullptr;
  auto* globals = load(&allocator, &managers);
  PPCVM::MachineState state{};
  state.r3 = 129; get(globals, &state); assert(state.r3 == 0);
  resError(globals, &state); assert(int16_t(state.r3) == -192);
  state.r3 = 128; get(globals, &state);
  const uint32_t handle = state.r3;
  assert(handle);
  const uint32_t patAddress = allocator.ToPointer<Common::UInt32>(handle)->Get();
  auto* pat = allocator.ToPointer<uint8_t>(patAddress);
  const uint32_t mapHandle = reinterpret_cast<Common::UInt32*>(pat + 2)->Get();
  const uint32_t dataHandle = reinterpret_cast<Common::UInt32*>(pat + 6)->Get();
  assert(mapHandle && dataHandle && mapHandle != 28 && dataHandle != 78);
  auto* map = allocator.ToPointer<InterfaceLib::PixMap>(
      allocator.ToPointer<Common::UInt32>(mapHandle)->Get());
  const uint32_t tableHandle = map->pmTable.Get();
  assert(tableHandle && tableHandle != 80);

  InterfaceLib::Rect bounds{};
  bounds.right = 8; bounds.bottom = 8;
  auto& port = globals->grafPorts.AllocateColorGrafPort(bounds);
  globals->grafPorts.SetCurrentPort(port);
  auto* rect = static_cast<Common::Allocator&>(allocator).Allocate<InterfaceLib::Rect>("PixPat test rectangle");
  *rect = bounds;
  const uint32_t rectAddress = allocator.ToIntPtr(rect);
  CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
  auto check = [&] {
    CGContextFlush(context);
    auto* data = static_cast<const uint8_t*>(CGBitmapContextGetData(context));
    const size_t stride = CGBitmapContextGetBytesPerRow(context);
    const uint8_t* a = data + stride * 7;
    const uint8_t* b = a + 4;
    const uint8_t* c = a + 8;
    const uint8_t* d = a + 12;
    assert(a[1] == 255 && a[2] == 0 && a[3] == 0);
    assert(b[1] == 255 && b[2] == 255 && b[3] == 255);
    assert(c[1] == 137 && c[2] == 137 && c[3] == 137);
    assert(d[1] == 0 && d[2] == 0 && d[3] == 255);
  };
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 8, 8)});
  state.r3 = rectAddress; state.r4 = handle; fill(globals, &state);
  globals->grafPorts.EndUpdate(port); check();
  state.r3 = handle; pen(globals, &state);
  bool rejected = false;
  try { state.r3 = rectAddress; frame(globals, &state); }
  catch (const std::invalid_argument&) { rejected = true; }
  assert(rejected);
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 8, 8)});
  state.r3 = rectAddress; paint(globals, &state);
  globals->grafPorts.EndUpdate(port); check();
  state.r3 = handle; back(globals, &state);
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 8, 8)});
  state.r3 = rectAddress; erase(globals, &state);
  globals->grafPorts.EndUpdate(port); check();
  auto* table = allocator.ToPointer<uint8_t>(
      allocator.ToPointer<Common::UInt32>(tableHandle)->Get());
  auto* pixels = allocator.ToPointer<uint8_t>(
      allocator.ToPointer<Common::UInt32>(dataHandle)->Get());
  const auto savedFg = port.color.rgbFgColor;
  const auto savedBg = port.color.rgbBgColor;
  port.color.rgbFgColor.red = 0x0100;
  port.color.rgbBgColor.red = 0;
  port.color.rgbBgColor.green = 0;
  port.color.rgbBgColor.blue = 0;
  pixels[0] = 0x08;
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 8, 8)});
  state.r3 = rectAddress; state.r4 = handle; fill(globals, &state);
  globals->grafPorts.EndUpdate(port);
  CGContextFlush(context);
  const auto* interpolated = static_cast<const uint8_t*>(CGBitmapContextGetData(context)) +
      CGBitmapContextGetBytesPerRow(context) * 7;
  assert(interpolated[5] == 0);

  auto rejectsFill = [&] {
    bool rejected = false;
    globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 8, 8)});
    try { state.r3 = rectAddress; state.r4 = handle; fill(globals, &state); }
    catch (const std::invalid_argument&) { rejected = true; }
    globals->grafPorts.EndUpdate(port);
    return rejected;
  };
  put16(table, 6, 0);
  map->pixelSize = 1; map->cmpSize = 1; pixels[0] = 0xf0;
  assert(rejectsFill());
  map->pixelSize = 2; map->cmpSize = 2; pixels[0] = 0x80;
  port.color.rgbBgColor.red = 0x00ff;
  assert(rejectsFill());
  put16(table, 6, 1);
  map->pixelSize = 4; map->cmpSize = 4;
  pixels[0] = 0x01;
  port.color.rgbFgColor = savedFg;
  port.color.rgbBgColor = savedBg;
  put16(table, 4, 0x8000);
  put16(table, 8, 5);
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 8, 8)});
  state.r3 = rectAddress; state.r4 = handle; fill(globals, &state);
  globals->grafPorts.EndUpdate(port);
  CGContextFlush(context);
  const auto* deviceColors = static_cast<const uint8_t*>(CGBitmapContextGetData(context)) +
      CGBitmapContextGetBytesPerRow(context) * 7;
  assert(deviceColors[1] == 255 && deviceColors[3] == 0);
  assert(deviceColors[5] == 0 && deviceColors[7] == 255);
  state.r3 = handle; dispose(globals, &state);
  assert(!allocator.GetDetails(handle) && !allocator.GetDetails(mapHandle) &&
      !allocator.GetDetails(dataHandle) && !allocator.GetDetails(tableHandle));
  assert(!globals->pixPatPens.count(allocator.ToIntPtr(&port)) &&
      !globals->pixPatBackgrounds.count(allocator.ToIntPtr(&port)));
  state.r3 = 128; get(globals, &state); assert(state.r3);
  const uint32_t secondPat = allocator.ToPointer<Common::UInt32>(state.r3)->Get();
  const uint32_t secondMap = allocator.ToPointer<Common::UInt32>(secondPat + 2)->Get();
  const uint32_t secondTable = allocator.ToPointer<InterfaceLib::PixMap>(
      allocator.ToPointer<Common::UInt32>(secondMap)->Get())->pmTable.Get();
  const auto* secondColors = allocator.ToPointer<uint8_t>(
      allocator.ToPointer<Common::UInt32>(secondTable)->Get());
  assert(secondColors[4] == 0 && secondColors[8] == 0 && secondColors[9] == 0);
  dispose(globals, &state);
  globals->grafPorts.SetScreenPort(port);
  globals->grafPorts.DestroyGrafPort(port);
  allocator.Deallocate(&port);
  allocator.Deallocate(rect);
  unload(globals);
  dlclose(library);
}
