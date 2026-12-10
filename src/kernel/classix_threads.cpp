#include "kernel/classix_threads.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "MachineState.h"
#include "NativeCall.h"

// Thread Manager error codes and constants (Threads.h).
namespace {
using PPCVM::MachineState;

constexpr int kNoErr = 0;
constexpr int kThreadTooManyReqsErr = -617;
constexpr int kThreadNotFoundErr = -618;
constexpr int kThreadProtocolErr = -619;

constexpr uint32_t kCurrentThreadID = 1;
constexpr uint32_t kApplicationThreadID = 2;

enum ThreadState : uint16_t { kReady = 0, kStopped = 1, kRunning = 2 };
constexpr uint32_t kNewSuspend = 1;

constexpr uint32_t kDefaultStackSize = 512 * 1024;
constexpr uint32_t kMinimumStackSize = 16 * 1024;
constexpr uint32_t kMainStackSpace = 256 * 1024;
constexpr size_t kMaximumThreads = 256;

struct Thread {
  uint32_t id = 0;
  ThreadState state = kReady;
  bool started = false;
  MachineState saved{};
  uint8_t* stack = nullptr;
  uint32_t stack_size = 0;
  uint32_t entry_code = 0;
  uint32_t entry_toc = 0;
  uint32_t param = 0;
  uint32_t result_pointer = 0;
  uint32_t switch_proc = 0;
  uint32_t switch_param = 0;
  uint32_t terminator_proc = 0;
  uint32_t terminator_param = 0;
};

struct Globals {
  Common::Allocator& allocator;
  std::vector<std::unique_ptr<Thread>> threads;
  Thread* current = nullptr;
  uint32_t next_id = kApplicationThreadID + 1;
  uint32_t trampoline = 0;
  uint32_t exit_thunk = 0;
  uint32_t scheduler_proc = 0;
  uint32_t scheduler_param = 0;
  PPCVM::Execution::NativeCall* exit_call = nullptr;

  explicit Globals(Common::Allocator& allocator) : allocator(allocator) {}
};

// Thread-exit trampolines run without a library TOC, so they find the
// manager through the one Classix runtime a process hosts.
Globals* active = nullptr;

uint32_t read_u32(Globals& g, uint32_t address) {
  if (!g.allocator.IsGuestMemoryAccessible(address, 4)) return 0;
  const uint8_t* p = g.allocator.ToPointer<uint8_t>(address);
  return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
         static_cast<uint32_t>(p[2]) << 8 | p[3];
}

void write_u32(Globals& g, uint32_t address, uint32_t value) {
  if (!address || !g.allocator.IsGuestMemoryAccessible(address, 4)) return;
  uint8_t* p = g.allocator.ToPointer<uint8_t>(address);
  p[0] = value >> 24;
  p[1] = value >> 16;
  p[2] = value >> 8;
  p[3] = value;
}

void write_u16(Globals& g, uint32_t address, uint16_t value) {
  if (!address || !g.allocator.IsGuestMemoryAccessible(address, 2)) return;
  uint8_t* p = g.allocator.ToPointer<uint8_t>(address);
  p[0] = value >> 8;
  p[1] = value;
}

void result(MachineState* state, int error) {
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(error)));
}

Thread* find(Globals& g, uint32_t id) {
  if (id == kCurrentThreadID) return g.current;
  for (auto& thread : g.threads)
    if (thread->id == id) return thread.get();
  return nullptr;
}

// The next ready thread after the current one, in creation order.
Thread* next_ready(Globals& g) {
  const size_t count = g.threads.size();
  size_t start = 0;
  for (size_t i = 0; i < count; ++i)
    if (g.threads[i].get() == g.current) start = i + 1;
  for (size_t i = 0; i < count; ++i) {
    Thread* candidate = g.threads[(start + i) % count].get();
    if (candidate != g.current && candidate->state == kReady) return candidate;
  }
  return nullptr;
}

// Replaces the interpreter's registers with `next`'s. The caller has already
// stored the call's result in state->r3 and, unless the current thread is
// ending, wants its context saved to resume when something switches back.
void switch_to(Globals& g, MachineState* state, Thread* next, bool save_current) {
  Thread* previous = g.current;
  if (save_current && previous) {
    previous->saved = *state;
    if (previous->state == kRunning) previous->state = kReady;
  }
  g.current = next;
  next->state = kRunning;
  if (next->started) {
    *state = next->saved;
    return;
  }
  next->started = true;
  MachineState fresh = *state;
  const uint32_t top = (g.allocator.ToIntPtr(next->stack) + next->stack_size) & ~15u;
  fresh.r1 = top - 64;
  fresh.r2 = next->entry_toc;
  fresh.r3 = next->param;
  fresh.r11 = g.exit_thunk;
  fresh.r12 = next->entry_code;
  fresh.lr = g.trampoline;
  *state = fresh;
}

