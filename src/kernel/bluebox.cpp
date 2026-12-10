// The PowerPC Blue Box assist: guest pseudo-kernel calls and transitions.

#include "kernel/process.h"

#include <mach/mach.h>
#include <signal.h>
#include <unistd.h>

#include <cstdio>

namespace {
constexpr u32 kPageMask = GuestMemory::kPageSize - 1;
constexpr u32 kStateMask = 0x000f0000;
constexpr u32 kPseudoKernel = 0x00010000;
constexpr u32 kSystemContext = 0x00020000;
constexpr u32 kAlternateContext = 0x00030000;
constexpr u32 kExceptionHandler = 0x00040000;
constexpr u32 kOutsideBlue = 0x00050000;
constexpr u32 kCR2Mask = 0x00f00000;
constexpr u32 kMSRDebug = 0x00000600;
constexpr u32 kMSRGuestBits = 0x00000f00;
constexpr u32 kCR0Equal = 0x20000000;
}

bool Process::bluebox_page_valid(const Thread& t) const {
  const u32 page = t.bluebox.descriptor & ~kPageMask;
  return mem_.range_ok(page, GuestMemory::kPageSize, GuestMemory::kRead | GuestMemory::kWrite);
}

bool Process::bluebox_descriptor_valid(const Thread& t) const {
  return bluebox_page_valid(t) &&
         (t.bluebox.descriptor & kPageMask) <= GuestMemory::kPageSize - 16;
}

void Process::bluebox_bad_descriptor() {
  std::fprintf(stderr, "cocaine: Blue Box descriptor is inaccessible or spans its page\n");
  exit_code_ = 128 + SIGSEGV;
  exited_ = true;
}

void Process::bluebox_fast_trap(Thread& t, u32 num) {
  PPCState& s = t.ppc;
  std::lock_guard<std::mutex> lk(kmu_);
  auto& b = t.bluebox;
  if (num == 0x6005) {
    const u32 desc = s.gpr[5], page = desc & ~kPageMask;
    const bool root = opt_.as_root ? ids_[1].load() == 0 : geteuid() == 0;
    if (!root || b.enabled || !s.gpr[4] || !desc ||
        !mem_.range_ok(page, GuestMemory::kPageSize, GuestMemory::kRead | GuestMemory::kWrite)) {
      s.gpr[3] = KERN_FAILURE;
      return;
    }
    b = {};
    b.enabled = true;
    b.descriptor = desc;
    b.table = s.gpr[4];
    b.task_id = s.gpr[3];
    b.trap_vector = mem_.r32(page);
    b.syscall_vector = mem_.r32(page + 4);
    b.interrupt_vector = mem_.r32(page + 8);
    b.pending_vector = mem_.r32(page + 12);
    b.preemptive = b.interrupt_vector == 0;
    s.gpr[3] = KERN_SUCCESS;
    return;
  }
  if (num == 0x6006) {
    const bool root = opt_.as_root ? ids_[1].load() == 0 : geteuid() == 0;
    if (!root || !b.enabled) {
      s.gpr[3] = KERN_FAILURE;
      return;
    }
    b = {};
    s.gpr[3] = KERN_SUCCESS;
    return;
  }
  if (num == 0x6007) {
    Thread* found = nullptr;
    auto consider = [&](Thread& candidate) {
      if (!found && !candidate.done && candidate.bluebox.enabled &&
          candidate.bluebox.task_id == s.gpr[3]) found = &candidate;
    };
    consider(main_);
    for (const auto& candidate : threads_) consider(*candidate);
    if (!found) {
      s.gpr[3] = ~0u;
    } else {
      found->bluebox.task_env = s.gpr[4];
      s.gpr[3] = 0;
    }
    return;
  }

  Thread* target = nullptr;
  auto consider = [&](Thread& candidate) {
    if (target || candidate.done || !candidate.bluebox.enabled) return;
    if (!bluebox_page_valid(candidate)) {
      bluebox_bad_descriptor();
      return;
    }
    const u32 page = candidate.bluebox.descriptor & ~kPageMask;
    if (mem_.r32(page + 8)) target = &candidate;
  };
  consider(main_);
  for (const auto& candidate : threads_) consider(*candidate);
  if (exited_ || !target) {
    s.gpr[3] = KERN_FAILURE;
  } else if (target == &t) {
    const u32 page = b.descriptor & ~kPageMask;
    mem_.w32(page + 32, mem_.r32(page + 32) | ((mem_.r32(page + 44) >> 20) & 15));
    s.gpr[3] = KERN_SUCCESS;
  } else if (target->bluebox.pending_interrupts >= 16) {
    s.gpr[3] = KERN_RESOURCE_SHORTAGE;
  } else {
    ++target->bluebox.pending_interrupts;
    s.gpr[3] = KERN_SUCCESS;
  }
}

