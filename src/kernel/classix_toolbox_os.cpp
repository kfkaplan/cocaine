// The Operating System side of Classix's InterfaceLib: time and atomics,
// queues and the Time Manager, Gestalt, processes, the scrap, the Device,
// Display and CFM odds and ends. Each answers as Mac OS 8/9 did on a desktop
// Power Mac, using Leopard's clock and Classix's own managers underneath.

#include "kernel/classix_toolbox_internal.h"
#include "kernel/classix_display.h"
#include "kernel/classix_fragments.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

using namespace classix_tb;

namespace {
int16_t s(uint32_t value) { return static_cast<int16_t>(value); }
uint32_t arg(int16_t value) { return static_cast<uint32_t>(static_cast<int32_t>(value)); }
void answer(State* st, int16_t error) { st->r3 = err(error); }

constexpr uint32_t kUppA1 = 0x0000B802;          // register-based, A1 = argument
constexpr uint32_t kUppPascal1 = 0x000000C0;     // pascal void (long)
constexpr uint32_t kUppGestalt = 0x000003E0;     // pascal OSErr (OSType, long*)

uint64_t now_ns() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

uint64_t read64(Globals* g, uint32_t a) { return uint64_t{r32(g, a)} << 32 | r32(g, a + 4); }
void write64(Globals* g, uint32_t a, uint64_t v) {
  if (!valid(g, a, 8)) return;
  w32(g, a, static_cast<uint32_t>(v >> 32));
  w32(g, a + 4, static_cast<uint32_t>(v));
}
uint64_t pair(uint32_t high, uint32_t low) { return uint64_t{high} << 32 | low; }

// A Duration is milliseconds when positive, microseconds when negative.
uint64_t duration_ns(int32_t duration) {
  if (duration > 0) return uint64_t(duration) * 1000000u;
  if (duration < 0) return uint64_t(-int64_t(duration)) * 1000u;
  return 0;
}
int32_t ns_duration(uint64_t ns) {
  if (!ns) return 0;
  const uint64_t us = ns / 1000u;
  if (us <= 0x7FFFFFFFu) return -static_cast<int32_t>(us ? us : 1);
  const uint64_t ms = ns / 1000000u;
  return ms >= 0x7FFFFFFFu ? 0x7FFFFFFF : static_cast<int32_t>(ms);
}
}  // namespace

// ---- Time (absolute time is nanoseconds of host uptime) --------------------------
//
// AbsoluteTime and Nanoseconds are 8-byte structs: returned through a hidden
// pointer in r3, passed in register pairs.

CLASSIX_TOOLBOX(UpTime) { write64(globals, state->r3, now_ns()); }
CLASSIX_TOOLBOX(AbsoluteToNanoseconds) { write64(globals, state->r3, pair(state->r4, state->r5)); }
CLASSIX_TOOLBOX(NanosecondsToAbsolute) { write64(globals, state->r3, pair(state->r4, state->r5)); }
CLASSIX_TOOLBOX(AbsoluteToDuration) {
  state->r3 = static_cast<uint32_t>(ns_duration(pair(state->r3, state->r4)));
}
CLASSIX_TOOLBOX(NanosecondsToDuration) {
  state->r3 = static_cast<uint32_t>(ns_duration(pair(state->r3, state->r4)));
}
CLASSIX_TOOLBOX(DurationToAbsolute) {
  write64(globals, state->r3, duration_ns(static_cast<int32_t>(state->r4)));
}
CLASSIX_TOOLBOX(DurationToNanoseconds) {
  write64(globals, state->r3, duration_ns(static_cast<int32_t>(state->r4)));
}
CLASSIX_TOOLBOX(AddAbsoluteToAbsolute) {
  write64(globals, state->r3, pair(state->r4, state->r5) + pair(state->r6, state->r7));
}
CLASSIX_TOOLBOX(SubAbsoluteFromAbsolute) {
  write64(globals, state->r3, pair(state->r4, state->r5) - pair(state->r6, state->r7));
}
CLASSIX_TOOLBOX(AddNanosecondsToAbsolute) {
  write64(globals, state->r3, pair(state->r4, state->r5) + pair(state->r6, state->r7));
}
CLASSIX_TOOLBOX(SubNanosecondsFromAbsolute) {
  write64(globals, state->r3, pair(state->r6, state->r7) - pair(state->r4, state->r5));
}
CLASSIX_TOOLBOX(AddDurationToAbsolute) {
  write64(globals, state->r3,
          pair(state->r5, state->r6) + duration_ns(static_cast<int32_t>(state->r4)));
}
CLASSIX_TOOLBOX(SubDurationFromAbsolute) {
  write64(globals, state->r3,
          pair(state->r5, state->r6) - duration_ns(static_cast<int32_t>(state->r4)));
}
CLASSIX_TOOLBOX(AbsoluteDeltaToNanoseconds) {
  const uint64_t left = pair(state->r4, state->r5), right = pair(state->r6, state->r7);
  write64(globals, state->r3, left > right ? left - right : 0);
}
CLASSIX_TOOLBOX(AbsoluteDeltaToDuration) {
  const uint64_t left = pair(state->r3, state->r4), right = pair(state->r5, state->r6);
  state->r3 = static_cast<uint32_t>(left > right ? ns_duration(left - right) : 0);
}
// GetTimeBaseInfo(&minDelta, &absToNsNum, &absToNsDenom, &procToAbsNum, &procToAbsDenom)
CLASSIX_TOOLBOX(GetTimeBaseInfo) {
  for (uint32_t out : {state->r3, state->r4, state->r5, state->r6, state->r7})
    if (valid(globals, out, 4)) w32(globals, out, 1);
}

// ---- Atomic operations and bit twiddling -----------------------------------------
//
// Each returns the value before the change. The guest runs on one host thread
// at a time, so plain reads and writes are atomic with respect to it.

namespace {
template <unsigned size>
uint32_t load(Globals* g, uint32_t a) {
  return size == 1 ? r8(g, a) : size == 2 ? r16(g, a) : r32(g, a);
}
template <unsigned size>
void store(Globals* g, uint32_t a, uint32_t v) {
  if (size == 1) w8(g, a, static_cast<uint8_t>(v));
  else if (size == 2) w16(g, a, static_cast<uint16_t>(v));
  else w32(g, a, v);
}
template <unsigned size>
uint32_t extend(uint32_t v) {
  if (size == 1) return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(v)));
  if (size == 2) return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v)));
  return v;
}
enum class Op { Add, And, Or, Xor };
template <unsigned size, Op op, bool is_signed>
void atomic(Globals* g, State* st, uint32_t value, uint32_t address) {
  if (!valid(g, address, size)) {
    st->r3 = 0;
    return;
  }
  const uint32_t old = load<size>(g, address);
  uint32_t next = old;
  switch (op) {
    case Op::Add: next = old + value; break;
    case Op::And: next = old & value; break;
    case Op::Or: next = old | value; break;
    case Op::Xor: next = old ^ value; break;
  }
  store<size>(g, address, next);
  st->r3 = is_signed ? extend<size>(old) : old;
}

// 68k bit numbering: bit 0 is the high bit of the first byte.
bool bit(Globals* g, uint32_t address, uint32_t number, int change) {
  const uint32_t at = address + number / 8;
  if (!valid(g, at)) return false;
  const uint8_t mask = static_cast<uint8_t>(0x80 >> (number % 8));
  const uint8_t byte = r8(g, at);
  if (change > 0) w8(g, at, byte | mask);
  else if (change < 0) w8(g, at, byte & ~mask);
  return byte & mask;
}
}  // namespace

#define CLASSIX_ATOMIC(name, size, op, is_signed) \
  CLASSIX_TOOLBOX(name) { atomic<size, op, is_signed>(globals, state, state->r3, state->r4); }
