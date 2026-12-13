#include "classic-runtime-support.h"
#include "classic-runtime-tests.h"
#include <ctime>

int main() {
  if (monochrome_bitmap_test() != 0 || dialog_backend_test() != 0 ||
      port_size_test() != 0 || pixel_pattern_test() != 0 ||
      new_control_test() != 0 || new_window_test() != 0) return 1;
  if (dialog_residency_hints_test() != 0 || new_dialog_test() != 0) return 1;
  if (alert_trace_test() != 0) return 1;
  if (grow_zone_test() != 0) return 1;
  if (resource_disk_size_test() != 0) return 1;
  if (resource_attributes_test() != 0) return 1;
  if (open_df_directory_test() != 0) return 1;
  if (memory_reservation_test() != 0) return 1;
  if (application_limit_test() != 0) return 1;
  if (os_trap_patching_test() != 0) return 1;
  Bytes callback_memory(0x10000);
  const Bytes callback_code = words({0x202f, 4, 0xd0af, 8, 0x4e75});
  std::copy(callback_code.begin(), callback_code.end(), callback_memory.begin() + 0x3000);
  Classic68kMemory callback_bridge;
  callback_bridge.valid = [&](uint32_t address, uint32_t size) {
    return static_cast<uint64_t>(address) + size <= callback_memory.size();
  };
  callback_bridge.read = [&](uint32_t address) { return callback_memory[address]; };
  callback_bridge.write = [&](uint32_t address, uint8_t value) {
    callback_memory[address] = value;
  };
  callback_bridge.mixed_mode_ppc_target_valid = [](uint32_t address) {
    return address == 0x4100;
  };
  const std::vector<uint32_t> callback_arguments{12, 30};
  uint32_t callback_result = 0;
  std::string callback_error;
  if (!run_classic68k_callback(0x3000, 0x8000, callback_arguments, callback_bridge,
                               callback_result, callback_error) ||
      callback_result != 42) return 16;
  const Bytes long_callback = words({
      0x203c, 0x0009, 0x27c0, // move.l #600000,d0
      0x5380, 0x66fc,         // subq.l #1,d0; bne.s
      0x702a, 0x4e75});
  std::copy(long_callback.begin(), long_callback.end(), callback_memory.begin() + 0x3a00);
  const std::vector<uint32_t> one_argument{7};
  const std::vector<uint32_t> other_selector{3, 0};
  for (const auto& args : {one_argument, other_selector}) {
    if (!run_classic68k_callback(0x3a00, 0x8000, args, callback_bridge,
                                 callback_result, callback_error) ||
        callback_result != 42) return 44;
  }
  const Bytes runaway_callback = words({0x60fe});
  std::copy(runaway_callback.begin(), runaway_callback.end(),
            callback_memory.begin() + 0x3a00);
  if (run_classic68k_callback(0x3a00, 0x8000, other_selector, callback_bridge,
                             callback_result, callback_error) ||
      callback_error != "68k callback instruction limit reached") return 45;
  const Bytes quickdraw_callback = words({
      0x2f3c, 0x0000, 0x5000,
      0x3f3c, 10, 0x3f3c, 20, 0x3f3c, 30, 0x3f3c, 40,
      0xa8a7,
      0x2f3c, 0x0000, 0x5000,
      0x3f3c, 3, 0x3f3c, 0xfffe,
      0x4eb9, 0xff00, 0xa8a8,
      0x702a, 0x4e75});
  std::copy(quickdraw_callback.begin(), quickdraw_callback.end(),
            callback_memory.begin() + 0x3600);
  const std::vector<uint32_t> no_quickdraw_arguments;
  if (!run_classic68k_callback(0x3600, 0x8000, no_quickdraw_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 42 || r16(callback_memory, 0x5000) != 18 ||
      r16(callback_memory, 0x5002) != 13 || r16(callback_memory, 0x5004) != 38 ||
      r16(callback_memory, 0x5006) != 33) {
    std::fprintf(stderr, "68k callback QuickDraw geometry failed: %s\n",
                 callback_error.c_str());
    return 31;
  }
  const Bytes invalid_rect_callback = words({
      0x2f3c, 0x0000, 0xfffe,
      0x3f3c, 0, 0x3f3c, 0, 0x3f3c, 1, 0x3f3c, 1,
      0xa8a7, 0x4e75});
  std::copy(invalid_rect_callback.begin(), invalid_rect_callback.end(),
            callback_memory.begin() + 0x3680);
  if (run_classic68k_callback(0x3680, 0x8000, no_quickdraw_arguments,
                              callback_bridge, callback_result, callback_error) ||
      callback_error != "68k callback SetRect failed") return 32;
  const Bytes wdef = words({
      0x206f, 10, 0x30af, 14, 0x316f, 8, 2,
      0x4267, 0x2f2f, 6, 0x2f3c, 0, 0x5400, 0xa8e8,
      0x7000, 0x101f, 0x5280, 0x2f40, 16, 0x4e74, 12});
  std::copy(wdef.begin(), wdef.end(), callback_memory.begin() + 0x3700);
  w32(callback_memory, 0x5400, 0x5410);
  w16(callback_memory, 0x5410, 10);
  w16(callback_memory, 0x5412, 20);
  w16(callback_memory, 0x5414, 10);
  w16(callback_memory, 0x5416, 40);
  w16(callback_memory, 0x5418, 30);
  for (const auto& [h, expected] : {std::pair{29u, 2u}, std::pair{30u, 1u}}) {
    if (!run_classic68k_wdef_hit(0x3700, 0x8000, callback_bridge, 12, 0x5500,
                                (20u << 16) | h, 0, 0, callback_result, callback_error) ||
        callback_result != expected || r16(callback_memory, 0x5500) != 12 ||
        r16(callback_memory, 0x5502) != 1) {
      std::fprintf(stderr, "68k WDEF Pascal call failed: %s\n", callback_error.c_str());
      return 33;
    }
  }
  w16(callback_memory, 0x3780, 0x4e75);
  if (run_classic68k_wdef_hit(0x3780, 0x8000, callback_bridge, 0, 0x5500,
                             0, 0, 0, callback_result, callback_error) ||
      callback_error != "68k WDEF did not return with a Pascal stack") return 34;
  const Bytes shape = words({
      0x2f3c, 0, 0x5400, 0x2f3c, 0, 0x5600, 0xa8df, 0x4e74, 12});
  std::copy(shape.begin(), shape.end(), callback_memory.begin() + 0x3780);
  w16(callback_memory, 0x5600, 10);
  w16(callback_memory, 0x5602, 15);
  w16(callback_memory, 0x5604, 25);
  w16(callback_memory, 0x5606, 40);
  const std::array regions{Classic68kWDefRegion{0x5400, 0x5410, 10},
                           Classic68kWDefRegion{0x5420, 0x5430, 10}};
  if (!run_classic68k_wdef_shape(0x3780, 0x8000, callback_bridge, 0, 0x5500,
                                  0, 0, regions, callback_error) ||
      r16(callback_memory, 0x5410) != 10 ||
      !std::equal(callback_memory.begin() + 0x5600, callback_memory.begin() + 0x5608,
                  callback_memory.begin() + 0x5412)) {
    std::fprintf(stderr, "68k WDEF shape calculation failed: %s\n", callback_error.c_str());
    return 35;
  }
  const Bytes draw = words({
      0x2f3c, 0, 0x5700, 0xa873,
      0x42a7, 0x2f3c, 0, 0x3800, 0x2f3c, 0, 0x5600, 0x42a7,
      0xabca, 0x4e74, 12});
  const Bytes draw_device = words({
      0x0c6f, 1, 14, 0x6606, 0x2f2f, 4, 0xa8a1, 0x4e74, 12});
  std::copy(draw.begin(), draw.end(), callback_memory.begin() + 0x3780);
  std::copy(draw_device.begin(), draw_device.end(), callback_memory.begin() + 0x3800);
  w16(callback_memory, 0x5600, -2);
  w16(callback_memory, 0x5602, 1);
  w16(callback_memory, 0x5604, 2);
  w16(callback_memory, 0x5606, 4);
  std::array<uint32_t, 16> frame{};
  const Classic68kWDefCanvas canvas{0, -1, 4, 3, 4, frame, 0x5700};
  if (!run_classic68k_wdef_draw(0x3780, 0x8000, callback_bridge, 0, 0x5500,
                                canvas, callback_error) ||
      frame != std::array<uint32_t, 16>{0,0xff000000,0,0xff000000,
          0,0xff000000,0,0xff000000, 0,0xff000000,0xff000000,0xff000000, 0,0,0,0}) {
    std::fprintf(stderr, "68k WDEF drawing failed: %s\n", callback_error.c_str());
    return 36;
  }
  const Bytes callback_mixed_mode_code = words({0x202f, 4, 0x4e75});
  std::copy(callback_mixed_mode_code.begin(), callback_mixed_mode_code.end(),
            callback_memory.begin() + 0x4100);
  w16(callback_memory, 0x4000, 0xaafe);
  callback_memory[0x4002] = 7;
  w32(callback_memory, 0x400c, 0x000003f1);
  callback_memory[0x4011] = 0;
  w16(callback_memory, 0x4012, 0);
  w32(callback_memory, 0x4014, 0x4100);
  const std::vector<uint32_t> mixed_mode_arguments{42};
  if (!run_classic68k_callback(0x4000, 0x8000, mixed_mode_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 42) return 25;
  callback_memory[0x4011] = 1;
  callback_bridge.call_mixed_mode_ppc = {};
  if (run_classic68k_callback(0x4000, 0x8000, mixed_mode_arguments,
                              callback_bridge, callback_result, callback_error) ||
      callback_error.find("Mixed Mode ISA 1") == std::string::npos ||
      callback_error.find("routine=0x00004100") == std::string::npos) return 26;
  callback_memory[0x4002] = 7;
  w32(callback_memory, 0x400c, 0x000000c1);
  w16(callback_memory, 0x4012, 4);
  w32(callback_memory, 0x4014, 0x4100);
  uint32_t dispatched_argument = 0;
  uint32_t expected_routine_flags = 4;
  callback_bridge.call_mixed_mode_ppc =
      [&](uint32_t proc_info, uint32_t routine_flags, uint32_t routine,
          std::span<const uint32_t> arguments, uint32_t& result,
          std::string& error) {
        if (proc_info != 0xc1 || routine_flags != expected_routine_flags ||
            routine != 0x4100 || arguments.size() != 1) {
          error = "unexpected PPC callback descriptor";
          return false;
        }
        dispatched_argument = arguments[0];
        result = 0;
        return true;
      };
  const std::vector<uint32_t> ppc_callback_arguments{0x12345678};
  if (!run_classic68k_callback(0x4000, 0x8000, ppc_callback_arguments,
                                   callback_bridge, callback_result, callback_error)) {
        std::fprintf(stderr, "PPC Mixed Mode callback failed: %s\n",
                     callback_error.c_str());
        return 27;
      }
      if (dispatched_argument != 0x12345678) {
        std::fprintf(stderr, "PPC Mixed Mode callback argument was 0x%08x\n",
                     dispatched_argument);
        return 28;
      }
  expected_routine_flags = 0x00040006;
  w32(callback_memory, 0x4012, expected_routine_flags);
  w32(callback_memory, 0x4016, 0x4100);
  if (!run_classic68k_callback(0x4000, 0x8000, ppc_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      dispatched_argument != 0x12345678) {
    std::fprintf(stderr, "Classix 22-byte PPC Mixed Mode callback failed: %s\n",
                 callback_error.c_str());
    return 29;
  }
  constexpr uint32_t multi_record_descriptor = 0x5000;
  constexpr uint32_t first_record = multi_record_descriptor + 12;
  constexpr uint32_t second_record = first_record + 22;
  w16(callback_memory, multi_record_descriptor, 0xaafe);
  w16(callback_memory, multi_record_descriptor + 10, 1);
  w32(callback_memory, first_record, 0x000000c1);
  callback_memory[first_record + 5] = 1;
  w32(callback_memory, first_record + 6, 0x00040006);
  w32(callback_memory, first_record + 10, 0x4200);
  w32(callback_memory, second_record, 0x000000c1);
  callback_memory[second_record + 5] = 1;
  w32(callback_memory, second_record + 6, 0x00040006);
  w32(callback_memory, second_record + 10, 0x4100);
  dispatched_argument = 0;
  if (!run_classic68k_callback(multi_record_descriptor, 0x8000,
                               ppc_callback_arguments, callback_bridge,
                               callback_result, callback_error) ||
      dispatched_argument != 0x12345678) {
    std::fprintf(stderr, "Mapped PPC Mixed Mode record was not selected: %s\n",
                 callback_error.c_str());
    return 30;
  }
  callback_memory[0x4011] = 0;
  const Bytes callback_trap_code = words({0x7004, 0xa11e, 0x2008, 0x4e75});
  std::copy(callback_trap_code.begin(), callback_trap_code.end(),
            callback_memory.begin() + 0x3100);
  const std::vector<uint32_t> no_callback_arguments;
  constexpr uint32_t high_code_base = 0x01165000;
  constexpr uint32_t high_stack_base = 0x01589000;
  Bytes high_code = words({0x702a, 0x4e75});
  Bytes high_stack(0x1000);
  Classic68kMemory high_bridge;
  const auto in_range = [](uint32_t address, uint32_t size, uint32_t base,
                           size_t length) {
    return address >= base &&
           static_cast<uint64_t>(address) + size <=
               static_cast<uint64_t>(base) + length;
  };
  high_bridge.valid = [&](uint32_t address, uint32_t size) {
    return in_range(address, size, high_code_base, high_code.size()) ||
           in_range(address, size, high_stack_base, high_stack.size());
  };
  high_bridge.read = [&](uint32_t address) {
    if (address >= high_code_base &&
        address < high_code_base + high_code.size())
      return high_code[address - high_code_base];
    return high_stack[address - high_stack_base];
  };
  high_bridge.write = [&](uint32_t address, uint8_t value) {
    if (address >= high_code_base &&
        address < high_code_base + high_code.size())
      high_code[address - high_code_base] = value;
    else
      high_stack[address - high_stack_base] = value;
  };
  if (!run_classic68k_callback(high_code_base, high_stack_base + high_stack.size(),
                               no_callback_arguments, high_bridge, callback_result,
                               callback_error) ||
      callback_result != 42) return 22;
  callback_bridge.new_pointer = [](uint32_t size, bool clear, bool system,
                                   uint32_t& address) {
    if (size != 4 || clear || system) return -108;
    address = 0x5000;
    return 0;
  };
  if (!run_classic68k_callback(0x3100, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0x5000) return 17;
  const Bytes callback_get_trap_code = words({0x303c, 0xa8fe, 0xa746, 0x2008, 0x4e75});
  std::copy(callback_get_trap_code.begin(), callback_get_trap_code.end(),
            callback_memory.begin() + 0x3200);
  callback_bridge.get_trap_address = [](uint32_t number) {
    return 0xff000000u | classic68k_toolbox_trap_opcode(number);
  };
  if (!run_classic68k_callback(0x3200, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0xff00a8fe) return 18;
  const Bytes callback_vbl_code = words({0x207c, 0x0000, 0x3500, 0xa033, 0x4e75});
  std::copy(callback_vbl_code.begin(), callback_vbl_code.end(),
            callback_memory.begin() + 0x3300);
  w16(callback_memory, 0x3504, 1);
  w32(callback_memory, 0x3506, 0x3600);
  w16(callback_memory, 0x350c, 0);
  w16(callback_memory, 0x3600, 0x4e75);
  w32(callback_memory, 0x162, 0x80008000);
  w32(callback_memory, 0x166, 0x80008000);
  if (!run_classic68k_callback(0x3300, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0xffffffff ||
      r32(callback_memory, 0x162) != 0x80008000 ||
      r32(callback_memory, 0x166) != 0x80008000) return 19;
  w32(callback_memory, 0x162, 0);
  w32(callback_memory, 0x166, 0);
  if (!run_classic68k_callback(0x3300, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0 || r32(callback_memory, 0x162) != 0x2210 ||
      r32(callback_memory, 0x166) != 0x3500 ||
      r32(callback_memory, 0x2210) != 0x3500 ||
      r32(callback_memory, 0x3500) != 0) return 19;
  const Bytes callback_vbl_tick_code = words({
    0x2008, 0x2140, 0x0020, // save a0 at 32(a0)
    0x200c, 0x2140, 0x0024, // save a4 at 36(a0)
    0x200d, 0x2140, 0x0028, // save a5 at 40(a0)
    0x317c, 1, 10, 0x4e75 // keep the VBL task installed
  });
  std::copy(callback_vbl_tick_code.begin(), callback_vbl_tick_code.end(),
            callback_memory.begin() + 0x3700);
  w32(callback_memory, 0x3506, 0x3700);
  w16(callback_memory, 0x350a, 2);
  w32(callback_memory, 0x162, 0x3500);
  w32(callback_memory, 0x3500, 0x2210);
  w32(callback_memory, 0x2210, 0);
  w32(callback_memory, 0x166, 0x2210);
  callback_bridge.new_pointer = [](uint32_t, bool, bool, uint32_t& address) {
    address = 0x7000;
    return 0;
  };
  callback_bridge.pointer_operation = [](uint32_t, bool) { return 0; };
  callback_bridge.vbl_task_context = [](uint32_t task, uint32_t& a4, uint32_t& a5) {
    if (task == 0x3500) {
      a4 = 0x12345678;
      a5 = 0x87654321;
    }
  };
  w32(callback_memory, 0x16a, 100);
  if (!run_classic68k_vbl_tick(callback_bridge, callback_error) ||
      r32(callback_memory, 0x16a) != 101 ||
      r16(callback_memory, 0x350a) != 1 ||
      r32(callback_memory, 0x3520) != 0 ||
      r32(callback_memory, 0x3524) != 0 ||
      r32(callback_memory, 0x3528) != 0) return 22;
  if (!run_classic68k_vbl_tick(callback_bridge, callback_error) ||
      r32(callback_memory, 0x16a) != 102 ||
      r16(callback_memory, 0x350a) != 1 ||
      r32(callback_memory, 0x3520) != 0x3500 ||
      r32(callback_memory, 0x3524) != 0x12345678 ||
      r32(callback_memory, 0x3528) != 0x87654321) return 23;
  {
    // Both tasks are due. The first removes its sibling and itself before returning.
    Bytes memory = callback_memory;
    const Bytes remove_tasks = words({
        0x207c, 0, 0x3540, 0xa034, 0x207c, 0, 0x3500, 0xa034, 0x4e75});
    std::copy(remove_tasks.begin(), remove_tasks.end(), memory.begin() + 0x3700);
    w32(memory, 0x3500, 0x3540);
    w32(memory, 0x3540, 0x2210);
    w16(memory, 0x3544, 1);
    w32(memory, 0x3546, 0x3600);
    w16(memory, 0x354a, 1);
    Classic68kMemory removing_bridge = callback_bridge;
    std::vector<uint32_t> removed;
    removing_bridge.vbl_task_removed = [&](uint32_t task) { removed.push_back(task); };
    bool read_removed_task = false;
    removing_bridge.read = [&](uint32_t address) {
      for (uint32_t task : removed)
        if (address >= task && address - task < 14) read_removed_task = true;
      return memory[address];
    };
    removing_bridge.write = [&](uint32_t address, uint8_t value) { memory[address] = value; };
    if (!run_classic68k_vbl_tick(removing_bridge, callback_error) ||
        removed != std::vector<uint32_t>{0x3540, 0x3500} || read_removed_task) {
      std::fprintf(stderr, "Mixed Mode VBL accessed a task after VRemove\n");
      return 23;
    }
  }
  const Bytes callback_resource_code = words({
    0x42a7,                 // clr.l -(sp): Pascal result slot
    0x4879, 0x5445, 0x5354, // pea #'TEST'
    0x3f3c, 0x1234,         // move.w #$1234,-(sp)
    0xa9a0, 0x201f, 0x4e75 // GetResource; move.l (sp)+,d0; rts
  });
  std::copy(callback_resource_code.begin(), callback_resource_code.end(),
            callback_memory.begin() + 0x3400);
  uint32_t requested_type = 0;
  uint16_t requested_id = 0;
  callback_bridge.get_resource = [&](uint32_t type, uint16_t id) {
    requested_type = type;
    requested_id = id;
    return 0x6000;
  };
  if (!run_classic68k_callback(0x3400, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0x6000 || requested_type != 0x54455354 ||
      requested_id != 0x1234) return 20;
  const Bytes callback_resource_stub_code = words({
    0x2f3c, 0xffff, 0xffff, // Nonzero Pascal result slot
    0x4879, 0x5445, 0x5354,
    0x3f3c, 0x1235,
    0x4eb9, 0xff00, 0xa9a0, // jsr GetResource stub
    0x201f, 0x4e75
  });
  std::copy(callback_resource_stub_code.begin(), callback_resource_stub_code.end(),
            callback_memory.begin() + 0x3400);
  callback_bridge.get_resource = [&](uint32_t type, uint16_t id) {
    requested_type = type;
    requested_id = id;
    return 0;
  };
  if (!run_classic68k_callback(0x3400, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0 || requested_type != 0x54455354 ||
      requested_id != 0x1235 || r16(callback_memory, 0xa60) != uint16_t(-192))
    return 20;
  const Bytes callback_detach_code = words({
    0x207c, 0, 0x6000,       // movea.l #$6000,a0
    0x2f08, 0x2f08, 0xa992,  // Save the handle and pass it to DetachResource
    0x205f, 0xa04a,           // Restore the handle and call HNoPurge
    0x2050, 0x2010, 0x4e75   // Dereference the detached handle and read its data
  });
  std::copy(callback_detach_code.begin(), callback_detach_code.end(),
            callback_memory.begin() + 0x3400);
  w32(callback_memory, 0x6000, 0x6010);
  w32(callback_memory, 0x6010, 0x12345678);
  w16(callback_memory, 0x220, 0xffff);
  uint32_t detached_handle = 0;
  callback_bridge.detach_resource = [&](uint32_t handle) {
    detached_handle = handle;
    return handle == 0x6000 ? 0 : -192;
  };
  if (!run_classic68k_callback(0x3400, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      detached_handle != 0x6000 || callback_result != 0x12345678 ||
      r16(callback_memory, 0xa60) != 0 || r16(callback_memory, 0x220) != 0)
    return 20;
  const Bytes callback_handle_code = words({
    0x207c, 0x0000, 0x6000, 0xa064, 0xa029, 0xa025, // MoveHHi, HLock, GetHandleSize
    0x2200, 0x2050, 0xa055, 0xa128, 0xa02a, 0xa023, // Save size; strip, recover, unlock, dispose
    0x4a80, 0x6602, 0x2001, 0x4e75
  });
  std::copy(callback_handle_code.begin(), callback_handle_code.end(),
            callback_memory.begin() + 0x3440);
  uint32_t disposed_handle = 0;
  callback_bridge.handle_size = [](uint32_t data) { return data == 0x6010 ? 44 : -111; };
  callback_bridge.recover_handle = [](uint32_t data) -> uint32_t {
    return data == 0x6010 ? 0x6000 : 0;
  };
  callback_bridge.dispose_handle = [&](uint32_t handle) {
    disposed_handle = handle;
    return handle == detached_handle ? 0 : -111;
  };
  if (!run_classic68k_callback(0x3440, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      disposed_handle != 0x6000 || callback_result != 44 ||
      r16(callback_memory, 0x220) != 0)
    return 40;
  const Bytes callback_invalid_recovery = words({
    0x207c, 0x0000, 0x6011, 0xa128, 0x4e75
  });
  std::copy(callback_invalid_recovery.begin(), callback_invalid_recovery.end(),
            callback_memory.begin() + 0x3480);
  if (!run_classic68k_callback(0x3480, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != static_cast<uint32_t>(-111) ||
      r16(callback_memory, 0x220) != static_cast<uint16_t>(-111))
    return 41;
  const Bytes callback_strip_address = words({
    0x207c, 0x0115, 0x0dd8, 0xa055, 0x2008, 0x4e75
  });
  std::copy(callback_strip_address.begin(), callback_strip_address.end(),
            callback_memory.begin() + 0x34a0);
  if (!run_classic68k_callback(0x34a0, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0x01150dd8)
    return 42;
  const uint32_t memory_end = callback_memory.size();
  for (const uint16_t opcode : {0x1080, 0x3010}) {
    const Bytes callback_invalid_access = words({opcode, 0x4e75});
    std::copy(callback_invalid_access.begin(), callback_invalid_access.end(),
              callback_memory.begin() + 0x34d0);
    if (run_classic68k_callback(0x34d0, 0x8000, no_callback_arguments,
                                callback_bridge, callback_result, callback_error, memory_end) ||
        callback_error.find("unmapped guest memory") == std::string::npos)
      return 45;
  }
  const Bytes callback_remove_vbl_code = words({0x207c, 0x0000, 0x3500, 0xa034, 0x4e75});
  std::copy(callback_remove_vbl_code.begin(), callback_remove_vbl_code.end(),
            callback_memory.begin() + 0x3320);
  if (!run_classic68k_callback(0x3320, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0 || callback_memory[0x162] != 0 ||
      callback_memory[0x166] != 0 || callback_memory[0x3500] != 0) return 21;
  w32(callback_memory, 0x162, 0);
  w32(callback_memory, 0x166, 0);
  if (!run_classic68k_callback(0x3300, 0x8000, no_callback_arguments,
                               callback_bridge, callback_result, callback_error) ||
      callback_result != 0 || r32(callback_memory, 0x162) != 0x2210 ||
      r32(callback_memory, 0x166) != 0x3500 ||
      r32(callback_memory, 0x2210) != 0x3500 ||
      r32(callback_memory, 0x3500) != 0) return 24;

  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 32); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 16, 0); w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 24, 0); w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  const Bytes first = words({
    0, 1,                          // segment header: first entry, number of entries
    0x2b7c, 0x1122, 0x3344, 0xfff8,  // move.l #0x11223344,-8(a5)
    0x41ed, 0xfff8,                // lea -8(a5),a0
    0x43ed, 0xfffc,                // lea -4(a5),a1
    0x7004, 0xa02e,                // moveq #4,d0; BlockMove
    0x222d, 0xfffc,                // move.l -4(a5),d1
    0x0c81, 0x1122, 0x3344,        // cmpi.l #0x11223344,d1
    0x660e,                        // bne fail
    0x4ead, 0x002a,                // jsr second jump-table entry
    0x0c81, 0, 42,                 // cmpi.l #42,d1
    0x6602,                        // bne fail
    0xa9f4,                        // ExitToShell
    0xafff                         // fail: unsupported trap
  });
  const Bytes second = words({8, 1, 0x722a, 0x4e75});
  {
    struct FullscreenQuickDraw final : TextQuickDraw {
      std::vector<bool> states;
      bool set_fullscreen(bool value) override { states.push_back(value); return true; }
    } quickdraw;
    Bytes code = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
                         0x42a7, 0x3f3c, 100, 0x2f3c, 0, 0,
                         0x2f3c, 0xffff, 0xffff, 0xa9bd,
                         0x201f, 0x6602, 0xafff, 0x23c0, 0x00e8, 0x0020});
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto wait = [&] {
      emit({0x558f, 0x3f3c, 0, 0x2f3c, 0, 0x4900,
            0x2f3c, 0, 3, 0x2f3c, 0, 0, 0xa860, 0x101f});
    };
    auto place = [&](unsigned h, unsigned v, unsigned width, unsigned height) {
      emit({0x2f39, 0x00e8, 0x0020, 0x3f3c, h, 0x3f3c, v, 0x1f3c, 1, 0xa91b,
            0x2f39, 0x00e8, 0x0020, 0x3f3c, width, 0x3f3c, height, 0x1f3c, 1, 0xa91d});
      wait();
    };
    place(0, 0, 640, 480);
    place(52, 36, 536, 408);
    place(0, 0, 640, 480);
    emit({0x2f39, 0x00e8, 0x0020, 0xa916});
    wait();
    emit({0xa9f4});
    Bytes wind(27);
    w16(wind, 0, 40); w16(wind, 2, 50); w16(wind, 4, 140); w16(wind, 6, 200);
    wind[10] = wind[12] = 1;
    const int result = run(zero, code, second, 1000000, {{0x57494e44, 100, wind}},
                           nullptr, {}, nullptr, {}, &quickdraw);
    if (result || quickdraw.states != std::vector<bool>{true, false, true, false}) {
      std::fprintf(stderr, "68k desktop fullscreen transitions failed: result %d, states %zu\n",
                   result, quickdraw.states.size());
      return 1;
    }
  }
  for (bool indirect : {false, true}) {
    Bytes code = words({0,1,0x486d,0xffc0,0xa86e,0xa8fe,0xa912,0xa930,0xa9cc,
                        0x42a7,0xa97b,0x3f3c,0x1357});
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto call = [&](unsigned trap) {
      if (indirect) emit({0x303c,trap,0xa746,0x4e90});
      else emit({trap});
    };
    auto create = [&]() {
      emit({0x598f,0x3f3c,1234,0x42a7,0x2f3c,0xffff,0xffff});
      call(0xa97c);
    };
    auto get_text = [&](unsigned push_window) {
      emit({push_window,0x3f3c,1,0x4878,0x4800,0x4878,0x4804,0x4878,0x4808});
      call(0xa98d);
    };
    create(); emit({0x265f,0x200b,0x6602,0xafff});
    create(); emit({0x285f,0x200c,0x6602,0xafff});
    get_text(0x2f0b);
    emit({0x2a39,0,0x4804,0x2f05,0x4878,0x4820}); call(0xa990);
    emit({0x0c79,0x034f,0,0x4820,0x6702,0xafff,
          0x23fc,0x0354,0x776f,0,0x4830,0x2f05,0x4878,0x4830});
    call(0xa98f);
    get_text(0x2f0c);
    emit({0xbab9,0,0x4804,0x6602,0xafff,0x2f39,0,0x4804,0x4878,0x4820});
    call(0xa990);
    emit({0x0c79,0x034f,0,0x4820,0x6702,0xafff,0x2f05,0x4878,0x4820});
    call(0xa990);
    emit({0x0c79,0x0354,0,0x4820,0x6702,0xafff,0x2f0b}); call(0xa983);
    emit({0x2f0c}); call(0xa983);
    emit({0x301f,0x0c40,0x1357,0x6702,0xafff,0xa9f4});
    const Bytes dlog = words({20,20,100,200,1,0,0,0,0,5678,0});
    const Bytes ditl = words({0,0,0,2,2,20,80,0x8803,0x4f6e,0x6500});
    TextQuickDraw quickdraw;
    if (run(zero, code, second, 100000,
            {{0x444c4f47,1234,dlog},{0x4449544c,5678,ditl}},
            nullptr, {}, nullptr, {}, &quickdraw) != 0) {
      std::fprintf(stderr, "private dialog item lifecycle failed: indirect=%d\n", indirect);
      return 52;
    }
  }
  if (run(zero, first, second) != 0) return 1;
  for (const unsigned below : {32u, 64u}) {
    Bytes globals_zero = zero;
    w32(globals_zero, 4, below);
    const Bytes globals_startup = words({
      0, 1,
      0x2278, 0x0908,                // movea.l CurStackBase,a1
      0x41ed, (0x10000u - below),    // lea -below(a5),a0
      0xb3c8, 0x6612,                // cmpa.l a0,a1; bne fail
      0x32fc, 0x1234,                // initialize globals through A5
      0xbbc9, 0x66f8,                // cmpa.l a1,a5; bne loop
      0x0c6d, 0x1234, 0xfffe,        // cmpi.w #0x1234,-2(a5)
      0x6602, 0xa9f4, 0xafff
    });
    if (run(globals_zero, globals_startup, second, 200) != 0) {
      std::fprintf(stderr, "68k startup globals initialization failed for %u bytes\n", below);
      return 51;
    }
  }
  for (const bool callable : {false, true}) {
    Bytes printing = words({0, 1, 0x2f3c, 0x1122, 0x3344});
    std::vector<unsigned> printing_failures;
    auto print_emit = [&](unsigned word) {
      printing.push_back(word >> 8);
      printing.push_back(word);
    };
    auto print_call = [&](uint32_t selector) {
      print_emit(0x2f3c); print_emit(selector >> 16); print_emit(selector & 0xffff);
      print_emit(callable ? 0x4e92 : 0xa8fd);
    };
    auto print_check = [&] {
      printing_failures.push_back(printing.size());
      print_emit(0x6600); print_emit(0);
    };
    auto print_error = [&](unsigned expected) {
      print_emit(0x3f3c); print_emit(0xdead);
      print_call(0xba000000);  // PrError
      print_emit(0x301f); print_emit(0x0c40); print_emit(expected);
      print_check();
    };
    if (callable) {
      print_emit(0x303c); print_emit(0xa8fd); print_emit(0xa746); print_emit(0x2448);
    }
    print_call(0xc8000000);  // PrOpen reports that no printer is available
    print_error(128);
    print_emit(0x3f3c); print_emit(0xffce);
    print_call(0xc0000200);  // PrSetError(-50)
    print_call(0xd0000000);  // PrClose preserves PrintErr
    print_error(0xffce);
    print_emit(0x4267); print_call(0xc0000200);
    print_error(0);
    print_call(0xc8000000);
    print_error(128);
    print_emit(0x7078); print_emit(0xa322); print_emit(0x2648); // NewHandleClear(120)
    print_emit(0x2250); print_emit(0x22bc); print_emit(0x1122); print_emit(0x3344);
    print_emit(0x2f0b); print_call(0x20040480); // PrintDefault leaves the record untouched
    print_error(128);
    for (const uint32_t selector : {0x52040498u, 0x2a040484u, 0x32040488u}) {
      print_emit(0x3f3c); print_emit(0xdead); print_emit(0x2f0b);
      print_call(selector); // validation and dialogs report failure/cancellation
      print_emit(0x301f); print_emit(0x4a40); print_check();
      print_error(128);
    }
    print_emit(0x2253); print_emit(0x0c91); print_emit(0x1122); print_emit(0x3344);
    print_check();
    print_emit(0x204b); print_emit(0xa023);
    print_emit(0x201f); print_emit(0x0c80); print_emit(0x1122); print_emit(0x3344);
    print_check();
    print_emit(0xa9f4);
    const unsigned failure = printing.size();
    print_emit(0xafff);
    for (unsigned branch : printing_failures)
      w16(printing, branch + 2, failure - branch - 2);
    if (run(zero, printing, second, 300) != 0) {
      std::fprintf(stderr, "68k Printing Manager ABI failed (callable=%d)\n", callable);
      return 52;
    }
  }
  for (const uint32_t selector : {0xba000000u, 0xc0000200u, 0x20040480u, 0x52040498u}) {
    const Bytes truncated_printing = words({
      0, 1, 0x2e7c, 0x0100, 0, 0x2f3c, selector >> 16, selector & 0xffff, 0xa8fd
    });
    if (run(zero, truncated_printing, second, 20) != 126) return 52;
  }
  if (run(zero, words({0, 1, 0x2f3c, 0xc800, 1, 0xa8fd}), second) != 126) return 52;
  CloseIntegratedPresentation closing_presentation;
  if (run(zero, first, second, 100, {}, nullptr, {}, &closing_presentation) != 0 ||
      closing_presentation.synchronizations != 1 ||
      closing_presentation.close_checks < 2 ||
      closing_presentation.idle_callback_installed) return 46;
  struct PollingPresentation : CloseIntegratedPresentation {
    bool take_close_request(bool& requested) override { requested = false; return true; }
  } polling_presentation;
  const Bytes polling_code = words({0, 1, 0x558f, 0x3f3c, 0,
      0x2f3c, 0, 0x4900, 0x2f3c, 0, 3, 0x2f3c, 0, 0, 0xa860, 0x101f, 0xa9f4});
  if (run(zero, polling_code, second, 500, {}, nullptr, {}, &polling_presentation) != 0 ||
      polling_presentation.synchronizations < 2) {
    std::fprintf(stderr, "integrated presentation stopped polling without QuickDraw\n");
    return 46;
  }

  Bytes idle_vbl_code(58);
  w16(idle_vbl_code, 0, 0); w16(idle_vbl_code, 2, 1);
  w16(idle_vbl_code, 4, 0x41fa); w16(idle_vbl_code, 6, 26);  // lea task(pc),a0
  w16(idle_vbl_code, 8, 0x317c); w16(idle_vbl_code, 10, 1); w16(idle_vbl_code, 12, 4);
  w16(idle_vbl_code, 14, 0x43fa); w16(idle_vbl_code, 16, 30); // lea callback(pc),a1
  w16(idle_vbl_code, 18, 0x2149); w16(idle_vbl_code, 20, 6);  // move.l a1,6(a0)
  w16(idle_vbl_code, 22, 0x317c); w16(idle_vbl_code, 24, 1); w16(idle_vbl_code, 26, 10);
  w16(idle_vbl_code, 28, 0xa033); w16(idle_vbl_code, 30, 0x60fe);
  w16(idle_vbl_code, 46, 0x23fc); w32(idle_vbl_code, 48, 0x01020304);
  w32(idle_vbl_code, 52, 0x00f70000); w16(idle_vbl_code, 56, 0x4e75);
  IdleVBLPresentation idle_vbl_presentation;
  unsigned sound_output_calls = 0;
  bool sound_output_received_vbl_data = false;
  const ClassicSoundBaseOutput idle_sound_output =
      [&](std::span<const uint8_t> bytes, uint32_t offset, uint8_t) {
        ++sound_output_calls;
        sound_output_received_vbl_data = offset == 0 && bytes.size() >= 4 &&
            bytes[0] == 1 && bytes[1] == 2 && bytes[2] == 3 && bytes[3] == 4;
        return true;
      };
  if (run(zero, idle_vbl_code, second, 10000, {}, nullptr, idle_sound_output,
          &idle_vbl_presentation) != 0 ||
      !idle_vbl_presentation.idle_serviced ||
      idle_vbl_presentation.close_checks < 20 ||
      idle_vbl_presentation.idle_callback ||
      sound_output_calls != 1 || !sound_output_received_vbl_data) {
    std::fprintf(stderr,
                 "integrated VBL idle callback failed: serviced=%d checks=%u "
                 "audio=%u data=%d\n",
                 idle_vbl_presentation.idle_serviced, idle_vbl_presentation.close_checks,
                 sound_output_calls, sound_output_received_vbl_data);
    return 47;
  }
  Bytes bad = zero;
  w32(bad, 8, 17);
  if (run(bad, first, second) != 126) return 2;
  bad = zero;
  w16(bad, 16, 0xffff);
  if (run(bad, first, second) != 126) return 3;
  if (run(zero, words({0, 1, 0xafff}), second) != 126) return 4;
  if (run(zero, words({0, 1, 0x60fe}), second, 20) != 126) return 5;
  if (run(zero, words({0, 1, 0x4afc}), second) != 126) return 6;
  if (run(zero, words({0, 1, 0x4e75}), second) != 0) return 7;
  if (run(zero, words({0, 1, 0x203c, 0x0100, 1, 0xa02e}), second) != 126) return 8;
  if (run(zero, words({0, 1, 0xa9f4}), second, 4) != 0) return 9;
  if (run(zero, words({0, 1, 0xa9f4}), second, 3) != 126) return 10;
  const Bytes fixed_stack = words({
      0, 1,
      0x2f3c, 0x1234, 0x5678,
      0x598f, 0x598f, 0x598f,
      0x2f3c, 0, 96, 0xa83f, 0x201f,
      0x2f00, 0x2f3c, 0, 0x8000, 0xa868, 0x201f,
      0x2f00, 0xa840, 0x201f,
      0x0c80, 0, 48, 0x6702, 0xafff,
      0x201f, 0x0c80, 0x1234, 0x5678, 0x6702, 0xafff,
      0x598f, 0x3f3c, 0xffff, 0x3f3c, 2, 0xa869, 0x201f,
      0x0c80, 0xffff, 0x8000, 0x6702, 0xafff,
      0x4e75});
  if (run(zero, fixed_stack, second, 100) != 0) return 50;
  const Bytes scaled_index = words({
    0, 1, 0x7001, 0x303b, 0x0206, 0x6006, 0, 0xaaaa, 0x1234,
    0x0c40, 0x1234, 0x6602, 0xa9f4, 0xafff
  });
  if (run(zero, scaled_index, second) != 0) return 46;
  const Bytes long_running = words({
    0, 1, 0x203c, 0x000f, 0x4240, 0x5380, 0x66fc, 0xa9f4
  });
  if (run(zero, long_running, second, ~uint64_t{0}) != 0) return 47;
  if (run(zero, long_running, second, 1000000) != 126) return 48;
  struct BatchedPresentation : CloseIntegratedPresentation {
    bool take_close_request(bool& requested) override {
      ++close_checks;
      requested = false;
      return true;
    }
  } batched_presentation;
  const Bytes batch_boundary = words({
      0, 1, 0x203c, 0, 1024, 0x5380, 0x66fc, 0xa9f4});
  if (run(zero, batch_boundary, second, 2053, {}, nullptr, {},
          &batched_presentation) != 0 ||
      batched_presentation.close_checks < 2 || batched_presentation.close_checks > 100 ||
      run(zero, batch_boundary, second, 2052) != 126) {
    std::fprintf(stderr, "68k instruction batching lost its instruction limit or host polling bound\n");
    return 48;
  }
  const Bytes clock_poll = words({
      0, 1, 0x46fc, 0x2000, 0x598f, 0xa975, 0x221f,
      0x598f, 0xa975, 0x201f, 0x9081,
      0x0c80, 0, 30, 0x65f0, 0xa9f4});
  const auto clock_start = std::chrono::steady_clock::now();
  const auto cpu_start = std::clock();
  if (run(zero, clock_poll, second, ~uint64_t{0}) != 0) return 48;
  const auto clock_elapsed = std::chrono::steady_clock::now() - clock_start;
  const double cpu_seconds = double(std::clock() - cpu_start) / CLOCKS_PER_SEC;
  if (clock_elapsed < std::chrono::milliseconds(400) ||
      cpu_seconds > std::chrono::duration<double>(clock_elapsed).count() * 0.5) {
    std::fprintf(stderr, "68k clock polling failed to preserve time or yield CPU (%.3f CPU seconds)\n",
                 cpu_seconds);
    return 48;
  }
  const Bytes handle_copy = words({
    0, 1, 0x7004, 0xa122, 0x2448, 0x2250,
    0x22bc, 0x1234, 0x5678, 0xa9e1, 0x4a80, 0x6702, 0xafff,
    0xb1ca, 0x6602, 0xafff, 0x2250, 0x0c91, 0x1234, 0x5678,
    0x6702, 0xafff, 0x22bc, 0xaabb, 0xccdd, 0x2252,
    0x0c91, 0x1234, 0x5678, 0x6702, 0xafff,
    0x7000, 0xa122, 0xa9e1, 0x4a80, 0x6702, 0xafff, 0xa025,
    0x4a80, 0x6702, 0xafff, 0x207c, 0, 0, 0xa9e1, 0x0c40, 0xff93,
    0x6702, 0xafff, 0x2008, 0x4a80, 0x6702, 0xafff, 0xa9f4
  });
  if (run(zero, handle_copy, second) != 0) return 49;

  Bytes resource_test = words({0, 1});
  std::vector<unsigned> failures;
  auto emit = [&](unsigned word) {
    resource_test.push_back(word >> 8);
    resource_test.push_back(word);
  };
  auto fail_if = [&](unsigned branch) {
    failures.push_back(resource_test.size());
    emit(branch);
  };
  auto get = [&](unsigned type_hi, unsigned type_lo, unsigned id) {
    emit(0x598f); emit(0x2f3c); emit(type_hi); emit(type_lo);
    emit(0x3f3c); emit(id); emit(0xa9a0); emit(0x205f);
  };
  get(0x5445, 0x5354, 0xffff);  // GetResource('TEST', -1)
  emit(0x2008); fail_if(0x6700); // non-null handle
  emit(0x2b48); emit(0xfffc);    // save handle at -4(a5)
  emit(0x2250);                  // dereference handle
  emit(0x0c91); emit(0x1122); emit(0x3344); fail_if(0x6600);
  emit(0x22bc); emit(0x5566); emit(0x7788); // mutate resource data
  get(0x5445, 0x5354, 0xffff);
  emit(0xb1ed); emit(0xfffc); fail_if(0x6600); // same handle
  emit(0x2250);
  emit(0x0c91); emit(0x5566); emit(0x7788); fail_if(0x6600);
  get(0x5445, 0x5354, 43);
  emit(0x2008); fail_if(0x6600); // missing resource returns nil
  emit(0x558f); emit(0xa9af); emit(0x301f); fail_if(0x6600); // ResError is noErr
  get(0x434f, 0x4445, 1);       // LoadSeg's resource is also visible
  emit(0x2008); fail_if(0x6700);
  emit(0x2250);
  emit(0x0c51); emit(0); fail_if(0x6600); // CODE 1 segment header
  emit(0xa9f4);
  const unsigned failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) {
    const unsigned displacement = failure - branch - 2;
    if (displacement > 127) return 11;
    resource_test[branch + 1] = displacement;
  }
  const std::vector<Extra> extra = {
    {0x4f544852, 0xffff, words({0xaaaa, 0xbbbb})},
    {0x54455354, 42, words({0xaaaa, 0xbbbb})},
    {0x54455354, 0xffff, words({0x1122, 0x3344})}
  };
  if (run(zero, resource_test, second, 200, extra) != 0) return 12;
  const std::vector<Extra> compressed = {{0x54455354, 0xffff, words({0x1122, 0x3344}), 1}};
  if (run(zero, resource_test, second, 200, compressed) != 126) return 13;
  const Bytes empty_test = words({
    0, 1, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 3, 0xa9a0,
    0x205f, 0x2008, 0x6708, 0x2250, 0x2009, 0x6702, 0xa9f4, 0xafff
  });
  if (run(zero, empty_test, second, 100, {{0x54455354, 3, {}}}) != 0) return 14;
  if (run(zero, words({0, 1, 0x2e7c, 0x00ff, 0xfffc, 0xa9a0}), second) != 126) return 15;

  for (const bool callable : {false, true}) {
    Bytes counting = words({
      0, 1, 0x2f3c, 0x1122, 0x3344,
      0x11fc, 0, 0x0a5e, // counting does not require ResLoad
      0x31fc, 0xff40, 0x0a60
    });
    std::vector<unsigned> count_failures;
    auto count_emit = [&](unsigned word) {
      counting.push_back(word >> 8);
      counting.push_back(word);
    };
    auto count_check = [&] {
      count_failures.push_back(counting.size());
      count_emit(0x6600); count_emit(0);
    };
    if (callable) {
      count_emit(0x303c); count_emit(0xa99c); count_emit(0xa746); count_emit(0x2448);
    }
    auto count_type = [&](uint32_t type, unsigned expected) {
      count_emit(0x3f3c); count_emit(0xdead);
      count_emit(0x2f3c); count_emit(type >> 16); count_emit(type & 0xffff);
      count_emit(callable ? 0x4e92 : 0xa99c);
      count_emit(0x301f); count_emit(0x0c40); count_emit(expected);
      count_check();
    };
    count_type(0x54455354, 3);
    count_type(0x434f4445, 3);
    count_type(0x4f544852, 1);
    count_type(0x4e4f4e45, 0);
    count_emit(0x4a78); count_emit(0x0a60); count_check();
    count_emit(0x201f); count_emit(0x0c80); count_emit(0x1122); count_emit(0x3344);
    count_check();
    count_emit(0xa9f4);
    const unsigned count_failure = counting.size();
    count_emit(0xafff);
    for (unsigned branch : count_failures)
      w16(counting, branch + 2, count_failure - branch - 2);
    if (run(zero, counting, second, 150, {
        {0x54455354, 1, words({0x1234})},
        {0x54455354, 2, {}, 1},
        {0x4f544852, 1, {}},
        {0x54455354, 0xffff, {}}
    }) != 0) {
      std::fprintf(stderr, "68k CountResources failed (callable=%d)\n", callable);
      return 53;
    }
  }
  for (unsigned stack_low : {0xfffcu, 0xfffeu, 0xfff9u}) {
    if (run(zero, words({0, 1, 0x2e7c, 0x00ff, stack_low, 0xa99c}), second) != 126)
      return 53;
  }

  for (const bool callable : {false, true}) {
    Bytes loading = words({0, 1, 0x2f3c, 0x1122, 0x3344});
    std::vector<unsigned> load_failures;
    auto load_emit = [&](unsigned word) {
      loading.push_back(word >> 8);
      loading.push_back(word);
    };
    auto load_check = [&](unsigned branch = 0x6600) {
      load_failures.push_back(loading.size());
      load_emit(branch); load_emit(0);
    };
    auto set_load = [&](unsigned value) {
      load_emit(0x3f3c); load_emit(value);
      load_emit(callable ? 0x4e92 : 0xa99b);
      load_emit(0x0c38); load_emit(value >> 8 ? 1 : 0); load_emit(0x0a5e);
      load_check();
    };
    auto load_get = [&](uint32_t type, unsigned id) {
      load_emit(0x598f); load_emit(0x2f3c); load_emit(type >> 16); load_emit(type & 0xffff);
      load_emit(0x3f3c); load_emit(id); load_emit(0xa9a0); load_emit(0x205f);
      load_emit(0x2008); load_check(0x6700);
    };
    if (callable) {
      load_emit(0x303c); load_emit(0xa99b); load_emit(0xa746); load_emit(0x2448);
    }
    load_emit(0x31fc); load_emit(0xff40); load_emit(0x0a60);
    set_load(0x0008); // false, with nonzero Pascal padding
    load_emit(0x4a78); load_emit(0x0a60); load_check();
    load_get(0x54455354, 7);
    load_emit(0x2648); load_emit(0x4a93); load_check();
    load_get(0x54455354, 7);
    load_emit(0xb1cb); load_check();
    load_emit(0x4a90); load_check();
    load_emit(0x2f0b); load_emit(0xa9a2); // explicit LoadResource ignores ResLoad
    load_emit(0x2253); load_emit(0x0c91); load_emit(0x1234); load_emit(0x5678);
    load_check();
    load_emit(0x22bc); load_emit(0x5566); load_emit(0x7788);
    load_get(0x54455354, 7);
    load_emit(0xb1cb); load_check();
    load_emit(0x2250); load_emit(0x0c91); load_emit(0x5566); load_emit(0x7788);
    load_check(); // disabling loading preserves already-loaded, modified data
    load_get(0x54455354, 8);
    load_emit(0x2c48); load_emit(0x4a96); load_check();
    load_get(0x54455354, 9); // compressed resources can be found without loading
    load_emit(0x4a90); load_check();
    load_emit(0x2f08); load_emit(0xa9a3);
    load_get(0x434f4445, 2);
    load_emit(0x2848); load_emit(0x4a94); load_check();
    load_emit(0x4ead); load_emit(0x002a); // LoadSeg must still load executable code
    load_emit(0x0c81); load_emit(0); load_emit(42); load_check();
    load_emit(0x4a94); load_check(0x6700);
    load_emit(0x4a38); load_emit(0x0a5e); load_check();
    set_load(0x0108);
    load_emit(0x4a96); load_check(); // enabling loading is not an eager reload
    load_get(0x54455354, 8);
    load_emit(0xb1ce); load_check();
    load_emit(0x4a96); load_check(0x6700);
    load_emit(0x201f); load_emit(0x0c80); load_emit(0x1122); load_emit(0x3344);
    load_check();
    load_emit(0xa9f4);
    const unsigned load_failure = loading.size();
    load_emit(0xafff);
    for (unsigned branch : load_failures)
      w16(loading, branch + 2, load_failure - branch - 2);
    if (run(zero, loading, second, 300, {
        {0x54455354, 7, words({0x1234, 0x5678})},
        {0x54455354, 8, {}},
        {0x54455354, 9, {}, 1}
    }) != 0) {
      std::fprintf(stderr, "68k SetResLoad failed (callable=%d)\n", callable);
      return 54;
    }
  }
  for (unsigned stack_low : {0u, 1u}) {
    if (run(zero, words({0, 1, 0x2e7c, 0x0100, stack_low, 0xa99b}), second) != 126)
      return 54;
  }
  if (run(zero, words({
      0, 1, 0x3f3c, 0x0008, 0xa99b,
      0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 9, 0xa9a0, 0x205f,
      0x2f08, 0xa9a2
  }), second, 100, {{0x54455354, 9, {}, 1}}) != 126) return 54;

  for (const bool callable : {false, true}) {
    resource_test = words({0, 1, 0x2f3c, 0x1122, 0x3344});
    failures.clear();
    auto indexed_check = [&](unsigned branch = 0x6600) {
      failures.push_back(resource_test.size());
      emit(branch); emit(0);
    };
    auto indexed_get = [&](uint32_t type, unsigned index) {
      emit(0x2f3c); emit(0xdead); emit(0xbeef);
      emit(0x2f3c); emit(type >> 16); emit(type & 0xffff);
      emit(0x3f3c); emit(index); emit(callable ? 0x4e92 : 0xa99d); emit(0x205f);
    };
    if (callable) {
      emit(0x303c); emit(0xa99d); emit(0xa746); emit(0x2448);
    }
    indexed_get(0x54455354, 1);
    emit(0x2008); indexed_check(0x6700);
    emit(0x2250); emit(0x0c91); emit(0xaaaa); emit(0xbbbb); indexed_check();
    indexed_get(0x54455354, 2);
    emit(0x2008); indexed_check(0x6700);
    emit(0x2648); emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); indexed_check();
    emit(0x22bc); emit(0x5566); emit(0x7788);
    get(0x5445, 0x5354, 0xffff);
    emit(0xb1cb); indexed_check(); // ID and index lookup share the same handle
    emit(0x3f3c); emit(0x0008); emit(0xa99b);
    indexed_get(0x54455354, 3);
    emit(0x2008); indexed_check(0x6700);
    emit(0x2848); emit(0x4a94); indexed_check();
    indexed_get(0x54455354, 3);
    emit(0xb1cc); indexed_check();
    indexed_get(0x54455354, 2);
    emit(0xb1cb); indexed_check();
    emit(0x2250); emit(0x0c91); emit(0x5566); emit(0x7788); indexed_check();
    emit(0x2f0c); emit(0xa9a2);
    emit(0x2254); emit(0x0c91); emit(0x1234); emit(0x5678); indexed_check();
    indexed_get(0x54455354, 4); // compressed resource metadata needs no decompression
    emit(0x2008); indexed_check(0x6700);
    emit(0x4a90); indexed_check();
    emit(0x2f08); emit(0xa9a3);
    for (unsigned index : {0u, 0xffffu, 0x8000u, 5u, 0x7fffu}) {
      indexed_get(0x54455354, index);
      emit(0x2008); indexed_check();
      emit(0x0c78); emit(0xff40); emit(0x0a60); indexed_check();
    }
    indexed_get(0x4e4f4e45, 1);
    emit(0x2008); indexed_check();
    emit(0x0c78); emit(0xff40); emit(0x0a60); indexed_check();
    emit(0x31fc); emit(0); emit(0x0a5a); // indexed queries ignore CurMap
    indexed_get(0x54455354, 2);
    emit(0xb1cb); indexed_check();
    emit(0x4a78); emit(0x0a60); indexed_check();
    emit(0x3f3c); emit(0xdead);
    emit(0x2f3c); emit(0x5445); emit(0x5354); emit(0xa99c); emit(0x301f);
    emit(0x0c40); emit(4); indexed_check();
    emit(0x201f); emit(0x0c80); emit(0x1122); emit(0x3344); indexed_check();
    emit(0xa9f4);
    const unsigned indexed_failure = resource_test.size();
    emit(0xafff);
    for (unsigned branch : failures)
      w16(resource_test, branch + 2, indexed_failure - branch - 2);
    if (run(zero, resource_test, second, 400, {
        {0x54455354, 42, words({0xaaaa, 0xbbbb})},
        {0x4f544852, 42, words({0xcccc, 0xdddd})},
        {0x54455354, 0xffff, words({0x1122, 0x3344})},
        {0x54455354, 7, words({0x1234, 0x5678})},
        {0x54455354, 9, {}, 1}
    }) != 0) {
      std::fprintf(stderr, "68k GetIndResource failed (callable=%d)\n", callable);
      return 55;
    }
  }
  for (unsigned stack_low : {0xfff8u, 0xfffau, 0xfffeu, 0xfff9u}) {
    if (run(zero, words({0, 1, 0x2e7c, 0x00ff, stack_low, 0xa99d}), second) != 126)
      return 55;
  }

  Bytes long_resource_name(255);
  for (unsigned i = 0; i < long_resource_name.size(); ++i)
    long_resource_name[i] = (uint8_t)(i + 1);
  for (const bool callable : {false, true}) {
    for (const Bytes& name : {Bytes{}, Bytes{0x80, 0, 'Z'}, long_resource_name}) {
      resource_test = words({0, 1, 0x2f3c, 0x1122, 0x3344});
      failures.clear();
      auto info_check = [&] {
        failures.push_back(resource_test.size());
        emit(0x6600); emit(0);
      };
      auto info_call = [&](unsigned error) {
        emit(0x31fc); emit(0xffff); emit(0x0a60);
        emit(0x2f0b); emit(0x486d); emit(0x0100); // handle and ID output
        emit(0x486d); emit(0x0102); emit(0x486d); emit(0x0107); // type and odd name output
        emit(callable ? 0x4e92 : 0xa9a8);
        emit(0x0c78); emit(error); emit(0x0a60); info_check();
      };
      auto info_outputs = [&] {
        emit(0x0c6d); emit(0xffff); emit(0x0100); info_check();
        emit(0x0cad); emit(0x5445); emit(0x5354); emit(0x0102); info_check();
        emit(0x0c2d); emit(0x7f); emit(0x0106); info_check();
        emit(0x0c2d); emit(name.size()); emit(0x0107); info_check();
        for (unsigned i = 0; i < name.size(); ++i) {
          emit(0x0c2d); emit(name[i]); emit(0x0108 + i); info_check();
        }
        emit(0x0c2d); emit(0x7f); emit(0x0108 + name.size()); info_check();
      };
      if (callable) {
        emit(0x303c); emit(0xa9a8); emit(0xa746); emit(0x2448);
      }
      emit(0x3f3c); emit(0x0008); emit(0xa99b);
      get(0x5445, 0x5354, 0xffff);
      emit(0x2648);
      emit(0x1b7c); emit(0x7f); emit(0x0106);
      emit(0x1b7c); emit(0x7f); emit(0x0108 + name.size());
      info_call(0); info_outputs();
      emit(0x4a93); info_check(); // metadata queries do not load resource data
      emit(0x2f0b); emit(0xa9a2);
      info_call(0); info_outputs();
      emit(0x2253); emit(0x0c91); emit(0x1234); emit(0x5678); info_check();
      emit(0x2213); emit(0x4293); // corrupt a live resource's master pointer
      info_call(0xff40); info_outputs();
      emit(0x2681);
      emit(0x2f0b); emit(0xa9a3);
      info_call(0xff40); info_outputs(); // released handles leave outputs unchanged
      emit(0x267c); emit(0); emit(0);
      info_call(0xff40); info_outputs();
      emit(0x267c); emit(0xffff); emit(0xffff);
      info_call(0xff40); info_outputs();
      emit(0x201f); emit(0x0c80); emit(0x1122); emit(0x3344); info_check();
      emit(0xa9f4);
      const unsigned info_failure = resource_test.size();
      emit(0xafff);
      for (unsigned branch : failures)
        w16(resource_test, branch + 2, info_failure - branch - 2);
      if (run(zero, resource_test, second, 5000,
              {{0x54455354, 0xffff, words({0x1234, 0x5678}), 0, name}}) != 0) {
        std::fprintf(stderr, "68k GetResInfo failed (callable=%d, name=%zu)\n",
                     callable, name.size());
        return 56;
      }
    }
  }
  for (const auto& outputs : std::vector<std::array<uint32_t, 3>>{
      {0x100101, 0x100102, 0x100107},
      {0x100100, 0x100103, 0x100107},
      {0x100100, 0x100102, 0xfffffe},
      {0x944, 0x100102, 0x100107}}) {
    if (run(zero, words({
        0, 1, 0x3f3c, 0x0008, 0xa99b,
        0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 0xffff, 0xa9a0, 0x205f,
        0x2f08, 0x4879, outputs[0] >> 16, outputs[0] & 0xffff,
        0x4879, outputs[1] >> 16, outputs[1] & 0xffff,
        0x4879, outputs[2] >> 16, outputs[2] & 0xffff, 0xa9a8
    }), second, 100,
        {{0x54455354, 0xffff, {}, 0, {0x80, 0, 'Z'}}}) != 126) return 56;
  }
  for (unsigned stack_low : {0xfff2u, 0xfff9u}) {
    if (run(zero, words({0, 1, 0x2e7c, 0x00ff, stack_low, 0xa9a8}), second) != 126)
      return 56;
  }

  for (const bool callable : {false, true}) {
    resource_test = words({0, 1, 0x2f3c, 0x1122, 0x3344});
    failures.clear();
    auto string_check = [&](unsigned branch = 0x6600) {
      failures.push_back(resource_test.size());
      emit(branch); emit(0);
    };
    auto get_string = [&](unsigned id, unsigned error = 0) {
      emit(0x2f3c); emit(0xdead); emit(0xbeef);
      emit(0x3f3c); emit(id); emit(callable ? 0x4e92 : 0xa9ba); emit(0x205f);
      emit(0x0c78); emit(error); emit(0x0a60); string_check();
    };
    if (callable) {
      emit(0x303c); emit(0xa9ba); emit(0xa746); emit(0x2448);
    }
    get_string(0xffff);
    emit(0x2008); string_check(0x6700);
    emit(0x2648); emit(0x2250); emit(0x0c91); emit(0x0380); emit(0x005a); string_check();
    emit(0x22bc); emit(0x036e); emit(0x6577);
    get_string(0xffff);
    emit(0xb1cb); string_check();
    get(0x5354, 0x5220, 0xffff);
    emit(0xb1cb); string_check(); // GetString returns the resource, not a copy
    emit(0x2250); emit(0x0c91); emit(0x036e); emit(0x6577); string_check();
    emit(0xa025); emit(0x0c80); emit(0); emit(4); string_check();
    get_string(7, 0xff40); // STR# resources do not satisfy GetString
    emit(0x2008); string_check();
    get_string(0xffff);
    emit(0xb1cb); string_check();
    emit(0x3f3c); emit(0x0008); emit(0xa99b);
    get_string(9);
    emit(0x2008); string_check(0x6700);
    emit(0x2848); emit(0x4a94); string_check();
    get(0x5354, 0x5220, 9);
    emit(0xb1cc); string_check();
    emit(0x4a94); string_check();
    get_string(0xffff);
    emit(0xb1cb); string_check(); // loaded strings remain available with ResLoad off
    emit(0x2f0c); emit(0xa9a2);
    get_string(9);
    emit(0xb1cc); string_check();
    emit(0x2250); emit(0x0c51); emit(0x0178); string_check();
    emit(0x204c); emit(0xa02b); emit(0x4a80); string_check();
    emit(0x3f3c); emit(0x0108); emit(0xa99b);
    emit(0x4a94); string_check();
    get_string(9);
    emit(0xb1cc); string_check();
    emit(0x2250); emit(0x0c51); emit(0x0178); string_check();
    emit(0xa025); emit(0x0c80); emit(0); emit(2); string_check();
    emit(0x201f); emit(0x0c80); emit(0x1122); emit(0x3344); string_check();
    emit(0xa9f4);
    const unsigned string_failure = resource_test.size();
    emit(0xafff);
    for (unsigned branch : failures)
      w16(resource_test, branch + 2, string_failure - branch - 2);
    if (run(zero, resource_test, second, 300, {
        {0x53545220, 0xffff, {3, 0x80, 0, 'Z'}},
        {0x53545223, 7, {0, 1, 3, 'b', 'a', 'd'}},
        {0x53545220, 9, {1, 'x'}}
    }) != 0) {
      std::fprintf(stderr, "68k GetString failed (callable=%d)\n", callable);
      return 57;
    }
  }
  for (unsigned stack_low : {0xfffcu, 0xfffeu, 0xfff9u}) {
    if (run(zero, words({0, 1, 0x2e7c, 0x00ff, stack_low, 0xa9ba}), second) != 126)
      return 57;
  }

  const int first_fork = resource_fork_file({
    {0x54455354, 7, words({0x1111, 0x2222}), 4},
    {0x54455354, 9, words({0xaaaa, 0xcccc})},
    {0x434f4445, 2, words({8, 1, 0xafff})}
  });
  const int second_fork = resource_fork_file({
    {0x54455354, 7, words({0x3333, 0x4444}), 4},
    {0x54455354, 9, words({0xbbbb, 0xdddd})},
    {0x434f4445, 2, words({8, 1, 0xafff})}
  });
  const int empty_fork = resource_fork_file({});
  const int bad_fork = resource_fork_file({});
  if (first_fork < 0 || second_fork < 0 || empty_fork < 0 || bad_fork < 0 ||
      ftruncate(empty_fork, 0) || ftruncate(bad_fork, 8)) return 58;
  for (const bool callable : {false, true}) {
    for (const bool load : {false, true}) {
      FakeFileSystem filesystem;
      filesystem.resource_forks = {{{0x80}, first_fork}, {{'B'}, second_fork},
                                   {{'E'}, empty_fork}, {{'X'}, bad_fork}};
      resource_test = words({0, 1, 0x2f3c, 0x1122, 0x3344});
      failures.clear();
      auto check = [&](unsigned branch = 0x6600) {
        failures.push_back(resource_test.size());
        emit(branch); emit(0);
      };
      auto open_file = [&](unsigned character, unsigned expected, unsigned current, unsigned error = 0) {
        emit(0x1b7c); emit(character ? 1 : 0); emit(0x0101);
        emit(0x1b7c); emit(character); emit(0x0102);
        emit(0x3f3c); emit(0xdead); emit(0x486d); emit(0x0101);
        emit(callable ? 0x4e92 : 0xa997);
        emit(0x301f); emit(0x0c40); emit(expected); check();
        emit(0x0c78); emit(error); emit(0x0a60); check();
        emit(0x0c78); emit(current); emit(0x0a5a); check();
      };
      auto home_file = [&](unsigned expected) {
        emit(0x558f); emit(0x2f08); emit(0xa9a4); emit(0x301f);
        emit(0x0c40); emit(expected); check();
      };
      auto data_is = [&](unsigned high, unsigned low) {
        emit(0x2250); emit(0x0c91); emit(high); emit(low); check();
      };
      if (callable) {
        emit(0x303c); emit(0xa997); emit(0xa746); emit(0x2448);
      }
      emit(0x3f3c); emit(load ? 0x0108 : 0x0008); emit(0xa99b);
      open_file(0x80, 3, 3);
      emit(0x3f3c); emit(0x0008); emit(0xa99b);
      get(0x5445, 0x5354, 7);
      emit(0x2648); emit(0x4a90); check(load ? 0x6700 : 0x6600);
      home_file(3);
      emit(0x2f0b); emit(0xa9a2); data_is(0x1111, 0x2222);
      emit(0x22bc); emit(0xaaaa); emit(0xbbbb);
      emit(0x3f3c); emit(2); emit(0xa998);
      get(0x5445, 0x5354, 7);
      emit(0x2848); home_file(2);
      emit(0x2f0c); emit(0xa9a2); data_is(0x5555, 0x6666);
      open_file('B', 4, 4);
      get(0x5445, 0x5354, 7);
      emit(0xb1cb); check(0x6700); emit(0xb1cc); check(0x6700);
      emit(0x4a90); check(); home_file(4);
      emit(0x2f08); emit(0xa9a2); data_is(0x3333, 0x4444);
      if (callable) {
        emit(0x303c); emit(0xa81f); emit(0xa746); emit(0x2808);
      }
      for (unsigned id : {7u, 99u}) {
        emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354); emit(0x3f3c); emit(id);
        if (callable) { emit(0x2044); emit(0x4e90); }
        else emit(0xa81f);
        emit(0x205f);
        if (id == 7) { data_is(0x3333, 0x4444); home_file(4); }
        else { emit(0x2008); check(); } // current file lacks the application-only ID
      }
      get(0x5445, 0x5354, 99); home_file(2);
      emit(0x3f3c); emit(2); emit(0xa998);
      open_file(0x80, 3, 2); // reopening neither reselects nor reorders maps
      get(0x5445, 0x5354, 7); emit(0xb1cc); check();
      emit(0x558f); emit(0x2f3c); emit(0x5445); emit(0x5354); emit(0xa99c);
      emit(0x301f); emit(0x0c40); emit(6); check();
      emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354);
      emit(0x3f3c); emit(3); emit(0xa99d); emit(0x205f);
      emit(0xb1cb); check(); data_is(0xaaaa, 0xbbbb);
      emit(0x3f3c); emit(3); emit(0xa998);
      get(0x5445, 0x5354, 7); emit(0xb1cb); check();
      emit(0xa02b); emit(0x4a80); check();
      emit(0x2f0b); emit(0xa9a2); data_is(0x1111, 0x2222);
      emit(0x3f3c); emit(4); emit(0xa998);
      get(0x5445, 0x5354, 9);
      emit(0x2f08); emit(0xa9a2); data_is(0xbbbb, 0xdddd);
      emit(0x4ead); emit(0x002a); // LoadSeg still resolves application CODE 2
      emit(0x0c81); emit(0); emit(42); check();
      open_file('M', 0xffff, 4, 0xffd5);
      open_file(0, 0xffff, 4, 0xffdb);
      open_file('X', 0xffff, 4, 0xff39);
      open_file('E', 0xffff, 4, 0xffd9);
      emit(0x201f); emit(0x0c80); emit(0x1122); emit(0x3344); check();
      emit(0xa9f4);
      const unsigned failure = resource_test.size();
      emit(0xafff);
      for (unsigned branch : failures)
        w16(resource_test, branch + 2, failure - branch - 2);
      if (run(zero, resource_test, second, 1000, {
          {0x54455354, 7, words({0x5555, 0x6666})},
          {0x54455354, 99, words({0x7777, 0x8888})}
      }, &filesystem) != 0) {
        std::fprintf(stderr, "68k OpenResFile failed (callable=%d, load=%d)\n", callable, load);
        return 58;
      }
      for (int descriptor : filesystem.opened_forks)
        if (fcntl(descriptor, F_GETFD) != -1 || errno != EBADF) return 58;
      if (fcntl(first_fork, F_GETFD) == -1 || fcntl(second_fork, F_GETFD) == -1) return 58;
    }
  }
  for (int descriptor : {first_fork, second_fork, empty_fork, bad_fork}) close(descriptor);
  for (unsigned stack_low : {0xfffcu, 0xfffeu, 0xfff9u})
    if (run(zero, words({0, 1, 0x2e7c, 0x00ff, stack_low, 0xa997}), second) != 126) return 58;
  for (uint32_t pointer : {0u, 0xffffffu, 0x1000000u})
    if (run(zero, words({0, 1, 0x13fc, 255, 0x00ff, 0xffff,
                        0x558f, 0x2f3c, pointer >> 16, pointer & 0xffff, 0xa997}),
            second) != 126) return 58;

  resource_test = words({0, 1});
  failures.clear();
  auto file_fail_if = [&] {
    failures.push_back(resource_test.size());
    emit(0x6600); emit(0);
  };
  emit(0x558f); emit(0xa994); emit(0x301f); // CurResFile
  emit(0x0c40); emit(2); file_fail_if();
  emit(0xb078); emit(0x0a5a); file_fail_if(); // CurMap agrees
  emit(0xb078); emit(0x0900); file_fail_if(); // CurApRefNum agrees
  emit(0x3f00); emit(0xa998); // UseResFile(application)
  emit(0x558f); emit(0xa9af); emit(0x301f); file_fail_if();
  emit(0x3f3c); emit(0); emit(0xa998); // no System resource file
  emit(0x558f); emit(0xa9af); emit(0x301f);
  emit(0x0c40); emit(0xff3f); file_fail_if(); // resFNotFound
  emit(0x558f); emit(0xa994); emit(0x301f);
  emit(0x0c40); emit(2); file_fail_if(); // current file unchanged
  get(0x5445, 0x5354, 7);
  emit(0x558f); emit(0x2f08); emit(0xa9a4); emit(0x301f);
  emit(0x0c40); emit(2); file_fail_if(); // HomeResFile(resource)
  emit(0x2f08); emit(0xa9a3);
  emit(0x558f); emit(0x2f08); emit(0xa9a4); emit(0x301f);
  emit(0x0c40); emit(0xffff); file_fail_if();
  emit(0x558f); emit(0xa9af); emit(0x301f);
  emit(0x0c40); emit(0xff40); file_fail_if(); // resNotFound
  emit(0x303c); emit(0xa994); emit(0xa746); // callable trap
  emit(0x558f); emit(0x4e90); emit(0x301f);
  emit(0x0c40); emit(2); file_fail_if();
  emit(0xa9f4);
  const unsigned resource_file_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) {
    const unsigned displacement = resource_file_failure - branch - 2;
    w16(resource_test, branch + 2, displacement);
  }
  if (run(zero, resource_test, second, 200,
          {{0x54455354, 7, words({0x1234})}}) != 0) return 15;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x598f); emit(0x3f3c); emit(7); emit(0xa9b9); emit(0x205f);
  emit(0x2008); fail_if(0x6700);
  emit(0x2b48); emit(0xfffc);
  get(0x4355, 0x5253, 7);
  emit(0xb1ed); emit(0xfffc); fail_if(0x6600);
  emit(0x2250); emit(0x0c51); emit(0x1234); fail_if(0x6600);
  emit(0x598f); emit(0x3f3c); emit(8); emit(0xa9b9); emit(0x205f);
  emit(0x2008); fail_if(0x6600);
  emit(0xa9f4);
  const unsigned cursor_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) {
    const unsigned displacement = cursor_failure - branch - 2;
    if (displacement > 127) return 15;
    resource_test[branch + 1] = displacement;
  }
  if (run(zero, resource_test, second, 100,
          {{0x43555253, 7, words({0x1234})}}) != 0) return 15;

  resource_test = words({0, 1});
  failures.clear();
  get(0x5445, 0x5354, 7);
  emit(0x2b48); emit(0xfffc);             // save handle
  emit(0x2250);
  emit(0x22bc); emit(0x5566); emit(0x7788);
  emit(0x2f08); emit(0xa9a3);             // release resource
  emit(0x206d); emit(0xfffc); emit(0x4a90); fail_if(0x6600); // disposed handle
  emit(0x558f); emit(0xa9af); emit(0x301f); fail_if(0x6600);
  emit(0x2f08); emit(0xa9a3);             // release stale handle
  emit(0x558f); emit(0xa9af); emit(0x301f);
  emit(0x0c40); emit(0xff40); fail_if(0x6600);
  get(0x5445, 0x5354, 7);
  emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); fail_if(0x6600);
  emit(0x2f08); emit(0xa9a3);
  emit(0x42a7); emit(0xa9a3);             // release nil
  emit(0x558f); emit(0xa9af); emit(0x301f);
  emit(0x0c40); emit(0xff40); fail_if(0x6600); // resNotFound
  emit(0xa9f4);
  const unsigned release_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) {
    const unsigned displacement = release_failure - branch - 2;
    if (displacement > 127) return 16;
    resource_test[branch + 1] = displacement;
  }
  if (run(zero, resource_test, second, 200,
          {{0x54455354, 7, words({0x1122, 0x3344})}}) != 0) return 17;
  if (run(zero, resource_test, second, 200,
          {{0x54455354, 7, words({0x1122, 0x3344}), 2}}) != 126) return 18;

  resource_test = words({0, 1});
  failures.clear();
  get(0x5445, 0x5354, 7);
  emit(0xa025); emit(0x0c80); emit(0); emit(4); file_fail_if();
  emit(0x2b48); emit(0xfffc);                 // save original handle
  emit(0x2250); emit(0x22bc); emit(0x5566); emit(0x7788);
  emit(0x303c); emit(0xa992); emit(0xa746);   // callable DetachResource
  emit(0x2f2d); emit(0xfffc); emit(0x4e90);
  emit(0x558f); emit(0xa9af); emit(0x301f); file_fail_if();
  emit(0x206d); emit(0xfffc); emit(0xa069);   // resource flag was cleared
  emit(0x0800); emit(5); file_fail_if();
  emit(0xa025); emit(0x0c80); emit(0); emit(4); file_fail_if();
  emit(0x2250); emit(0x0c91); emit(0x5566); emit(0x7788); file_fail_if();
  emit(0x558f); emit(0x2f08); emit(0xa9a4); emit(0x301f);
  emit(0x0c40); emit(0xffff); file_fail_if(); // detached handle has no home
  emit(0x2f08); emit(0xa992);                 // repeated detach is resNotFound
  emit(0x558f); emit(0xa9af); emit(0x301f);
  emit(0x0c40); emit(0xff40); file_fail_if();
  get(0x5445, 0x5354, 7);
  emit(0xb1ed); emit(0xfffc);                 // newly loaded independent handle
  failures.push_back(resource_test.size()); emit(0x6700); emit(0);
  emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); file_fail_if();
  emit(0x2f08); emit(0xa9a3);
  emit(0x206d); emit(0xfffc); emit(0xa023); file_fail_if();
  emit(0x4a90); file_fail_if();               // DisposeHandle clears master pointer
  emit(0xa9f4);
  const unsigned detach_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) w16(resource_test, branch + 2, detach_failure - branch - 2);
  if (run(zero, resource_test, second, 200,
          {{0x54455354, 7, words({0x1122, 0x3344})}}) != 0) return 18;
  Bytes detach_repeat = words({
    0, 1, 0x323c, 767, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 7,
    0xa9a0, 0x205f, 0x2f08, 0xa992, 0xa023, 0x51c9, 0, 0xa9f4
  });
  w16(detach_repeat, 32, (unsigned)(int16_t)(8 - 32));
  if (run(zero, detach_repeat, second, 15000, {{0x54455354, 7, Bytes(8192, 42)}}) != 0) return 18;
  const Bytes size_test = words({
    0, 1, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 7, 0xa9a0, 0x205f,
    0xa025, 0x0c80, 0, 3, 0x660e, 0x2f08, 0xa992,
    0xa025, 0x0c80, 0, 3, 0x6602, 0xa9f4, 0xafff
  });
  if (run(zero, size_test, second, 100, {{0x54455354, 7, {1, 2, 3}}}) != 0) return 18;
  resource_test = words({0, 1});
  failures.clear();
  emit(0x7003); emit(0xa122); file_fail_if(); // NewHandle(3)
  emit(0x2b48); emit(0xfffc);
  emit(0x2050); emit(0xa128); file_fail_if();
  emit(0xb1ed); emit(0xfffc); file_fail_if();
  emit(0x303c); emit(0xa128); emit(0xa346); emit(0x2448);
  emit(0x206d); emit(0xfffc); emit(0x2050); emit(0x4e92); file_fail_if();
  emit(0xb1ed); emit(0xfffc); file_fail_if();
  emit(0xa025); emit(0x0c80); emit(0); emit(3); file_fail_if();
  emit(0xa064); file_fail_if();               // fixed-address heap requires no move
  emit(0xa029); emit(0xa064);                 // locked handles cannot move
  emit(0x0c80); emit(0xffff); emit(0xff8b); file_fail_if();
  emit(0xa02a); emit(0xa064); file_fail_if();
  emit(0xa049); emit(0xa069); emit(0x0800); emit(6);
  failures.push_back(resource_test.size()); emit(0x6700); emit(0);
  emit(0xa04a); emit(0xa069); emit(0x0800); emit(6); file_fail_if();
  emit(0x2250); emit(0x22bc); emit(0x1122); emit(0x3344);
  emit(0xa023); file_fail_if();
  emit(0x2049); emit(0xa128);
  emit(0x0c80); emit(0xffff); emit(0xff91); file_fail_if();
  emit(0x0c78); emit(0xff91); emit(0x0220); file_fail_if();
  emit(0x2008); file_fail_if();
  emit(0x7003); emit(0xa322); file_fail_if(); // NewHandleClear
  emit(0xb1ed); emit(0xfffc); file_fail_if();
  emit(0x2250); emit(0x4a91); file_fail_if();
  emit(0xa025); emit(0x0c80); emit(0); emit(3); file_fail_if();
  emit(0xa023); file_fail_if();
  emit(0x70ff); emit(0xa122);                 // oversized allocation fails
  emit(0x0c80); emit(0xffff); emit(0xff94); file_fail_if();
  emit(0x2008); file_fail_if();               // nil result
  emit(0xa9f4);
  const unsigned handle_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) w16(resource_test, branch + 2, handle_failure - branch - 2);
  if (run(zero, resource_test, second, 200) != 0) return 18;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x7008); emit(0xa122); file_fail_if();
  emit(0x2b48); emit(0xfffc);                 // first handle
  emit(0x2250); emit(0x22bc); emit(0x1122); emit(0x3344);
  emit(0x2b49); emit(0xfff8);                 // original master pointer
  emit(0x7008); emit(0xa122); file_fail_if(); // blocks in-place growth
  emit(0x2b48); emit(0xfff4);
  emit(0x206d); emit(0xfffc); emit(0xa029);  // lock first handle
  emit(0x7020); emit(0xa024);
  emit(0x0c80); emit(0xffff); emit(0xff94); file_fail_if();
  emit(0x0c78); emit(0xff94); emit(0x0220); file_fail_if();
  emit(0x2250); emit(0xb3ed); emit(0xfff8); file_fail_if();
  emit(0x0c91); emit(0x1122); emit(0x3344); file_fail_if();
  emit(0xa02a);                               // unlock and grow through callable trap
  emit(0x303c); emit(0xa024); emit(0xa346); emit(0x2248);
  emit(0x206d); emit(0xfffc); emit(0x7020); emit(0x4e91); file_fail_if();
  emit(0x2250); emit(0xb3ed); emit(0xfff8);
  failures.push_back(resource_test.size()); emit(0x6700); emit(0);
  emit(0x0c91); emit(0x1122); emit(0x3344); file_fail_if();
  emit(0xa025); emit(0x0c80); emit(0); emit(32); file_fail_if();
  emit(0x7004); emit(0xa024); file_fail_if(); // shrink
  emit(0xa029); emit(0x7010); emit(0xa024); file_fail_if(); // grow locked in place
  emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); file_fail_if();
  emit(0xa02a); emit(0x7000); emit(0xa024); file_fail_if();
  emit(0xa025); emit(0x4a80); file_fail_if();
  emit(0x2250); emit(0x2009);
  failures.push_back(resource_test.size()); emit(0x6700); emit(0); // zero-sized handle stays valid
  emit(0x70ff); emit(0xa024);
  emit(0x0c80); emit(0xffff); emit(0xff94); file_fail_if();
  emit(0xa025); emit(0x4a80); file_fail_if();
  emit(0x7008); emit(0xa024); file_fail_if();
  emit(0xa023); file_fail_if();
  emit(0x206d); emit(0xfff4); emit(0xa023); file_fail_if();
  emit(0x207c); emit(0); emit(0); emit(0x7004); emit(0xa024);
  emit(0x0c80); emit(0xffff); emit(0xff93); file_fail_if();
  emit(0xa9f4);
  const unsigned resize_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) w16(resource_test, branch + 2, resize_failure - branch - 2);
  if (run(zero, resource_test, second, 300) != 0) return 18;

  resource_test = words({0, 1});
  failures.clear();
  get(0x5445, 0x5354, 7);
  emit(0x2b48); emit(0xfffc); emit(0x2250); emit(0x2b49); emit(0xfff8);
  emit(0x2050); emit(0xa128); file_fail_if();
  emit(0xb1ed); emit(0xfffc); file_fail_if();
  emit(0x7008); emit(0xa122); file_fail_if();
  emit(0x2b48); emit(0xfff4);
  emit(0x206d); emit(0xfffc); emit(0x7020); emit(0xa024); file_fail_if();
  emit(0x2250); emit(0xb3ed); emit(0xfff8);
  failures.push_back(resource_test.size()); emit(0x6700); emit(0);
  emit(0x0c91); emit(0x1122); emit(0x3344); file_fail_if();
  emit(0xa025); emit(0x0c80); emit(0); emit(32); file_fail_if();
  emit(0x2f08); emit(0xa9a3);
  get(0x5445, 0x5354, 7);
  emit(0xa025); emit(0x0c80); emit(0); emit(4); file_fail_if();
  emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); file_fail_if();
  emit(0x2f08); emit(0xa9a3);
  emit(0x206d); emit(0xfff4); emit(0xa023); file_fail_if();
  emit(0xa9f4);
  const unsigned resource_resize_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) w16(resource_test, branch + 2, resource_resize_failure - branch - 2);
  if (run(zero, resource_test, second, 250,
          {{0x54455354, 7, words({0x1122, 0x3344})}}) != 0) return 18;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x598f); emit(0xa8d8); emit(0x205f);
  emit(0x2b48); emit(0xfffc); emit(0x2250); emit(0x2b49); emit(0xfff8);
  emit(0x7008); emit(0xa122); file_fail_if();
  emit(0x2b48); emit(0xfff4);
  emit(0x206d); emit(0xfffc); emit(0x7020); emit(0xa024); file_fail_if();
  emit(0x2250); emit(0xb3ed); emit(0xfff8);
  failures.push_back(resource_test.size()); emit(0x6700); emit(0);
  emit(0x0c51); emit(10); file_fail_if();
  emit(0x2f08); emit(0xa8d9);                 // moved region remains disposable
  emit(0x206d); emit(0xfff4); emit(0xa023); file_fail_if();
  emit(0xa9f4);
  const unsigned region_resize_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) w16(resource_test, branch + 2, region_resize_failure - branch - 2);
  if (run(zero, resource_test, second, 150) != 0) return 18;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x7024); emit(0xa51e); file_fail_if(); // NewPtrSys(36)
  emit(0x2b48); emit(0xfffc);
  emit(0x2208); emit(0x0c81); emit(0x00f8); emit(0); file_fail_if();
  emit(0x20bc); emit(0x1122); emit(0x3344);
  emit(0xa021); emit(0x0c80); emit(0); emit(36); file_fail_if();
  emit(0xa01f); file_fail_if();
  emit(0x7024); emit(0xa71e); file_fail_if(); // NewPtrSysClear reuses the block
  emit(0xb1ed); emit(0xfffc); file_fail_if();
  emit(0x4a90); file_fail_if();
  emit(0xa01f); file_fail_if();
  emit(0xa9f4);
  const unsigned system_pointer_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) w16(resource_test, branch + 2, system_pointer_failure - branch - 2);
  if (run(zero, resource_test, second, 200) != 0) return 18;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x41ed); emit(0xff80);                  // VBL record at -128(a5)
  emit(0x4268); emit(4); emit(0xa033);
  emit(0x0c80); emit(0xffff); emit(0xfffe); file_fail_if();
  emit(0x317c); emit(1); emit(4);
  emit(0x43fa); const unsigned callback_reference = resource_test.size(); emit(0);
  emit(0x2149); emit(6);
  emit(0x317c); emit(1); emit(10);
  emit(0x4268); emit(12);
  emit(0x426d); emit(0xffc4);                 // clear callback counter
  emit(0xa033); file_fail_if();
  emit(0x2b48); emit(0xfffc);
  emit(0x2278); emit(0x0162); emit(0x2b49); emit(0xfff8);
  emit(0x2011); emit(0xb0ad); emit(0xfffc); file_fail_if();
  emit(0x2038); emit(0x0166); emit(0xb0ad); emit(0xfffc); file_fail_if();
  emit(0x46fc); emit(0x2700);                 // Classic code can mask interrupts
  emit(0x40c0); emit(0x0c40); emit(0x2700); file_fail_if();
  emit(0x46fc); emit(0x2000);
  emit(0x2c3c); emit(0x1122); emit(0x3344);  // interrupted D6
  const unsigned wait_for_vbl = resource_test.size();
  emit(0x0c6d); emit(2); emit(0xffc4);
  emit(0x6600); const unsigned wait_displacement = resource_test.size(); emit(0);
  w16(resource_test, wait_displacement, (unsigned)(int16_t)(wait_for_vbl - wait_displacement));
  emit(0x0c86); emit(0x1122); emit(0x3344); file_fail_if();
  emit(0x082d); emit(6); emit(0xffc7);         // queue reports inVBL during callback
  failures.push_back(resource_test.size()); emit(0x6700); emit(0);
  emit(0x41ed); emit(0xff80); emit(0xa034); file_fail_if();
  emit(0x4a91); file_fail_if();
  emit(0x2038); emit(0x0166); emit(0xb0ad); emit(0xfff8); file_fail_if();
  emit(0xa034); emit(0x0c80); emit(0xffff); emit(0xffff); file_fail_if();
  emit(0xa9f4);
  const unsigned vbl_failure = resource_test.size();
  emit(0xafff);
  const unsigned callback = resource_test.size();
  emit(0x526d); emit(0xffc4);
  emit(0x3b78); emit(0x0160); emit(0xffc6);
  emit(0x317c); emit(1); emit(10);
  emit(0x2278); emit(0x0266);
  emit(0x0c6d); emit(1); emit(0xffc4);
  emit(0x6600); const unsigned silent_vbl_ref = resource_test.size(); emit(0);
  emit(0x137c); emit(0xff); emit(744);
  emit(0x137c); emit(0); emit(740);
  emit(0x6000); const unsigned sound_vbl_return_ref = resource_test.size(); emit(0);
  const unsigned silent_vbl = resource_test.size();
  emit(0x137c); emit(0x80); emit(740);
  emit(0x137c); emit(0x80); emit(744);
  const unsigned sound_vbl_return = resource_test.size();
  emit(0x7c07); emit(0x4e75);
  w16(resource_test, silent_vbl_ref, silent_vbl - silent_vbl_ref);
  w16(resource_test, sound_vbl_return_ref, sound_vbl_return - sound_vbl_return_ref);
  w16(resource_test, callback_reference, (unsigned)(int16_t)(callback - callback_reference));
  for (unsigned branch : failures) w16(resource_test, branch + 2, vbl_failure - branch - 2);
  unsigned captured_blocks = 0;
  const ClassicSoundBaseOutput capture_sound = [&](std::span<const uint8_t> bytes,
                                                  uint32_t first, uint8_t volume) {
    ++captured_blocks;
    if (bytes.size() != 740 || volume != 7) return false;
    if (captured_blocks == 1)
      return first == 4 && bytes[4] == 0xff && bytes[0] == 0 && bytes[2] == 0x80 &&
             bytes[1] == 0;
    return captured_blocks == 2 && first == 0 &&
           std::all_of(bytes.begin(), bytes.end(), [i = size_t{0}](uint8_t value) mutable {
             return value == (i++ % 2 ? 0 : 0x80);
           });
  };
  if (run(zero, resource_test, second, 10000000, {}, nullptr, capture_sound) != 0 ||
      captured_blocks != 2) return 18;
  if (run(zero, resource_test, second, 10000000, {}, nullptr,
          [](std::span<const uint8_t>, uint32_t, uint8_t) { return false; }) != 126)
    return 18;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x4278); emit(0x4804);
  emit(0x41ed); emit(0xff80);
  emit(0x317c); emit(1); emit(4);
  emit(0x43fa); const unsigned delay_callback_ref = resource_test.size(); emit(0);
  emit(0x2149); emit(6);
  emit(0x317c); emit(1); emit(10); emit(0xa033); file_fail_if();
  emit(0x2238); emit(0x016a);
  emit(0x207c); emit(0); emit(3);
  emit(0x227c); emit(0); emit(0x4800);
  emit(0x203c); emit(0x1234); emit(0x5678);
  emit(0xa03b); emit(0x2280);
  emit(0xb0b8); emit(0x4800); file_fail_if();
  emit(0x9081); emit(0x0c80); emit(0); emit(3);
  failures.push_back(resource_test.size()); emit(0x6500); emit(0);
  emit(0x0c78); emit(1); emit(0x4804); file_fail_if();
  emit(0x207c); emit(0); emit(0); emit(0x7000); emit(0xa03b);
  emit(0xa9f4);
  const unsigned delay_failure = resource_test.size();
  emit(0xafff);
  const unsigned delay_callback = resource_test.size();
  emit(0x5278); emit(0x4804); emit(0x4e75);
  w16(resource_test, delay_callback_ref, delay_callback - delay_callback_ref);
  for (unsigned branch : failures)
    w16(resource_test, branch + 2, delay_failure - branch - 2);
  if (run(zero, resource_test, second, 1000) != 0) return 18;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x426d); emit(0xffc4);
  emit(0x41ed); emit(0xff80);
  emit(0x317c); emit(1); emit(4);
  emit(0x43fa); const unsigned first_vbl_ref = resource_test.size(); emit(0);
  emit(0x2149); emit(6);
  emit(0x317c); emit(1); emit(10); emit(0x4268); emit(12);
  emit(0xa033); file_fail_if();
  emit(0x41ed); emit(0xff90);
  emit(0x317c); emit(1); emit(4);
  emit(0x43fa); const unsigned second_vbl_ref = resource_test.size(); emit(0);
  emit(0x2149); emit(6);
  emit(0x317c); emit(1); emit(10); emit(0x4268); emit(12);
  emit(0xa033); file_fail_if();
  const unsigned wait_for_removed_task = resource_test.size();
  emit(0x0c6d); emit(1); emit(0xffc4);
  emit(0x6600); const unsigned removed_wait_ref = resource_test.size(); emit(0);
  w16(resource_test, removed_wait_ref,
      (unsigned)(int16_t)(wait_for_removed_task - removed_wait_ref));
  emit(0x2038); emit(0x016a); emit(0x5280); emit(0x2b40); emit(0xffbc);
  const unsigned wait_for_next_tick = resource_test.size();
  emit(0x2038); emit(0x016a); emit(0xb0ad); emit(0xffbc);
  emit(0x6500); const unsigned tick_wait_ref = resource_test.size(); emit(0);
  w16(resource_test, tick_wait_ref, (unsigned)(int16_t)(wait_for_next_tick - tick_wait_ref));
  emit(0x0c6d); emit(1); emit(0xffc4); file_fail_if();
  emit(0xa9f4);
  const unsigned removed_task_failure = resource_test.size();
  emit(0xafff);
  const unsigned first_vbl = resource_test.size();
  emit(0x4290);                              // unlink the second pending task
  emit(0x21c8); emit(0x0166);                // update queue tail
  emit(0x526d); emit(0xffc4); emit(0x4e75);
  const unsigned second_vbl = resource_test.size();
  emit(0x526d); emit(0xffc4); emit(0x4e75);
  w16(resource_test, first_vbl_ref, (unsigned)(int16_t)(first_vbl - first_vbl_ref));
  w16(resource_test, second_vbl_ref, (unsigned)(int16_t)(second_vbl - second_vbl_ref));
  for (unsigned branch : failures) w16(resource_test, branch + 2, removed_task_failure - branch - 2);
  if (run(zero, resource_test, second, 10000000) != 0) return 18;

  for (uint16_t trap : {0xa004, 0xa204}) {
    const Bytes sound_volume_test = words({
      0, 1, 0x41ed, 0xff80, 0x217c, 0x026a, 0, 12, 0x317c, 0xfffc, 24,
      0x317c, 2, 26, 0x317c, 5, 28, 0x11fc, 0xa8, 0x0260,
      trap, 0x6610, 0x4a68, 16, 0x660a,
      0x0c38, 0x00ad, 0x0260, 0x6602, 0xa9f4, 0xafff
    });
    if (run(zero, sound_volume_test, second) != 0) return 18;
  }
  resource_test = words({0, 1});
  failures.clear();
  emit(0x2278); emit(0x0162);                 // preserve VBL queue head
  emit(0x2078); emit(0x0266); emit(0x2008);  // SoundBase
  failures.push_back(resource_test.size()); emit(0x6700); emit(0);
  emit(0x117c); emit(0x80); emit(738);        // last 370-sample buffer byte
  emit(0x2038); emit(0x0162); emit(0xb089); file_fail_if();
  emit(0xa9f4);
  const unsigned sound_buffer_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) w16(resource_test, branch + 2, sound_buffer_failure - branch - 2);
  if (run(zero, resource_test, second) != 0) return 18;

  const Bytes release_code = words({
    0, 1, 0x598f, 0x2f3c, 0x434f, 0x4445, 0x3f3c, 1, 0xa9a0,
    0x205f, 0x2f08, 0xa9a3, 0xa9f4
  });
  if (run(zero, release_code, second) != 126) return 19;
  Bytes repeat = words({
    0, 1, 0x323c, 767, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 7,
    0xa9a0, 0x205f, 0x2f08, 0xa9a3, 0x51c9, 0, 0xa9f4
  });
  w16(repeat, 30, (unsigned)(int16_t)(8 - 30));
  if (run(zero, repeat, second, 15000, {{0x54455354, 7, Bytes(8192, 42)}}) != 0) return 20;
  resource_test = words({0, 1});
  get(0x5445, 0x5354, 1);
  emit(0x2b48); emit(0xfffc);
  get(0x5445, 0x5354, 2);
  emit(0x2b48); emit(0xfff8);
  get(0x5445, 0x5354, 3);
  emit(0x2f2d); emit(0xfff8); emit(0xa9a3);
  emit(0x2f2d); emit(0xfffc); emit(0xa9a3);
  get(0x5445, 0x5354, 4);
  emit(0xa9f4);
  const Bytes megabyte(1024 * 1024, 42);
  if (run(zero, resource_test, second, 200,
          {{0x54455354, 1, megabyte}, {0x54455354, 2, megabyte},
           {0x54455354, 3, megabyte}, {0x54455354, 4, Bytes(2 * 1024 * 1024, 7)}}) != 0) return 21;
  if (run(zero, words({0, 1, 0x2e7c, 0x00ff, 0xfffe, 0xa9a3}), second) != 126) return 22;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x303c); emit(0xa89f); emit(0xa746); // toolbox unimplemented address
  emit(0x4a80); fail_if(0x6600);            // D0 is cleared
  emit(0x2b48); emit(0xfffc);
  emit(0x303c); emit(0xa92b); emit(0xa746); // unknown toolbox trap
  emit(0xb1ed); emit(0xfffc); fail_if(0x6600);
  emit(0x303c); emit(0xa878); emit(0xa746); // SetOrigin needs the color bridge
  emit(0xb1ed); emit(0xfffc); fail_if(0x6600);
  emit(0x303c); emit(0xa0ae); emit(0xa346); // unknown OS trap
  emit(0xb1ed); emit(0xfffc); fail_if(0x6600);
  emit(0x303c); emit(0xa9a0); emit(0xa746); // GetResource
  emit(0xb1ed); emit(0xfffc); fail_if(0x6700);
  emit(0x2b48); emit(0xfff8);
  emit(0x303c); emit(0x01a0); emit(0xa746); // abbreviated toolbox number
  emit(0xb1ed); emit(0xfff8); fail_if(0x6600);
  emit(0x2448);                             // save address in A2
  emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354);
  emit(0x3f3c); emit(7); emit(0x4e92);      // jsr GetResource address
  emit(0x205f); emit(0x2008); fail_if(0x6700);
  emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); fail_if(0x6600);
  emit(0x2b48); emit(0xfff4);               // save handle
  emit(0x303c); emit(0xa9a3); emit(0xa746);
  emit(0x2f2d); emit(0xfff4); emit(0x4e90); // jsr ReleaseResource address
  emit(0x206d); emit(0xfff4); emit(0x4a90); fail_if(0x6600);
  emit(0xa9f4);
  const unsigned trap_failure = resource_test.size();
  emit(0xafff);
  for (unsigned branch : failures) {
    const unsigned displacement = trap_failure - branch - 2;
    if (displacement > 127) return 23;
    resource_test[branch + 1] = displacement;
  }
  if (run(zero, resource_test, second, 200,
          {{0x54455354, 7, words({0x1122, 0x3344})}}) != 0) return 24;
  const Bytes os_trap_test = words({
    0, 1, 0x2b7c, 0x1122, 0x3344, 0xfff8,
    0x303c, 0xa02e, 0xa346, 0x2448,
    0x41ed, 0xfff8, 0x43ed, 0xfffc, 0x7004, 0x4e92,
    0x0cad, 0x1122, 0x3344, 0xfffc, 0x6602, 0xa9f4, 0xafff
  });
  if (run(zero, os_trap_test, second) != 0) return 25;

  auto require_equal = [&] {
    emit(0x6600);
    failures.push_back(resource_test.size());
    emit(0);
  };
  auto finish_checks = [&] {
    const unsigned failure = resource_test.size();
    emit(0xafff);
    for (unsigned branch : failures)
      w16(resource_test, branch, (unsigned)(int16_t)(failure - branch));
  };
  for (bool callable : {false, true}) {
    resource_test = words({0, 1});
    failures.clear();
    emit(0x2b4f); emit(0xfff0);
    auto store_long = [&](unsigned offset, uint32_t value) {
      emit(0x2b7c); emit(value >> 16); emit(value & 0xffff); emit(offset);
    };
    auto store_word = [&](unsigned offset, unsigned value) {
      emit(0x3b7c); emit(value); emit(offset);
    };
    auto fp = [&](unsigned selector, unsigned destination, unsigned source = 0) {
      if (source) { emit(0x486d); emit(source); }
      emit(0x486d); emit(destination);
      emit(0x3f3c); emit(selector);
      if (callable) {
        emit(0x303c); emit(0xa9eb); emit(0xa746); emit(0x4e90);
      } else emit(0xa9eb);
      emit(0xbfed); emit(0xfff0); require_equal();
    };
    auto check_long = [&](unsigned offset, uint32_t value) {
      emit(0x0cad); emit(value >> 16); emit(value & 0xffff); emit(offset);
      require_equal();
    };
    auto check_word = [&](unsigned offset, unsigned value) {
      emit(0x0c6d); emit(value); emit(offset); require_equal();
    };
    // Decimal record containing "0", as used by Classic decimal parsing.
    store_long(0xffa0, 0); store_word(0xffa4, 0x0130);
    fp(0x0809, 0xff80, 0xffa0);
    check_long(0xff80, 0); check_long(0xff84, 0);
    fp(0x081c, 0xffb0, 0xff80); check_word(0xffb0, 4);
    // 3*3 + 4*4, with aliased operands and IEEE-double conversions.
    store_long(0xffa0, 0x40080000); store_long(0xffa4, 0);
    fp(0x080e, 0xff80, 0xffa0);
    fp(0x0004, 0xff80, 0xff80);
    store_long(0xffa0, 0x40100000);
    fp(0x080e, 0xff90, 0xffa0);
    fp(0x0004, 0xff90, 0xff90);
    fp(0x0000, 0xff80, 0xff90);
    fp(0x0012, 0xff80);
    fp(0x0810, 0xffa0, 0xff80);
    check_long(0xffa0, 0x40140000); check_long(0xffa4, 0);
    // The low significand bits must survive, unlike host ARM64 long double.
    store_word(0xff80, 0x3fff);
    store_long(0xff82, 0x80000000); store_long(0xff86, 0);
    store_word(0xff90, 0x3fc3);
    store_long(0xff92, 0x80000000); store_long(0xff96, 0);
    fp(0x0000, 0xff80, 0xff90);
    check_word(0xff80, 0x3fff);
    check_long(0xff82, 0x80000000); check_long(0xff86, 8);
    // Signed integral conversion follows the SANE rounding environment.
    store_long(0xffa0, 0xbff80000); store_long(0xffa4, 0);
    fp(0x080e, 0xff80, 0xffa0);
    fp(0x2010, 0xffb0, 0xff80); check_word(0xffb0, 0xfffe);
    store_word(0xffb0, 0x2000); fp(0x0001, 0xffb0);
    fp(0x2010, 0xffb0, 0xff80); check_word(0xffb0, 0xffff);
    fp(0x0003, 0xffb0); check_word(0xffb0, 0x3000);
    store_word(0xffb0, 0); fp(0x0001, 0xffb0);
    // The padded 96-bit ABI uses the same numeric value.
    store_long(0xffa0, 0x40080000); store_long(0xffa4, 0);
    fp(0x082e, 0xff80, 0xffa0);
    check_word(0xff82, 0);
    fp(0x0024, 0xff80, 0xff80);
    fp(0x0830, 0xffa0, 0xff80); check_long(0xffa0, 0x40220000);
    store_word(0xffb0, 0x0040); fp(0x0001, 0xffb0);
    store_word(0xff80, 0x3fff);
    store_long(0xff82, 0x80000000); store_long(0xff86, 0);
    store_word(0xff90, 0x3fe7);
    store_long(0xff92, 0x80000000); store_long(0xff96, 0);
    fp(0x0000, 0xff80, 0xff90);
    check_long(0xff82, 0x80000000); check_long(0xff86, 0);
    fp(0x0003, 0xffb0); check_word(0xffb0, 0x1040);
    store_word(0xffb0, 0); fp(0x0001, 0xffb0);
    store_long(0xffa0, 0x40e00000); store_long(0xffa4, 0);
    fp(0x080e, 0xff80, 0xffa0);
    fp(0x2010, 0xffb0, 0xff80); check_word(0xffb0, 0x8000);
    fp(0x0003, 0xffb0); check_word(0xffb0, 0x0100);
    for (const auto& test : {
        std::array<uint32_t, 4>{0x40140000, 0x40400000, 0xbff00000, 2},
        std::array<uint32_t, 4>{0x401c0000, 0x40000000, 0xbff00000, 4},
        std::array<uint32_t, 4>{0xc0140000, 0x40400000, 0x3ff00000, 0xfffe},
        std::array<uint32_t, 4>{0x44f00000, 0x40400000, 0x3ff00000, 85}}) {
      store_word(0xffb0, 0); fp(0x0001, 0xffb0);
      store_long(0xffa0, test[0]); store_long(0xffa4, 0);
      fp(0x080e, 0xff80, 0xffa0);
      store_long(0xffa0, test[1]);
      fp(0x100c, 0xff80, 0xffa0);
      emit(0x0c40); emit(test[3]); require_equal();
      fp(0x0810, 0xffa0, 0xff80);
      check_long(0xffa0, test[2]); check_long(0xffa4, 0);
      fp(0x0003, 0xffb0); check_word(0xffb0, 0);
    }
    emit(0xa9f4); finish_checks();
    if (run(zero, resource_test, second, 2000) != 0) {
      std::fprintf(stderr, "68k FP68K arithmetic, precision, conversion or stack failed\n");
      return 25;
    }
  }
  resource_test = words({0, 1});
  failures.clear();
  auto fp_compare = [&](unsigned selector, unsigned condition) {
    emit(0x486d); emit(0xff90); emit(0x486d); emit(0xff80);
    emit(0x3f3c); emit(selector); emit(0xa9eb);
    emit(0x40c0); emit(0x0240); emit(0x001f);
    emit(0x0c40); emit(condition); require_equal();
  };
  emit(0x3b7c); emit(0xbfff); emit(0xff80);
  emit(0x2b7c); emit(0x8000); emit(0); emit(0xff82);
  emit(0x42ad); emit(0xff86);
  emit(0x3b7c); emit(0x3fff); emit(0xff90);
  emit(0x2b7c); emit(0x8000); emit(0); emit(0xff92);
  emit(0x42ad); emit(0xff96);
  fp_compare(0x0008, 0x19);
  emit(0x3b7c); emit(0x7fff); emit(0xff80);
  emit(0x2b7c); emit(0xc000); emit(0); emit(0xff82);
  fp_compare(0x0008, 2);
  emit(0x486d); emit(0xffb0); emit(0x3f3c); emit(3); emit(0xa9eb);
  emit(0x4a6d); emit(0xffb0); require_equal();
  fp_compare(0x000a, 2);
  emit(0x486d); emit(0xffb0); emit(0x3f3c); emit(3); emit(0xa9eb);
  emit(0x0c6d); emit(0x0100); emit(0xffb0); require_equal();
  emit(0xa9f4); finish_checks();
  if (run(zero, resource_test, second, 500) != 0) {
    std::fprintf(stderr, "68k FP68K comparison or NaN exception flags failed\n");
    return 25;
  }
  if (run(zero, words({0, 1, 0x2f3c, 0, 0, 0x3f3c, 0x0012, 0xa9eb}), second) != 126 ||
      run(zero, words({0, 1, 0x3f3c, 0x001e, 0xa9eb}), second) != 126) {
    std::fprintf(stderr, "68k FP68K invalid operand or selector was accepted\n");
    return 25;
  }
  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  for (unsigned trap : {0xa86au, 0xa86bu}) {
    for (uint32_t value : {0x12348000u, 0x8000ffffu, 0xfffe7fffu}) {
      emit(0x558f); emit(0x2f3c); emit(value >> 16); emit(value & 0xffff);
      if (value & 1) {
        emit(0x303c); emit(trap); emit(0xa746); emit(0x4e90);
      } else emit(trap);
      emit(0x301f); emit(0x0c40); emit(trap == 0xa86a ? value >> 16 : value & 0xffff);
      require_equal();
      emit(0xbfed); emit(0xfff0); require_equal();
    }
  }
  emit(0xa9f4); finish_checks();
  if (run(zero, resource_test, second, 500) != 0) {
    std::fprintf(stderr, "68k HiWord/LoWord signed halves or Pascal result failed\n");
    return 25;
  }
  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  for (unsigned legacy : {0xa046, 0xa146}) {
    for (unsigned number : {0x002e, 0xa02e, 0xa22e, 0x01a0, 0xa9a0, 0xaba0}) {
      const bool toolbox = (number & 0x1ff) == 0x1a0;
      emit(0x303c); emit(number & 0x1ff); emit(toolbox ? 0xa746 : 0xa346);
      emit(0x2b48); emit(0xfff4);
      emit(0x303c); emit(number); emit(legacy);
      emit(0x4a80); require_equal();
      emit(0xb1ed); emit(0xfff4); require_equal();
    }
    // Patched toolbox entries distinguish legacy OS exceptions from toolbox traps.
    for (unsigned number : {0x4f, 0x50, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58}) {
      emit(0x303c); emit(0xa9a0); emit(0xa746); emit(0x2448);
      emit(0x303c); emit(number); emit(0xa647);
      emit(0x303c); emit(number); emit(0xa346); emit(0x2b48); emit(0xfff4);
      emit(0x303c); emit(number); emit(legacy);
      if (number <= 0x4f || number == 0x54 || number == 0x57) {
        emit(0xb1ed); emit(0xfff4);
      } else {
        emit(0xb1ca);
      }
      require_equal();
    }
  }
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 1000) != 0) return 25;

  if (run(zero, words({0, 1, 0x303c, 0xa89f, 0xa746, 0x4e90}), second) != 126) return 26;
  const Bytes error_trap_test = words({
    0, 1, 0x2b4f, 0xfff0,                  // save SP
    0x31fc, 0xff40, 0x0a60,               // set ResErr to resNotFound
    0x303c, 0xa9af, 0xa746, 0x558f, 0x4e90, 0x301f,
    0x0c40, 0xff40, 0x6608,               // compare Pascal return value
    0xbfed, 0xfff0, 0x6602, 0xa9f4, 0xafff // compare restored SP
  });
  if (run(zero, error_trap_test, second) != 0) return 27;
  if (run(zero, words({0, 1, 0x303c, 0xa9af, 0xa746,
                       0x2e7c, 0x00ff, 0xfffe, 0x4ed0}), second) != 126) return 28;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  emit(0x2b7c); emit(0x8140); emit(0x55aa); emit(0xfff4);
  emit(0x303c); emit(0xa85d); emit(0xa746); emit(0x2448);
  for (const auto& test : std::array<std::array<int, 3>, 9>{{
      {0, 0, 1}, {0, 7, 1}, {0, 1, 0}, {0, 8, 0}, {0, 9, 1},
      {0, 15, 0}, {1, 1, 1}, {1, -1, 1}, {1, -8, 1}}}) {
    emit(0x3f3c); emit(0xbeef); emit(0x486d); emit(0xfff4 + test[0]);
    const uint32_t bit = (uint32_t)test[1];
    emit(0x2f3c); emit(bit >> 16); emit(bit & 0xffff);
    if (test[0]) emit(0x4e92);
    else emit(0xa85d);
    emit(0x101f); emit(0x0c00); emit(test[2]); require_equal();
    emit(0x0c2f); emit(0); emit(0xffff); require_equal();
    emit(0xbfed); emit(0xfff0); require_equal();
    emit(0x0cad); emit(0x8140); emit(0x55aa); emit(0xfff4); require_equal();
  }
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 400) != 0) return 28;
  for (const auto& test : std::array<std::array<uint32_t, 2>, 3>{{
      {0, 0}, {0x00ffffff, 8}, {1, 0xfffffff0}}})
    if (run(zero, words({0, 1, 0x558f, 0x2f3c, test[0] >> 16, test[0] & 0xffff,
                        0x2f3c, test[1] >> 16, test[1] & 0xffff, 0xa85d}), second) != 126)
      return 28;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  emit(0x303c); emit(0xa858); emit(0xa746); emit(0x2448);
  for (const auto& test : std::array<std::array<uint32_t, 3>, 3>{{
      {0xffffffff, 0x80000001, 0x80000001},
      {0xdeadbeef, 0, 0},
      {0xf0f0aa55, 0x8ff033cc, 0x80f02244}}}) {
    emit(0x598f);
    for (unsigned index = 0; index < 2; ++index) {
      emit(0x2f3c); emit(test[index] >> 16); emit(test[index] & 0xffff);
    }
    if (test[1]) emit(0x4e92); else emit(0xa858);
    emit(0x201f); emit(0x0c80); emit(test[2] >> 16); emit(test[2] & 0xffff);
    require_equal();
    emit(0xbfed); emit(0xfff0); require_equal();
  }
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 100) != 0) return 28;
  if (run(zero, words({0, 1, 0x2e7c, 0, 1, 0xa858}), second) != 126) return 28;
  for (bool indirect : {false, true}) {
    resource_test = words({0, 1});
    failures.clear();
    if (indirect) {
      emit(0x303c); emit(0xa85b); emit(0xa746); emit(0x2448);
    }
    for (const auto& test : std::array<std::array<uint32_t, 3>, 3>{{
        {0, 0, 0}, {0x80000001, 0, 0x80000001},
        {0xf0f0aa55, 0x8ff033cc, 0xfff0bbdd}}}) {
      emit(0x598f);
      for (unsigned index = 0; index < 2; ++index) {
        emit(0x2f3c); emit(test[index] >> 16); emit(test[index] & 0xffff);
      }
      emit(indirect ? 0x4e92 : 0xa85b);
      emit(0x201f); emit(0x0c80); emit(test[2] >> 16); emit(test[2] & 0xffff);
      require_equal();
    }
    emit(0x4e75);
    finish_checks();
    if (run(zero, resource_test, second, 100) != 0) return 28;
  }
  if (run(zero, words({0, 1, 0x2e7c, 0, 1, 0xa85b}), second) != 126) return 28;
  for (bool indirect : {false, true}) {
    Bytes code = words({0, 1});
    auto add = [&](unsigned word) { code.push_back(word >> 8); code.push_back(word); };
    if (indirect) {
      for (unsigned word : {0x303c, 0xa800, 0xa746, 0x2448}) add(word);
    }
    for (unsigned word : {0x598f, 0x203c, 0x000c, 0x0008}) add(word);
    add(indirect ? 0x4e92 : 0xa800);
    for (unsigned word : {0x201f, 0x0c80, 0x0300, 0x8000, 0x6602, 0x4e75, 0xafff}) add(word);
    if (run(zero, code, second) != 0) return 28;
  }
  if (run(zero, words({0, 1, 0x203c, 0x000c, 0x0009, 0xa800}), second) != 126) return 28;
  if (run(zero, words({0, 1, 0x203c, 0x000c, 0x0008,
                       0x2e7c, 0, 1, 0xa800}), second) != 126) return 28;

  for (bool indirect : {false, true}) {
    resource_test = words({0, 1});
    failures.clear();
    if (indirect) { emit(0x303c); emit(0xa800); emit(0xa746); emit(0x2448); }
    for (uint32_t output : {0x4800u, 0u, 0x4801u, 0x01000000u}) {
      emit(0x558f); emit(0x2f3c); emit(output >> 16); emit(output & 0xffff);
      emit(0x203c); emit(0x022c); emit(0x0018);
      emit(indirect ? 0x4e92 : 0xa800);
      emit(0x301f); emit(0x0c40); emit(output == 0x4800 ? 0 : 0xffce); require_equal();
      if (output == 0x4800) {
        emit(0x0cb8); emit(0x0100); emit(0x0100); emit(0x4800); require_equal();
      }
    }
    emit(0x558f); emit(0x2f3c); emit(0x0080); emit(0x0040);
    emit(0x203c); emit(0x0230); emit(0x0018);
    emit(indirect ? 0x4e92 : 0xa800);
    emit(0x301f); emit(0x4a40); require_equal();
    emit(0x558f); emit(0x4878); emit(0x4800); emit(0x203c); emit(0x022c); emit(0x0018);
    emit(indirect ? 0x4e92 : 0xa800);
    emit(0x301f); emit(0x4a40); require_equal();
    emit(0x0cb8); emit(0x0080); emit(0x0040); emit(0x4800); require_equal();
    emit(0xa9f4);
    finish_checks();
    if (run(zero, resource_test, second, 200) != 0) return 28;
  }
  if (run(zero, words({0, 1, 0x203c, 0x022c, 0x0018,
                       0x2e7c, 0, 1, 0xa800}), second) != 126) return 28;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x486d); emit(0xffc0); emit(0xa86e);
  emit(0x706c); emit(0xa11e); emit(0x2848);
  emit(0x2f0c); emit(0xa86f);
  emit(0x2b4f); emit(0xffe8);
  emit(0x2f3c); emit(0x1234); emit(0x5678); emit(0xa862);
  emit(0x0cac); emit(0x1234); emit(0x5678); emit(80); require_equal();
  emit(0x2f3c); emit(0); emit(0);
  emit(0x303c); emit(0xa863); emit(0xa746); emit(0x4e90);
  emit(0x0cac); emit(0); emit(0); emit(84); require_equal();
  emit(0xbfed); emit(0xffe8); require_equal();
  emit(0x2f3c); emit(0); emit(33); emit(0xa862);
  emit(0x2f3c); emit(0); emit(30); emit(0xa863);
  emit(0x0c6c); emit(1); emit(52); require_equal();
  emit(0x0c6c); emit(8); emit(56); require_equal();
  emit(0x0cac); emit(0); emit(33); emit(80); require_equal();
  emit(0x2b7c); emit(20); emit(30); emit(0xffec);
  emit(0x2b7c); emit(70); emit(90); emit(0xfff0);
  emit(0x486d); emit(0xffec); emit(0xa87b);
  emit(0x226c); emit(28); emit(0x2251);
  emit(0x0ca9); emit(20); emit(30); emit(2); require_equal();
  emit(0x0ca9); emit(70); emit(90); emit(6); require_equal();
  emit(0x303c); emit(0xa86d); emit(0xa746); emit(0x2448);
  emit(0x2f0c); emit(0x4e92);
  emit(0x226c); emit(28); emit(0x2251);
  emit(0x0ca9); emit(0x8000); emit(0x8000); emit(2); require_equal();
  emit(0x2f0c); emit(0xa87d); emit(0x204c); emit(0xa01f);
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 200) != 0) return 28;

  Bytes icon(118);
  w16(icon, 4, 0x8002); w16(icon, 10, 2); w16(icon, 12, 2);
  w16(icon, 32, 8); w16(icon, 34, 1); w16(icon, 36, 8);
  w16(icon, 54, 2); w16(icon, 60, 2); w16(icon, 62, 2);
  w16(icon, 68, 2); w16(icon, 74, 2); w16(icon, 76, 2);
  icon[82] = 0x80; icon[84] = 0x40; icon[86] = 0x80; icon[88] = 0x40;
  w16(icon, 96, 1); w16(icon, 100, 0xffff); w16(icon, 106, 1); w16(icon, 112, 0xffff);
  icon[115] = 1; icon[117] = 1;
  for (bool indirect : {false, true}) {
    resource_test = words({0, 1});
    failures.clear();
    if (indirect) {
      emit(0x303c); emit(0xaa1e); emit(0xa746); emit(0x2448);
    }
    emit(0x598f); emit(0x3f3c); emit(128); emit(indirect ? 0x4e92 : 0xaa1e); emit(0x265f);
    emit(0x200b); emit(0x4a80); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
    emit(0x2253); emit(0x4a91); require_equal();
    emit(0x0c69); emit(0x8000); emit(82); require_equal();
    emit(0x2069); emit(42); emit(0xa025); emit(0x0c80); emit(0); emit(24); require_equal();
    emit(0x2253); emit(0x2069); emit(78); emit(0xa025);
    emit(0x0c80); emit(0); emit(4); require_equal();
    emit(0x598f); emit(0x3f3c); emit(128); emit(indirect ? 0x4e92 : 0xaa1e); emit(0x285f);
    emit(0x200c); emit(0xb08b);
    emit(0x6700); failures.push_back(resource_test.size()); emit(0);
    if (indirect) {
      emit(0x303c); emit(0xaa25); emit(0xa746); emit(0x2448);
    }
    emit(0x2f0c); emit(indirect ? 0x4e92 : 0xaa25);
    emit(0x2f0b); emit(indirect ? 0x4e92 : 0xaa25);
    if (indirect) {
      emit(0x303c); emit(0xaa1e); emit(0xa746); emit(0x2448);
    }
    emit(0x598f); emit(0x3f3c); emit(129); emit(indirect ? 0x4e92 : 0xaa1e); emit(0x201f);
    emit(0x4a80); require_equal();
    emit(0x0c78); emit(0xff40); emit(0x0a60); require_equal();
    emit(0x4e75);
    finish_checks();
    if (run(zero, resource_test, second, 100, {{0x6369636e, 128, icon}}) != 0) return 28;
  }
  if (run(zero, words({0, 1, 0x598f, 0x3f3c, 128, 0xaa1e}), second, 100,
          {{0x6369636e, 128, Bytes(10)}}) != 126) return 28;

  for (uint16_t trap : {uint16_t(0xa9a1), uint16_t(0xa820)}) {
    for (bool indirect : {false, true}) {
      resource_test = words({0, 1});
      failures.clear();
      emit(0x23fc); emit(0x0443); emit(0x4146); emit(0); emit(0x4800);
      emit(0x13fc); emit(0x0045); emit(0); emit(0x4804);
      if (indirect) { emit(0x303c); emit(trap); emit(0xa746); emit(0x2448); }
      emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354);
      emit(0x2f3c); emit(0); emit(0x4800); emit(indirect ? 0x4e92 : trap);
      emit(0x205f); emit(0x2008); emit(0x4a80);
      emit(0x6700); failures.push_back(resource_test.size()); emit(0);
      emit(0x2050); emit(0x0c50); emit(0x1234); require_equal();
      emit(0x13fc); emit(0x0058); emit(0); emit(0x4804);
      emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354);
      emit(0x2f3c); emit(0); emit(0x4800); emit(indirect ? 0x4e92 : trap);
      emit(0x201f); emit(0x4a80); require_equal();
      emit(0x0c78); emit(0xff40); emit(0x0a60); require_equal();
      emit(0x4e75);
      finish_checks();
      if (run(zero, resource_test, second, 100,
              {{0x54455354, 7, {0x12, 0x34}, 0, {'C', 'a', 'f', 0x8e}}}) != 0) return 28;
    }
  }

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  emit(0x303c); emit(0xa8ae); emit(0xa746); emit(0x2448);
  for (const auto& rectangle : std::array<std::array<unsigned, 5>, 4>{{
      {0xfffd, 0xfffc, 5, 6, 0},
      {1, 2, 5, 2, 1},
      {5, 2, 1, 6, 1},
      {1, 2, 1, 6, 1}}}) {
    emit(0x2b7c); emit(rectangle[0]); emit(rectangle[1]); emit(0xfff8);
    emit(0x2b7c); emit(rectangle[2]); emit(rectangle[3]); emit(0xfffc);
    emit(0x3f3c); emit(0xbeef); emit(0x486d); emit(0xfff8);
    if (rectangle[4]) emit(0x4e92);
    else emit(0xa8ae);
    emit(0x101f); emit(0x0c00); emit(rectangle[4]); require_equal();
    emit(0x0c2f); emit(0); emit(0xffff); require_equal();
    emit(0xbfed); emit(0xfff0); require_equal();
    emit(0x0cad); emit(rectangle[0]); emit(rectangle[1]); emit(0xfff8); require_equal();
    emit(0x0cad); emit(rectangle[2]); emit(rectangle[3]); emit(0xfffc); require_equal();
  }
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 300) != 0) return 28;
  for (unsigned pointer : {0u, 0x4801u, 0x00fffffcu})
    if (run(zero, words({0, 1, 0x558f, 0x2f3c, pointer >> 16, pointer & 0xffff,
                        0xa8ae}), second) != 126) return 28;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);             // save SP
  emit(0x426d); emit(0xfff4);             // clear patch count
  emit(0x303c); emit(0xa9f0); emit(0xa746);
  emit(0x2b48); emit(0xfffc);             // save original LoadSeg
  emit(0x41fa);
  const unsigned loadseg_handler_offset = resource_test.size(); emit(0);
  emit(0x2b48); emit(0xfff8);             // save replacement address
  emit(0x303c); emit(0xa9f0); emit(0xa647);
  emit(0x303c); emit(0x01f0); emit(0xa746);
  emit(0xb1ed); emit(0xfff8); require_equal();
  emit(0x4ead); emit(0x002a);             // load segment 2 through the patch
  emit(0x0c81); emit(0); emit(42); require_equal();
  emit(0x0c6d); emit(1); emit(0xfff4); require_equal();
  emit(0x206d); emit(0xfffc);
  emit(0x303c); emit(0xa9f0); emit(0xa647);
  emit(0x303c); emit(0xa9f0); emit(0xa746);
  emit(0xb1ed); emit(0xfffc); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  w16(resource_test, loadseg_handler_offset,
      (unsigned)(int16_t)(resource_test.size() - loadseg_handler_offset));
  emit(0x526d); emit(0xfff4);             // count the patched invocation
  emit(0x206d); emit(0xfffc); emit(0x4ed0); // tail-chain to original LoadSeg
  if (run(zero, resource_test, second, 200) != 0) return 29;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  emit(0x426d); emit(0xfff4);
  emit(0x303c); emit(0xa9a0); emit(0xa746);
  emit(0x2b48); emit(0xfffc);
  emit(0x41fa);
  const unsigned resource_handler_offset = resource_test.size(); emit(0);
  emit(0x2b48); emit(0xfff8);
  emit(0x303c); emit(0xa9a0); emit(0xa647);
  emit(0x303c); emit(0xa9a0); emit(0xa746);
  emit(0xb1ed); emit(0xfff8); require_equal();
  get(0x5445, 0x5354, 7);               // direct trap through patch
  emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); require_equal();
  emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354); emit(0x3f3c); emit(7);
  emit(0x4eba);
  const unsigned patched_glue_offset = resource_test.size(); emit(0);
  emit(0x205f); emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); require_equal();
  emit(0x303c); emit(0xa9a0); emit(0xa746);
  emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354); emit(0x3f3c); emit(7);
  emit(0x4e90); emit(0x205f);             // call retrieved replacement address
  emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); require_equal();
  emit(0x0c6d); emit(3); emit(0xfff4); require_equal();
  emit(0x206d); emit(0xfffc);
  emit(0x303c); emit(0xa9a0); emit(0xa647);
  emit(0x303c); emit(0xa9a0); emit(0xa746);
  emit(0xb1ed); emit(0xfffc); require_equal();
  get(0x5445, 0x5354, 7);
  emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); require_equal();
  emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354); emit(0x3f3c); emit(7);
  emit(0x4eba);
  const unsigned restored_glue_offset = resource_test.size(); emit(0);
  emit(0x205f); emit(0x2250); emit(0x0c91); emit(0x1122); emit(0x3344); require_equal();
  emit(0x0c6d); emit(3); emit(0xfff4); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  w16(resource_test, resource_handler_offset,
      (unsigned)(int16_t)(resource_test.size() - resource_handler_offset));
  emit(0x526d); emit(0xfff4);
  emit(0x206d); emit(0xfffc); emit(0x4ed0);
  const unsigned glue = resource_test.size();
  emit(0xada0); emit(0xafff);             // auto-pop must skip this instruction
  w16(resource_test, patched_glue_offset, (unsigned)(int16_t)(glue - patched_glue_offset));
  w16(resource_test, restored_glue_offset, (unsigned)(int16_t)(glue - restored_glue_offset));
  if (run(zero, resource_test, second, 300,
          {{0x54455354, 7, words({0x1122, 0x3344})}}) != 0) return 30;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  emit(0x303c); emit(0xa92b); emit(0xa746);
  emit(0x2b48); emit(0xfffc);
  emit(0x41fa);
  const unsigned unknown_handler_offset = resource_test.size(); emit(0);
  emit(0x303c); emit(0xa92b); emit(0xa647);
  emit(0xa92b);
  emit(0x0c81); emit(0); emit(42); require_equal();
  emit(0x7200);
  emit(0x4eba);
  const unsigned unknown_glue_offset = resource_test.size(); emit(0);
  emit(0x0c81); emit(0); emit(42); require_equal();
  emit(0x206d); emit(0xfffc);
  emit(0x303c); emit(0xa92b); emit(0xa647);
  emit(0x303c); emit(0xa92b); emit(0xa746);
  emit(0xb1ed); emit(0xfffc); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  w16(resource_test, unknown_handler_offset,
      (unsigned)(int16_t)(resource_test.size() - unknown_handler_offset));
  emit(0x722a); emit(0x4e75);
  w16(resource_test, unknown_glue_offset,
      (unsigned)(int16_t)(resource_test.size() - unknown_glue_offset));
  emit(0xad2b); emit(0xafff);
  if (run(zero, resource_test, second, 100) != 0) return 31;

  const Bytes invalid_patch = words({
    0, 1, 0x207c, 0, 1, 0x303c, 0xa92b, 0xa647, 0xa92b
  });
  if (run(zero, invalid_patch, second) != 126) return 32;
  const Bytes invalid_patch_stack = words({
    0, 1, 0x207c, 0x0030, 4, 0x303c, 0xa92b, 0xa647,
    0x2e7c, 0, 0, 0xa92b
  });
  if (run(zero, invalid_patch_stack, second) != 126) return 33;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);             // save SP
  emit(0x243c); emit(0x1122); emit(0x3344);
  emit(0x31fc); emit(0xff94); emit(0x0220); // previous MemErr
  emit(0x303c); emit(0xa036); emit(0xa346); emit(0x4e90);
  emit(0x4a80); require_equal();           // callable MoreMasters returns noErr
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0x323c); emit(127);
  const unsigned resource_loop = resource_test.size();
  emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354);
  emit(0x3f01); emit(0xa9a0); emit(0x205f); emit(0x2008);
  emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x51c9);
  const unsigned resource_loop_offset = resource_test.size(); emit(0);
  w16(resource_test, resource_loop_offset,
      (unsigned)(int16_t)(resource_loop - resource_loop_offset));
  emit(0x323c); emit(204);
  const unsigned masters_loop = resource_test.size();
  emit(0xa036); emit(0x4a80); require_equal();
  emit(0x51c9);
  const unsigned masters_loop_offset = resource_test.size(); emit(0);
  w16(resource_test, masters_loop_offset,
      (unsigned)(int16_t)(masters_loop - masters_loop_offset));
  emit(0xa036);                            // all 208 blocks are reserved
  emit(0x0c80); emit(0xffff); emit(0xff94); require_equal();
  emit(0x0c78); emit(0xff94); emit(0x0220); require_equal();
  get(0x5445, 0x5354, 127);
  emit(0x2f08); emit(0xa9a3);
  get(0x5445, 0x5354, 127);              // reuse a released master pointer
  emit(0x2250); emit(0x0c51); emit(0x1234); require_equal();
  emit(0x0c82); emit(0x1122); emit(0x3344); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  std::vector<Extra> masters_resources;
  for (unsigned id = 0; id < 128; ++id)
    masters_resources.push_back({0x54455354, (uint16_t)id, words({0x1234})});
  if (run(zero, resource_test, second, 5000, masters_resources) != 0) return 34;
  const Bytes custom_zone = words({
    0, 1, 0x21fc, 0, 0x1000, 0x0118, 0xa036
  });
  if (run(zero, custom_zone, second) != 126) return 35;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  emit(0x227c); emit(0); emit(0x4800);       // MaxMem's grow output pointer
  emit(0x21fc); emit(0x1234); emit(0x5678); emit(0x4800);
  emit(0x31fc); emit(0xff94); emit(0x0220);
  emit(0xa11d); emit(0x2288);                // MaxMem; move.l a0,(a1)
  emit(0x0c80); emit(0x0030); emit(0); require_equal();
  emit(0x4ab8); emit(0x4800); require_equal();
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0x2e7c); emit(0x00c0); emit(0); emit(0xa11d);
  emit(0x2e6d); emit(0xfff0);
  emit(0x0c80); emit(0x001f); emit(0xfffc); require_equal();
  emit(0x203c); emit(0x0010); emit(0); emit(0xa11e); emit(0x2448);
  emit(0x203c); emit(0x0008); emit(0); emit(0xa11e); emit(0x2648);
  emit(0x203c); emit(0x0018); emit(0); emit(0xa11e); emit(0x2848);
  emit(0xa11d); emit(0x4a80); require_equal();
  emit(0x204a); emit(0xa01f);
  emit(0xa11d); emit(0x0c80); emit(0x0010); emit(0); require_equal();
  emit(0x204c); emit(0xa01f);
  emit(0x303c); emit(0xa11d); emit(0xa346); emit(0x4e90);
  emit(0x0c80); emit(0x0018); emit(0); require_equal();
  emit(0xa11e); emit(0x4a80); require_equal(); // reported maximum is allocatable
  emit(0x203c); emit(0x0002); emit(0); emit(0xa51e);
  emit(0xa51d); emit(0x0c80); emit(0x0006); emit(0); require_equal();
  emit(0x21fc); emit(0); emit(0x1000); emit(0x0118);
  emit(0x303c); emit(0xa51d); emit(0xa346); emit(0x4e90); emit(0x2288);
  emit(0x0c80); emit(0x0006); emit(0); require_equal();
  emit(0x4ab8); emit(0x4800); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 500) != 0) return 58;
  if (run(zero, words({0, 1, 0x21fc, 0, 0x1000, 0x0118, 0xa11d}), second) != 126)
    return 59;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  auto check_space = [&](unsigned total, unsigned contiguous) {
    emit(0x0c80); emit(total >> 16); emit(total); require_equal();
    emit(0x2208);
    emit(0x0c81); emit(contiguous >> 16); emit(contiguous); require_equal();
  };
  emit(0x31fc); emit(0xff94); emit(0x0220);
  emit(0xa162); check_space(0x300000, 0x300000);
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0x203c); emit(0x0010); emit(0); emit(0xa11e); emit(0x2448);
  emit(0x203c); emit(0x0008); emit(0); emit(0xa122); emit(0x2648);
  emit(0x2250); emit(0x22bc); emit(0x1122); emit(0x3344);
  emit(0x203c); emit(0x0018); emit(0); emit(0xa11e); emit(0x2848);
  emit(0xa162); check_space(0, 0);
  emit(0x7004); emit(0xa04d);
  emit(0x0c80); emit(0xffff); emit(0xff94); require_equal();
  emit(0x0c78); emit(0xff94); emit(0x0220); require_equal();
  emit(0x204a); emit(0xa01f);
  emit(0xa162); check_space(0x100000, 0x100000);
  emit(0x204b); emit(0xa049);
  emit(0x303c); emit(0xa162); emit(0xa346); emit(0x4e90);
  check_space(0x180000, 0x180000);
  emit(0x204b); emit(0xa029);
  emit(0xa162); check_space(0x100000, 0x100000);
  emit(0x204b); emit(0xa02a);
  emit(0x204c); emit(0xa01f);
  emit(0xa162); check_space(0x300000, 0x300000);
  emit(0xa01c);
  emit(0x0c80); emit(0x0028); emit(0); require_equal();
  emit(0xa11d);
  emit(0x0c80); emit(0x0030); emit(0); require_equal();
  emit(0x4a93); require_equal();
  emit(0x204b); emit(0x203c); emit(0x0008); emit(0); emit(0xa027);
  emit(0x4a80); require_equal();
  emit(0x204b); emit(0x203c); emit(0x0028); emit(0); emit(0xa04d);
  emit(0x4a80); require_equal();
  emit(0xb1cb); require_equal();
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0x303c); emit(0xa04d); emit(0xa346);
  emit(0x7000); emit(0x4e90); emit(0x4a80); require_equal();
  emit(0x204b); emit(0x203c); emit(0x0080); emit(0); emit(0xa04c);
  emit(0x0c80); emit(0x0028); emit(0); require_equal();
  emit(0xb1cb); require_equal();
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0x303c); emit(0xa04c); emit(0xa346);
  emit(0x203c); emit(0x0028); emit(0); emit(0x4e90);
  emit(0x0c80); emit(0x0028); emit(0); require_equal();
  emit(0x204b); emit(0xa025);
  emit(0x0c80); emit(0x0008); emit(0); require_equal();
  emit(0x203c); emit(0x0002); emit(0); emit(0xa51e);
  emit(0x21fc); emit(0); emit(0x1000); emit(0x0118);
  emit(0xa562); check_space(0x60000, 0x60000);
  emit(0x303c); emit(0xa562); emit(0xa346); emit(0x4e90);
  check_space(0x60000, 0x60000);
  emit(0x7000); emit(0xa44c);
  emit(0x0c80); emit(0x0006); emit(0); require_equal();
  emit(0x203c); emit(0x0006); emit(0); emit(0xa44d);
  emit(0x4a80); require_equal();
  emit(0x303c); emit(0xa44d); emit(0xa346);
  emit(0x203c); emit(0x0006); emit(1); emit(0x4e90);
  emit(0x0c80); emit(0xffff); emit(0xff94); require_equal();
  emit(0x303c); emit(0xa44c); emit(0xa346);
  emit(0x203c); emit(0x0080); emit(0); emit(0x4e90);
  emit(0x0c80); emit(0x0006); emit(0); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 500) != 0) return 60;
  if (run(zero, words({0, 1, 0x21fc, 0, 0x1000, 0x0118, 0xa162}), second) != 126)
    return 61;
  if (run(zero, words({0, 1, 0x21fc, 0, 0x1000, 0x0118, 0xa04c}), second) != 126)
    return 63;
  if (run(zero, words({0, 1, 0x21fc, 0, 0x1000, 0x0118, 0xa04d}), second) != 126)
    return 64;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  emit(0x203c); emit(0x0010); emit(0); emit(0xa11e); emit(0x2448);
  emit(0x203c); emit(0x0008); emit(0); emit(0xa122); emit(0x2648);
  emit(0x2250); emit(0x22bc); emit(0x1122); emit(0x3344);
  emit(0x2413);
  emit(0x203c); emit(0x0018); emit(0); emit(0xa11e); emit(0x2848);
  emit(0x204a); emit(0xa01f); emit(0x204c); emit(0xa01f);
  emit(0x204b); emit(0xa049);
  emit(0x31fc); emit(0xff94); emit(0x0220);
  emit(0xa061); emit(0x0c80); emit(0x0028); emit(0); require_equal();
  emit(0xb493); require_equal();
  emit(0x2253); emit(0x0c91); emit(0x1122); emit(0x3344); require_equal();
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0x204b); emit(0xa029);
  emit(0xa061); emit(0x0c80); emit(0x0018); emit(0); require_equal();
  emit(0xb493); require_equal();
  emit(0x204b); emit(0xa02a);
  emit(0x303c); emit(0xa061); emit(0xa346); emit(0x2848);
  emit(0x207c); emit(0x1122); emit(0x3344);
  emit(0x4e94); emit(0x0c80); emit(0x0028); emit(0); require_equal();
  emit(0x2208); emit(0x0c81); emit(0x1122); emit(0x3344); require_equal();
  emit(0xb493); require_equal();
  emit(0x203c); emit(0x0002); emit(0); emit(0xa51e);
  emit(0x21fc); emit(0); emit(0x1000); emit(0x0118);
  emit(0xa461); emit(0x0c80); emit(0x0006); emit(0); require_equal();
  emit(0x303c); emit(0xa461); emit(0xa346); emit(0x4e90);
  emit(0x0c80); emit(0x0006); emit(0); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 500) != 0) return 63;
  if (run(zero, words({0, 1, 0x21fc, 0, 0x1000, 0x0118, 0xa061}), second) != 126)
    return 63;

  resource_test = words({0, 1});
  failures.clear();
  get(0x5445, 0x5354, 7);
  emit(0x2648);
  emit(0xa162); check_space(0x300000, 0x300000);
  emit(0x204b); emit(0xa029);
  emit(0xa162); check_space(0x2ffffc, 0x2ffffc);
  emit(0x204b); emit(0xa02a); emit(0xa04a);
  emit(0xa162); check_space(0x2ffffc, 0x2ffffc);
  emit(0x2253); emit(0x0c51); emit(0x1234); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 200,
          {{0x54455354, 7, words({0x1234}), 0x20}}) != 0) return 62;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  auto allocate = [&](unsigned size, unsigned trap, unsigned save) {
    emit(0x203c); emit(size >> 16); emit(size); emit(trap); emit(save);
  };
  allocate(0x1000, 0xa11e, 0x2448);
  allocate(0x1800, 0xa122, 0x2648);
  emit(0x2253); emit(0x22bc); emit(0x1122); emit(0x3344);
  emit(0x237c); emit(0xaabb); emit(0xccdd); emit(0x17fc);
  allocate(0x1000, 0xa11e, 0x2848);
  emit(0x28bc); emit(0x5566); emit(0x7788);
  allocate(0x1000, 0xa122, 0x2b48); emit(0xfffc);
  emit(0x204a); emit(0xa01f);
  emit(0x204b); emit(0xa029); emit(0xa049);
  emit(0x203c); emit(0xffff); emit(0xffff); emit(0xa04d);
  emit(0x0c80); emit(0xffff); emit(0xff94); require_equal();
  emit(0x203c); emit(0xffff); emit(0xffff); emit(0xa04c);
  emit(0x2253); emit(0x2009); emit(0x0c80); emit(0x00a0); emit(0x1000); require_equal();
  emit(0x204b); emit(0xa02a); emit(0xa04a);
  emit(0x203c); emit(0xffff); emit(0xffff); emit(0xa04c);
  emit(0x2253); emit(0x2009); emit(0x0c80); emit(0x00a0); emit(0); require_equal();
  emit(0x0c91); emit(0x1122); emit(0x3344); require_equal();
  emit(0x0ca9); emit(0xaabb); emit(0xccdd); emit(0x17fc); require_equal();
  emit(0x0c94); emit(0x5566); emit(0x7788); require_equal();
  emit(0x206d); emit(0xfffc); emit(0x2250); emit(0x2009);
  emit(0x0c80); emit(0x00a0); emit(0x3800); require_equal();
  emit(0x204c); emit(0xa01f);
  emit(0x203c); emit(0xffff); emit(0xffff); emit(0xa04c);
  emit(0x0c80); emit(0x002f); emit(0xd800); require_equal();
  emit(0x206d); emit(0xfffc); emit(0x2250);
  emit(0x2009); emit(0x0c80); emit(0x00a0); emit(0x1800); require_equal();
  emit(0xa049);
  emit(0x203c); emit(0xffff); emit(0xffff); emit(0xa04d);
  emit(0x0c80); emit(0xffff); emit(0xff94); require_equal();
  emit(0x206d); emit(0xfffc); emit(0x4a90); require_equal();
  emit(0x203c); emit(0); emit(0x0800); emit(0xa027);
  emit(0x4a80); require_equal();
  emit(0xa069); emit(0x4a80); require_equal();
  emit(0xa029); emit(0xa02b);
  emit(0x0c80); emit(0xffff); emit(0xff90); require_equal();
  emit(0xa02a); emit(0xa02b); emit(0x4a80); require_equal();
  emit(0x4a90); require_equal();
  emit(0xa023); emit(0x4a80); require_equal();
  emit(0x2253); emit(0x0c91); emit(0x1122); emit(0x3344); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 500) != 0) return 65;

  resource_test = words({0, 1});
  failures.clear();
  allocate(0x1000, 0xa51e, 0x2448);
  allocate(0x1000, 0xa522, 0x2648);
  emit(0x2253); emit(0x22bc); emit(0x1234); emit(0x5678);
  allocate(0x7e000, 0xa51e, 0x2848);
  emit(0x204a); emit(0xa01f);
  emit(0x203c); emit(0xffff); emit(0xffff); emit(0xa44c);
  emit(0x2253); emit(0x2009); emit(0x0c80); emit(0x00f8); emit(0); require_equal();
  emit(0x0c91); emit(0x1234); emit(0x5678); require_equal();
  emit(0x204b); emit(0xa049);
  allocate(0x2000, 0xa51e, 0x2448);
  emit(0x4a80); require_equal();
  emit(0x200a); emit(0x0c80); emit(0x00f8); emit(0); require_equal();
  emit(0x4a93); require_equal();
  emit(0xa01c); emit(0x0c80); emit(0x0030); emit(0); require_equal();
  emit(0x204b); emit(0x203c); emit(0x0080); emit(0); emit(0xa027);
  emit(0x0c80); emit(0xffff); emit(0xff94); require_equal();
  emit(0x4a93); require_equal();
  emit(0xa023); emit(0x4a80); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 500) != 0) return 66;

  resource_test = words({0, 1});
  failures.clear();
  get(0x5445, 0x5354, 7);
  emit(0x2648);
  allocate(0x2ffffc, 0xa11e, 0x2448);
  allocate(4, 0xa122, 0x2848);
  emit(0x4a80); require_equal();
  emit(0x4a93); require_equal();
  emit(0xb9cb);
  emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x204c); emit(0xa023);
  emit(0x2f0b); emit(0xa9a2);
  emit(0x0c78); emit(0); emit(0x0a60); require_equal();
  emit(0x2253); emit(0x0c91); emit(0x1234); emit(0x5678); require_equal();
  emit(0x204b); emit(0xa02b); emit(0x4a80); require_equal();
  get(0x5445, 0x5354, 7);
  emit(0xb1cb); require_equal();
  emit(0x2250); emit(0x0c91); emit(0x1234); emit(0x5678); require_equal();
  emit(0x42a7); emit(0xa9a2);
  emit(0x0c78); emit(0xff40); emit(0x0a60); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 500,
          {{0x54455354, 7, words({0x1234, 0x5678}), 0x20}}) != 0) return 67;

  resource_test = words({0, 1});
  failures.clear();
  allocate(0x100000, 0xa11e, 0x2448);
  allocate(0x80000, 0xa122, 0x2648);
  emit(0x2253); emit(0x22bc); emit(0x1234); emit(0x5678);
  allocate(0x180000, 0xa11e, 0x2848);
  emit(0x204a); emit(0xa01f);
  emit(0x204c); emit(0xa01f);
  allocate(0x200000, 0xa11e, 0x2448);
  emit(0x4a80); require_equal();
  emit(0x2253); emit(0x2009); emit(0x0c80); emit(0x00a0); emit(0); require_equal();
  emit(0x0c91); emit(0x1234); emit(0x5678); require_equal();
  allocate(0x80000, 0xa11e, 0x2848);
  emit(0x204b); emit(0xa049); emit(0xa9e1);
  emit(0x0c80); emit(0xffff); emit(0xff94); require_equal();
  emit(0xb1cb); require_equal();
  emit(0x2253); emit(0x0c91); emit(0x1234); emit(0x5678); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 300) != 0) return 68;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x598f); emit(0xa8d8); emit(0x265f);
  emit(0x204b); emit(0xa049);
  emit(0x203c); emit(0xffff); emit(0xffff); emit(0xa04d);
  emit(0x4a93); require_equal();
  emit(0x2f0b); emit(0xa8dd);
  emit(0x2253); emit(0x0c51); emit(10); require_equal();
  emit(0x204b); emit(0xa02b); emit(0x4a80); require_equal();
  emit(0x2f0b); emit(0xa8d9);
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 200) != 0) return 69;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  emit(0x243c); emit(0x1122); emit(0x3344);
  get(0x5445, 0x5354, 1);
  emit(0x2b48); emit(0xfffc);
  emit(0x2250); emit(0x22bc); emit(0x5566); emit(0x7788);
  emit(0x21fc); emit(0); emit(0x1000); emit(0x0118); // current zone is not the application zone
  emit(0x31fc); emit(0xff94); emit(0x0220);
  emit(0xa063);
  emit(0x4a80); require_equal();
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0x0cb8); emit(0); emit(0x1000); emit(0x0118); require_equal();
  emit(0x31fc); emit(0xff94); emit(0x0220);
  emit(0x303c); emit(0xa063); emit(0xa346);
  emit(0x2b48); emit(0xfff8); emit(0x4e90); // call the OS trap address
  emit(0x4a80); require_equal();
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0xb1ed); emit(0xfff8); require_equal();
  get(0x5445, 0x5354, 2);               // use the remainder of the resource arena
  emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  get(0x5445, 0x5354, 1);
  emit(0xb1ed); emit(0xfffc); require_equal();
  emit(0x2250); emit(0x0c91); emit(0x5566); emit(0x7788); require_equal();
  emit(0x0c82); emit(0x1122); emit(0x3344); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 300,
          {{0x54455354, 1, Bytes(2 * 1024 * 1024)},
           {0x54455354, 2, Bytes(1024 * 1024)}}) != 0) return 36;
  const Bytes custom_appl_limit = words({
    0, 1, 0x21fc, 0x00c0, 0, 0x0130, 0xa063
  });
  if (run(zero, custom_appl_limit, second) != 126) return 37;
  const Bytes custom_appl_zone = words({
    0, 1, 0x21fc, 0, 0x1000, 0x02aa, 0xa063
  });
  if (run(zero, custom_appl_zone, second) != 126) return 38;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);
  emit(0x2b7c); emit(10); emit(20); emit(0xff80);
  emit(0x2b7c); emit(30); emit(40); emit(0xff84);
  emit(0x486d); emit(0xff80); emit(0x3f3c); emit(3);
  emit(0x3f3c); emit(4); emit(0xa8a9);
  emit(0x0cad); emit(14); emit(23); emit(0xff80); require_equal();
  emit(0x0cad); emit(26); emit(37); emit(0xff84); require_equal();
  emit(0x303c); emit(0xa8a9); emit(0xa746);
  emit(0x486d); emit(0xff80); emit(0x3f3c); emit(0xfffb);
  emit(0x3f3c); emit(0xfffa); emit(0x4e90);
  emit(0x0cad); emit(8); emit(18); emit(0xff80); require_equal();
  emit(0x0cad); emit(32); emit(42); emit(0xff84); require_equal();
  emit(0x486d); emit(0xff80); emit(0x3f3c); emit(15);
  emit(0x3f3c); emit(20); emit(0xa8a9);
  emit(0x0cad); emit(28); emit(33); emit(0xff80); require_equal();
  emit(0x0cad); emit(12); emit(27); emit(0xff84); require_equal();
  emit(0x486d); emit(0xff80); emit(0x3f3c); emit(0xfff1);
  emit(0x3f3c); emit(0xffec);
  emit(0x4eba);
  const unsigned inset_glue_offset = resource_test.size(); emit(0);
  emit(0x0cad); emit(8); emit(18); emit(0xff80); require_equal();
  emit(0x0cad); emit(32); emit(42); emit(0xff84); require_equal();
  emit(0xbfed); emit(0xfff8); require_equal();
  emit(0xa9f4);
  const unsigned inset_glue = resource_test.size();
  emit(0xaca9); emit(0xafff);
  w16(resource_test, inset_glue_offset,
      (unsigned)(int16_t)(inset_glue - inset_glue_offset));
  finish_checks();
  if (run(zero, resource_test, second, 200) != 0) return 38;
  for (const Bytes& invalid : {
      words({0, 1, 0x42a7, 0x3f3c, 1, 0x3f3c, 1, 0xa8a9}),
      words({0, 1, 0x2f3c, 0x0010, 1, 0x3f3c, 1, 0x3f3c, 1, 0xa8a9}),
      words({0, 1, 0x486f, 0xfffc, 0x3f3c, 1, 0x3f3c, 1, 0xa8a9}),
      words({0, 1, 0x2b7c, 0x7fff, 0, 0xff80, 0x2b7c, 0x7fff, 10, 0xff84,
             0x486d, 0xff80, 0x3f3c, 0, 0x3f3c, 1, 0xa8a9})}) {
    if (run(zero, invalid, second) != 126) return 38;
  }

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);
  for (bool indirect : {false, true}) {
    emit(0x2b7c); emit(10); emit(20); emit(0xff80);
    emit(0x2b7c); emit(30); emit(40); emit(0xff84);
    emit(0x2b7c); emit(15); emit(5); emit(0xff90);
    emit(0x2b7c); emit(35); emit(25); emit(0xff94);
    if (indirect) { emit(0x303c); emit(0xa8aa); emit(0xa746); emit(0x2448); }
    emit(0x558f); emit(0x486d); emit(0xff80);
    emit(0x486d); emit(0xff90); emit(0x486d); emit(0xff80);
    emit(indirect ? 0x4e92 : 0xa8aa);
    emit(0x101f); emit(0x0c00); emit(1); require_equal();
    emit(0x0cad); emit(15); emit(20); emit(0xff80); require_equal();
    emit(0x0cad); emit(30); emit(25); emit(0xff84); require_equal();
    emit(0x2b7c); emit(30); emit(20); emit(0xff90);
    emit(0x2b7c); emit(40); emit(30); emit(0xff94);
    emit(0x558f); emit(0x486d); emit(0xff80);
    emit(0x486d); emit(0xff90); emit(0x486d); emit(0xff90);
    emit(indirect ? 0x4e92 : 0xa8aa);
    emit(0x101f); emit(0x0c00); emit(0); require_equal();
    emit(0x4aad); emit(0xff90); require_equal();
    emit(0x4aad); emit(0xff94); require_equal();
    emit(0xbfed); emit(0xfff8); require_equal();
  }
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 200) != 0) return 38;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x303c); emit(0xa05d); emit(0xa346); emit(0x2448);
  emit(0x203c); emit(0x1234); emit(0x5600); emit(0xa05d);
  emit(0x0c80); emit(0x1234); emit(0x5601); require_equal();
  emit(0x0c38); emit(0); emit(0x0cb2); require_equal();
  emit(0x13fc); emit(0x005a); emit(0x0100); emit(0x4800);
  emit(0x0c39); emit(0x005a); emit(0); emit(0x4800); require_equal();
  emit(0x203c); emit(0x1234); emit(0x5601); emit(0x4e92);
  emit(0x0c80); emit(0x1234); emit(0x5600); require_equal();
  emit(0x0c38); emit(1); emit(0x0cb2); require_equal();
  emit(0x203c); emit(0x1234); emit(0x5601); emit(0xa05d);
  emit(0x0c80); emit(0x1234); emit(0x5601); require_equal();
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 100) != 0) return 38;
  if (run(zero, words({0, 1, 0x1039, 0x0100, 0x4800}), second) != 126) return 38;

  resource_test = words({0, 1});
  failures.clear();
  for (bool indirect : {false, true}) {
    if (indirect) { emit(0x303c); emit(0xa807); emit(0xa746); emit(0x2448); }
    emit(0x2b7c); emit(0x1234); emit(0x5678); emit(0xff80);
    emit(0x558f); emit(0x486d); emit(0xff80); emit(0x3f3c); emit(5);
    emit(0x42a7); emit(0x42a7); emit(indirect ? 0x4e92 : 0xa807);
    emit(0x301f); emit(0x0c40); emit(0xfffc); require_equal();
    emit(0x0cad); emit(0x1234); emit(0x5678); emit(0xff80); require_equal();
  }
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 100) != 0) return 38;

  std::vector<uint8_t> played_samples;
  unsigned played_buffers = 0;
  uint32_t played_channels = 0, played_bits = 0;
  double played_rate = 0;
  bool interpolated = true;
  const ClassicSoundManagerOutput manager_output =
      [&](std::span<const uint8_t> samples, uint32_t channels, uint32_t bits,
          double rate, float, float, bool interpolate) -> std::shared_ptr<ClassicSoundPlayback> {
    played_samples.assign(samples.begin(), samples.end());
    ++played_buffers;
    played_channels = channels;
    played_bits = bits;
    played_rate = rate;
    interpolated = interpolate;
    return std::make_shared<TestSoundPlayback>();
  };
  std::shared_ptr<TestDoublePlayback> double_playback;
  bool double_drain_early = false;
  bool double_delay_completion = false;
  const ClassicDoubleBufferOutput double_output =
      [&](double rate, float left, float right) -> std::shared_ptr<ClassicDoubleBufferPlayback> {
    if (rate != 11025 || left != 0.5f || right != 0.25f) return {};
    double_playback = std::make_shared<TestDoublePlayback>();
    double_playback->drain_early = double_drain_early;
    double_playback->delay_completion = double_delay_completion;
    return double_playback;
  };
  for (unsigned capabilities : {0u, 0x1803u, 0x1c03u}) {
    resource_test = words({0, 1});
    failures.clear();
    emit(0x2b4f); emit(0xfff8);
    emit(0x203c); emit(0x736e); emit(0x6420); emit(0xa1ad);
    emit(0x4a80); require_equal();
    emit(0x2008); emit(0x0c80); emit(0); emit(capabilities | 0x08u); require_equal();
    emit(0xbfed); emit(0xfff8); require_equal();
    emit(0xa9f4);
    finish_checks();
    if (run(zero, resource_test, second, 100, {}, nullptr, {}, nullptr,
            capabilities ? manager_output : ClassicSoundManagerOutput{}, nullptr,
            capabilities == 0x1c03 ? double_output : ClassicDoubleBufferOutput{}, {}) != 0)
      return 38;
  }
  resource_test = words({0, 1});
  failures.clear();
  const std::array<unsigned, 22> double_callback_code{
      0x40c0, 0x0240, 0x0700, 0x6602, 0xafff,
      0x206f, 4, 0x2028, 4, 0x0800, 0, 0x6702, 0xafff,
      0x217c, 0, 5, 4, 0x5278, 0x4804, 0x4e74, 8, 0x4e71};
  for (size_t i = 0; i < double_callback_code.size(); ++i) {
    emit(0x31fc); emit(double_callback_code[i]); emit(0x5000 + i * 2);
  }
  emit(0x21fc); emit(1); emit(8); emit(0x4900);
  emit(0x21fc); emit(11025); emit(0); emit(0x4908);
  emit(0x21fc); emit(0); emit(0x4a00); emit(0x490c);
  emit(0x21fc); emit(0); emit(0x4b00); emit(0x4910);
  emit(0x21fc); emit(0); emit(0x5000); emit(0x4914);
  for (unsigned buffer : {0x4a00u, 0x4b00u}) {
    emit(0x21fc); emit(0); emit(2); emit(buffer);
    emit(0x21fc); emit(0); emit(buffer == 0x4a00 ? 1 : 5); emit(buffer + 4);
    emit(0x31fc); emit(0x80ff); emit(buffer + 16);
  }
  emit(0x558f); emit(0x4878); emit(0x4800); emit(0x3f3c); emit(5);
  emit(0x42a7); emit(0x42a7); emit(0xa807); emit(0x301f); emit(0x4a40); require_equal();
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x4878); emit(0x1234);
  emit(0x203c); emit(0x0020); emit(8); emit(0xa800);
  emit(0x301f); emit(0x0c40); emit(0xffce); require_equal();
  emit(0x558f); emit(0x4878); emit(0x1234); emit(0x4878); emit(0x4900);
  emit(0x203c); emit(0x0020); emit(8); emit(0xa800);
  emit(0x301f); emit(0x0c40); emit(0xff33); require_equal();
  emit(0x558f); emit(0x2f3c); emit(0x0080); emit(0x0040);
  emit(0x203c); emit(0x0230); emit(0x0018); emit(0xa800);
  emit(0x301f); emit(0x4a40); require_equal();
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x4878); emit(0x4900);
  emit(0x203c); emit(0x0020); emit(8); emit(0xa800); emit(0x301f); emit(0x4a40); require_equal();
  emit(0x558f); emit(0x2f3c); emit(0x0040); emit(0x0080);
  emit(0x203c); emit(0x0230); emit(0x0018); emit(0xa800);
  emit(0x301f); emit(0x4a40); require_equal();
  emit(0x0c78); emit(2); emit(0x4804); emit(0x66f8);
  emit(0x40c0); emit(0x0240); emit(0x0700); require_equal();
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x1f3c); emit(1);
  emit(0xa801); emit(0x301f); emit(0x4a40); require_equal();
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 2000, {}, nullptr, {}, nullptr, manager_output,
          nullptr, double_output) != 0 || !double_playback ||
      double_playback->submitted != 3 || !double_playback->stopped ||
      double_playback->left != 0.25f || double_playback->right != 0.5f) return 38;
  double_drain_early = true;
  if (run(zero, resource_test, second, 2000, {}, nullptr, {}, nullptr, manager_output,
          nullptr, double_output) != 0 || !double_playback ||
      double_playback->submitted != 2 || !double_playback->stopped) return 38;
  double_drain_early = false;
  double_delay_completion = true;
  struct DoubleCallbackPresentation : CloseIntegratedPresentation {
    std::shared_ptr<TestDoublePlayback>& playback;
    unsigned geometry_checks = 0, sync_during_callback = 0, geometry_during_callback = 0;
    explicit DoubleCallbackPresentation(std::shared_ptr<TestDoublePlayback>& value)
        : playback(value) {}
    bool take_close_request(bool& requested) override { requested = false; return true; }
    bool synchronize(uint16_t width, uint16_t height,
                     std::span<const ClassicIntegratedWindow> windows,
                     std::span<const ClassicIntegratedMenu> menus,
                     std::span<const uint8_t> pixels,
                     std::span<const uint8_t> colors) override {
      if (playback && playback->callback_in_progress) ++sync_during_callback;
      return CloseIntegratedPresentation::synchronize(width, height, windows, menus, pixels, colors);
    }
    bool take_geometry_request(ClassicIntegratedGeometryRequest&, bool& found) override {
      ++geometry_checks;
      if (playback && playback->callback_in_progress) ++geometry_during_callback;
      found = false;
      return true;
    }
  } double_presentation(double_playback);
  struct DoubleCallbackQuickDraw : TextQuickDraw {
    std::shared_ptr<TestDoublePlayback>& playback;
    unsigned calls = 0, during_callback = 0;
    explicit DoubleCallbackQuickDraw(std::shared_ptr<TestDoublePlayback>& value)
        : playback(value) {}
    bool present(std::span<const uint8_t>, std::span<const uint8_t>, bool) override {
      ++calls;
      if (playback && playback->callback_in_progress) ++during_callback;
      return true;
    }
  } double_quickdraw(double_playback);
  Bytes slow_callback_test = resource_test;
  const Bytes callback_header = words({0x21fc, 0, 0x5000, 0x4914});
  const auto callback_header_at = std::search(slow_callback_test.begin(), slow_callback_test.end(),
                                               callback_header.begin(), callback_header.end());
  if (callback_header_at == slow_callback_test.end()) return 38;
  *(callback_header_at + 4) = 0x51;
  Bytes slow_callback_prefix = words({
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x31fc, 0x323c, 0x5100, 0x31fc, 0x1000, 0x5102,
      0x31fc, 0x51c9, 0x5104, 0x31fc, 0xfffe, 0x5106,
      0x31fc, 0x4ef8, 0x5108, 0x31fc, 0x5000, 0x510a});
  slow_callback_prefix.insert(slow_callback_prefix.end(), slow_callback_test.begin() + 4,
                              slow_callback_test.end());
  double_playback.reset();
  const int double_presentation_result =
      run(zero, slow_callback_prefix, second, 12000, {}, nullptr, {}, &double_presentation,
          manager_output, &double_quickdraw, double_output);
  if (double_presentation_result != 0 ||
      !double_playback || !double_presentation.geometry_checks ||
      !double_presentation.synchronizations || !double_quickdraw.calls ||
      double_presentation.geometry_during_callback || double_presentation.sync_during_callback ||
      double_quickdraw.during_callback) {
    std::fprintf(stderr, "integrated sound doubleback: result=%d geometry=%u during=%u/%u/%u\n",
                 double_presentation_result, double_presentation.geometry_checks,
                 double_presentation.geometry_during_callback, double_presentation.sync_during_callback,
                 double_quickdraw.during_callback);
    return 38;
  }
  double_delay_completion = false;

  resource_test = words({0, 1});
  failures.clear();
  const std::array<unsigned, 12> sound_callback_code{
      0x206f, 4, 0x31d0, 0x4806, 0x202f, 8, 0x21c0, 0x4808,
      0x31fc, 1, 0x4804, 0x205f};
  played_buffers = 0;
  for (size_t i = 0; i < sound_callback_code.size(); ++i) {
    emit(0x31fc); emit(sound_callback_code[i]); emit(0x5000 + i * 2);
  }
  emit(0x31fc); emit(0x504f); emit(0x5018);
  emit(0x31fc); emit(0x4ed0); emit(0x501a);
  emit(0x21fc); emit(0); emit(2); emit(0x4904);
  emit(0x21fc); emit(0x2b78); emit(0); emit(0x4908);
  emit(0x31fc); emit(0x80ff); emit(0x4916);
  emit(0x558f); emit(0x4878); emit(0x4800); emit(0x3f3c); emit(5);
  emit(0x2f3c); emit(0); emit(0x84); emit(0x4878); emit(0x5000); emit(0xa807);
  emit(0x301f); emit(0x4a40); require_equal();
  emit(0x31fc); emit(81); emit(0x4a00);
  emit(0x21fc); emit(0xffff); emit(0xfffe); emit(0x4a04);
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x4878); emit(0x4a00);
  emit(0x4227); emit(0xa803); emit(0x301f); emit(0x0c40); emit(0xffce); require_equal();
  emit(0x21fc); emit(0); emit(0x4900); emit(0x4a04);
  emit(0x21fc); emit(0); emit(2); emit(0x4910);
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x4878); emit(0x4a00);
  emit(0x4227); emit(0xa803); emit(0x301f); emit(0x4a40); require_equal();
  emit(0x42b8); emit(0x4910);
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x4878); emit(0x4a00);
  emit(0x4227); emit(0xa803); emit(0x301f); emit(0x4a40); require_equal();
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x3f3c); emit(24);
  emit(0x4878); emit(0x4b00); emit(0x203c); emit(0x0010); emit(8); emit(0xa800);
  emit(0x301f); emit(0x4a40); require_equal();
  emit(0x0c38); emit(1); emit(0x4b0c); require_equal();
  emit(0x0cb8); emit(0); emit(0x2000); emit(0x4b04); require_equal();
  emit(0x0cb8); emit(0); emit(0x1000); emit(0x4b08); require_equal();
  emit(0x31fc); emit(13); emit(0x4a00);
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x4878); emit(0x4a00);
  emit(0x4227); emit(0xa803); emit(0x301f); emit(0x4a40); require_equal();
  emit(0x0c78); emit(1); emit(0x4804); emit(0x66f8);
  emit(0x0c78); emit(13); emit(0x4806); require_equal();
  emit(0x2038); emit(0x4808); emit(0xb0b8); emit(0x4800); require_equal();
  emit(0x558f); emit(0x2f38); emit(0x4800); emit(0x1f3c); emit(1);
  emit(0xa801); emit(0x301f); emit(0x4a40); require_equal();
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 40000, {}, nullptr, {}, nullptr, manager_output) != 0 ||
      played_buffers != 2 ||
      played_samples != std::vector<uint8_t>({0x80, 0xff}) ||
      played_channels != 1 || played_bits != 8 || played_rate != 11128.0 || interpolated)
    return 38;

  Bytes qd_zero = zero;
  w32(qd_zero, 4, 512);
  struct StillDownQuickDraw : TextQuickDraw {
    bool down = false;
    bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
      event = {};
      event.available = true;
      event.modifiers = down ? 0 : 0x0080;
      found = false;
      return true;
    }
  };
  struct StillDownIntegrated : MenuCapturePresentation {
    StillDownQuickDraw input;
    bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                     bool& found) override {
      return input.input_event(mask, consume, event, found);
    }
  };
  for (int mouse_down : {-1, 0, 1}) for (unsigned queued : {0u, 1u, 2u, 3u}) {
    resource_test = words({0, 1});
    failures.clear();
    const unsigned node = queued ? 0x4800 : 0;
    emit(0x21fc); emit(0); emit(node); emit(0x014c);
    emit(0x21fc); emit(0); emit(node); emit(0x0150);
    if (queued) {
      emit(0x4278); emit(0x4800); emit(0x4278); emit(0x4802);
      emit(0x31fc); emit(queued); emit(0x4806);
    }
    emit(0x2b4f); emit(0xfe58);
    emit(0x3f3c); emit(0x1234);
    if (queued & 1) {
      emit(0x303c); emit(0xa973); emit(0xa746); emit(0x4e90);
    } else emit(0xa973);
    emit(0x0c17); emit(queued == 1 || queued == 2 || mouse_down == 0 ? 0 : 1);
    require_equal();
    emit(0x0c2f); emit(0); emit(1); require_equal();
    emit(0x548f); emit(0xbfed); emit(0xfe58); require_equal();
    emit(0x0cb8); emit(0); emit(node); emit(0x014c); require_equal();
    emit(0x0cb8); emit(0); emit(node); emit(0x0150); require_equal();
    emit(0xa9f4); finish_checks();
    StillDownQuickDraw input;
    input.down = mouse_down == 1;
    StillDownIntegrated integrated;
    integrated.input.down = input.down;
    if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {},
            mouse_down < 0 ? nullptr : &input) != 0 ||
        (mouse_down >= 0 &&
         run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, &integrated) != 0)) {
      std::fprintf(stderr, "68k StillDown mouse state, queue or Pascal result failed "
                   "(queued=%u down=%d)\n", queued, mouse_down);
      return 50;
    }
  }
  auto drag_sample = [](int16_t v, int16_t h, bool down) {
    ClassicInputEvent event;
    event.available = true; event.v = v; event.h = h;
    event.modifiers = down ? 0 : 0x0080;
    return event;
  };
  auto region_drag_fixture = [&](unsigned axis, uint32_t expected, bool callable,
                                 bool custom_pattern, int16_t origin_v, int16_t origin_h) {
    resource_test = words({0, 1});
    failures.clear();
    emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
    emit(0x486d); emit(0xfe70); emit(0xaa48);
    emit(0x2f2d); emit(0xfe70); emit(0xa873);
    emit(0x3f3c); emit((uint16_t)origin_h); emit(0x3f3c); emit((uint16_t)origin_v); emit(0xa878);
    emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfe7c);
    emit(0x2f08);
    for (int value : {40 + origin_h, 30 + origin_v, 50 + origin_h, 40 + origin_v}) {
      emit(0x3f3c); emit((uint16_t)value);
    }
    emit(0xa8de);
    for (auto [address, value] : {
         std::pair{0xfe80u, (uint32_t)(uint16_t)(20 + origin_v) << 16 | (uint16_t)(20 + origin_h)},
         std::pair{0xfe84u, (uint32_t)(uint16_t)(100 + origin_v) << 16 | (uint16_t)(100 + origin_h)},
         std::pair{0xfe88u, (uint32_t)(uint16_t)origin_v << 16 | (uint16_t)origin_h},
         std::pair{0xfe8cu, (uint32_t)(uint16_t)(120 + origin_v) << 16 | (uint16_t)(120 + origin_h)}}) {
      emit(0x2b7c); emit(value >> 16); emit(value & 0xffff); emit(address);
    }
    emit(0x42ad); emit(0xfe60); emit(0x42ad); emit(0xfe64);
    emit(0x41fa); const unsigned action_patch = resource_test.size(); emit(0);
    emit(0x2b48); emit(0xfe68);
    emit(0x41fa); const unsigned hook_patch = resource_test.size(); emit(0);
    emit(0x21c8); emit(0x09f6);
    if (custom_pattern) {
      emit(0x21fc); emit(0xffff); emit(0xffff); emit(0x0a34);
      emit(0x21fc); emit(0xffff); emit(0xffff); emit(0x0a38);
    }
    emit(0x2a3c); emit(0x1122); emit(0x3344);
    emit(0x2b4f); emit(0xfe58);
    emit(0x598f); emit(0x2f2d); emit(0xfe7c);
    emit(0x2f3c); emit((uint16_t)(30 + origin_v)); emit((uint16_t)(40 + origin_h));
    emit(0x486d); emit(0xfe80); emit(0x486d); emit(0xfe88);
    emit(0x3f3c); emit(axis); emit(0x2f2d); emit(0xfe68);
    const unsigned trap = custom_pattern ? 0xa926 : 0xa905;
    if (callable) {
      emit(0x303c); emit(trap); emit(0xa746); emit(0x4e90);
    } else emit(trap);
    emit(0x201f); emit(0x0c80); emit(expected >> 16); emit(expected & 0xffff); require_equal();
    emit(0xbfed); emit(0xfe58); require_equal();
    emit(0x0c85); emit(0x1122); emit(0x3344); require_equal();
    emit(0x202d); emit(0xfe60); emit(0xb0ad); emit(0xfe64); require_equal();
    emit(0x4a80); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
    emit(0x206d); emit(0xfe7c); emit(0x2050);
    emit(0x0ca8); emit((uint16_t)(30 + origin_v)); emit((uint16_t)(40 + origin_h)); emit(2);
    require_equal();
    emit(0x486d); emit(0xfe74); emit(0xa874);
    emit(0x202d); emit(0xfe74); emit(0xb0ad); emit(0xfe70); require_equal();
    emit(0xa9f4); finish_checks();
    w16(resource_test, action_patch, resource_test.size() - action_patch);
    emit(0x52ad); emit(0xfe60); emit(0x7aff); emit(0x4e75);
    w16(resource_test, hook_patch, resource_test.size() - hook_patch);
    emit(0x202d); emit(0xfe60); emit(0x222d); emit(0xfe64); emit(0x5281);
    emit(0xb081); emit(0x6702); emit(0xafff);
    emit(0x52ad); emit(0xfe64); emit(0x7afe); emit(0x4e75);
  };
  for (unsigned test = 0; test < 6; ++test) {
    const unsigned axis = test == 1 ? 1 : test == 2 ? 2 : 0;
    const uint32_t expected = test == 1 ? 20 : test == 2 ? 20u << 16 :
        test == 3 ? 69u << 16 | 59 : test == 4 ? 0x80008000 :
        test == 5 ? 5u << 16 | 5 : 15u << 16 | 15;
    region_drag_fixture(axis, expected, test & 1, test == 5,
                        test == 5 ? 200 : 0, test == 5 ? 100 : 0);
    RegionTrackingQuickDraw tracking;
    tracking.samples = {drag_sample(30, 40, true), drag_sample(50, 60, true),
        drag_sample(test == 3 ? 110 : test == 4 ? 120 : test == 0 ? 45 : 50,
                    test == 3 ? 110 : test == 0 ? 55 : 60, false)};
    if (test == 5)
      tracking.samples = {drag_sample(30, 40, true), drag_sample(150, 150, true),
                          drag_sample(35, 45, true), drag_sample(35, 45, false)};
    if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &tracking) != 0 ||
        tracking.next_sample != tracking.samples.size() || !tracking.drew_outline ||
        std::any_of(tracking.last_pixels.begin(), tracking.last_pixels.end(),
                    [](uint8_t pixel) { return pixel != 0; })) {
      std::fprintf(stderr, "68k region drag tracking, constraints or outline restoration failed (%u)\n",
                   test);
      return 50;
    }
  }
  region_drag_fixture(3, 0, false, false, 0, 0);
  RegionTrackingQuickDraw invalid_drag;
  invalid_drag.samples = {drag_sample(30, 40, false)};
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &invalid_drag) != 126) {
    std::fprintf(stderr, "68k region drag accepted an invalid axis\n");
    return 50;
  }
  region_drag_fixture(0, 0, false, false, 0, 0);
  for (bool interrupted : {false, true}) {
    RegionTrackingQuickDraw unavailable_drag;
    if (interrupted) unavailable_drag.samples = {drag_sample(30, 40, true)};
    if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &unavailable_drag) != 126) {
      std::fprintf(stderr, "68k region drag accepted unavailable mouse tracking\n");
      return 50;
    }
  }
  resource_test = words({0, 1});
  failures.clear();
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa9cc);
  emit(0x2b7c); emit(0); emit(0); emit(0xfe80);
  emit(0x2b7c); emit(60); emit(80); emit(0xfe84);
  emit(0x2b7c); emit(0x6162); emit(0x0d64); emit(0xfe90);
  emit(0x1b7c); emit('e'); emit(0xfe94);
  emit(0x598f); emit(0x486d); emit(0xfe80); emit(0x486d); emit(0xfe80); emit(0xa9d2);
  emit(0x205f); emit(0x2008); emit(0x4a80); emit(0x6602); emit(0xafff);
  emit(0x2b48); emit(0xfffc);
  emit(0x486d); emit(0xfe90); emit(0x2f3c); emit(0); emit(5);
  emit(0x2f08); emit(0xa9cf);
  emit(0x206d); emit(0xfffc); emit(0x2250);
  emit(0x0c69); emit(5); emit(60); require_equal();
  emit(0x0c69); emit(5); emit(32); require_equal();
  emit(0x0c69); emit(2); emit(94); require_equal();
  emit(0x0c69); emit(3); emit(98); require_equal();
  emit(0x2f08); emit(0xa9d8);
  emit(0x2f3c); emit(0); emit(1); emit(0x2f3c); emit(0); emit(4);
  emit(0x2f2d); emit(0xfffc); emit(0xa9d1);
  emit(0x2f2d); emit(0xfffc); emit(0xa9d5);
  emit(0x0c78); emit(3); emit(0x0ab0); require_equal();
  // TEToScrap/TEFromScrap are library glue, not A-line traps.
  emit(0x598f); emit(0x42a7); emit(0x2f3c); emit(0x5445); emit(0x5854);
  emit(0x486d); emit(0xfe70); emit(0xa9fd); emit(0x201f);
  emit(0x0c80); emit(0xffff); emit(0xff9a); require_equal();
  emit(0x598f); emit(0xa9fc); emit(0x201f); emit(0x4a80); require_equal();
  emit(0x598f); emit(0x2f3c); emit(0); emit(3);
  emit(0x2f3c); emit(0x5445); emit(0x5854);
  emit(0x2078); emit(0x0ab4); emit(0x2050); emit(0x2f08); emit(0xa9fe);
  emit(0x201f); emit(0x4a80); require_equal();
  emit(0x4278); emit(0x0ab0); emit(0x2078); emit(0x0ab4);
  emit(0x2250); emit(0x4291);
  emit(0x598f); emit(0x2f38); emit(0x0ab4);
  emit(0x2f3c); emit(0x5445); emit(0x5854); emit(0x486d); emit(0xfe70);
  emit(0xa9fd); emit(0x201f); emit(0x0c80); emit(0); emit(3); require_equal();
  emit(0x31c0); emit(0x0ab0);
  emit(0x2078); emit(0x0ab4); emit(0x2250);
  emit(0x0c69); emit(0x620d); emit(0); require_equal();
  emit(0x0c29); emit('d'); emit(2); require_equal();
  emit(0x3f3c); emit(0x7f5a); emit(0x2f2d); emit(0xfffc); emit(0xa9dc);
  emit(0x2f2d); emit(0xfffc); emit(0xa9db);
  emit(0x3f3c); emit(8); emit(0x2f2d); emit(0xfffc); emit(0xa9dc);
  emit(0x206d); emit(0xfffc); emit(0x2250);
  emit(0x0c69); emit(5); emit(60); require_equal();
  emit(0x0c69); emit(4); emit(32); require_equal();
  emit(0x2269); emit(62); emit(0x2251);
  emit(0x0c91); emit(0x615a); emit(0x620d); require_equal();
  emit(0x0c29); emit('e'); emit(4); require_equal();
  emit(0x2f3c); emit(0); emit(9); emit(0x4267);
  emit(0x2f2d); emit(0xfffc); emit(0xa9d4);
  emit(0x206d); emit(0xfffc); emit(0x2250);
  emit(0x0c69); emit(1); emit(32); require_equal();
  emit(0x2f3c); emit(0); emit(17); emit(0x3f3c); emit(0x0001);
  emit(0x2f2d); emit(0xfffc); emit(0xa9d4); emit(0x2250);
  emit(0x0c69); emit(1); emit(32); require_equal();
  emit(0x0c69); emit(2); emit(34); require_equal();
  emit(0x2f3c); emit(0); emit(9); emit(0x3f3c); emit(0x7f00);
  emit(0x2f2d); emit(0xfffc); emit(0xa9d4); emit(0x2250);
  emit(0x0c69); emit(1); emit(32); require_equal();
  emit(0x0c69); emit(1); emit(34); require_equal();
  emit(0x598f); emit(0x2f08); emit(0xa9cb); emit(0x225f);
  emit(0x2450); emit(0xb3ea); emit(62); require_equal();
  emit(0x3f3c); emit(2); emit(0x3f3c); emit(3);
  emit(0x2f08); emit(0xa9dd);
  emit(0x2250); emit(0x0c69); emit(3); emit(0); require_equal();
  emit(0x0c69); emit(2); emit(2); require_equal();
  emit(0x486d); emit(0xfe80); emit(0x2f08); emit(0xa9d3);
  emit(0x2250); emit(0x337c); emit(18); emit(6);
  emit(0x2f08); emit(0xa9d0); emit(0x2250);
  emit(0x0c69); emit(3); emit(94); require_equal();
  emit(0x0c69); emit(2); emit(98); require_equal();
  emit(0x2f08); emit(0xa9cd);
  emit(0xa9f4);
  finish_checks();
  TextQuickDraw text_qd;
  for (const Bytes& invalid : {
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x2f3c, 0x8200, 0x7ffe, 0xa8b5}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e,
             0x42a7, 0x3f3c, 0xffff, 0x4267, 0x2f3c, 0x8008, 0x001e, 0xa8b5}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x558f,
             0x42a7, 0x42a7, 0x42a7, 0x4878, 1, 0x42a7, 0x4878, 0x4800,
             0x4878, 0x4804, 0x2f3c, 0x821c, 0xfffe, 0xa8b5}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x558f,
             0x42a7, 0x42a7, 0x42a7, 0x42a7, 0x42a7, 0x4878, 0x4801,
             0x4878, 0x4804, 0x2f3c, 0x821c, 0xfffe, 0xa8b5})}) {
    if (run(qd_zero, invalid, second, 100, {}, nullptr, {}, nullptr, {}, &text_qd) != 126) {
      std::fprintf(stderr, "68k ScriptUtil accepted an invalid selector, length or output\n");
      return 50;
    }
  }
  const char* old_scrap = std::getenv("COCAINE_CLASSIC_LOCAL_SCRAP");
  const bool had_old_scrap = old_scrap != nullptr;
  const std::string old_scrap_value = old_scrap ? old_scrap : "";
  if (setenv("COCAINE_CLASSIC_LOCAL_SCRAP", "1", 1) != 0) return 50;
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &text_qd) != 0 ||
      !text_qd.draws || !text_qd.erases || !text_qd.inversions) {
    std::fprintf(stderr, "68k TextEdit editing or drawing failed\n");
    return 50;
  }
  const Bytes invalid_te = words({
    0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa9cc,
    0x42a7, 0xa9d7
  });
  const Bytes invalid_te_input = words({
    0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa9cc,
    0x2b7c, 0, 0, 0xfe80, 0x2b7c, 60, 80, 0xfe84,
    0x598f, 0x486d, 0xfe80, 0x486d, 0xfe80, 0xa9d2, 0x205f,
    0x42a7, 0x2f3c, 0, 1, 0x2f08, 0xa9cf
  });
  const Bytes oversized_te_input = words({
    0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa9cc,
    0x2b7c, 0, 0, 0xfe80, 0x2b7c, 60, 80, 0xfe84,
    0x598f, 0x486d, 0xfe80, 0x486d, 0xfe80, 0xa9d2, 0x205f,
    0x486d, 0xfe90, 0x2f3c, 0, 0x8000, 0x2f08, 0xa9cf
  });
  const Bytes self_referential_te = words({
    0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa9cc,
    0x2b7c, 0, 0, 0xfe80, 0x2b7c, 60, 80, 0xfe84,
    0x598f, 0x486d, 0xfe80, 0x486d, 0xfe80, 0xa9d2, 0x205f,
    0x2250, 0x2348, 62, 0x3f3c, 'x', 0x2f08, 0xa9dc
  });
  for (const Bytes& invalid :
       {invalid_te, invalid_te_input, oversized_te_input, self_referential_te}) {
    if (run(qd_zero, invalid, second, 500, {}, nullptr, {}, nullptr, {}, &text_qd) != 126) {
      std::fprintf(stderr, "68k TextEdit accepted invalid input\n");
      return 50;
    }
  }
  auto click_fixture = [&](bool mac_roman = false) {
    resource_test = words({0, 1});
    failures.clear();
    emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa9cc);
    emit(0x2b7c); emit(0); emit(0); emit(0xfe80);
    emit(0x2b7c); emit(60); emit(160); emit(0xfe84);
    emit(0x2b7c); emit(mac_roman ? 0x6361 : 0x6865); emit(mac_roman ? 0x668e : 0x6c6c); emit(0xfe90);
    emit(0x2b7c); emit(mac_roman ? 0xd16e : 0x6f20); emit(mac_roman ? 0x618b : 0x776f); emit(0xfe94);
    emit(0x2b7c); emit(mac_roman ? 0x7665 : 0x726c); emit(mac_roman ? 0x7300 : 0x6400); emit(0xfe98);
    emit(0x598f); emit(0x486d); emit(0xfe80); emit(0x486d); emit(0xfe80); emit(0xa9d2);
    emit(0x205f); emit(0x2b48); emit(0xfffc);
    emit(0x486d); emit(0xfe90); emit(0x2f3c); emit(0); emit(11);
    emit(0x2f08); emit(0xa9cf); emit(0x2f08); emit(0xa9d8);
  };
  auto click = [&](unsigned h, bool extend) {
    emit(0x2f3c); emit(0); emit(h); emit(0x3f3c); emit(extend ? 1 : 0);
    emit(0x2f2d); emit(0xfffc); emit(0xa9d4);
  };
  auto click_selection = [&](unsigned start, unsigned end) {
    emit(0x206d); emit(0xfffc); emit(0x2250);
    emit(0x0c69); emit(start); emit(32); require_equal();
    emit(0x0c69); emit(end); emit(34); require_equal();
  };
  auto sample = [](int16_t h, bool down) {
    ClassicInputEvent event;
    event.available = true; event.h = h; event.modifiers = down ? 0 : 0x0080;
    return event;
  };
  click_fixture();
  click(12, false);
  click_selection(2, 4);
  emit(0xa9f4); finish_checks();
  TextTrackingQuickDraw drag_qd;
  drag_qd.samples = {sample(12, true), sample(44, true), sample(4, true), sample(28, false)};
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &drag_qd) != 0 ||
      drag_qd.next_sample != drag_qd.samples.size() || drag_qd.inversions < 4) {
    std::fprintf(stderr, "68k TextEdit drag selection failed\n");
    return 50;
  }
  click_fixture();
  click(12, false);
  click_selection(2, 2);
  // An old click at the same offset must not be interpreted as a double click.
  emit(0x237c); emit(0xffff); emit(0xff9c); emit(46);
  click(12, false);
  click_selection(2, 2);
  click(12, false);
  click_selection(0, 5);
  click(60, true);
  click_selection(0, 8);
  emit(0xa9f4); finish_checks();
  TextTrackingQuickDraw double_qd;
  double_qd.samples = {sample(12, false), sample(12, false), sample(12, false), sample(60, false)};
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &double_qd) != 0 ||
      double_qd.next_sample != double_qd.samples.size()) {
    std::fprintf(stderr, "68k TextEdit double-click or extension failed\n");
    return 50;
  }
  click_fixture(true);
  click(28, false); click(28, false); click_selection(0, 4);
  click(36, false); click(36, false); click_selection(4, 5);
  click(60, false); click(60, false); click_selection(5, 11);
  emit(0xa9f4); finish_checks();
  TextTrackingQuickDraw roman_qd;
  roman_qd.samples = {sample(28, false), sample(28, false), sample(36, false),
                      sample(36, false), sample(60, false), sample(60, false)};
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &roman_qd) != 0 ||
      roman_qd.next_sample != roman_qd.samples.size()) {
    std::fprintf(stderr, "68k TextEdit MacRoman word selection failed\n");
    return 50;
  }
  click_fixture();
  click(12, false);
  click(12, false);
  click_selection(0, 11);
  emit(0xa9f4); finish_checks();
  TextTrackingQuickDraw word_drag_qd;
  word_drag_qd.samples = {sample(12, false), sample(12, true), sample(76, false)};
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &word_drag_qd) != 0 ||
      word_drag_qd.next_sample != word_drag_qd.samples.size()) {
    std::fprintf(stderr, "68k TextEdit word drag failed\n");
    return 50;
  }
  click_fixture();
  emit(0x206d); emit(0xfffc); emit(0x2250); emit(0x337c); emit(40); emit(6);
  emit(0x2f08); emit(0xa9d0);
  click(100, false); click(100, false);
  click_selection(5, 5);
  emit(0xa9f4); finish_checks();
  TextTrackingQuickDraw wrapped_qd;
  wrapped_qd.samples = {sample(100, false), sample(100, false)};
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &wrapped_qd) != 0) {
    std::fprintf(stderr, "68k TextEdit selected a word on the next wrapped line\n");
    return 50;
  }
  click_fixture();
  click(12, false);
  emit(0xa9f4);
  TextTrackingQuickDraw unavailable_qd;
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &unavailable_qd) != 126) {
    std::fprintf(stderr, "68k TextEdit accepted unavailable mouse input\n");
    return 50;
  }
  TextTrackingQuickDraw interrupted_qd;
  interrupted_qd.samples = {sample(12, true)};
  if (run(qd_zero, resource_test, second, 5000, {}, nullptr, {}, nullptr, {}, &interrupted_qd) != 126) {
    std::fprintf(stderr, "68k TextEdit accepted interrupted mouse tracking\n");
    return 50;
  }
  resource_test = words({0, 1});
  failures.clear();
  auto scrap_result = [&](int expected) {
    emit(0x201f); emit(0x0c80); emit((uint32_t)expected >> 16);
    emit((uint32_t)expected & 0xffff); require_equal();
  };
  auto scrap_get = [&](unsigned type_hi, unsigned type_lo, bool destination, bool indirect) {
    emit(0x598f);
    if (destination) { emit(0x2f2d); emit(0xfffc); }
    else emit(0x42a7);
    emit(0x2f3c); emit(type_hi); emit(type_lo);
    emit(0x486d); emit(0xfe70);
    if (indirect) emit(0x4e92); else emit(0xa9fd);
  };
  emit(0x598f); emit(0xa9f9); scrap_result(0x960);
  emit(0x598f); emit(0xa9fc); scrap_result(0);
  emit(0x0c78); emit(1); emit(0x0968); require_equal();
  emit(0x2b7c); emit(0x6162); emit(0x6300); emit(0xfe80);
  emit(0x598f); emit(0x2f3c); emit(0); emit(3);
  emit(0x2f3c); emit(0x5445); emit(0x5854); emit(0x486d); emit(0xfe80);
  emit(0xa9fe); scrap_result(0);
  // Source aliases the manager handle; growing it must preserve the input.
  emit(0x7008); emit(0xa122);
  emit(0x598f); emit(0x2f3c); emit(0); emit(3);
  emit(0x2f3c); emit(0x5049); emit(0x4354);
  emit(0x2078); emit(0x0964); emit(0x2050); emit(0x5088);
  emit(0x2f08); emit(0xa9fe); scrap_result(0);
  emit(0x598f); emit(0x2f3c); emit(0); emit(1);
  emit(0x2f3c); emit(0x5445); emit(0x5854); emit(0x486d); emit(0xfe80);
  emit(0xa9fe); scrap_result(0);
  emit(0x7000); emit(0xa122); emit(0x2b48); emit(0xfffc);
  emit(0x303c); emit(0xa9fd); emit(0xa746); emit(0x2448);
  scrap_get(0x5445, 0x5854, true, true); scrap_result(3);
  emit(0x0cad); emit(0); emit(8); emit(0xfe70); require_equal();
  emit(0x206d); emit(0xfffc); emit(0x2250);
  emit(0x0c69); emit(0x6162); emit(0); require_equal();
  emit(0x0c29); emit('c'); emit(2); require_equal();
  scrap_get(0x5049, 0x4354, false, false); scrap_result(3);
  emit(0x0cad); emit(0); emit(20); emit(0xfe70); require_equal();
  scrap_get(0x7374, 0x796c, true, false); scrap_result(-102);
  emit(0x0cad); emit(0); emit(20); emit(0xfe70); require_equal();
  emit(0x598f); emit(0x2f3c); emit(0xffff); emit(0xffff);
  emit(0x2f3c); emit(0x5445); emit(0x5854); emit(0x486d); emit(0xfe80);
  emit(0xa9fe); scrap_result(-50);
  emit(0x598f); emit(0xa9fa); scrap_result(-36);
  emit(0x598f); emit(0xa9fb); scrap_result(0);
  emit(0x598f); emit(0xa9fc); scrap_result(0);
  emit(0x0c78); emit(2); emit(0x0968); require_equal();
  emit(0x0cb8); emit(0); emit(0); emit(0x0960); require_equal();
  scrap_get(0x5445, 0x5854, false, false); scrap_result(-102);
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 3000) != 0) {
    std::fprintf(stderr, "68k Scrap Manager trap fixture failed\n");
    return 50;
  }
  if ((had_old_scrap ? setenv("COCAINE_CLASSIC_LOCAL_SCRAP", old_scrap_value.c_str(), 1)
                     : unsetenv("COCAINE_CLASSIC_LOCAL_SCRAP")) != 0) return 50;
  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);             // save SP outside QuickDraw globals
  emit(0x2b7c); emit(0x1234); emit(0x5678); emit(0xfef2);
  emit(0x2b7c); emit(0x9abc); emit(0xdef0); emit(0xffc4);
  emit(0x0c38); emit(0x00ff); emit(0x08f3); require_equal();
  emit(0x486d); emit(0xffc0); emit(0xa86e); // InitGraf(-64(a5))
  emit(0x0c38); emit(0); emit(0x08f3); require_equal();
  emit(0x0cad); emit(0x000f); emit(0xffc0); emit(0); require_equal();
  emit(0x0c6d); emit(10); emit(0xff30); require_equal(); // wide-open region
  emit(0x0cad); emit(0x000f); emit(0xff30); emit(0xff3a); require_equal();
  emit(0x0cad); emit(0x000f); emit(0xff3a); emit(0xff3e); require_equal();
  emit(0x0cad); emit(0); emit(1); emit(0xff42); require_equal(); // randSeed
  emit(0x558f); emit(0xa861); emit(0x301f);
  emit(0x0c40); emit(16807); require_equal();
  emit(0x0cad); emit(0); emit(16807); emit(0xff42); require_equal();
  emit(0x598f); emit(0xa975); emit(0x201f); emit(0xb0b8); emit(0x016a); require_equal();
  emit(0x0cad); emit(0x00f0); emit(0); emit(0xff46); require_equal();
  emit(0x0c6d); emit(80); emit(0xff4a); require_equal();
  emit(0x0cad); emit(0); emit(0); emit(0xff4c); require_equal();
  emit(0x0c6d); emit(480); emit(0xff50); require_equal();
  emit(0x0c6d); emit(640); emit(0xff52); require_equal();
  emit(0x0c6d); emit(0x8000); emit(0xff74); require_equal(); // cursor mask
  emit(0x0cad); emit(0x77dd); emit(0x77dd); emit(0xff98); require_equal();
  emit(0x0cad); emit(0x8822); emit(0x8822); emit(0xffa0); require_equal();
  emit(0x0cad); emit(0xaa55); emit(0xaa55); emit(0xffa8); require_equal();
  emit(0x0cad); emit(0xffff); emit(0xffff); emit(0xffb0); require_equal();
  emit(0x0cad); emit(0); emit(0); emit(0xffb8); require_equal();
  emit(0x0cad); emit(0); emit(0); emit(0xffc0); require_equal(); // thePort
  emit(0x486d); emit(0xfff4); emit(0xa874); // save initial nil port
  emit(0x486d); emit(0xfe00); emit(0xa873); // select a port
  emit(0x0cad); emit(0x000f); emit(0xfe00); emit(0xffc0); require_equal();
  emit(0x303c); emit(0xa873); emit(0xa746);
  emit(0x2f2d); emit(0xfff4); emit(0x4e90); // restore nil through callable stub
  emit(0x0cad); emit(0); emit(0); emit(0xffc0); require_equal();
  emit(0x0cad); emit(0x1234); emit(0x5678); emit(0xfef2); require_equal();
  emit(0x0cad); emit(0x9abc); emit(0xdef0); emit(0xffc4); require_equal();
  emit(0x0c78); emit(80); emit(0x0106); require_equal();
  emit(0x0cb8); emit(0x00f0); emit(0); emit(0x0824); require_equal();
  emit(0x226d); emit(0xff46); emit(0x22bc); emit(0x5566); emit(0x7788);
  emit(0x227c); emit(0x00f0); emit(0x95fe); emit(0x32bc); emit(0xa55a);
  emit(0x0c51); emit(0xa55a); require_equal(); // last word of the screen
  emit(0x303c); emit(0xa86e); emit(0xa746);
  emit(0x486d); emit(0xffc0); emit(0x4e90); // callable trap
  emit(0x226d); emit(0xff46);
  emit(0x0c91); emit(0x5566); emit(0x7788); require_equal(); // screen retained
  emit(0xbfed); emit(0xfff8); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(qd_zero, resource_test, second, 300) != 0) return 39;
  for (const Bytes& invalid : {
      words({0, 1, 0x42a7, 0xa86e}),
      words({0, 1, 0x2f3c, 0, 0x40ca, 0xa86e}),
      words({0, 1, 0x2f3c, 0x000f, 0xffc1, 0xa86e}),
      words({0, 1, 0x2f3c, 0x0100, 0, 0xa86e}),
      words({0, 1, 0x2f0d, 0xa86e}),
      words({0, 1, 0x2f3c, 0x00f0, 202, 0xa86e}),
      words({0, 1, 0x2e7c, 0x00ff, 0xfffe, 0xa86e})}) {
    if (run(qd_zero, invalid, second) != 126) return 40;
  }

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);
  emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfff4);
  emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfff0);
  emit(0x2f2d); emit(0xfff4); emit(0x3f3c); emit(0); emit(0x3f3c); emit(0);
  emit(0x3f3c); emit(10); emit(0x3f3c); emit(10); emit(0xa8de);
  emit(0x2f2d); emit(0xfff0); emit(0x3f3c); emit(5); emit(0x3f3c); emit(5);
  emit(0x3f3c); emit(15); emit(0x3f3c); emit(15); emit(0xa8de);
  emit(0x2f2d); emit(0xfff4); emit(0x2f2d); emit(0xfff0);
  emit(0x2f2d); emit(0xfff4); emit(0xa8e5);
  emit(0x206d); emit(0xfff4); emit(0xa025);
  emit(0x0c80); emit(0); emit(44); require_equal();
  emit(0x2050); emit(0x0c50); emit(44); require_equal();
  emit(0x0ca8); emit(15); emit(15); emit(6); require_equal();
  emit(0x2f2d); emit(0xfff4); emit(0x2f2d); emit(0xfff0); emit(0xa8dc);
  emit(0x206d); emit(0xfff0); emit(0xa025);
  emit(0x0c80); emit(0); emit(44); require_equal();
  emit(0x2f2d); emit(0xfff4); emit(0xa8dd);
  emit(0x206d); emit(0xfff4); emit(0xa025);
  emit(0x0c80); emit(0); emit(10); require_equal();
  emit(0x2f2d); emit(0xfff0); emit(0x2f2d); emit(0xfff0);
  emit(0x2f2d); emit(0xfff4); emit(0xa8e4);
  emit(0x206d); emit(0xfff4); emit(0xa025);
  emit(0x0c80); emit(0); emit(44); require_equal();
  emit(0x2f2d); emit(0xfff4); emit(0x2f2d); emit(0xfff0);
  emit(0x2f2d); emit(0xfff4); emit(0xa8e7);
  emit(0x206d); emit(0xfff4); emit(0xa025);
  emit(0x0c80); emit(0); emit(10); require_equal();
  emit(0x2f2d); emit(0xfff0); emit(0x2f2d); emit(0xfff4);
  emit(0x2f2d); emit(0xfff4); emit(0xa8e6);
  emit(0x206d); emit(0xfff4); emit(0xa025);
  emit(0x0c80); emit(0); emit(44); require_equal();
  emit(0x2f2d); emit(0xfff4); emit(0x3f3c); emit(0); emit(0x3f3c); emit(0);
  emit(0x3f3c); emit(10); emit(0x3f3c); emit(10); emit(0xa8de);
  emit(0x2f2d); emit(0xfff0); emit(0x2f2d); emit(0xfff4);
  emit(0x2f2d); emit(0xfff4); emit(0xa8e6); // second input aliases destination
  emit(0x206d); emit(0xfff4); emit(0xa025);
  emit(0x0c80); emit(0); emit(36); require_equal();
  emit(0x2050); emit(0x0ca8); emit(5); emit(5); emit(2); require_equal();
  emit(0x0ca8); emit(15); emit(15); emit(6); require_equal();
  emit(0x2f2d); emit(0xfff4); emit(0x3f3c); emit(0); emit(0x3f3c); emit(0);
  emit(0x3f3c); emit(10); emit(0x3f3c); emit(10); emit(0xa8de);
  emit(0x303c); emit(0xa8e7); emit(0xa746); emit(0x2648);
  emit(0x2f2d); emit(0xfff4); emit(0x2f2d); emit(0xfff0);
  emit(0x2f2d); emit(0xfff0); emit(0x4e93);
  emit(0x206d); emit(0xfff0); emit(0xa025);
  emit(0x0c80); emit(0); emit(36); require_equal();
  emit(0x2f2d); emit(0xfff4); emit(0xa8d9);
  emit(0x2f2d); emit(0xfff0); emit(0xa8d9);
  emit(0xbfed); emit(0xfff8); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(qd_zero, resource_test, second, 300) != 0) return 40;
  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);
  emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfff4);
  emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfff0);
  emit(0x2f2d); emit(0xfff4); emit(0x3f3c); emit(0); emit(0x3f3c); emit(0);
  emit(0x3f3c); emit(10); emit(0x3f3c); emit(10); emit(0xa8de);
  emit(0x2f2d); emit(0xfff0); emit(0x3f3c); emit(5); emit(0x3f3c); emit(5);
  emit(0x3f3c); emit(15); emit(0x3f3c); emit(15); emit(0xa8de);
  emit(0x2f2d); emit(0xfff4); emit(0x2f2d); emit(0xfff0);
  emit(0x2f2d); emit(0xfff4); emit(0xa8e5);
  emit(0x2f2d); emit(0xfff4); emit(0x3f3c); emit(3);
  emit(0x3f3c); emit(0xfffe); emit(0xa8e0);
  emit(0x206d); emit(0xfff4); emit(0x2050);
  emit(0x0ca8); emit(0xfffe); emit(3); emit(2); require_equal();
  emit(0x0ca8); emit(13); emit(18); emit(6); require_equal();
  emit(0x558f); emit(0x2f3c); emit(0xffff); emit(4);
  emit(0x2f2d); emit(0xfff4); emit(0xa8e8); emit(0x101f);
  emit(0x0c00); emit(1); require_equal();
  emit(0x558f); emit(0x2f3c); emit(0xffff); emit(15);
  emit(0x2f2d); emit(0xfff4); emit(0xa8e8); emit(0x101f);
  emit(0x0c00); emit(0); require_equal();
  emit(0x2b7c); emit(0); emit(0); emit(0xffc0);
  emit(0x2b7c); emit(2); emit(4); emit(0xffc4);
  emit(0x558f); emit(0x486d); emit(0xffc0); emit(0x2f2d); emit(0xfff4);
  emit(0xa8e9); emit(0x101f); emit(0x0c00); emit(1); require_equal();
  emit(0x558f); emit(0x2f2d); emit(0xfff0); emit(0x2f2d); emit(0xfff4);
  emit(0xa8e3); emit(0x101f); emit(0x0c00); emit(0); require_equal();
  emit(0x2f2d); emit(0xfff4); emit(0x2f2d); emit(0xfff0); emit(0xa8dc);
  emit(0x558f); emit(0x2f2d); emit(0xfff0); emit(0x2f2d); emit(0xfff4);
  emit(0xa8e3); emit(0x101f); emit(0x0c00); emit(1); require_equal();
  emit(0x2f2d); emit(0xfff4); emit(0xa8d9);
  emit(0x2f2d); emit(0xfff0); emit(0xa8d9);
  emit(0xbfed); emit(0xfff8); require_equal();
  emit(0xa9f4);
  finish_checks();
  if (run(qd_zero, resource_test, second, 300) != 0) return 40;
  const Bytes locked_region = words({
    0, 1,
    0x598f, 0xa8d8, 0x205f, 0x2b48, 0xfff4,
    0x598f, 0xa8d8, 0x205f, 0x2b48, 0xfff0,
    0x2f2d, 0xfff4, 0x3f3c, 0, 0x3f3c, 0,
    0x3f3c, 10, 0x3f3c, 10, 0xa8de,
    0x2f2d, 0xfff0, 0x3f3c, 5, 0x3f3c, 5,
    0x3f3c, 15, 0x3f3c, 15, 0xa8de,
    0x206d, 0xfff4, 0xa029,
    0x2f2d, 0xfff4, 0x2f2d, 0xfff0, 0x2f2d, 0xfff4, 0xa8e5,
    0xa9f4
  });
  if (run(qd_zero, locked_region, second, 300) != 126) return 40;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);             // save SP
  emit(0x486d); emit(0xffc0); emit(0xa86e);
  emit(0x31fc); emit(4); emit(0x0204);    // SPFont
  emit(0xa8fe);
  emit(0x0c78); emit(5); emit(0x0984); require_equal();
  emit(0x0c78); emit(0); emit(0x0ba6); require_equal();
  emit(0x0c78); emit(12); emit(0x0ba8); require_equal();
  emit(0x0cb8); emit(0); emit(0); emit(0x0980); require_equal();
  emit(0x2078); emit(0x08e4);             // width-list handle
  emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x2b48); emit(0xfff4);
  emit(0x2250);                           // width-list contents are initially empty
  emit(0x0c91); emit(0); emit(0); require_equal();
  emit(0x0ca9); emit(0); emit(0); emit(44); require_equal();
  emit(0x22bc); emit(0x1234); emit(0x5678);
  emit(0x11fc); emit(1); emit(0x0a63);
  emit(0x31fc); emit(7); emit(0x0204);
  emit(0x303c); emit(0xa8fe); emit(0xa746); emit(0x4e90);
  emit(0x0c78); emit(8); emit(0x0984); require_equal();
  emit(0x0c38); emit(0); emit(0x0a63); require_equal();
  emit(0x2078); emit(0x08e4);
  emit(0xb1ed); emit(0xfff4); require_equal();
  emit(0x2250); emit(0x0c91); emit(0x1234); emit(0x5678); require_equal();
  emit(0xbfed); emit(0xfff8); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(qd_zero, resource_test, second, 300) != 0) return 41;
  if (run(zero, words({0, 1, 0xa8fe}), second) != 126) return 42;
  const Bytes full_font_arena = words({
    0, 1,
    0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 1, 0xa9a0, 0x205f,
    0x486d, 0xffc0, 0xa86e, 0xa8fe
  });
  if (run(qd_zero, full_font_arena, second, 100,
          {{0x54455354, 1, Bytes(3 * 1024 * 1024)}}) != 126) return 43;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);
  emit(0x0c38); emit(0xff); emit(0x08f2); require_equal();
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe);
  emit(0x2b7c); emit(0x1234); emit(0x5678); emit(0xffc0); // current port
  emit(0xa912);
  emit(0x0c38); emit(0); emit(0x08f2); require_equal();
  emit(0x0cad); emit(0x1234); emit(0x5678); emit(0xffc0); require_equal();
  emit(0x0c78); emit(20); emit(0x0baa); require_equal();
  emit(0x0c78); emit(0xffff); emit(0x09da); require_equal();
  emit(0x0cb8); emit(0); emit(0); emit(0x09d6); require_equal();
  emit(0x598f); emit(0xa924); emit(0x201f); emit(0x0c80); emit(0); emit(0); require_equal();
  emit(0x598f); emit(0x303c); emit(0xa924); emit(0xa746); emit(0x4e90);
  emit(0x201f); emit(0x0c80); emit(0); emit(0); require_equal();
  emit(0x486d); emit(0xfff4); emit(0xa910); // GetWMgrPort
  emit(0x206d); emit(0xfff4);
  emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0xb1f8); emit(0x09de); require_equal();
  emit(0x0ca8); emit(0x00f0); emit(0); emit(2); require_equal();
  emit(0x0c68); emit(80); emit(6); require_equal();
  emit(0x0c68); emit(480); emit(20); require_equal();
  emit(0x0c68); emit(640); emit(22); require_equal();
  emit(0x2268); emit(24); emit(0x2251); // visible region
  emit(0x0c51); emit(10); require_equal();
  emit(0x0c69); emit(0); emit(2); require_equal();
  emit(0x0c69); emit(480); emit(6); require_equal();
  emit(0x2268); emit(28); emit(0x2251); // desktop clipping region
  emit(0x0c69); emit(20); emit(2); require_equal();
  emit(0x0c69); emit(640); emit(8); require_equal();
  emit(0x2278); emit(0x09ee); emit(0x2251);
  emit(0x0c69); emit(20); emit(2); require_equal(); // gray region
  emit(0x227c); emit(0x00f0); emit(0);
  emit(0x0c11); emit(0); require_equal(); // menu area
  emit(0x0c29); emit(0xff); emit(19 * 80); require_equal();
  emit(0x0c29); emit(0xaa); emit(20 * 80); require_equal();
  emit(0x12bc); emit(0x5a); // a repeated InitWindows must not repaint
  emit(0x303c); emit(0xa912); emit(0xa746); emit(0x4e90);
  emit(0x0c11); emit(0x5a); require_equal();
  emit(0x486d); emit(0xfff0);
  emit(0x303c); emit(0xa910); emit(0xa746); emit(0x4e90);
  emit(0x206d); emit(0xfff0);
  emit(0xb1ed); emit(0xfff4); require_equal();
  emit(0x4eba);
  const unsigned window_glue_offset = resource_test.size(); emit(0);
  emit(0xbfed); emit(0xfff8); require_equal();
  emit(0x4e75);
  const unsigned window_glue = resource_test.size();
  emit(0xad12); emit(0xafff);
  w16(resource_test, window_glue_offset,
      (unsigned)(int16_t)(window_glue - window_glue_offset));
  finish_checks();
  if (run(qd_zero, resource_test, second, 400) != 0) return 44;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfff0);
  emit(0x2f08); emit(0x3f3c); emit(3); emit(0x3f3c); emit(19);
  emit(0x3f3c); emit(13); emit(0x3f3c); emit(23); emit(0xa8de);
  emit(0x31fc); emit(1); emit(0x09da);
  emit(0x4278); emit(0x09dc);
  for (bool callable : {false, true}) {
    emit(0x227c); emit(0x00f0); emit(0);
    emit(0x4269); emit(20 * 80);
    emit(0x42a7); emit(0x2f2d); emit(0xfff0);
    if (callable) {
      emit(0x303c); emit(0xa90c); emit(0xa746); emit(0x4e90);
    } else {
      emit(0xa90c);
    }
    emit(0x0c69); emit(0x0aa8); emit(20 * 80); require_equal();
    emit(0x0c29); emit(0xff); emit(19 * 80); require_equal();
    emit(0x0c78); emit(1); emit(0x09da); require_equal();
    emit(0x0c78); emit(0); emit(0x09dc); require_equal();
    emit(0x206d); emit(0xffc0); emit(0xb1f8); emit(0x09de); require_equal();
    emit(0x206d); emit(0xfff0); emit(0x2050);
    emit(0x0ca8); emit(19); emit(3); emit(2); require_equal();
    emit(0x0ca8); emit(23); emit(13); emit(6); require_equal();
    emit(0xbfed); emit(0xfff8); require_equal();
  }
  emit(0x2f2d); emit(0xfff0); emit(0xa8dd);
  emit(0x42a7); emit(0x2f2d); emit(0xfff0); emit(0xa90c);
  emit(0x558f); emit(0x2078); emit(0x09de);
  emit(0x2f28); emit(28); emit(0xa8e2); emit(0x101f);
  emit(0x0c00); emit(1); require_equal();
  emit(0x2f2d); emit(0xfff0); emit(0xa8d9);
  emit(0xa9f4);
  finish_checks();
  if (run(qd_zero, resource_test, second, 500) != 0) return 44;

  for (unsigned painter : {0xa90c, 0xa90d, 0}) {
    resource_test = words({0, 1});
    failures.clear();
    emit(0x2b4f); emit(0xfff8);
    emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
    emit(0x598f); emit(0xa8d8); emit(0x265f);
    emit(0x2f0b); emit(0x3f3c); emit(3); emit(0x3f3c); emit(19);
    emit(0x3f3c); emit(13); emit(0x3f3c); emit(23); emit(0xa8de);
    emit(0x2f0b); emit(0xa8d9);
    emit(0x204b); emit(0xa025);
    emit(0x0c80); emit(0xffff); emit(0xff91); require_equal();
    emit(0x227c); emit(0x00f0); emit(0);
    emit(0x4269); emit(20 * 80);
    emit(0x42a7); emit(0x2f0b);
    if (painter) {
      emit(painter);
    } else {
      emit(0x303c); emit(0xa90c); emit(0xa746); emit(0x4e90);
    }
    emit(0x0c69); emit(0x0aa8); emit(20 * 80); require_equal();
    emit(0x0c29); emit(0xff); emit(19 * 80); require_equal();
    emit(0xbfed); emit(0xfff8); require_equal();
    emit(0x204b); emit(0xa025);
    emit(0x0c80); emit(0xffff); emit(0xff91); require_equal();
    emit(0xa9f4);
    finish_checks();
    if (run(qd_zero, resource_test, second, 500) != 0) return 44;
  }

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0x2b7c); emit(0x1234); emit(0x5678); emit(0xffc0);
  emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfff0);
  emit(0xa025); emit(0x0c80); emit(0); emit(10); require_equal(); // region handle size
  emit(0x2078); emit(0x09ee); emit(0xa025);
  emit(0x0c80); emit(0); emit(10); require_equal(); // Window Manager region size
  emit(0x2078); emit(0x08e4); emit(0xa025);
  emit(0x0c80); emit(0); emit(48); require_equal(); // font cache size
  emit(0x206d); emit(0xfff0);
  emit(0x2f08); emit(0x3f3c); emit(3); emit(0x3f3c); emit(19);
  emit(0x3f3c); emit(13); emit(0x3f3c); emit(23); emit(0xa8de);
  emit(0x227c); emit(0x00f0); emit(0);
  emit(0x4229); emit(20 * 80); emit(0x4229); emit(20 * 80 + 1);
  emit(0x4229); emit(21 * 80); emit(0x4229); emit(21 * 80 + 1);
  emit(0x4278); emit(0x09da); emit(0x4278); emit(0x09dc);
  emit(0x42a7); emit(0x2f2d); emit(0xfff0); emit(0xa90d);
  emit(0x0c29); emit(0x0a); emit(20 * 80); require_equal();
  emit(0x0c29); emit(0xa8); emit(20 * 80 + 1); require_equal();
  emit(0x0c29); emit(0x15); emit(21 * 80); require_equal();
  emit(0x0c29); emit(0x50); emit(21 * 80 + 1); require_equal();
  emit(0x0c29); emit(0xff); emit(19 * 80); require_equal();
  emit(0x0c78); emit(0xffff); emit(0x09da); require_equal();
  emit(0x0c78); emit(0xffff); emit(0x09dc); require_equal();
  emit(0x0cad); emit(0x1234); emit(0x5678); emit(0xffc0); require_equal();
  emit(0x2078); emit(0x09de); emit(0x2068); emit(28); emit(0x2050);
  emit(0x0ca8); emit(20); emit(3); emit(2); require_equal();
  emit(0x0ca8); emit(23); emit(13); emit(6); require_equal();
  emit(0x21fc); emit(0xffff); emit(0xffff); emit(0x0a3c);
  emit(0x21fc); emit(0xffff); emit(0xffff); emit(0x0a40);
  emit(0x2078); emit(0x09de); emit(0x2068); emit(24); emit(0x2050);
  emit(0x217c); emit(22); emit(5); emit(2);
  emit(0x217c); emit(23); emit(10); emit(6);
  emit(0x4229); emit(22 * 80); emit(0x4229); emit(22 * 80 + 1);
  emit(0x42a7); emit(0x2f2d); emit(0xfff0); emit(0xa90d);
  emit(0x0c29); emit(7); emit(22 * 80); require_equal();
  emit(0x0c29); emit(0xc0); emit(22 * 80 + 1); require_equal();
  emit(0x0c29); emit(0x0a); emit(20 * 80); require_equal();
  emit(0x2f2d); emit(0xfff0); emit(0xa8dd);
  emit(0x42a7); emit(0x2f2d); emit(0xfff0);
  emit(0x303c); emit(0xa90d); emit(0xa746); emit(0x4e90);
  emit(0x2078); emit(0x09de); emit(0x2068); emit(28); emit(0x2050);
  emit(0x0ca8); emit(20); emit(3); emit(2); require_equal();
  emit(0x0c29); emit(0x0a); emit(20 * 80); require_equal();
  emit(0x42a7); emit(0x2f2d); emit(0xfff0); emit(0xa90a);
  emit(0x206d); emit(0xfff0); emit(0x2050);
  emit(0x0c50); emit(10); require_equal();
  emit(0x0ca8); emit(0); emit(0); emit(2); require_equal();
  emit(0x42a7); emit(0x42a7);
  emit(0x303c); emit(0xa90a); emit(0xa746); emit(0x4e90);
  emit(0xbfed); emit(0xfff8); require_equal();
  emit(0x2f2d); emit(0xfff0); emit(0xa8d9);
  emit(0x206d); emit(0xfff0); emit(0xa025);
  emit(0x0c80); emit(0xffff); emit(0xff91); require_equal(); // disposed handle
  emit(0x7003); emit(0xa122); emit(0xb1ed); emit(0xfff0); require_equal();
  emit(0xa025); emit(0x0c80); emit(0); emit(3); require_equal(); // reused handle
  emit(0xa023);
  emit(0xa9f4);
  finish_checks();
  if (run(qd_zero, resource_test, second, 500) != 0) return 44;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfff0);
  emit(0x598f); emit(0xa8d8); emit(0x205f); emit(0x2b48); emit(0xfff4);
  emit(0x2f2d); emit(0xfff0); emit(0x3f3c); emit(0); emit(0x3f3c); emit(30);
  emit(0x3f3c); emit(8); emit(0x3f3c); emit(31); emit(0xa8de);
  emit(0x2f2d); emit(0xfff4); emit(0x3f3c); emit(8); emit(0x3f3c); emit(31);
  emit(0x3f3c); emit(16); emit(0x3f3c); emit(32); emit(0xa8de);
  emit(0x2f2d); emit(0xfff0); emit(0x2f2d); emit(0xfff4);
  emit(0x2f2d); emit(0xfff0); emit(0xa8e5);
  emit(0x21fc); emit(0xffff); emit(0xffff); emit(0x0a3c);
  emit(0x21fc); emit(0xffff); emit(0xffff); emit(0x0a40);
  emit(0x227c); emit(0x00f0); emit(0);
  emit(0x4269); emit(30 * 80); emit(0x4269); emit(31 * 80);
  emit(0x42a7); emit(0x2f2d); emit(0xfff0); emit(0xa90d);
  emit(0x0c69); emit(0xff00); emit(30 * 80); require_equal();
  emit(0x0c69); emit(0x00ff); emit(31 * 80); require_equal();
  emit(0x2078); emit(0x09de); emit(0x2068); emit(28); emit(0xa025);
  emit(0x0c80); emit(0); emit(36); require_equal();
  // The Window Manager's visible region can grow and restrict repainting too.
  emit(0x2078); emit(0x09de); emit(0x2068); emit(24);
  emit(0x2f2d); emit(0xfff0); emit(0x2f08); emit(0xa8dc);
  emit(0x2f2d); emit(0xfff0); emit(0x3f3c); emit(0); emit(0x3f3c); emit(30);
  emit(0x3f3c); emit(16); emit(0x3f3c); emit(32); emit(0xa8de);
  emit(0x4269); emit(30 * 80); emit(0x4269); emit(31 * 80);
  emit(0x42a7); emit(0x2f2d); emit(0xfff0); emit(0xa90d);
  emit(0x0c69); emit(0xff00); emit(30 * 80); require_equal();
  emit(0x0c69); emit(0x00ff); emit(31 * 80); require_equal();
  emit(0x2f2d); emit(0xfff0); emit(0xa8d9);
  emit(0x2f2d); emit(0xfff4); emit(0xa8d9);
  emit(0xa9f4);
  finish_checks();
  if (run(qd_zero, resource_test, second, 500) != 0) return 44;

  for (const Bytes& invalid : {
      words({0, 1, 0xa912}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa912}),
      words({0, 1, 0x598f, 0xa924}),
      words({0, 1, 0x598f, 0x42a7, 0xa917}),
      words({0, 1, 0x2e7c, 0x00ff, 0xfffc, 0xa917}),
      words({0, 1, 0x42a7, 0x42a7, 0xa90a}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x2f3c, 0, 1, 0x42a7, 0xa90a}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x2e7c, 0x00ff, 0xfffc, 0xa90a}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x21fc, 0, 0x1234, 0x09d6, 0x598f, 0xa924}),
      words({0, 1, 0x42a7, 0x42a7, 0xa90d}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0x42a7, 0x42a7, 0xa90d}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x21fc, 0, 1, 0x0a6c, 0x42a7, 0x2f38, 0x09ee, 0xa90d}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x2f3c, 0, 1, 0x2f38, 0x09ee, 0xa90d}),
      words({0, 1, 0x42a7, 0x42a7, 0xa90c}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x2e7c, 0x00ff, 0xfffc, 0xa90c}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x42a7, 0x42a7, 0xa90c}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x598f, 0xa8d8, 0x265f, 0x2f0b, 0xa8d9,
             0x700a, 0xa122,
             0x42a7, 0x2f0b, 0xa90c}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x598f, 0xa8d8, 0x265f, 0x2f0b, 0xa8d9,
             0x700a, 0xa122, 0xa023,
             0x42a7, 0x2f0b, 0xa90c}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x598f, 0xa8d8, 0x265f, 0x2f0b, 0xa8d9,
             0x2f0b, 0xa8d9,
             0x42a7, 0x2f0b, 0xa90c}),
      words({0, 1, 0x42a7, 0xa910}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0x42a7, 0xa910}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x2f3c, 0x0001, 1, 0xa910}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x2f3c, 0x0100, 0, 0xa910}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0x2e7c, 0x00ff, 0xfffe, 0xa910}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe,
             0x2b7c, 0, 1, 0xff46, 0xa912})}) {
    if (run(qd_zero, invalid, second, 100) != 126) return 45;
  }
  const Bytes full_window_arena = words({
    0, 1,
    0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 1, 0xa9a0, 0x205f,
    0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912
  });
  if (run(qd_zero, full_window_arena, second, 100,
          {{0x54455354, 1, Bytes(3 * 1024 * 1024 - 48 - 140)}}) != 126) return 46;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff8);
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0xa930);
  emit(0x2078); emit(0x0a1c);
  emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x2b48); emit(0xfff4);
  emit(0x2250); emit(0x0c51); emit(0); require_equal();
  emit(0x0c69); emit(10); emit(2); require_equal();
  emit(0x0c69); emit(6); emit(10); require_equal();
  emit(0x32bc); emit(99);
  emit(0x303c); emit(0xa930); emit(0xa746); emit(0x4e90);
  emit(0x2078); emit(0x0a1c); emit(0xb1ed); emit(0xfff4); require_equal();
  emit(0x2250); emit(0x0c51); emit(0); require_equal();
  emit(0xa9cc);
  emit(0x2078); emit(0x0ab4);
  emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x2b48); emit(0xfff0);
  emit(0x0cb8); emit(0); emit(0x2200); emit(0x0a70); require_equal();
  emit(0x31fc); emit(7); emit(0x0ab0);
  emit(0x303c); emit(0xa9cc); emit(0xa746); emit(0x4e90);
  emit(0x0c78); emit(0); emit(0x0ab0); require_equal();
  emit(0x2078); emit(0x0ab4); emit(0xb1ed); emit(0xfff0); require_equal();
  emit(0x2f3c); emit(0x0030); emit(4); emit(0xa97b);
  emit(0x0cb8); emit(0x0030); emit(4); emit(0x0a8c); require_equal();
  for (unsigned i = 0; i < 4; ++i) {
    emit(0x2078); emit(0x0aa0 + 4 * i);
    emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
    emit(0x2250); emit(0x0c11); emit(0); require_equal();
  }
  emit(0x2078); emit(0x0aa0); emit(0x2b48); emit(0xffec);
  emit(0x2250); emit(0x12bc); emit(5);
  emit(0x303c); emit(0xa97b); emit(0xa746); emit(0x42a7); emit(0x4e90);
  emit(0x0cb8); emit(0); emit(0); emit(0x0a8c); require_equal();
  emit(0x2078); emit(0x0aa0); emit(0xb1ed); emit(0xffec); require_equal();
  emit(0x2250); emit(0x0c11); emit(0); require_equal();
  emit(0x203c); emit(0); emit(0xffff); emit(0xa032);
  emit(0x4a80); require_equal();
  emit(0x303c); emit(0xa032); emit(0xa346);
  emit(0x203c); emit(0xffff); emit(0xffff); emit(0x4e90);
  emit(0x4a80); require_equal();
  emit(0x31fc); emit(0xfffb); emit(0x08d0);
  emit(0x303c); emit(0xa850); emit(0xa746); emit(0x4e90);
  emit(0x0c78); emit(0); emit(0x08d0); require_equal();
  emit(0x0c38); emit(1); emit(0x08cc); require_equal();
  emit(0x0c78); emit(0x8000); emit(0x0864); require_equal();
  emit(0xa852); emit(0xa852);
  emit(0x0c78); emit(0xfffe); emit(0x08d0); require_equal();
  emit(0x0c38); emit(0); emit(0x08cc); require_equal();
  emit(0x21fc); emit(0x1234); emit(0x5678); emit(0x4800);
  emit(0x303c); emit(0xa851); emit(0xa746);
  emit(0x2f3c); emit(0); emit(0x4800); emit(0x4e90);
  emit(0x0cb8); emit(0x1234); emit(0x5678); emit(0x0844); require_equal();
  emit(0x0c78); emit(0xfffe); emit(0x08d0); require_equal();
  emit(0x0c38); emit(0); emit(0x08cc); require_equal();
  emit(0x2f3c); emit(0); emit(0x0844); emit(0xa851);
  emit(0x303c); emit(0xa853); emit(0xa746); emit(0x4e90);
  emit(0x0c78); emit(0xffff); emit(0x08d0); require_equal();
  emit(0x0c38); emit(0); emit(0x08cc); require_equal();
  emit(0xa853); emit(0xa853);
  emit(0x0c78); emit(0); emit(0x08d0); require_equal();
  emit(0x0c38); emit(1); emit(0x08cc); require_equal();
  emit(0xa852); emit(0xa850);
  emit(0x0c78); emit(0); emit(0x08d0); require_equal();
  emit(0x0c38); emit(1); emit(0x08cc); require_equal();
  emit(0xbfed); emit(0xfff8); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(qd_zero, resource_test, second, 500) != 0) return 47;
  CursorIntegratedPresentation cursor_presentation;
  const Bytes cursor_guest = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa850,
                                    0x31fc, 0x8000, 0x4800,
                                    0x31fc, 0xc000, 0x4820,
                                    0x21fc, 3, 4, 0x4840,
                                    0x4878, 0x4800, 0xa851,
                                    0xa852, 0xa852, 0xa853, 0xa853,
                                    0xa852, 0xa850, 0xa9f4});
  if (run(qd_zero, cursor_guest, second, 100, {}, nullptr, {}, &cursor_presentation) != 0 ||
      cursor_presentation.visibility != std::vector<bool>({true, false, true, false, true}) ||
      cursor_presentation.shapes.size() != 3 || !cursor_presentation.shapes[0].empty() ||
      cursor_presentation.shapes[1].size() != 68 ||
      cursor_presentation.shapes[1][0] != 0x80 ||
      cursor_presentation.shapes[1][32] != 0xc0 ||
      cursor_presentation.shapes[1][65] != 3 || cursor_presentation.shapes[1][67] != 4 ||
      !cursor_presentation.shapes[2].empty())
    return 47;
  Bytes color_cursor(242);
  w16(color_cursor, 0, 0x8001);
  w32(color_cursor, 2, 96); w32(color_cursor, 6, 146);
  color_cursor[52] = 0xc0;
  w16(color_cursor, 84, 3); w16(color_cursor, 86, 4);
  w16(color_cursor, 100, 0x8004);
  w16(color_cursor, 106, 16); w16(color_cursor, 108, 16);
  w16(color_cursor, 128, 2); w16(color_cursor, 130, 1); w16(color_cursor, 132, 2);
  w32(color_cursor, 138, 210);
  color_cursor[146] = 0x60;
  w16(color_cursor, 216, 2);
  w16(color_cursor, 226, 1); w16(color_cursor, 228, 0xffff);
  w16(color_cursor, 234, 2); w16(color_cursor, 238, 0xffff);
  for (bool indirect : {false, true}) {
    resource_test = words({0, 1});
    failures.clear();
    emit(0x486d); emit(0xffc0); emit(0xa86e);
    if (indirect) { emit(0x303c); emit(0xaa1b); emit(0xa746); emit(0x2448); }
    emit(0x598f); emit(0x3f3c); emit(128); emit(indirect ? 0x4e92 : 0xaa1b); emit(0x265f);
    emit(0x200b); emit(0x4a80); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
    emit(0x598f); emit(0x3f3c); emit(128); emit(indirect ? 0x4e92 : 0xaa1b); emit(0x285f);
    emit(0x200c); emit(0xb08b); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
    if (indirect) { emit(0x303c); emit(0xaa1c); emit(0xa746); emit(0x2448); }
    emit(0x2f0b); emit(indirect ? 0x4e92 : 0xaa1c);
    if (indirect) { emit(0x303c); emit(0xaa26); emit(0xa746); emit(0x2448); }
    emit(0x2f0b); emit(indirect ? 0x4e92 : 0xaa26);
    emit(0x2f0c); emit(indirect ? 0x4e92 : 0xaa26);
    emit(0x598f); emit(0x3f3c); emit(129); emit(0xaa1b); emit(0x201f);
    emit(0x4a80); require_equal();
    emit(0x0c78); emit(0xff40); emit(0x0a60); require_equal();
    emit(0x4e75);
    finish_checks();
    CursorIntegratedPresentation presentation;
    CursorQuickDraw bridge;
    bridge.cursor = color_cursor;
    if (run(qd_zero, resource_test, second, 200, {{0x63727372, 128, color_cursor}},
            nullptr, {}, &presentation, {}, &bridge) != 0 || bridge.lookups != 1 ||
        presentation.color_shapes.size() != 1 ||
        presentation.hot_h != 4 || presentation.hot_v != 3 ||
        presentation.color_shapes[0].size() != 1024 ||
        presentation.color_shapes[0][0] != 255 || presentation.color_shapes[0][1] != 0 ||
        presentation.color_shapes[0][3] != 255 || presentation.color_shapes[0][4] != 0 ||
        presentation.color_shapes[0][5] != 255 || presentation.color_shapes[0][7] != 255 ||
        presentation.color_shapes[0][11] != 0) return 47;
    bridge.lookups = 0;
    CursorIntegratedPresentation system_presentation;
    if (run(qd_zero, resource_test, second, 200, {}, nullptr, {}, &system_presentation,
            {}, &bridge) != 0 || bridge.lookups != 3 ||
        system_presentation.color_shapes != presentation.color_shapes) return 47;
    bridge.color_shapes.clear();
    if (run(qd_zero, resource_test, second, 200, {{0x63727372, 128, color_cursor}},
            nullptr, {}, nullptr, {}, &bridge) != 0 ||
        bridge.color_shapes != presentation.color_shapes || bridge.hot_h != 4 ||
        bridge.hot_v != 3) return 47;
  }
  CursorQuickDraw viewer_cursor;
  if (run(qd_zero, cursor_guest, second, 100, {}, nullptr, {}, nullptr, {}, &viewer_cursor) != 0 ||
      viewer_cursor.shapes.size() != 3 || viewer_cursor.shapes[1] != cursor_presentation.shapes[1] ||
      !viewer_cursor.shapes[0].empty() || !viewer_cursor.shapes[2].empty()) return 47;
  if (run(qd_zero, words({0, 1, 0x598f, 0x3f3c, 128, 0xaa1b}), second, 100,
          {{0x63727372, 128, Bytes(10)}}) != 126) return 47;
  for (const Bytes& invalid : {
      words({0, 1, 0xa930}),
      words({0, 1, 0xa9cc}),
      words({0, 1, 0x42a7, 0xa97b}),
      words({0, 1, 0xa850}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x42a7, 0xa851}),
      words({0, 1, 0xa852}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x31fc, 0x8000, 0x08d0, 0xa852}),
      words({0, 1, 0x21fc, 0, 0x1000, 0x014c, 0xa032}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0xa9cc, 0x42a7, 0xa97b}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0xa930, 0xa9cc, 0x2f3c, 0, 1, 0xa97b}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0xa930, 0xa9cc, 0x2e7c, 0x00ff, 0xfffe, 0xa97b}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0xa930, 0x42b8, 0x0a1c, 0xa930}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa9cc,
             0x42b8, 0x0ab4, 0xa9cc}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
             0xa930, 0xa9cc, 0x42a7, 0xa97b, 0x42b8, 0x0aa0, 0x42a7, 0xa97b}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe,
             0xa9cc, 0x2078, 0x0a70, 0x4e90})}) {
    if (run(qd_zero, invalid, second, 100) != 126) return 48;
  }
  const Bytes full_menu_arena = words({
    0, 1, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 1, 0xa9a0, 0x205f,
    0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930
  });
  if (run(qd_zero, full_menu_arena, second, 100,
          {{0x54455354, 1, Bytes(3 * 1024 * 1024 - 48 - 144 - 8)}}) != 126) return 49;
  const Bytes full_text_arena = words({
    0, 1, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 1, 0xa9a0, 0x205f,
    0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa9cc
  });
  if (run(qd_zero, full_text_arena, second, 100,
          {{0x54455354, 1, Bytes(3 * 1024 * 1024 - 48)}}) != 126) return 50;
  const Bytes full_dialog_arena = words({
    0, 1, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 1, 0xa9a0, 0x205f,
    0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0xa9cc, 0x42a7, 0xa97b
  });
  if (run(qd_zero, full_dialog_arena, second, 100,
          {{0x54455354, 1, Bytes(3 * 1024 * 1024 - 48 - 144 - 12 - 4 - 12)}}) != 126)
    return 51;

  resource_test = words({0, 1});
  failures.clear();
  auto set_word = [&](unsigned address, unsigned value) {
    emit(0x31fc); emit(value); emit(address);
  };
  auto set_long = [&](unsigned address, unsigned hi, unsigned lo) {
    emit(0x21fc); emit(hi); emit(lo); emit(address);
  };
  auto check_word = [&](unsigned address, unsigned value) {
    emit(0x0c78); emit(value); emit(address); require_equal();
  };
  auto check_long = [&](unsigned address, unsigned hi, unsigned lo) {
    emit(0x0cb8); emit(hi); emit(lo); emit(address); require_equal();
  };
  auto event_args = [&](unsigned mask) {
    emit(0x558f); emit(0x3f3c); emit(mask);
    emit(0x2f3c); emit(0); emit(0x4800);
  };
  auto event_result = [&](unsigned expected) {
    emit(0x101f); emit(0x0c00); emit(expected); require_equal();
  };
  emit(0x2b4f); emit(0xfff0);
  set_long(0x830, 0x0012, 0x0034);
  event_args(0xffff); emit(0xa971); event_result(0);
  check_word(0x4800, 0); check_long(0x4802, 0, 0);
  emit(0x2038); emit(0x016a);             // null-event time matches Ticks
  emit(0xb0b8); emit(0x4806); require_equal();
  check_long(0x480a, 0x0012, 0x0034); check_word(0x480e, 0x80);
  emit(0x303c); emit(0xffff); emit(0x41f8); emit(0x4800); emit(0xa031);
  emit(0x0c40); emit(0xffff); require_equal();
  check_word(0x4800, 0);
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4020);
  set_long(0x4000, 0, 0x4020);
  set_word(0x4006, 3); set_long(0x4008, 0x1234, 0x5678);
  set_long(0x400c, 0x1111, 0x2222); set_long(0x4010, 0x3333, 0x4444);
  set_word(0x4014, 0x5555);
  set_word(0x4026, 1); set_long(0x4028, 0xaaaa, 0xbbbb);
  set_long(0x402c, 0xcccc, 0xdddd); set_long(0x4030, 0xeeee, 0xffff);
  set_word(0x4034, 0x1234);
  emit(0x303c); emit(0x10); emit(0x41f8); emit(0x4800); emit(0xa031);
  emit(0x0c40); emit(0xffff); require_equal();
  check_word(0x4800, 0);
  check_long(0x14c, 0, 0x4000); check_long(0x150, 0, 0x4020);
  emit(0x303c); emit(2); emit(0x41f8); emit(0x4800); emit(0xa030);
  emit(0x4a40); require_equal();
  check_word(0x4800, 1);
  check_long(0x14c, 0, 0x4000); check_long(0x150, 0, 0x4020);
  event_args(2); emit(0xa971); event_result(1);
  check_word(0x4800, 1); check_long(0x4802, 0xaaaa, 0xbbbb);
  check_long(0x4806, 0xcccc, 0xdddd); check_long(0x480a, 0xeeee, 0xffff);
  check_word(0x480e, 0x1234);
  check_long(0x14c, 0, 0x4000); check_long(0x150, 0, 0x4020);
  check_long(0x4000, 0, 0x4020); check_long(0x4020, 0, 0);
  event_args(2); emit(0xa971); event_result(1);
  check_word(0x4800, 1); check_long(0x4802, 0xaaaa, 0xbbbb);
  emit(0x303c); emit(0xa971); emit(0xa746); emit(0x2448);
  event_args(8); emit(0x4e92); event_result(1); // callable trap
  check_word(0x4800, 3); check_long(0x4802, 0x1234, 0x5678);
  check_long(0x4806, 0x1111, 0x2222); check_long(0x480a, 0x3333, 0x4444);
  check_word(0x480e, 0x5555);
  event_args(0x10); emit(0xa971); event_result(0);
  check_word(0x4800, 0); check_long(0x4802, 0, 0);
  check_long(0x480a, 0x0012, 0x0034); check_word(0x480e, 0x80);
  event_args(2);
  emit(0x4eba);
  const unsigned event_glue_offset = resource_test.size(); emit(0);
  event_result(1);
  check_word(0x4800, 1);
  event_args(2); emit(0xa970); event_result(1);
  check_word(0x4800, 1);
  check_long(0x14c, 0, 0x4000); check_long(0x150, 0, 0x4000);
  check_long(0x4000, 0, 0);
  emit(0x303c); emit(0xa970); emit(0xa746); emit(0x2448);
  event_args(8); emit(0x4e92); event_result(1);
  check_word(0x4800, 3);
  check_long(0x14c, 0, 0); check_long(0x150, 0, 0);
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4000);
  set_long(0x4000, 0, 0); set_word(0x4006, 3);
  emit(0x303c); emit(0xa031); emit(0xa346); emit(0x2448);
  emit(0x303c); emit(8); emit(0x41f8); emit(0x4800); emit(0x4e92);
  emit(0x4a40); require_equal();
  check_word(0x4800, 3); check_long(0x14c, 0, 0); check_long(0x150, 0, 0);
  event_args(0xffff); emit(0xa970); event_result(0);
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4040);
  set_long(0x4000, 0, 0x4020); set_long(0x4020, 0, 0x4040);
  set_long(0x4040, 0, 0);
  set_word(0x4006, 3); set_word(0x4026, 2); set_word(0x4046, 1);
  event_args(4); emit(0xa970); event_result(1);
  check_word(0x4800, 2);
  check_long(0x14c, 0, 0x4000); check_long(0x150, 0, 0x4040);
  check_long(0x4000, 0, 0x4040); check_long(0x4040, 0, 0);
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4020);
  set_long(0x4000, 0, 0x4020); set_long(0x4020, 0, 0);
  set_word(0x4006, 6); set_long(0x4008, 0x0010, 0x2000);
  set_word(0x4026, 8); set_long(0x4028, 0x0010, 0x3000);
  set_word(0x4034, 1);
  event_args(0x100); emit(0xa971); event_result(1);
  check_word(0x4800, 8); check_long(0x4802, 0x0010, 0x3000);
  check_word(0x480e, 1); check_long(0x4000, 0, 0x4020);
  event_args(0x40); emit(0xa970); event_result(1);
  check_word(0x4800, 6); check_long(0x4802, 0x0010, 0x2000);
  check_long(0x14c, 0, 0x4020); check_long(0x150, 0, 0x4020);
  event_args(0x100); emit(0xa970); event_result(1);
  check_word(0x4800, 8); check_long(0x4802, 0x0010, 0x3000);
  check_long(0x14c, 0, 0); check_long(0x150, 0, 0);
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  const unsigned event_glue = resource_test.size();
  emit(0xad71); emit(0xafff);
  w16(resource_test, event_glue_offset, (unsigned)(int16_t)(event_glue - event_glue_offset));
  finish_checks();
  if (run(zero, resource_test, second, 500) != 0) return 52;
  for (const Bytes& invalid : {
      words({0, 1, 0x2e7c, 0x00ff, 0xfffa, 0xa971}),
      words({0, 1, 0x558f, 0x3f3c, 0xffff, 0x42a7, 0xa971}),
      words({0, 1, 0x558f, 0x3f3c, 0xffff, 0x2f3c, 0, 0x4801, 0xa971}),
      words({0, 1, 0x42a7, 0xa976}),
      words({0, 1, 0x4878, 0x4800, 0xa976}),
      words({0, 1, 0x558f, 0xa974}),
      words({0, 1, 0x558f, 0x3f3c, 0xffff, 0x2f3c, 0x00ff, 0xfff8, 0xa971}),
      words({0, 1, 0x21fc, 0, 0x4000, 0x014c,
             0x31fc, 3, 0x4006,
             0x558f, 0x3f3c, 0xffff, 0x2f3c, 0, 0x4800, 0xa971}),
      words({0, 1, 0x21fc, 0, 0x4000, 0x014c, 0x21fc, 0, 0x4000, 0x0150,
             0x21fc, 0, 0x4000, 0x4000, 0x31fc, 3, 0x4006,
             0x558f, 0x3f3c, 0xffff, 0x2f3c, 0, 0x4800, 0xa971}),
      words({0, 1, 0x21fc, 0, 0x4000, 0x014c, 0x21fc, 0, 0x4000, 0x0150,
             0x31fc, 23, 0x4006, 0x558f, 0x3f3c, 0xffff,
             0x2f3c, 0, 0x4800, 0xa971}),
      words({0, 1, 0x21fc, 0, 0x4000, 0x014c, 0x21fc, 0, 0x4000, 0x0150,
             0x31fc, 3, 0x4006, 0x558f, 0x3f3c, 0xffff,
             0x2f3c, 0, 0x4006, 0xa971})}) {
    if (run(zero, invalid, second, 100) != 126) return 53;
  }

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4080);
  set_long(0x4000, 0, 0x4020); set_word(0x4006, 1);
  set_long(0x4020, 0, 0x4040); set_word(0x4026, 3);
  set_long(0x4040, 0, 0x4060); set_word(0x4046, 2);
  set_long(0x4060, 0, 0x4080); set_word(0x4066, 7);
  set_long(0x4080, 0, 0); set_word(0x4086, 5);
  set_long(0x4048, 0x1234, 0x5678);
  // Stop at key-down even when it is not in whichMask.
  emit(0x203c); emit(8); emit(0x0006); emit(0xa032);
  emit(0x0c40); emit(3); require_equal();
  check_long(0x14c, 0, 0x4020); check_long(0x150, 0, 0x4080);
  check_long(0x4020, 0, 0x4040); check_long(0x4040, 0, 0x4060);
  check_long(0x4000, 0, 0x4020);
  // A stop event is retained even when both masks include its type.
  emit(0x203c); emit(8); emit(8); emit(0xa032);
  emit(0x0c40); emit(3); require_equal();
  check_long(0x14c, 0, 0x4020); check_long(0x150, 0, 0x4080);
  // Callable OS trap removes an interior entry and the tail, without freeing either.
  emit(0x303c); emit(0xa032); emit(0xa346); emit(0x2448);
  emit(0x223c); emit(0x1234); emit(0x5678);
  emit(0x203c); emit(0); emit(0x0024); emit(0x4e92);
  emit(0x0c40); emit(0); require_equal();
  emit(0x0c81); emit(0x1234); emit(0x5678); require_equal();
  check_long(0x14c, 0, 0x4020); check_long(0x150, 0, 0x4060);
  check_long(0x4020, 0, 0x4060); check_long(0x4060, 0, 0);
  check_long(0x4040, 0, 0x4060); check_long(0x4048, 0x1234, 0x5678);
  check_long(0x4080, 0, 0);
  event_args(8); emit(0xa971); event_result(1);
  check_word(0x4800, 3);
  emit(0x203c); emit(0); emit(0x0002); emit(0xa032);
  emit(0x0c40); emit(0); require_equal();
  check_long(0x14c, 0, 0x4020); check_long(0x150, 0, 0x4060);
  emit(0x203c); emit(0); emit(0xffff); emit(0xa032);
  emit(0x0c40); emit(0); require_equal();
  check_long(0x14c, 0, 0); check_long(0x150, 0, 0);
  // Non-OS event records, if present, are neither removed nor stop markers.
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4060);
  set_long(0x4000, 0, 0x4020); set_word(0x4006, 6);
  set_long(0x4020, 0, 0x4040); set_word(0x4026, 1);
  set_long(0x4040, 0, 0x4060); set_word(0x4046, 8);
  set_long(0x4060, 0, 0); set_word(0x4066, 7);
  emit(0x203c); emit(0x0140); emit(0xffff); emit(0xa032);
  emit(0x0c40); emit(0); require_equal();
  check_long(0x14c, 0, 0x4000); check_long(0x150, 0, 0x4040);
  check_long(0x4000, 0, 0x4040); check_long(0x4040, 0, 0);
  event_args(0x40); emit(0xa970); event_result(1); check_word(0x4800, 6);
  event_args(0x100); emit(0xa970); event_result(1); check_word(0x4800, 8);
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 1000) != 0) return 53;
  for (const Bytes& invalid : {
      words({0, 1, 0x21fc, 0, 0x4000, 0x014c,
             0x21fc, 0, 0x4000, 0x0150, 0x21fc, 0, 0x4000, 0x4000, 0xa032}),
      words({0, 1, 0x21fc, 0, 0x4000, 0x014c,
             0x21fc, 0, 0x4020, 0x0150, 0xa032}),
      words({0, 1, 0x21fc, 0, 0x4001, 0x014c,
             0x21fc, 0, 0x4001, 0x0150, 0xa032}),
      words({0, 1, 0x21fc, 0, 0x4000, 0x014c,
             0x21fc, 0, 0x4002, 0x0150, 0x21fc, 0, 0x4002, 0x4000, 0xa032})}) {
    if (run(zero, invalid, second, 100) != 126) return 53;
  }

  struct FlushInputQueue {
    std::vector<ClassicInputEvent> events;
    bool insert_stop = false;
    bool input(uint16_t mask, bool consume, ClassicInputEvent& event, bool& found) {
      if (consume && insert_stop) {
        ClassicInputEvent stop;
        stop.what = 3;
        stop.message = 0x33;
        events.insert(events.begin(), stop);
        insert_stop = false;
      }
      event = {};
      event.available = true;
      const auto item = std::find_if(events.begin(), events.end(), [mask](const auto& candidate) {
        return candidate.what < 16 && (mask & (1u << candidate.what));
      });
      found = item != events.end();
      if (found) {
        event = *item;
        event.available = true;
        if (consume) events.erase(item);
      }
      return true;
    }
  };
  struct FlushInputPresentation : CloseIntegratedPresentation {
    FlushInputQueue queue;
    bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                     bool& found) override { return queue.input(mask, consume, event, found); }
    bool take_close_request(bool& requested) override { requested = false; return true; }
  };
  struct FlushInputQuickDraw : TextQuickDraw {
    FlushInputQueue queue;
    bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                     bool& found) override { return queue.input(mask, consume, event, found); }
  };
  auto input_event_record = [](uint16_t what, uint32_t message) {
    ClassicInputEvent event;
    event.what = what;
    event.message = message;
    return event;
  };
  auto flush_trap = [&](unsigned which, unsigned stop, unsigned result) {
    emit(0x203c); emit(stop); emit(which); emit(0xa032);
    emit(0x0c40); emit(result); require_equal();
  };
  resource_test = words({0, 1});
  failures.clear();
  flush_trap(2, 8, 3);
  event_args(0xffff); emit(0xa971); event_result(1);
  check_word(0x4800, 2); check_long(0x4802, 0, 0x22);
  event_args(0xffff); emit(0xa971); event_result(1);
  check_word(0x4800, 2); check_long(0x4802, 0, 0x22);
  event_args(0xffff); emit(0xa970); event_result(1); check_word(0x4800, 2);
  event_args(0xffff); emit(0xa970); event_result(1); check_word(0x4800, 3);
  flush_trap(2, 0, 0);
  event_args(0xffff); emit(0xa970); event_result(1);
  check_word(0x4800, 4); check_long(0x4802, 0, 0x55);
  event_args(0xffff); emit(0xa970); event_result(0);
  emit(0x4e75);
  finish_checks();
  const std::vector<ClassicInputEvent> input_events = {
      input_event_record(1, 0x11), input_event_record(2, 0x22),
      input_event_record(3, 0x33), input_event_record(1, 0x44),
      input_event_record(4, 0x55)};
  FlushInputPresentation flush_presentation;
  flush_presentation.queue.events = input_events;
  if (run(zero, resource_test, second, 500, {}, nullptr, {}, &flush_presentation) != 0 ||
      !flush_presentation.queue.events.empty()) return 53;
  FlushInputQuickDraw flush_quickdraw;
  flush_quickdraw.queue.events = input_events;
  if (run(zero, resource_test, second, 500, {}, nullptr, {}, nullptr, {},
          &flush_quickdraw) != 0 || !flush_quickdraw.queue.events.empty()) return 53;

  resource_test = words({0, 1});
  failures.clear();
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4040);
  set_long(0x4000, 0, 0x4020); set_word(0x4006, 2);
  set_long(0x4020, 0, 0x4040); set_word(0x4026, 3);
  set_long(0x4040, 0, 0); set_word(0x4046, 1);
  flush_trap(4, 8, 3);
  check_long(0x14c, 0, 0x4020); check_long(0x150, 0, 0x4040);
  event_args(8); emit(0xa970); event_result(1); check_word(0x4800, 3);
  event_args(2); emit(0xa970); event_result(1); check_word(0x4800, 1);
  event_args(2); emit(0xa971); event_result(1);
  check_word(0x4800, 1); check_long(0x4802, 0, 0x11);
  flush_trap(2, 0, 0);
  event_args(2); emit(0xa970); event_result(0);
  emit(0x4e75);
  finish_checks();
  FlushInputPresentation mixed_presentation;
  mixed_presentation.queue.events = {input_event_record(1, 0x11)};
  if (run(zero, resource_test, second, 500, {}, nullptr, {}, &mixed_presentation) != 0 ||
      !mixed_presentation.queue.events.empty()) return 53;

  resource_test = words({0, 1});
  failures.clear();
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4000);
  set_long(0x4000, 0, 0); set_word(0x4006, 7);
  flush_trap(2, 8, 3);
  check_long(0x14c, 0, 0x4000); check_long(0x150, 0, 0x4000);
  event_args(0x80); emit(0xa970); event_result(1); check_word(0x4800, 7);
  event_args(8); emit(0xa970); event_result(1); check_word(0x4800, 3);
  event_args(2); emit(0xa970); event_result(1);
  check_long(0x4802, 0, 0x44);
  emit(0x4e75);
  finish_checks();
  FlushInputPresentation split_presentation;
  split_presentation.queue.events = {input_event_record(1, 0x11),
                                    input_event_record(3, 0x33),
                                    input_event_record(1, 0x44)};
  if (run(zero, resource_test, second, 500, {}, nullptr, {}, &split_presentation) != 0 ||
      !split_presentation.queue.events.empty()) return 53;

  resource_test = words({0, 1});
  failures.clear();
  flush_trap(2, 8, 3);
  flush_trap(0, 8, 3);
  event_args(8); emit(0xa970); event_result(1);
  check_word(0x4800, 3); check_long(0x4802, 0, 0x33);
  emit(0x4e75);
  finish_checks();
  FlushInputPresentation racing_presentation;
  racing_presentation.queue.events = {input_event_record(1, 0x11)};
  racing_presentation.queue.insert_stop = true;
  if (run(zero, resource_test, second, 500, {}, nullptr, {}, &racing_presentation) != 0 ||
      !racing_presentation.queue.events.empty()) return 53;

  resource_test = words({0, 1});
  failures.clear();
  auto wait_args = [&](unsigned mask, unsigned sleep, unsigned region) {
    emit(0x558f); emit(0x3f3c); emit(mask);
    emit(0x2f3c); emit(0); emit(0x4800);
    emit(0x2f3c); emit(sleep >> 16); emit(sleep & 0xffff);
    emit(0x2f3c); emit(0); emit(region);
  };
  emit(0x2b4f); emit(0xfff0);
  set_long(0x830, 0x0012, 0x0034);
  wait_args(0xffff, 0, 0); emit(0xa860); event_result(0);
  check_word(0x4800, 0); check_long(0x480a, 0x0012, 0x0034);
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4000);
  set_word(0x4006, 1); set_long(0x4008, 0x1234, 0x5678);
  emit(0x303c); emit(0xa860); emit(0xa746); emit(0x2448);
  wait_args(2, 120, 0); emit(0x4e92); event_result(1);
  check_word(0x4800, 1); check_long(0x4802, 0x1234, 0x5678);
  check_long(0x14c, 0, 0); check_long(0x150, 0, 0);
  set_long(0x1100, 0, 0x1120);
  set_word(0x1120, 10); set_long(0x1122, 0, 0);
  set_long(0x1126, 1, 1);
  wait_args(0xffff, 120, 0x1100); emit(0xa860); event_result(0);
  check_word(0x4800, 0);
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  const auto immediate_start = std::chrono::steady_clock::now();
  if (run(zero, resource_test, second, 500) != 0 ||
      std::chrono::steady_clock::now() - immediate_start >= std::chrono::seconds(1)) return 54;

  resource_test = words({0, 1});
  failures.clear();
  set_long(0x1100, 0, 0x1120);
  set_word(0x1120, 10); set_long(0x1122, 0xffff, 0xffff);
  set_long(0x1126, 1, 1);
  emit(0x303c); emit(0xa860); emit(0xa746); emit(0x2448);
  wait_args(0xffff, 3, 0x1100); emit(0x4e92); event_result(0);
  check_word(0x4800, 0);
  emit(0x4e75);
  finish_checks();
  const auto timeout_start = std::chrono::steady_clock::now();
  const int timeout_result = run(zero, resource_test, second, 500);
  const auto timeout_elapsed = std::chrono::steady_clock::now() - timeout_start;
  if (timeout_result != 0 || timeout_elapsed < std::chrono::milliseconds(45) ||
      timeout_elapsed >= std::chrono::seconds(2)) {
    std::fprintf(stderr, "WaitNextEvent timeout result %d after %lld ms\n", timeout_result,
                 (long long)std::chrono::duration_cast<std::chrono::milliseconds>(timeout_elapsed).count());
    return 55;
  }

  resource_test = words({0, 1});
  failures.clear();
  set_word(0x4006, 1); set_long(0x4008, 0xabcd, 0x1234);
  emit(0x41ed); emit(0xff80); emit(0x317c); emit(1); emit(4);
  emit(0x43fa); const unsigned wait_callback_reference = resource_test.size(); emit(0);
  emit(0x2149); emit(6); emit(0x317c); emit(1); emit(10);
  emit(0x4268); emit(12); emit(0xa033); require_equal();
  wait_args(2, 120, 0); emit(0xa860); event_result(1);
  check_word(0x4800, 1); check_long(0x4802, 0xabcd, 0x1234);
  emit(0xa9f4);
  const unsigned wait_failure = resource_test.size(); emit(0xafff);
  const unsigned wait_callback = resource_test.size();
  set_long(0x14c, 0, 0x4000); set_long(0x150, 0, 0x4000);
  emit(0x4e75);
  w16(resource_test, wait_callback_reference,
      (unsigned)(int16_t)(wait_callback - wait_callback_reference));
  for (unsigned branch : failures) w16(resource_test, branch, wait_failure - branch);
  const auto callback_start = std::chrono::steady_clock::now();
  if (run(zero, resource_test, second, 1000) != 0 ||
      std::chrono::steady_clock::now() - callback_start >= std::chrono::seconds(1)) return 56;

  for (const Bytes& invalid : {
      words({0, 1, 0x2e7c, 0x00ff, 0xfffa, 0xa860}),
      words({0, 1, 0x558f, 0x3f3c, 0xffff, 0x42a7, 0x42a7, 0x42a7, 0xa860}),
      words({0, 1, 0x558f, 0x3f3c, 0xffff, 0x4878, 0x4800, 0x42a7,
             0x4878, 0x1100, 0xa860})}) {
    if (run(zero, invalid, second, 100) != 126) return 57;
  }

  const Bytes menu_a = {0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff,
                        1, 'A', 1, 'X', 0, 'Q', 0, 0, 0};
  const Bytes menu_b = {0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff,
                        1, 'B', 0};
  const std::vector<Extra> menu_resources = {
    {0x4d424152, 128, words({2, 128, 200})},
    {0x4d424152, 129, words({0})},
    {0x4d454e55, 128, menu_a},
    {0x4d454e55, 200, menu_b}
  };
  resource_test = words({0, 1});
  failures.clear();
  auto menu_init = [&] {
    emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe);
    emit(0xa912); emit(0xa930);
  };
  auto mbar = [&](unsigned id, unsigned op) {
    emit(0x598f); emit(0x3f3c); emit(id); emit(op); emit(0x205f);
  };
  auto menu_by_id = [&](unsigned id, unsigned op) {
    emit(0x598f); emit(0x3f3c); emit(id); emit(op); emit(0x205f);
  };
  emit(0x2b4f); emit(0xfff0);
  menu_init();
  mbar(128, 0xa9c0);
  emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x2b48); emit(0xffec);
  emit(0x2250); emit(0x0c51); emit(12); require_equal();
  emit(0x0c69); emit(18); emit(22); require_equal();
  emit(0x2469); emit(6); emit(0x2652); // first menu and record
  emit(0x0c53); emit(5); require_equal();
  emit(0x0c2b); emit('A'); emit(15); require_equal();
  emit(0x2469); emit(12); emit(0x2652);
  emit(0x0c53); emit(6); require_equal();
  menu_by_id(5, 0xa949); emit(0x2008); require_equal(); // not current yet
  emit(0x303c); emit(0xa93c); emit(0xa746);
  emit(0x2f2d); emit(0xffec); emit(0x4e90); // callable SetMenuBar
  emit(0x2078); emit(0x0a1c);
  emit(0xb1ed); emit(0xffec); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  menu_by_id(5, 0xa949);
  emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x2b48); emit(0xffe8);
  emit(0x558f); emit(0x2f2d); emit(0xffe8); emit(0xa950);
  emit(0x301f); emit(0x0c40); emit(1); require_equal();
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(1);
  emit(0x3f3c); emit(0x0100); emit(0xa945);
  emit(0x206d); emit(0xffe8); emit(0x2050);
  emit(0x0c28); emit(0x12); emit(20); require_equal();
  emit(0x303c); emit(0xa945); emit(0xa746);
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(1);
  emit(0x3f3c); emit(0x00ff); emit(0x4e90);
  emit(0x206d); emit(0xffe8); emit(0x2050);
  emit(0x0c28); emit(0); emit(20); require_equal();
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(1);
  emit(0x3f3c); emit(0x01ff); emit(0xa945);
  emit(0x206d); emit(0xffe8); emit(0x2050);
  emit(0x0c28); emit(0x12); emit(20); require_equal();
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(1);
  emit(0x4879); emit(0x0010); emit(0x1000); emit(0xa946);
  emit(0x0c79); emit(0x0158); emit(0x0010); emit(0x1000); require_equal();
  emit(0x598f); emit(0x3f3c); emit('q'); emit(0xa93e);
  emit(0x201f); emit(0x0c80); emit(5); emit(1); require_equal();
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(1); emit(0xa93a);
  emit(0x598f); emit(0x3f3c); emit('Q'); emit(0xa93e);
  emit(0x201f); emit(0x4a80); require_equal();
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(1); emit(0xa939);
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(0); emit(0xa93a);
  emit(0x598f); emit(0x3f3c); emit('Q'); emit(0xa93e);
  emit(0x201f); emit(0x4a80); require_equal();
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(0); emit(0xa939);
  emit(0x598f); emit(0x3f3c); emit('Q'); emit(0xa93e);
  emit(0x201f); emit(0x0c80); emit(5); emit(1); require_equal();
  emit(0x303c); emit(0xa949); emit(0xa746); emit(0x2448);
  menu_by_id(6, 0x4e92); emit(0x2008);
  emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  menu_by_id(128, 0xa949); emit(0x2008); require_equal(); // ID, not resource ID
  emit(0x11fc); emit(0); emit(0x0a5e);
  emit(0x2f2d); emit(0xffe8); emit(0x2f3c); emit(0x4452); emit(0x5652); emit(0xa94d);
  emit(0x0c38); emit(1); emit(0x0a5e); require_equal();
  emit(0x303c); emit(0xa937); emit(0xa746); emit(0x4e90);
  emit(0x2078); emit(0x0a1c); emit(0x2250);
  emit(0x0c69); emit(10); emit(10); require_equal();
  emit(0x0c69); emit(10); emit(16);
  emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x206d); emit(0xffec); emit(0x2250);
  emit(0x0c69); emit(10); emit(2); require_equal(); // source remains unchanged
  emit(0x41f9); emit(0x00f0); emit(0);
  emit(0x7000); emit(0x323c); emit(1519);
  const unsigned pixel_loop = resource_test.size();
  emit(0x8018); emit(0x51c9);
  const unsigned pixel_loop_offset = resource_test.size(); emit(0);
  w16(resource_test, pixel_loop_offset, (unsigned)(int16_t)(pixel_loop - pixel_loop_offset));
  emit(0x4a00); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x303c); emit(0xa9c0); emit(0xa746); emit(0x2448);
  mbar(129, 0x4e92); emit(0x2008);
  emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x2250); emit(0x0c51); emit(0); require_equal();
  mbar(999, 0xa9c0); emit(0x2008); require_equal();
  emit(0x323c); emit(99);
  const unsigned set_loop = resource_test.size();
  emit(0x2f2d); emit(0xffec); emit(0xa93c); emit(0x51c9);
  const unsigned set_loop_offset = resource_test.size(); emit(0);
  w16(resource_test, set_loop_offset, (unsigned)(int16_t)(set_loop - set_loop_offset));
  emit(0xa930); // reinitialize a nonempty current list
  menu_by_id(5, 0xa949); emit(0x2008); require_equal();
  menu_by_id(128, 0xa9bf); emit(0x2b48); emit(0xffe4);
  emit(0x2f08); emit(0x3f3c); emit(0); emit(0xa935);
  menu_by_id(200, 0xa9bf); emit(0x2f08); emit(0x3f3c); emit(5); emit(0xa935);
  emit(0x2078); emit(0x0a1c); emit(0x2050); emit(0x2068); emit(6);
  emit(0x2050); emit(0x0c50); emit(6); require_equal();
  emit(0x3f3c); emit(6); emit(0xa936);
  menu_by_id(6, 0xa949); emit(0x2008); require_equal();
  menu_by_id(5, 0xa949); emit(0xb1ed); emit(0xffe4); require_equal();
  emit(0xbfed); emit(0xfff0); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(qd_zero, resource_test, second, 4000, menu_resources) != 0) return 54;
  const Bytes resource_menu_test = resource_test;

  Bytes hierarchy_parent = menu_a;
  hierarchy_parent[19] = 0x1b;
  hierarchy_parent[20] = 6;
  Bytes hierarchy_child = menu_b;
  hierarchy_child.pop_back();
  hierarchy_child.insert(hierarchy_child.end(), {1, 'C', 0, 'S', 0, 0, 0, 0});
  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  menu_init();
  mbar(128, 0xa9c0); emit(0x2b48); emit(0xffec);
  emit(0x2f2d); emit(0xffec); emit(0xa93c);
  Bytes integrated_unlinked_test = resource_test;
  const Bytes sync_delay = words({0x207c, 0, 3, 0xa03b});
  integrated_unlinked_test.insert(integrated_unlinked_test.end(),
                                  sync_delay.begin(), sync_delay.end());
  const Bytes hierarchy_test_end = words({0x4e75});
  integrated_unlinked_test.insert(integrated_unlinked_test.end(),
                                  hierarchy_test_end.begin(), hierarchy_test_end.end());
  menu_by_id(200, 0xa9bf); emit(0x2b48); emit(0xffe8);
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(0xffff); emit(0xa935);
  Bytes integrated_hierarchy_test = resource_test;
  integrated_hierarchy_test.insert(integrated_hierarchy_test.end(),
                                   sync_delay.begin(), sync_delay.end());
  integrated_hierarchy_test.insert(integrated_hierarchy_test.end(),
                                   hierarchy_test_end.begin(), hierarchy_test_end.end());
  emit(0xa937);
  emit(0x2078); emit(0x0a1c); emit(0x2250);
  emit(0x0c51); emit(6); require_equal(); // only the parent appears in the menu bar
  emit(0x0c69); emit(18); emit(22); require_equal(); // both entries are retained
  menu_by_id(6, 0xa949); emit(0xb1ed); emit(0xffe8); require_equal();
  emit(0x598f); emit(0x3f3c); emit('S'); emit(0xa93e);
  emit(0x201f); emit(0x0c80); emit(6); emit(1); require_equal();
  emit(0x3f3c); emit(6); emit(0xa936);
  emit(0x598f); emit(0x3f3c); emit('S'); emit(0xa93e);
  emit(0x201f); emit(0x4a80); require_equal();
  emit(0x4e75);
  finish_checks();
  const Bytes hierarchy_menu_key_test = resource_test;
  const std::vector<Extra> hierarchy_resources = {
    {0x4d424152, 128, words({1, 128})},
    {0x4d454e55, 128, hierarchy_parent},
    {0x4d454e55, 200, hierarchy_child}
  };
  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfff0);
  menu_init();
  mbar(128, 0xa9c0); emit(0x2b48); emit(0xffec);
  emit(0x2f2d); emit(0xffec); emit(0xa93c);
  menu_by_id(200, 0xa9bf); emit(0x2b48); emit(0xffe8);
  emit(0x2f2d); emit(0xffe8); emit(0x3f3c); emit(0xffff); emit(0xa935);
  emit(0x598f); emit(0x2f3c); emit(10); emit(20); emit(0xa93d);
  emit(0x201f); emit(0x0c80); emit(6); emit(1); require_equal();
  emit(0x4e75);
  finish_checks();
  HierarchicalMenuQuickDraw menu_quickdraw;
  ClassicInputEvent hover_parent;
  hover_parent.available = true;
  hover_parent.h = 20;
  hover_parent.v = 30;
  ClassicInputEvent release_child;
  release_child.available = true;
  release_child.what = 2;
  release_child.h = 110;
  release_child.v = 30;
  menu_quickdraw.events = {hover_parent, release_child};
  if (run(qd_zero, resource_test, second, 1000, hierarchy_resources,
          nullptr, {}, nullptr, {}, &menu_quickdraw) != 0) {
    std::fprintf(stderr, "68k desktop hierarchical menu selection failed\n");
    return 54;
  }

  Bytes nested_child = hierarchy_child;
  nested_child[19] = 0x1b;
  nested_child[20] = 7;
  nested_child.resize(22);
  nested_child.insert(nested_child.end(), {1, 'D', 0, 0, 0, 0, 0});
  Bytes nested_leaf = menu_b;
  nested_leaf[1] = 7;
  nested_leaf.pop_back();
  nested_leaf.insert(nested_leaf.end(), {1, 'E', 0, 0, 0, 0, 0});
  std::vector<Extra> nested_resources = {
    {0x4d424152, 128, words({1, 128})},
    {0x4d454e55, 128, hierarchy_parent},
    {0x4d454e55, 200, nested_child},
    {0x4d454e55, 201, nested_leaf}
  };
  auto nested_test = [&](unsigned expected, std::vector<ClassicInputEvent> events,
                         const std::vector<Extra>& resources, int expected_status) {
    resource_test = words({0, 1});
    failures.clear();
    menu_init();
    mbar(128, 0xa9c0); emit(0x2f08); emit(0xa93c);
    for (unsigned id : {200u, 201u}) {
      menu_by_id(id, 0xa9bf);
      emit(0x2f08); emit(0x3f3c); emit(0xffff); emit(0xa935);
    }
    emit(0x598f); emit(0x2f3c); emit(10); emit(20); emit(0xa93d);
    emit(0x201f); emit(0x0c80); emit(expected >> 16); emit(expected & 0xffff);
    require_equal();
    emit(0x4e75);
    finish_checks();
    HierarchicalMenuQuickDraw qd;
    qd.events = std::move(events);
    if (run(qd_zero, resource_test, second, 1000, resources,
            nullptr, {}, nullptr, {}, &qd) != expected_status || qd.frames.size() < 3)
      return false;
    // The menu bar may change highlight, but popup pixels must be restored.
    const size_t bar_pixels = 20 * 640;
    const bool painted = std::any_of(qd.frames.begin(), qd.frames.end(), [&](const Bytes& frame) {
      return frame.size() == qd.frames.front().size() && frame.size() >= bar_pixels &&
          !std::equal(frame.begin() + bar_pixels, frame.end(),
                      qd.frames.front().begin() + bar_pixels);
    });
    return painted && qd.frames.front().size() == qd.frames.back().size() &&
        qd.frames.front().size() >= bar_pixels &&
        std::equal(qd.frames.front().begin() + bar_pixels, qd.frames.front().end(),
                   qd.frames.back().begin() + bar_pixels);
  };
  ClassicInputEvent hover_child = hover_parent;
  hover_child.h = 110;
  ClassicInputEvent release_nested = release_child;
  release_nested.h = 200;
  ClassicInputEvent release_other = release_child;
  release_other.v = 49;
  ClassicInputEvent release_outside = release_child;
  release_outside.h = 400;
  release_outside.v = 200;
  if (!nested_test(0x00070001, {hover_parent, hover_child, release_nested},
                   nested_resources, 0) ||
      !nested_test(0x00060002, {hover_parent, hover_child, release_other},
                   nested_resources, 0) ||
      !nested_test(0x00070001,
                   {hover_parent, hover_child, hover_parent, hover_child, release_nested},
                   nested_resources, 0) ||
      !nested_test(0, {hover_parent, hover_child, release_outside},
                   nested_resources, 0)) {
    std::fprintf(stderr, "68k nested desktop menu tracking failed\n");
    return 54;
  }
  auto clamped_resources = nested_resources;
  for (unsigned resource : {2u, 3u}) {
    Bytes& data = clamped_resources[resource].data;
    data.resize(16);
    for (unsigned i = 0; i < 25; ++i) {
      const bool link = resource == 2 && i == 24;
      data.insert(data.end(), {1, 'X', 0, (uint8_t)(link ? 0x1b : 0),
                               (uint8_t)(link ? 7 : 0), 0});
    }
    data.push_back(0);
  }
  ClassicInputEvent hover_bottom = hover_child;
  hover_bottom.v = 463;
  ClassicInputEvent release_bottom = release_nested;
  release_bottom.v = 466;
  if (!nested_test(0x00070019, {hover_parent, hover_bottom, release_bottom},
                   clamped_resources, 0)) {
    std::fprintf(stderr, "68k nested menu bottom-edge clamping failed\n");
    return 54;
  }
  auto missing_resources = nested_resources;
  missing_resources[2].data[20] = 8;
  if (!nested_test(0, {hover_parent, release_child}, missing_resources, 0)) {
    std::fprintf(stderr, "68k unresolved nested menu was selectable\n");
    return 54;
  }
  auto disabled_resources = nested_resources;
  disabled_resources[3].data[13] &= ~1;
  if (!nested_test(0, {hover_parent, release_child}, disabled_resources, 0)) {
    std::fprintf(stderr, "68k disabled nested menu was selectable\n");
    return 54;
  }
  auto cyclic_resources = nested_resources;
  cyclic_resources[3].data[19] = 0x1b;
  cyclic_resources[3].data[20] = 6;
  ClassicInputEvent hover_nested = hover_child;
  hover_nested.h = 200;
  if (!nested_test(0, {hover_parent, hover_child, hover_nested},
                   cyclic_resources, 126)) {
    std::fprintf(stderr, "68k cyclic nested menu was not rejected\n");
    return 54;
  }

  if (run(qd_zero, hierarchy_menu_key_test, second, 1000, hierarchy_resources) != 0) {
    std::fprintf(stderr, "68k hierarchical menu insertion or MenuKey failed\n");
    return 54;
  }
  MenuCapturePresentation captured_menus;
  TextQuickDraw menu_capture_qd;
  if (run(qd_zero, integrated_hierarchy_test, second, 3000, hierarchy_resources,
          nullptr, {}, &captured_menus, {}, &menu_capture_qd) != 0 ||
      captured_menus.menus.size() != 1 || captured_menus.menus[0].items.size() != 1 ||
      !captured_menus.menus[0].items[0].hierarchical ||
      !captured_menus.menus[0].items[0].submenu_available ||
      captured_menus.menus[0].items[0].submenu_id != 6 ||
      captured_menus.menus[0].items[0].submenu_items.size() != 1) {
    std::fprintf(stderr, "68k hierarchical menu presentation linkage failed\n");
    return 54;
  }
  MenuCapturePresentation unlinked_menus;
  if (run(qd_zero, integrated_unlinked_test, second, 3000,
          {{0x4d424152, 128, words({1, 128})},
           {0x4d454e55, 128, hierarchy_parent}},
          nullptr, {}, &unlinked_menus, {}, &menu_capture_qd) != 0 ||
      unlinked_menus.menus.size() != 1 || unlinked_menus.menus[0].items.size() != 1 ||
      !unlinked_menus.menus[0].items[0].hierarchical ||
      unlinked_menus.menus[0].items[0].submenu_available ||
      unlinked_menus.menus[0].items[0].enabled) {
    std::fprintf(stderr, "68k unresolved hierarchical menu was exposed as selectable\n");
    return 54;
  }

  resource_test = words({0, 1});
  failures.clear();
  menu_init();
  emit(0x23fc); emit(0x0346); emit(0x696c); emit(0x0010); emit(0x1000); // "Fil"
  emit(0x598f); emit(0x3f3c); emit(42); emit(0x4879); emit(0x0010); emit(0x1000);
  emit(0xa931); emit(0x285f); emit(0x200c);
  emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x204c); emit(0xa025); emit(0x0c80); emit(0); emit(19); require_equal();
  emit(0x2254); emit(0x0c51); emit(42); require_equal();
  emit(0x0ca9); emit(0xffff); emit(0xffff); emit(10); require_equal();
  emit(0x0ca9); emit(0x0346); emit(0x696c); emit(14); require_equal();
  emit(0x0c29); emit(0); emit(18); require_equal();
  emit(0x2f0c); emit(0x3f3c); emit(0); emit(0xa935);
  menu_by_id(42, 0xa949); emit(0xb1cc); require_equal();
  emit(0x558f); emit(0x2f0c); emit(0xa950);
  emit(0x301f); emit(0x4a40); require_equal();
  const std::string append_text = "Open/O<BI!x^A;(Quit/Q;(-";
  std::vector<uint8_t> append_bytes{(uint8_t)append_text.size()};
  append_bytes.insert(append_bytes.end(), append_text.begin(), append_text.end());
  if (append_bytes.size() & 1) append_bytes.push_back(0);
  for (size_t i = 0; i < append_bytes.size(); i += 2)
    set_word(0x4800 + i, ((unsigned)append_bytes[i] << 8) | append_bytes[i + 1]);
  emit(0x7040); emit(0xa11e); // force the menu to move when it grows
  emit(0x2f0c); emit(0x4878); emit(0x4800); emit(0xa933);
  emit(0x558f); emit(0x2f0c); emit(0xa950);
  emit(0x301f); emit(0x0c40); emit(3); require_equal();
  emit(0x2254);
  emit(0x0c29); emit('A'); emit(23); require_equal();
  emit(0x0c69); emit(0x4f78); emit(24); require_equal();
  emit(0x0c29); emit(3); emit(26); require_equal();
  emit(0x2f0c); emit(0x3f3c); emit(1); emit(0x4878); emit(0x4900); emit(0xa946);
  check_long(0x4900, 0x044f, 0x7065);
  emit(0x598f); emit(0x3f3c); emit('o'); emit(0xa93e);
  emit(0x201f); emit(0x0c80); emit(42); emit(1); require_equal();
  emit(0x598f); emit(0x3f3c); emit('Q'); emit(0xa93e);
  emit(0x201f); emit(0x4a80); require_equal();
  set_word(0x4800, 0x0158);
  emit(0x303c); emit(0xa933); emit(0xa746); emit(0x2448);
  emit(0x2f0c); emit(0x4878); emit(0x4800); emit(0x4e92);
  emit(0x558f); emit(0x2f0c); emit(0xa950);
  emit(0x301f); emit(0x0c40); emit(4); require_equal();
  emit(0x2f0c); emit(0x2f3c); emit(0x4452); emit(0x5652); emit(0xa94d);
  emit(0xa937);
  emit(0x3f3c); emit(42); emit(0xa936);
  emit(0x2f0c); emit(0xa932);
  menu_by_id(42, 0xa949); emit(0x2008); require_equal();
  emit(0x303c); emit(0xa931); emit(0xa746); emit(0x2448);
  emit(0x4239); emit(0x0010); emit(0x1000); // empty title
  emit(0x598f); emit(0x3f3c); emit(7); emit(0x4879); emit(0x0010); emit(0x1000);
  emit(0x4e92); emit(0x285f); emit(0x200c);
  emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x2254); emit(0x0c51); emit(7); require_equal();
  emit(0x0c69); emit(0); emit(14); require_equal();
  emit(0x2f0c); emit(0xa932);
  emit(0x4e75);
  finish_checks();
  if (run(qd_zero, resource_test, second, 1000) != 0) return 54;

  const int named_fork = resource_fork_file({
      {0x54455354, 6, words({0x9abc}), 0, {'M', 'i', 'd', 'd', 'l', 'e'}}});
  if (named_fork < 0) return 54;
  FakeFileSystem named_filesystem;
  named_filesystem.resource_forks = {{{'B'}, named_fork}};
  resource_test = words({0, 1});
  failures.clear();
  menu_init();
  menu_by_id(128, 0xa9bf); emit(0x2848); // preserve an existing item
  emit(0x1b7c); emit(1); emit(0x0101);
  emit(0x1b7c); emit('B'); emit(0x0102);
  emit(0x3f3c); emit(0); emit(0x486d); emit(0x0101); emit(0xa997);
  emit(0x301f); emit(0x0c40); emit(3); require_equal();
  emit(0x3f3c); emit(2); emit(0xa998); // enumerate even maps above the current file
  emit(0x3f3c); emit(0); emit(0xa99b);
  emit(0x7040); emit(0xa11e); // force menu relocation when it grows
  emit(0x2f0c); emit(0x2f3c); emit(0x5445); emit(0x5354); emit(0xa94d);
  emit(0x0c38); emit(1); emit(0x0a5e); require_equal();
  emit(0x558f); emit(0x2f0c); emit(0xa950);
  emit(0x301f); emit(0x0c40); emit(4); require_equal();
  emit(0x2f0c); emit(0x3f3c); emit(2); emit(0x4878); emit(0x4900); emit(0xa946);
  check_long(0x4900, 0x0541, 0x6c70); // Alpha
  emit(0x2f0c); emit(0x3f3c); emit(3); emit(0x4878); emit(0x4900); emit(0xa946);
  check_long(0x4900, 0x0442, 0x3b2f); // B;/(
  emit(0x2f0c); emit(0x3f3c); emit(4); emit(0x4878); emit(0x4900); emit(0xa946);
  check_long(0x4900, 0x064d, 0x6964); // Middle
  emit(0x3f3c); emit(0); emit(0xa99b);
  emit(0x598f); emit(0x2f3c); emit(0x5445); emit(0x5354);
  emit(0x3f3c); emit(1); emit(0xa9a0); emit(0x205f);
  emit(0x2250); emit(0x0c51); emit(0x1234); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(qd_zero, resource_test, second, 1000, {
      {0x4d454e55, 128, menu_a},
      {0x54455354, 1, words({0x1234}), 0, {'B', ';', '/', '('}},
      {0x54455354, 2, words({0x5678}), 0, {'A', 'l', 'p', 'h', 'a'}},
      {0x54455354, 3, words({0}), 0, {'.', 'h', 'i', 'd', 'd', 'e', 'n'}},
      {0x54455354, 4, words({0}), 0, {'%', 'h', 'i', 'd', 'd', 'e', 'n'}},
      {0x54455354, 5, words({0})}}, &named_filesystem) != 0) {
    close(named_fork);
    std::fprintf(stderr, "68k AppendResMenu resource enumeration failed\n");
    return 54;
  }
  close(named_fork);
  for (const Bytes& invalid : {
      words({0, 1, 0x598f, 0x3f3c, 1, 0x42a7, 0xa931}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930,
             0x598f, 0x3f3c, 1, 0x2f3c, 0xffff, 0xffff, 0xa931}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930,
             0x598f, 0x3f3c, 1, 0x4879, 0x0010, 0x1000, 0xa931, 0x205f,
             0x2f08, 0xa932, 0x558f, 0x2f08, 0xa950}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930,
             0x598f, 0x3f3c, 1, 0x4879, 0x0010, 0x1000, 0xa931, 0x205f,
             0x33fc, 0x012f, 0x0010, 0x1100, 0x2f08,
             0x4879, 0x0010, 0x1100, 0xa933})}) {
    if (run(qd_zero, invalid, second, 100) != 126) return 55;
  }

  Bytes pressure = words({0, 1, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 1, 0xa9a0, 0x205f});
  pressure.insert(pressure.end(), resource_menu_test.begin() + 4, resource_menu_test.end());
  auto pressured_resources = menu_resources;
  pressured_resources.push_back({0x54455354, 1, Bytes(3 * 1024 * 1024 - 1024)});
  if (run(qd_zero, pressure, second, 4000, pressured_resources) != 0) return 59;
  for (const Bytes& invalid : {
      words({0, 1, 0x598f, 0x3f3c, 128, 0xa9c0}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930,
             0x2e7c, 0x00ff, 0xfffc, 0xa9c0}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0x42a7, 0xa93c}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930,
             0x42a7, 0x2f3c, 0x4452, 0x5652, 0xa94d})}) {
    if (run(qd_zero, invalid, second, 100, menu_resources) != 126) return 55;
  }
  const Bytes get_bad_mbar = words({
    0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930,
    0x598f, 0x3f3c, 128, 0xa9c0
  });
  if (run(qd_zero, get_bad_mbar, second, 100,
          {{0x4d424152, 128, words({2, 128})}}) != 126) return 56;
  Bytes bad_menu = menu_a;
  bad_menu[16] = 100;
  if (run(qd_zero, get_bad_mbar, second, 100,
          {{0x4d424152, 128, words({1, 128})}, {0x4d454e55, 128, bad_menu}}) != 126) return 57;
  bad_menu = menu_a;
  bad_menu[7] = 1;
  if (run(qd_zero, get_bad_mbar, second, 100,
          {{0x4d424152, 128, words({1, 128})}, {0x4d454e55, 128, bad_menu}}) != 126) return 58;

  resource_test = words({0, 1});
  failures.clear();
  get(0x5445, 0x5354, 7);
  emit(0x2b48); emit(0xfffc);
  emit(0xa069); emit(0x0c00); emit(0x20); require_equal();
  emit(0xa029); emit(0x4a80); require_equal();
  emit(0x0c78); emit(0); emit(0x0220); require_equal();
  emit(0xa029); emit(0xa069); emit(0x0c00); emit(0xa0); require_equal();
  emit(0x7000); emit(0x103c); emit(0x60); emit(0xa06a);
  emit(0xa069); emit(0x0c00); emit(0x60); require_equal();
  emit(0x303c); emit(0xa029); emit(0xa346); emit(0x2448);
  emit(0x206d); emit(0xfffc); emit(0x4e92);
  emit(0xa069); emit(0x0c00); emit(0xe0); require_equal();
  emit(0xa02a); emit(0xa069); emit(0x0c00); emit(0x60); require_equal();
  emit(0x2f08); emit(0xa9a3);
  emit(0xa029); emit(0x0c80); emit(0xffff); emit(0xff93); require_equal();
  emit(0x0c78); emit(0xff93); emit(0x0220); require_equal();
  get(0x5445, 0x5354, 7);
  emit(0xb1ed); emit(0xfffc); require_equal();
  emit(0xa069); emit(0x0c00); emit(0x20); require_equal();
  emit(0x207c); emit(0); emit(0);
  emit(0xa029); emit(0x0c80); emit(0xffff); emit(0xff93); require_equal();
  emit(0x203c); emit(0xab12); emit(0x3456); emit(0xa055);
  emit(0x0c80); emit(0x0012); emit(0x3456); require_equal();
  emit(0x303c); emit(0xa055); emit(0xa346); emit(0x2448);
  emit(0x203c); emit(0xfffe); emit(0xdcba); emit(0x4e92);
  emit(0x0c80); emit(0x00fe); emit(0xdcba); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 300,
          {{0x54455354, 7, words({0x1234})}}) != 0) return 60;
  const Bytes locked_resource = words({
    0, 1, 0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 7, 0xa9a0, 0x205f,
    0xa069, 0x0c00, 0xe0, 0x6602, 0xa9f4, 0xafff
  });
  if (run(zero, locked_resource, second, 100,
          {{0x54455354, 7, words({0x1234}), 0x30}}) != 0) return 61;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x7005); emit(0xa31e);
  emit(0x6600); failures.push_back(resource_test.size()); emit(0); // condition codes
  emit(0x2b48); emit(0xfffc);
  emit(0x4a90); require_equal(); emit(0x0c28); emit(0); emit(4); require_equal();
  emit(0x20bc); emit(0x1122); emit(0x3344);
  emit(0xa021); emit(0x0c80); emit(0); emit(5); require_equal();
  emit(0xa01f); emit(0x4a80); require_equal();
  emit(0x303c); emit(0xa31e); emit(0xa346); emit(0x2448);
  emit(0x7005); emit(0x4e92);
  emit(0xb1ed); emit(0xfffc); require_equal(); // released block reused
  emit(0x4a90); require_equal(); emit(0x0c28); emit(0); emit(4); require_equal();
  emit(0xa01f); emit(0xa01f);
  emit(0x0c80); emit(0xffff); emit(0xff91); require_equal();
  emit(0x0c78); emit(0xff91); emit(0x0220); require_equal();
  emit(0x70ff); emit(0xa31e);
  emit(0x6a00); failures.push_back(resource_test.size()); emit(0); // negative condition
  emit(0x0c80); emit(0xffff); emit(0xff94); require_equal();
  emit(0x2008); require_equal();
  emit(0x7000); emit(0xa11e);
  emit(0x2008); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0xa021); emit(0x4a80); require_equal(); // zero-size block
  emit(0xa01f);
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 300) != 0) return 62;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x303c); emit(0xa01c); emit(0xa346); emit(0x2848);
  emit(0x4e94); emit(0x2200);
  emit(0x7009); emit(0xa11e); emit(0x2448);
  emit(0x7005); emit(0xa122); emit(0x2648);
  emit(0xa01c); emit(0x9081);
  emit(0x0c80); emit(0xffff); emit(0xffec); require_equal();
  emit(0x204a); emit(0xa01f);
  emit(0x4e94); emit(0x9081);
  emit(0x0c80); emit(0xffff); emit(0xfff8); require_equal();
  emit(0x204b); emit(0xa023);
  emit(0xa01c); emit(0xb081); require_equal();
  emit(0x2400);
  emit(0xa41c); emit(0x2200);
  emit(0x7009); emit(0xa51e); emit(0x2448);
  emit(0xa41c); emit(0x9081);
  emit(0x0c80); emit(0xffff); emit(0xfff4); require_equal();
  emit(0xa01c); emit(0xb082); require_equal();
  emit(0x204a); emit(0xa01f);
  emit(0xa41c); emit(0xb081); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 200) != 0) return 62;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x31fc); emit(0xbeef); emit(0x47fe);
  emit(0x31fc); emit(0xcafe); emit(0x4810);
  emit(0x207c); emit(0); emit(0x4800); emit(0x7001); emit(0xa090);
  emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x0c78); emit(2); emit(0x4800); require_equal();
  emit(0x0c78); emit(0x0900); emit(0x4804); require_equal();
  emit(0x0c78); emit(3); emit(0x4806); require_equal();
  emit(0x4ab8); emit(0x4808); require_equal();
  emit(0x0c78); emit(0xbeef); emit(0x47fe); require_equal();
  emit(0x0c78); emit(0xcafe); emit(0x4810); require_equal();
  emit(0x303c); emit(0xa090); emit(0xa346); emit(0x2448);
  emit(0x303c); emit(0xa89f); emit(0xa746);
  emit(0xb1ca); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x207c); emit(0); emit(0x4800); emit(0x7002); emit(0x4e92);
  emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x2008); emit(0x0c80); emit(0); emit(0x4800); require_equal();
  for (unsigned version : {0u, 0xffffu, 3u}) {
    emit(0x303c); emit(version); emit(0xa090);
    emit(0x0c80); emit(0xffff); emit(version == 3 ? 0xea82 : 0xea83); require_equal();
    emit(0x0c78); emit(0x0900); emit(0x4804); require_equal();
  }
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 200) != 0) return 63;
  for (unsigned pointer : {0x4801u, 0x00fffff8u})
    if (run(zero, words({0, 1, 0x207c, pointer >> 16, pointer & 0xffff,
                        0x7001, 0xa090}), second) != 126) return 63;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x303c); emit(0xa1ad); emit(0xa346); emit(0x2448);
  emit(0x303c); emit(0xa89f); emit(0xa746);
  emit(0xb1ca); emit(0x6700); failures.push_back(resource_test.size()); emit(0);
  emit(0x203c); emit(0x7379); emit(0x7376); emit(0x4e92);
  emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x2008); emit(0x0c80); emit(0); emit(0x0900); require_equal();
  emit(0x43ed); emit(0xfffc);
  emit(0x203c); emit(0x7379); emit(0x7376); emit(0xa1ad); emit(0x2288);
  emit(0x0cad); emit(0); emit(0x0900); emit(0xfffc); require_equal();
  emit(0x203c); emit(0x7164); emit(0x2020); emit(0xa1ad);
  emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x2008); require_equal();
  emit(0x203c); emit(0x6d61); emit(0x6368); emit(0xa1ad); // 'mach'
  emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x2008); emit(0x0c80); emit(0); emit(406); require_equal();
  emit(0x203c); emit(0x7072); emit(0x6f63); emit(0xa1ad); // 'proc'
  emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x2008); emit(0x0c80); emit(0); emit(3); require_equal();
  emit(0x203c); emit(0x6e6f); emit(0x6e65); emit(0xa1ad);
  emit(0x6a00); failures.push_back(resource_test.size()); emit(0);
  emit(0x0c80); emit(0xffff); emit(0xea51); require_equal();
  emit(0x2008); require_equal();
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 200) != 0) return 63;

  resource_test = words({0, 1});
  failures.clear();
  emit(0x2b4f); emit(0xfffc);
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0xa930); emit(0xa9cc); emit(0x42a7); emit(0xa97b);
  emit(0x2b7c); emit(0x0341); emit(0x4243); emit(0xfe40);
  emit(0x2b7c); emit(0x0244); emit(0x4500); emit(0xfe48);
  emit(0x486d); emit(0xfe40); emit(0x486d); emit(0xfe48);
  emit(0x42a7); emit(0x42a7); emit(0xa98b);
  emit(0x2078); emit(0x0aa0); emit(0x2050);
  emit(0x0c90); emit(0x0341); emit(0x4243); require_equal();
  emit(0x2078); emit(0x0aa4); emit(0x2050);
  emit(0x0c50); emit(0x0244); require_equal();
  emit(0x2078); emit(0x0aa4); emit(0x2050); emit(0x2f08);
  emit(0x2078); emit(0x0aa0); emit(0x2050); emit(0x2f08);
  emit(0x42a7); emit(0x42a7);
  emit(0x303c); emit(0xa98b); emit(0xa746); emit(0x4e90);
  emit(0x2078); emit(0x0aa0); emit(0x2050);
  emit(0x0c50); emit(0x0244); require_equal();
  emit(0x2078); emit(0x0aa4); emit(0x2050);
  emit(0x0c90); emit(0x0341); emit(0x4243); require_equal();
  get(0x5445, 0x5354, 9);
  emit(0x2050); emit(0x2f08); emit(0x42a7); emit(0x42a7); emit(0x42a7); emit(0xa98b);
  emit(0x2078); emit(0x0aa0); emit(0x2050);
  emit(0x0c10); emit(0x00ff); require_equal();
  emit(0x0c28); emit(0x007f); emit(255); require_equal();
  emit(0x2078); emit(0x0aa4); emit(0x2050);
  emit(0x0c90); emit(0x0341); emit(0x4243); require_equal();
  emit(0x422d); emit(0xfe50);
  emit(0x42a7); emit(0x486d); emit(0xfe50); emit(0x42a7); emit(0x42a7); emit(0xa98b);
  emit(0x2078); emit(0x0aa4); emit(0x2050); emit(0x0c10); emit(0); require_equal();
  emit(0x486d); emit(0xfe40); emit(0x42a7); emit(0x42a7); emit(0x42a7);
  emit(0x4eba);
  const unsigned param_glue_offset = resource_test.size(); emit(0);
  emit(0x2078); emit(0x0aa0); emit(0x2050);
  emit(0x0c90); emit(0x0341); emit(0x4243); require_equal();
  emit(0xbfed); emit(0xfffc); require_equal();
  emit(0x4e75);
  finish_checks();
  w16(resource_test, param_glue_offset,
      (unsigned)(int16_t)(resource_test.size() - param_glue_offset));
  emit(0xad8b); emit(0xafff);
  Bytes max_param(256);
  max_param[0] = 255; max_param[255] = 0x7f;
  if (run(qd_zero, resource_test, second, 300, {{0x54455354, 9, max_param}}) != 0) return 64;
  for (const Bytes& invalid : {
      words({0, 1, 0x42a7, 0x42a7, 0x42a7, 0x42a7, 0xa98b}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0xa9cc,
             0x42a7, 0xa97b, 0x42b8, 0x0aa0, 0x42a7, 0x42a7, 0x42a7, 0x42a7, 0xa98b}),
      words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0xa9cc,
             0x42a7, 0xa97b, 0x13fc, 1, 0x00ff, 0xffff, 0x42a7, 0x42a7,
             0x42a7, 0x2f3c, 0x00ff, 0xffff, 0xa98b})}) {
    if (run(qd_zero, invalid, second, 100) != 126) return 65;
  }

  FakeFileSystem filesystem;
  resource_test = words({0, 1});
  failures.clear();
  emit(0x207c); emit(0x0010); emit(0x1000);  // parameter block
  emit(0x217c); emit(0x0010); emit(0x1100); emit(18);
  emit(0x217c); emit(0x1234); emit(0x5678); emit(12);
  emit(0xa214); emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x0ca8); emit(0x1234); emit(0x5678); emit(12); require_equal();
  emit(0x0c68); emit(0); emit(16); require_equal();
  emit(0x0c68); emit(0xff9c); emit(22); require_equal();
  emit(0x0ca8); emit(0x1234); emit(0x5678); emit(28); require_equal();
  emit(0x0c68); emit(0xff9c); emit(32); require_equal();
  emit(0x0ca8); emit(0x1122); emit(0x3344); emit(48); require_equal();
  emit(0x0cb9); emit(0x0454); emit(0x6573); emit(0x0010); emit(0x1100); require_equal();
  emit(0xa014); emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x303c); emit(0xa014); emit(0xa346); emit(0x2448);
  emit(0x207c); emit(0x0010); emit(0x1000); emit(0x4e92);
  emit(0x6600); failures.push_back(resource_test.size()); emit(0);
  emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 200, {}, &filesystem) != 0 ||
      filesystem.calls != 3 || !filesystem.resource_reads) return 66;
  filesystem.error = -35;
  const Bytes get_vol_error = words({
    0, 1, 0x207c, 0x0010, 0x1000, 0xa214,
    0x0c80, 0xffff, 0xffdd, 0x660a, 0x0c68, 0xffdd, 16, 0x6602, 0xa9f4, 0xafff
  });
  if (run(zero, get_vol_error, second, 100, {}, &filesystem) != 0) return 67;
  for (const Bytes& invalid : {
      words({0, 1, 0x207c, 0, 1, 0xa214}),
      words({0, 1, 0x207c, 0x00ff, 0xffe0, 0xa214}),
      words({0, 1, 0x207c, 0x0010, 0x1000, 0x217c, 0x0010, 0x1000, 18, 0xa214})}) {
    if (run(zero, invalid, second, 100, {}, &filesystem) != 126) return 68;
  }
  if (run(zero, words({0, 1, 0x207c, 0x0010, 0x1000, 0xa214}), second) != 126) return 69;

  filesystem.error = 0;
  filesystem.calls = 0;
  resource_test = words({0, 1});
  failures.clear();
  emit(0x207c); emit(0x0010); emit(0x1000);
  emit(0x217c); emit(0x0010); emit(0x1100); emit(18);
  emit(0x317c); emit(2); emit(24);
  emit(0x217c); emit(0x1234); emit(0x5678); emit(12);
  emit(0x7008); emit(0xa260); require_equal();
  emit(0x0ca8); emit(0); emit(0); emit(12); require_equal();
  emit(0x0ca8); emit(0x1234); emit(0x5678); emit(32); require_equal();
  emit(0x0c68); emit(0x0200); emit(36); require_equal();
  emit(0x0ca8); emit(0); emit(42); emit(40); require_equal();
  emit(0x0ca8); emit(0x1122); emit(0x3344); emit(58); require_equal();
  emit(0x0cb9); emit(0x0454); emit(0x6573); emit(0x0010); emit(0x1100); require_equal();
  emit(0x317c); emit(1); emit(28);
  emit(0x317c); emit(0xff9c); emit(22);
  emit(0x7008); emit(0xa260); require_equal();
  emit(0x0c68); emit(2); emit(24); require_equal();
  emit(0x203c); emit(0x1234); emit(8); emit(0xa260); require_equal();
  emit(0x303c); emit(0xa260); emit(0xa346); emit(0x2448);
  emit(0x207c); emit(0x0010); emit(0x1000);
  emit(0x7008); emit(0x4e92); require_equal();
  emit(0x317c); emit(2); emit(28);
  emit(0x4268); emit(22);
  emit(0x7008); emit(0xa260); emit(0x0c40); emit(0xffda); require_equal();
  emit(0x0c68); emit(0xffda); emit(16); require_equal();
  emit(0x4268); emit(28);
  emit(0x317c); emit(3); emit(24);
  emit(0x7008); emit(0xa260); emit(0x0c40); emit(0xffcd); require_equal();
  emit(0x0c68); emit(0xffcd); emit(16); require_equal();
  emit(0xa9f4);
  finish_checks();
  if (run(zero, resource_test, second, 200, {}, &filesystem) != 0 || filesystem.calls != 4) return 70;
  filesystem.error = -35;
  const Bytes get_fcb_error = words({
    0, 1, 0x207c, 0x0010, 0x1000, 0x317c, 2, 24, 0x7008, 0xa260,
    0x0c80, 0xffff, 0xffdd, 0x660a, 0x0c68, 0xffdd, 16, 0x6602, 0xa9f4, 0xafff
  });
  if (run(zero, get_fcb_error, second, 100, {}, &filesystem) != 0) return 71;
  for (const Bytes& invalid : {
      words({0, 1, 0x207c, 0, 1, 0x7008, 0xa260}),
      words({0, 1, 0x207c, 0x0010, 0x1000, 0x217c, 0x0010, 0x1000, 18, 0x7008, 0xa260}),
      words({0, 1, 0x207c, 0x0010, 0x1000, 0x7009, 0xa260}),
      words({0, 1, 0x207c, 0x0010, 0x1000, 0x317c, 0xffff, 28, 0x7008, 0xa260})}) {
    if (run(zero, invalid, second, 100, {}, &filesystem) != 126) return 72;
  }
  if (run(zero, words({0, 1, 0x207c, 0x0010, 0x1000, 0x317c, 2, 24, 0x7008, 0xa260}),
          second) != 126) return 73;

  FakeFileManager file_manager;
  resource_test = words({0, 1});
  failures.clear();
  auto require_at_least_file_reference = [&](unsigned compare) {
    emit(compare); emit(0x2000);
    emit(0x6500); failures.push_back(resource_test.size()); emit(0);
  };
  emit(0x207c); emit(0x0010); emit(0x1000);
  emit(0x23fc); emit(0x0464); emit(0x6174); emit(0x0010); emit(0x1100);
  emit(0x13fc); emit(0x0061); emit(0x0010); emit(0x1104);
  emit(0x217c); emit(0x0010); emit(0x1100); emit(18);
  emit(0x217c); emit(0xdead); emit(0xbeef); emit(48);
  emit(0x4268); emit(22);
  emit(0x117c); emit(1); emit(27);
  emit(0xa000); emit(0x4a40); require_equal();                // Open
  emit(0x0ca8); emit(0xdead); emit(0xbeef); emit(48); require_equal();
  emit(0x3628); emit(24);                                     // D3 = refnum
  require_at_least_file_reference(0x0c43);
  emit(0x217c); emit(0x0010); emit(0x1200); emit(32);
  emit(0x217c); emit(0); emit(16); emit(36);
  emit(0x4268); emit(44);
  emit(0xa002); emit(0x4a40); require_equal();                // Read
  emit(0x0ca8); emit(0); emit(4); emit(40); require_equal();
  emit(0x0cb9); emit(0x4c45); emit(0x4f50); emit(0x0010); emit(0x1200); require_equal();
  emit(0x0cb9); emit(0); emit(0); emit(0x0010); emit(0x1204); require_equal();
  emit(0xb668); emit(24); require_equal();
  emit(0x317c); emit(8); emit(24);                            // Leopard's own refnum
  emit(0xa011); emit(0x0c40); emit(0xffcd); require_equal();  // GetEOF: rfNumErr
  emit(0x3143); emit(24);
  emit(0x43fa); const unsigned completion_lea = resource_test.size(); emit(0);
  emit(0x2149); emit(12);
  emit(0x7277);
  emit(0xa402); emit(0x4a40); require_equal();                // async Read
  emit(0x0c79); emit(0x55aa); emit(0x0010); emit(0x1300); require_equal();
  emit(0x0cb9); emit(0x0010); emit(0x1000); emit(0x0010); emit(0x1304); require_equal();
  emit(0x0c81); emit(0); emit(0x77); require_equal();
  emit(0x42a8); emit(12);
  emit(0xa001); emit(0x4a40); require_equal();                // Close
  emit(0xa002); emit(0x0c40); emit(0xffcd); require_equal();
  emit(0x23fc); emit(0x0464); emit(0x6174); emit(0x0010); emit(0x1406);
  emit(0x13fc); emit(0x0061); emit(0x0010); emit(0x140a);
  emit(0x554f); emit(0x4879); emit(0x0010); emit(0x1400);    // FSpOpenDF
  emit(0x1f3c); emit(1);
  emit(0x4879); emit(0x0010); emit(0x1500);
  emit(0x303c); emit(2); emit(0xaa52);
  emit(0x301f); require_equal();
  emit(0x3839); emit(0x0010); emit(0x1500);
  require_at_least_file_reference(0x0c44);
  emit(0x554f); emit(0x3f3c); emit(0x8000);                   // FindFolder
  emit(0x2f3c); emit(0x7072); emit(0x6566); emit(0x4227);
  emit(0x4879); emit(0x0010); emit(0x1600);
  emit(0x4879); emit(0x0010); emit(0x1604);
  emit(0x7000); emit(0xa823);
  emit(0x301f); require_equal();
  emit(0x0c79); emit(0xff9c); emit(0x0010); emit(0x1600); require_equal();
  emit(0x0cb9); emit(0); emit(0x1234); emit(0x0010); emit(0x1604); require_equal();
  emit(0xa9f4);
  w16(resource_test, completion_lea, resource_test.size() - completion_lea);
  emit(0x33fc); emit(0x55aa); emit(0x0010); emit(0x1300);    // completion routine
  emit(0x23c8); emit(0x0010); emit(0x1304);
  emit(0x7200); emit(0x4e75);
  finish_checks();
  if (run(zero, resource_test, second, 400, {}, &file_manager) != 0 || file_manager.bad ||
      file_manager.opens != 1 || file_manager.reads != 2 || file_manager.closes != 2 ||
      file_manager.spec_opens != 1 || file_manager.folders != 1) {
    std::fprintf(stderr, "68k File Manager bridge: bad=%d opens=%u reads=%u closes=%u "
                 "spec_opens=%u folders=%u\n", file_manager.bad, file_manager.opens,
                 file_manager.reads, file_manager.closes, file_manager.spec_opens,
                 file_manager.folders);
    return 74;
  }
  return 0;
}
