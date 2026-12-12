#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"
#include "SymbolType.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <sys/xattr.h>
#include <unistd.h>

namespace {
using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
uint32_t mode(unsigned width, unsigned height) { return width << 16 | height; }
void put16(uint8_t* bytes, size_t offset, uint16_t value) {
  bytes[offset] = value >> 8;
  bytes[offset + 1] = value;
}
void put32(uint8_t* bytes, size_t offset, uint32_t value) {
  put16(bytes, offset, value >> 16);
  put16(bytes, offset + 2, value);
}
struct TemporaryFile {
  char path[40] = "/tmp/cocaine-display-XXXXXX";
  ~TemporaryFile() { unlink(path); }
};
}

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  const std::string executable(argv[1]);
  const size_t bundleEnd = executable.find("/Contents/MacOS/");
  if (bundleEnd == std::string::npos) return 2;
  const std::string bundlePath = executable.substr(0, bundleEnd);
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(
      nullptr, reinterpret_cast<const UInt8*>(bundlePath.data()), bundlePath.size(), true);
  CFBundleRef bundle = CFBundleCreate(nullptr, url);
  CFRelease(url);
  if (!bundle || !CFBundleLoadExecutable(bundle)) return 3;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) return 4;
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Unload = void (*)(InterfaceLib::Globals*);
  const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto symbol = [&](const char* name) {
    return reinterpret_cast<Call>(dlsym(library, (std::string("InterfaceLib_") + name).c_str()));
  };
  const auto initialize = symbol("__LibraryInit");
  const auto initGraf = symbol("InitGraf");
  const auto initWindows = symbol("InitWindows");
  const auto mainDevice = symbol("GetMainDevice");
  const auto openPort = symbol("OpenPort");
  const auto closePort = symbol("ClosePort");
  const auto openCPort = symbol("OpenCPort");
  const auto closeCPort = symbol("CloseCPort");
  const auto newCWindow = symbol("NewCWindow");
  const auto sizeWindow = symbol("SizeWindow");
  const auto disposeWindow = symbol("DisposeWindow");
  const auto getPixBaseAddr = symbol("GetPixBaseAddr");
  const auto checkMode = symbol("DMCheckDisplayMode");
  const auto setMode = symbol("DMSetDisplayMode");
  const auto newRoutine = symbol("NewRoutineDescriptor");
  const auto disposeRoutine = symbol("DisposeRoutineDescriptor");
  using DisplayLookup = SymbolType (*)(const char*, void**);
  const auto displayLookup =
      reinterpret_cast<DisplayLookup>(dlsym(library, "classix_display_library_lookup"));
  auto displaySymbol = [&](const char* name) {
    void* result = nullptr;
    return displayLookup && displayLookup(name, &result) == CodeSymbol
        ? reinterpret_cast<Call>(result) : nullptr;
  };
  const auto newList = displaySymbol("DMNewDisplayModeList");
  const auto indexedMode = displaySymbol("DMGetIndexedDisplayModeFromList");
  const auto getMode = displaySymbol("DMGetDisplayMode");
  const auto disposeList = displaySymbol("DMDisposeList");
  if (!load || !unload || !initialize || !initGraf || !initWindows || !mainDevice ||
      !openPort || !closePort || !openCPort || !closeCPort || !newCWindow || !sizeWindow ||
      !disposeWindow || !getPixBaseAddr || !checkMode || !setMode ||
      !newList || !indexedMode || !getMode || !disposeList || !newRoutine || !disposeRoutine)
    return 5;

  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
    return 6;
  }
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  TemporaryFile temporary;
  const int fd = mkstemp(temporary.path);
  if (fd < 0) return 6;
  uint8_t fork[326]{};
  put32(fork, 0, 256);
  put32(fork, 4, 264);
  put32(fork, 8, 8);
  put32(fork, 12, 62);
  put32(fork, 256, 4);
  std::memcpy(fork + 260, "MThd", 4);
  put16(fork, 264 + 24, 28);
  put16(fork, 264 + 26, 62);
  put16(fork, 264 + 28, 0);
  std::memcpy(fork + 264 + 30, "MIDI", 4);
  put16(fork, 264 + 34, 1);
  put16(fork, 264 + 36, 10);
  put16(fork, 264 + 38, 7);
  put16(fork, 264 + 40, 0xffff);
  put16(fork, 264 + 50, 2);
  put16(fork, 264 + 52, 0xffff);
  if (fsetxattr(fd, "com.apple.ResourceFork", fork, sizeof(fork), 0, 0) != 0) {
    close(fd);
    return 6;
  }
  close(fd);
  unsetenv("COCAINE_SYSROOT");
  managers.ResourceManager().LoadFileResources(temporary.path);
  auto* globals = load(&allocator, &managers);
  auto& memoryAllocator = static_cast<Common::Allocator&>(allocator);
  auto* program = memoryAllocator.Allocate("display test program", std::strlen(temporary.path) + 1);
  std::strcpy(reinterpret_cast<char*>(program), temporary.path);
  auto* arguments = memoryAllocator.Allocate<Common::UInt32>("display test arguments");
  arguments->Set(allocator.ToIntPtr(program));
  PPCVM::MachineState state{};
  state.r3 = 1;
  state.r4 = allocator.ToIntPtr(arguments);
  initialize(globals, &state);
  auto* qd = memoryAllocator.Allocate<InterfaceLib::QDGlobals>("display test QuickDraw");
  state.r3 = allocator.ToIntPtr(&qd->thePort);
  initGraf(globals, &state);
  initWindows(globals, &state);
  mainDevice(globals, &state);
  const uint32_t device = state.r3;
  const uint32_t deviceAddress = allocator.ToPointer<Common::UInt32>(device)->Get();
  const uint32_t pixHandle = allocator.ToPointer<Common::UInt32>(deviceAddress + 22)->Get();
  auto* pix = allocator.ToPointer<InterfaceLib::PixMap>(
      allocator.ToPointer<Common::UInt32>(pixHandle)->Get());
  const unsigned originalWidth = pix->bounds.right.Get();
  const unsigned originalHeight = pix->bounds.bottom.Get();
  const uint32_t originalMode = mode(originalWidth, originalHeight);
  const uint32_t targetMode = originalMode == mode(640, 480) ? mode(800, 600) : mode(640, 480);
  const unsigned width = targetMode >> 16, height = targetMode & 0xffff;
  auto* windowBounds = memoryAllocator.Allocate<InterfaceLib::Rect>("display test window bounds");
  *windowBounds = pix->bounds;
  auto* title = memoryAllocator.Allocate("display test window title", 2);
  title[0] = 1;
  title[1] = 'D';
  state.r3 = 0;
  state.r4 = allocator.ToIntPtr(windowBounds);
  state.r5 = allocator.ToIntPtr(title);
  state.r6 = 1;
  state.r7 = 0;
  state.r8 = 0xffffffff;
  state.r9 = 0;
  state.r10 = 0;
  newCWindow(globals, &state);
  const uint32_t window = state.r3;
  if (!window) return 26;
  auto* windowPort = allocator.ToPointer<InterfaceLib::UGrafPort>(window);
  const uint32_t windowPixHandle = windowPort->color.portPixMap.Get();
  auto* windowPix = allocator.ToPointer<InterfaceLib::PixMap>(
      allocator.ToPointer<Common::UInt32>(windowPixHandle)->Get());
  state.r3 = windowPixHandle;
  getPixBaseAddr(globals, &state);
  if (state.r3 != pix->baseAddr.Get() || windowPix->baseAddr.Get() != state.r3) return 27;
  auto* gray = memoryAllocator.Allocate<InterfaceLib::UGrafPort>("display test gray port");
  state.r3 = allocator.ToIntPtr(gray);
  openPort(globals, &state);
  auto* color = memoryAllocator.Allocate<InterfaceLib::UGrafPort>("display test color port");
  state.r3 = allocator.ToIntPtr(color);
  openCPort(globals, &state);
  auto* colorPix = allocator.ToPointer<InterfaceLib::PixMap>(
      allocator.ToPointer<Common::UInt32>(color->color.portPixMap.Get())->Get());
  auto* flags = memoryAllocator.Allocate<Common::UInt32>("display test switch flags");
  auto* depth = memoryAllocator.Allocate<Common::UInt32>("display test depth");
  auto* ok = memoryAllocator.Allocate("display test mode OK", 1);
  auto* results = memoryAllocator.Allocate("display list callback results", 32);
  auto* code = memoryAllocator.Allocate("Instantiable section [display callback]", 12);
  put32(code, 0, 0x90830000);  // stw r4,0(r3)
  put32(code, 4, 0x90a30004);  // stw r5,4(r3)
  put32(code, 8, 0x4e800020);  // blr
  const uint32_t resultsAddress = allocator.ToIntPtr(results);
  state.r3 = allocator.ToIntPtr(code);
  state.r4 = 0x00000fc0;
  state.r5 = 1;
  newRoutine(globals, &state);
  const uint32_t iterator = state.r3;
  if (!iterator) return 25;
  state.r3 = 1;
  state.r4 = 0;
  state.r5 = 0;
  state.r6 = resultsAddress + 8;
  state.r7 = resultsAddress + 12;
  newList(globals, &state);
  const uint32_t count = allocator.ToPointer<Common::UInt32>(resultsAddress + 8)->Get();
  const uint32_t list = allocator.ToPointer<Common::UInt32>(resultsAddress + 12)->Get();
  if (state.r3 || count < 10 || !list) return 12;
  bool foundTarget = false, foundOriginal = false;
  for (uint32_t index = 0; index < count; ++index) {
    state.r3 = list;
    state.r4 = index;
    state.r5 = 0;
    state.r6 = iterator;
    state.r7 = resultsAddress;
    indexedMode(globals, &state);
    const uint32_t callbackIndex = allocator.ToPointer<Common::UInt32>(resultsAddress)->Get();
    const uint32_t entry = allocator.ToPointer<Common::UInt32>(resultsAddress + 4)->Get();
    if (state.r3 || callbackIndex != index || !entry) return 13;
    const uint32_t switchInfo = allocator.ToPointer<Common::UInt32>(entry + 4)->Get();
    const uint32_t resolution = allocator.ToPointer<Common::UInt32>(entry + 8)->Get();
    const uint32_t depthBlock = allocator.ToPointer<Common::UInt32>(entry + 16)->Get();
    const uint32_t depthInfo = allocator.ToPointer<Common::UInt32>(depthBlock + 4)->Get();
    const uint32_t video = allocator.ToPointer<Common::UInt32>(depthInfo + 4)->Get();
    const uint32_t listedMode = allocator.ToPointer<Common::UInt32>(switchInfo + 2)->Get();
    if (allocator.ToPointer<Common::UInt16>(switchInfo)->Get() != 0x83 ||
        allocator.ToPointer<Common::UInt32>(resolution + 4)->Get() != listedMode ||
        allocator.ToPointer<Common::UInt32>(resolution + 8)->Get() != listedMode >> 16 ||
        allocator.ToPointer<Common::UInt32>(resolution + 12)->Get() != (listedMode & 0xffff) ||
        allocator.ToPointer<Common::UInt32>(depthBlock)->Get() != 1 ||
        allocator.ToPointer<Common::UInt32>(depthInfo)->Get() != switchInfo ||
        allocator.ToPointer<Common::UInt16>(video + 4)->Get() != listedMode >> 16 ||
        allocator.ToPointer<Common::UInt16>(video + 32)->Get() != 8)
      return 14;
    foundTarget |= listedMode == targetMode;
    foundOriginal |= listedMode == originalMode;
  }
  if (!foundTarget || !foundOriginal) return 15;
  state.r3 = list;
  state.r4 = count;
  state.r5 = 0;
  state.r6 = iterator;
  indexedMode(globals, &state);
  if (static_cast<int16_t>(state.r3) != -50) return 16;
  state.r3 = list;
  disposeList(globals, &state);
  if (state.r3) return 17;
  state.r3 = list;
  disposeList(globals, &state);
  if (static_cast<int16_t>(state.r3) != -50) return 18;
  state.r3 = iterator;
  disposeRoutine(globals, &state);
  state.r3 = device;
  state.r4 = resultsAddress;
  getMode(globals, &state);
  if (state.r3 || allocator.ToPointer<Common::UInt32>(resultsAddress + 2)->Get() != originalMode ||
      allocator.ToPointer<Common::UInt16>(resultsAddress)->Get() != 0x83)
    return 19;
  state.r3 = device;
  state.r4 = targetMode;
  state.r5 = 0x83;
  state.r6 = allocator.ToIntPtr(flags);
  state.r7 = 0;
  state.r8 = allocator.ToIntPtr(ok);
  checkMode(globals, &state);
  if (state.r3 || !*ok || flags->Get()) return 7;
  state.r3 = device;
  state.r4 = targetMode;
  state.r5 = 0x84;
  checkMode(globals, &state);
  if (state.r3 || *ok) return 8;
  const uint32_t oldBase = pix->baseAddr.Get();
  const IOSurfaceID oldSurface = globals->grafPorts.SurfaceOfGrafPort(*gray);
  allocator.ToPointer<uint8_t>(oldBase)[0] = 123;
  allocator.ToPointer<Common::UInt32>(oldBase + 4)->Set(0x83);
  state.r3 = device;
  state.r4 = targetMode;
  state.r5 = oldBase + 4;
  state.r6 = 0;
  setMode(globals, &state);
  if (static_cast<int16_t>(state.r3) != -50 || pix->baseAddr.Get() != oldBase ||
      globals->grafPorts.SurfaceOfGrafPort(*gray) != oldSurface) return 25;
  depth->Set(0x83);
  state.r3 = device;
  state.r4 = mode(123, 456);
  state.r5 = allocator.ToIntPtr(depth);
  state.r6 = 0;
  state.r7 = 0;
  setMode(globals, &state);
  if (!state.r3 || pix->baseAddr.Get() != oldBase ||
      globals->grafPorts.SurfaceOfGrafPort(*gray) != oldSurface) return 21;
  if (!globals->grafPorts.BeginDirtyBatch(*gray)) return 22;
  state.r3 = device;
  state.r4 = targetMode;
  state.r5 = allocator.ToIntPtr(depth);
  state.r6 = 0;
  state.r7 = 0;
  setMode(globals, &state);
  globals->grafPorts.EndDirtyBatch(*gray);
  if (!state.r3 || pix->baseAddr.Get() != oldBase ||
      globals->grafPorts.SurfaceOfGrafPort(*gray) != oldSurface) return 23;
  state.r3 = device;
  state.r4 = targetMode;
  state.r5 = allocator.ToIntPtr(depth);
  state.r6 = 0;
  state.r7 = 0;
  setMode(globals, &state);
  if (state.r3) {
    std::fprintf(stderr, "DMSetDisplayMode failed: %d\n", static_cast<int16_t>(state.r3));
    return 9;
  }
  state.r3 = device;
  state.r4 = resultsAddress;
  getMode(globals, &state);
  if (state.r3 || allocator.ToPointer<Common::UInt32>(resultsAddress + 2)->Get() != targetMode ||
      allocator.ToPointer<Common::UInt32>(resultsAddress + 8)->Get() != pix->baseAddr.Get())
    return 20;
  if (pix->bounds.right.Get() != width || pix->bounds.bottom.Get() != height ||
      pix->baseAddr.Get() == oldBase || allocator.ToPointer<uint8_t>(pix->baseAddr.Get())[0] != 123 ||
      static_cast<uint16_t>(pix->rowBytes.Get()) != (0x8000 | width) ||
      qd->screenBits.bounds.right.Get() != width || qd->screenBits.bounds.bottom.Get() != height ||
      gray->gray.portBits.bounds.right.Get() != width ||
      colorPix->bounds.right.Get() != width || colorPix->bounds.bottom.Get() != height ||
      windowPix->baseAddr.Get() != pix->baseAddr.Get() ||
      static_cast<uint16_t>(windowPix->rowBytes.Get()) != (0x8000 | width) ||
      static_cast<uint16_t>(colorPix->rowBytes.Get()) != (0x8000 | width * 4) ||
      CGBitmapContextGetWidth(globals->grafPorts.ContextOfGrafPort(*gray)) != width ||
      globals->grafPorts.SurfaceOfGrafPort(*gray) != globals->grafPorts.SurfaceOfGrafPort(*color))
    return 10;
  const auto* deviceBounds = allocator.ToPointer<InterfaceLib::Rect>(deviceAddress + 34);
  const uint32_t grayRegionHandle = allocator.ToPointer<Common::UInt32>(0x09ee)->Get();
  const auto* grayRegion = allocator.ToPointer<InterfaceLib::MacRegion>(
      allocator.ToPointer<Common::UInt32>(grayRegionHandle)->Get());
  const auto* visibleRegion = allocator.ToPointer<InterfaceLib::MacRegion>(
      allocator.ToPointer<Common::UInt32>(gray->gray.visRgn.Get())->Get());
  if (deviceBounds->right.Get() != width || deviceBounds->bottom.Get() != height ||
      grayRegion->rgnBBox.right.Get() != width || grayRegion->rgnBBox.bottom.Get() != height ||
      visibleRegion->rgnBBox.right.Get() != width ||
      visibleRegion->rgnBBox.bottom.Get() != height)
    return 24;
  state.r3 = window;
  state.r4 = width;
  state.r5 = height;
  state.r6 = 1;
  sizeWindow(globals, &state);
  state.r3 = device;
  state.r4 = originalMode;
  state.r5 = allocator.ToIntPtr(depth);
  state.r6 = 0;
  state.r7 = 0;
  setMode(globals, &state);
  if (state.r3 || pix->bounds.right.Get() != originalWidth ||
      pix->bounds.bottom.Get() != originalHeight ||
      windowPix->baseAddr.Get() != pix->baseAddr.Get() ||
      allocator.ToPointer<uint8_t>(pix->baseAddr.Get())[0] != 123)
    return 11;
  state.r3 = window;
  disposeWindow(globals, &state);
  state.r3 = allocator.ToIntPtr(color);
  closeCPort(globals, &state);
  state.r3 = allocator.ToIntPtr(gray);
  closePort(globals, &state);
  allocator.Deallocate(color);
  allocator.Deallocate(gray);
  allocator.Deallocate(ok);
  allocator.Deallocate(depth);
  allocator.Deallocate(flags);
  allocator.Deallocate(code);
  allocator.Deallocate(results);
  allocator.Deallocate(arguments);
  allocator.Deallocate(program);
  allocator.Deallocate(windowBounds);
  allocator.Deallocate(title);
  unload(globals);
  dlclose(library);
  CFRelease(bundle);
  return 0;
}