CLASSIX_ATOMIC(AddAtomic, 4, Op::Add, true)
CLASSIX_ATOMIC(AddAtomic16, 2, Op::Add, true)
CLASSIX_ATOMIC(AddAtomic8, 1, Op::Add, true)
CLASSIX_ATOMIC(BitAndAtomic, 4, Op::And, false)
CLASSIX_ATOMIC(BitAndAtomic16, 2, Op::And, false)
CLASSIX_ATOMIC(BitAndAtomic8, 1, Op::And, false)
CLASSIX_ATOMIC(BitOrAtomic, 4, Op::Or, false)
CLASSIX_ATOMIC(BitOrAtomic16, 2, Op::Or, false)
CLASSIX_ATOMIC(BitOrAtomic8, 1, Op::Or, false)
CLASSIX_ATOMIC(BitXorAtomic, 4, Op::Xor, false)
CLASSIX_ATOMIC(BitXorAtomic16, 2, Op::Xor, false)
CLASSIX_ATOMIC(BitXorAtomic8, 1, Op::Xor, false)
#undef CLASSIX_ATOMIC
CLASSIX_TOOLBOX(IncrementAtomic) { atomic<4, Op::Add, true>(globals, state, 1, state->r3); }
CLASSIX_TOOLBOX(IncrementAtomic16) { atomic<2, Op::Add, true>(globals, state, 1, state->r3); }
CLASSIX_TOOLBOX(IncrementAtomic8) { atomic<1, Op::Add, true>(globals, state, 1, state->r3); }
CLASSIX_TOOLBOX(DecrementAtomic) { atomic<4, Op::Add, true>(globals, state, ~0u, state->r3); }
CLASSIX_TOOLBOX(DecrementAtomic16) { atomic<2, Op::Add, true>(globals, state, ~0u, state->r3); }
CLASSIX_TOOLBOX(DecrementAtomic8) { atomic<1, Op::Add, true>(globals, state, ~0u, state->r3); }
// CompareAndSwap(oldValue, newValue, address): true if it swapped.
CLASSIX_TOOLBOX(CompareAndSwap) {
  const bool swap = valid(globals, state->r5, 4) && r32(globals, state->r5) == state->r3;
  if (swap) w32(globals, state->r5, state->r4);
  state->r3 = swap;
}
// TestAndSet/TestAndClear(bitNumber, startAddress); BitTst/BitSet/BitClr(bytePtr, bitNum).
CLASSIX_TOOLBOX(TestAndSet) { state->r3 = bit(globals, state->r4, state->r3, 1); }
CLASSIX_TOOLBOX(TestAndClear) { state->r3 = bit(globals, state->r4, state->r3, -1); }
CLASSIX_TOOLBOX(BitTst) { state->r3 = bit(globals, state->r3, state->r4, 0); }
CLASSIX_TOOLBOX(BitSet) { bit(globals, state->r3, state->r4, 1); }
CLASSIX_TOOLBOX(BitClr) { bit(globals, state->r3, state->r4, -1); }

// ---- Operating System queues ----------------------------------------------------
//
// QHdr: qFlags (2), qHead (4), qTail (4); every element starts with qLink.

namespace {
constexpr int16_t kQErr = -1;

void enqueue(Globals* g, uint32_t element, uint32_t header) {
  if (!valid(g, element, 4) || !valid(g, header, 10)) return;
  w32(g, element, 0);
  const uint32_t tail = r32(g, header + 6);
  if (tail && valid(g, tail, 4)) w32(g, tail, element);
  else w32(g, header + 2, element);
  w32(g, header + 6, element);
}

int16_t dequeue(Globals* g, uint32_t element, uint32_t header) {
  if (!valid(g, header, 10)) return kQErr;
  uint32_t previous = 0, current = r32(g, header + 2);
  for (unsigned guard = 0; current && guard < 100000; ++guard) {
    if (!valid(g, current, 4)) break;
    const uint32_t next = r32(g, current);
    if (current == element) {
      if (previous) w32(g, previous, next);
      else w32(g, header + 2, next);
      if (r32(g, header + 6) == element) w32(g, header + 6, previous);
      w32(g, element, 0);
      return 0;
    }
    previous = current;
    current = next;
  }
  return kQErr;
}
}  // namespace

