#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"

#include <CoreGraphics/CoreGraphics.h>
#include <array>
#include <cassert>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdexcept>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace {
void put16(uint8_t* b, size_t p, uint16_t v) { b[p] = v >> 8; b[p + 1] = v; }
void put32(uint8_t* b, size_t p, uint32_t v) { put16(b, p, v >> 16); put16(b, p + 2, v); }
}

int main(int argc, char** argv) {
  assert(argc == 2);
  std::array<uint8_t, 118> icon{};
  put16(icon.data(), 4, 0x8002);
  put16(icon.data(), 10, 2); put16(icon.data(), 12, 2);
  put16(icon.data(), 32, 8); put16(icon.data(), 34, 1); put16(icon.data(), 36, 8);
  put16(icon.data(), 54, 2); put16(icon.data(), 60, 2); put16(icon.data(), 62, 2);
  put16(icon.data(), 68, 2); put16(icon.data(), 74, 2); put16(icon.data(), 76, 2);
  icon[82] = 0x80; icon[84] = 0x40;
  icon[86] = 0x80; icon[88] = 0x40;
  put16(icon.data(), 96, 1);
  put16(icon.data(), 98, 0); put16(icon.data(), 100, 0xffff);
  put16(icon.data(), 106, 1); put16(icon.data(), 112, 0xffff);
  icon[114] = 0; icon[115] = 1; icon[116] = 0; icon[117] = 1;
  std::vector<uint8_t> fork(454);
  put32(fork.data(), 0, 256); put32(fork.data(), 4, 392);
  put32(fork.data(), 8, 136); put32(fork.data(), 12, 62);
  put32(fork.data(), 256, icon.size());
  std::memcpy(fork.data() + 260, icon.data(), icon.size());
  put32(fork.data(), 378, 10);
  put16(fork.data(), 392 + 24, 28); put16(fork.data(), 392 + 26, 62);
  put16(fork.data(), 392 + 28, 0);
  std::memcpy(fork.data() + 392 + 30, "cicn", 4);
  put16(fork.data(), 392 + 34, 1); put16(fork.data(), 392 + 36, 10);
  put16(fork.data(), 392 + 38, 128); put16(fork.data(), 392 + 40, 0xffff);
  put16(fork.data(), 392 + 50, 129); put16(fork.data(), 392 + 52, 0xffff);
  put32(fork.data(), 392 + 54, 122);
  const std::string fixture = "classix-cicon-fixture-" + std::to_string(getpid());
  const char* path = fixture.c_str();
  const int fd = open(path, O_CREAT | O_EXCL | O_RDWR, 0600);
  assert(fd >= 0);
  assert(fsetxattr(fd, "com.apple.ResourceFork", fork.data(), fork.size(), 0, 0) == 0);
  close(fd);
  struct Remove { const char* path; ~Remove() { unlink(path); } } remove{path};
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  assert(library);
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using Unload = void (*)(InterfaceLib::Globals*);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto get = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetCIcon"));
  auto dispose = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeCIcon"));
  auto plot = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PlotCIcon"));
  auto plotHandle = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PlotCIconHandle"));
  auto resError = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ResError"));
  assert(load && unload && get && dispose && plot && plotHandle && resError);
  GuestMemory memory;
  std::string error;
  assert(memory.init(true, error));
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  managers.ResourceManager().LoadFileResources(path);
  auto* globals = load(&allocator, &managers);
  PPCVM::MachineState state{};
  state.r3 = 130; get(globals, &state); assert(!state.r3);
  resError(globals, &state); assert(int16_t(state.r3) == -192);
  bool malformed = false;
  try { state.r3 = 129; get(globals, &state); }
  catch (const std::invalid_argument&) { malformed = true; }
  assert(malformed);
  state.r3 = 128; get(globals, &state);
  const uint32_t first = state.r3;
  assert(first);
  const uint32_t record = allocator.ToPointer<Common::UInt32>(first)->Get();
  auto* map = allocator.ToPointer<InterfaceLib::PixMap>(record);
  const uint32_t table = map->pmTable.Get();
  const uint32_t pixels = allocator.ToPointer<Common::UInt32>(record + 78)->Get();
  assert(table && pixels && map->baseAddr.Get() == 0);
  state.r3 = 128; get(globals, &state);
  const uint32_t second = state.r3;
  assert(second && second != first);
  state.r3 = second; dispose(globals, &state);
  InterfaceLib::Rect bounds{};
  bounds.right = 4; bounds.bottom = 4;
  auto& port = globals->grafPorts.AllocateColorGrafPort(bounds);
  globals->grafPorts.SetCurrentPort(port);
  auto* rect = static_cast<Common::Allocator&>(allocator).Allocate<InterfaceLib::Rect>("CIcon rectangle");
  *rect = bounds;
  CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
  CGContextSetRGBFillColor(context, 0, 1, 0, 1);
  CGContextFillRect(context, CGRectMake(0, 0, 4, 4));
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 4, 4)});
  state.r3 = allocator.ToIntPtr(rect); state.r4 = first; plot(globals, &state);
  globals->grafPorts.EndUpdate(port);
  CGContextFlush(context);
  const auto* data = static_cast<const uint8_t*>(CGBitmapContextGetData(context));
  const size_t stride = CGBitmapContextGetBytesPerRow(context);
  auto check = [&](int x, int y, int r, int g, int b) {
    const uint8_t* p = data + stride * y + 4 * x;
    assert(p[1] == r && p[2] == g && p[3] == b);
  };
  check(0, 0, 255, 0, 0); check(3, 0, 0, 255, 0);
  check(0, 3, 0, 255, 0); check(3, 3, 0, 0, 255);
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 4, 4)});
  state.r3 = allocator.ToIntPtr(rect); state.r4 = 0; state.r5 = 0; state.r6 = first;
  plotHandle(globals, &state); assert(state.r3 == 0);
  globals->grafPorts.EndUpdate(port);
  bool rejected = false;
  try { state.r3 = allocator.ToIntPtr(rect); state.r4 = 1; state.r5 = 0; state.r6 = first; plotHandle(globals, &state); }
  catch (const std::invalid_argument&) { rejected = true; }
  assert(rejected);
  auto* tableBytes = allocator.ToPointer<uint8_t>(allocator.ToPointer<Common::UInt32>(table)->Get());
  put16(tableBytes, 10, 0); put16(tableBytes, 12, 0xffff);
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 4, 4)});
  state.r3 = allocator.ToIntPtr(rect); state.r4 = first; plot(globals, &state);
  globals->grafPorts.EndUpdate(port);
  check(0, 0, 0, 255, 0);
  auto& gray = globals->grafPorts.AllocateGrayGrafPort(bounds);
  globals->grafPorts.SetCurrentPort(gray);
  CGContextRef grayContext = globals->grafPorts.ContextOfGrafPort(gray);
  CGContextSetRGBFillColor(grayContext, 1, 0, 0, 1);
  CGContextFillRect(grayContext, CGRectMake(0, 0, 4, 4));
  globals->grafPorts.BeginUpdate(gray, {CGRectMake(0, 0, 4, 4)});
  state.r3 = allocator.ToIntPtr(rect); state.r4 = first; plot(globals, &state);
  globals->grafPorts.EndUpdate(gray);
  CGContextFlush(grayContext);
  const auto* grayData = static_cast<const uint8_t*>(CGBitmapContextGetData(grayContext));
  const size_t grayStride = CGBitmapContextGetBytesPerRow(grayContext);
  assert(grayData[1] == 0 && grayData[2] == 0 && grayData[3] == 0);
  assert(grayData[4 * 3 + 1] == 255 && grayData[4 * 3 + 2] == 0);
  const uint8_t* bottom = grayData + grayStride * 3 + 4 * 3;
  assert(bottom[1] == 0 && bottom[2] == 0 && bottom[3] == 0);
  globals->grafPorts.SetCurrentPort(port);
  globals->grafPorts.DestroyGrafPort(gray);
  allocator.Deallocate(&gray);
  state.r3 = first; dispose(globals, &state);
  assert(!allocator.GetDetails(first) && !allocator.GetDetails(table) && !allocator.GetDetails(pixels));
  globals->grafPorts.SetScreenPort(port);
  globals->grafPorts.DestroyGrafPort(port);
  allocator.Deallocate(&port);
  allocator.Deallocate(rect);
  unload(globals);
  dlclose(library);
}
