#include "InterfaceLib.h"
#include "kernel/classix_allocator.h"

#include <array>
#include <cassert>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
  assert(argc == 4);
  if (!std::filesystem::exists(std::string(argv[3]) + "/usr/bin/python2.5")) return 77;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  assert(library);
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using Unload = void (*)(InterfaceLib::Globals*);
  const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  const auto equal = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_EqualString"));
  const auto configure = reinterpret_cast<void (*)(const char*, const char*)>(
      dlsym(library, "classix_configure_color_manager"));
  assert(load && unload && equal && configure);
  configure(argv[2], argv[3]);
  GuestMemory memory;
  std::string error;
  assert(memory.init(true, error));
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  auto* globals = load(&allocator, &managers);
  auto* first = allocator.Allocate(Common::AllocationDetails("comparison first", 256), 256);
  auto* second = allocator.Allocate(Common::AllocationDetails("comparison second", 256), 256);
  const uint32_t first_address = allocator.ToIntPtr(first);
  const uint32_t second_address = allocator.ToIntPtr(second);
  PPCVM::MachineState state{};
  auto strings = [&](const std::string& a, const std::string& b,
                     std::array<bool, 4> expected) {
    std::memset(first, 0xab, 256);
    std::memset(second, 0xcd, 256);
    first[0] = static_cast<uint8_t>(a.size());
    second[0] = static_cast<uint8_t>(b.size());
    std::memcpy(first + 1, a.data(), a.size());
    std::memcpy(second + 1, b.data(), b.size());
    std::array<uint8_t, 256> original_first, original_second;
    std::memcpy(original_first.data(), first, 256);
    std::memcpy(original_second.data(), second, 256);
    for (unsigned flags = 0; flags < 4; ++flags) {
      state.r3 = first_address;
      state.r4 = second_address;
      state.r5 = flags >> 1;
      state.r6 = flags & 1;
      equal(globals, &state);
      assert(state.r3 == static_cast<uint32_t>(expected[flags]));
      assert(std::memcmp(first, original_first.data(), 256) == 0);
      assert(std::memcmp(second, original_second.data(), 256) == 0);
    }
  };
  strings("", "", {true, true, true, true});
  strings("", "a", {false, false, false, false});
  strings("same", "same", {true, true, true, true});
  strings("a", "ab", {false, false, false, false});
  strings("A", "a", {true, true, false, false});
  strings("\x83", "\x8e", {true, true, false, false});  // MacRoman E/e acute.
  strings("\x8e", "e", {true, false, true, false});
  strings("\x8e", "E", {true, false, false, false});
  strings("\xbe", "\xbf", {false, false, false, false});
  strings("\xde", "fi", {false, false, false, false});
  strings(std::string("\0a", 2), std::string("\0b", 2), {false, false, false, false});
  strings(std::string(255, '\x8e'), std::string(255, '\x8e'), {true, true, true, true});
  strings(std::string(254, 'a') + "b", std::string(254, 'a') + "c",
          {false, false, false, false});

  std::memcpy(second, first, 256);
  assert(memory.protect(first_address, 256, GuestMemory::kRead));
  state.r3 = first_address;
  state.r4 = second_address;
  state.r5 = state.r6 = 1;
  equal(globals, &state);
  assert(state.r3 == 1);
  assert(memory.protect(first_address, 256, GuestMemory::kRead | GuestMemory::kWrite));

  auto rejects = [&](uint32_t a, uint32_t b) {
    state.r3 = a;
    state.r4 = b;
    bool rejected = false;
    try { equal(globals, &state); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
  };
  rejects(0, second_address);
  rejects(first_address, 0xffffffffu);
  auto* truncated = allocator.Allocate(Common::AllocationDetails("truncated string", 2), 2);
  truncated[0] = 2;
  truncated[1] = 'a';
  const uint32_t truncated_address = allocator.ToIntPtr(truncated);
  rejects(truncated_address, second_address);
  rejects(first_address, truncated_address);
  rejects(truncated_address + 2, second_address);
  assert(truncated[0] == 2 && truncated[1] == 'a');

  constexpr uint32_t page = 0x700000;
  assert(memory.map(page, GuestMemory::kPageSize, GuestMemory::kRead | GuestMemory::kWrite));
  const uint32_t tail = page + GuestMemory::kPageSize - 1;
  memory.w8(tail, 1);
  rejects(tail, second_address);
  memory.w8(tail, 0);
  second[0] = 0;
  assert(memory.protect(page, GuestMemory::kPageSize, GuestMemory::kRead));
  state.r3 = tail;
  state.r4 = second_address;
  equal(globals, &state);
  assert(state.r3 == 1);
  memory.unmap(page, GuestMemory::kPageSize);

  allocator.Deallocate(first);
  allocator.Deallocate(second);
  allocator.Deallocate(truncated);
  unload(globals);
  dlclose(library);
}
