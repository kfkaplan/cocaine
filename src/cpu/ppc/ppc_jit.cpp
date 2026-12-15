// The PowerPC translator: guest code turned into ARM64 code a block at a time.
//
// A block is a straight run of guest instructions, up to the first one that
// always goes somewhere else. Each instruction becomes a few ARM64 ones that
// work on the same PPCState the interpreter uses: guest registers stay in
// that structure, so at any point outside a block the state is complete and
// the interpreter could carry on from it. That is what makes the fallback
// cheap: an instruction with no translation here (anything rare, and AltiVec)
// is done by calling the interpreter for that one instruction.
//
// Blocks are kept for good and found three ways. A branch to a fixed place
// is first a jump back out to ppc_jit_run, which translates the target and
// then rewrites that jump to go straight there, so the next time costs
// nothing. A branch through a register (a return, a call through a pointer)
// looks its target up in a table, in a few instructions, without leaving
// translated code. Anything else goes through ppc_jit_run.
//
// Every block begins by taking its length off a countdown, and unless it was
// reached by a jump forward, by leaving if that has run out first: how
// control gets back to the kernel layer to deliver signals, and what
// --max-insns counts.
//
// When guest memory holding translated code is unmapped, mapped over or
// flushed from the cache by the guest (which PowerPC programs must do after
// writing code), the blocks from those pages are forgotten and the jumps
// into them undone. Their ARM64 code is not reused: another thread may still
// be inside it.

#include "cpu/rounding.h"
#include "cpu/ppc/ppc_jit.h"

#include <libkern/OSCacheControl.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/ucontext.h>

#include <algorithm>
#include <set>
#include <array>
#include <atomic>
#include <cfenv>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

#include "cpu/ppc/a64.h"

#include <mach/mach.h>
#include <mach/mach_vm.h>