// Ends the running thread (it returned or was disposed) with `thread_result`
// and resumes another one.
void finish_current(Globals& g, MachineState* state, uint32_t thread_result) {
  Thread* dying = g.current;
  if (dying->id == kApplicationThreadID)
    throw std::runtime_error("ThreadsLib: the application thread cannot end this way");
  write_u32(g, dying->result_pointer, thread_result);
  Thread* next = next_ready(g);
  if (!next)
    throw std::runtime_error("ThreadsLib: the last runnable thread ended");
  std::unique_ptr<Thread> owner;
  for (auto& thread : g.threads)
    if (thread.get() == dying) owner = std::move(thread);
  g.threads.erase(std::remove(g.threads.begin(), g.threads.end(), nullptr), g.threads.end());
  switch_to(g, state, next, false);
  if (owner->stack) g.allocator.Deallocate(owner->stack);
}

// ---- native entry points ---------------------------------------------------------------

void thread_exit(void*, MachineState* state) {
  if (!active) throw std::runtime_error("ThreadsLib is not loaded");
  finish_current(*active, state, state->r3);
}

void ThreadsLib_GetThreadCurrentTaskRef(void*, MachineState* state) {
  result(state, kThreadNotFoundErr);
}

void ThreadsLib_GetDefaultThreadStackSize(void* globals, MachineState* state) {
  write_u32(*static_cast<Globals*>(globals), state->r4, kDefaultStackSize);
  result(state, kNoErr);
}

void ThreadsLib_SetThreadTerminator(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  Thread* thread = find(g, state->r3);
  if (!thread) return result(state, kThreadNotFoundErr);
  thread->terminator_proc = state->r4;
  thread->terminator_param = state->r5;
  result(state, kNoErr);
}

void ThreadsLib_DisposeThread(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  Thread* thread = find(g, state->r3);
  if (!thread) return result(state, kThreadNotFoundErr);
  if (thread->id == kApplicationThreadID) return result(state, kThreadProtocolErr);
  const uint32_t thread_result = state->r4;
  if (thread == g.current) {
    finish_current(g, state, thread_result);
    return;
  }
  write_u32(g, thread->result_pointer, thread_result);
  if (thread->stack) g.allocator.Deallocate(thread->stack);
  g.threads.erase(std::remove_if(g.threads.begin(), g.threads.end(),
                                 [&](const std::unique_ptr<Thread>& t) { return t.get() == thread; }),
                  g.threads.end());
  result(state, kNoErr);
}

void ThreadsLib_GetFreeThreadCount(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  write_u16(g, state->r4, static_cast<uint16_t>(kMaximumThreads - g.threads.size()));
  result(state, kNoErr);
}

void ThreadsLib_GetSpecificFreeThreadCount(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  write_u16(g, state->r5, static_cast<uint16_t>(kMaximumThreads - g.threads.size()));
  result(state, kNoErr);
}

void ThreadsLib_SetThreadSwitcher(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  Thread* thread = find(g, state->r3);
  if (!thread) return result(state, kThreadNotFoundErr);
  write_u32(g, state->r7, thread->switch_proc);
  thread->switch_proc = state->r4;
  thread->switch_param = state->r5;
  result(state, kNoErr);
}

void ThreadsLib_YieldToThread(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  Thread* thread = find(g, state->r3);
  if (!thread) return result(state, kThreadNotFoundErr);
  if (thread == g.current) return result(state, kNoErr);
  if (thread->state != kReady) return result(state, kThreadProtocolErr);
  result(state, kNoErr);
  switch_to(g, state, thread, true);
}

void ThreadsLib_ThreadBeginCritical(void*, MachineState*) {
  // Threads are cooperative: nothing else runs until this one yields.
}

void ThreadsLib_ThreadEndCritical(void*, MachineState*) {}

