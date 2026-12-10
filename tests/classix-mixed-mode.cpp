#include "kernel/classix_allocator.h"
#include "kernel/classix_delay.h"
#include "InterfaceLib.h"
#include "Interpreter.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {
void put16(uint8_t* bytes, uint32_t offset, uint16_t value) {
  bytes[offset] = static_cast<uint8_t>(value >> 8);
  bytes[offset + 1] = static_cast<uint8_t>(value);
}
void put32(uint8_t* bytes, uint32_t offset, uint32_t value) {
  put16(bytes, offset, static_cast<uint16_t>(value >> 16));
  put16(bytes, offset + 2, static_cast<uint16_t>(value));
}
uint32_t get32(const uint8_t* bytes, uint32_t offset) {
  return uint32_t(bytes[offset]) << 24 | uint32_t(bytes[offset + 1]) << 16 |
         uint32_t(bytes[offset + 2]) << 8 | bytes[offset + 3];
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
  const auto call = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CallUniversalProc"));
  const auto bit_and = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_BitAnd"));
  const auto bit_or = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_BitOr"));
  const auto bit_xor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_BitXor"));
  const auto bit_not = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_BitNot"));
  const auto bit_shift = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_BitShift"));
  const auto delay = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Delay"));
  const auto tick_count = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TickCount"));
  const auto get_toolbox_trap = reinterpret_cast<Call>(
      dlsym(library, "InterfaceLib_GetToolboxTrapAddress"));
  const auto get_tool_trap = reinterpret_cast<Call>(
      dlsym(library, "InterfaceLib_GetToolTrapAddress"));
  const auto set_toolbox_trap = reinterpret_cast<Call>(
      dlsym(library, "InterfaceLib_SetToolboxTrapAddress"));
  const auto set_tool_trap = reinterpret_cast<Call>(
      dlsym(library, "InterfaceLib_SetToolTrapAddress"));
  const auto nget_trap = reinterpret_cast<Call>(
      dlsym(library, "InterfaceLib_NGetTrapAddress"));
  const auto nset_trap = reinterpret_cast<Call>(
      dlsym(library, "InterfaceLib_NSetTrapAddress"));
  const auto set_sound_volume = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetSoundVol"));
  const auto get_sound_volume = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetSoundVol"));
  const auto get_handle_size = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetHandleSize"));
  const auto service = reinterpret_cast<Call>(dlsym(
      library, "_Z30classix_service_mixed_mode_vblPN12InterfaceLib7GlobalsEPN5PPCVM12MachineStateE"));
  const auto before_native_call = reinterpret_cast<PPCVM::Execution::NativeCallback*>(
      dlsym(library, "classix_before_native_call"));
  const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  if (!load || !call || !bit_and || !bit_or || !bit_xor || !bit_not ||
      !bit_shift || !delay || !tick_count ||
      !get_toolbox_trap || !get_tool_trap || !set_toolbox_trap ||
      !set_tool_trap || !nget_trap || !nset_trap || !set_sound_volume || !get_sound_volume ||
      !get_handle_size || !service || !before_native_call || !unload) {
    std::fprintf(stderr, "InterfaceLib is missing a Mixed Mode entry point\n");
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
  globals->uiChannel = nullptr;
  {
    uint32_t tick = 0xfffffffe;
    unsigned services = 0, yields = 0;
    const uint32_t final = classix_delay_ticks(0xffffffffu, [&] { return tick; },
        [&] {
          tick += services++ == 0 ? 0x80000000u : 0x7fffffffu;
        }, [&] { ++yields; });
    if (final != 0xfffffffdu || services != 2 || yields != 1)
      return 1;
    services = yields = 0;
    if (classix_delay_ticks(0, [&] { return tick; }, [&] { ++services; },
                           [&] { ++yields; }) != tick || services || yields)
      return 1;
  }
  auto* final_ticks = allocator.Allocate(
      Common::AllocationDetails("Delay final ticks", 8), 8);
  const uint32_t final_address = allocator.ToIntPtr(final_ticks) + 1;
  PPCVM::MachineState delay_state{};
  PPCVM::MachineState tick_state{};
  tick_count(globals, &tick_state);
  const uint32_t before_delay = tick_state.r3;
  delay_state.r3 = 0;
  delay_state.r4 = final_address;
  delay(globals, &delay_state);
  tick_count(globals, &tick_state);
  if (get32(final_ticks, 1) - before_delay > tick_state.r3 - before_delay)
    return 1;
  for (uint32_t invalid : {0u, 0xfffffffdu, 0xffffffffu}) {
    delay_state.r3 = 0xffffffffu;
    delay_state.r4 = invalid;
    bool rejected = false;
    try {
      delay(globals, &delay_state);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    if (!rejected) return 1;
  }
  constexpr uint32_t read_only_page = 0x02610000;
  constexpr uint32_t test_page_size = 0x4000;
  if (memory.any_mapped(read_only_page, 2 * test_page_size) ||
      !memory.map(read_only_page, test_page_size, GuestMemory::kRead | GuestMemory::kWrite))
    return 1;
  delay_state.r3 = 0;
  delay_state.r4 = read_only_page + test_page_size - 2;
  bool rejected_truncated = false;
  try {
    delay(globals, &delay_state);
  } catch (const std::invalid_argument&) {
    rejected_truncated = true;
  }
  memory.unmap(read_only_page, test_page_size);
  if (!rejected_truncated ||
      !memory.map(read_only_page, test_page_size, GuestMemory::kRead))
    return 1;
  delay_state.r3 = 0;
  delay_state.r4 = read_only_page;
  bool rejected_read_only = false;
  try {
    delay(globals, &delay_state);
  } catch (const std::invalid_argument&) {
    rejected_read_only = true;
  }
  memory.unmap(read_only_page, test_page_size);
  if (!rejected_read_only) return 1;
  for (const auto& test : {std::array<uint32_t, 3>{0xffffffff, 0x80000001, 0x80000001},
                            std::array<uint32_t, 3>{0xdeadbeef, 0, 0},
                            std::array<uint32_t, 3>{0xf0f0aa55, 0x8ff033cc, 0x80f02244}}) {
    PPCVM::MachineState bit_state{};
    bit_state.r3 = test[0];
    bit_state.r4 = test[1];
    bit_and(globals, &bit_state);
    if (bit_state.r3 != test[2]) {
      std::fprintf(stderr, "incorrect Classic BitAnd result\n");
      return 1;
    }
  }
  for (const auto& test : {
           std::array<uint32_t, 4>{0xffff8000, 0x50, 0xffff8050, 0xffff8050},
           std::array<uint32_t, 4>{0xf0f0aa55, 0x8ff033cc, 0xfff0bbdd, 0x7f009999},
           std::array<uint32_t, 4>{0xffffffff, 0xffffffff, 0xffffffff, 0},
           std::array<uint32_t, 4>{0, 0, 0, 0}}) {
    for (const auto& operation : {std::pair<Call, uint32_t>{bit_or, test[2]},
                                  std::pair<Call, uint32_t>{bit_xor, test[3]}}) {
      PPCVM::MachineState bit_state{};
      bit_state.r3 = test[0];
      bit_state.r4 = test[1];
      operation.first(globals, &bit_state);
      if (bit_state.r3 != operation.second) {
        std::fprintf(stderr, "incorrect Classic binary bitwise result\n");
        return 1;
      }
    }
  }
  for (const auto& test : {std::array<uint32_t, 2>{0, 0xffffffff},
                            std::array<uint32_t, 2>{0xffffffff, 0},
                            std::array<uint32_t, 2>{0x80000001, 0x7ffffffe}}) {
    PPCVM::MachineState bit_state{};
    bit_state.r3 = test[0];
    bit_state.r4 = 0x12345678;
    bit_not(globals, &bit_state);
    if (bit_state.r3 != test[1]) return 1;
  }
  for (const auto& test : {
           std::array<uint32_t, 3>{0x80000001, 1, 2},
           std::array<uint32_t, 3>{0x80000001, 0xffff, 0x40000000},
           std::array<uint32_t, 3>{0x80000001, 31, 0x80000000},
           std::array<uint32_t, 3>{0x80000001, 0xffe1, 1},
           std::array<uint32_t, 3>{0x80000001, 32, 0x80000001},
           std::array<uint32_t, 3>{0x80000001, 0xffe0, 0x80000001},
           std::array<uint32_t, 3>{0x80000001, 0x12340021, 2},
           std::array<uint32_t, 3>{0x80000001, 0x1234ffdf, 0x40000000},
           std::array<uint32_t, 3>{0x80000001, 0x8000, 0x80000001}}) {
    PPCVM::MachineState bit_state{};
    bit_state.r3 = test[0];
    bit_state.r4 = test[1];
    bit_shift(globals, &bit_state);
    if (bit_state.r3 != test[2]) {
      std::fprintf(stderr, "incorrect Classic BitShift result\n");
      return 1;
    }
  }
  auto lookup = [&](Call getter, uint32_t number) {
    PPCVM::MachineState trap_state{};
    trap_state.r3 = number;
    getter(globals, &trap_state);
    return trap_state.r3;
  };
  const uint32_t unimplemented = lookup(get_toolbox_trap, 0xa89f);
  const uint32_t set_rect = lookup(get_toolbox_trap, 0xa8a7);
  const uint32_t offset_rect = lookup(get_toolbox_trap, 0xa8a8);
  if (!unimplemented || !set_rect || !offset_rect ||
      unimplemented == set_rect || set_rect == offset_rect ||
      lookup(get_toolbox_trap, 0xaadb) != unimplemented ||
      lookup(get_tool_trap, 0x1a8a7) != set_rect) {
    std::fprintf(stderr, "incorrect toolbox trap lookup or normalization\n");
    return 1;
  }
  auto* rect = static_cast<Common::Allocator&>(allocator)
      .Allocate<InterfaceLib::Rect>("trap lookup test rectangle");
  PPCVM::MachineState trap_call{};
  trap_call.r3 = set_rect;
  trap_call.r5 = allocator.ToIntPtr(rect);
  trap_call.r6 = 1;
  trap_call.r7 = 2;
  trap_call.r8 = 8;
  trap_call.r9 = 9;
  call(globals, &trap_call);
  if (rect->left.Get() != 1 || rect->top.Get() != 2 ||
      rect->right.Get() != 8 || rect->bottom.Get() != 9)
    return 1;
  trap_call = {};
  trap_call.r3 = offset_rect;
  trap_call.r5 = allocator.ToIntPtr(rect);
  trap_call.r6 = 3;
  trap_call.r7 = static_cast<uint32_t>(-1);
  call(globals, &trap_call);
  if (rect->left.Get() != 4 || rect->top.Get() != 1 ||
      rect->right.Get() != 11 || rect->bottom.Get() != 8)
    return 1;
  trap_call = {};
  trap_call.r3 = unimplemented;
  bool rejected_trap = false;
  try {
    call(globals, &trap_call);
  } catch (const std::runtime_error& error) {
    rejected_trap = std::strstr(error.what(), "unimplemented toolbox trap") != nullptr;
  }
  if (!rejected_trap) return 1;
  trap_call = {};
  trap_call.r3 = 0x12345678;
  trap_call.r4 = 0xaca7;
  set_toolbox_trap(globals, &trap_call);
  if (lookup(get_tool_trap, 0xa8a7) != 0x12345678)
    return 1;
  trap_call.r3 = set_rect;
  trap_call.r4 = 0xa8a7;
  set_tool_trap(globals, &trap_call);
  if (lookup(get_toolbox_trap, 0xa8a7) != set_rect)
    return 1;
  trap_call = {};
  trap_call.r3 = 0x87654321;
  trap_call.r4 = 0xa8a8;
  trap_call.r5 = 1;
  nset_trap(globals, &trap_call);
  trap_call.r3 = 0xa8a8;
  trap_call.r4 = 1;
  nget_trap(globals, &trap_call);
  if (trap_call.r3 != 0x87654321)
    return 1;
  trap_call.r3 = 0xa8a8;
  trap_call.r4 = 2;
  rejected_trap = false;
  try {
    nget_trap(globals, &trap_call);
  } catch (const std::invalid_argument&) {
    rejected_trap = true;
  }
  if (!rejected_trap) return 1;
  trap_call.r3 = 0xa8a8;
  trap_call.r4 = 0;
  nget_trap(globals, &trap_call);
  if (trap_call.r3 != 0) return 1;
  auto* other_globals = load(&allocator, &managers);
  trap_call.r3 = 0xa8a8;
  get_toolbox_trap(other_globals, &trap_call);
  if (trap_call.r3 == 0x87654321)
    return 1;
  unload(other_globals);
  allocator.Deallocate(rect);
  auto* code = allocator.Allocate(
      Common::AllocationDetails("InterfaceLib Handle test 68k callback", 128), 128);
  std::memset(code, 0, 128);
  const uint32_t code_address = allocator.ToIntPtr(code);
  auto* descriptor = allocator.Allocate(
      Common::AllocationDetails("test routine descriptor",
                                sizeof(InterfaceLib::RoutineDescriptor) +
                                    sizeof(InterfaceLib::RoutineRecord)),
      sizeof(InterfaceLib::RoutineDescriptor) + sizeof(InterfaceLib::RoutineRecord));
  std::memset(descriptor, 0, sizeof(InterfaceLib::RoutineDescriptor) +
                                 sizeof(InterfaceLib::RoutineRecord));
  auto* rd = reinterpret_cast<InterfaceLib::RoutineDescriptor*>(descriptor);
  rd->goMixedModeTrap.Set(0xaafe);
  rd->routineRecords[0].procInfo.Set(0x3f1);
  rd->routineRecords[0].procDescriptor.Set(code_address);
  const uint32_t descriptor_address = allocator.ToIntPtr(descriptor);

  auto invoke = [&](uint32_t first, uint32_t second) {
    PPCVM::MachineState state{};
    state.r3 = descriptor_address;
    state.r4 = 0x3f1;
    state.r5 = first;
    state.r6 = second;
    call(globals, &state);
    return state.r3;
  };
  auto invoke_raw = [&](uint32_t proc_info, uint32_t first, uint32_t second) {
    PPCVM::MachineState state{};
    state.r3 = code_address;
    state.r4 = proc_info;
    state.r5 = first;
    state.r6 = second;
    call(globals, &state);
    return state.r3;
  };
  put16(code, 0, 0x7000);
  put16(code, 2, 0x1038);
  put16(code, 4, 0x0260);
  put16(code, 6, 0x4e75);
  PPCVM::MachineState volume_state{};
  volume_state.r3 = 3;
  set_sound_volume(globals, &volume_state);
  bool ok = invoke(0, 0) == 3;
  auto* volume_output = allocator.Allocate(Common::AllocationDetails("volume output", 4), 4);
  const uint32_t volume_address = allocator.ToIntPtr(volume_output);
  std::memset(volume_output, 0xff, 4);
  volume_state.r3 = volume_address + 1;
  get_sound_volume(globals, &volume_state);
  ok &= volume_output[0] == 0xff && volume_output[1] == 0 &&
        volume_output[2] == 3 && volume_output[3] == 0xff;
  volume_state.r3 = 0;
  set_sound_volume(globals, &volume_state);
  ok &= invoke(0, 0) == 0;
  volume_state.r3 = volume_address + 1;
  get_sound_volume(globals, &volume_state);
  ok &= volume_output[1] == 0 && volume_output[2] == 0;
  volume_state.r3 = 0;
  bool invalid_volume_pointer = false;
  try {
    get_sound_volume(globals, &volume_state);
  } catch (const std::invalid_argument&) {
    invalid_volume_pointer = true;
  }
  ok &= invalid_volume_pointer;
  allocator.Deallocate(volume_output);
  volume_state.r3 = 7;
  set_sound_volume(globals, &volume_state);

  // Return the second C-stack argument directly.
  put16(code, 0, 0x202f);
  put16(code, 2, 8);
  put16(code, 4, 0x4e75);
  ok &= invoke(13, 0) == 0;
  ok &= invoke(13, 0x12345678) == 0x12345678;
  put16(code, 2, 4);
  ok &= invoke(0x1234000d, 0) == 0x1234000d;

  // Pascal doubleback callbacks receive the second argument closest to the return address.
  rd->routineRecords[0].procInfo.Set(0x3c0);
  put16(code, 2, 4);
  ok &= invoke(0x1234000d, 0x5678000e) == 0x5678000e;
  put16(code, 2, 8);
  ok &= invoke(0x1234000d, 0x5678000e) == 0x1234000d;
  rd->routineRecords[0].procInfo.Set(0x3f1);

  // Mapped device and sound-buffer addresses must not be treated as sentinels.
  constexpr uint32_t mappedAddress = 0x80008000;
  if (memory.any_mapped(mappedAddress, 0x2000) ||
      !memory.map(mappedAddress, 0x2000, GuestMemory::kRead | GuestMemory::kWrite)) {
    std::fprintf(stderr, "cannot map test device memory\n");
    return 1;
  }
  auto read_low_memory_long = [&](uint16_t address) {
    put16(code, 0, 0x2038);
    put16(code, 2, address);
    put16(code, 4, 0x4e75);
    return invoke(0, 0);
  };
  const uint32_t initialVia = read_low_memory_long(0x01d4);
  const uint32_t initialSoundBase = read_low_memory_long(0x0266);
  put16(code, 0, 0x21fc);
  put32(code, 2, mappedAddress);
  put16(code, 6, 0x01d4);
  put16(code, 8, 0x21fc);
  put32(code, 10, mappedAddress);
  put16(code, 14, 0x0266);
  put16(code, 16, 0x7000);
  put16(code, 18, 0x4e75);
  invoke(0, 0);
  ok &= read_low_memory_long(0x01d4) == mappedAddress;
  ok &= read_low_memory_long(0x0266) == mappedAddress;
  memory.unmap(mappedAddress, 0x2000);
  ok &= read_low_memory_long(0x01d4) == initialVia;
  ok &= read_low_memory_long(0x0266) == initialSoundBase;

  auto* data = allocator.Allocate(Common::AllocationDetails("mapped test data", 7), 7);
  const uint32_t data_address = allocator.ToIntPtr(data);
  data[0] = 0x39;
  put16(code, 0, 0x206f);
  put16(code, 2, 8);
  put16(code, 4, 0x7000);
  put16(code, 6, 0x1010);
  put16(code, 8, 0x4e75);
  ok &= invoke(0, data_address & 0x00ffffff) == 0x39;
  // Read a mapped byte outside the logical allocation, without substituting it.
  ok &= invoke(0, data_address + 7) == 0;
  memory.w8(data_address + 7, 0x5a);
  ok &= invoke(0, data_address + 7) == 0x5a;
  auto* handle = allocator.Allocate(Common::AllocationDetails("test handle", 4), 4);
  put32(handle, 0, data_address);
  PPCVM::MachineState handle_state{};
  handle_state.r3 = allocator.ToIntPtr(handle);
  get_handle_size(globals, &handle_state);
  ok &= handle_state.r3 == 7;
  allocator.Deallocate(static_cast<void*>(handle));
  put16(code, 4, 0x10bc);
  put16(code, 6, 0x00c7);
  invoke(0, data_address + 7);
  ok &= memory.r8(data_address + 7) == 0xc7;
  allocator.Deallocate(static_cast<void*>(data));
  put16(code, 4, 0x7000);
  put16(code, 6, 0x1010);
  const uint32_t invalid = allocator.CreateInvalidAddress(
      Common::AllocationDetails("unmapped test address", 4));
  bool rejected_unmapped = false;
  try {
    invoke(0, invalid + 7);
  } catch (const std::runtime_error&) {
    rejected_unmapped = true;
  }
  ok &= rejected_unmapped;

  constexpr uint32_t alias = 0x005fd020;
  constexpr uint32_t firstAliasPage = 0x015fd000;
  constexpr uint32_t secondAliasPage = 0x025fd000;
  constexpr uint32_t aliasPageSize = 0x4000;
  if (memory.any_mapped(firstAliasPage, aliasPageSize) ||
      memory.any_mapped(secondAliasPage, aliasPageSize) ||
      !memory.map(firstAliasPage, aliasPageSize, GuestMemory::kRead | GuestMemory::kWrite) ||
      !memory.map(secondAliasPage, aliasPageSize, GuestMemory::kRead | GuestMemory::kWrite))
    return 1;
  memory.w16(firstAliasPage + 0x20, 0x1234);
  memory.w16(secondAliasPage + 0x20, 0x5678);
  put16(code, 0, 0x247c);  // movea.l #alias,a2
  put32(code, 2, alias);
  put16(code, 6, 0x301a);  // move.w (a2)+,d0
  put16(code, 8, 0x4e75);
  bool rejected_alias = false;
  try {
    invoke(0, 0);
  } catch (const std::runtime_error& fault) {
    rejected_alias = std::strstr(fault.what(), "0x005fd020") &&
        std::strstr(fault.what(), "A2=0x005fd");
  }
  ok &= rejected_alias;
  memory.unmap(secondAliasPage, aliasPageSize);
  ok &= invoke(0, 0) == 0x1234;
  memory.unmap(firstAliasPage, aliasPageSize);

  // Install a task that counts VBLs and reschedules itself.
  const uint32_t task_address = code_address + 0x40;
  put16(code, 0, 0x207c);
  put32(code, 2, task_address);
  put16(code, 6, 0xa033);
  put16(code, 8, 0x7001);
  put16(code, 10, 0x4e75);
  put16(code, 0x20, 0x52a8);
  put16(code, 0x22, 14);
  put16(code, 0x24, 0x317c);
  put16(code, 0x26, 1);
  put16(code, 0x28, 10);
  put16(code, 0x2a, 0x4e75);
  put16(code, 0x44, 1);
  put32(code, 0x46, code_address + 0x20);
  put16(code, 0x4a, 1);
  ok &= invoke(0, 1) == 1;
  PPCVM::MachineState state{};
  service(globals, &state);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  service(globals, &state);
  ok &= get32(code, 0x4e) != 0;

  const uint32_t callbacks_before_delay = get32(code, 0x4e);
  tick_count(globals, &tick_state);
  const uint32_t start_ticks = tick_state.r3;
  delay_state = {};
  delay_state.r3 = 4;
  delay_state.r4 = final_address;
  delay_state.r17 = 0x13579bdf;
  delay(globals, &delay_state);
  tick_count(globals, &tick_state);
  const uint32_t result_ticks = get32(final_ticks, 1);
  if (result_ticks - start_ticks < 4 ||
      result_ticks - start_ticks > tick_state.r3 - start_ticks ||
      delay_state.r17 != 0x13579bdf ||
      get32(code, 0x4e) <= callbacks_before_delay) {
    std::fprintf(stderr, "Delay failed to wait or service VBL tasks\n");
    ok = false;
  }

  auto* native_call = static_cast<Common::Allocator&>(allocator)
      .Allocate<PPCVM::Execution::NativeCall>(
          "VBL native boundary test",
          *reinterpret_cast<PPCVM::Execution::NativeCallback*>(bit_and));
  native_call->BeforeCall = before_native_call;
  PPCVM::MachineState drawing_state{};
  PPCVM::Execution::Interpreter drawing_interpreter(allocator, drawing_state);
  drawing_state.r2 = allocator.ToIntPtr(globals);
  drawing_state.r3 = 0xf0f0aa55;
  drawing_state.r4 = 0x8ff033cc;
  drawing_state.r17 = 0x13579bdf;
  drawing_state.fpr[1] = 3.25;
  drawing_state.lr = allocator.ToIntPtr(drawing_interpreter.GetEndAddress());
  const auto expected_state = drawing_state;
  const uint32_t first_tick = get32(code, 0x4e);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(120);
  do {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    drawing_interpreter.Execute(reinterpret_cast<const Common::UInt32*>(native_call));
  } while (std::chrono::steady_clock::now() < deadline);
  if (get32(code, 0x4e) < first_tick + 4 || drawing_state.r3 != 0x80f02244) {
    std::fprintf(stderr, "VBL native boundary stalled callbacks or changed the call result\n");
    ok = false;
  }
  drawing_state.r3 = expected_state.r3;
  if (std::memcmp(&drawing_state, &expected_state, sizeof(drawing_state)) != 0) {
    std::fprintf(stderr, "VBL native boundary changed the interrupted PPC state\n");
    ok = false;
  }
  allocator.Deallocate(static_cast<void*>(native_call));
  allocator.Deallocate(static_cast<void*>(final_ticks));

  put16(code, 0, 0x202f);
  put16(code, 2, 8);
  put16(code, 4, 0x4e75);
  ok &= invoke(4, 0) == 0;
  ok &= invoke(4, 0x12345678) == 0x12345678;
  ok &= invoke_raw(0x3c0, 4, 0x12345678) == 4;
  if (!ok) std::fprintf(stderr, "Mixed Mode callback arguments or results were changed\n");

  unload(globals);
  ok &= !allocator.GetDetails(set_rect) && !allocator.GetDetails(offset_rect) &&
        !allocator.GetDetails(unimplemented);
  allocator.Deallocate(static_cast<void*>(descriptor));
  allocator.Deallocate(static_cast<void*>(code));
  dlclose(library);
  return ok ? 0 : 1;
}
