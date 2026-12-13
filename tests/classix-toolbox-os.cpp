// Operating-system calls that used to be Classix stubs: bit and atomic
// operations, OS traps, Gestalt additions, the Scrap Manager, Durations,
// low-memory accessors and the Sound Manager header utilities.
#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"

#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <initializer_list>
#include <string>

namespace {
using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);

void* library = nullptr;
InterfaceLib::Globals* globals = nullptr;
ClassixGuestAllocator* allocator = nullptr;
int failures = 0;

uint32_t run(const char* name, std::initializer_list<uint32_t> arguments = {}) {
  const auto function =
      reinterpret_cast<Call>(dlsym(library, (std::string("InterfaceLib_") + name).c_str()));
  if (!function) {
    std::fprintf(stderr, "missing InterfaceLib_%s\n", name);
    ++failures;
    return 0;
  }
  PPCVM::MachineState state{};
  uint32_t* registers[] = {&state.r3, &state.r4, &state.r5, &state.r6,
                           &state.r7, &state.r8, &state.r9, &state.r10};
  size_t index = 0;
  for (uint32_t argument : arguments) *registers[index++] = argument;
  function(globals, &state);
  return state.r3;
}

void expect(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "FAILED: %s\n", what);
  ++failures;
}

uint8_t* at(uint32_t address) { return allocator->ToPointer<uint8_t>(address); }
uint32_t get32(uint32_t address) {
  const uint8_t* p = at(address);
  return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3];
}
uint16_t get16(uint32_t address) { return static_cast<uint16_t>(at(address)[0] << 8 | at(address)[1]); }
void put32(uint32_t address, uint32_t value) {
  for (int i = 0; i < 4; ++i) at(address)[i] = static_cast<uint8_t>(value >> (24 - 8 * i));
}
int16_t error(uint32_t r3) { return static_cast<int16_t>(r3); }
}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    std::fprintf(stderr, "cannot load InterfaceLib: %s\n", dlerror());
    return 1;
  }
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Unload = void (*)(InterfaceLib::Globals*);
  const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  if (!load || !unload) return 1;

  GuestMemory memory;
  std::string message;
  if (!memory.init(true, message)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", message.c_str());
    return 1;
  }
  ClassixGuestAllocator guest(memory);
  allocator = &guest;
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(guest, threads);
  globals = load(&guest, &managers);
  globals->uiChannel = nullptr;

  auto* block = guest.Allocate(Common::AllocationDetails("toolbox os test", 256), 256);
  std::memset(block, 0, 256);
  const uint32_t scratch = guest.ToIntPtr(block);

  // 68k bit numbering, and atomics returning the old value.
  run("BitSet", {scratch, 9});
  expect(at(scratch)[1] == 0x40, "BitSet numbers bits from the high bit");
  expect(run("BitTst", {scratch, 9}) == 1 && run("BitTst", {scratch, 8}) == 0, "BitTst");
  expect(run("TestAndClear", {9, scratch}) == 1 && at(scratch)[1] == 0, "TestAndClear");
  put32(scratch, 41);
  expect(run("AddAtomic", {1, scratch}) == 41 && get32(scratch) == 42, "AddAtomic");
  expect(run("CompareAndSwap", {42, 7, scratch}) == 1 && get32(scratch) == 7, "CompareAndSwap swaps");
  expect(run("CompareAndSwap", {42, 9, scratch}) == 0 && get32(scratch) == 7,
         "CompareAndSwap leaves a mismatch alone");

  // Patched OS traps read back; unpatched ones stay present (0, not _Unimplemented).
  expect(run("GetOSTrapAddress", {0xA1AD}) == 0, "unpatched OS trap");
  run("SetOSTrapAddress", {0x1234, 0xA1AD});
  expect(run("NGetTrapAddress", {0xA1AD, 0}) == 0x1234, "patched OS trap reads back");

  // Gestalt: new values are seen by Gestalt itself; deleting one removes it.
  constexpr uint32_t selector = 0x74657374;  // test
  expect(error(run("NewGestaltValue", {selector, 0x5150})) == 0, "NewGestaltValue");
  expect(error(run("NewGestaltValue", {selector, 1})) == -5552, "duplicate selector");
  put32(scratch, 0);
  expect(error(run("Gestalt", {selector, scratch})) == 0 && get32(scratch) == 0x5150,
         "Gestalt answers a NewGestaltValue selector");
  run("DeleteGestaltValue", {selector});
  expect(error(run("Gestalt", {selector, scratch})) == -5551, "deleted selector is undefined");
  constexpr uint32_t quickdraw_selector = 0x71642020;  // 'qd  '
  put32(scratch, 0);
  expect(error(run("Gestalt", {quickdraw_selector, scratch})) == 0 &&
             get32(scratch) == 0x0220,
         "Gestalt reports implemented Color QuickDraw");
  expect(error(run("NewGestaltValue", {quickdraw_selector, 0x5150})) == -5552,
         "QuickDraw is a built-in Gestalt selector");
  expect(error(run("ReplaceGestaltValue", {quickdraw_selector, 0x5150})) == 0 &&
             error(run("Gestalt", {quickdraw_selector, scratch})) == 0 &&
             get32(scratch) == 0x5150,
         "ReplaceGestaltValue can override the QuickDraw selector");
  expect(error(run("ReplaceGestaltValue", {quickdraw_selector, 0x0220})) == 0,
         "restore the QuickDraw Gestalt value");
  constexpr uint32_t quickdraw_features = 0x71647277;  // 'qdrw'
  put32(scratch, 0);
  expect(error(run("Gestalt", {quickdraw_features, scratch})) == 0 &&
             (get32(scratch) & 3) == 3 && (get32(scratch) & ~3u) == 0,
         "Gestalt reports supported QuickDraw features");
  expect(error(run("NewGestaltValue", {quickdraw_features, 0})) == -5552,
         "QuickDraw features is a built-in Gestalt selector");
  expect(error(run("ReplaceGestaltValue", {quickdraw_features, 1})) == 0 &&
             error(run("Gestalt", {quickdraw_features, scratch})) == 0 &&
             get32(scratch) == 1,
         "QuickDraw features can be overridden");

  // The Scrap Manager keeps typed entries; the count changes on ZeroScrap.
  run("ZeroScrap");
  const uint32_t scrap = run("InfoScrap");
  const uint16_t count = get16(scrap + 8);
  std::memcpy(at(scratch), "hello", 5);
  expect(run("PutScrap", {5, 0x54455854, scratch}) == 0, "PutScrap");
  const uint32_t handle = run("NewHandle", {0});
  put32(scratch + 16, 0xFFFFFFFF);
  expect(run("GetScrap", {handle, 0x54455854, scratch + 16}) == 5 && get32(scratch + 16) == 8 &&
             std::memcmp(at(get32(handle)), "hello", 5) == 0,
         "GetScrap returns the PutScrap data");
  expect(error(run("GetScrap", {handle, 0x50494354, scratch + 16})) == -102, "noTypeErr");
  run("ZeroScrap");
  expect(get16(scrap + 8) != count && get32(scrap) == 0, "ZeroScrap empties and counts");

  // Durations: positive is milliseconds, negative microseconds.
  run("DurationToAbsolute", {scratch, 1500});
  expect(get32(scratch) == 0 && get32(scratch + 4) == 1500000000u, "DurationToAbsolute ms");
  expect(static_cast<int32_t>(run("AbsoluteToDuration", {0, 250000})) == -250,
         "AbsoluteToDuration us");

  // Low-memory accessors round-trip.
  run("LMSetKeyThresh", {12});
  expect(run("LMGetKeyThresh") == 12, "LMGet/SetKeyThresh");
  expect(run("LMGetScrVRes") == 72, "ScrVRes seeded");

  // A sound header built by SetupSndHeader is found by GetSoundHeaderOffset.
  const uint32_t sound = run("NewHandle", {0});
  expect(error(run("SetupSndHeader", {sound, 1, 0x56220000, 8, 0, 60, 1000, scratch})) == 0 &&
             get16(scratch) == 42,
         "SetupSndHeader builds a standard header");
  expect(error(run("GetSoundHeaderOffset", {sound, scratch + 4})) == 0 && get32(scratch + 4) == 20,
         "GetSoundHeaderOffset finds the bufferCmd");

  InterfaceLib::Rect portBounds{};
  portBounds.right = 32;
  portBounds.bottom = 32;
  auto& port = globals->grafPorts.AllocateColorGrafPort(portBounds);
  globals->grafPorts.SetCurrentPort(port);
  const uint32_t portAddress = guest.ToIntPtr(&port);
  std::memset(at(scratch), 0, 16);
  *at(scratch + 5) = 20; *at(scratch + 7) = 20;
  *at(scratch + 13) = 1; *at(scratch + 15) = 1;
  const uint8_t code[] = {
      0x0c,0x6f,0x00,0x01,0x00,0x16, 0x66,0x1a,
      0x4a,0x2f,0x00,0x14, 0x67,0x08, 0x48,0x78,0x00,0x1e, 0xa8,0x62,
      0x60,0x06, 0x48,0x78,0x00,0x21, 0xa8,0x62,
      0x2f,0x2f,0x00,0x10, 0xa8,0xa2, 0x20,0x5f, 0x4f,0xef,0x00,0x14, 0x4e,0xd0};
  const uint32_t list = run("LNew", {scratch, scratch + 8, (20u << 16) | 20u,
                                     0, portAddress, 0, 0, 0});
  const uint32_t definition = run("NewHandle", {sizeof(code)});
  std::memcpy(at(get32(definition)), code, sizeof(code));
  put32(get32(list) + 64, definition);
  *at(scratch + 32) = 'x';
  run("LSetCell", {scratch + 32, 1, 0, list});
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 32, 32)});
  run("LSetDrawingMode", {1, list});
  CGContextRef ctx = globals->grafPorts.ContextOfGrafPort(port);
  const auto pixel = [&] {
    CGContextFlush(ctx);
    auto* bytes = static_cast<const uint8_t*>(CGBitmapContextGetData(ctx));
    return bytes[10 * CGBitmapContextGetBytesPerRow(ctx) + 10 * 4 + 1];
  };
  expect(pixel() == 0, "68k custom list definition draws unselected cells");
  run("LSetSelect", {1, 0, list});
  expect(pixel() == 255, "68k custom list definition receives selection and redraws");
  globals->grafPorts.EndUpdate(port);
  run("LDispose", {list});
  run("DisposeHandle", {definition});
  globals->grafPorts.SetScreenPort(port);
  globals->grafPorts.DestroyGrafPort(port);
  guest.Deallocate(&port);

  guest.Deallocate(block);
  unload(globals);
  dlclose(library);
  if (!failures) std::puts("classix toolbox OS calls ok");
  return failures ? 1 : 0;
}
