// Memory Manager calls Classix left unimplemented. Handles keep Classix's
// layout (master pointer, then data); a resized, emptied or reallocated
// handle owns a separate data block recorded in Globals::handleStates
// (mungerData/mungerAddress/mungerSize), which GetHandleSize and
// DisposeHandle already honour.
#include "kernel/classix_toolbox_internal.h"


#include <algorithm>
#include <cstring>
#include <new>
#include <stdexcept>
#include <vector>

namespace {
constexpr int16_t kMemFullErr = -108;
constexpr int16_t kNilHandleErr = -109;
constexpr int16_t kMemWZErr = -111;
constexpr int16_t kMemPurErr = -112;
constexpr uint32_t kLocked = 0x80;

uint32_t call_r3(void (*function)(InterfaceLib::Globals*, PPCVM::MachineState*),
                 InterfaceLib::Globals* globals, uint32_t r3, uint32_t r4 = 0) {
  PPCVM::MachineState call{};
  call.r3 = r3;
  call.r4 = r4;
  function(globals, &call);
  return call.r3;
}

uint32_t read32(InterfaceLib::Globals* globals, uint32_t address) {
  return globals->allocator.ToPointer<Common::UInt32>(address)->Get();
}

void write32(InterfaceLib::Globals* globals, uint32_t address, uint32_t value) {
  globals->allocator.ToPointer<Common::UInt32>(address)->Set(value);
}

void write16(InterfaceLib::Globals* globals, uint32_t address, uint16_t value) {
  globals->allocator.ToPointer<Common::UInt16>(address)->Set(value);
}

void set_error(InterfaceLib::Globals* globals, int16_t error) {
  globals->mungerMemoryError = error;
}

InterfaceLib::Globals::HandleState& tracked_state(InterfaceLib::Globals* globals,
                                                  uint32_t handle) {
  call_r3(InterfaceLib_HGetState, globals, handle);
  auto& tracked = globals->handleStates[handle];
  if (tracked.allocation.expired())
    tracked.allocation = globals->allocator.GetDetails(handle);
  return tracked;
}

// Moves a handle's data to a block of new_size bytes (keeping the leading
// min(old, new) bytes), the way the Memory Manager relocates an unlocked
// block it can't grow in place.
int16_t resize_handle(InterfaceLib::Globals* globals, uint32_t handle, uint32_t new_size,
                      bool keep_data = true) {
  auto& allocator = globals->allocator;
  if (!handle) return kNilHandleErr;
  if (!allocator.IsGuestMemoryAccessible(handle, sizeof(uint32_t))) return kMemWZErr;
  const uint32_t state = call_r3(InterfaceLib_HGetState, globals, handle);
  const bool locked = state != static_cast<uint32_t>(kNilHandleErr) &&
                      state != static_cast<uint32_t>(kMemWZErr) && (state & kLocked);
  const uint32_t old_size = call_r3(InterfaceLib_GetHandleSize, globals, handle);
  const uint32_t data = read32(globals, handle);
  auto& tracked = tracked_state(globals, handle);

  size_t capacity = 0;
  if (data) {
    const auto details = allocator.GetDetails(data);
    if (details) {
      const size_t offset = allocator.GetAllocationOffset(data);
      capacity = offset <= details->Size() ? details->Size() - offset : 0;
    }
    // Classix's NewHandle(0) points the master pointer just past the
    // handle's own four bytes; that block has no room for data.
    if (data == handle + sizeof(uint32_t) && details == allocator.GetDetails(handle))
      capacity = std::min<size_t>(capacity, old_size);
  }
  if (data && new_size <= capacity) {
    if (!keep_data && new_size) std::memset(allocator.ToPointer<uint8_t>(data), 0, new_size);
    tracked.mungerAddress = data;
    tracked.mungerSize = new_size;
    tracked.mungerSizeValid = true;
    return 0;
  }
  if (locked) return kMemFullErr;

  uint8_t* block;
  try {
    block = allocator.AllocateClassicHeap("Memory Manager handle data",
                                          std::max<uint32_t>(new_size, 1));
  } catch (const std::bad_alloc&) {
    return kMemFullErr;
  }
  std::memset(block, 0, std::max<uint32_t>(new_size, 1));
  const uint32_t block_address = allocator.ToIntPtr(block);
  if (keep_data && data && old_size)
    std::memcpy(block, allocator.ToPointer<uint8_t>(data), std::min(old_size, new_size));
  write32(globals, handle, block_address);
  if (tracked.mungerData) allocator.Deallocate(allocator.ToPointer<void>(tracked.mungerData));
  tracked.mungerData = block_address;
  tracked.mungerAddress = block_address;
  tracked.mungerSize = new_size;
  tracked.mungerSizeValid = true;
  if (auto* resource = globals->resources().ResourceForHandle(handle)) {
    resource->_resourceBegin = block;
    resource->_end = block + new_size;
  }
  return 0;
}

uint32_t new_handle(InterfaceLib::Globals* globals, uint32_t size, bool clear) {
  const uint32_t handle =
      call_r3(clear ? InterfaceLib_NewHandleClear : InterfaceLib_NewHandle, globals, size);
  set_error(globals, handle ? 0 : kMemFullErr);
  return handle;
}

uint32_t stack_space(InterfaceLib::Globals* globals, uint32_t stack_pointer) {
  if (!globals->allocator.GetDetails(stack_pointer)) return 0;
  return globals->allocator.GetAllocationOffset(stack_pointer);
}
}  // namespace