CLASSIX_TOOLBOX(Enqueue) { enqueue(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(Dequeue) { answer(state, dequeue(globals, state->r3, state->r4)); }

// ---- Time Manager, deferred tasks and notifications --------------------------------
//
// TMTask: qLink, qType (high bit set while primed), tmAddr at 6, tmCount at 10,
// tmWakeUp at 14. Tasks run from the VBL pump (the Event Manager's calls), as
// interrupt-time code: never inside the call that primed them.

namespace {
struct Timer {
  bool extended = false;
  bool primed = false;
  uint64_t due = 0;
};
struct Pending {
  uint32_t procedure, proc_info, argument;
};
struct TimeState {
  std::mutex mutex;
  std::map<uint32_t, Timer> timers;
  std::vector<Pending> pending;  // deferred tasks and notification responses
  uint32_t running = 0;          // the task whose routine is running
  uint64_t running_due = 0;
};
TimeState& times() {
  static TimeState state;
  return state;
}

void set_active(Globals* g, uint32_t task, bool active) {
  if (!valid(g, task, 6)) return;
  const uint16_t type = r16(g, task + 4);
  w16(g, task + 4, active ? (type | 0x8000) : (type & 0x7FFF));
}

void install(Globals* g, uint32_t task, bool extended) {
  if (!valid(g, task, 14)) return;
  auto& t = times();
  std::lock_guard lock(t.mutex);
  t.timers[task] = Timer{extended, false, 0};
  set_active(g, task, false);
  if (extended && valid(g, task, 18)) w32(g, task + 14, 0);
}

void prime(Globals* g, uint32_t task, int32_t count) {
  auto& t = times();
  std::lock_guard lock(t.mutex);
  auto found = t.timers.find(task);
  if (found == t.timers.end()) return;
  // An extended task primed again from its own routine counts from when it
  // was due, so periodic tasks don't drift.
  const uint64_t base = found->second.extended && t.running == task ? t.running_due : now_ns();
  found->second.due = base + duration_ns(count);
  found->second.primed = true;
  set_active(g, task, true);
}

void remove(Globals* g, uint32_t task) {
  auto& t = times();
  std::lock_guard lock(t.mutex);
  auto found = t.timers.find(task);
  if (found == t.timers.end()) return;
  // tmCount gets the time left, in negative microseconds.
  int32_t left = 0;
  if (found->second.primed) {
    const uint64_t now = now_ns();
    if (found->second.due > now) {
      const uint64_t us = (found->second.due - now) / 1000u;
      left = -static_cast<int32_t>(std::min<uint64_t>(std::max<uint64_t>(us, 1), 0x7FFFFFFF));
    }
  }
  if (valid(g, task, 14)) w32(g, task + 10, static_cast<uint32_t>(left));
  set_active(g, task, false);
  t.timers.erase(found);
}
}  // namespace

void classix_toolbox_service_timers(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& t = times();
  for (unsigned round = 0; round < 64; ++round) {
    uint32_t task = 0, procedure = 0, proc_info = 0, argument = 0;
    uint64_t due = 0;
    {
      std::lock_guard lock(t.mutex);
      const uint64_t now = now_ns();
      if (!t.pending.empty()) {
        const Pending next = t.pending.front();
        t.pending.erase(t.pending.begin());
        procedure = next.procedure;
        proc_info = next.proc_info;
        argument = next.argument;
      } else {
        for (auto& [address, timer] : t.timers)
          if (timer.primed && timer.due <= now && (!task || timer.due < due)) {
            task = address;
            due = timer.due;
          }
        if (!task) return;
        auto& timer = t.timers[task];
        timer.primed = false;
        set_active(globals, task, false);
        if (!valid(globals, task, 14)) continue;
        w32(globals, task + 10, 0);
        if (timer.extended && valid(globals, task, 18)) w32(globals, task + 14, static_cast<uint32_t>(due / 1000000u));
        procedure = r32(globals, task + 6);
        proc_info = kUppA1;
        argument = task;
      }
    }
    if (!procedure) continue;
    {
      std::lock_guard lock(t.mutex);
      t.running = task;
      t.running_due = due;
    }
    classix_toolbox_call_guest(globals, state, procedure, proc_info, {argument});
    std::lock_guard lock(t.mutex);
    t.running = 0;
  }
}

bool classix_toolbox_timers_pending(InterfaceLib::Globals*) {
  auto& t = times();
  std::lock_guard lock(t.mutex);
  if (!t.pending.empty()) return true;
  for (const auto& [address, timer] : t.timers)
    if (timer.primed) return true;
  return false;
}

CLASSIX_TOOLBOX(InsTime) { install(globals, state->r3, false); }
CLASSIX_TOOLBOX(InsXTime) { install(globals, state->r3, true); }
CLASSIX_TOOLBOX(PrimeTime) { prime(globals, state->r3, static_cast<int32_t>(state->r4)); }
CLASSIX_TOOLBOX(RmvTime) { remove(globals, state->r3); }
CLASSIX_TOOLBOX(InstallTimeTask) {
  install(globals, state->r3, false);
  answer(state, 0);
}
CLASSIX_TOOLBOX(InstallXTimeTask) {
  install(globals, state->r3, true);
  answer(state, 0);
}
CLASSIX_TOOLBOX(PrimeTimeTask) {
  prime(globals, state->r3, static_cast<int32_t>(state->r4));
  answer(state, 0);
}
CLASSIX_TOOLBOX(RemoveTimeTask) {
  remove(globals, state->r3);
  answer(state, 0);
}

// DTInstall(task): dtAddr at 8 runs with A1 = dtParam (at 12) once interrupts end.
CLASSIX_TOOLBOX(DTInstall) {
  if (!valid(globals, state->r3, 16)) return answer(state, kParamErr);
  auto& t = times();
  std::lock_guard lock(t.mutex);
  t.pending.push_back({r32(globals, state->r3 + 8), kUppA1, r32(globals, state->r3 + 12)});
  answer(state, 0);
}

// NMInstall(NMRec*): nmSound at 20 (-1 = the system beep), nmStr at 24, nmResp at 28
// (-1 = remove the request at once). The message goes to the session log.
CLASSIX_TOOLBOX(NMInstall) {
  const uint32_t request = state->r3;
  if (!valid(globals, request, 36)) return answer(state, kParamErr);
  if (const uint32_t text = r32(globals, request + 24); valid(globals, text))
    std::fprintf(stderr, "Classix notification: %s\n", pstring(globals, text).c_str());
  const uint32_t sound = r32(globals, request + 20);
  if (sound == 0xFFFFFFFF) call(InterfaceLib_SysBeep, globals, state, {30});
  else if (sound && deref(globals, sound)) call(InterfaceLib_SndPlay, globals, state, {0, sound, 0});
  const uint32_t response = r32(globals, request + 28);
  if (response && response != 0xFFFFFFFF) {
    auto& t = times();
    std::lock_guard lock(t.mutex);
    t.pending.push_back({response, kUppPascal1, request});
  }
  answer(state, 0);
}
CLASSIX_TOOLBOX(NMRemove) {
  auto& t = times();
  std::lock_guard lock(t.mutex);
  t.pending.erase(std::remove_if(t.pending.begin(), t.pending.end(),
                                 [&](const Pending& p) {
                                   return p.proc_info == kUppPascal1 && p.argument == state->r3;
                                 }),
                  t.pending.end());
  answer(state, 0);
}

// ---- Gestalt ---------------------------------------------------------------------
//
// Selectors the program installs or changes; everything else is Classix's
// own table. A replaced built-in selector's "old procedure" is Gestalt
// itself, which answers from the table while that procedure is running.

namespace {
constexpr int16_t kGestaltUndefSelectorErr = -5551;
constexpr int16_t kGestaltDupSelectorErr = -5552;
constexpr uint32_t kGestaltQuickdrawVersion = 0x71642020;  // 'qd  '
constexpr uint32_t kGestaltQuickdrawFeatures = 0x71647277; // 'qdrw'
constexpr int32_t kClassixQuickdrawVersion = 0x0220;       // Color QuickDraw 1.2
constexpr uint32_t kClassixQuickdrawFeatures = 0x3;        // color and deep GWorlds
bool builtin_quickdraw_gestalt(uint32_t selector, uint32_t& value) {
  if (selector == kGestaltQuickdrawVersion) value = kClassixQuickdrawVersion;
  else if (selector == kGestaltQuickdrawFeatures) value = kClassixQuickdrawFeatures;
  else return false;
  return true;
}
struct GestaltEntry {
  enum Kind { Value, Procedure, Deleted } kind;
  uint32_t data;
};
std::map<uint32_t, GestaltEntry>& gestalt_table() {
  static std::map<uint32_t, GestaltEntry> table;
  return table;
}
thread_local std::vector<uint32_t> gestalt_running;

bool gestalt_exists(Globals* g, uint32_t selector) {
  const auto found = gestalt_table().find(selector);
  if (found != gestalt_table().end()) return found->second.kind != GestaltEntry::Deleted;
  uint32_t builtin = 0;
  if (builtin_quickdraw_gestalt(selector, builtin)) return true;
  int32_t value = 0;
  return g->managers.Gestalt().GetValue(selector, value);
}
}  // namespace

bool classix_toolbox_gestalt(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const uint32_t selector = state->r3, response = state->r4;
  const auto found = gestalt_table().find(selector);
  uint32_t builtin = 0;
  if (found == gestalt_table().end()) {
    if (!builtin_quickdraw_gestalt(selector, builtin)) return false;
    out32(globals, response, builtin);
    answer(state, 0);
    return true;
  }
  if (std::find(gestalt_running.begin(), gestalt_running.end(), selector) != gestalt_running.end()) {
    if (builtin_quickdraw_gestalt(selector, builtin)) {
      out32(globals, response, builtin);
      answer(state, 0);
      return true;
    }
    return false;
  }
  switch (found->second.kind) {
    case GestaltEntry::Deleted:
      answer(state, kGestaltUndefSelectorErr);
      return true;
    case GestaltEntry::Value:
      out32(globals, response, found->second.data);
      answer(state, 0);
      return true;
    case GestaltEntry::Procedure: {
      gestalt_running.push_back(selector);
      const uint32_t result = classix_toolbox_call_guest(globals, state, found->second.data,
                                                         kUppGestalt, {selector, response});
      gestalt_running.pop_back();
      answer(state, s(result));
      return true;
    }
  }
  return false;
}

// NewGestalt(selector, proc); ReplaceGestalt(selector, proc, &oldProc)
CLASSIX_TOOLBOX(NewGestalt) {
  if (gestalt_exists(globals, state->r3)) return answer(state, kGestaltDupSelectorErr);
  gestalt_table()[state->r3] = {GestaltEntry::Procedure, state->r4};
  answer(state, 0);
}
CLASSIX_TOOLBOX(ReplaceGestalt) {
  if (!gestalt_exists(globals, state->r3)) return answer(state, kGestaltUndefSelectorErr);
  auto& table = gestalt_table();
  const auto found = table.find(state->r3);
  const uint32_t old = found != table.end() && found->second.kind == GestaltEntry::Procedure
                           ? found->second.data
                           : classix_toolbox_vector(globals, "Gestalt");
  out32(globals, state->r5, old);
  table[state->r3] = {GestaltEntry::Procedure, state->r4};
  answer(state, 0);
}
CLASSIX_TOOLBOX(NewGestaltValue) {
  if (gestalt_exists(globals, state->r3)) return answer(state, kGestaltDupSelectorErr);
  gestalt_table()[state->r3] = {GestaltEntry::Value, state->r4};
  answer(state, 0);
}
CLASSIX_TOOLBOX(ReplaceGestaltValue) {
  if (!gestalt_exists(globals, state->r3)) return answer(state, kGestaltUndefSelectorErr);
  gestalt_table()[state->r3] = {GestaltEntry::Value, state->r4};
  answer(state, 0);
}
CLASSIX_TOOLBOX(SetGestaltValue) {
  gestalt_table()[state->r3] = {GestaltEntry::Value, state->r4};
  answer(state, 0);
}
CLASSIX_TOOLBOX(DeleteGestaltValue) {
  if (!gestalt_exists(globals, state->r3)) return answer(state, kGestaltUndefSelectorErr);
  gestalt_table()[state->r3] = {GestaltEntry::Deleted, 0};
  answer(state, 0);
}

// ---- Process Manager -------------------------------------------------------------
//
// One process: this program. Others (the Finder, other apps) can't be seen or
// launched from inside Classix.

namespace {
constexpr int16_t kProcNotFound = -600;
constexpr uint32_t kOurProcess = 0x00002000;  // low word of our serial number
constexpr uint32_t kCurrentProcess = 2;

bool ours(Globals* g, uint32_t psn) {
  if (!valid(g, psn, 8) || r32(g, psn)) return false;
  const uint32_t low = r32(g, psn + 4);
  return low == kOurProcess || low == kCurrentProcess;
}
void write_psn(Globals* g, uint32_t psn, uint32_t low) {
  if (!valid(g, psn, 8)) return;
  w32(g, psn, 0);
  w32(g, psn + 4, low);
}
}  // namespace

CLASSIX_TOOLBOX(GetCurrentProcess) {
  write_psn(globals, state->r3, kOurProcess);
  answer(state, 0);
}
CLASSIX_TOOLBOX(GetFrontProcess) {
  write_psn(globals, state->r3, kOurProcess);
  answer(state, 0);
}
CLASSIX_TOOLBOX(GetNextProcess) {
  const uint32_t psn = state->r3;
  if (!valid(globals, psn, 8)) return answer(state, kParamErr);
  if (r32(globals, psn) == 0 && r32(globals, psn + 4) == 0) {
    write_psn(globals, psn, kOurProcess);
    return answer(state, 0);
  }
  write_psn(globals, psn, 0);
  answer(state, kProcNotFound);
}
CLASSIX_TOOLBOX(SameProcess) {
  const bool a = ours(globals, state->r3), b = ours(globals, state->r4);
  if (!a || !b) {
    if (valid(globals, state->r5)) w8(globals, state->r5, 0);
    return answer(state, a || b ? 0 : kProcNotFound);
  }
  if (valid(globals, state->r5)) w8(globals, state->r5, 1);
  answer(state, 0);
}
CLASSIX_TOOLBOX(SetFrontProcess) { answer(state, ours(globals, state->r3) ? 0 : kProcNotFound); }
CLASSIX_TOOLBOX(WakeUpProcess) { answer(state, ours(globals, state->r3) ? 0 : kProcNotFound); }

// ProcessInfoRec: length 0, name* 4, number 8, type 16, signature 20, mode 24,
// location 28, size 32, freeMem 36, launcher 40, launchDate 48, activeTime 52, appSpec* 56.
CLASSIX_TOOLBOX(GetProcessInformation) {
  const uint32_t info = state->r4;
  if (!ours(globals, state->r3)) return answer(state, kProcNotFound);
  if (!valid(globals, info, 60)) return answer(state, kParamErr);
  const uint32_t name_out = r32(globals, info + 4), spec_out = r32(globals, info + 56);
  std::memset(ptr(globals, info + 8), 0, 52);
  const std::string name = pstring(globals, 0x910);
  if (valid(globals, name_out, 32)) write_pascal(globals, name_out, name, 31);
  write_psn(globals, info + 8, kOurProcess);
  w32(globals, info + 16, 0x4150504Cu);
  w32(globals, info + 20, 0x3F3F3F3Fu);
  uint32_t mode = 0x5880, size = 0x00400000;  // can background, suspend/resume, 32-bit clean
  const uint32_t size_resource = call(InterfaceLib_GetResource, globals, state, {0x53495A45u, arg(-1)});
  if (const uint32_t data = deref(globals, size_resource); valid(globals, data, 10)) {
    mode = r16(globals, data);
    size = r32(globals, data + 2);
  }
  w32(globals, info + 24, mode);
  w32(globals, info + 32, size);
  w32(globals, info + 36, call(InterfaceLib_FreeMem, globals, state));
  w32(globals, info + 52, call(InterfaceLib_TickCount, globals, state));
  Scratch spec(globals, 70), name_string(globals, 64);
  write_pascal(globals, name_string.address(), name, 63);
  if (!name.empty() &&
      s(call(InterfaceLib_FSMakeFSSpec, globals, state, {0, 0, name_string.address(), spec.address()})) == 0) {
    Scratch finfo(globals, 16);
    if (s(call(InterfaceLib_FSpGetFInfo, globals, state, {spec.address(), finfo.address()})) == 0)
      w32(globals, info + 20, r32(globals, finfo.address() + 4));
    if (valid(globals, spec_out, 70)) std::memcpy(ptr(globals, spec_out), spec.data(), 70);
  }
  w32(globals, info + 56, spec_out);
  answer(state, 0);
}

// ---- Scrap Manager ---------------------------------------------------------------
//
// The desk scrap is this program's own, kept as the Mac kept it: low memory's
// ScrapStuff at 0x960 (size, handle, count, state, name) pointing at a handle
// of (type, length, data padded to even) entries.

namespace {
constexpr uint32_t kScrapStuff = 0x960;
constexpr int16_t kNoTypeErr = -102;

uint32_t scrap_handle(Globals* g, State* st) {
  uint32_t handle = low_memory_get(g, kScrapStuff + 4, 4);
  if (!handle || !deref(g, handle)) {
    handle = new_handle(g, st, 0);
    low_memory_set(g, kScrapStuff + 4, handle, 4);
    low_memory_set(g, kScrapStuff, 0, 4);
    low_memory_set(g, kScrapStuff + 10, 1, 2);  // loaded in memory
  }
  return handle;
}

// Finds `type` in the scrap: its data offset and length.
bool scrap_find(Globals* g, State* st, uint32_t type, uint32_t& offset, uint32_t& length) {
  const uint32_t handle = scrap_handle(g, st);
  const uint32_t size = std::min(handle_size(g, st, handle), low_memory_get(g, kScrapStuff, 4));
  const uint32_t data = deref(g, handle);
  for (uint32_t at = 0; at + 8 <= size;) {
    const uint32_t entry_type = r32(g, data + at), entry_length = r32(g, data + at + 4);
    if (entry_length > size - at - 8) break;
    if (entry_type == type) {
      offset = at + 8;
      length = entry_length;
      return true;
    }
    at += 8 + ((entry_length + 1) & ~1u);
  }
  return false;
}
}  // namespace

CLASSIX_TOOLBOX(InfoScrap) {
  scrap_handle(globals, state);
  state->r3 = kScrapStuff;
}
CLASSIX_TOOLBOX(LoadScrap) {
  scrap_handle(globals, state);
  state->r3 = 0;
}
CLASSIX_TOOLBOX(UnloadScrap) { state->r3 = 0; }
CLASSIX_TOOLBOX(ZeroScrap) {
  const uint32_t handle = scrap_handle(globals, state);
  set_handle_size(globals, state, handle, 0);
  low_memory_set(globals, kScrapStuff, 0, 4);
  low_memory_set(globals, kScrapStuff + 8, low_memory_get(globals, kScrapStuff + 8, 2) + 1, 2);
  state->r3 = 0;
}
// PutScrap(length, type, source)
CLASSIX_TOOLBOX(PutScrap) {
  const uint32_t length = state->r3, type = state->r4, source = state->r5;
  if (static_cast<int32_t>(length) < 0 || (length && !valid(globals, source, length)))
    return answer(state, kParamErr);
  const uint32_t handle = scrap_handle(globals, state);
  const uint32_t used = low_memory_get(globals, kScrapStuff, 4);
  const uint32_t padded = (length + 1) & ~1u;
  if (set_handle_size(globals, state, handle, used + 8 + padded)) return answer(state, kMemFullErr);
  const uint32_t at = deref(globals, handle) + used;
  w32(globals, at, type);
  w32(globals, at + 4, length);
  if (length) std::memmove(ptr(globals, at + 8), ptr(globals, source), length);
  if (padded != length) w8(globals, at + 8 + length, 0);
  low_memory_set(globals, kScrapStuff, used + 8 + padded, 4);
  state->r3 = 0;
}
// GetScrap(destination, type, &offset): the length, or noTypeErr.
CLASSIX_TOOLBOX(GetScrap) {
  const uint32_t destination = state->r3, type = state->r4;
  uint32_t offset = 0, length = 0;
  if (!scrap_find(globals, state, type, offset, length)) return answer(state, kNoTypeErr);
  out32(globals, state->r5, offset);
  if (destination) {
    if (set_handle_size(globals, state, destination, length)) return answer(state, kMemFullErr);
    const uint32_t source = deref(globals, scrap_handle(globals, state)) + offset;
    if (length) std::memmove(ptr(globals, deref(globals, destination)), ptr(globals, source), length);
  }
  state->r3 = length;
}

// ---- Operating System utilities -------------------------------------------------

CLASSIX_TOOLBOX(GetSysPPtr) { state->r3 = 0x1F8; }
CLASSIX_TOOLBOX(WriteParam) { answer(state, 0); }
CLASSIX_TOOLBOX(IsMetric) {
  // The Mac's own region setting.
  const char* locale = std::getenv("LANG");
  state->r3 = !(locale && std::strncmp(locale, "en_US", 5) == 0);
}
CLASSIX_TOOLBOX(MakeDataExecutable) {}
CLASSIX_TOOLBOX(FlushCodeCacheRange) { answer(state, 0); }
// MachineLocation: latitude, longitude (Fract), then gmtDelta with the
// daylight-saving flag in its high byte.
CLASSIX_TOOLBOX(ReadLocation) {
  if (!valid(globals, state->r3, 12)) return;
  std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  w32(globals, state->r3, 0);
  w32(globals, state->r3 + 4, 0);
  const uint32_t delta = static_cast<uint32_t>(local.tm_gmtoff) & 0x00FFFFFF;
  w32(globals, state->r3 + 8, delta | (local.tm_isdst > 0 ? 0x80000000u : 0));
}
CLASSIX_TOOLBOX(WriteLocation) {}
// A5 means nothing to PowerPC code; the low-memory CurrentA5 keeps whatever
// the program sets.
CLASSIX_TOOLBOX(SetA5) {
  const uint32_t old = low_memory_get(globals, 0x904, 4);
  low_memory_set(globals, 0x904, state->r3, 4);
  state->r3 = old;
}
CLASSIX_TOOLBOX(SetCurrentA5) { state->r3 = low_memory_get(globals, 0x904, 4); }
CLASSIX_TOOLBOX(SysError) {
  std::fprintf(stderr, "Classix: SysError %d\n", static_cast<int>(s(state->r3)));
  call(InterfaceLib_ExitToShell, globals, state);
}

namespace {
uint32_t exception_handler = 0;
void debug(Globals* g, const char* what, const std::string& text) {
  std::fprintf(stderr, "Classix: %s%s%s (continuing)\n", what, text.empty() ? "" : ": ", text.c_str());
  (void)g;
}
}  // namespace
CLASSIX_TOOLBOX(InstallExceptionHandler) {
  const uint32_t old = exception_handler;
  exception_handler = state->r3;
  state->r3 = old;
}
CLASSIX_TOOLBOX(Debugger) { debug(globals, "Debugger", {}); }
CLASSIX_TOOLBOX(Debugger68k) { debug(globals, "Debugger", {}); }
CLASSIX_TOOLBOX(SysBreak) { debug(globals, "SysBreak", {}); }
CLASSIX_TOOLBOX(DebugStr) { debug(globals, "DebugStr", pstring(globals, state->r3)); }
CLASSIX_TOOLBOX(DebugStr68k) { debug(globals, "DebugStr", pstring(globals, state->r3)); }
CLASSIX_TOOLBOX(SysBreakStr) { debug(globals, "SysBreakStr", pstring(globals, state->r3)); }
CLASSIX_TOOLBOX(SysBreakFunc) { debug(globals, "SysBreakFunc", pstring(globals, state->r3)); }
CLASSIX_TOOLBOX(debugstr) { debug(globals, "DebugStr", c_string(globals, state->r3)); }

// ---- Vertical retrace, trap patches and Mixed Mode -------------------------------

CLASSIX_TOOLBOX(GetVBLQHdr) { state->r3 = 0x160; }
CLASSIX_TOOLBOX(AttachVBL) { answer(state, 0); }
CLASSIX_TOOLBOX(DoVBLTask) { answer(state, 0); }
// SlotVInstall/SlotVRemove(task, slot): there is one screen; its VBL is the system's.
CLASSIX_TOOLBOX(SlotVInstall) { state->r3 = call(InterfaceLib_VInstall, globals, state, {state->r3}); }
CLASSIX_TOOLBOX(SlotVRemove) { state->r3 = call(InterfaceLib_VRemove, globals, state, {state->r3}); }
// OS traps: PowerPC code calls InterfaceLib directly, so the table only has to
// remember patches. An unpatched OS trap reads as 0, never as _Unimplemented,
// so TrapAvailable-style checks see every OS trap as present.
namespace {
uint32_t& os_trap(Globals* g, uint32_t trap) {
  static std::map<Globals*, std::unordered_map<uint16_t, uint32_t>> traps;
  return traps[g][trap & 0xFF];
}
uint32_t os_trap_address(Globals* g, MachineState*, uint32_t trap) { return os_trap(g, trap); }
}  // namespace

CLASSIX_TOOLBOX(GetOSTrapAddress) { state->r3 = os_trap_address(globals, state, state->r3); }
CLASSIX_TOOLBOX(SetOSTrapAddress) { os_trap(globals, state->r4) = state->r3; }
CLASSIX_TOOLBOX(GetTrapVector) {
  const uint32_t trap = state->r3;
  if (trap & 0x0800) InterfaceLib_GetToolboxTrapAddress(globals, state);
  else state->r3 = os_trap_address(globals, state, trap);
}
// NewFatRoutineDescriptor(m68kProc, powerPCProc, procInfo): the PowerPC half runs here.
CLASSIX_TOOLBOX(NewFatRoutineDescriptor) {
  state->r3 = call(InterfaceLib_NewRoutineDescriptor, globals, state, {state->r4, state->r5, 1});
}
CLASSIX_TOOLBOX(CallOSTrapUniversalProc) { InterfaceLib_CallUniversalProc(globals, state); }

// ---- Code Fragment Manager -------------------------------------------------------

CLASSIX_TOOLBOX(GetSharedLibrary) { classix_get_shared_library(globals, state); }
CLASSIX_TOOLBOX(FindSymbol) { classix_find_symbol(globals, state); }
CLASSIX_TOOLBOX(CountSymbols) { classix_count_symbols(globals, state); }
CLASSIX_TOOLBOX(GetIndSymbol) { classix_get_ind_symbol(globals, state); }

// ---- Display Manager ---------------------------------------------------------------
//
// One display (ID 1): the main device. Mirroring is unavailable.

namespace {
constexpr int16_t kDMGenErr = -6220;
constexpr int16_t kDMMirroringBlocked = -6223;
constexpr int16_t kDMDriverNotDisplayMgrAwareErr = -6228;
void write_bool(Globals* g, uint32_t address, bool value) {
  if (valid(g, address)) w8(g, address, value);
}
}  // namespace

CLASSIX_TOOLBOX(DMGetFirstScreenDevice) { state->r3 = call(InterfaceLib_GetMainDevice, globals, state); }
CLASSIX_TOOLBOX(DMGetNextScreenDevice) {
  state->r3 = call(InterfaceLib_GetNextDevice, globals, state, {state->r3});
}
CLASSIX_TOOLBOX(DMGetGDeviceByDisplayID) {
  const bool main = state->r3 == 1 || state->r5;
  out32(globals, state->r4, main ? call(InterfaceLib_GetMainDevice, globals, state) : 0);
  answer(state, main ? 0 : kDMGenErr);
}
CLASSIX_TOOLBOX(DMGetDisplayIDByGDevice) {
  out32(globals, state->r4, 1);
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMGetDeskRegion) {
  out32(globals, state->r3, call(InterfaceLib_GetGrayRgn, globals, state));
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMIsMirroringOn) {
  write_bool(globals, state->r3, false);
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMQDIsMirroringCapable) {
  write_bool(globals, state->r3, false);
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMCanMirrorNow) {
  write_bool(globals, state->r3, false);
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMGetNextMirroredDevice) {
  out32(globals, state->r4, 0);
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMMirrorDevices) { answer(state, kDMMirroringBlocked); }
CLASSIX_TOOLBOX(DMUnmirrorDevice) { answer(state, kDMMirroringBlocked); }
CLASSIX_TOOLBOX(DMBlockMirroring) { answer(state, 0); }
CLASSIX_TOOLBOX(DMUnblockMirroring) { answer(state, 0); }
CLASSIX_TOOLBOX(DMBeginConfigureDisplays) {
  out32(globals, state->r3, 0);
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMEndConfigureDisplays) { answer(state, 0); }
CLASSIX_TOOLBOX(DMRegisterNotifyProc) { answer(state, 0); }
CLASSIX_TOOLBOX(DMRemoveNotifyProc) { answer(state, 0); }
CLASSIX_TOOLBOX(DMGetDisplayMgrA5World) {
  out32(globals, state->r3, low_memory_get(globals, 0x904, 4));
  answer(state, 0);
}
// DMCheckDisplayMode(device, mode, depth, &switchFlags, reserved, &modeOk)
CLASSIX_TOOLBOX(DMCheckDisplayMode) {
  if (!valid(globals, state->r6, 4) || !valid(globals, state->r8)) {
    answer(state, kParamErr);
    return;
  }
  const bool main = state->r3 == call(InterfaceLib_GetMainDevice, globals, state);
  out32(globals, state->r6, 0);
  write_bool(globals, state->r8,
             main && classix_display_supports_mode(globals, state->r4, state->r5));
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMSetDisplayMode) {
  if (!valid(globals, state->r5, 4) || state->r6 != 0) {
    answer(state, kParamErr);
    return;
  }
  const int16_t result = classix_display_set_mode(
      globals, state, state->r3, state->r4, r32(globals, state->r5), state->r5);
  if (result == 0) w32(globals, state->r5, 0x83);
  answer(state, result);
}
CLASSIX_TOOLBOX(DMSetMainDisplay) { answer(state, 0); }
CLASSIX_TOOLBOX(DMMoveDisplay) { answer(state, kDMGenErr); }
CLASSIX_TOOLBOX(DMDrawDesktopRect) { answer(state, 0); }
CLASSIX_TOOLBOX(DMDrawDesktopRegion) { answer(state, 0); }

// ---- Disks, desktop bus and cursor devices: none to see ---------------------------

CLASSIX_TOOLBOX(GetDrvQHdr) { state->r3 = 0x308; }
CLASSIX_TOOLBOX(DriveStatus) { answer(state, -56); }  // nsDrvErr
CLASSIX_TOOLBOX(DiskEject) { answer(state, -56); }
CLASSIX_TOOLBOX(AddDrive) {}
CLASSIX_TOOLBOX(SetTagBuffer) { answer(state, 0); }
CLASSIX_TOOLBOX(CountADBs) { state->r3 = 0; }
CLASSIX_TOOLBOX(GetIndADB) { state->r3 = arg(-1); }
CLASSIX_TOOLBOX(ADBReInit) {}
CLASSIX_TOOLBOX(CrsrDevNextDevice) {
  out32(globals, state->r3, 0);
  answer(state, 0);
}

// ---- Power, start-up and shut-down ----------------------------------------------

CLASSIX_TOOLBOX(GetCPUSpeed) { state->r3 = 400; }
CLASSIX_TOOLBOX(DisableIdle) {}
CLASSIX_TOOLBOX(EnableIdle) {}
CLASSIX_TOOLBOX(IdleUpdate) { state->r3 = call(InterfaceLib_TickCount, globals, state); }
CLASSIX_TOOLBOX(SleepQInstall) {}
CLASSIX_TOOLBOX(SleepQRemove) {}
CLASSIX_TOOLBOX(GetDefaultStartup) {}
CLASSIX_TOOLBOX(SetDefaultStartup) {}
CLASSIX_TOOLBOX(GetVideoDefault) {}
CLASSIX_TOOLBOX(SetVideoDefault) {}
CLASSIX_TOOLBOX(GetOSDefault) {}
CLASSIX_TOOLBOX(SetOSDefault) {}
CLASSIX_TOOLBOX(GetTimeout) { out16(globals, state->r3, 0); }
CLASSIX_TOOLBOX(SetTimeout) {}
CLASSIX_TOOLBOX(InstallExtensionNotificationProc) { answer(state, 0); }
CLASSIX_TOOLBOX(RemoveExtensionNotificationProc) { answer(state, 0); }
CLASSIX_TOOLBOX(InstallExtensionTableHandlerProc) { answer(state, 0); }
CLASSIX_TOOLBOX(RemoveExtensionTableHandlerProc) { answer(state, 0); }
CLASSIX_TOOLBOX(ShutDwnInstall) {}
CLASSIX_TOOLBOX(ShutDwnRemove) {}
// Shutting the Mac down ends this program, which is all of the Mac it has.
CLASSIX_TOOLBOX(ShutDwnPower) { call(InterfaceLib_ExitToShell, globals, state); }
CLASSIX_TOOLBOX(ShutDwnStart) { call(InterfaceLib_ExitToShell, globals, state); }

// ---- Apple Event special handlers ---------------------------------------------------

CLASSIX_TOOLBOX(AEInstallSpecialHandler) { answer(state, 0); }
CLASSIX_TOOLBOX(AERemoveSpecialHandler) { answer(state, 0); }
CLASSIX_TOOLBOX(AEGetSpecialHandler) {
  out32(globals, state->r4, 0);
  answer(state, -1717);  // errAEHandlerNotFound
}
CLASSIX_TOOLBOX(AEManagerInfo) {
  out32(globals, state->r4, 0);
  answer(state, 0);
}

// ---- Event Manager extras ----------------------------------------------------------

CLASSIX_TOOLBOX(GetCaretTime) { state->r3 = low_memory_get(globals, 0x2F4, 4); }
CLASSIX_TOOLBOX(GetDblTime) { state->r3 = low_memory_get(globals, 0x2F0, 4); }
CLASSIX_TOOLBOX(GetEvQHdr) { state->r3 = 0x14A; }
CLASSIX_TOOLBOX(SetEventMask) { low_memory_set(globals, 0x144, state->r3, 2); }
CLASSIX_TOOLBOX(GetOSEvent) {
  state->r3 = call(InterfaceLib_GetNextEvent, globals, state, {state->r3, state->r4});
}
CLASSIX_TOOLBOX(OSEventAvail) {
  state->r3 = call(InterfaceLib_EventAvail, globals, state, {state->r3, state->r4});
}
// PPostEvent(eventCode, eventMsg, &qEl): the queue element isn't visible.
CLASSIX_TOOLBOX(PPostEvent) {
  const uint32_t element = state->r5;
  state->r3 = call(InterfaceLib_PostEvent, globals, state, {state->r3, state->r4});
  out32(globals, element, 0);
}
CLASSIX_TOOLBOX(SystemEvent) { state->r3 = 0; }
CLASSIX_TOOLBOX(WaitMouseUp) { state->r3 = call(InterfaceLib_StillDown, globals, state); }
CLASSIX_TOOLBOX(KeyScript) {}
// IsCmdChar(event, test): a key event with Command down whose character is `test`.
CLASSIX_TOOLBOX(IsCmdChar) {
  const uint32_t event = state->r3;
  const int test = static_cast<uint8_t>(state->r4);
  if (!valid(globals, event, 16)) return void(state->r3 = 0);
  const uint16_t what = r16(globals, event);
  const bool key = what >= 3 && what <= 5;
  const bool command = r16(globals, event + 14) & 0x0100;
  const int character = r8(globals, event + 5);
  state->r3 = key && command && std::tolower(character) == std::tolower(test);
}
// KeyTranslate(KCHR, keycode | modifiers << 8, &deadState): the character in
// the low byte. KCHR: version, 256 modifier-to-table bytes, table count, tables
// of 128 characters. Dead keys aren't composed.
CLASSIX_TOOLBOX(KeyTranslate) {
  const uint32_t kchr = state->r3;
  const uint16_t code = static_cast<uint16_t>(state->r4);
  out32(globals, state->r5, 0);
  if (!valid(globals, kchr, 260)) return void(state->r3 = 0);
  const uint8_t table = r8(globals, kchr + 2 + (code >> 8));
  const uint16_t tables = r16(globals, kchr + 258);
  const uint32_t at = kchr + 260 + uint32_t{table} * 128 + (code & 0x7F);
  state->r3 = table < tables && valid(globals, at) ? r8(globals, at) : 0;
}

// ---- Sound Manager utilities -------------------------------------------------------

namespace {
constexpr int16_t kBadFormat = -206;
constexpr int16_t kSiNoSoundInHardware = -220;
constexpr int16_t kSiBadSoundInDevice = -221;
constexpr int16_t kSiBadRefNum = -229;
constexpr uint32_t kFullVolume = 0x01000100;
uint32_t output_volume = kFullVolume, beep_volume = kFullVolume;
int16_t beep_state = 1;

bool uncompressed(uint32_t type) {
  return type == 0 || type == 0x4E4F4E45u /* NONE */ || type == 0x72617720u /* raw  */ ||
         type == 0x74776F73u /* twos */;
}

uint32_t frames_for(uint32_t type, uint32_t bytes, uint32_t channels, uint32_t bits) {
  channels = std::max(channels, 1u);
  switch (type) {
    case 0x4D414333u: return bytes * 3 / channels;          // MAC3: 2 bytes per 6 samples
    case 0x4D414336u: return bytes * 6 / channels;          // MAC6: 1 byte per 6 samples
    case 0x696D6134u: return bytes / (34 * channels) * 64;  // ima4: 34-byte packets of 64
    default: return bytes / std::max(1u, channels * std::max(bits, 8u) / 8);
  }
}

// An UnsignedFixed rate as an 80-bit IEEE extended, big-endian.
void write_extended(Globals* g, uint32_t at, uint32_t fixed) {
  std::memset(ptr(g, at), 0, 10);
  if (!fixed) return;
  int exponent = 31;
  uint64_t mantissa = uint64_t{fixed} << 32;
  while (!(mantissa & (uint64_t{1} << 63))) {
    mantissa <<= 1;
    --exponent;
  }
  // fixed is value * 65536, so the binary point sits 16 places further right.
  w16(g, at, static_cast<uint16_t>(16383 + exponent - 16));
  w32(g, at + 2, static_cast<uint32_t>(mantissa >> 32));
  w32(g, at + 6, static_cast<uint32_t>(mantissa));
}
}  // namespace

CLASSIX_TOOLBOX(GetDefaultOutputVolume) {
  out32(globals, state->r3, output_volume);
  answer(state, 0);
}
CLASSIX_TOOLBOX(SetDefaultOutputVolume) {
  output_volume = state->r3;
  answer(state, 0);
}
CLASSIX_TOOLBOX(GetSysBeepVolume) {
  out32(globals, state->r3, beep_volume);
  answer(state, 0);
}
CLASSIX_TOOLBOX(SetSysBeepVolume) {
  beep_volume = state->r3;
  answer(state, 0);
}
CLASSIX_TOOLBOX(SndGetSysBeepState) {
  out16(globals, state->r3, static_cast<uint16_t>(beep_state));
}
CLASSIX_TOOLBOX(SndSetSysBeepState) {
  beep_state = s(state->r3);
  answer(state, 0);
}
CLASSIX_TOOLBOX(MACEVersion) { state->r3 = 0x03008000; }
CLASSIX_TOOLBOX(SPBVersion) { state->r3 = 0x01008000; }

// GetSoundHeaderOffset(sndHandle, &offset): where the sampled sound header is,
// from the soundCmd or bufferCmd that points at it.
CLASSIX_TOOLBOX(GetSoundHeaderOffset) {
  const uint32_t handle = state->r3;
  const uint32_t data = deref(globals, handle);
  const uint32_t size = handle_size(globals, state, handle);
  out32(globals, state->r4, 0);
  if (!data || size < 6) return answer(state, kBadFormat);
  uint32_t at = 2;
  const uint16_t format = r16(globals, data);
  if (format == 1) at += 2 + 6 * uint32_t{r16(globals, data + 2)};
  else if (format == 2) at += 2;
  else return answer(state, kBadFormat);
  if (at + 2 > size) return answer(state, kBadFormat);
  const uint16_t commands = r16(globals, data + at);
  at += 2;
  for (uint16_t i = 0; i < commands && at + 8 <= size; ++i, at += 8) {
    const uint16_t command = r16(globals, data + at);
    if ((command & 0x7FFF) == 80 || (command & 0x7FFF) == 81) {
      out32(globals, state->r4, r32(globals, data + at + 4));
      return answer(state, 0);
    }
  }
  answer(state, kBadFormat);
}

// SetupSndHeader(sndHandle, numChannels, sampleRate, sampleSize, compressionType,
//                baseNote, numBytes, &headerLen): a format 1 'snd ' with a
// sampled-synth modifier and one bufferCmd, then the standard, extended or
// compressed sound header.
CLASSIX_TOOLBOX(SetupSndHeader) {
  const uint32_t handle = state->r3, rate = state->r5, compression = state->r7, bytes = state->r9;
  const uint32_t channels = static_cast<uint16_t>(state->r4), bits = static_cast<uint16_t>(state->r6);
  const uint8_t base = static_cast<uint8_t>(state->r8);
  const bool plain = uncompressed(compression);
  const bool standard = plain && channels == 1 && bits == 8;
  const uint32_t header = standard ? 22 : 64;
  const uint32_t length = 20 + header;
  out16(globals, state->r10, static_cast<uint16_t>(length));
  if (!handle) return answer(state, 0);
  if (handle_size(globals, state, handle) < length &&
      set_handle_size(globals, state, handle, length))
    return answer(state, kMemFullErr);
  const uint32_t d = deref(globals, handle);
  std::memset(ptr(globals, d), 0, length);
  w16(globals, d, 1);          // format 1
  w16(globals, d + 2, 1);      // one modifier
  w16(globals, d + 4, 5);      // sampledSynth
  w16(globals, d + 10, 1);     // one command
  w16(globals, d + 12, 0x8051);  // bufferCmd, data offset
  w32(globals, d + 16, 20);
  const uint32_t h = d + 20;
  w32(globals, h + 8, rate);
  w8(globals, h + 21, base);
  if (standard) {
    w32(globals, h + 4, bytes);
    return answer(state, 0);
  }
  w32(globals, h + 4, channels);
  w8(globals, h + 20, plain ? 0xFF : 0xFE);
  w32(globals, h + 22, frames_for(compression, bytes, channels, bits));
  write_extended(globals, h + 26, rate);
  if (plain) {
    w16(globals, h + 48, static_cast<uint16_t>(bits));
  } else {
    w32(globals, h + 40, compression);
    w16(globals, h + 56, 0xFFFF);  // fixedCompression
    w16(globals, h + 62, static_cast<uint16_t>(bits));
  }
  answer(state, 0);
}

// SetupAIFFHeader(refNum, numChannels, sampleRate, sampleSize, compressionType,
//                 numBytes, numFrames): AIFF, or AIFF-C when compressed, written
// at the file's current position.
CLASSIX_TOOLBOX(SetupAIFFHeader) {
  const int16_t reference = s(state->r3);
  const uint32_t channels = static_cast<uint16_t>(state->r4), rate = state->r5;
  const uint32_t bits = static_cast<uint16_t>(state->r6), compression = state->r7;
  const uint32_t bytes = state->r8, frames = state->r9;
  const bool plain = uncompressed(compression);
  const uint32_t comm = plain ? 18 : 24;  // AIFF-C adds the type and an empty name
  const uint32_t length = 12 + (plain ? 0 : 12) + 8 + comm + 16;
  Scratch out(globals, length);
  uint32_t at = out.address();
  auto put32 = [&](uint32_t v) { w32(globals, at, v); at += 4; };
  auto put16 = [&](uint32_t v) { w16(globals, at, static_cast<uint16_t>(v)); at += 2; };
  put32(0x464F524D);  // FORM
  put32(length - 8 + bytes);
  put32(plain ? 0x41494646u : 0x41494643u);  // AIFF / AIFC
  if (!plain) {
    put32(0x46564552);  // FVER
    put32(4);
    put32(0xA2805140);  // AIFF-C version 1
  }
  put32(0x434F4D4D);  // COMM
  put32(comm);
  put16(channels);
  put32(frames);
  put16(bits);
  write_extended(globals, at, rate);
  at += 10;
  if (!plain) {
    put32(compression);
    put16(0);  // empty name, padded
  }
  put32(0x53534E44);  // SSND
  put32(8 + bytes);
  put32(0);
  put32(0);
  Scratch count(globals, 4);
  w32(globals, count.address(), length);
  state->r3 = call(InterfaceLib_FSWrite, globals, state,
                   {arg(reference), count.address(), out.address()});
}

// No sound input hardware.
CLASSIX_TOOLBOX(SPBGetIndexedDevice) {
  if (valid(globals, state->r4)) w8(globals, state->r4, 0);
  out32(globals, state->r5, 0);
  answer(state, kSiBadSoundInDevice);
}
CLASSIX_TOOLBOX(SPBOpenDevice) {
  out32(globals, state->r5, 0);
  answer(state, kSiNoSoundInHardware);
}
CLASSIX_TOOLBOX(SndRecord) { answer(state, kSiNoSoundInHardware); }
CLASSIX_TOOLBOX(SndRecordToFile) { answer(state, kSiNoSoundInHardware); }
CLASSIX_TOOLBOX(SPBSignInDevice) { answer(state, 0); }
CLASSIX_TOOLBOX(SPBSignOutDevice) { answer(state, 0); }
#define CLASSIX_SPB_BAD_REF(name) \
  CLASSIX_TOOLBOX(name) { answer(state, kSiBadRefNum); }
CLASSIX_SPB_BAD_REF(SPBCloseDevice)
CLASSIX_SPB_BAD_REF(SPBRecord)
CLASSIX_SPB_BAD_REF(SPBRecordToFile)
CLASSIX_SPB_BAD_REF(SPBPauseRecording)
CLASSIX_SPB_BAD_REF(SPBResumeRecording)
CLASSIX_SPB_BAD_REF(SPBStopRecording)
CLASSIX_SPB_BAD_REF(SPBGetRecordingStatus)
CLASSIX_SPB_BAD_REF(SPBGetDeviceInfo)
CLASSIX_SPB_BAD_REF(SPBSetDeviceInfo)
CLASSIX_SPB_BAD_REF(SPBMillisecondsToBytes)
CLASSIX_SPB_BAD_REF(SPBBytesToMilliseconds)
#undef CLASSIX_SPB_BAD_REF

// ---- Power Manager on a desktop Mac: no battery, no modem, no wake-up timer -------

CLASSIX_TOOLBOX(AOn) { answer(state, 0); }
CLASSIX_TOOLBOX(AOnIgnoreModem) { answer(state, 0); }
CLASSIX_TOOLBOX(AOff) { answer(state, 0); }
CLASSIX_TOOLBOX(BOn) { answer(state, 0); }
CLASSIX_TOOLBOX(BOff) { answer(state, 0); }
// BatteryStatus(&status, &power): charger connected, full battery level.
CLASSIX_TOOLBOX(BatteryStatus) {
  if (valid(globals, state->r3)) w8(globals, state->r3, 0x01);
  if (valid(globals, state->r4)) w8(globals, state->r4, 0xFF);
  answer(state, 0);
}
CLASSIX_TOOLBOX(ModemStatus) {
  if (valid(globals, state->r3)) w8(globals, state->r3, 0);
  answer(state, 0);
}
CLASSIX_TOOLBOX(GetWUTime) {
  out32(globals, state->r3, 0);
  if (valid(globals, state->r4)) w8(globals, state->r4, 0);
  answer(state, 0);
}
CLASSIX_TOOLBOX(SetWUTime) { answer(state, 0); }
CLASSIX_TOOLBOX(DisableWUTime) { answer(state, 0); }

// ---- Display Manager: the one display can't be added, removed or switched off -------

CLASSIX_TOOLBOX(DMNewDisplay) {
  out32(globals, state->r3, 0);
  answer(state, kDMDriverNotDisplayMgrAwareErr);
}
CLASSIX_TOOLBOX(DMDisposeDisplay) { answer(state, kDMGenErr); }
CLASSIX_TOOLBOX(DMAddDisplay) { answer(state, kDMGenErr); }
CLASSIX_TOOLBOX(DMRemoveDisplay) { answer(state, kDMGenErr); }
CLASSIX_TOOLBOX(DMEnableDisplay) { answer(state, 0); }
CLASSIX_TOOLBOX(DMDisableDisplay) { answer(state, kDMGenErr); }
CLASSIX_TOOLBOX(DMGetDisplayComponent) {
  out32(globals, state->r4, 0);
  answer(state, 0);
}
CLASSIX_TOOLBOX(DMSetDisplayComponent) { answer(state, 0); }
CLASSIX_TOOLBOX(DMResolveDisplayComponents) { answer(state, 0); }

// ---- ADB: there are no ADB devices, so every address is empty ----------------------

namespace {
constexpr int16_t kADBNoDevice = -1;
}
CLASSIX_TOOLBOX(ADBOp) { answer(state, kADBNoDevice); }
CLASSIX_TOOLBOX(GetADBInfo) { answer(state, kADBNoDevice); }
CLASSIX_TOOLBOX(SetADBInfo) { answer(state, kADBNoDevice); }

// ---- Cursor Device Manager: the host owns the pointer ------------------------------
//
// CrsrDevNextDevice already reports no devices, so any CursorDevicePtr passed
// here is bogus; the calls that only move the pointer still succeed.

CLASSIX_TOOLBOX(CrsrDevNewDevice) {
  out32(globals, state->r3, 0);
  answer(state, kParamErr);
}
CLASSIX_TOOLBOX(CrsrDevDisposeDevice) { answer(state, kParamErr); }
CLASSIX_TOOLBOX(CrsrDevMove) { answer(state, 0); }
CLASSIX_TOOLBOX(CrsrDevMoveTo) { answer(state, 0); }
CLASSIX_TOOLBOX(CrsrDevFlush) { answer(state, 0); }
CLASSIX_TOOLBOX(CrsrDevButtons) { answer(state, kParamErr); }
CLASSIX_TOOLBOX(CrsrDevButtonDown) { answer(state, kParamErr); }
CLASSIX_TOOLBOX(CrsrDevButtonUp) { answer(state, kParamErr); }
CLASSIX_TOOLBOX(CrsrDevButtonOp) { answer(state, kParamErr); }
CLASSIX_TOOLBOX(CrsrDevSetButtons) { answer(state, kParamErr); }
CLASSIX_TOOLBOX(CrsrDevSetAcceleration) { answer(state, kParamErr); }
CLASSIX_TOOLBOX(CrsrDevDoubleTime) { answer(state, kParamErr); }
CLASSIX_TOOLBOX(CrsrDevUnitsPerInch) { answer(state, kParamErr); }

// ---- MACE --------------------------------------------------------------------------
//
// Comp3to1/Comp6to1/Exp1to3/Exp1to6(in, out, count, inState, outState, numChannels,
// whichChannel). The MACE codec itself isn't implemented: compression yields
// a silent stream of the right size and expansion yields silence, so callers
// get correctly sized buffers.

namespace {
void mace(Globals* g, State* st, uint32_t out_per_in_numerator, uint32_t out_per_in_denominator,
          uint8_t fill) {
  static std::once_flag logged;
  std::call_once(logged, [] { std::fprintf(stderr, "cocaine: Classix MACE codec produces silence\n"); });
  const uint32_t out = st->r4, count = st->r5;
  const uint32_t channels = std::max<uint32_t>(1, static_cast<uint16_t>(st->r8));
  const uint64_t bytes = uint64_t{count} * channels * out_per_in_numerator / out_per_in_denominator;
  if (bytes && valid(g, out, bytes)) std::memset(ptr(g, out), fill, bytes);
}
}  // namespace
// count is the number of input packets: 6 bytes in -> 2 or 1 out; 2 or 1 in -> 6 out.
CLASSIX_TOOLBOX(Comp3to1) { mace(globals, state, 2, 1, 0); }
CLASSIX_TOOLBOX(Comp6to1) { mace(globals, state, 1, 1, 0); }
CLASSIX_TOOLBOX(Exp1to3) { mace(globals, state, 6, 1, 0x80); }
CLASSIX_TOOLBOX(Exp1to6) { mace(globals, state, 6, 1, 0x80); }

// SndAddModifier(chan, modifier, id, init): modifiers were removed in Sound Manager 3.
CLASSIX_TOOLBOX(SndAddModifier) { answer(state, -203 /* badChannel */); }

// GetVolumeVirtualMemoryInfo(&info): VolumeVirtualMemoryInfo {version, volumeRefNum,
// inUse, ...}. Virtual memory never pages to a guest volume.
CLASSIX_TOOLBOX(GetVolumeVirtualMemoryInfo) {
  const uint32_t info = state->r3;
  if (!valid(globals, info, 8)) return answer(state, kParamErr);
  w8(globals, info + 6, 0);
  answer(state, 0);
}