void ThreadsLib_ThreadCurrentStackSpace(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  Thread* thread = find(g, state->r3);
  if (!thread) return result(state, kThreadNotFoundErr);
  uint32_t space = kMainStackSpace;
  if (thread->stack) {
    const uint32_t base = g.allocator.ToIntPtr(thread->stack);
    const uint32_t sp = thread == g.current ? state->r1 : thread->saved.r1;
    space = sp > base ? sp - base : 0;
  }
  write_u32(g, state->r4, space);
  result(state, kNoErr);
}

void ThreadsLib_CreateThreadPool(void*, MachineState* state) { result(state, kNoErr); }

void ThreadsLib_SetDebuggerNotificationProcs(void*, MachineState* state) {
  result(state, kNoErr);
}

void ThreadsLib_GetThreadStateGivenTaskRef(void*, MachineState* state) {
  result(state, kThreadNotFoundErr);
}

void ThreadsLib_SetThreadReadyGivenTaskRef(void*, MachineState* state) {
  result(state, kThreadNotFoundErr);
}

void ThreadsLib_GetThreadState(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  Thread* thread = find(g, state->r3);
  if (!thread) return result(state, kThreadNotFoundErr);
  write_u16(g, state->r4, thread == g.current ? kRunning : thread->state);
  result(state, kNoErr);
}

// Changes a thread's state; stopping the running thread hands the processor
// to the suggested thread (kNoThreadID: any ready one).
void set_state(Globals& g, MachineState* state) {
  Thread* thread = find(g, state->r3);
  if (!thread) return result(state, kThreadNotFoundErr);
  const uint16_t new_state = state->r4 & 0xFFFF;
  if (new_state != kReady && new_state != kStopped) return result(state, kThreadProtocolErr);
  if (thread != g.current) {
    thread->state = static_cast<ThreadState>(new_state);
    return result(state, kNoErr);
  }
  if (new_state == kReady) return result(state, kNoErr);
  Thread* next = nullptr;
  if (state->r5 > kCurrentThreadID) {
    next = find(g, state->r5);
    if (next && (next == g.current || next->state != kReady)) next = nullptr;
  }
  if (!next) next = next_ready(g);
  if (!next) return result(state, kThreadProtocolErr);
  result(state, kNoErr);
  thread->state = kStopped;
  switch_to(g, state, next, true);
}

void ThreadsLib_SetThreadState(void* globals, MachineState* state) {
  set_state(*static_cast<Globals*>(globals), state);
}

void ThreadsLib_SetThreadStateEndCritical(void* globals, MachineState* state) {
  set_state(*static_cast<Globals*>(globals), state);
}

void ThreadsLib_NewThread(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  const uint32_t entry = state->r4;
  const uint32_t param = state->r5;
  uint32_t stack_size = state->r6 ? state->r6 : kDefaultStackSize;
  stack_size = std::max(stack_size, kMinimumStackSize);
  const uint32_t options = state->r7;
  if (g.threads.size() >= kMaximumThreads) return result(state, kThreadTooManyReqsErr);
  if (!g.allocator.IsGuestMemoryAccessible(entry, 8)) return result(state, kThreadProtocolErr);

  auto thread = std::make_unique<Thread>();
  thread->id = g.next_id++;
  thread->entry_code = read_u32(g, entry);
  thread->entry_toc = read_u32(g, entry + 4);
  thread->param = param;
  thread->result_pointer = state->r8;
  thread->stack_size = stack_size;
  thread->stack = g.allocator.Allocate("Classix ThreadsLib thread stack", stack_size);
  std::memset(thread->stack, 0, stack_size);
  thread->state = (options & kNewSuspend) ? kStopped : kReady;
  write_u32(g, state->r9, thread->id);
  g.threads.push_back(std::move(thread));
  result(state, kNoErr);
}

void ThreadsLib_SetThreadScheduler(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  g.scheduler_proc = state->r3;
  g.scheduler_param = state->r4;
  result(state, kNoErr);
}

void ThreadsLib_GetCurrentThread(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  write_u32(g, state->r3, g.current->id);
  result(state, kNoErr);
}

void ThreadsLib_YieldToAnyThread(void* globals, MachineState* state) {
  auto& g = *static_cast<Globals*>(globals);
  result(state, kNoErr);
  if (Thread* next = next_ready(g)) switch_to(g, state, next, true);
}