CLASSIX_TOOLBOX(SetHandleSize) {
  set_error(globals, resize_handle(globals, state->r3, state->r4));
}

CLASSIX_TOOLBOX(SetPtrSize) {
  const uint32_t size = call_r3(InterfaceLib_GetPtrSize, globals, state->r3);
  // A nonrelocatable block grows only in place; Classix blocks have no room
  // past their logical size, so only shrinking (kept in place) succeeds.
  set_error(globals, state->r4 <= size ? 0 : kMemFullErr);
}

CLASSIX_TOOLBOX(EmptyHandle) {
  const uint32_t handle = state->r3;
  if (!handle) return set_error(globals, kNilHandleErr);
  const uint32_t flags = call_r3(InterfaceLib_HGetState, globals, handle);
  if (flags == static_cast<uint32_t>(kNilHandleErr) || flags == static_cast<uint32_t>(kMemWZErr))
    return set_error(globals, static_cast<int16_t>(flags));
  if (flags & kLocked) return set_error(globals, kMemPurErr);
  auto& tracked = tracked_state(globals, handle);
  if (!tracked.mungerData) {
    // DisposeHandle frees a tracked block, so an emptied handle keeps one.
    tracked.mungerData =
        globals->allocator.ToIntPtr(globals->allocator.AllocateClassicHeap("Empty handle placeholder", 1));
  }
  write32(globals, handle, 0);
  tracked.mungerAddress = 0;
  tracked.mungerSize = 0;
  tracked.mungerSizeValid = true;
  set_error(globals, 0);
}

CLASSIX_TOOLBOX(ReallocateHandle) {
  set_error(globals, resize_handle(globals, state->r3, state->r4, false));
}
CLASSIX_TOOLBOX(ReallocateHandleSys) {
  set_error(globals, resize_handle(globals, state->r3, state->r4, false));
}

static uint32_t new_empty_handle(InterfaceLib::Globals* globals) {
  const uint32_t handle = new_handle(globals, 0, false);
  if (!handle) return 0;
  PPCVM::MachineState call{};
  call.r3 = handle;
  classix_toolbox_handler("EmptyHandle")(globals, &call);
  return handle;
}
CLASSIX_TOOLBOX(NewEmptyHandle) { state->r3 = new_empty_handle(globals); }
CLASSIX_TOOLBOX(NewEmptyHandleSys) { state->r3 = new_empty_handle(globals); }
CLASSIX_TOOLBOX(NewHandleSys) { state->r3 = new_handle(globals, state->r3, false); }
CLASSIX_TOOLBOX(NewHandleSysClear) { state->r3 = new_handle(globals, state->r3, true); }
CLASSIX_TOOLBOX(NewPtrSys) { InterfaceLib_NewPtr(globals, state); }