void Process::bluebox_enter(Thread& t, u32 vector) {
  auto& b = t.bluebox;
  PPCState& s = t.ppc;
  // The interrupt-control fields use the page base; the exception data
  // begins at the descriptor address supplied by the guest.
  const u32 page = b.descriptor & ~kPageMask;
  if (mem_.r32(page + 8)) {
    u32 icw = mem_.r32(page + 32);
    if ((icw & kStateMask) == kSystemContext) icw = (icw & ~15u) | ((s.cr >> 20) & 15);
    mem_.w32(page + 32, (icw & ~kStateMask) | kPseudoKernel);
  }
  b.redirect_syscalls = false;
  b.msr &= ~kMSRDebug;
  mem_.w32(b.descriptor, s.pc);
  mem_.w32(b.descriptor + 4, b.msr);
  mem_.w32(b.descriptor + 12, s.gpr[1]);
  s.gpr[1] = mem_.r32(b.descriptor + 8);
  s.pc = vector;
}

void Process::bluebox_exit(Thread& t) {
  auto& b = t.bluebox;
  PPCState& s = t.ppc;
  const u32 page = b.descriptor & ~kPageMask;
  s.ctr = mem_.r32(b.descriptor + 12);
  if (mem_.r32(page + 8)) {
    const u32 state = mem_.r32(page + 36);
    u32 icw = (mem_.r32(page + 32) & ~kStateMask) | (state & kStateMask);
    if (state == kSystemContext) {
      s.cr = (s.cr & ~kCR2Mask) | ((icw & 15) << 20);
    } else if (icw & mem_.r32(page + 40)) {
      mem_.w32(b.descriptor + 12, s.gpr[1]);
      s.gpr[1] = mem_.r32(b.descriptor + 8);
      s.pc = b.pending_vector;
      return;
    }
    mem_.w32(page + 32, icw);
  }
  b.redirect_syscalls = true;
  b.msr = (b.msr & ~kMSRGuestBits) | (mem_.r32(b.descriptor + 4) & kMSRGuestBits);
  s.pc = mem_.r32(b.descriptor);
}

bool Process::bluebox_syscall(Thread& t) {
  if (!t.bluebox.enabled) return false;
  std::lock_guard<std::mutex> lk(kmu_);
  auto& b = t.bluebox;
  PPCState& s = t.ppc;
  if (!b.enabled || !b.redirect_syscalls) return false;
  const u32 num = s.gpr[0];
  if (num == ~0u || num == ~1u) {
    s.cr = (s.cr & ~kCR0Equal) | (b.preemptive ? kCR0Equal : 0);
    if (num == ~1u) s.gpr[0] = b.task_env;
    return true;
  }
  if (num == 0x7ff2 || num == 0x7ff3) return false;
  if (!bluebox_descriptor_valid(t)) {
    bluebox_bad_descriptor();
  } else {
    bluebox_enter(t, b.syscall_vector);
  }
  return true;
}

bool Process::bluebox_trap(Thread& t, u32 pc) {
  if (!t.bluebox.enabled) return false;
  std::lock_guard<std::mutex> lk(kmu_);
  auto& b = t.bluebox;
  if (!b.enabled || pc - b.table > 64) return false;
  if (!bluebox_descriptor_valid(t)) {
    bluebox_bad_descriptor();
  } else if (pc - b.table == 64) {
    bluebox_exit(t);
  } else {
    bluebox_enter(t, b.trap_vector);
  }
  return true;
}

void Process::bluebox_deliver_interrupts(Thread& t) {
  if (!t.bluebox.enabled) return;
  std::lock_guard<std::mutex> lk(kmu_);
  auto& b = t.bluebox;
  if (!b.enabled || !b.pending_interrupts) return;
  if (!bluebox_page_valid(t)) {
    bluebox_bad_descriptor();
    return;
  }
  PPCState& s = t.ppc;
  const u32 page = b.descriptor & ~kPageMask;
  while (b.pending_interrupts) {
    --b.pending_interrupts;
    u32 icw = mem_.r32(page + 32);
    const u32 state = icw & kStateMask;
    const u32 post = mem_.r32(page + 44);
    if (state == kSystemContext) {
      s.cr |= post;
    } else if (state == kAlternateContext) {
      mem_.w32(page + 16, s.pc);
      mem_.w32(page + 20, b.msr);
      mem_.w32(page + 28, s.gpr[1]);
      s.gpr[1] = mem_.r32(page + 24);
      s.pc = b.interrupt_vector;
      b.msr &= ~kMSRDebug;
      b.redirect_syscalls = false;
      icw = (icw & ~kStateMask) | kPseudoKernel;
      mem_.w32(page + 32, icw | ((post >> 20) & 15));
    } else if (state == kPseudoKernel || state == kExceptionHandler || state == kOutsideBlue) {
      mem_.w32(page + 32, icw | ((post >> 20) & 15));
    }
  }
}
