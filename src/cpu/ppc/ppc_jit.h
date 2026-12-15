#pragma once

#include "cpu/ppc/ppc.h"

#include <cstdio>

// The PowerPC translator (ppc_jit.cpp). ppc_run, declared in ppc.h, goes
// through it unless COCAINE_JIT=0 or a debugging aid needs the interpreter.

// Guest memory from `addr` on has been unmapped, mapped over or changed
// under the guest's own instruction-cache flush: forget translations of it.
void ppc_jit_invalidate(u32 addr, u64 size);

// For crash reports. If the fault described by `context` (what a signal
// handler is given) happened in translated code, brings `s` up to date: its
// pc, which translated code doesn't keep, and the registers that were being
// held in host registers. Safe to call from a fault handler.
bool ppc_jit_fault(const void* context, PPCState& s);

// A host call translated code may make in place, without going back out
// through ppc_run: `fn` does everything the call does. Only r0 and r2-r12
// (the arguments and the registers a call needn't keep) are up to date in
// `s`, and only those may be changed. For quick ones that never stop the
// thread (the comm page's memcpy and bzero). Ids below 64.
using PPCInlineCall = void (*)(PPCState& s);
void ppc_jit_inline_call(u16 id, PPCInlineCall fn);

// Held across fork by the forking thread, like the kernel layer's own locks.
void ppc_jit_fork_lock(bool take);

// For working on the translator: with COCAINE_JIT_STATS set, prints what it did.
void ppc_jit_report();
// Always available: the instructions handed to the interpreter most often
// since the program started, as "opcode.extended count" lines to `out`.
void ppc_jit_slow_report(FILE* out);
// The guest instruction whose translation holds host address `host_pc`, if
// any; for sampling a running thread. Never waits (false while translating).
bool ppc_jit_guest_pc(u64 host_pc, u32& guest_pc);