CLASSIX_TOOLBOX(PtrToHand) {
  const uint32_t source = state->r3, output = state->r4, size = state->r5;
  const uint32_t handle = new_handle(globals, size, false);
  if (!handle) {
    if (output) write32(globals, output, 0);
    state->r3 = static_cast<uint32_t>(kMemFullErr);
    return;
  }
  if (size)
    std::memcpy(globals->allocator.ToPointer<uint8_t>(read32(globals, handle)),
                globals->allocator.ToPointer<uint8_t>(source), size);
  write32(globals, output, handle);
  state->r3 = 0;
}

CLASSIX_TOOLBOX(PtrToXHand) {
  const uint32_t source = state->r3, handle = state->r4, size = state->r5;
  const int16_t error = resize_handle(globals, handle, size, false);
  if (!error && size)
    std::memmove(globals->allocator.ToPointer<uint8_t>(read32(globals, handle)),
                 globals->allocator.ToPointer<uint8_t>(source), size);
  set_error(globals, error);
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
}

static int16_t append_to_handle(InterfaceLib::Globals* globals, uint32_t source,
                                uint32_t handle, uint32_t size) {
  const uint32_t old_size = call_r3(InterfaceLib_GetHandleSize, globals, handle);
  std::vector<uint8_t> bytes(size);
  if (size) std::memcpy(bytes.data(), globals->allocator.ToPointer<uint8_t>(source), size);
  const int16_t error = resize_handle(globals, handle, old_size + size);
  if (!error && size)
    std::memcpy(globals->allocator.ToPointer<uint8_t>(read32(globals, handle)) + old_size,
                bytes.data(), size);
  set_error(globals, error);
  return error;
}

CLASSIX_TOOLBOX(PtrAndHand) {
  state->r3 = static_cast<uint32_t>(
      static_cast<int32_t>(append_to_handle(globals, state->r3, state->r4, state->r5)));
}

CLASSIX_TOOLBOX(HandAndHand) {
  const uint32_t source = state->r3;
  if (!source || !read32(globals, source)) {
    state->r3 = static_cast<uint32_t>(kNilHandleErr);
    return set_error(globals, kNilHandleErr);
  }
  const uint32_t size = call_r3(InterfaceLib_GetHandleSize, globals, source);
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(
      append_to_handle(globals, read32(globals, source), state->r4, size)));
}

CLASSIX_TOOLBOX(RecoverHandle) {
  const uint32_t pointer = state->r3;
  set_error(globals, 0);
  for (const auto& entry : globals->handleStates) {
    if (entry.second.mungerSizeValid && entry.second.mungerAddress == pointer &&
        !entry.second.allocation.expired() && read32(globals, entry.first) == pointer) {
      state->r3 = entry.first;
      return;
    }
  }
  const uint32_t candidate = pointer - sizeof(uint32_t);
  if (globals->allocator.IsGuestMemoryAccessible(candidate, sizeof(uint32_t)) &&
      read32(globals, candidate) == pointer) {
    state->r3 = candidate;
    return;
  }
  set_error(globals, kMemWZErr);
  state->r3 = 0;
}
CLASSIX_TOOLBOX(RecoverHandleSys) { classix_toolbox_handler("RecoverHandle")(globals, state); }

CLASSIX_TOOLBOX(InlineGetHandleSize) { InterfaceLib_GetHandleSize(globals, state); }

static uint32_t largest_block(InterfaceLib::Globals* globals) {
  return globals->allocator.LargestClassixHandlePayload();
}
static uint32_t free_memory(InterfaceLib::Globals* globals) {
  return call_r3(InterfaceLib_FreeMem, globals, 0);
}