namespace {

using namespace a64;

// Bit-field moves a64.h hasn't (yet): `width` bits from the bottom of rn to
// bit `lsb` of rd, the rest of rd cleared (ubfiz) or kept (bfi, in a64.h);
// and `width` bits from bit `lsb` of rn to the bottom of rd, the rest kept.
constexpr u32 ubfizw(int rd, int rn, u32 lsb, u32 width) { return bfm(0x53000000, rd, rn, (32 - lsb) & 31, width - 1); }
constexpr u32 tbnzx(int rt, u32 bit, s64 off) { return 0xB7000000 | (bit & 31) << 19 | ((u32)(off / 4) & 0x3FFF) << 5 | (u32)rt; }
constexpr u32 subx_i(int rd, int rn, u32 imm) { return 0xD1000000 | (imm & 0xFFF) << 10 | (u32)rn << 5 | (u32)rd; }
constexpr u32 bfxilw(int rd, int rn, u32 lsb, u32 width) { return bfm(0x33000000, rd, rn, lsb, lsb + width - 1); }
// A pair of words to or from [rn + off], off a multiple of 4 below 256.
constexpr u32 stpw_at(int r1, int r2, int rn, u32 off) { return 0x29000000 | (off / 4 & 0x7F) << 15 | (u32)r2 << 10 | (u32)rn << 5 | (u32)r1; }
constexpr u32 ldpw_at(int r1, int r2, int rn, u32 off) { return 0x29400000 | (off / 4 & 0x7F) << 15 | (u32)r2 << 10 | (u32)rn << 5 | (u32)r1; }

constexpr u32 kRegionSize = 128u << 20;  // every branch within it reaches
constexpr u32 kTableBits = 16;
constexpr int kMaxBlock = 128;  // guest instructions

// Registers with a fixed job while translated code runs. The rest of the
// callee-saved ones are untouched; w0-w17 are scratch.
constexpr int ST = 19;      // the PPCState
constexpr int MEM = 20;     // host address of guest address 0
constexpr int BUDGET = 24;  // guest instructions left before going back

// Why translated code came back.
enum Reason : u32 { kLookup, kBudget, kLink, kSyscall, kHostCall, kStop };

#define OFF(field) ((u32)__builtin_offsetof(PPCState, field))
constexpr u32 gpr_at(u32 n) { return OFF(gpr) + 4 * n; }
constexpr u32 fpr_at(u32 n) { return OFF(fpr) + 8 * n; }

constexpr u32 kXerCA = 0x20000000u;

// A jump out of a block to a fixed guest address: the instruction to rewrite
// once the target is translated, and the code it starts out pointing at.
struct Site {
  u32 patch;   // offset of the `b`
  u32 stub;    // offset of the code that asks for the target
  u32 target;  // guest address
  bool call = false;  // a `bl`, not a `b`
  bool forward = false;  // to a later guest address: may skip the target's countdown check
  u32 cond = 0;  // offset of a conditional branch to the `b`, aimed at the target itself when in reach
};

// The register cache's host registers: v7-v31 (v0-v4 are scratch, v5 and
// v6 kept for SAT and a constant).
constexpr int kCacheBase = 7, kCacheSize = 25;

// Which cached registers only the host registers have (Translator's
// cache), from host code offset `offset` on: slot i's guest register as
// kind << 5 | number (0 for none), and whether v5 holds SAT to be set.
struct DirtyNote {
  u32 offset = 0;
  u8 slot[kCacheSize] = {};
  bool sat = false;
  bool same(const DirtyNote& o) const { return sat == o.sat && !memcmp(slot, o.slot, sizeof slot); }
};

struct FlagNote {
  u32 from, to;  // host code offsets
  u8 field;
  bool is_signed;
};

struct Block {
  u32 pc = 0;
  u32 count = 0;  // guest instructions
  u32 code = 0, code_end = 0;
  bool dead = false;
  std::vector<u32> incoming;  // sites rewritten to jump here
  std::vector<u32> at;        // where each guest instruction's code starts
  std::vector<DirtyNote> notes;
  // Registers swapped for the block: (m, x) is guest register m kept in
  // x's host register, x in the PPCState (Translator::swap_plan).
  std::vector<std::pair<u8, u8>> swaps;
  // Where a CR field left unmade for a branch further on is in the host's
  // flags instead (Translator::cr_skip), for ppc_jit_fault.
  std::vector<FlagNote> flag_notes;
  std::vector<u32> pages;  // other guest pages whose code its translation depends on (Translator::may_look)
  // Each nop that code after a call starts with, and the code to send it to
  // instead when the block is dropped (Translator::call_site).
  std::vector<std::pair<u32, u32>> conts;
};

struct Jit {
  std::mutex mu;
  bool tried = false;
  // Whether any thread has set XER's summary overflow. Until one does,
  // compares leave it out of the CR field they make (it is a load and an
  // OR on every compare, a tenth of Python's time); the first time one
  // does, every translation is dropped, and new ones put it in.
  std::atomic<bool> so_mode{false};
  u8* base = nullptr;
  u32 used = 0;
  u64* table = nullptr;  // entries are (guest address << 32) | code offset
  std::deque<Block> blocks;
  std::vector<Site> sites;
  std::unordered_map<u32, u32> by_pc;                 // guest address -> block
  std::map<u32, u32> by_code;                         // code offset -> block
  std::unordered_map<u32, std::vector<u32>> by_page;  // guest page -> blocks
  u32 t_enter = 0, t_exit = 0, t_lookup = 0, t_lookup_kept = 0, t_budget = 0, t_link = 0, t_syscall = 0,
      t_hostcall = 0, t_stop = 0, t_step = 0, t_altivec = 0, t_altivec_mem = 0, t_icbi = 0, t_inline_fast = 0;
};
Jit g;

// lvsl and lvsr in host order: a vector register's bytes are stored
// reversed (see PPCState::Vec), so guest byte i is host byte 15 - i.
alignas(16) const u8 kDescending15[16] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0};
alignas(16) const u8 kDescending31[16] = {31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16};
alignas(16) const u8 kAscending15[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
// The vlogefp and vexptefp coefficients (ppc.h), each in all four words.
template <size_t N>
struct Splatted {
  alignas(16) u32 v[N][4];
  constexpr explicit Splatted(const u32 (&c)[N]) : v{} {
    for (size_t i = 0; i < N; i++)
      for (u32& w : v[i]) w = c[i];
  }
};
constexpr Splatted kVlogSplatted(kVlogCoefficients);
constexpr Splatted kVexpSplatted(kVexpCoefficients);

thread_local PPCStop tl_stop;

// For working on the translator: COCAINE_JIT_STATS=1 counts what leaves
// translated code and which instructions went to the interpreter.
struct Stats {
  bool on = false;
  u64 reasons[6] = {};
  u64 translating_ns = 0;  // with the lock held
  std::mutex mu;
  std::unordered_map<u32, u64> stepped;  // by opcode and extended opcode
};
Stats g_stats;

struct Ret {
  u64 reason;
  s64 left;
};
using Enter = Ret (*)(PPCState*, u8* mem, void* code, s64 budget, u64* table);

struct Writing {  // this thread may write translated code, and not run it
  Writing() { pthread_jit_write_protect_np(0); }
  ~Writing() { pthread_jit_write_protect_np(1); }
};

inline u32 guest32(const u8* mem, u32 a) {
  u32 v;
  memcpy(&v, mem + a, 4);
  return __builtin_bswap32(v);
}

// ---- what translated code calls ----------------------------------------------

// Always counted, cheaply, whatever COCAINE_JIT_STATS says: which
// instructions translated code hands to the interpreter, by opcode and
// extended opcode (AltiVec's as count_altivec numbers them). Counts are
// approximate (threads may race on one), which is all a profile needs.
// SIGINFO writes the busiest to the session log: the way to see what a
// program launched from the launcher spends its slow path on.
constexpr u32 kSlowKeys = 64u << 11;
std::atomic<u32> g_slow[kSlowKeys];
inline u32 slow_key(u32 insn) {
  const u32 op = insn >> 26;
  u32 sub = 0;
  if (op == 4) sub = (insn & 0x3F) >= 32 ? insn & 0x3F : insn & 0x7FF;
  else if (op == 31 || op == 19 || op == 63 || op == 59) sub = (insn >> 1) & 0x3FF;
  return op << 11 | sub;
}
inline void count_slow(u32 insn) {
  std::atomic<u32>& c = g_slow[slow_key(insn)];
  c.store(c.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

// Host calls made in place (ppc_jit_inline_call).
std::atomic<PPCInlineCall> g_inline[64];

// A thread's XER has summary overflow set: from now on compares must copy
// it, so every translation made without it goes.
void so_seen() {
  {
    std::lock_guard<std::mutex> lk(g.mu);
    if (g.so_mode.load(std::memory_order_relaxed)) return;
    g.so_mode.store(true, std::memory_order_relaxed);
  }
  ppc_jit_invalidate(0, 1ull << 32);
}

// One instruction, done by the interpreter. Returns nonzero if it stopped
// for the kernel layer's attention instead (or as well).
u32 helper_step(PPCState* s, u32 pc) {
  s->pc = pc;
  count_slow(guest32(s->mem, pc));
  if (__builtin_expect(g_stats.on, 0)) {
    const u32 insn = guest32(s->mem, pc);
    const u32 op = insn >> 26;
    const bool extended = op == 31 || op == 19 || op == 63 || op == 59;
    std::lock_guard<std::mutex> lk(g_stats.mu);
    g_stats.stepped[op << 16 | (extended ? (insn >> 1) & 0x3FF : 0)]++;
  }
  // The instruction is already counted, in the block's length: the
  // interpreter's count of it would be a second one.
  const u64 icount = s->icount;
  t_keep_guest_rounding = true;
  const PPCStop st = ppc_interp(*s, 1);
  t_keep_guest_rounding = false;
  s->icount = icount;
  ppc_apply_rounding(s->fpscr);  // (free: the mode is already the guest's)
  if (st.kind == PPCStopKind::Budget) {
    if (!(s->xer >> 31) || g.so_mode.load(std::memory_order_relaxed)) return 0;
    // It set summary overflow: out, before the rest of this block (made
    // without it) runs.
    so_seen();
    tl_stop = PPCStop{PPCStopKind::Budget, s->pc, 0};
    return 1;
  }
  tl_stop = st;
  return 1;
}

// With COCAINE_JIT_STATS, AltiVec instructions are counted too: opcode 4,
// then the low six bits for the three-operand forms (32 and up) or the low
// eleven otherwise; loads and stores as opcode 31 with their extended opcode.
void count_altivec(u32 insn) {
  const u32 op = insn >> 26;
  const u32 sub = op == 4 ? ((insn & 0x3F) >= 32 ? insn & 0x3F : insn & 0x7FF) : (insn >> 1) & 0x3FF;
  std::lock_guard<std::mutex> lk(g_stats.mu);
  g_stats.stepped[op << 16 | sub]++;
}

u32 helper_altivec(PPCState* s, u32 insn, u32 pc) {
  count_slow(insn);
  if (__builtin_expect(g_stats.on, 0)) count_altivec(insn);
  if (altivec_exec(*s, insn)) return 0;
  s->pc = pc;
  tl_stop = {PPCStopKind::Illegal, pc, insn};
  return 1;
}

u32 helper_altivec_mem(PPCState* s, u32 insn, u32 pc) {
  count_slow(insn);
  if (__builtin_expect(g_stats.on, 0)) count_altivec(insn);
  if (altivec_memory(*s, insn)) return 0;
  s->pc = pc;
  tl_stop = {PPCStopKind::Illegal, pc, insn};
  return 1;
}

void helper_icbi(PPCState*, u32 address) { ppc_jit_invalidate(address & ~31u, 32); }

// ---- emitting ----------------------------------------------------------------

// Where guest registers live while translated code runs. The busiest are
// kept in host registers the whole time: they are loaded from the PPCState
// on the way in and stored back on every way out (and around every call
// into cocaine), so outside translated code the PPCState is always
// complete. The rest stay in the PPCState and are loaded and stored as
// each instruction needs them.
constexpr int kMap[32] = {
    0,  27, 1,  2,  3,  4,  5,  6,   // r0, r1 (the stack pointer), r2-r7
    7,  8,  9,  10, 11, -1, -1, -1,  // r8-r12
    -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, 22, 21, 23, 25, 26,  // r27-r31
};
constexpr int CRREG = 28;  // the condition register
// Scratch: values being worked on, and two for the shared sequences below.
constexpr int T0 = 12, T1 = 13, T2 = 14, T3 = 15, S0 = 16, S1 = 17;

struct Emitter {
  u32* p = nullptr;

  void e(u32 word) { *p++ = word; }
  u32 here() const { return (u32)((u8*)p - g.base); }
  void jump(u32 to) { e(b((s64)to - (s64)here())); }
  void call(u32 to) { e(bl((s64)to - (s64)here())); }

  // A constant into a 32-bit register, in one instruction or two.
  void imm(int rd, u32 v) {
    if ((v & 0xFFFF0000u) == 0) {
      e(movzw(rd, v));
    } else if ((v & 0xFFFFu) == 0) {
      e(movzw(rd, v >> 16, 1));
    } else if ((v & 0xFFFF0000u) == 0xFFFF0000u) {
      e(movnw(rd, ~v & 0xFFFF));
    } else if ((v & 0xFFFFu) == 0xFFFFu) {
      e(movnw(rd, (~v >> 16) & 0xFFFF, 1));
    } else {
      e(movzw(rd, v & 0xFFFF));
      e(movkw(rd, v >> 16, 1));
    }
  }
  void address(int rd, const void* where) {
    const u64 a = (u64)where;
    e(movzx(rd, a & 0xFFFF));
    e(movkx(rd, (a >> 16) & 0xFFFF, 1));
    e(movkx(rd, (a >> 32) & 0xFFFF, 2));
    e(movkx(rd, (a >> 48) & 0xFFFF, 3));
  }
  // The registers kept in host registers, to and from the PPCState.
  void spill() {
    for (u32 n = 0; n < 32; n++) {
      if (kMap[n] >= 0) e(strw_at(kMap[n], ST, gpr_at(n)));
    }
    e(strw_at(CRREG, ST, OFF(cr)));
  }
  void fill() {
    for (u32 n = 0; n < 32; n++) {
      if (kMap[n] >= 0) e(ldrw_at(kMap[n], ST, gpr_at(n)));
    }
    e(ldrw_at(CRREG, ST, OFF(cr)));
  }
};

// The code every block shares: getting in, getting out, and the calls.
// Blocks pass these a guest address in w16 and a second word in w17.
void emit_common() {
  Emitter m;
  m.p = (u32*)g.base;
  // Offset 0 is where an empty table entry leads, for a branch to guest
  // address 0: let ppc_run deal with that.
  u32* const zero = m.p;
  m.e(0);

  g.t_exit = m.here();  // w0: the reason
  m.e(movx(1, BUDGET));
  m.e(ldp_at(19, 20, SP, 16));
  m.e(ldp_at(21, 22, SP, 32));
  m.e(ldp_at(23, 24, SP, 48));
  m.e(ldp_at(25, 26, SP, 64));
  m.e(ldp_at(27, 28, SP, 80));
  for (int d = 8; d < 16; d += 2) m.e(ldpd_at(d, d + 1, SP, 96 + 8 * (d - 8)));
  m.e(ldp_post(29, 30, SP, 160));
  m.e(ret());

  g.t_enter = m.here();  // x0 state, x1 memory, x2 code, x3 budget, x4 table
  // d8-d15 too: translated code uses v7-v15 for its register cache, and
  // the low halves of v8-v15 are the caller's to keep.
  m.e(stp_pre(29, 30, SP, -160));
  for (int d = 8; d < 16; d += 2) m.e(stpd_at(d, d + 1, SP, 96 + 8 * (d - 8)));
  m.e(stp_at(19, 20, SP, 16));
  m.e(stp_at(21, 22, SP, 32));
  m.e(stp_at(23, 24, SP, 48));
  m.e(stp_at(25, 26, SP, 64));
  m.e(stp_at(27, 28, SP, 80));
  m.e(movx(ST, 0));
  m.e(movx(MEM, 1));
  m.e(movx(BUDGET, 3));
  m.e(strx_at(4, ST, OFF(jit_table)));
  m.e(movx(S0, 2));
  m.fill();
  m.e(br(S0));

  // Ways out. w16 is the guest address to go on from, w17 a word to pass along.
  auto leave = [&](bool keep_pc, bool arg, Reason why) {
    const u32 at = m.here();
    m.spill();
    if (!keep_pc) m.e(strw_at(S0, ST, OFF(pc)));
    if (arg) m.e(strw_at(S1, ST, OFF(jit_arg)));
    m.e(movzw(0, why));
    m.jump(g.t_exit);
    return at;
  };
  g.t_lookup = leave(false, false, kLookup);
  g.t_lookup_kept = leave(true, false, kLookup);
  g.t_budget = leave(false, false, kBudget);
  g.t_link = leave(false, true, kLink);
  g.t_syscall = leave(false, true, kSyscall);
  g.t_hostcall = leave(false, true, kHostCall);
  g.t_stop = leave(true, false, kStop);

  // Calls into cocaine, reached with `bl`: routine(state, w17, w16), with
  // the guest's registers in the PPCState for the routine to use and
  // change. What it returns comes back in w16.
  auto calls = [&](const void* routine) {
    const u32 at = m.here();
    m.spill();
    m.e(stp_pre(29, 30, SP, -16));
    m.e(movx(0, ST));
    m.e(movw(1, S1));
    m.e(movw(2, S0));
    m.address(S0, routine);
    m.e(blr(S0));
    m.e(ldp_post(29, 30, SP, 16));
    m.e(movw(S0, 0));
    m.fill();
    m.e(ret());
    return at;
  };
  g.t_step = calls((const void*)&helper_step);
  g.t_altivec = calls((const void*)&helper_altivec);
  g.t_altivec_mem = calls((const void*)&helper_altivec_mem);
  g.t_icbi = calls((const void*)&helper_icbi);

  // An inline call (ppc_jit_inline_call), the function in x17: only the
  // registers it may use (r0, r2-r12, in the host's x0-x11, which a host
  // function needn't keep) stored around it. A memcpy from the comm page
  // spent more on storing and loading all nineteen than on the copy.
  g.t_inline_fast = m.here();
  m.e(strw_at(0, ST, gpr_at(0)));
  for (int x = 1; x < 11; x += 2) m.e(stpw_at(x, x + 1, ST, gpr_at((u32)x + 1)));
  m.e(strw_at(11, ST, gpr_at(12)));
  m.e(stp_pre(29, 30, SP, -16));
  m.e(movx(0, ST));
  m.e(blr(S1));
  m.e(ldp_post(29, 30, SP, 16));
  m.e(ldrw_at(0, ST, gpr_at(0)));
  for (int x = 1; x < 11; x += 2) m.e(ldpw_at(x, x + 1, ST, gpr_at((u32)x + 1)));
  m.e(ldrw_at(11, ST, gpr_at(12)));
  m.e(ret());

  const u32 for_zero = m.here();
  m.e(movzw(S0, 0));
  m.jump(g.t_lookup);
  *zero = b((s64)for_zero);
  g.used = (m.here() + 63) & ~63u;
}

bool start() {  // with the lock held
  if (g.tried) return g.base != nullptr;
  g.tried = true;
  void* region = mmap(nullptr, kRegionSize, PROT_READ | PROT_WRITE | PROT_EXEC,
                      MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
  if (region == MAP_FAILED) return false;
  g.table = (u64*)calloc((size_t)1 << kTableBits, sizeof(u64));
  if (!g.table) return false;
  g.base = (u8*)region;
  Writing w;
  emit_common();
  sys_icache_invalidate(g.base, g.used);
  return true;
}

// ---- translating one block ---------------------------------------------------

// A block that branches back to its own start, translated a second time to
// keep its registers in the cache from one time round to the next: these
// are loaded before the loop's head, in these slots.
struct LoopPlan {
  std::vector<std::pair<u8, u8>> regs;  // (kind, number), slot by slot
  std::vector<bool> written;
  bool sat = false, rev = false;
};

class Translator : Emitter {
 public:
  Translator(const u8* mem, u32 pc) : mem_(mem), pc_(pc), start_(pc) {
    p = (u32*)(g.base + g.used);
    for (int n = 0; n < 32; n++) map_[n] = kMap[n];
  }

  // After a first run: whether the block is worth translating again as a
  // loop, and how.
  bool loop_plan(LoopPlan& plan) const {
    if (!self_loop_ || cache_off() || touched_.empty() || touched_.size() > (size_t)kCacheSize) return false;
    plan.regs = touched_;
    for (const auto& r : touched_) plan.written.push_back(written_.count(r.first << 8 | r.second) > 0);
    plan.sat = sat_used_;
    plan.rev = rev_used_;
    return true;
  }
  void use_plan(const LoopPlan& plan) { plan_ = &plan; }

  // After a first run: guest registers kept in the PPCState that the block
  // uses often, each paired with a register that has a host register and
  // that the block never uses. Translated again with these, the first
  // lives in the second's host register for the block (the second in the
  // PPCState), swapped back at every way out and around every call.
  void swap_plan(std::vector<std::pair<u8, u8>>& swaps) const {
    static const int kFree[] = {12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 0, 27, 28, 29, 30, 31};
    std::vector<int> want;
    for (int n = 0; n < 32; n++)
      if (kMap[n] < 0 && mem_uses_[n] >= 4) want.push_back(n);
    std::sort(want.begin(), want.end(), [&](int a, int b) { return mem_uses_[a] > mem_uses_[b]; });
    size_t i = 0;
    for (const int x : kFree) {
      if (i == want.size() || i == 4) break;
      if (mapped_used_ >> x & 1) continue;
      swaps.push_back({(u8)want[i++], (u8)x});
    }
  }
  void use_swaps(const std::vector<std::pair<u8, u8>>& swaps) {
    swaps_ = swaps;
    for (const auto& [m, x] : swaps) {
      map_[m] = kMap[x];
      map_[x] = -1;
    }
  }

  // Fills in `block`; returns false if the code doesn't fit.
  bool run(Block& block) {
    block.pc = pc_;
    // The countdown: leave if it has run out, then take the block's length
    // off it. A jump to a later guest address (Site::forward) comes in after
    // the check, as only a backward jump, a call or a jump through a register
    // can make a loop, and those check (a call returns where it came from, a
    // later address). Only a subtraction, then, at most blocks' starts:
    // every block start had a compare and branch for it, and translated
    // code starts a block about every 4 to 5 host cycles.
    const u32 out = here();
    imm(S0, pc_);
    jump(g.t_budget);
    block.code = here();
    e(tbnzx(BUDGET, 63, (s64)out - (s64)here()));
    u32* const count = p;
    e(0);
    block.swaps = swaps_;
    if (!swaps_.empty()) {
      emit_swap_in(true);
      swap_live_ = true;
    }
    if (plan_) loop_head();

    bool ended = false;
    u32 n = 0;
    while (!ended && n < kMaxBlock) {
      block.at.push_back(here());
      pinned_ = 0;
      left_ = kMaxBlock - 1 - n;
      const u32 insn = guest32(mem_, pc_);
      // The host's flags outlive an instruction that leaves them alone, for
      // a branch further on (cr_skip).
      const bool flags_live = flags_at_ && flags_at_ == p;
      if (!lr_safe(insn)) lr_known_ = false;
      ended = one(insn);
      if (!ctr_safe(insn)) ctr_reg_ = lr_reg_ = -1;
      if (flags_live && !ended && flag_safe(insn)) flags_at_ = p;
      if (cr_skip_field_ >= 0 && pc_ >= cr_skip_pc_) {
        std::fprintf(stderr, "cocaine: internal error: the translator left cr%d unmade before 0x%08x\n",
                     cr_skip_field_, pc_);
        std::abort();
      }
      pc_ += 4;
      n++;
    }
    if (!ended) site(pc_);
    *count = subx_i(BUDGET, BUDGET, n);
    for (u32* again : backs_) *again = subsx_i(BUDGET, BUDGET, n);
    block.count = n;
    block.notes = std::move(notes_);
    block.flag_notes = std::move(flag_notes_);
    block.pages = std::move(pages_);

    for (const Cold& c : fixes_) {
      if (c.fix.at) bind(c.fix);
      switch (c.kind) {
        case kColdSite:
          g.sites[c.b].stub = here();
          imm(S0, c.a);
          imm(S1, c.b);
          jump(g.t_link);
          break;
        case kColdStop:
          jump(g.t_stop);
          break;
        case kColdCondSite: {  // a branch taken (taken_branch): its jump, until it reaches the target itself
          const u32 index = (u32)g.sites.size();
          Site site{here(), 0, c.a, false, c.a > c.b};
          site.cond = (u32)((u8*)c.fix.at - g.base);
          g.sites.push_back(site);
          e(b(4));  // to the stub just after, until linked
          g.sites[index].stub = here();
          imm(S0, c.a);
          imm(S1, index);
          jump(g.t_link);
          break;
        }
        case kColdCont:  // where the nop after a call jumps once the block is dropped
          block.conts.push_back({conts_[c.b], here()});
          imm(S0, c.a);
          jump(g.t_lookup);
          break;
        case kColdMiss:
          e(movw(S0, (int)c.a));
          jump(g.t_lookup);
          break;
        case kColdStep:  // this one instruction by the interpreter, then back
          for (int i = 0; i < kCacheSize; i++) {  // what only the cache had at the branch, stored
            if (c.dirty[i].first == kFpr) e(strd_at(kCacheBase + i, ST, fpr_at(c.dirty[i].second)));
            if (c.dirty[i].first == kVr) e(strq_at(kCacheBase + i, ST, vr_at(c.dirty[i].second)));
          }
          if (c.sat) fold_sat_now(kSat);
          if (c.swapped) emit_swap_out();
          imm(S1, c.a);
          call(g.t_step);
          for (int i = 0; i < kCacheSize; i++) {  // the cache as it was there, from the PPCState
            if (c.cached[i].first == kFpr) e(ldrd_at(kCacheBase + i, ST, fpr_at(c.cached[i].second)));
            if (c.cached[i].first == kVr) e(ldrq_at(kCacheBase + i, ST, vr_at(c.cached[i].second)));
          }
          if (c.sat_back) e(eorv(kSat, kSat, kSat));  // folded already; the call changed v5
          if (c.rev_back) {
            address(S1, kDescending15);
            e(ldrq_at(kRev, S1, 0));
          }
          if (c.swapped) emit_swap_in(false);
          e(cbzw(S0, (s64)((u8*)c.back - (u8*)p)));
          if (c.swapped) emit_swap_out();
          jump(g.t_stop);
          break;
      }
    }
    block.code_end = here();
    return block.code_end + 4096 < kRegionSize;
  }

 private:
  struct Fix {
    u32* at;
    int bits;  // how wide the instruction's offset field is: 26, 19 or 14
  };
  enum { kColdSite, kColdStop, kColdMiss, kColdStep, kColdCont, kColdCondSite };
  struct Cold {
    int kind;
    Fix fix;
    u32 a, b;
    u32* back;
    std::array<std::pair<u8, u8>, kCacheSize> cached{};  // kColdStep: the cache to reload when coming back
    std::array<std::pair<u8, u8>, kCacheSize> dirty{};   // kColdStep: what to store first, as it was at the branch
    bool sat = false, sat_back = false;         // kColdStep: SAT pending at the branch, and coming back
    bool rev_back = false;                      // kColdStep: kRev to be reloaded coming back
    bool swapped = false;                       // kColdStep: registers swapped at the branch
  };

  const u8* mem_;
  u32 pc_;  // of the instruction being translated
  std::vector<Cold> fixes_;

  // A write-back cache of floating-point and vector registers in host
  // v7-v31 (kCacheBase: nothing else uses them), for one block. A register written
  // in the block is kept only here (dirty) until the block leaves (flush:
  // every way out of a block, and every call into cocaine, goes through
  // one), its slot is taken for another, or code that reads the PPCState
  // itself needs it (clean). Reading a register written or read earlier in
  // the block is a move or nothing, not a load. A fault finds the dirty
  // ones from the notes kept as the block is made (Block::notes).
  // Forgotten after a call into cocaine (which may change the PPCState and
  // does change those), and for a register written some other way. A
  // rare case's trip to the interpreter stores the dirty ones first and
  // reloads the cache on the way back (Cold::cached).
  //
  // VSCR's SAT bit is kept the same way: set lanes in v5 (kSat) mean it
  // is to be set, folded into the PPCState at a flush.
  enum : u8 { kNone, kFpr, kVr };
  struct Slot {
    u8 kind = kNone, n = 0;
    bool dirty = false;
  };
  static constexpr int kSat = 5, kRev = 6;
  bool rev_ = false;  // kRev holds kDescending15, for turning a vector round in one tbl
  std::array<Slot, kCacheSize> slots_{};
  int next_slot_ = 0;
  bool sat_ = false;  // kSat holds SAT still to be set
  std::vector<DirtyNote> notes_;
  static bool cache_off() {  // COCAINE_JIT_CACHE=0: always load and store, for telling whether the cache is at fault
    static const bool off = [] {
      const char* v = getenv("COCAINE_JIT_CACHE");
      return v && *v == '0';
    }();
    return off;
  }
  int cached(u8 kind, u32 n) const {
    if (cache_off()) return -1;
    for (int i = 0; i < kCacheSize; i++)
      if (slots_[i].kind == kind && slots_[i].n == n) return kCacheBase + i;
    return -1;
  }
  // Slots an instruction is using as its operands, which taking a slot for
  // another register must pass over. Cleared before each instruction.
  u32 pinned_ = 0;
  int cache(u8 kind, u32 n) {  // the host register for it, taken if need be
    if (const int h = cached(kind, n); h >= 0) return h;
    while (pinned_ >> next_slot_ & 1) next_slot_ = (next_slot_ + 1) % kCacheSize;
    const int i = next_slot_;
    next_slot_ = (next_slot_ + 1) % kCacheSize;
    if (slots_[i].dirty) {
      store_slot(i);
      slots_[i].dirty = false;
      note();
    }
    slots_[i] = {kind, (u8)n, false};
    if (std::find(touched_.begin(), touched_.end(), std::pair<u8, u8>{kind, (u8)n}) == touched_.end())
      touched_.push_back({kind, (u8)n});
    return kCacheBase + i;
  }
  void store_slot(int i) {
    const Slot& s = slots_[i];
    e(s.kind == kFpr ? strd_at(kCacheBase + i, ST, fpr_at(s.n)) : strq_at(kCacheBase + i, ST, vr_at(s.n)));
  }
  // The register in host register h now has a value the PPCState lacks.
  void dirty(int h) {
    Slot& s = slots_[h - kCacheBase];
    if (cache_off()) {
      store_slot(h - kCacheBase);
      return;
    }
    written_.insert((u32)s.kind << 8 | s.n);
    if (!s.dirty) {
      s.dirty = true;
      note();
    }
  }
  // The register stored if only the cache has it, before code that reads
  // or changes the PPCState's copy itself.
  void clean(u8 kind, u32 n) {
    if (const int h = cached(kind, n); h >= 0 && slots_[h - kCacheBase].dirty) {
      store_slot(h - kCacheBase);
      slots_[h - kCacheBase].dirty = false;
      note();
    }
  }
  // VSCR's SAT to be set where vector `v` has any bit set (v may be changed).
  void sat_if_any(int v) {
    sat_used_ = true;
    if (cache_off()) {
      fold_sat_now(v);
      return;
    }
    if (sat_) {
      e(orrv(kSat, kSat, v));
    } else {
      e(orrv(kSat, v, v));
      sat_ = true;
      note();
    }
  }
  void fold_sat_now(int v) {  // with S0, S1
    e(fmov_xd(S0, v));
    e(umov_xd1(S1, v));
    e(orrx(S0, S0, S1));
    e(cmnx_i(S0, 0));
    e(csetw(S1, NE));
    load_state(S0, OFF(vscr));
    e(orrw(S0, S0, S1));
    store_state(S0, OFF(vscr));
  }
  // SAT into the PPCState, before anything reads or writes VSCR there.
  void fold_sat() {
    if (!sat_) return;
    fold_sat_now(kSat);
    sat_ = false;
    note();
  }
  // Everything only the cache has, into the PPCState: before leaving the
  // block. The cache goes on as it was, for a path that doesn't leave.
  // Uses S0 and S1.
  void flush() {
    for (int i = 0; i < kCacheSize; i++)
      if (slots_[i].dirty) store_slot(i);
    if (sat_) fold_sat_now(kSat);
  }
  // The same, before a call into cocaine, after which the cache is empty.
  void settle() {
    flush();
    forget_all();
  }
  void forget(u8 kind, u32 n) {
    for (Slot& s : slots_)
      if (s.kind == kind && s.n == n) {
        if (s.dirty) abort();  // a translator bug: clean() it first
        s = {};
      }
  }
  void forget_all() {
    slots_ = {};
    sat_ = false;
    rev_ = false;
    note();
  }
  // Where the dirty registers are, from here on in the code.
  void note() {
    DirtyNote d{here(), {}, sat_};
    for (int i = 0; i < kCacheSize; i++)
      if (slots_[i].dirty) d.slot[i] = (u8)(slots_[i].kind << 5 | slots_[i].n);
    if (!notes_.empty() && notes_.back().offset == d.offset) notes_.pop_back();
    if (!notes_.empty() && notes_.back().same(d)) return;
    notes_.push_back(d);
  }

  // ---- loops ----
  const LoopPlan* plan_ = nullptr;
  u32 start_;              // the block's guest address
  bool self_loop_ = false;  // a branch back to it
  std::vector<std::pair<u8, u8>> touched_;  // registers the cache held, in order
  std::set<u32> written_;                   // kind << 8 | number
  bool sat_used_ = false, rev_used_ = false;
  u32* head_ = nullptr;           // where the loop goes round to
  std::array<Slot, kCacheSize> head_slots_{};
  bool head_sat_ = false, head_rev_ = false;
  std::vector<u32*> backs_;       // each back edge's countdown, filled in at the end
  // Before the head: the plan's registers loaded, the state every time round.
  void loop_head() {
    for (size_t i = 0; i < plan_->regs.size(); i++) {
      const auto [kind, n] = plan_->regs[i];
      e(kind == kFpr ? ldrd_at(kCacheBase + (int)i, ST, fpr_at(n)) : ldrq_at(kCacheBase + (int)i, ST, vr_at(n)));
      // Written in the loop: dirty from the start, as it may be any time round.
      slots_[i] = {kind, n, (bool)plan_->written[i]};
    }
    next_slot_ = (int)plan_->regs.size() % kCacheSize;
    if (plan_->sat) {
      e(eorv(kSat, kSat, kSat));
      sat_ = true;
    }
    if (plan_->rev) rev_mask();
    note();
    head_ = p;
    head_slots_ = slots_;
    head_sat_ = sat_;
    head_rev_ = rev_;
  }
  // A branch back to the start: the cache made as it is at the head, the
  // countdown taken from, and round again; or, with the countdown gone,
  // everything stored and out. The way on past the branch keeps the cache
  // as it was.
  void back_edge() {
    const auto slots = slots_;
    const bool sat = sat_, rev = rev_;
    const int next = next_slot_;
    bool same = true;
    for (int i = 0; i < kCacheSize; i++) {
      const Slot &h = head_slots_[i], &c = slots_[i];
      if (h.kind != kNone && (h.kind != c.kind || h.n != c.n)) same = false;
    }
    if (same) {
      // Only what the head doesn't count as dirty to store.
      for (int i = 0; i < kCacheSize; i++) {
        if (slots_[i].dirty && !(head_slots_[i].kind == slots_[i].kind && head_slots_[i].dirty)) store_slot(i);
      }
    } else {
      for (int i = 0; i < kCacheSize; i++)
        if (slots_[i].dirty) store_slot(i);
      for (int i = 0; i < kCacheSize; i++) {
        const Slot& h = head_slots_[i];
        if (h.kind == kFpr) e(ldrd_at(kCacheBase + i, ST, fpr_at(h.n)));
        if (h.kind == kVr) e(ldrq_at(kCacheBase + i, ST, vr_at(h.n)));
      }
    }
    if (sat_ && !head_sat_) fold_sat_now(kSat);
    if (head_sat_ && !sat_) e(eorv(kSat, kSat, kSat));
    if (head_rev_ && !rev_) {
      address(S1, kDescending15);
      e(ldrq_at(kRev, S1, 0));
    }
    slots_ = head_slots_;
    sat_ = head_sat_;
    rev_ = head_rev_;
    backs_.push_back(p);
    e(0);  // the countdown, as at the block's start
    e(bcond(PL, (s64)((u8*)head_ - (u8*)p)));
    flush();
    swap_out();
    imm(S0, start_);
    jump(g.t_budget);
    slots_ = slots;
    sat_ = sat;
    rev_ = rev;
    next_slot_ = next;
    note();
  }

  // A branch whose target comes later.
  Fix forward(u32 word, int bits) {
    Fix f = {p, bits};
    e(word);
    return f;
  }
  void bind(const Fix& f) {
    const u32 words = (u32)(p - f.at);
    if (f.bits == 26) {
      *f.at |= words & 0x03FFFFFF;
    } else if (f.bits == 19) {
      *f.at |= (words & 0x7FFFF) << 5;
    } else {
      *f.at |= (words & 0x3FFF) << 5;
    }
  }

  // ---- guest registers ----
  // R: a host register holding guest register n, to read (never to change):
  // its own if it has one, else `scratch`, loaded. D: where to put a new
  // value for n; W then makes it n's (a store, or nothing at all).
  int R(int n, int scratch) {
    if (map_[n] >= 0) {
      mapped_used_ |= 1u << n;
      return map_[n];
    }
    mem_uses_[n]++;
    e(ldrw_at(scratch, ST, gpr_at((u32)n)));
    return scratch;
  }
  int D(int n, int scratch) {
    if (map_[n] < 0) return scratch;
    mapped_used_ |= 1u << n;
    return map_[n];
  }
  void W(int n, int from) {
    if (n == ctr_reg_) ctr_reg_ = -1;
    if (n == lr_reg_) lr_reg_ = -1;
    if (map_[n] < 0) {
      mem_uses_[n]++;
      e(strw_at(from, ST, gpr_at((u32)n)));
    } else {
      mapped_used_ |= 1u << n;
      if (map_[n] != from) e(movw(map_[n], from));
    }
  }
  // Where each guest register is for this block (kMap, with the swaps).
  int map_[32];
  u32 mem_uses_[32] = {};  // loads and stores of each kept in the PPCState
  u32 mapped_used_ = 0;    // those with host registers the block uses
  std::vector<std::pair<u8, u8>> swaps_;
  bool swap_live_ = false;  // the swaps are in effect here
  void emit_swap_out() {    // to kMap's way, for leaving or a call
    for (const auto& [m, x] : swaps_) {
      e(strw_at(kMap[x], ST, gpr_at(m)));
      e(ldrw_at(kMap[x], ST, gpr_at(x)));
    }
  }
  void emit_swap_in(bool keep_x) {  // and back; keep_x: x's value is only in its host register
    for (const auto& [m, x] : swaps_) {
      if (keep_x) e(strw_at(kMap[x], ST, gpr_at(x)));
      e(ldrw_at(kMap[x], ST, gpr_at(m)));
    }
  }
  void swap_out() {
    if (swap_live_) emit_swap_out();
  }
  void swap_back() {
    if (swap_live_) emit_swap_in(false);
  }
  void load_state(int into, u32 offset) { e(ldrw_at(into, ST, offset)); }
  void store_state(int from, u32 offset) { e(strw_at(from, ST, offset)); }

  // ---- arithmetic with constants (S1 is used for ones that don't fit) ----
  void add_imm(int rd, int rn, s32 v) {
    const u32 u = (u32)v, neg = (u32)-v;
    if (v == 0) {
      if (rd != rn) e(movw(rd, rn));
    } else if (u < 4096) {
      e(addw_i(rd, rn, u));
    } else if (neg < 4096) {
      e(subw_i(rd, rn, neg));
    } else if ((u & 0xFFF) == 0 && (u >> 12) < 4096) {
      e(addw_i(rd, rn, u >> 12, true));
    } else if ((neg & 0xFFF) == 0 && (neg >> 12) < 4096) {
      e(subw_i(rd, rn, neg >> 12, true));
    } else {
      imm(S1, u);
      e(addw(rd, rn, S1));
    }
  }
  void and_imm(int rd, int rn, u32 v) {
    if (v == 0) {
      e(movzw(rd, 0));
    } else if (v == 0xFFFFFFFFu) {
      if (rd != rn) e(movw(rd, rn));
    } else if (const Mask m = mask32(v); m.ok) {
      e(andw_i(rd, rn, m));
    } else {
      imm(S1, v);
      e(andw(rd, rn, S1));
    }
  }
  void or_imm(int rd, int rn, u32 v) {
    if (v == 0) {
      if (rd != rn) e(movw(rd, rn));
    } else if (const Mask m = mask32(v); m.ok) {
      e(orrw_i(rd, rn, m));
    } else {
      imm(S1, v);
      e(orrw(rd, rn, S1));
    }
  }
  void xor_imm(int rd, int rn, u32 v) {
    if (v == 0) {
      if (rd != rn) e(movw(rd, rn));
    } else if (const Mask m = mask32(v); m.ok) {
      e(eorw_i(rd, rn, m));
    } else {
      imm(S1, v);
      e(eorw(rd, rn, S1));
    }
  }
  void cmp_imm(int rn, u32 v) {
    if (v < 4096) {
      e(cmpw_i(rn, v));
    } else if ((v & 0xFFF) == 0 && (v >> 12) < 4096) {
      e(subsw_i(ZR, rn, v >> 12, true));
    } else if (-v < 4096) {
      e(addsw_i(ZR, rn, -v));  // cmn: a small negative constant, every flag as the compare's
    } else {
      imm(S1, v);
      e(cmpw(rn, S1));
    }
  }

  // ---- the condition register and the carry ----

  // After a host compare: sets one field of CR to less/greater/equal, with
  // the summary-overflow bit copied in from XER.
  //
  // `may_skip`: the caller emits nothing after this, so a branch next can
  // read the host's flags; then the field isn't made at all if that branch
  // is the only one to read it (cr_skip).
  void crf(u32 field, bool is_signed, bool may_skip = false) {
    if (u32 branch; may_skip && cr_skip(field, branch)) {
      flags_at_ = p;
      flags_field_ = field;
      flags_signed_ = is_signed;
      cr_skip_field_ = (int)field;
      cr_skip_pc_ = branch;
      flag_notes_.push_back({here(), 0, (u8)field, is_signed});
      return;
    }
    e(movzw(S0, 4));
    e(movzw(S1, 8));
    e(cselw(S0, S1, S0, is_signed ? LT : LO));
    e(movzw(S1, 2));
    e(cselw(S0, S1, S0, EQ));
    if (g.so_mode.load(std::memory_order_relaxed)) {
      load_state(S1, OFF(xer));
      e(orrw_lsr(S0, S0, S1, 31));
    }
    e(bfiw(CRREG, S0, 28 - 4 * field, 4));
    // The host's flags still hold the compare: a branch on this field
    // straight after it can use them.
    flags_at_ = p;
    flags_field_ = field;
    flags_signed_ = is_signed;
  }
  u32* flags_at_ = nullptr;
  u32 flags_field_ = 0;
  bool flags_signed_ = false;
  int cr_skip_field_ = -1;  // a field left unmade, for the branch at cr_skip_pc_
  u32 cr_skip_pc_ = 0;
  std::vector<FlagNote> flag_notes_;
  u32 left_ = 0;            // instructions this block may still take after this one
  void record(int reg, bool may_skip = true) {  // the "dot" forms: CR0 from the result
    e(cmpw_i(reg, 0));
    crf(0, true, may_skip);
  }

  // A compare whose CR field only the branch straight after it reads. Most
  // compares are that: the branch takes the answer from the host's flags,
  // and the six instructions making the field were for nobody. The field is
  // dead if, on both ways out of the branch, it is set again before anything
  // reads it; or a call or return comes first and the field is one the
  // calling convention doesn't keep (cr0, cr5-cr7). A conditional return
  // reads the host's flags the same way. The look goes only where may_look allows.
  // COCAINE_JIT_CR=0 turns it off.
  static bool cr_skip_on() {
    static const bool on = [] {
      const char* v = getenv("COCAINE_JIT_CR");
      return !(v && *v == '0');
    }();
    return on;
  }
  // The branch may come a few instructions on, past ones whose translation
  // leaves the host's flags and CR alone (flag_safe); `branch` is its address.
  bool cr_skip(u32 field, u32& branch) {
    if (!cr_skip_on() || left_ == 0 || g.so_mode.load(std::memory_order_relaxed)) return false;
    u32 at = pc_ + 4, next = 0;
    for (u32 k = 0;; k++, at += 4) {
      if (k >= left_ || k > kFlagReach || (at & ~0xFFFu) != (pc_ & ~0xFFFu)) return false;
      next = guest32(mem_, at);
      if (!flag_safe(next)) break;
    }
    branch = at;
    const bool ret = next >> 26 == 19 && ((next >> 1) & 0x3FF) == 16;  // bclr
    if ((next >> 26 != 16 && !ret) || (next & 1)) return false;  // a bc or bclr, without a link
    const u32 bo = (next >> 21) & 31, bi = (next >> 16) & 31;
    if ((bo & 16) || bi >> 2 != field || (bi & 3) == 3) return false;  // one that fuses (conditions())
    if (ret) return cr_volatile(field) && cr_dead(at + 4, field, 1);
    const u32 bd = (u32)(s32)(s16)(next & 0xFFFC);
    const u32 target = (next & 2) ? bd : at + bd;
    return cr_dead(at + 4, field, 1) && cr_dead(target, field, 1);
  }
  // (cr1 too, but compilers set a bit of it for a callee taking a variable
  // number of arguments, which may read it.)
  static bool cr_volatile(u32 field) { return field == 0 || field >= 5; }
  // LR as `bcl 20,31,$+4` left it, for the `mflr` after (lr_known_), until
  // an instruction that isn't known to leave LR alone.
  bool lr_known_ = false;
  u32 lr_value_ = 0;
  static bool lr_safe(u32 insn) {
    const u32 op = insn >> 26, xo = (insn >> 1) & 0x3FF;
    if (op == 31 && xo == 467) return false;  // mtspr, mtlr among them
    if (op == 10 || op == 11 || (op == 31 && (xo == 0 || xo == 32))) return true;  // compares
    return op != 16 && op != 18 && flag_safe(insn & ~1u);
  }
  // Whether the look ahead (cr_dead, ca_dead) may read the guest's code at
  // `at`: in the block's own page, or in another the host can read, which
  // the block then depends on as on its own (Block::pages), since a change
  // there could make what was seen wrong.
  std::vector<std::pair<u32, bool>> readable_;  // pages asked about, and the answer
  std::vector<u32> pages_;                      // pages looked in besides the block's own
  bool may_look(u32 at) {
    const u32 page = at & ~0xFFFu;
    if (page == (pc_ & ~0xFFFu)) return true;
    for (const auto& [pg, ok] : readable_)
      if (pg == page) return ok;
    mach_vm_address_t addr = (mach_vm_address_t)(uintptr_t)(mem_ + page);
    mach_vm_size_t size = 0;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object = MACH_PORT_NULL;
    const bool ok = mach_vm_region(mach_task_self(), &addr, &size, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info,
                                   &count, &object) == KERN_SUCCESS &&
                    addr <= (mach_vm_address_t)(uintptr_t)(mem_ + page) && (info.protection & VM_PROT_READ);
    readable_.push_back({page, ok});
    if (ok) pages_.push_back(page >> 12);
    return ok;
  }
  // A guest register (with a host register) that holds what `mtctr` just
  // put in CTR, for a `bctr`/`bctrl` after it to use rather than load what
  // was just stored. Forgotten when the register is written (W) and after
  // any instruction not known to leave CTR and the registers alone.
  int ctr_reg_ = -1;
  int lr_reg_ = -1;  // the same for `mtlr` and a `blr`
  int load_ctr(int scratch) {
    if (ctr_reg_ >= 0 && map_[ctr_reg_] >= 0) return map_[ctr_reg_];
    load_state(scratch, OFF(ctr));
    return scratch;
  }
  static bool ctr_safe(u32 insn) {
    const u32 op = insn >> 26, xo = (insn >> 1) & 0x3FF;
    if (op == 10 || op == 11 || (op == 31 && (xo == 0 || xo == 32))) return true;  // compares
    return op != 16 && op != 18 && flag_safe(insn & ~1u);
  }
  // How many instructions may come between a compare and its branch.
  static constexpr u32 kFlagReach = 8;
  // Whether this instruction's translation sets no host flags, neither
  // reads nor changes CR, calls nothing and doesn't end the block: the
  // usual loads, stores, moves and arithmetic without a record bit. A
  // compare's flags last past these to a branch that reads them.
  static bool flag_safe(u32 insn) {
    const u32 op = insn >> 26, xo = (insn >> 1) & 0x3FF;
    const bool rc = insn & 1;
    if (insn == 0x429F0005u) return true;  // bcl 20,31,$+4: LR set, and on (one())
    switch (op) {
      case 7: case 14: case 15:                      // mulli, addi, addis
      case 24: case 25: case 26: case 27:            // ori, oris, xori, xoris
      case 32: case 33: case 34: case 35: case 36: case 37: case 38: case 39:
      case 40: case 41: case 42: case 43: case 44: case 45: case 46: case 47:
      case 50: case 51: case 54: case 55:            // lfd, lfdu, stfd, stfdu
        return true;
      case 20: case 21: case 23:                     // rlwimi, rlwinm, rlwnm
        return !rc;
      case 31: {
        if (rc) return false;
        const u32 spr = ((insn >> 16) & 0x1F) | ((insn >> 6) & 0x3E0);
        switch (xo) {
          case 266: case 40: case 104: case 235: case 75: case 11:  // add, subf, neg, mullw, mulhw, mulhwu
          case 28: case 60: case 444: case 412: case 316: case 476: case 124: case 284:  // the logic
          case 954: case 922: case 26:                                // extsb, extsh, cntlzw
          case 23: case 55: case 87: case 119: case 279: case 311: case 343: case 375:
          case 534: case 790: case 151: case 183: case 215: case 247: case 407: case 439:
          case 662: case 918:  // indexed loads and stores
          case 599: case 727:  // lfdx, stfdx
            return true;
          case 339:  // mfspr
            return spr == 1 || spr == 8 || spr == 9 || spr == 256 || spr == 259;
          case 467:  // mtspr
            return spr == 8 || spr == 9 || spr == 256;
          default:
            return false;
        }
      }
      default:
        return false;
    }
  }
  // Whether CR field `field`, as it stands before `at`, is set again before
  // anything reads it. Anything not known to leave CR alone counts as a read.
  bool cr_dead(u32 at, u32 field, int depth) {
    for (int k = 0; k < 16; k++) {
      if (!may_look(at)) return false;
      const u32 insn = guest32(mem_, at);
      const u32 op = insn >> 26, xo = (insn >> 1) & 0x3FF, crfd = (insn >> 23) & 7;
      const bool rc = insn & 1;
      switch (op) {
        case 16: {  // bc
          if (insn == 0x429F0005u) break;  // bcl 20,31,$+4: LR only
          const u32 bo = (insn >> 21) & 31, bi = (insn >> 16) & 31;
          if (!(bo & 16) && bi >> 2 == field) return false;
          if (rc) return false;
          const u32 bd = (u32)(s32)(s16)(insn & 0xFFFC);
          const u32 target = (insn & 2) ? bd : at + bd;
          if ((bo & 0x14) == 0x14) {  // always
            at = target;
            continue;
          }
          if (depth >= 3 || !cr_dead(target, field, depth + 1)) return false;
          break;
        }
        case 18: {  // b, bl
          if (rc) return cr_volatile(field);
          const u32 li = (u32)(((s32)(insn << 6)) >> 6) & ~3u;
          at = (insn & 2) ? li : at + li;
          continue;
        }
        case 19:
          if (xo == 16 || xo == 528) {  // bclr, bcctr
            const u32 bo = (insn >> 21) & 31, bi = (insn >> 16) & 31;
            if (!(bo & 16) && bi >> 2 == field) return false;
            // A return, or a call through a register: the convention's.
            if (rc || xo == 16) {
              if (!cr_volatile(field)) return false;
              if ((bo & 0x14) == 0x14 || rc) return true;
              break;  // a conditional return: on along the other way
            }
            return false;  // a jump through ctr
          }
          if (xo == 0) {  // mcrf
            if (((insn >> 18) & 7) == field) return false;
            if (crfd == field) return true;
            break;
          }
          if (xo == 150) break;  // isync
          return false;          // the CR logical operations, rfi and the rest
        case 10: case 11:  // cmpli, cmpi
          if (crfd == field) return true;
          break;
        case 13: case 28: case 29:  // addic., andi., andis.
          if (field == 0) return true;
          break;
        case 20: case 21: case 23:  // rlwimi, rlwinm, rlwnm
          if (rc && field == 0) return true;
          break;
        case 31:
          if (xo == 0 || xo == 32 || xo == 512) {  // cmp, cmpl, mcrxr
            if (crfd == field) return true;
            break;
          }
          if (xo == 19 || (xo & 31) == 15) return false;  // mfcr, mfocrf, isel
          if (xo == 144) {  // mtcrf
            if ((insn >> 12) & (0x80 >> field)) return true;
            break;
          }
          if (rc && field == 0) return true;  // the dot forms, stwcx.
          break;
        case 59: case 63:
          if (op == 63 && (xo == 0 || xo == 32 || xo == 64)) {  // fcmpu, fcmpo, mcrfs
            if (crfd == field) return true;
            break;
          }
          if (rc && field == 1) return true;
          break;
        case 4:  // AltiVec: its compares' dot forms set cr6
          if (field == 6) return false;
          break;
        case 2: case 3: case 7: case 8: case 12: case 14: case 15:
        case 24: case 25: case 26: case 27:
        case 32: case 33: case 34: case 35: case 36: case 37: case 38: case 39: case 40: case 41: case 42:
        case 43: case 44: case 45: case 46: case 47: case 48: case 49: case 50: case 51: case 52: case 53:
        case 54: case 55:
          break;  // arithmetic with constants, loads and stores
        default:
          return false;
      }
      at += 4;
    }
    return false;
  }
  // Whether XER's carry, as it stands before `at`, is set again before
  // anything reads it: then an instruction's carry needn't be made at all
  // (srawi and the subtractions that find a pointer difference, mostly).
  // XER is the calling convention's to lose, so a call or a return ends the
  // look too. Anything not known to leave the carry alone counts as a read.
  // COCAINE_JIT_CARRY=0 turns it off.
  static bool ca_skip_on() {
    static const bool on = [] {
      const char* v = getenv("COCAINE_JIT_CARRY");
      return !(v && *v == '0');
    }();
    return on;
  }
  bool ca_dead(u32 at, int depth = 0) {
    if (!ca_skip_on()) return false;
    for (int k = 0; k < 24; k++) {
      if (!may_look(at)) return false;
      const u32 insn = guest32(mem_, at);
      const u32 op = insn >> 26, xo = (insn >> 1) & 0x3FF;
      switch (op) {
        case 8: case 12: case 13:  // subfic, addic, addic.
          return true;
        case 16: {  // bc
          if (insn == 0x429F0005u) break;  // bcl 20,31,$+4: LR only
          if (insn & 1) return false;
          const u32 bo = (insn >> 21) & 31;
          const u32 bd = (u32)(s32)(s16)(insn & 0xFFFC);
          const u32 target = (insn & 2) ? bd : at + bd;
          if ((bo & 0x14) == 0x14) {
            at = target;
            continue;
          }
          if (depth >= 3 || !ca_dead(target, depth + 1)) return false;
          break;
        }
        case 18: {  // b, bl
          const u32 li = (u32)(((s32)(insn << 6)) >> 6) & ~3u;
          const u32 target = (insn & 2) ? li : at + li;
          if ((insn & 1) && target != at + 4) return true;  // a call
          at = target;
          continue;
        }
        case 19:
          if (xo == 16) {  // bclr: a return (or, with a link, a call)
            if ((((insn >> 21) & 0x14) == 0x14) || (insn & 1)) return true;
            break;  // conditional: on along the other way
          }
          if (xo == 528) {  // bcctr: a call through a register, else a jump
            if (insn & 1) return true;
            return false;
          }
          if (xo == 0 || xo == 150 || xo == 33 || xo == 129 || xo == 193 || xo == 225 || xo == 257 ||
              xo == 289 || xo == 417 || xo == 449)
            break;  // mcrf, isync, the CR logic
          return false;
        case 31:
          switch (xo) {
            case 10: case 8: case 522: case 520:  // addc, subfc (and with overflow)
            case 824: case 792:                   // srawi, sraw
              return true;
            case 467:  // mtspr: mtxer sets it
              if ((((insn >> 16) & 0x1F) | ((insn >> 6) & 0x3E0)) == 1) return true;
              break;
            case 0: case 32: case 24: case 536: case 491: case 459: case 19: case 144:
              break;  // compares, shifts, divides, mfcr, mtcrf
            default:
              if (!flag_safe(insn & ~1u)) return false;
              if (xo == 339 && (((insn >> 16) & 0x1F) | ((insn >> 6) & 0x3E0)) == 1) return false;  // mfxer
          }
          break;
        case 10: case 11: case 28: case 29:  // compares, andi., andis.
        case 48: case 49: case 52: case 53:  // lfs, lfsu, stfs, stfsu
        case 59: case 63:                    // floating point
          break;
        default:
          if (!flag_safe(insn & ~1u)) return false;
          break;
      }
      at += 4;
    }
    return false;
  }
  void carry_out() {  // XER's carry from the host's carry flag
    if (ca_dead(pc_ + 4)) return;
    e(csetw(S0, HS));
    load_state(S1, OFF(xer));
    e(bfiw(S1, S0, 29, 1));
    store_state(S1, OFF(xer));
  }
  void carry_in() {  // and the other way
    load_state(S0, OFF(xer));
    e(ubfxw(S0, S0, 29, 1));
    e(cmpw_i(S0, 1));
  }

  // ---- guest memory: `addr` holds a guest address ----
  void load32(int rd, int addr) {
    e(ldrw_idx(rd, MEM, addr));
    e(revw(rd, rd));
  }
  void load16(int rd, int addr) {
    e(ldrh_idx(rd, MEM, addr));
    e(rev16w(rd, rd));
  }
  void load8(int rd, int addr) { e(ldrb_idx(rd, MEM, addr)); }
  void store32(int value, int addr) {
    e(revw(S1, value));
    e(strw_idx(S1, MEM, addr));
  }
  void store16(int value, int addr) {
    e(rev16w(S1, value));
    e(strh_idx(S1, MEM, addr));
  }
  void store8(int value, int addr) { e(strb_idx(value, MEM, addr)); }

  // ---- leaving the block ----
  void site(u32 target) {
    if (target == start_) self_loop_ = true;
    if (plan_ && target == start_) {
      back_edge();
      return;
    }
    flush();
    swap_out();
    const u32 index = (u32)g.sites.size();
    g.sites.push_back({here(), 0, target, false, target > pc_});
    fixes_.push_back({kColdSite, forward(b(0), 26), target, index, nullptr});
  }
  // COCAINE_JIT_RETURNS=0: calls and returns through the table only.
  static bool returns_on() {
    static const bool on = [] {
      const char* v = getenv("COCAINE_JIT_RETURNS");
      return !(v && *v == '0');
    }();
    return on;
  }
  // A guest `bl`: the return address and the host code for it pushed for
  // a `blr` to find (returns()), then a host `bl` to the target, so the
  // host's return predictor knows where its `ret` goes; the code just
  // after it goes to the return address.
  bool call_site(u32 target) {  // whether the block ends
    // Emptied, not just stored: the code after the bl runs after the
    // callee, when the cache registers hold its values.
    settle();
    swap_out();
    swap_live_ = false;  // around the call, kMap's way
    load_state(S0, OFF(jit_return_top));
    e(addw_i(S0, S0, 1));
    e(andw_i(S0, S0, mask32(63)));
    store_state(S0, OFF(jit_return_top));
    e(addx_lsl(S0, ST, S0, 4));
    e(strw_at(T0, S0, OFF(jit_returns) + 8));  // T0: the return address, already (case 18)
    e(adr(S1, 12));  // the word after the bl
    e(strx_at(S1, S0, OFF(jit_returns)));
    const u32 index = (u32)g.sites.size();
    g.sites.push_back({here(), 0, target, true});
    fixes_.push_back({kColdSite, forward(bl(0), 26), target, index, nullptr});
    if (!conts_on()) {
      site(pc_ + 4);
      return true;
    }
    go_on();
    return false;
  }
  // The block goes on after a call, where the callee's `ret` lands: without
  // a jump to another block there, which (a taken branch straight after the
  // return) cost more than the rest of the call. The block is counted on
  // entry, the rest of it too. The first word is a nop, made a jump to the
  // table when the block is dropped (ppc_jit_invalidate), as the return ring
  // may still name this code.
  void go_on() {
    conts_.push_back(here());
    e(0xD503201Fu);  // nop
    fixes_.push_back({kColdCont, Fix{nullptr, 0}, pc_ + 4, (u32)conts_.size() - 1, nullptr});
    if (!swaps_.empty()) {
      emit_swap_in(true);  // the callee may have changed x, in its host register
      swap_live_ = true;
    }
  }
  // A `bctrl` to `reg` (a scratch register; `ret` holds the return address):
  // a host `blr` to its block, found in the table, with the return pushed on
  // the ring as a `bl` does, so the callee's `blr` is a host `ret` too.
  // Calls through pointers are most of an object system's calls.
  bool call_indirect(int reg, int ret) {
    settle();
    swap_out();
    swap_live_ = false;
    load_state(S0, OFF(jit_return_top));
    e(addw_i(S0, S0, 1));
    e(andw_i(S0, S0, mask32(63)));
    store_state(S0, OFF(jit_return_top));
    e(addx_lsl(S0, ST, S0, 4));
    e(strw_at(ret, S0, OFF(jit_returns) + 8));
    u32* const after = p;
    e(0);  // adr: the word after the blr
    e(strx_at(S1, S0, OFF(jit_returns)));
    e(ubfxw(S1, reg, 2, kTableBits));
    e(ldrx_at(S0, ST, OFF(jit_table)));
    e(ldrx_scaled(S1, S0, S1));
    e(lsrx_i(S0, S1, 32));
    e(cmpw(S0, reg));
    fixes_.push_back({kColdMiss, forward(bcond(NE, 0), 19), (u32)reg, 0, nullptr});
    e(adrp(S0, (s64)((u64)g.base >> 12) - (s64)((u64)p >> 12)));
    e(addx_uxtw(S0, S0, S1));
    e(blr(S0));
    *after = adr(S1, (s64)((u8*)p - (u8*)after));
    go_on();
    return false;
  }
  // COCAINE_JIT_CONTINUE=0: a block ends at a call, and the code after it is another block.
  static bool conts_on() {
    static const bool on = [] {
      const char* v = getenv("COCAINE_JIT_CONTINUE");
      return !(v && *v == '0');
    }();
    return on;
  }
  std::vector<u32> conts_;  // each nop after a call that the block goes on from
  // A `blr` to `reg`: to the host code its `bl` pushed, if the address is
  // that one; else by way of the table.
  void returns(int reg) {
    flush();
    swap_out();
    load_state(S0, OFF(jit_return_top));
    e(addx_lsl(S1, ST, S0, 4));
    e(ldrw_at(T3, S1, OFF(jit_returns) + 8));
    e(cmpw(T3, reg));
    const Fix miss = forward(bcond(NE, 0), 19);
    e(subw_i(S0, S0, 1));
    e(andw_i(S0, S0, mask32(63)));
    store_state(S0, OFF(jit_return_top));
    e(ldrx_at(S1, S1, OFF(jit_returns)));
    e(ret_to(S1));
    bind(miss);
    indirect(reg, true);
  }
  void leave(u32 next, u32 word, u32 how) {
    flush();
    swap_out();
    imm(S0, next);
    imm(S1, word);
    jump(how);
  }
  // To the guest address in `reg` (a scratch register), by way of the table.
  void indirect(int reg, bool flushed = false) {
    if (!flushed) {
      flush();
      swap_out();
    }
    e(ubfxw(S1, reg, 2, kTableBits));
    e(ldrx_at(S0, ST, OFF(jit_table)));
    e(ldrx_scaled(S1, S0, S1));
    e(lsrx_i(S0, S1, 32));
    e(cmpw(S0, reg));
    fixes_.push_back({kColdMiss, forward(bcond(NE, 0), 19), (u32)reg, 0, nullptr});
    e(adrp(S0, (s64)((u64)g.base >> 12) - (s64)((u64)p >> 12)));
    e(addx_uxtw(S0, S0, S1));
    e(br(S0));
  }
  // This instruction by the interpreter. `ends`: it may go anywhere after.
  void fallback(bool ends) {
    settle();
    swap_out();
    imm(S1, pc_);
    call(g.t_step);
    forget_all();
    fixes_.push_back({kColdStop, forward(cbnzw(S0, 0), 19), 0, 0, nullptr});
    if (ends) {
      jump(g.t_lookup_kept);
    } else {
      swap_back();
    }
  }
  // The same, but from a place only reached in a rare case; `fix` is the
  // branch there. Nothing of the guest's may have been changed yet.
  void rarely(const Fix& fix) {
    Cold c{kColdStep, fix, pc_, 0, nullptr};
    for (int i = 0; i < kCacheSize; i++)
      if (slots_[i].dirty) c.dirty[i] = {slots_[i].kind, slots_[i].n};
    c.sat = sat_;
    c.swapped = swap_live_;
    fixes_.push_back(c);
  }
  void rejoin() {  // marks where the rare cases of this instruction come back to
    flags_at_ = nullptr;  // they come back with other flags
    for (Cold& c : fixes_) {
      if (c.kind == kColdStep && !c.back) {
        c.back = p;
        for (int i = 0; i < kCacheSize; i++) c.cached[i] = {slots_[i].kind, slots_[i].n};
        c.sat_back = sat_;
        c.rev_back = rev_;
      }
    }
  }
  void vector(u32 insn, u32 how) {
    settle();
    swap_out();
    imm(S1, insn);
    imm(S0, pc_);
    call(how);
    forget_all();
    fixes_.push_back({kColdStop, forward(cbnzw(S0, 0), 19), 0, 0, nullptr});
    swap_back();
  }

  // ---- AltiVec, done with the host's own vector instructions ----
  // A register is kept byte-reversed in the PPCState, so loaded whole into
  // a NEON register its elements sit in reverse order, each in host byte
  // order: anything done to every element alike is the same instruction,
  // and only what cares where an element sits (permutes, splats, merges,
  // loads and stores) needs its numbering turned round. Registers stay in
  // the PPCState; v0-v4 are scratch. Returns false for what's left to the
  // helper (and so the interpreter), which must then be called.
  static u32 vr_at(u32 n) { return OFF(vr) + 16 * n; }
  void vload(int v, u32 n) {
    if (const int h = cached(kVr, n); h >= 0) {
      e(orrv(v, h, h));
      return;
    }
    e(ldrq_at(v, ST, vr_at(n)));
    e(orrv(cache(kVr, n), v, v));
  }
  void vstore(u32 n, int v) {
    const int h = cache(kVr, n);
    e(orrv(h, v, v));
    dirty(h);
  }
  // Operands used where they are, in the cache, with no copy: a source's
  // host register, loaded straight into its slot if it isn't there, and
  // the slot a result is made in, then stored with vput.
  int vsrc(u32 n) {
    int h = cached(kVr, n);
    if (h < 0) {
      h = cache(kVr, n);
      e(ldrq_at(h, ST, vr_at(n)));
    }
    pinned_ |= 1u << (h - kCacheBase);
    return h;
  }
  int vdst(u32 n) {  // after the sources' vsrc: a source that is n must be loaded first
    const int h = cache(kVr, n);
    pinned_ |= 1u << (h - kCacheBase);
    return h;
  }
  void vput(u32, int h) { dirty(h); }
  int rev_mask() {  // uses S1 the first time in a block
    rev_used_ = true;
    if (!rev_) {
      address(S1, kDescending15);
      e(ldrq_at(kRev, S1, 0));
      rev_ = true;
    }
    return kRev;
  }
  // An ARM vector instruction built on v0 (result), v0/v1 (sources), turned
  // onto other registers: Rd, Rn and, with m, Rm.
  static u32 on(u32 word, int d, int a, int b, bool m) {
    auto pick = [&](u32 field) { return (u32)(field == 0 ? a : b); };
    u32 out = (word & ~0x3FFu) | (u32)d | pick((word >> 5) & 31) << 5;
    if (m) out = (out & ~(31u << 16)) | pick((word >> 16) & 31) << 16;
    return out;
  }
  // Vector floating point always rounds to nearest, whatever the FPSCR
  // says, and translated code runs in the FPSCR's mode: in the rare case
  // it isn't nearest, the interpreter does the instruction instead. Before
  // anything is changed, so rejoin() must end the instruction.
  void nearest_only() {
    load_state(S0, OFF(fpscr));
    e(andw_i(S0, S0, mask32(3)));
    rarely(forward(cbnzw(S0, 0), 19));
  }
  void splat(u32 size, int v, u32 value) {
    imm(S0, value);
    e(dup_w(size, v, S0));
  }

  // To the interpreter when vector `v` has any bit set; before anything is
  // changed, so rejoin() must end the instruction.
  void any_lane_rarely(int v) {
    e(fmov_xd(S0, v));
    e(umov_xd1(S1, v));
    e(orrx(S0, S0, S1));
    rarely(forward(cbnzx(S0, 0), 19));
  }
  // P(x) from a table of splatted coefficients, f^0 first, by Horner's rule
  // with fused multiply-adds as the interpreter does it; in v3 or v4, which
  // it returns (both used).
  int horner(const u32 (*table)[4], u32 n, int x) {
    address(S1, table);
    int acc = 3, next = 4;
    e(ldrq_at(acc, S1, 16 * (n - 1)));
    for (u32 i = n - 1; i-- > 0;) {
      e(ldrq_at(next, S1, 16 * i));
      e(fmlav(next, acc, x));
      std::swap(acc, next);
    }
    return acc;
  }
  // VSCR's SAT bit, set when the saturated result in `sat` differs from the
  // wrapped one in `wrapped` (which is changed).
  void saturated(int sat, int wrapped) {
    e(eorv(wrapped, sat, wrapped));
    sat_if_any(wrapped);
  }
  // The same, when vector `v` has any bit set.
  void saturated_if_any(int v) { sat_if_any(v); }
  // vmhaddshs and vmhraddshs: (a * b (+ 0x4000)) >> 15, plus c, saturated,
  // worked out in words as the interpreter does.
  bool multiply_high_add(u32 vd, u32 va, u32 vb, u32 vc, bool round) {
    vload(0, va), vload(1, vb), vload(4, vc);
    e(smull_4s(false, 2, 0, 1));
    e(smull_4s(true, 3, 0, 1));
    if (round) {
      splat(2, 0, 0x4000);
      e(addv(2, 2, 2, 0));
      e(addv(2, 3, 3, 0));
    }
    e(sshrv(2, 2, 2, 15));
    e(sshrv(2, 3, 3, 15));
    e(saddw_4s(false, 2, 2, 4));
    e(saddw_4s(true, 3, 3, 4));
    e(sqxtn_8h(false, 0, 2));
    e(sqxtn_8h(true, 0, 3));
    e(xtnv(1, false, 1, 2));
    e(xtnv(1, true, 1, 3));
    vstore(vd, 0);
    saturated(0, 1);
    return true;
  }

  bool vector_native(u32 insn) {
    const u32 vd = (insn >> 21) & 31, va = (insn >> 16) & 31, vb = (insn >> 11) & 31, vc = (insn >> 6) & 31;
    if ((insn & 0x3F) >= 32) {  // the three-source forms
      switch (insn & 0x3F) {
        case 32: return multiply_high_add(vd, va, vb, vc, false);  // vmhaddshs
        case 33: return multiply_high_add(vd, va, vb, vc, true);   // vmhraddshs
        case 34:  // vmladduhm: a * b + c, modulo 2^16
          vload(0, va), vload(1, vb), vload(2, vc);
          e(mulv(1, 0, 0, 1));
          e(addv(1, 0, 0, 2));
          vstore(vd, 0);
          return true;
        case 36:  // vmsumubm: each word of c plus its four products of bytes, modulo 2^32
          vload(0, va), vload(1, vb), vload(2, vc);
          e(udotv(2, 0, 1));
          vstore(vd, 2);
          return true;
        case 37:  // vmsummbm: the same with a's bytes signed. Each product fits a half.
          vload(0, va), vload(1, vb), vload(2, vc);
          e(xtlv(true, 0, false, 3, 0));
          e(xtlv(false, 0, false, 4, 1));
          e(mulv(1, 3, 3, 4));
          e(xtlv(true, 0, true, 4, 0));
          e(xtlv(false, 0, true, 0, 1));
          e(mulv(1, 4, 4, 0));
          e(addlpv(false, 1, 3, 3));
          e(addlpv(false, 1, 4, 4));
          e(addpv(2, 3, 3, 4));
          e(addv(2, 3, 3, 2));
          vstore(vd, 3);
          return true;
        case 39:    // vmsumuhs
        case 41: {  // vmsumshs: as below, saturating, which sets VSCR's SAT. Summed in doublewords.
          const bool s = (insn & 0x3F) == 41;
          vload(0, va), vload(1, vb), vload(2, vc);
          e(s ? smull_4s(false, 3, 0, 1) : umull_4s(false, 3, 0, 1));
          e(s ? smull_4s(true, 4, 0, 1) : umull_4s(true, 4, 0, 1));
          e(addlpv(!s, 2, 3, 3));
          e(addlpv(!s, 2, 4, 4));
          e(xtlv(s, 2, false, 0, 2));
          e(xtlv(s, 2, true, 1, 2));
          e(addv(3, 3, 3, 0));
          e(addv(3, 4, 4, 1));
          e(qxtnv(s ? 2 : 1, 2, false, 0, 3));
          e(qxtnv(s ? 2 : 1, 2, true, 0, 4));
          vstore(vd, 0);
          e(xtlv(s, 2, false, 1, 0));
          e(xtlv(s, 2, true, 2, 0));
          e(eorv(1, 1, 3));
          e(eorv(2, 2, 4));
          e(orrv(1, 1, 2));
          saturated_if_any(1);
          return true;
        }
        case 38:    // vmsumuhm
        case 40: {  // vmsumshm: each word of c plus its two products of halves, modulo 2^32.
          // A word's two halves are neighbours in host order too, so the
          // products of the low four halves then the high four, added in
          // pairs, are the words' sums in place.
          const bool is_signed = (insn & 0x3F) == 40;
          vload(0, va), vload(1, vb), vload(2, vc);
          e(is_signed ? smull_4s(false, 3, 0, 1) : umull_4s(false, 3, 0, 1));
          e(is_signed ? smull_4s(true, 4, 0, 1) : umull_4s(true, 4, 0, 1));
          e(addpv(2, 3, 3, 4));
          e(addv(2, 3, 3, 2));
          vstore(vd, 3);
          return true;
        }
        case 42: {  // vsel: b where c has a bit, else a. One instruction when vd is one of them.
          const int a = vsrc(va), b = vsrc(vb), c = vsrc(vc), d = vdst(vd);
          if (d == a) {
            e(bitv(d, b, c));
          } else if (d == b) {
            e(bifv(d, a, c));
          } else if (d == c) {
            e(bslv(d, b, a));
          } else {
            e(orrv(d, c, c));
            e(bslv(d, b, a));
          }
          vput(vd, d);
          return true;
        }
        case 43:  // vperm. With the table {b, a} in host order, guest byte n of a:b is entry 31 - n.
          vload(2, vb), vload(3, va);
          e(mvnv(1, vsrc(vc)));
          splat(0, 4, 31);
          e(andv(1, 1, 4));
          {
            const int d = vdst(vd);
            e(tbl2(d, 2, 1));
            vput(vd, d);
          }
          return true;
        case 44: {  // vsldoi: a:b shifted left by whole bytes
          const u32 sh = vc & 15;
          vload(0, va);
          if (sh) {
            vload(1, vb);
            e(extv(0, 1, 0, 16 - sh));
          }
          vstore(vd, 0);
          return true;
        }
        case 46:  // vmaddfp: a*c + b, rounded once (NaNs chosen as fmaf(a, c, b) chooses)
          nearest_only();
          vload(0, va), vload(1, vb), vload(2, vc);
          e(fmlav(1, 0, 2));
          vstore(vd, 1);
          rejoin();
          return true;
        case 47:  // vnmsubfp: -(a*c - b), a NaN left as it is (see altivec.cpp)
          nearest_only();
          vload(0, va), vload(1, vb), vload(2, vc);
          e(fnegv(1, 1));
          e(fmlav(1, 0, 2));
          e(fnegv(3, 1));
          e(fcmeqv(false, 4, 1, 1));
          e(bslv(4, 3, 1));
          vstore(vd, 4);
          rejoin();
          return true;
        default:
          return false;
      }
    }
    if ((insn & 0x3FF) == 966) {  // vcmpbfp: bit 31 unless a <= b, bit 30 unless a >= -b (both for a NaN)
      vload(0, va), vload(1, vb);
      e(fcmgev(false, 2, 1, 0));
      e(fnegv(3, 1));
      e(fcmgev(false, 3, 0, 3));
      splat(2, 4, 0x80000000u);
      e(bicv(2, 4, 2));
      splat(2, 4, 0x40000000u);
      e(bicv(3, 4, 3));
      e(orrv(2, 2, 3));
      vstore(vd, 2);
      if (insn & 0x400) {  // CR6: 2 when every element is within bounds, else 0
        e(fmov_xd(S0, 2));
        e(umov_xd1(S1, 2));
        e(orrx(S0, S0, S1));
        and_imm(CRREG, CRREG, ~0xF0u);
        e(cmnx_i(S0, 0));
        e(csetw(S1, EQ));
        e(orrw(CRREG, CRREG, S1, 5));
      }
      return true;
    }
    if ((insn & 0x3F) == 6) {  // compares; with the record bit, CR6 says all (8) or none (2) matched
      u32 word;
      switch (insn & 0x3FF) {
        case 6: word = cmeqv(0, 0, 0, 1); break;          // vcmpequb
        case 70: word = cmeqv(1, 0, 0, 1); break;         // vcmpequh
        case 134: word = cmeqv(2, 0, 0, 1); break;        // vcmpequw
        case 198: word = fcmeqv(false, 0, 0, 1); break;   // vcmpeqfp
        case 454: word = fcmgev(false, 0, 0, 1); break;   // vcmpgefp
        case 710: word = fcmgtv(false, 0, 0, 1); break;   // vcmpgtfp
        case 774: word = cmgtv(0, 0, 0, 1); break;        // vcmpgtsb
        case 838: word = cmgtv(1, 0, 0, 1); break;        // vcmpgtsh
        case 902: word = cmgtv(2, 0, 0, 1); break;        // vcmpgtsw
        case 518: word = cmhiv(0, 0, 0, 1); break;        // vcmpgtub
        case 582: word = cmhiv(1, 0, 0, 1); break;        // vcmpgtuh
        case 646: word = cmhiv(2, 0, 0, 1); break;        // vcmpgtuw
        default: return false;
      }
      const int a = vsrc(va), b = vsrc(vb), d = vdst(vd);  // sources first: vd may be one
      e(on(word, d, a, b, true));
      vput(vd, d);
      if (insn & 0x400) {
        e(fmov_xd(S0, d));
        e(umov_xd1(S1, d));
        e(andx(T0, S0, S1));  // all ones: every element matched
        e(orrx(S0, S0, S1));  // zero: none did
        and_imm(CRREG, CRREG, ~0xF0u);
        e(cmnx_i(T0, 1));
        e(csetw(S1, EQ));
        e(orrw(CRREG, CRREG, S1, 7));
        e(cmnx_i(S0, 0));
        e(csetw(S1, EQ));
        e(orrw(CRREG, CRREG, S1, 5));
      }
      return true;
    }
    const u32 xo = insn & 0x7FF;
    auto two = [&](u32 word) {  // vd = a op b: word as made on v0 = v0 op v1 (or v1 op v0)
      const int a = vsrc(va), b = vsrc(vb), d = vdst(vd);
      e(on(word, d, a, b, true));
      vput(vd, d);
      return true;
    };
    auto one_of_b = [&](u32 word) {  // vd = op b: word as made on v0 = op v1
      const int b = vsrc(vb), d = vdst(vd);
      e(on(word, d, b, b, false));
      vput(vd, d);
      return true;
    };
    switch (xo) {
      case 0: return two(addv(0, 0, 0, 1));        // vaddubm
      case 64: return two(addv(1, 0, 0, 1));       // vadduhm
      case 128: return two(addv(2, 0, 0, 1));      // vadduwm
      case 1024: return two(subv(0, 0, 0, 1));     // vsububm
      case 1088: return two(subv(1, 0, 0, 1));     // vsubuhm
      case 1152: return two(subv(2, 0, 0, 1));     // vsubuwm
      // Saturating adds and subtracts, which also set VSCR's SAT bit.
      case 512: case 576: case 640:      // vaddubs, vadduhs, vadduws
      case 768: case 832: case 896:      // vaddsbs, vaddshs, vaddsws
      case 1536: case 1600: case 1664:   // vsububs, vsubuhs, vsubuws
      case 1792: case 1856: case 1920: { // vsubsbs, vsubshs, vsubsws
        const u32 size = (xo >> 6) & 3;
        const bool is_unsigned = !(xo & 256), is_sub = xo & 1024;
        const int a = vsrc(va), b = vsrc(vb), d = vdst(vd);
        e(is_sub ? subv(size, 1, a, b) : addv(size, 1, a, b));  // wrapped, before d (maybe a or b) changes
        e(is_sub ? qsubv(is_unsigned, size, d, a, b) : qaddv(is_unsigned, size, d, a, b));
        vput(vd, d);
        saturated(d, 1);
        return true;
      }
      case 384:     // vaddcuw: the carry out of each word's sum, as 0 or 1
      case 1408:    // vsubcuw: 1 where a >= b (no borrow)
        vload(0, va), vload(1, vb);
        if (xo == 384) {
          e(addv(2, 2, 0, 1));
          e(cmhiv(2, 2, 0, 2));
        } else {
          e(cmhsv(2, 2, 0, 1));
        }
        e(ushrv(2, 2, 2, 31));
        vstore(vd, 2);
        return true;
      case 4: case 68: case 132: {  // vrlb, vrlh, vrlw: (a << n) | (a >> (width - n)), n modulo the width
        const u32 size = xo >> 6;
        vload(0, va), vload(1, vb);
        splat(size, 2, (8u << size) - 1);
        e(andv(1, 1, 2));
        e(ushlv(size, 3, 0, 1));
        splat(size, 2, 8u << size);
        e(subv(size, 1, 1, 2));  // a right shift of width - n; of the whole width, zero
        e(ushlv(size, 0, 0, 1));
        e(orrv(0, 0, 3));
        vstore(vd, 0);
        return true;
      }
      // Sums across elements, saturating, which sets VSCR's SAT. A word's
      // bytes and halves are neighbours in host order too.
      case 1544:    // vsum4ubs: each word of b plus a's four bytes in it
      case 1800:    // vsum4sbs
      case 1608: {  // vsum4shs: plus a's two halves in it
        const bool u = xo == 1544;
        const int a = vsrc(va), b = vsrc(vb), d = vdst(vd);
        if (xo == 1608) {
          e(addlpv(false, 1, 2, a));
        } else {
          e(addlpv(u, 0, 2, a));
          e(addlpv(u, 1, 2, 2));
        }
        e(addv(2, 3, b, 2));  // wrapped, before d (maybe b) changes
        e(qaddv(u, 2, d, b, 2));
        vput(vd, d);
        saturated(d, 3);
        return true;
      }
      case 1672: {  // vsum2sws: guest words 1 and 3 (host 2 and 0) are a's pair plus b's word; 0 and 2 cleared
        vload(0, va), vload(1, vb);
        e(addlpv(false, 2, 2, 0));
        e(shlv(3, 1, 1, 32));
        e(sshrv(3, 1, 1, 32));
        e(addv(3, 2, 2, 1));
        e(qxtnv(2, 2, false, 3, 2));
        e(xtlv(false, 2, false, 4, 3));
        vstore(vd, 4);
        e(xtlv(true, 2, false, 3, 3));
        saturated(3, 2);
        return true;
      }
      case 1928: {  // vsumsws: guest word 3 (host 0) is all of a plus b's; the rest cleared
        vload(0, va), vload(1, vb);
        e(addlpv(false, 2, 2, 0));
        e(addpv(3, 2, 2, 2));
        e(shlv(3, 1, 1, 32));
        e(sshrv(3, 1, 1, 32));
        e(addv(3, 2, 2, 1));  // the total in the low doubleword
        e(sqxtn_sd(3, 2));
        vstore(vd, 3);
        e(xtlv(true, 2, false, 4, 3));
        e(eorv(4, 4, 2));
        e(fmov_xd(S0, 4));
        e(cmnx_i(S0, 0));
        e(csetw(S1, NE));
        load_state(S0, OFF(vscr));
        e(orrw(S0, S0, S1));
        store_state(S0, OFF(vscr));
        return true;
      }
      case 458: {  // vlogefp, as vlogefp_estimate: +0 and positive normals here, the rest to the interpreter
        nearest_only();
        vload(0, vb);
        splat(2, 1, 0x00800000);
        e(subv(2, 1, 0, 1));
        splat(2, 2, 0x7F000000);
        e(cmhsv(2, 1, 1, 2));  // not a positive normal
        e(eorv(3, 3, 3));
        e(cmeqv(2, 2, 0, 3));  // +0, kept in v2
        e(bicv(1, 1, 2));
        any_lane_rarely(1);
        splat(2, 1, 0x3F800000u - 0x3F3504F3u);
        e(addv(2, 0, 0, 1));
        e(ushrv(2, 1, 0, 23));
        splat(2, 3, 127);
        e(subv(2, 1, 1, 3));
        e(scvtfv_fixed(1, 1, 0));  // the exponent, e
        splat(2, 3, 0x7FFFFF);
        e(andv(0, 0, 3));
        splat(2, 3, 0x3F3504F3u);
        e(addv(2, 0, 0, 3));
        e(fmov_one4s(3));
        e(fsubv(false, 0, 0, 3));  // f
        const int p = horner(kVlogSplatted.v, 10, 0);
        e(fmlav(1, 0, p));  // e + f * P(f), rounded once
        splat(2, p, 0xFF800000u);
        e(bslv(2, p, 1));  // -infinity for +0
        vstore(vd, 2);
        rejoin();
        return true;
      }
      case 394: {  // vexptefp, as vexptefp_estimate: a NaN to the interpreter
        nearest_only();
        vload(0, vb);
        e(fcmeqv(false, 1, 0, 0));
        e(mvnv(1, 1));
        any_lane_rarely(1);
        splat(2, 1, 0xC3200000u);  // -160
        e(fmaxv(0, 0, 1));
        splat(2, 1, 0x43020000u);  // 130
        e(fminv(0, 0, 1));
        e(frintnv(1, 0));
        e(fsubv(false, 0, 0, 1));  // f
        e(fcvtzsv_fixed(1, 1, 0));  // n
        e(sshrv(2, 2, 1, 1));
        e(subv(2, 1, 1, 2));
        splat(2, 3, 127);
        e(addv(2, 2, 2, 3));
        e(addv(2, 1, 1, 3));
        e(shlv(2, 2, 2, 23));  // 2^(n >> 1)
        e(shlv(2, 1, 1, 23));  // 2^(n - (n >> 1))
        const int q = horner(kVexpSplatted.v, 7, 0);
        e(fmulv(false, q, q, 2));
        e(fmulv(false, q, q, 1));
        vstore(vd, q);
        rejoin();
        return true;
      }
      case 1540:  // mfvscr: VSCR in guest word 3 (host word 0), the rest cleared
        fold_sat();
        load_state(S0, OFF(vscr));
        e(fmov_sw(0, S0));
        vstore(vd, 0);
        return true;
      case 1604:  // mtvscr: from b's guest word 3, NJ and SAT only
        fold_sat();
        vload(1, vb);
        e(fmov_ws(S0, 1));
        and_imm(S0, S0, 0x00010001u);
        store_state(S0, OFF(vscr));
        return true;
      case 782: {  // vpkpx: 8-8-8-8 pixels to 1-5-5-5, a's then b's in guest order (b's low in host order)
        vload(0, va), vload(1, vb);
        const auto pack = [&](int to, int from) {  // (p >> 9 & 0xFC00) | (p >> 6 & 0x3E0) | (p >> 3 & 0x1F)
          e(ushrv(2, to, from, 9));
          splat(2, 3, 0xFC00);
          e(andv(to, to, 3));
          const u32 shifts[2] = {6, 3}, masks[2] = {0x3E0, 0x1F};
          for (int k = 0; k < 2; k++) {
            e(ushrv(2, 3, from, shifts[k]));
            splat(2, 4, masks[k]);
            e(andv(3, 3, 4));
            e(orrv(to, to, 3));
          }
        };
        pack(2, 0);
        pack(0, 1);
        e(xtnv(1, false, 3, 0));
        e(xtnv(1, true, 3, 2));
        vstore(vd, 3);
        return true;
      }
      case 846:     // vupkhpx: guest halves 0-3 of b (host's high half)
      case 974: {   // vupklpx: 1-5-5-5 pixels to 8-8-8-8, the alpha bit to 0 or 0xFF
        vload(1, vb);
        e(xtlv(false, 1, xo == 846, 0, 1));
        e(shlv(2, 2, 0, 16));
        e(sshrv(2, 2, 2, 31));
        splat(2, 3, 0xFF000000u);
        e(andv(2, 2, 3));
        const u32 shifts[2] = {6, 3}, masks[2] = {0x1F0000, 0x1F00};
        for (int k = 0; k < 2; k++) {
          e(shlv(2, 3, 0, shifts[k]));
          splat(2, 4, masks[k]);
          e(andv(3, 3, 4));
          e(orrv(2, 2, 3));
        }
        splat(2, 4, 0x1F);
        e(andv(3, 0, 4));
        e(orrv(2, 2, 3));
        vstore(vd, 2);
        return true;
      }
      case 1028: return two(andv(0, 0, 1));        // vand
      case 1092: return two(bicv(0, 0, 1));        // vandc
      case 1156: return two(orrv(0, 0, 1));        // vor
      case 1220: return two(eorv(0, 0, 1));        // vxor
      case 1284:                                   // vnor
        vload(0, va), vload(1, vb);
        e(orrv(0, 0, 1));
        e(mvnv(0, 0));
        vstore(vd, 0);
        return true;
      // Merges: the high halves of a and b interleaved, a's first in guest
      // order, are the high halves of b and a interleaved in host order.
      case 12: return two(zip2v(0, 0, 1, 0));      // vmrghb
      case 76: return two(zip2v(1, 0, 1, 0));      // vmrghh
      case 140: return two(zip2v(2, 0, 1, 0));     // vmrghw
      case 268: return two(zip1v(0, 0, 1, 0));     // vmrglb
      case 332: return two(zip1v(1, 0, 1, 0));     // vmrglh
      case 396: return two(zip1v(2, 0, 1, 0));     // vmrglw
      case 524: return one_of_b(dup_elem(0, 0, 1, 15 - (va & 15)));  // vspltb
      case 588: return one_of_b(dup_elem(1, 0, 1, 7 - (va & 7)));    // vsplth
      case 652: return one_of_b(dup_elem(2, 0, 1, 3 - (va & 3)));    // vspltw
      case 780:                                                      // vspltisb
      case 844:                                                      // vspltish
      case 908:                                                      // vspltisw
        splat(xo == 780 ? 0 : xo == 844 ? 1 : 2, 0, (u32)((s32)(va << 27) >> 27));
        vstore(vd, 0);
        return true;
      case 260: case 324: case 388:    // vslb, vslh, vslw: each by its own count, modulo the width
      case 516: case 580: case 644:    // vsrb, vsrh, vsrw
      case 772: case 836: case 900: {  // vsrab, vsrah, vsraw
        const u32 size = (xo >> 6) & 3;
        const int a = vsrc(va), b = vsrc(vb);
        splat(size, 2, (8u << size) - 1);
        e(andv(1, b, 2));
        if (xo >= 516) e(negv(size, 1, 1));
        const int d = vdst(vd);
        e(xo >= 772 ? sshlv(size, d, a, 1) : ushlv(size, d, a, 1));
        vput(vd, d);
        return true;
      }
      case 2: case 66: case 130:       // vmaxub, vmaxuh, vmaxuw
      case 258: case 322: case 386:    // vmaxsb, vmaxsh, vmaxsw
      case 514: case 578: case 642:    // vminub, vminuh, vminuw
      case 770: case 834: case 898:    // vminsb, vminsh, vminsw
        return two(maxminv(!(xo & 256), xo & 512, (xo >> 6) & 3, 0, 0, 1));
      case 1026: case 1090: case 1154:  // vavgub, vavguh, vavguw: (a + b + 1) >> 1
      case 1282: case 1346: case 1410:  // vavgsb, vavgsh, vavgsw
        return two(rhaddv(!(xo & 256), (xo >> 6) & 3, 0, 0, 1));
      // Unpacks: the first (guest's high) half of b, signed and widened, is
      // the high half in host order.
      case 526: case 590:  // vupkhsb, vupkhsh
      case 654: case 718:  // vupklsb, vupklsh
        return one_of_b(xtlv(true, (xo >> 6) & 1, xo < 640, 0, 1));
      case 1036:    // vslo: a by whole bytes, as many as bits 3-6 of b's last byte say
      case 1100: {  // vsro. Bytes shifted out come in as zeros.
        // Guest byte i is host byte 15 - i: left in the guest's order is
        // towards host byte 15, so host byte j takes j - n (vslo) or j + n,
        // and table indexes past 15 give zeros.
        vload(1, vb);
        e(umov_wb0(S0, 1));
        e(ubfxw(S0, S0, 3, 4));
        e(dup_w(0, 2, S0));
        address(S1, kAscending15);
        e(ldrq_at(3, S1, 0));
        e(xo == 1036 ? subv(0, 3, 3, 2) : addv(0, 3, 3, 2));
        vload(4, va);
        e(tbl1(0, 4, 3));
        vstore(vd, 0);
        return true;
      }
      case 452:    // vsl: the whole of a by 0-7 bits, as b's last byte says
      case 708: {  // vsr
        // A guest vector read big-endian is the same 128-bit number as its
        // host copy read little-endian: shift each doubleword, and carry
        // between them with the other doubleword shifted by 64 - n.
        vload(0, va), vload(1, vb);
        e(umov_wb0(S0, 1));
        e(andw_i(S0, S0, mask32(7)));
        e(eorv(4, 4, 4));
        if (xo == 452) {
          e(subw_i(S1, S0, 64));
          e(extv(4, 4, 0, 8));  // a << 64
        } else {
          e(movzw(S1, 64));
          e(subw(S1, S1, S0));
          e(negw(S0, S0));
          e(extv(4, 0, 4, 8));  // a >> 64
        }
        e(dup_w(3, 2, S0));
        e(dup_w(3, 3, S1));
        e(ushlv(3, 0, 0, 2));
        e(ushlv(3, 4, 4, 3));
        e(orrv(0, 0, 4));
        vstore(vd, 0);
        return true;
      }
      case 8: case 72:       // vmuloub, vmulouh
      case 264: case 328:    // vmulosb, vmulosh
      case 520: case 584:    // vmuleub, vmuleuh
      case 776: case 840: {  // vmulesb, vmulesh
        // Each pair of elements is one element of twice the width here. The
        // odd ones, guest-numbered, are its low half and the even ones its
        // high half: widen the half wanted in place, and the product fits.
        const u32 size = xo & 64 ? 2 : 1, half = 4u << size;
        const bool is_signed = xo & 256, even = xo & 512;
        vload(0, va), vload(1, vb);
        for (int v = 0; v < 2; v++) {
          if (even) {
            e(is_signed ? sshrv(size, v, v, half) : ushrv(size, v, v, half));
          } else if (is_signed) {
            e(shlv(size, v, v, half));
            e(sshrv(size, v, v, half));
          }
        }
        if (!even && !is_signed) {
          splat(size, 2, size == 1 ? 0xFFu : 0xFFFFu);
          e(andv(0, 0, 2));
          e(andv(1, 1, 2));
        }
        e(mulv(size, 0, 0, 1));
        vstore(vd, 0);
        return true;
      }
      // Saturating packs: vpkuhus, vpkuwus, vpkshus, vpkswus, vpkshss, vpkswss.
      // Placed as the modulo packs below; SAT when a result, widened back,
      // isn't its source (comparing with the wrapped result would miss
      // -256 packed to an unsigned byte, which wraps to the same 0).
      case 142: case 206: case 270: case 334: case 398: case 462: {
        const u32 size = (xo >> 6) & 1, kind = (xo >> 7) - 1;
        const bool signed_result = kind == 2;
        const int a = vsrc(va), b = vsrc(vb);
        e(qxtnv(kind == 0 ? 1 : kind == 1 ? 0 : 2, size, false, 2, b));
        e(qxtnv(kind == 0 ? 1 : kind == 1 ? 0 : 2, size, true, 2, a));
        e(xtlv(signed_result, size, false, 3, 2));
        e(xtlv(signed_result, size, true, 4, 2));
        e(eorv(3, 3, b));
        e(eorv(4, 4, a));
        vstore(vd, 2);
        e(orrv(3, 3, 4));
        saturated_if_any(3);
        return true;
      }
      case 14:    // vpkuhum
      case 78: {  // vpkuwum: a's elements narrowed then b's, guest order; b's low in host order
        const u32 size = xo == 14 ? 0 : 1;
        const int a = vsrc(va), b = vsrc(vb);
        e(xtnv(size, false, 2, b));
        e(xtnv(size, true, 2, a));
        vstore(vd, 2);
        return true;
      }
      case 10:  // vaddfp
      case 74:  // vsubfp
        nearest_only();
        vload(0, va), vload(1, vb);
        e(xo == 10 ? faddv(false, 0, 0, 1) : fsubv(false, 0, 0, 1));
        vstore(vd, 0);
        rejoin();
        return true;
      case 1034:    // vmaxfp
      case 1098: {  // vminfp: a NaN wins as it is, a first; +0 is bigger than -0
        vload(0, va), vload(1, vb);
        e(xo == 1034 ? fmaxv(2, 0, 1) : fminv(2, 0, 1));
        e(fcmeqv(false, 3, 1, 1));
        e(bslv(3, 2, 1));
        e(fcmeqv(false, 4, 0, 0));
        e(bslv(4, 3, 0));
        vstore(vd, 4);
        return true;
      }
      case 266:  // vrefp, and vrsqrtefp: correctly rounded, as the interpreter does them
      case 330:
        nearest_only();
        vload(1, vb);
        if (xo == 330) e(fsqrtv(false, 1, 1));
        e(fmov_one4s(0));
        e(fdivv(false, 0, 0, 1));
        vstore(vd, 0);
        rejoin();
        return true;
      case 522: return one_of_b(frintnv(0, 1));    // vrfin
      case 586: return one_of_b(frintzv(0, 1));    // vrfiz
      case 650: return one_of_b(frintpv(0, 1));    // vrfip
      case 714: return one_of_b(frintmv(0, 1));    // vrfim
      case 778:  // vcfux, vcfsx: words to singles, divided by 2^va
      case 842:
        nearest_only();
        vload(1, vb);
        e(xo == 778 ? ucvtfv_fixed(0, 1, va) : scvtfv_fixed(0, 1, va));
        vstore(vd, 0);
        rejoin();
        return true;
      case 906:     // vctuxs
      case 970: {   // vctsxs: times 2^va, towards zero, saturating, which sets VSCR's SAT
        const bool u = xo == 906;
        vload(1, vb);
        e(u ? fcvtzuv_fixed(0, 1, va) : fcvtzsv_fixed(0, 1, va));
        vstore(vd, 0);
        // Saturated where b*2^va >= 2^32 (2^31), or <= -1 (< -2^31); a NaN never.
        splat(2, 2, ((u ? 159u : 158u) - va) << 23);
        splat(2, 3, 0x80000000u | ((u ? 127u : 158u) - va) << 23);
        e(fcmgev(false, 2, 1, 2));
        e(u ? fcmgev(false, 3, 3, 1) : fcmgtv(false, 3, 3, 1));
        e(orrv(2, 2, 3));
        e(fmov_xd(S0, 2));
        e(umov_xd1(S1, 2));
        e(orrx(S0, S0, S1));
        e(cmnx_i(S0, 0));
        e(csetw(S0, NE));
        load_state(S1, OFF(vscr));
        e(orrw(S1, S1, S0));
        store_state(S1, OFF(vscr));
        return true;
      }
      default:
        return false;
    }
  }

  // lvx, stvx and the permute controls; false for the element loads and
  // stores, left to the helper.
  bool vector_memory_native(u32 insn) {
    const u32 vd = (insn >> 21) & 31, ra = (insn >> 16) & 31, rb = (insn >> 11) & 31;
    switch ((insn >> 1) & 0x3FF) {
      case 103:
      case 359: {  // lvx, lvxl: sixteen bytes from the aligned address, reversed
        and_imm(T0, ea_x(ra, rb), ~15u);
        e(ldrq_idx(0, MEM, T0));
        const int m = rev_mask(), d = vdst(vd);
        e(tbl1(d, 0, m));
        vput(vd, d);
        return true;
      }
      case 231:
      case 487: {  // stvx, stvxl
        and_imm(T0, ea_x(ra, rb), ~15u);
        e(tbl1(0, vsrc(vd), rev_mask()));
        e(strq_idx(0, MEM, T0));
        return true;
      }
      case 7:     // lvebx: the one element the address picks, from that address; the rest kept
      case 39:    // lvehx
      case 71: {  // lvewx
        const u32 x = (insn >> 1) & 0x3FF, size = x == 7 ? 1 : x == 39 ? 2 : 4;
        const int ea = ea_x(ra, rb);
        clean(kVr, vd);
        and_imm(S0, ea, 16 - size);  // the host offset, as for the stores below
        e(eorw_i(S0, S0, mask32(16 - size)));
        add_imm(S0, S0, vr_at(vd));
        and_imm(T0, ea, ~(size - 1));
        if (size == 4) {
          load32(S1, T0);
          e(strw_idx(S1, ST, S0));
        } else if (size == 2) {
          load16(S1, T0);
          e(strh_idx(S1, ST, S0));
        } else {
          load8(S1, T0);
          e(strb_idx(S1, ST, S0));
        }
        forget(kVr, vd);
        return true;
      }
      case 135:    // stvebx: the one element the address picks, to that address
      case 167:    // stvehx (aligned to its size)
      case 199: {  // stvewx
        const u32 x = (insn >> 1) & 0x3FF, size = x == 135 ? 1 : x == 167 ? 2 : 4;
        const int ea = ea_x(ra, rb);
        clean(kVr, vd);
        // The element at guest offset k within the vector starts at host
        // offset 16 - size - k: k's bits flipped, as k is aligned.
        and_imm(S0, ea, 16 - size);
        e(eorw_i(S0, S0, mask32(16 - size)));
        add_imm(S0, S0, vr_at(vd));
        and_imm(T0, ea, ~(size - 1));
        if (size == 4) {
          e(ldrw_idx(S1, ST, S0));
          store32(S1, T0);
        } else if (size == 2) {
          e(ldrh_idx(S1, ST, S0));
          store16(S1, T0);
        } else {
          e(ldrb_idx(S1, ST, S0));
          store8(S1, T0);
        }
        return true;
      }
      case 6:     // lvsl: guest byte i is sh + i
      case 38: {  // lvsr: 16 - sh + i
        and_imm(T0, ea_x(ra, rb), 15);
        e(dup_w(0, 1, T0));
        address(S1, ((insn >> 1) & 0x3FF) == 6 ? kDescending15 : kDescending31);
        e(ldrq_at(0, S1, 0));
        e(((insn >> 1) & 0x3FF) == 6 ? addv(0, 0, 0, 1) : subv(0, 0, 0, 1));
        vstore(vd, 0);
        return true;
      }
      default:
        return false;
    }
  }

  // The branch conditions shared by bc, bclr and bcctr. Returns the branches
  // taken when the guest's branch is not, to be bound after it.
  std::vector<Fix> conditions(u32 bo, u32 bi, bool counts) {
    std::vector<Fix> skips;
    // Straight after a compare on this field (the count's code leaves the
    // flags alone): the flags, not the CR bit.
    const bool fused = !(bo & 16) && p == flags_at_ && bi >> 2 == flags_field_ && (bi & 3) != 3;
    if (fused && cr_skip_field_ == (int)flags_field_) {  // what it was left for
      cr_skip_field_ = -1;
      flag_notes_.back().to = here();
    }
    if (counts && !(bo & 4)) {
      load_state(S0, OFF(ctr));
      e(subw_i(S0, S0, 1));
      store_state(S0, OFF(ctr));
      skips.push_back(forward((bo & 2) ? cbnzw(S0, 0) : cbzw(S0, 0), 19));
    }
    if (fused) {
      const Cond c = (bi & 3) == 2 ? EQ : (bi & 3) == 0 ? (flags_signed_ ? LT : LO) : (flags_signed_ ? GT : HI);
      skips.push_back(forward(bcond((bo & 8) ? invert(c) : c, 0), 19));
    } else if (!(bo & 16)) {
      const u32 bit = 31 - bi;
      skips.push_back(forward((bo & 8) ? tbzw(CRREG, bit, 0) : tbnzw(CRREG, bit, 0), 14));
    }
    return skips;
  }

  // A conditional branch out usually takes a host branch either way: a skip
  // over the jump out when not taken, else the jump. Instead, when nothing
  // need be stored on the way out, it branches to the jump out in the cold
  // code when taken and falls through when not; once the target is
  // translated (link) the branch aims at it directly, when in reach (a
  // megabyte), and taking it is one host branch too. COCAINE_JIT_LAYOUT=0
  // turns this off.
  static bool layout_on() {
    static const bool on = [] {
      const char* v = getenv("COCAINE_JIT_LAYOUT");
      return !(v && *v == '0');
    }();
    return on;
  }
  // The branch when taken: false, having emitted nothing, when it can't be done so.
  bool taken_branch(u32 bo, u32 bi, u32 target) {
    const bool counts = !(bo & 4), tests = !(bo & 16);
    if (!layout_on() || counts == tests || swap_live_ || sat_ || target == start_) return false;
    for (const Slot& sl : slots_)
      if (sl.dirty) return false;
    Fix f;
    if (counts) {
      load_state(S0, OFF(ctr));
      e(subw_i(S0, S0, 1));
      store_state(S0, OFF(ctr));
      f = forward((bo & 2) ? cbzw(S0, 0) : cbnzw(S0, 0), 19);
    } else if (p == flags_at_ && bi >> 2 == flags_field_ && (bi & 3) != 3) {
      if (cr_skip_field_ == (int)flags_field_) {
        cr_skip_field_ = -1;
        flag_notes_.back().to = here();
      }
      const Cond c = (bi & 3) == 2 ? EQ : (bi & 3) == 0 ? (flags_signed_ ? LT : LO) : (flags_signed_ ? GT : HI);
      f = forward(bcond((bo & 8) ? c : invert(c), 0), 19);
    } else {
      e(tstw_i(CRREG, mask32(1u << (31 - bi))));
      f = forward(bcond((bo & 8) ? NE : EQ, 0), 19);
    }
    fixes_.push_back({kColdCondSite, f, target, pc_, nullptr});
    return true;
  }

  static u32 ppc_mask(u32 mb, u32 me) {
    const u32 a = 0xFFFFFFFFu >> mb, b = 0xFFFFFFFFu << (31 - me);
    return mb <= me ? (a & b) : (a | b);
  }

  // Effective addresses. The register returned may be a guest's own (when
  // the address is just that register), so it is only to be read; `own`
  // asks for it in T0 regardless, for the forms that go on to change it.
  int ea_d(int ra, s32 d, bool own = false) {
    if (!ra) {
      imm(T0, (u32)d);
      return T0;
    }
    const int a = R(ra, T0);
    if (d == 0 && !own) return a;
    add_imm(T0, a, d);
    return T0;
  }
  int ea_x(int ra, int rb, bool own = false) {
    if (!ra) {
      const int b = R(rb, T0);
      if (own && b != T0) e(movw(T0, b));
      return own ? T0 : b;
    }
    const int a = R(ra, T0), b = R(rb, T1);
    e(addw(T0, a, b));
    return T0;
  }

  // ---- floating point: the registers stay in the PPCState (and the cache) ----
  void FR(int n, int into) {
    if (const int h = cached(kFpr, (u32)n); h >= 0) {
      e(orrv(into, h, h));
      return;
    }
    e(ldrd_at(into, ST, fpr_at((u32)n)));
    e(orrv(cache(kFpr, (u32)n), into, into));
  }
  void FW(int n, int from) {
    const int h = cache(kFpr, (u32)n);
    e(orrv(h, from, from));
    dirty(h);
  }
  // FPR n's bits into general register x: from the cache, else the PPCState.
  void fpr_bits(int x, int n) {
    if (const int h = cached(kFpr, (u32)n); h >= 0) {
      e(fmov_xd(x, h));
    } else {
      e(ldrx_at(x, ST, fpr_at((u32)n)));
    }
  }
  // FPR n set to the bits in general register x.
  void fpr_set_bits(int n, int x) {
    const int h = cache(kFpr, (u32)n);
    e(fmov_dx(h, x));
    dirty(h);
  }
  void round_single(int d) {
    e(fcvt_sd(d, d));
    e(fcvt_ds(d, d));
  }
  // lfs: the single at guest address `ea` into FPR `rd`, widened. Infinities
  // and NaNs are moved bit by bit, which a host conversion wouldn't do (it
  // would quiet a signalling NaN). They used to go to the interpreter, which
  // iMovie HD's export did two and a half million times a minute.
  void load_single(int rd, int ea) {
    load32(T1, ea);
    // Its slot taken before the paths part, so neither stores another
    // register to make room that the other doesn't.
    const int h = cache_off() ? -1 : cache(kFpr, (u32)rd);
    e(andw_i(T2, T1, mask32(0x7F800000u)));
    imm(T3, 0x7F800000u);
    e(cmpw(T2, T3));
    const Fix special = forward(bcond(EQ, 0), 19);
    e(fmov_sw(0, T1));
    e(fcvt_ds(0, 0));
    FW(rd, 0);
    const Fix done = forward(b(0), 26);
    bind(special);
    // The sign to bit 63, the fraction to bits 29-51, the exponent all ones.
    e(andw_i(S0, T1, mask32(0x007FFFFFu)));
    e(lslx_i(S0, S0, 29));
    e(lsrw_i(S1, T1, 31));
    e(lslx_i(S1, S1, 63));
    e(orrx(S0, S0, S1));
    e(movzx(S1, 0x7FF0, 3));
    e(orrx(S0, S0, S1));
    if (h >= 0) {
      e(fmov_dx(h, S0));  // where the usual path left it
    } else {
      e(strx_at(S0, ST, fpr_at((u32)rd)));
    }
    bind(done);
  }
  // stfs: FPR `rs` to the guest address `ea` as a single, by moving bits
  // (not rounding): exact whenever the value is a single already.
  void store_single(int rs, int ea) {
    fpr_bits(S0, rs);
    e(ubfxx(S1, S0, 52, 11));
    e(cmpw_i(S1, 896));
    const Fix normal = forward(bcond(HI, 0), 19);
    e(lslx_i(S1, S0, 1));
    rarely(forward(cbnzx(S1, 0), 19));  // tiny but not zero: the slow way
    bind(normal);
    e(lsrx_i(S1, S0, 32));
    e(andw_i(S1, S1, mask32(0xC0000000u)));
    e(ubfxx(S0, S0, 29, 30));
    e(orrw(S0, S0, S1));
    e(revw(S0, S0));
    e(strw_idx(S0, MEM, ea));
  }
  void load_double(int rd, int ea) {
    e(ldrx_idx(S0, MEM, ea));
    e(revx(S0, S0));
    fpr_set_bits(rd, S0);
  }
  void store_double(int rs, int ea) {
    fpr_bits(S0, rs);
    e(revx(S0, S0));
    e(strx_idx(S0, MEM, ea));
  }

  // ---- one guest instruction. Returns true if the block ends with it. ----
  bool one(u32 insn);
  bool op19(u32 insn);
  bool op31(u32 insn);
  bool op59(u32 insn);
  bool op63(u32 insn);
};

bool Translator::one(u32 insn) {
  const u32 op = insn >> 26;
  const int rd = (insn >> 21) & 31, ra = (insn >> 16) & 31, rb = (insn >> 11) & 31;
  const int rs = rd;
  const s32 simm = (s16)insn;
  const u32 uimm = insn & 0xFFFF;
  const u32 crfd = (insn >> 23) & 7;

  // The loads and stores that take a register and a constant. `update`
  // forms leave the address in rA afterwards.
  auto load = [&](int size, bool update, bool sign) {
    const int ea = update ? ea_d(ra, simm, true) : ea_d(ra, simm);
    const int d = D(rd, T1);
    if (size == 4) {
      load32(d, ea);
    } else if (size == 2) {
      load16(d, ea);
      if (sign) e(sxthw(d, d));
    } else {
      load8(d, ea);
    }
    W(rd, d);
    if (update) W(ra, T0);
    return false;
  };
  auto store = [&](int size, bool update) {
    const int ea = update ? ea_d(ra, simm, true) : ea_d(ra, simm);
    const int v = R(rs, T1);
    if (size == 4) {
      store32(v, ea);
    } else if (size == 2) {
      store16(v, ea);
    } else {
      store8(v, ea);
    }
    if (update) W(ra, T0);
    return false;
  };
  // rA = rS op constant
  auto logic = [&](void (Translator::*apply)(int, int, u32), u32 v, bool dot) {
    const int s = R(rs, T0), d = D(ra, T0);
    (this->*apply)(d, s, v);
    W(ra, d);
    if (dot) record(d);
    return false;
  };

  switch (op) {
    case 1:  // a host call
      if ((insn & 0xFFFF) < 64) {
        if (const PPCInlineCall fn = g_inline[insn & 0xFFFF].load(std::memory_order_relaxed)) {
          settle();
          swap_out();
          address(S1, (const void*)fn);
          call(g.t_inline_fast);
          forget_all();
          swap_back();
          return false;
        }
      }
      leave(pc_ + 4, insn, g.t_hostcall);
      return true;
    case 7: {  // mulli
      const int a = R(ra, T0), d = D(rd, T0);
      imm(T1, (u32)simm);
      e(mulw(d, a, T1));
      W(rd, d);
      return false;
    }
    case 8: {  // subfic
      const int a = R(ra, T0), d = D(rd, T0);
      imm(T1, (u32)simm);
      e(subsw(d, T1, a));
      W(rd, d);
      carry_out();
      return false;
    }
    case 10:  // cmpli
      cmp_imm(R(ra, T0), uimm);
      crf(crfd, false, true);
      return false;
    case 11:  // cmpi
      cmp_imm(R(ra, T0), (u32)simm);
      crf(crfd, true, true);
      return false;
    case 12:
    case 13: {  // addic, addic.
      const int a = R(ra, T0), d = D(rd, T0);
      const u32 value = (u32)simm;
      if (value < 4096) {
        e(addsw_i(d, a, value));
      } else if ((value & 0xFFF) == 0 && (value >> 12) < 4096) {
        e(addsw_i(d, a, value >> 12, true));
      } else {
        imm(T1, value);
        e(addsw(d, a, T1));
      }
      W(rd, d);
      carry_out();
      if (op == 13) record(d);
      return false;
    }
    case 14:    // addi
    case 15: {  // addis
      const u32 v = op == 14 ? (u32)simm : uimm << 16;
      const int d = D(rd, T0);
      if (ra) {
        add_imm(d, R(ra, T0), (s32)v);
      } else {
        imm(d, v);
      }
      W(rd, d);
      return false;
    }

    case 16: {  // bc
      const u32 bo = (u32)rd, bi = (u32)ra;
      const u32 bd = (u32)(s32)(s16)(insn & 0xFFFC);
      const u32 target = (insn & 2) ? bd : pc_ + bd;
      if (insn & 1) {
        imm(T0, pc_ + 4);
        store_state(T0, OFF(lr));
        // `bcl 20,31,$+4`, how code finds its own address: nothing but LR.
        if ((bo & 0x14) == 0x14 && target == pc_ + 4) {
          lr_reg_ = -1;
          lr_known_ = true;
          lr_value_ = pc_ + 4;
          return false;
        }
      }
      if (!(insn & 1) && taken_branch(bo, bi, target)) return false;
      const std::vector<Fix> skips = conditions(bo, bi, true);
      site(target);
      for (const Fix& f : skips) bind(f);
      return skips.empty();
    }
    case 17:  // sc
      leave(pc_ + 4, insn, g.t_syscall);
      return true;
    case 18: {  // b
      const u32 li = (u32)(((s32)(insn << 6)) >> 6) & ~3u;
      const u32 target = (insn & 2) ? li : pc_ + li;
      if (insn & 1) {
        imm(T0, pc_ + 4);
        store_state(T0, OFF(lr));
        if (target != start_ && target != pc_ + 4 && returns_on()) {  // (a `bl` to the next instruction finds its own address)
          return call_site(target);
        }
        if (target == pc_ + 4) return false;  // `bl $+4`: the same
      }
      site(target);
      return true;
    }
    case 19:
      return op19(insn);

    case 20: {  // rlwimi
      const u32 sh = (u32)rb, mb = (insn >> 6) & 31, me = (insn >> 1) & 31, mask = ppc_mask(mb, me);
      if (mb <= me) {
        // Bits that come from one run of rS and land at the bottom, or from
        // its bottom: a single insert.
        const u32 w = me - mb + 1, l = 31 - me, from = (l - sh) & 31;
        if (from + w <= 32 && (from == 0 || l == 0)) {
          const int s = R(rs, T1), a = R(ra, T0), d = D(ra, T0);
          if (d != a) e(movw(d, a));
          e(from == 0 ? bfiw(d, s, l, w) : bfxilw(d, s, from, w));
          W(ra, d);
          if (insn & 1) record(d);
          return false;
        }
      }
      int s = R(rs, T0);
      const int a = R(ra, T1), d = D(ra, T0);
      if (sh) {
        e(rorw_i(T2, s, 32 - sh));
        s = T2;
      }
      and_imm(T2, s, mask);
      and_imm(T3, a, ~mask);
      e(orrw(d, T2, T3));
      W(ra, d);
      if (insn & 1) record(d);
      return false;
    }
    case 21: {  // rlwinm
      const u32 sh = (u32)rb, mb = (insn >> 6) & 31, me = (insn >> 1) & 31;
      int s = R(rs, T0);
      const int d = D(ra, T0);
      if (sh && mb == 0 && me == 31 - sh) {
        e(lslw_i(d, s, sh));  // a plain shift left
      } else if (sh && me == 31 && mb == 32 - sh) {
        e(lsrw_i(d, s, 32 - sh));  // and right
      } else if (const u32 w = me - mb + 1, l = 31 - me, from = (l - sh) & 31;
                 sh && mb <= me && from + w <= 32 && (from == 0 || l == 0)) {
        // One run of bits, to the bottom or from it: a single extract.
        e(l == 0 ? ubfxw(d, s, from, w) : ubfizw(d, s, l, w));
      } else {
        if (sh) {
          e(rorw_i(T1, s, 32 - sh));
          s = T1;
        }
        and_imm(d, s, ppc_mask(mb, me));
      }
      W(ra, d);
      if (insn & 1) record(d);
      return false;
    }
    case 23: {  // rlwnm
      const u32 mask = ppc_mask((insn >> 6) & 31, (insn >> 1) & 31);
      const int s = R(rs, T0), n = R(rb, T1), d = D(ra, T0);
      e(negw(T2, n));  // left by n is right by 32 - n; only five bits count
      e(rorvw(T2, s, T2));
      and_imm(d, T2, mask);
      W(ra, d);
      if (insn & 1) record(d);
      return false;
    }
    case 24:  // ori
      if (uimm == 0 && rs == ra) return false;  // the usual no-op
      return logic(&Translator::or_imm, uimm, false);
    case 25: return logic(&Translator::or_imm, uimm << 16, false);   // oris
    case 26: return logic(&Translator::xor_imm, uimm, false);        // xori
    case 27: return logic(&Translator::xor_imm, uimm << 16, false);  // xoris
    case 28: return logic(&Translator::and_imm, uimm, true);         // andi.
    case 29: return logic(&Translator::and_imm, uimm << 16, true);   // andis.
    case 31:
      return op31(insn);

    case 32: return load(4, false, false);  // lwz
    case 33: return load(4, true, false);   // lwzu
    case 34: return load(1, false, false);  // lbz
    case 35: return load(1, true, false);   // lbzu
    case 36: return store(4, false);        // stw
    case 37: return store(4, true);         // stwu
    case 38: return store(1, false);        // stb
    case 39: return store(1, true);         // stbu
    case 40: return load(2, false, false);  // lhz
    case 41: return load(2, true, false);   // lhzu
    case 42: return load(2, false, true);   // lha
    case 43: return load(2, true, true);    // lhau
    case 44: return store(2, false);        // sth
    case 45: return store(2, true);         // sthu
    // lmw and stmw, two registers at a time (function entries and exits):
    // from a host address made once, as the words can't wrap round the end
    // of guest memory in any program that works.
    case 46: {  // lmw
      e(addx_uxtw(T3, MEM, ea_d(ra, simm)));
      for (int r = rd; r < 32; r += 2) {
        const u32 off = 4 * (u32)(r - rd);
        if (r == 31) {
          const int d = D(r, S0);
          e(ldrw_at(d, T3, off));
          e(revw(d, d));
          W(r, d);
          break;
        }
        e(ldpw_at(S0, S1, T3, off));
        const int d0 = D(r, S0);
        e(revw(d0, S0));
        W(r, d0);
        const int d1 = D(r + 1, S1);
        e(revw(d1, S1));
        W(r + 1, d1);
      }
      return false;
    }
    case 47: {  // stmw
      e(addx_uxtw(T3, MEM, ea_d(ra, simm)));
      for (int r = rs; r < 32; r += 2) {
        const u32 off = 4 * (u32)(r - rs);
        e(revw(S0, R(r, T1)));
        if (r == 31) {
          e(strw_at(S0, T3, off));
          break;
        }
        e(revw(S1, R(r + 1, T2)));
        e(stpw_at(S0, S1, T3, off));
      }
      return false;
    }

    // -- floating point loads and stores --
    case 48:    // lfs
    case 49: {  // lfsu
      const bool update = op == 49;
      load_single(rd, ea_d(ra, simm, update));
      if (update) W(ra, T0);
      rejoin();
      return false;
    }
    case 50:    // lfd
    case 51: {  // lfdu
      const bool update = op == 51;
      load_double(rd, ea_d(ra, simm, update));
      if (update) W(ra, T0);
      return false;
    }
    case 52:    // stfs
    case 53: {  // stfsu
      const bool update = op == 53;
      store_single(rs, ea_d(ra, simm, update));
      if (update) W(ra, T0);
      rejoin();
      return false;
    }
    case 54:    // stfd
    case 55: {  // stfdu
      const bool update = op == 55;
      store_double(rs, ea_d(ra, simm, update));
      if (update) W(ra, T0);
      return false;
    }

    case 59:
      return op59(insn);
    case 63:
      return op63(insn);
    case 4:  // AltiVec
      if (!vector_native(insn)) vector(insn, g.t_altivec);
      return false;
    default:
      fallback(true);
      return true;
  }
}

bool Translator::op19(u32 insn) {
  const u32 xo = (insn >> 1) & 0x3FF;
  const u32 bt = (insn >> 21) & 31, ba = (insn >> 16) & 31, bb = (insn >> 11) & 31;
  switch (xo) {
    case 0: {  // mcrf
      const u32 crfd = (insn >> 23) & 7, crfs = (insn >> 18) & 7;
      e(ubfxw(S0, CRREG, 28 - 4 * crfs, 4));
      e(bfiw(CRREG, S0, 28 - 4 * crfd, 4));
      return false;
    }
    case 16:     // bclr
    case 528: {  // bcctr
      // Without a link, the condition first: straight after a compare it
      // reads the host's flags (conditions()), which loading the target
      // would come between. With one, the old LR is read before it changes.
      if (xo == 528 && (insn & 1) && (bt & 0x14) == 0x14 && returns_on() && conts_on()) {
        e(andw_i(T0, load_ctr(T0), mask32(0xFFFFFFFCu)));
        imm(T1, pc_ + 4);
        store_state(T1, OFF(lr));
        return call_indirect(T0, T1);
      }
      std::vector<Fix> skips;
      if (!(insn & 1)) skips = conditions(bt, ba, xo == 16);
      if (xo == 16) {
        if (lr_reg_ >= 0 && map_[lr_reg_] >= 0 && !(insn & 1)) {
          e(movw(T0, map_[lr_reg_]));
        } else {
          load_state(T0, OFF(lr));
        }
      } else if (const int c = load_ctr(T0); c != T0) {
        e(movw(T0, c));
      }
      if (insn & 1) {
        imm(T1, pc_ + 4);
        store_state(T1, OFF(lr));
        skips = conditions(bt, ba, xo == 16);
      }
      e(andw_i(T0, T0, mask32(0xFFFFFFFCu)));
      if (xo == 16 && !(insn & 1) && returns_on()) {
        returns(T0);
      } else {
        indirect(T0);
      }
      for (const Fix& f : skips) bind(f);
      return skips.empty();
    }
    case 33:
    case 129:
    case 193:
    case 225:
    case 257:
    case 289:
    case 417:
    case 449: {  // the logic on single CR bits
      if (bt == ba && ba == bb && (xo == 193 || xo == 289)) {
        // One bit cleared or set: how the compilers flag whether a call
        // with a variable argument list passes any floating point.
        if (xo == 193) {
          and_imm(CRREG, CRREG, ~(1u << (31 - bt)));
        } else {
          or_imm(CRREG, CRREG, 1u << (31 - bt));
        }
        return false;
      }
      e(ubfxw(T0, CRREG, 31 - ba, 1));
      e(ubfxw(T1, CRREG, 31 - bb, 1));
      switch (xo) {
        case 33: e(orrw(T0, T0, T1)); e(mvnw(T0, T0)); break;   // crnor
        case 129: e(bicw(T0, T0, T1)); break;                   // crandc
        case 193: e(eorw(T0, T0, T1)); break;                   // crxor
        case 225: e(andw(T0, T0, T1)); e(mvnw(T0, T0)); break;  // crnand
        case 257: e(andw(T0, T0, T1)); break;                   // crand
        case 289: e(eonw(T0, T0, T1)); break;                   // creqv
        case 417: e(ornw(T0, T0, T1)); break;                   // crorc
        default: e(orrw(T0, T0, T1)); break;                    // cror
      }
      e(bfiw(CRREG, T0, 31 - bt, 1));
      return false;
    }
    case 150:  // isync
      return false;
    default:
      fallback(true);
      return true;
  }
}

bool Translator::op31(u32 insn) {
  const u32 xo = (insn >> 1) & 0x3FF;
  const int rd = (insn >> 21) & 31, ra = (insn >> 16) & 31, rb = (insn >> 11) & 31;
  const int rs = rd;
  const bool rc = insn & 1;
  const u32 crfd = (insn >> 23) & 7;

  // rA = rS op rB; `word` is given the three host registers
  auto logic = [&](u32 (*word)(int, int, int), bool invert) {
    const int s = R(rs, T0), b = R(rb, T1), d = D(ra, T0);
    e(word(d, s, b));
    if (invert) e(mvnw(d, d));
    W(ra, d);
    if (rc) record(d);
    return false;
  };
  // rA = op rS
  auto unary = [&](u32 (*word)(int, int)) {
    const int s = R(rs, T0), d = D(ra, T0);
    e(word(d, s));
    W(ra, d);
    if (rc) record(d);
    return false;
  };
  // rD = rA op rB, the add and subtract family, with the carry in or out
  auto sum = [&](u32 (*word)(int, int, int), bool takes_carry, bool gives_carry) {
    if (takes_carry) carry_in();  // first: it disturbs nothing the operands need
    const int a = R(ra, T0), b = R(rb, T1), d = D(rd, T0);
    e(word(d, a, b));
    W(rd, d);
    if (gives_carry) carry_out();
    if (rc) record(d);
    return false;
  };
  auto sum1 = [&](u32 (*word)(int, int), bool takes_carry, bool gives_carry) {
    if (takes_carry) carry_in();
    const int a = R(ra, T0), d = D(rd, T0);
    e(word(d, a));
    W(rd, d);
    if (gives_carry) carry_out();
    if (rc) record(d);
    return false;
  };
  // loads and stores with the address from two registers
  auto load = [&](int size, bool update, bool sign, bool reversed) {
    const int ea = ea_x(ra, rb, update);
    const int d = D(rd, T1);
    if (size == 4) {
      e(ldrw_idx(d, MEM, ea));
      if (!reversed) e(revw(d, d));
    } else if (size == 2) {
      e(ldrh_idx(d, MEM, ea));
      if (!reversed) e(rev16w(d, d));
      if (sign) e(sxthw(d, d));
    } else {
      load8(d, ea);
    }
    W(rd, d);
    if (update) W(ra, T0);
    return false;
  };
  auto store = [&](int size, bool update, bool reversed) {
    const int ea = ea_x(ra, rb, update);
    const int v = R(rs, T2);
    if (size == 4) {
      if (reversed) {
        e(strw_idx(v, MEM, ea));
      } else {
        store32(v, ea);
      }
    } else if (size == 2) {
      if (reversed) {
        e(strh_idx(v, MEM, ea));
      } else {
        store16(v, ea);
      }
    } else {
      store8(v, ea);
    }
    if (update) W(ra, T0);
    return false;
  };

  switch (xo) {
    case 0:     // cmp
    case 32: {  // cmpl
      const int a = R(ra, T0), b = R(rb, T1);
      e(cmpw(a, b));
      crf(crfd, xo == 0, true);
      return false;
    }

    case 266: return sum([](int d, int a, int b) { return addw(d, a, b); }, false, false);   // add
    case 40: return sum([](int d, int a, int b) { return subw(d, b, a); }, false, false);    // subf
    case 104: return sum1([](int d, int a) { return negw(d, a); }, false, false);            // neg
    case 10: return sum([](int d, int a, int b) { return addsw(d, a, b); }, false, true);    // addc
    case 8: return sum([](int d, int a, int b) { return subsw(d, b, a); }, false, true);     // subfc
    case 138: return sum([](int d, int a, int b) { return adcsw(d, a, b); }, true, true);    // adde
    case 136: return sum([](int d, int a, int b) { return sbcsw(d, b, a); }, true, true);    // subfe
    case 202: return sum1([](int d, int a) { return adcsw(d, a, ZR); }, true, true);         // addze
    case 200: return sum1([](int d, int a) { return sbcsw(d, ZR, a); }, true, true);         // subfze
    case 235: return sum([](int d, int a, int b) { return mulw(d, a, b); }, false, false);   // mullw
    case 459: return sum([](int d, int a, int b) { return udivw(d, a, b); }, false, false);  // divwu: 0 for a zero divisor on both
    case 491: {  // divw. A bad divide (by 0, or the most negative number by -1)
                 // gives what a G4 does, as the interpreter: 0 or -1 by the sign.
      const int a = R(ra, T0), b = R(rb, T1), d = D(rd, T0);
      e(sdivw(S0, a, b));
      e(asrw_i(S1, a, 31));
      e(cmpw_i(b, 0));
      e(cselw(S0, S1, S0, EQ));
      e(addsw_i(ZR, b, 1));               // by -1,
      e(ccmpw(S0, a, 0, EQ));             // and the answer is a itself: 0 or the overflow
      e(cselw(d, S1, S0, EQ));
      W(rd, d);
      if (rc) record(d);
      return false;
    }
    case 792: {  // sraw: done in 64 bits, where a count of 32 to 63 still shifts
      const int s = R(rs, T0), n = R(rb, T1), d = D(ra, T0);
      e(sxtw(T3, s));
      e(andw_i(T2, n, mask32(63)));
      e(asrvx(S0, T3, T2));
      if (!ca_dead(pc_ + 4)) {
        // The carry: a negative value that loses one bits.
        e(lslvx(S1, S0, T2));
        e(cmpx(S1, T3));
        e(csetw(S1, NE));
        e(andw_lsr(S1, S1, T3, 31));
        load_state(T2, OFF(xer));
        e(bfiw(T2, S1, 29, 1));
        store_state(T2, OFF(xer));
      }
      e(movw(d, S0));
      W(ra, d);
      if (rc) record(d);
      return false;
    }
    case 75:     // mulhw
    case 11: {   // mulhwu
      const int a = R(ra, T0), b = R(rb, T1);
      e(xo == 75 ? smull(T0, a, b) : umull(T0, a, b));
      e(lsrx_i(T0, T0, 32));
      W(rd, T0);
      if (rc) record(T0);
      return false;
    }

    case 28: return logic([](int d, int s, int b) { return andw(d, s, b); }, false);   // and
    case 60: return logic([](int d, int s, int b) { return bicw(d, s, b); }, false);   // andc
    case 444:  // or, which is also how a register is copied
      if (rs == rb) {
        const int s = R(rs, T0);
        W(ra, s);
        if (rc) record(s);
        return false;
      }
      return logic([](int d, int s, int b) { return orrw(d, s, b); }, false);
    case 412: return logic([](int d, int s, int b) { return ornw(d, s, b); }, false);  // orc
    case 316: return logic([](int d, int s, int b) { return eorw(d, s, b); }, false);  // xor
    case 476: return logic([](int d, int s, int b) { return andw(d, s, b); }, true);   // nand
    case 124: return logic([](int d, int s, int b) { return orrw(d, s, b); }, true);   // nor
    case 284: return logic([](int d, int s, int b) { return eonw(d, s, b); }, false);  // eqv
    case 954: return unary([](int d, int s) { return sxtbw(d, s); });                  // extsb
    case 922: return unary([](int d, int s) { return sxthw(d, s); });                  // extsh
    case 26: return unary([](int d, int s) { return clzw(d, s); });                    // cntlzw

    case 24:     // slw
    case 536: {  // srw: a count of 32 or more gives 0, which the host's doesn't
      const int s = R(rs, T0), n = R(rb, T1), d = D(ra, T0);
      e(xo == 24 ? lslvw(T2, s, n) : lsrvw(T2, s, n));
      e(tstw_i(n, mask32(32)));
      e(cselw(d, ZR, T2, NE));
      W(ra, d);
      if (rc) record(d);
      return false;
    }
    case 824: {  // srawi
      const u32 n = (u32)rb;
      const int s = R(rs, T0), d = D(ra, T0);
      const bool dead = ca_dead(pc_ + 4);
      if (n == 0) {
        if (!dead) {
          load_state(S1, OFF(xer));
          e(andw_i(S1, S1, mask32(~kXerCA)));
          store_state(S1, OFF(xer));
        }
        W(ra, s);
        if (rc) record(s);
        return false;
      }
      if (!dead) {  // the carry: a negative value that loses one bits
        e(tstw_i(s, mask32((1u << n) - 1)));
        e(csetw(S0, NE));
        e(andw_lsr(S0, S0, s, 31));
        load_state(S1, OFF(xer));
        e(bfiw(S1, S0, 29, 1));
        store_state(S1, OFF(xer));
      }
      e(asrw_i(d, s, n));
      W(ra, d);
      if (rc) record(d);
      return false;
    }

    case 19:  // mfcr
      W(rd, CRREG);
      return false;
    case 144: {  // mtcrf
      const u32 crm = (insn >> 12) & 0xFF;
      u32 mask = 0;
      for (int i = 0; i < 8; i++) {
        if (crm & (0x80u >> i)) mask |= 0xF0000000u >> (4 * i);
      }
      const int s = R(rs, T0);
      if (mask == 0xFFFFFFFFu) {
        e(movw(CRREG, s));
      } else {
        and_imm(T1, s, mask);
        and_imm(CRREG, CRREG, ~mask);
        e(orrw(CRREG, CRREG, T1));
      }
      return false;
    }
    case 339: {  // mfspr
      const u32 spr = ((insn >> 16) & 0x1F) | ((insn >> 6) & 0x3E0);
      u32 from = 0;
      switch (spr) {
        case 1: from = OFF(xer); break;
        case 8: from = OFF(lr); break;
        case 9: from = OFF(ctr); break;
        case 256: from = OFF(vrsave); break;
        case 259: from = OFF(sprg3); break;
        default:  // the clock, or one that isn't there
          fallback(false);
          return false;
      }
      const int d = D(rd, T0);
      if (spr == 8 && lr_known_) {
        imm(d, lr_value_);  // just set by `bcl 20,31,$+4`: no load of what was just stored
      } else {
        load_state(d, from);
      }
      W(rd, d);
      return false;
    }
    case 467: {  // mtspr
      const u32 spr = ((insn >> 16) & 0x1F) | ((insn >> 6) & 0x3E0);
      if (spr != 1 && spr != 8 && spr != 9 && spr != 256) {
        fallback(false);
        return false;
      }
      if (spr == 1 && !g.so_mode.load(std::memory_order_relaxed)) {
        fallback(false);  // it may set summary overflow: see so_seen
        return false;
      }
      const int s = R(rs, T0);
      if (spr == 1) {
        and_imm(T1, s, 0xE000007Fu);
        store_state(T1, OFF(xer));
      } else {
        store_state(s, spr == 8 ? OFF(lr) : spr == 9 ? OFF(ctr) : OFF(vrsave));
        if (spr == 9 && map_[rs] >= 0) ctr_reg_ = rs;
        if (spr == 8 && map_[rs] >= 0) lr_reg_ = rs;
      }
      return false;
    }

    case 23: return load(4, false, false, false);   // lwzx
    case 55: return load(4, true, false, false);    // lwzux
    case 87: return load(1, false, false, false);   // lbzx
    case 119: return load(1, true, false, false);   // lbzux
    case 279: return load(2, false, false, false);  // lhzx
    case 311: return load(2, true, false, false);   // lhzux
    case 343: return load(2, false, true, false);   // lhax
    case 375: return load(2, true, true, false);    // lhaux
    case 534: return load(4, false, false, true);   // lwbrx
    case 790: return load(2, false, false, true);   // lhbrx
    case 151: return store(4, false, false);        // stwx
    case 183: return store(4, true, false);         // stwux
    case 215: return store(1, false, false);        // stbx
    case 247: return store(1, true, false);         // stbux
    case 407: return store(2, false, false);        // sthx
    case 439: return store(2, true, false);         // sthux
    case 662: return store(4, false, true);         // stwbrx
    case 918: return store(2, false, true);         // sthbrx

    // -- ordering: the host orders memory no more strictly than PowerPC, so
    // the guest's barriers are needed as they are (an unlock is `sync` then
    // a store) --
    case 598:  // sync, lwsync
      e(dmb_ish());
      return false;
    case 854:  // eieio: stores before, before stores after
      e(dmb_ishst());
      return false;
    // -- hints about caches: nothing to do --
    case 54:
    case 86:
    case 246:
    case 278:
    case 342:
    case 374:
    case 822:
      return false;
    case 982: {  // icbi: the guest has changed code at this address
      settle();
      e(movw(S1, ea_x(ra, rb)));
      swap_out();
      call(g.t_icbi);
      forget_all();
      imm(S0, pc_ + 4);
      jump(g.t_lookup);
      return true;
    }
    case 1014: {  // dcbz: 32 bytes of zeroes
      const int ea = ea_x(ra, rb);
      e(andw_i(T0, ea, mask32(0xFFFFFFE0u)));
      for (int i = 0; i < 4; i++) {
        e(strx_idx(ZR, MEM, T0));
        if (i < 3) e(addw_i(T0, T0, 8));
      }
      return false;
    }

    // -- floating point loads and stores, indexed --
    case 535:  // lfsx
      load_single(rd, ea_x(ra, rb));
      rejoin();
      return false;
    case 599:  // lfdx
      load_double(rd, ea_x(ra, rb));
      return false;
    case 663:  // stfsx
      store_single(rs, ea_x(ra, rb));
      rejoin();
      return false;
    case 727:  // stfdx
      store_double(rs, ea_x(ra, rb));
      return false;
    // The update forms (ra = 0 is invalid for them: left to the interpreter).
    // The DSP code in QuickTime's audio converters walks arrays with these.
    case 567:  // lfsux
      if (!ra) { fallback(false); return false; }
      load_single(rd, ea_x(ra, rb, true));
      W(ra, T0);
      rejoin();
      return false;
    case 631:  // lfdux
      if (!ra) { fallback(false); return false; }
      load_double(rd, ea_x(ra, rb, true));
      W(ra, T0);
      return false;
    case 695:  // stfsux
      if (!ra) { fallback(false); return false; }
      store_single(rs, ea_x(ra, rb, true));
      W(ra, T0);
      rejoin();
      return false;
    case 759:  // stfdux
      if (!ra) { fallback(false); return false; }
      store_double(rs, ea_x(ra, rb, true));
      W(ra, T0);
      return false;
    case 983: {  // stfiwx
      const int ea = ea_x(ra, rb);
      fpr_bits(S0, rs);
      store32(S0, ea);
      return false;
    }

    // -- AltiVec loads, stores and shift patterns --
    case 6:
    case 38:
    case 7:
    case 39:
    case 71:
    case 103:
    case 359:
    case 135:
    case 167:
    case 199:
    case 231:
    case 487:
      if (!vector_memory_native(insn)) vector(insn, g.t_altivec_mem);
      return false;

    // Everything else this group has: the forms that record overflow, the
    // atomic pair, string moves, the clock. None goes anywhere but the next
    // instruction, unless it traps, which the interpreter then reports.
    default:
      fallback(false);
      return false;
  }
}

bool Translator::op59(u32 insn) {  // single precision arithmetic
  const int fd = (insn >> 21) & 31, fa = (insn >> 16) & 31, fb = (insn >> 11) & 31, fc = (insn >> 6) & 31;
  if (insn & 1) {
    fallback(false);
    return false;
  }
  switch ((insn >> 1) & 31) {
    case 18: FR(fa, 0); FR(fb, 1); e(fdivd(0, 0, 1)); break;  // fdivs
    case 20: FR(fa, 0); FR(fb, 1); e(fsubd(0, 0, 1)); break;  // fsubs
    case 21: FR(fa, 0); FR(fb, 1); e(faddd(0, 0, 1)); break;  // fadds
    case 22: FR(fb, 0); e(fsqrtd(0, 0)); break;               // fsqrts
    case 25: FR(fa, 0); FR(fc, 1); e(fmuld(0, 0, 1)); break;  // fmuls
    case 28:    // fmsubs
    case 29:    // fmadds
    case 30:    // fnmsubs
    case 31: {  // fnmadds
      // Rounded once, as singles, when all three inputs are singles: the
      // normal case. Anything else (a NaN among them, or a double) is left
      // to the interpreter, which does it the slow way.
      const u32 xo = (insn >> 1) & 31;
      FR(fa, 0);
      FR(fc, 1);
      FR(fb, 2);
      for (int r = 0; r < 3; r++) {
        e(fcvt_sd(3, r));
        e(fcvt_ds(3, 3));
        e(fcmpd(3, r));
        rarely(forward(bcond(NE, 0), 19));
      }
      for (int r = 0; r < 3; r++) e(fcvt_sd(r, r));
      e(xo == 29 || xo == 31 ? fmadds(0, 0, 1, 2) : fnmsubs(0, 0, 1, 2));
      e(fcvt_ds(0, 0));
      if (xo >= 30) {  // negated, but a NaN is left as it is
        e(fcmpd(0, 0));
        e(fnegd(1, 0));
        e(fcselD(0, 0, 1, VS));
      }
      FW(fd, 0);
      rejoin();
      return false;
    }
    default:  // fres
      fallback(false);
      return false;
  }
  round_single(0);
  FW(fd, 0);
  return false;
}

bool Translator::op63(u32 insn) {  // double precision arithmetic, and the rest
  const int fd = (insn >> 21) & 31, fa = (insn >> 16) & 31, fb = (insn >> 11) & 31, fc = (insn >> 6) & 31;
  if (insn & 1) {
    fallback(false);
    return false;
  }
  switch ((insn >> 1) & 31) {
    case 18: FR(fa, 0); FR(fb, 1); e(fdivd(0, 0, 1)); FW(fd, 0); return false;  // fdiv
    case 20: FR(fa, 0); FR(fb, 1); e(fsubd(0, 0, 1)); FW(fd, 0); return false;  // fsub
    case 21: FR(fa, 0); FR(fb, 1); e(faddd(0, 0, 1)); FW(fd, 0); return false;  // fadd
    case 22: FR(fb, 0); e(fsqrtd(0, 0)); FW(fd, 0); return false;               // fsqrt
    case 23:  // fsel: fC if fA >= 0, else fB
      FR(fa, 0);
      FR(fc, 1);
      FR(fb, 2);
      e(fcmpd_zero(0));
      e(fcselD(0, 1, 2, GE));
      FW(fd, 0);
      return false;
    case 25: FR(fa, 0); FR(fc, 1); e(fmuld(0, 0, 1)); FW(fd, 0); return false;  // fmul
    case 29:  // fmadd: fA * fC + fB, rounded once
      FR(fa, 0);
      FR(fc, 1);
      FR(fb, 2);
      e(fmaddd(0, 0, 1, 2));
      FW(fd, 0);
      return false;
    case 28:  // fmsub: fA * fC - fB
      FR(fa, 0);
      FR(fc, 1);
      FR(fb, 2);
      e(fnmsubd(0, 0, 1, 2));
      FW(fd, 0);
      return false;
    case 31:    // fnmadd
    case 30: {  // fnmsub: the same two, negated, but a NaN is left as it is
      FR(fa, 0);
      FR(fc, 1);
      FR(fb, 2);
      e(((insn >> 1) & 31) == 31 ? fmaddd(0, 0, 1, 2) : fnmsubd(0, 0, 1, 2));
      e(fcmpd(0, 0));
      e(fnegd(1, 0));
      e(fcselD(0, 0, 1, VS));
      FW(fd, 0);
      return false;
    }
    case 26:  // frsqrte
      fallback(false);
      return false;
    default:
      break;
  }
  switch ((insn >> 1) & 0x3FF) {
    case 0:
    case 32: {  // fcmpu, fcmpo
      const u32 crfd = (insn >> 23) & 7;
      FR(fa, 0);
      FR(fb, 1);
      e(fcmpd(0, 1));
      e(movzw(S0, 1));  // unordered, unless one of these holds
      e(movzw(S1, 2));
      e(cselw(S0, S1, S0, EQ));
      e(movzw(S1, 4));
      e(cselw(S0, S1, S0, GT));
      e(movzw(S1, 8));
      e(cselw(S0, S1, S0, MI));
      e(bfiw(CRREG, S0, 28 - 4 * crfd, 4));
      load_state(S1, OFF(fpscr));
      e(bfiw(S1, S0, 12, 4));
      store_state(S1, OFF(fpscr));
      return false;
    }
    case 12:  // frsp
      FR(fb, 0);
      round_single(0);
      FW(fd, 0);
      return false;
    case 15:  // fctiwz: to an integer towards zero; a NaN gives the most negative
      FR(fb, 0);
      e(fcvtzs_wd(S0, 0));
      e(fcmpd(0, 0));
      e(movzw(S1, 0x8000, 1));
      e(cselw(S0, S1, S0, VS));
      e(movzx(S1, 0xFFF8, 3));
      e(orrx(S0, S1, S0));
      fpr_set_bits(fd, S0);
      return false;
    case 40: FR(fb, 0); e(fnegd(0, 0)); FW(fd, 0); return false;                    // fneg
    case 72: FR(fb, 0); FW(fd, 0); return false;                                    // fmr
    case 136: FR(fb, 0); e(fabsd(0, 0)); e(fnegd(0, 0)); FW(fd, 0); return false;   // fnabs
    case 264: FR(fb, 0); e(fabsd(0, 0)); FW(fd, 0); return false;                   // fabs
    case 583:  // mffs
      load_state(S0, OFF(fpscr));
      e(movzx(S1, 0xFFF8, 3));
      e(orrx(S0, S1, S0));
      fpr_set_bits(fd, S0);
      return false;
    case 711: {  // mtfsf
      const u32 fm = (insn >> 17) & 0xFF;
      u32 mask = 0;
      for (int i = 0; i < 8; i++) {
        if (fm & (1u << i)) mask |= 0xFu << (4 * i);
      }
      if (!mask) return false;
      clean(kFpr, (u32)fb);
      load_state(S0, OFF(fpscr));
      e(ldrw_at(T0, ST, fpr_at((u32)fb)));
      e(eorw(T1, S0, T0));
      if (mask & 3) {
        // Changing the rounding mode also changes host thread state.
        e(tstw_i(T1, mask32(3)));
        rarely(forward(bcond(NE, 0), 19));
      }
      if (mask != 0xFFFFFFFFu) {
        imm(S1, mask);
        e(andw(T1, T1, S1));
      }
      e(eorw(S0, S0, T1));
      store_state(S0, OFF(fpscr));
      rejoin();
      return false;
    }
    default:  // conversions that round, and other FPSCR instructions
      fallback(false);
      return false;
  }
}

// ---- keeping blocks ----------------------------------------------------------

void point_site(u32 index, u32 to) {  // with the lock held and writing allowed
  const Site& site = g.sites[index];
  u32* const at = (u32*)(g.base + site.patch);
  const s64 off = (s64)to - (s64)site.patch;
  *at = site.call ? bl(off) : b(off);
  sys_icache_invalidate(at, 4);
  if (site.cond) {  // the conditional branch to that `b`: to the target itself if it reaches
    u32* const cond = (u32*)(g.base + site.cond);
    s64 by = (s64)to - (s64)site.cond;
    if (to == site.stub || by < -(1 << 20) || by >= (1 << 20)) by = (s64)site.patch - (s64)site.cond;
    *cond = (*cond & 0xFF00001Fu) | ((u32)(by / 4) & 0x7FFFF) << 5;
    sys_icache_invalidate(cond, 4);
  }
}

// COCAINE_JIT_DUMP=1c00a000-1c00b000: for working on the translator, each
// block starting in that guest range is written to
// $TMPDIR/cocaine-jit-<pid>.txt: per guest instruction, its address, the
// instruction, then the ARM64 words made for it (the block's cold code last).
void dump_block(const u8* mem, const Block& block) {
  static u32 lo = 0, hi = 0;
  static FILE* out = nullptr;
  static bool read = false;
  if (!read) {
    read = true;
    if (const char* spec = getenv("COCAINE_JIT_DUMP")) {
      if (std::sscanf(spec, "%x-%x", &lo, &hi) == 2) {
        const char* tmp = getenv("TMPDIR");
        char path[1024];
        std::snprintf(path, sizeof path, "%s/cocaine-jit-%d.txt", tmp ? tmp : "/tmp", getpid());
        out = std::fopen(path, "w");
      }
    }
  }
  if (!out || block.pc < lo || block.pc >= hi) return;
  std::fprintf(out, "block %08x (%u instructions)\n", block.pc, block.count);
  for (size_t i = 0; i < block.at.size(); i++) {
    const u32 from = block.at[i], to = i + 1 < block.at.size() ? block.at[i + 1] : block.code_end;
    std::fprintf(out, "  %08x %08x:", block.pc + 4 * (u32)i, __builtin_bswap32(*(const u32*)(mem + block.pc + 4 * i)));
    for (u32 o = from; o < to; o += 4) std::fprintf(out, " %08x", *(const u32*)(g.base + o));
    std::fprintf(out, "\n");
  }
  std::fflush(out);
}

// The block for a guest address, translating it if need be. With the lock held.
Block* block_for(const u8* mem, u32 pc) {
  if (!start()) return nullptr;
  if (const auto it = g.by_pc.find(pc); it != g.by_pc.end()) return &g.blocks[it->second];
  if (g.used + (1u << 16) > kRegionSize) return nullptr;

  const u64 started = __builtin_expect(g_stats.on, 0) ? clock_gettime_nsec_np(CLOCK_MONOTONIC) : 0;
  const u32 index = (u32)g.blocks.size();
  g.blocks.emplace_back();
  Block& block = g.blocks.back();
  const size_t sites_before = g.sites.size();
  bool fits;
  {
    Writing w;
    Translator t(mem, pc);
    fits = t.run(block);
    LoopPlan plan;
    static const bool loops = [] {  // COCAINE_JIT_LOOPS=0: no second translation of loops
      const char* v = getenv("COCAINE_JIT_LOOPS");
      return !(v && *v == '0');
    }();
    static const bool swaps_on = [] {  // COCAINE_JIT_SWAPS=0: no swapped registers
      const char* v = getenv("COCAINE_JIT_SWAPS");
      return !(v && *v == '0');
    }();
    const bool loop = fits && loops && t.loop_plan(plan);
    std::vector<std::pair<u8, u8>> swaps;
    // Only in a loop: elsewhere the swapping at the way in and every way
    // out cost what it saved (and kept taken_branch from being used).
    if (fits && swaps_on && loop) t.swap_plan(swaps);
    if (loop || !swaps.empty()) {
      g.sites.resize(sites_before);
      block = Block{};
      Translator again(mem, pc);
      if (loop) again.use_plan(plan);
      again.use_swaps(swaps);
      fits = again.run(block);
    }
    if (fits) sys_icache_invalidate(g.base + block.code, block.code_end - block.code);
  }
  if (!fits) {
    g.sites.resize(sites_before);
    g.blocks.pop_back();
    return nullptr;
  }
  g.used = (block.code_end + 15) & ~15u;
  g.by_pc[pc] = index;
  g.by_code[block.code] = index;
  const u32 last = pc + 4 * block.count - 1;
  for (u32 page = pc >> 12; page <= last >> 12; page++) g.by_page[page].push_back(index);
  for (const u32 page : block.pages)
    if (page < pc >> 12 || page > last >> 12) g.by_page[page].push_back(index);
  dump_block(mem, block);
  if (__builtin_expect(g_stats.on, 0)) g_stats.translating_ns += clock_gettime_nsec_np(CLOCK_MONOTONIC) - started;
  return &block;
}

inline u64& table_entry(u32 pc) { return g.table[(pc >> 2) & ((1u << kTableBits) - 1)]; }

u8* code_for(const PPCState& s) {
  const u32 pc = s.pc;
  if (g.table) {
    const u64 entry = __atomic_load_n(&table_entry(pc), __ATOMIC_RELAXED);
    if ((u32)(entry >> 32) == pc && (u32)entry) return g.base + (u32)entry;
  }
  std::lock_guard<std::mutex> lk(g.mu);
  const Block* block = block_for(s.mem, pc);
  if (!block) return nullptr;
  __atomic_store_n(&table_entry(pc), (u64)pc << 32 | block->code, __ATOMIC_RELAXED);
  return g.base + block->code;
}

// A jump out of a block has been taken for the first time: make it direct.
void link(const PPCState& s, u32 site) {
  std::lock_guard<std::mutex> lk(g.mu);
  if (site >= g.sites.size()) return;
  Block* block = block_for(s.mem, g.sites[site].target);
  if (!block) return;
  Writing w;
  point_site(site, block->code + (g.sites[site].forward ? 4 : 0));  // past the check (Translator::run)
  block->incoming.push_back(site);
}

bool enabled() {
  static const bool on = [] {
    const char* stats = getenv("COCAINE_JIT_STATS");
    g_stats.on = stats != nullptr;
    // A number of seconds: report then too, for programs that don't end.
    if (stats && atoi(stats) > 1) {
      const int secs = atoi(stats);
      std::thread([secs] {
        sleep((unsigned)secs);
        ppc_jit_report();
      }).detach();
    }
    const char* e = getenv("COCAINE_JIT");
    return !e || atoi(e) != 0;
  }();
  return on;
}

}  // namespace

void ppc_jit_inline_call(u16 id, PPCInlineCall fn) {
  if (id < 64) g_inline[id].store(fn, std::memory_order_relaxed);
}

void ppc_jit_invalidate(u32 addr, u64 size) {
  if (!g.base || !size) return;
  std::lock_guard<std::mutex> lk(g.mu);
  const u64 end = (u64)addr + size - 1;
  Writing w;
  for (u64 page = addr >> 12; page <= end >> 12 && page < (1u << 20); page++) {
    const auto it = g.by_page.find((u32)page);
    if (it == g.by_page.end()) continue;
    for (const u32 index : it->second) {
      Block& block = g.blocks[index];
      if (block.dead) continue;
      block.dead = true;
      if (const auto at = g.by_pc.find(block.pc); at != g.by_pc.end() && at->second == index) {
        g.by_pc.erase(at);
      }
      u64& entry = table_entry(block.pc);
      if ((u32)(entry >> 32) == block.pc && (u32)entry == block.code) {
        __atomic_store_n(&entry, 0, __ATOMIC_RELAXED);
      }
      for (const u32 site : block.incoming) point_site(site, g.sites[site].stub);
      for (const auto& [nop, to] : block.conts) {
        u32* const at = (u32*)(g.base + nop);
        *at = b((s64)to - (s64)nop);
        sys_icache_invalidate(at, 4);
      }
      block.incoming.clear();
    }
    g.by_page.erase(it);
  }
}

bool ppc_jit_fault(const void* context, PPCState& s) {
  const auto* uc = (const ucontext_t*)context;
  if (!uc || !uc->uc_mcontext || !g.base) return false;
  const auto& ss = uc->uc_mcontext->__ss;
  const u8* at = (const u8*)__darwin_arm_thread_state64_get_pc(ss);
  if (at < g.base || at >= g.base + kRegionSize) return false;
  if (!g.mu.try_lock()) return false;  // this is a fault handler: never wait
  bool found = false;
  const u32 offset = (u32)(at - g.base);
  auto it = g.by_code.upper_bound(offset);
  if (it != g.by_code.begin()) {
    const Block& block = g.blocks[(--it)->second];
    if (offset < block.code_end) {
      u32 n = 0;
      while (n + 1 < block.at.size() && block.at[n + 1] <= offset) n++;
      s.pc = block.pc + 4 * n;
      // The registers that were in host registers, as they stood.
      u32 kept[32];
      std::memcpy(kept, s.gpr, sizeof kept);
      for (u32 r = 0; r < 32; r++) {
        if (kMap[r] >= 0) s.gpr[r] = (u32)ss.__x[kMap[r]];
      }
      // A swapped pair: x's host register held m, and x was in the PPCState.
      for (const auto& [m, x] : block.swaps) {
        s.gpr[m] = s.gpr[x];
        s.gpr[x] = kept[x];
      }
      s.cr = (u32)ss.__x[CRREG];
      // A field left unmade for a branch further on: from the host's flags.
      for (const FlagNote& f : block.flag_notes) {
        if (offset < f.from || offset >= f.to) continue;
        const u32 nzcv = ss.__cpsr >> 28;
        const bool n = nzcv & 8, z = nzcv & 4, c = nzcv & 2, v = nzcv & 1;
        const bool lt = f.is_signed ? n != v : !c, gt = !z && !lt;
        const u32 bits = z ? 2u : lt ? 8u : gt ? 4u : 0u;
        const u32 shift = 28 - 4 * f.field;
        s.cr = (s.cr & ~(0xFu << shift)) | bits << shift;
      }
      // And the floating-point and vector ones only the cache had.
      const DirtyNote* note = nullptr;
      for (const DirtyNote& d : block.notes) {
        if (d.offset > offset) break;
        note = &d;
      }
      if (note) {
        const auto& ns = uc->uc_mcontext->__ns;
        for (int i = 0; i < kCacheSize; i++) {
          const u8 k = note->slot[i] >> 5, n = note->slot[i] & 31;
          if (k == 1) std::memcpy(&s.fpr[n].u, &ns.__v[kCacheBase + i], 8);
          if (k == 2) std::memcpy(&s.vr[n], &ns.__v[kCacheBase + i], 16);
        }
        if (note->sat && ns.__v[5] != 0) s.vscr |= 1;
      }
      found = true;
    }
  }
  g.mu.unlock();
  return found;
}

bool ppc_jit_guest_pc(u64 host_pc, u32& guest_pc) {
  const u8* at = (const u8*)host_pc;
  if (!g.base || at < g.base || at >= g.base + kRegionSize) return false;
  if (!g.mu.try_lock()) return false;  // translating: this sample is skipped
  bool found = false;
  const u32 offset = (u32)(at - g.base);
  auto it = g.by_code.upper_bound(offset);
  if (it != g.by_code.begin()) {
    const Block& block = g.blocks[(--it)->second];
    if (offset < block.code_end) {
      u32 n = 0;
      while (n + 1 < block.at.size() && block.at[n + 1] <= offset) n++;
      guest_pc = block.pc + 4 * n;
      found = true;
    }
  }
  g.mu.unlock();
  return found;
}

void ppc_jit_fork_lock(bool take) {
  if (take) {
    g.mu.lock();
    return;
  }
  g.mu.unlock();
  // A forked child's one thread can start out allowed to write translated
  // code and so not to run it, although its parent was the other way round
  // when it forked: seen on macOS 15, whenever the parent thread had last
  // been switched out by the kernel while it was translating. Say again
  // which it is.
  pthread_jit_write_protect_np(1);
}

void ppc_jit_slow_report(FILE* out) {
  std::vector<std::pair<u32, u32>> busiest;
  for (u32 k = 0; k < kSlowKeys; k++) {
    if (const u32 n = g_slow[k].load(std::memory_order_relaxed)) busiest.push_back({n, k});
  }
  std::sort(busiest.rbegin(), busiest.rend());
  std::fprintf(out, "cocaine: instructions handed to the interpreter most often (opcode.extended count):");
  for (size_t i = 0; i < busiest.size() && i < 16; i++)
    std::fprintf(out, " %u.%u %u", busiest[i].second >> 11, busiest[i].second & 0x7FF, busiest[i].first);
  std::fprintf(out, "\n");
}

const u8* g_map_mem = nullptr;  // guest memory, for COCAINE_JIT_MAP
void ppc_jit_report() {
  // COCAINE_JIT_MAP=file, for working on the translator: where each guest
  // instruction's translation is, to put names to a host profile's addresses
  // (lines of host address, guest address, the instruction, ":", the host words).
  if (const char* path = getenv("COCAINE_JIT_MAP"); path && g.base && g_map_mem) {
    if (FILE* f = fopen(path, "w")) {
      std::lock_guard<std::mutex> lk(g.mu);
      for (const Block& b : g.blocks) {
        for (size_t i = 0; i < b.at.size(); i++) {
          const u32 guest = b.pc + 4 * (u32)i, code = b.at[i];
          const u8* w = g_map_mem + guest;
          std::fprintf(f, "%llx %08x %02x %02x %02x %02x :", (unsigned long long)(uintptr_t)(g.base + code), guest,
                       w[0], w[1], w[2], w[3]);
          const u32 to = i + 1 < b.at.size() ? b.at[i + 1] : b.code_end;
          for (u32 k = code; k < to && k < code + 4 * 64; k += 4) std::fprintf(f, " %08x", *(const u32*)(g.base + k));
          std::fprintf(f, "\n");
        }
        std::fprintf(f, "%llx end\n", (unsigned long long)(uintptr_t)(g.base + b.code_end));
      }
      fclose(f);
    }
  }
  if (!g_stats.on) return;
  std::lock_guard<std::mutex> lk(g.mu);
  u64 guest = 0;
  for (const Block& b : g.blocks) guest += b.count;
  std::fprintf(stderr,
               "translator: %zu blocks, %llu guest instructions into %u bytes; left translated code %llu times "
               "to look a block up, %llu for the countdown, %llu to link, %llu for system calls, %llu for host "
               "calls, %llu stopped; %.0f ms translating\n",
               g.blocks.size(), (unsigned long long)guest, g.used, (unsigned long long)g_stats.reasons[kLookup],
               (unsigned long long)g_stats.reasons[kBudget], (unsigned long long)g_stats.reasons[kLink],
               (unsigned long long)g_stats.reasons[kSyscall], (unsigned long long)g_stats.reasons[kHostCall],
               (unsigned long long)g_stats.reasons[kStop], g_stats.translating_ns / 1e6);
  std::vector<std::pair<u64, u32>> order;
  {
    std::lock_guard<std::mutex> slk(g_stats.mu);
    for (const auto& e : g_stats.stepped) order.push_back({e.second, e.first});
  }
  std::sort(order.rbegin(), order.rend());
  for (size_t i = 0; i < order.size() && i < 40; i++) {
    std::fprintf(stderr, "translator:   %10llu by the interpreter: opcode %u.%u\n",
                 (unsigned long long)order[i].first, order[i].second >> 16, order[i].second & 0xFFFF);
  }
}

PPCStop ppc_run(PPCState& s, u64 max_insns) {
  if (!enabled() || ppc_debugging(s)) return ppc_interp(s, max_insns);

  ppc_apply_rounding(s.fpscr);
  // Translated code may run, not be written: once a thread (Writing puts it
  // back, ppc_jit_fork_lock sees to a forked child). Every time cost about
  // 2.5% of a busy thread, which comes back here at each system call.
  static thread_local bool runnable = false;
  if (!runnable) {
    pthread_jit_write_protect_np(1);
    runnable = true;
  }
  s64 budget = (s64)max_insns;
  auto done = [&](PPCStopKind kind, u32 insn) {
    s.icount += max_insns - (u64)(budget > 0 ? budget : 0);
    host_rounding(FE_TONEAREST);  // host code expects the default mode
    return PPCStop{kind, s.pc, insn};
  };
  for (;;) {
    if (budget <= 0) return done(PPCStopKind::Budget, 0);
    // Summary overflow set some other way (the interpreter, a signal's
    // return, a thread's state set): see so_seen.
    if (__builtin_expect(s.xer >> 31, 0) && !g.so_mode.load(std::memory_order_relaxed)) so_seen();
    u8* const code = code_for(s);
    if (!code) {
      // No room for more translations (or none to be had): interpret a while.
      const u64 n = budget < 4096 ? (u64)budget : 4096;
      const u64 before = s.icount;
      const PPCStop st = ppc_interp(s, n);
      budget -= (s64)(s.icount - before);
      s.icount = before;
      if (st.kind != PPCStopKind::Budget) {
        s.icount += max_insns - (u64)(budget > 0 ? budget : 0);
        return st;
      }
      ppc_apply_rounding(s.fpscr);
      continue;
    }
    g_map_mem = s.mem;
    const Ret r = ((Enter)(g.base + g.t_enter))(&s, s.mem, code, budget, g.table);
    budget = r.left;
    if (__builtin_expect(g_stats.on, 0)) __atomic_add_fetch(&g_stats.reasons[r.reason], 1, __ATOMIC_RELAXED);
    switch ((Reason)r.reason) {
      case kLookup:
        break;
      case kBudget:
        return done(PPCStopKind::Budget, 0);
      case kLink:
        link(s, s.jit_arg);
        break;
      case kSyscall:
        return done(PPCStopKind::Syscall, s.jit_arg);
      case kHostCall:
        return done(PPCStopKind::HostCall, s.jit_arg);
      case kStop: {
        const PPCStop st = tl_stop;
        s.icount += max_insns - (u64)(budget > 0 ? budget : 0);
        host_rounding(FE_TONEAREST);
        return st;
      }
    }
  }
}
