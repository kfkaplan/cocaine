#include "m68k.h"

#include <array>
#include <cstdio>

#include <mach/mach.h>

namespace {
std::array<unsigned char, 0x4000> memory{};
bool bad_access = false;
}

extern "C" unsigned int m68k_read_memory_8(unsigned int address) {
  if (address >= memory.size()) {
    bad_access = true;
    m68k_end_timeslice();
    return 0;
  }
  return memory[address];
}

extern "C" unsigned int m68k_read_memory_16(unsigned int address) {
  const unsigned high = m68k_read_memory_8(address);
  const unsigned low = m68k_read_memory_8(address + 1);
  return (high << 8) | low;
}

extern "C" unsigned int m68k_read_memory_32(unsigned int address) {
  const unsigned high = m68k_read_memory_16(address);
  const unsigned low = m68k_read_memory_16(address + 2);
  return (high << 16) | low;
}

extern "C" void m68k_write_memory_8(unsigned int address, unsigned int value) {
  if (address >= memory.size()) {
    bad_access = true;
    m68k_end_timeslice();
    return;
  }
  memory[address] = (unsigned char)value;
}

extern "C" void m68k_write_memory_16(unsigned int address, unsigned int value) {
  m68k_write_memory_8(address, value >> 8);
  m68k_write_memory_8(address + 1, value);
}

extern "C" void m68k_write_memory_32(unsigned int address, unsigned int value) {
  m68k_write_memory_16(address, value >> 16);
  m68k_write_memory_16(address + 2, value);
}

int main() {
  m68k_write_memory_32(0, 0x3000);
  m68k_write_memory_32(4, 0x1000);
  m68k_write_memory_16(0x1000, 0x702a);  // moveq #42,d0
  m68k_write_memory_16(0x1002, 0x5280);  // addq.l #1,d0
  m68k_write_memory_16(0x1004, 0x23c0);  // move.l d0,$2000
  m68k_write_memory_32(0x1006, 0x2000);
  m68k_init();
  m68k_set_cpu_type(M68K_CPU_TYPE_68020);
  m68k_pulse_reset();
  for (int i = 0; i < 10 && m68k_get_reg(nullptr, M68K_REG_PC) != 0x100a; ++i) {
    m68k_execute(1);
    if (bad_access) break;
  }
  if (bad_access || m68k_get_reg(nullptr, M68K_REG_PC) != 0x100a ||
      m68k_get_reg(nullptr, M68K_REG_D0) != 43 || m68k_read_memory_32(0x2000) != 43) {
    std::fprintf(stderr, "synthetic 68k program failed\n");
    return 1;
  }

  // The runtime steps one instruction per m68k_execute call, so arming
  // Musashi's bus-error trap must not make system calls (Darwin's setjmp
  // saves the signal mask, which slowed 68k execution about tenfold).
  m68k_write_memory_16(0x100a, 0x60fe);  // bra.s *
  task_events_info_data_t before{}, after{};
  mach_msg_type_number_t count = TASK_EVENTS_INFO_COUNT;
  if (task_info(mach_task_self(), TASK_EVENTS_INFO, (task_info_t)&before, &count) !=
      KERN_SUCCESS)
    return 1;
  constexpr int kSteps = 10000;
  for (int i = 0; i < kSteps; ++i) m68k_execute(1);
  count = TASK_EVENTS_INFO_COUNT;
  if (task_info(mach_task_self(), TASK_EVENTS_INFO, (task_info_t)&after, &count) !=
      KERN_SUCCESS)
    return 1;
  const int calls = after.syscalls_unix - before.syscalls_unix;
  if (bad_access || m68k_get_reg(nullptr, M68K_REG_PC) != 0x100a || calls > kSteps / 10) {
    std::fprintf(stderr, "single-step 68k execution made %d system calls in %d steps\n",
                 calls, kSteps);
    return 1;
  }
  return 0;
}