CLASSIX_TOOLBOX(MaxBlock) { state->r3 = largest_block(globals); }
CLASSIX_TOOLBOX(MaxBlockSys) { state->r3 = largest_block(globals); }
CLASSIX_TOOLBOX(CompactMem) { state->r3 = std::min(state->r3, largest_block(globals)); }
CLASSIX_TOOLBOX(CompactMemSys) { state->r3 = std::min(state->r3, largest_block(globals)); }
CLASSIX_TOOLBOX(FreeMemSys) { state->r3 = free_memory(globals); }
CLASSIX_TOOLBOX(MaxMemSys) {
  if (state->r3) write32(globals, state->r3, 0);
  state->r3 = largest_block(globals);
}
CLASSIX_TOOLBOX(PurgeSpaceTotal) { state->r3 = free_memory(globals); }
CLASSIX_TOOLBOX(PurgeSpaceContiguous) { state->r3 = largest_block(globals); }
CLASSIX_TOOLBOX(PurgeSpaceSysTotal) { state->r3 = free_memory(globals); }
CLASSIX_TOOLBOX(PurgeSpaceSysContiguous) { state->r3 = largest_block(globals); }
CLASSIX_TOOLBOX(PurgeSpace) {
  if (state->r3) write32(globals, state->r3, free_memory(globals));
  if (state->r4) write32(globals, state->r4, largest_block(globals));
}
CLASSIX_TOOLBOX(PurgeMem) { set_error(globals, state->r3 <= largest_block(globals) ? 0 : kMemFullErr); }
CLASSIX_TOOLBOX(PurgeMemSys) { set_error(globals, state->r3 <= largest_block(globals) ? 0 : kMemFullErr); }
CLASSIX_TOOLBOX(ReserveMem) { set_error(globals, state->r3 <= largest_block(globals) ? 0 : kMemFullErr); }
CLASSIX_TOOLBOX(ReserveMemSys) { set_error(globals, state->r3 <= largest_block(globals) ? 0 : kMemFullErr); }

CLASSIX_TOOLBOX(TempNewHandle) {
  const uint32_t error_address = state->r4;
  const uint32_t handle = new_handle(globals, state->r3, false);
  if (error_address) write16(globals, error_address, handle ? 0 : static_cast<uint16_t>(kMemFullErr));
  state->r3 = handle;
}
CLASSIX_TOOLBOX(TempFreeMem) { state->r3 = free_memory(globals); }
CLASSIX_TOOLBOX(TempMaxMem) {
  if (state->r3) write32(globals, state->r3, 0);
  state->r3 = largest_block(globals);
}
CLASSIX_TOOLBOX(TempTopMem) { state->r3 = 0x40000000; }
static void temp_handle_call(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                             void (*function)(InterfaceLib::Globals*, PPCVM::MachineState*)) {
  const uint32_t error_address = state->r4;
  call_r3(function, globals, state->r3);
  if (error_address) write16(globals, error_address, static_cast<uint16_t>(globals->mungerMemoryError));
}
CLASSIX_TOOLBOX(TempHLock) { temp_handle_call(globals, state, InterfaceLib_HLock); }
CLASSIX_TOOLBOX(TempHUnlock) { temp_handle_call(globals, state, InterfaceLib_HUnlock); }
CLASSIX_TOOLBOX(TempDisposeHandle) { temp_handle_call(globals, state, InterfaceLib_DisposeHandle); }

CLASSIX_TOOLBOX(StackSpace) { state->r3 = stack_space(globals, state->r1); }
CLASSIX_TOOLBOX(TopMem) { state->r3 = 0x40000000; }
CLASSIX_TOOLBOX(GetApplLimit) {
  const uint32_t stack = state->r1;
  state->r3 = globals->allocator.GetDetails(stack)
                  ? stack - globals->allocator.GetAllocationOffset(stack)
                  : 0x40000000;
}

static void memory_no_error(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  set_error(globals, 0);
  state->r3 = 0;
}
#define CLASSIX_MEMORY_NOERR(name) \
  CLASSIX_TOOLBOX(name) { memory_no_error(globals, state); }
