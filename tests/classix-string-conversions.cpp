#include "InterfaceLib.h"
#include "kernel/classix_allocator.h"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>

int main(int argc, char** argv) {
  assert(argc == 2);
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  assert(library);
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using Unload = void (*)(InterfaceLib::Globals*);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto p2cstr = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_p2cstr"));
  auto c2pstr = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_c2pstr"));
  assert(load && unload && p2cstr && c2pstr);

  GuestMemory memory;
  std::string error;
  assert(memory.init(true, error));
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  auto* globals = load(&allocator, &managers);
  PPCVM::MachineState state{};

  auto* buffer = allocator.Allocate(Common::AllocationDetails("string conversion fixture", 257),
                                    257);
  const uint32_t address = allocator.ToIntPtr(buffer);
  buffer[0] = 3;
  std::memcpy(buffer + 1, "cat", 3);
  state.r3 = address;
  p2cstr(globals, &state);
  assert(state.r3 == address && std::memcmp(buffer, "cat\0", 4) == 0);

  std::memcpy(buffer, "dog\0", 4);
  state.r3 = address;
  c2pstr(globals, &state);
  assert(state.r3 == address && buffer[0] == 3 &&
         std::memcmp(buffer + 1, "dog", 3) == 0);

  buffer[0] = 0;
  state.r3 = address;
  p2cstr(globals, &state);
  assert(state.r3 == address && buffer[0] == 0);
  buffer[0] = 0;
  state.r3 = address;
  c2pstr(globals, &state);
  assert(state.r3 == address && buffer[0] == 0);

  for (size_t i = 0; i < 255; ++i) buffer[i + 1] = static_cast<uint8_t>(i + 1);
  buffer[0] = 255;
  state.r3 = address;
  p2cstr(globals, &state);
  assert(state.r3 == address);
  for (size_t i = 0; i < 255; ++i)
    assert(buffer[i] == static_cast<uint8_t>(i + 1));
  assert(buffer[255] == 0);

  for (size_t i = 0; i < 255; ++i) buffer[i] = static_cast<uint8_t>(i + 1);
  buffer[255] = 0;
  state.r3 = address;
  c2pstr(globals, &state);
  assert(state.r3 == address && buffer[0] == 255);
  for (size_t i = 0; i < 255; ++i)
    assert(buffer[i + 1] == static_cast<uint8_t>(i + 1));

  std::memset(buffer, 'q', 256);
  buffer[256] = 0;
  state.r3 = address;
  c2pstr(globals, &state);
  assert(state.r3 == address && buffer[0] == 255);
  for (size_t i = 1; i < 256; ++i) assert(buffer[i] == 'q');
  assert(buffer[256] == 0);

  auto* short_buffer = allocator.Allocate(
      Common::AllocationDetails("short string conversion fixture", 1), 1);
  const uint32_t short_address = allocator.ToIntPtr(short_buffer);
  short_buffer[0] = 1;
  state.r3 = short_address;
  bool rejected = false;
  try {
    p2cstr(globals, &state);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  assert(rejected && short_buffer[0] == 1);
  state.r3 = short_address + 1;
  rejected = false;
  try {
    c2pstr(globals, &state);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  assert(rejected);

  short_buffer[0] = 'x';
  state.r3 = short_address;
  rejected = false;
  try {
    c2pstr(globals, &state);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  assert(rejected && short_buffer[0] == 'x');

  auto* boundary_buffer = allocator.Allocate(
      Common::AllocationDetails("boundary string conversion fixture", 255), 255);
  const uint32_t boundary_address = allocator.ToIntPtr(boundary_buffer);
  boundary_buffer[0] = 255;
  std::memset(boundary_buffer + 1, 'z', 254);
  state.r3 = boundary_address;
  rejected = false;
  try {
    p2cstr(globals, &state);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  assert(rejected && boundary_buffer[0] == 255);

  std::memset(boundary_buffer, 'z', 254);
  boundary_buffer[254] = 0;
  state.r3 = boundary_address;
  c2pstr(globals, &state);
  assert(state.r3 == boundary_address && boundary_buffer[0] == 254);
  for (size_t i = 1; i < 255; ++i) assert(boundary_buffer[i] == 'z');

  constexpr uint32_t page = 0x700000;
  assert(memory.map(page, GuestMemory::kPageSize,
                    GuestMemory::kRead | GuestMemory::kWrite));
  const uint32_t last_byte = page + GuestMemory::kPageSize - 1;
  memory.w8(last_byte, 1);
  state.r3 = last_byte;
  rejected = false;
  try {
    p2cstr(globals, &state);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  assert(rejected && memory.r8(last_byte) == 1);
  memory.w8(last_byte, 'x');
  state.r3 = last_byte;
  rejected = false;
  try {
    c2pstr(globals, &state);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  assert(rejected && memory.r8(last_byte) == 'x');
  memory.unmap(page, GuestMemory::kPageSize);

  allocator.Deallocate(short_buffer);
  allocator.Deallocate(boundary_buffer);
  allocator.Deallocate(buffer);
  unload(globals);
  dlclose(library);
}