using Entry = void (*)(void*, MachineState*);
const std::unordered_map<std::string, Entry>& entries() {
  static const std::unordered_map<std::string, Entry> table = {
      {"GetThreadCurrentTaskRef", ThreadsLib_GetThreadCurrentTaskRef},
      {"GetDefaultThreadStackSize", ThreadsLib_GetDefaultThreadStackSize},
      {"SetThreadTerminator", ThreadsLib_SetThreadTerminator},
      {"DisposeThread", ThreadsLib_DisposeThread},
      {"GetFreeThreadCount", ThreadsLib_GetFreeThreadCount},
      {"SetThreadSwitcher", ThreadsLib_SetThreadSwitcher},
      {"YieldToThread", ThreadsLib_YieldToThread},
      {"GetSpecificFreeThreadCount", ThreadsLib_GetSpecificFreeThreadCount},
      {"ThreadBeginCritical", ThreadsLib_ThreadBeginCritical},
      {"ThreadCurrentStackSpace", ThreadsLib_ThreadCurrentStackSpace},
      {"CreateThreadPool", ThreadsLib_CreateThreadPool},
      {"SetDebuggerNotificationProcs", ThreadsLib_SetDebuggerNotificationProcs},
      {"GetThreadStateGivenTaskRef", ThreadsLib_GetThreadStateGivenTaskRef},
      {"SetThreadState", ThreadsLib_SetThreadState},
      {"GetThreadState", ThreadsLib_GetThreadState},
      {"NewThread", ThreadsLib_NewThread},
      {"SetThreadStateEndCritical", ThreadsLib_SetThreadStateEndCritical},
      {"SetThreadScheduler", ThreadsLib_SetThreadScheduler},
      {"GetCurrentThread", ThreadsLib_GetCurrentThread},
      {"ThreadEndCritical", ThreadsLib_ThreadEndCritical},
      {"SetThreadReadyGivenTaskRef", ThreadsLib_SetThreadReadyGivenTaskRef},
      {"YieldToAnyThread", ThreadsLib_YieldToAnyThread},
  };
  return table;
}
}  // namespace

const char* classix_threads_symbols[] = {
    "GetThreadCurrentTaskRef", "GetDefaultThreadStackSize", "SetThreadTerminator",
    "DisposeThread", "GetFreeThreadCount", "SetThreadSwitcher", "YieldToThread",
    "GetSpecificFreeThreadCount", "ThreadBeginCritical", "ThreadCurrentStackSpace",
    "CreateThreadPool", "SetDebuggerNotificationProcs", "GetThreadStateGivenTaskRef",
    "SetThreadState", "GetThreadState", "NewThread", "SetThreadStateEndCritical",
    "SetThreadScheduler", "GetCurrentThread", "ThreadEndCritical",
    "SetThreadReadyGivenTaskRef", "YieldToAnyThread", nullptr};

void* classix_threads_load(Common::Allocator* allocator, OSEnvironment::Managers* managers) {
  managers->Gestalt().SetValue("thds", 3);
  auto* g = allocator->Allocate<Globals>("ThreadsLib Globals", *allocator);

  auto main_thread = std::make_unique<Thread>();
  main_thread->id = kApplicationThreadID;
  main_thread->state = kRunning;
  main_thread->started = true;
  g->current = main_thread.get();
  g->threads.push_back(std::move(main_thread));

  // mtlr r11; mtctr r12; bctr: starts a thread's entry with LR at the exit thunk.
  static const uint8_t trampoline[] = {0x7D, 0x68, 0x03, 0xA6, 0x7D, 0x89, 0x03, 0xA6,
                                       0x4E, 0x80, 0x04, 0x20};
  uint8_t* code = allocator->Allocate("Classix ThreadsLib thread trampoline", sizeof(trampoline));
  std::memcpy(code, trampoline, sizeof(trampoline));
  g->trampoline = allocator->ToIntPtr(code);
  g->exit_call = allocator->Allocate<PPCVM::Execution::NativeCall>(
      "Classix ThreadsLib thread exit", thread_exit);
  g->exit_thunk = allocator->ToIntPtr(g->exit_call);
  active = g;
  return g;
}

SymbolType classix_threads_lookup(void*, const char* name, void** symbol) {
  const auto found = entries().find(name);
  if (found == entries().end()) {
    *symbol = nullptr;
    return SymbolNotFound;
  }
  *symbol = reinterpret_cast<void*>(found->second);
  return CodeSymbol;
}

void classix_threads_unload(void* globals) {
  auto* g = static_cast<Globals*>(globals);
  if (active == g) active = nullptr;
  for (auto& thread : g->threads)
    if (thread->stack) g->allocator.Deallocate(thread->stack);
  Common::Allocator& allocator = g->allocator;
  allocator.Deallocate(g);  // runs ~Globals
}
