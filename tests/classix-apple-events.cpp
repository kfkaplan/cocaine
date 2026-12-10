#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"

#include <cstdio>
#include <dlfcn.h>

namespace {
uint32_t read32(const uint8_t* bytes) {
  return uint32_t(bytes[0]) << 24 | uint32_t(bytes[1]) << 16 |
         uint32_t(bytes[2]) << 8 | bytes[3];
}
}

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    std::fprintf(stderr, "cannot load InterfaceLib: %s\n", dlerror());
    return 1;
  }
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using Unload = void (*)(InterfaceLib::Globals*);
  const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  const auto install = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_AEInstallEventHandler"));
  const auto get = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_AEGetEventHandler"));
  const auto remove = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_AERemoveEventHandler"));
  const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  if (!load || !install || !get || !remove || !unload) {
    std::fprintf(stderr, "InterfaceLib is missing an Apple Event entry point\n");
    return 1;
  }
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
    return 1;
  }
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  auto* globals = load(&allocator, &managers);
  auto* other = load(&allocator, &managers);
  auto* output = allocator.Allocate(Common::AllocationDetails("AE test output", 8), 8);
  const uint32_t address = allocator.ToIntPtr(output);
  constexpr uint32_t event_class = 0x61657674, event_id = 0x6f617070;
  constexpr uint32_t missing = static_cast<uint32_t>(-1717);
  constexpr uint32_t param = static_cast<uint32_t>(-50);
  PPCVM::MachineState state{};
  auto invoke = [&](Call call, InterfaceLib::Globals* owner, uint32_t third, uint32_t fourth,
                    uint32_t fifth) {
    state.r3 = event_class;
    state.r4 = event_id;
    state.r5 = third;
    state.r6 = fourth;
    state.r7 = fifth;
    call(owner, &state);
    return state.r3;
  };
  bool ok = invoke(install, globals, 0x12345678, 0xabcdef01, 0) == 0;
  ok &= invoke(get, globals, address, address + 4, 0) == 0;
  ok &= read32(output) == 0x12345678 && read32(output + 4) == 0xabcdef01;
  ok &= invoke(get, other, address, address + 4, 0) == missing;
  ok &= invoke(get, globals, address, address + 4, 1) == missing;
  ok &= invoke(install, globals, 0x11223344, 9, 1) == 0;
  ok &= invoke(get, globals, address, address + 4, 1) == 0;
  ok &= read32(output) == 0x11223344 && read32(output + 4) == 9;
  ok &= invoke(install, globals, 0x55667788, 42, 0) == 0;
  ok &= invoke(get, globals, address, address + 4, 0) == 0;
  ok &= read32(output) == 0x55667788 && read32(output + 4) == 42;
  ok &= invoke(get, globals, address, 0, 0) == param;
  ok &= invoke(install, globals, 0, 0, 0) == param;
  ok &= invoke(remove, globals, 0x12345678, 0, 0) == missing;
  ok &= invoke(remove, globals, 0x55667788, 0, 0) == 0;
  ok &= invoke(get, globals, address, address + 4, 0) == missing;
  ok &= invoke(get, globals, address, address + 4, 1) == 0;
  unload(other);
  unload(globals);
  allocator.Deallocate(output);
  dlclose(library);
  if (!ok) std::fprintf(stderr, "Apple Event handler table test failed\n");
  return ok ? 0 : 1;
}
