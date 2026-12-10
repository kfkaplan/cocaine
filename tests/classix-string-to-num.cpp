#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"

#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>
#include <string>

namespace {
bool check(bool condition, const char* message) {
  if (!condition) std::fprintf(stderr, "FAIL: %s\n", message);
  return condition;
}

uint32_t read32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 |
         uint32_t(p[2]) << 8 | p[3];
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
  using Unload = void (*)(InterfaceLib::Globals*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto convert = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_StringToNum"));
  auto format = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NumToString"));
  if (!load || !unload || !convert || !format) return 1;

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
  auto* input = allocator.Allocate(
      Common::AllocationDetails("number input", 2 * GuestMemory::kPageSize),
      2 * GuestMemory::kPageSize);
  auto* output = allocator.Allocate(Common::AllocationDetails("number output", 16), 16);
  const uint32_t input_address = allocator.ToIntPtr(input);
  const uint32_t output_address = allocator.ToIntPtr(output);
  PPCVM::MachineState state{};
  bool ok = true;
  auto run = [&](const std::string& text, uint32_t expected) {
    input[0] = static_cast<uint8_t>(text.size());
    std::memcpy(input + 1, text.data(), text.size());
    std::memset(output, 0xa5, 16);
    state.r3 = input_address;
    state.r4 = output_address + 1;
    convert(globals, &state);
    ok &= check(read32(output + 1) == expected, text.c_str());
    ok &= check(output[0] == 0xa5 && output[5] == 0xa5,
                "write exactly four bytes at an unaligned address");
    ok &= check(state.r3 == input_address, "void call preserves r3");
  };
  run("", 0);
  run("+", 0);
  run("-", 0);
  run("-23", uint32_t(-23));
  run("-0", 0);
  run("+055", 55);
  run("2147483647", 0x7fffffff);
  run("2147483648", 0x80000000);
  run("-2147483648", 0x80000000);
  run("4294967295", 0xffffffff);
  run("-4294967295", 1);
  run("4294967296", 0);
  run("2:", 30);
  run("CAT", 314);
  run("+CAT", 314);
  run("-CAT", uint32_t(-314));
  run(" 1,2", 222);
  run(std::string("1\0" "2", 3), 102);
  run(std::string(254, '0') + "1", 1);

  for (uint32_t value : {0u, 42u, 0x7fffffffu, 0x80000000u, 0xffffffffu}) {
    state.r3 = value;
    state.r4 = input_address;
    format(globals, &state);
    state.r3 = input_address;
    state.r4 = output_address;
    convert(globals, &state);
    ok &= check(read32(output) == value, "NumToString round trip");
  }

  input[0] = 3;
  std::memcpy(input + 1, "123", 3);
  state.r3 = input_address;
  state.r4 = input_address + 1;
  convert(globals, &state);
  ok &= check(read32(input + 1) == 123, "overlapping input and output");

  auto fails = [&](uint32_t source, uint32_t destination, const char* message) {
    state.r3 = source;
    state.r4 = destination;
    bool threw = false;
    try {
      convert(globals, &state);
    } catch (const std::runtime_error&) {
      threw = true;
    }
    ok &= check(threw, message);
  };
  input[0] = 1;
  input[1] = '7';
  std::memset(output, 0xa5, 16);
  fails(0, output_address, "null input rejected");
  fails(0xffffffffu, output_address, "unmapped input rejected");
  ok &= check(read32(output) == 0xa5a5a5a5, "invalid input leaves output alone");
  fails(input_address, 0, "null output rejected");
  fails(input_address, 0xffffffffu, "unmapped output rejected");

  const uint32_t boundary = input_address + GuestMemory::kPageSize;
  memory.w8(boundary - 1, 1);
  ok &= check(memory.protect(boundary, GuestMemory::kPageSize, 0), "protect input boundary");
  fails(boundary - 1, output_address, "truncated Pascal string rejected");
  memory.w8(boundary - 2, 0xa5);
  memory.w8(boundary - 1, 0xa5);
  fails(input_address, boundary - 2, "partially writable output rejected");
  ok &= check(memory.r8(boundary - 2) == 0xa5 && memory.r8(boundary - 1) == 0xa5,
              "failed output does not partially write");
  memory.protect(boundary, GuestMemory::kPageSize, GuestMemory::kRead | GuestMemory::kWrite);

  ok &= check(memory.protect(input_address, GuestMemory::kPageSize, GuestMemory::kRead),
              "protect input read-only");
  state.r3 = input_address;
  state.r4 = output_address;
  convert(globals, &state);
  ok &= check(read32(output) == 7, "read-only input accepted");
  fails(input_address, input_address, "read-only output rejected");
  memory.protect(input_address, GuestMemory::kPageSize, GuestMemory::kRead | GuestMemory::kWrite);

  unload(globals);
  allocator.Deallocate(input);
  allocator.Deallocate(output);
  dlclose(library);
  return ok ? 0 : 1;
}