CLASSIX_MEMORY_NOERR(SetApplLimit)
CLASSIX_MEMORY_NOERR(SetApplBase)
CLASSIX_MEMORY_NOERR(InitApplZone)
CLASSIX_MEMORY_NOERR(InitZone)
CLASSIX_MEMORY_NOERR(HoldMemory)
CLASSIX_MEMORY_NOERR(UnholdMemory)
CLASSIX_MEMORY_NOERR(LockMemory)
CLASSIX_MEMORY_NOERR(LockMemoryContiguous)
CLASSIX_MEMORY_NOERR(LockMemoryForOutput)
CLASSIX_MEMORY_NOERR(UnlockMemory)
CLASSIX_MEMORY_NOERR(MakeMemoryResident)
CLASSIX_MEMORY_NOERR(MakeMemoryNonResident)
CLASSIX_MEMORY_NOERR(ReleaseMemoryData)
CLASSIX_MEMORY_NOERR(FlushMemory)
CLASSIX_MEMORY_NOERR(DebuggerEnter)
CLASSIX_MEMORY_NOERR(DebuggerExit)
CLASSIX_MEMORY_NOERR(DebuggerPoll)
CLASSIX_MEMORY_NOERR(DebuggerLockMemory)
CLASSIX_MEMORY_NOERR(DebuggerUnlockMemory)
CLASSIX_MEMORY_NOERR(DebuggerGetMax)
CLASSIX_MEMORY_NOERR(EnterSupervisorMode)
CLASSIX_MEMORY_NOERR(PageFaultFatal)
CLASSIX_MEMORY_NOERR(GZSaveHnd)
CLASSIX_MEMORY_NOERR(GetPageState)

// LogicalToPhysicalTable: a logical {address, count} followed by eight
// physical ones. Classic memory without VM maps one to one.
CLASSIX_TOOLBOX(GetPhysical) {
  const uint32_t table = state->r3, count_address = state->r4;
  if (!table || !count_address) {
    state->r3 = static_cast<uint32_t>(-50);
    return;
  }
  write32(globals, table + 8, read32(globals, table));
  write32(globals, table + 12, read32(globals, table + 4));
  write32(globals, count_address, read32(globals, table + 4) ? 1 : 0);
  state->r3 = 0;
}

CLASSIX_TOOLBOX(DeferUserFn) {
  classix_toolbox_call_guest(globals, state, state->r3, 0x000000c1, {state->r4});
  state->r3 = 0;
}

static void block_zero(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  if (state->r4) std::memset(globals->allocator.ToPointer<uint8_t>(state->r3), 0, state->r4);
}
CLASSIX_TOOLBOX(BlockZero) { block_zero(globals, state); }
CLASSIX_TOOLBOX(BlockZeroUncached) { block_zero(globals, state); }
CLASSIX_TOOLBOX(BlockMoveUncached) { InterfaceLib_BlockMove(globals, state); }
CLASSIX_TOOLBOX(BlockMoveDataUncached) { InterfaceLib_BlockMoveData(globals, state); }

namespace classix_tb {
uint32_t handle_size(Globals* g, State* state, uint32_t handle) {
  return handle ? call(InterfaceLib_GetHandleSize, g, state, {handle}) : 0;
}

uint32_t new_handle(Globals* g, State* state, uint32_t size, bool clear) {
  return call(clear ? InterfaceLib_NewHandleClear : InterfaceLib_NewHandle, g, state, {size});
}

uint32_t new_ptr(Globals* g, State* state, uint32_t size, bool clear) {
  return call(clear ? InterfaceLib_NewPtrClear : InterfaceLib_NewPtr, g, state, {size});
}

int16_t set_handle_size(Globals* g, State*, uint32_t handle, uint32_t size) {
  const int16_t error = resize_handle(g, handle, size);
  set_error(g, error);
  return error;
}

uint32_t handle_from_bytes(Globals* g, State* state, const void* bytes, uint32_t size) {
  const uint32_t handle = new_handle(g, state, size, false);
  if (handle && size) std::memcpy(ptr(g, deref(g, handle)), bytes, size);
  return handle;
}
}  // namespace classix_tb
