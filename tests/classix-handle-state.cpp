#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"

#include <sys/xattr.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <new>
#include <stdexcept>
#include <string>

namespace {
void put16(uint8_t* bytes, size_t offset, uint16_t value) {
  bytes[offset] = value >> 8;
  bytes[offset + 1] = value;
}
void put32(uint8_t* bytes, size_t offset, uint32_t value) {
  put16(bytes, offset, value >> 16);
  put16(bytes, offset + 2, value);
}

using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
InterfaceLib::Globals* globals;
bool failed = false;

void check(bool condition, const char* what) {
  if (!condition) {
    std::fprintf(stderr, "classix-handle-state: %s\n", what);
    failed = true;
  }
}

uint32_t call(Call function, uint32_t r3, uint32_t r4 = 0) {
  PPCVM::MachineState state{};
  state.r3 = r3;
  state.r4 = r4;
  function(globals, &state);
  return state.r3;
}

bool throws(Call function) {
  try {
    call(function, 0);
  } catch (const std::invalid_argument&) {
    return true;
  }
  return false;
}
}

int main(int argc, char** argv) {
  if (argc != 4) return 1;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    std::fprintf(stderr, "cannot load InterfaceLib: %s\n", dlerror());
    return 1;
  }
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Unload = void (*)(InterfaceLib::Globals*);
  const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  const auto configure = reinterpret_cast<void (*)(const char*, const char*)>(
      dlsym(library, "classix_configure_color_manager"));
  auto symbol = [&](const char* name) {
    return reinterpret_cast<Call>(dlsym(library, (std::string("InterfaceLib_") + name).c_str()));
  };
  const Call newHandle = symbol("NewHandle"), disposeHandle = symbol("DisposeHandle"),
             newPtr = symbol("NewPtr"), disposePtr = symbol("DisposePtr"),
             maxMem = symbol("MaxMem"),
             getState = symbol("HGetState"), setState = symbol("HSetState"),
             lock = symbol("HLock"), lockHi = symbol("HLockHi"), unlockHandle = symbol("HUnlock"),
             purge = symbol("HPurge"), noPurge = symbol("HNoPurge"),
             setRBit = symbol("HSetRBit"), clrRBit = symbol("HClrRBit"),
             getResource = symbol("GetResource"), addResource = symbol("AddResource"),
             detachResource = symbol("DetachResource"),
             munger = symbol("Munger"), getSize = symbol("GetHandleSize"),
             memError = symbol("MemError");
  if (!load || !unload || !configure || !munger || !getSize || !memError ||
      !newHandle || !disposeHandle || !newPtr || !disposePtr || !maxMem ||
      !getState || !setState || !lock ||
      !lockHi || !unlockHandle || !purge || !noPurge || !setRBit || !clrRBit || !getResource ||
      !addResource || !detachResource) {
    std::fprintf(stderr, "InterfaceLib is missing a handle entry point\n");
    return 1;
  }

  // One 'snd ' 128 resource marked resLocked | resPurgeable.
  std::array<uint8_t, 314> fork{};
  put32(fork.data(), 0, 256);
  put32(fork.data(), 4, 264);
  put32(fork.data(), 8, 8);
  put32(fork.data(), 12, 50);
  put32(fork.data(), 256, 4);
  std::memcpy(fork.data() + 260, "abcd", 4);
  put16(fork.data(), 264 + 24, 28);
  put16(fork.data(), 264 + 26, 50);
  put16(fork.data(), 264 + 28, 0);
  std::memcpy(fork.data() + 264 + 30, "snd ", 4);
  put16(fork.data(), 264 + 34, 0);
  put16(fork.data(), 264 + 36, 10);
  put16(fork.data(), 264 + 38, 128);
  put16(fork.data(), 264 + 40, 0xffff);
  fork[264 + 42] = 0x30;
  char path[] = "classix-handle-state-XXXXXX";
  const int fd = mkstemp(path);
  if (fd < 0) return 1;
  const bool forkWritten =
      fsetxattr(fd, "com.apple.ResourceFork", fork.data(), fork.size(), 0, 0) == 0;
  close(fd);
  if (!forkWritten) {
    std::perror("cannot create test resource fork");
    unlink(path);
    return 1;
  }

  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
    unlink(path);
    return 1;
  }
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  unsetenv("COCAINE_SYSROOT");
  managers.ResourceManager().LoadFileResources(path);
  unlink(path);
  globals = load(&allocator, &managers);
  configure(argv[2], argv[3]);
  auto state = [&](uint32_t handle) { return static_cast<uint8_t>(call(getState, handle)); };

  const uint32_t pointerBlock = call(newPtr, 0x1110);
  const auto pointerAllocation = allocator.GetDetails(pointerBlock);
  std::memset(allocator.ToPointer<void>(pointerBlock), 0x5a, 0x1110);
  call(disposePtr, pointerBlock + 8);
  check(static_cast<int32_t>(call(memError, 0)) == -111 &&
            allocator.GetDetails(pointerBlock) == pointerAllocation &&
            allocator.ToPointer<uint8_t>(pointerBlock)[0] == 0x5a &&
            allocator.ToPointer<uint8_t>(pointerBlock)[0x110f] == 0x5a,
        "DisposePtr did not report memWZErr and preserve an interior pointer's allocation");
  call(disposePtr, pointerBlock);
  check(call(memError, 0) == 0 && !allocator.GetDetails(pointerBlock),
        "DisposePtr did not clear the error and release the original base pointer");
  call(disposePtr, pointerBlock);
  check(static_cast<int32_t>(call(memError, 0)) == -111,
        "DisposePtr did not report memWZErr for a freed pointer");
  call(disposePtr, 0);
  check(call(memError, 0) == 0, "DisposePtr(nil) did not remain a successful no-op");

  auto munge = [&](uint32_t h, uint32_t offset, uint32_t search, uint32_t searchSize,
                   uint32_t replacement, uint32_t replacementSize) {
    PPCVM::MachineState args{};
    args.r3 = h;
    args.r4 = offset;
    args.r5 = search;
    args.r6 = searchSize;
    args.r7 = replacement;
    args.r8 = replacementSize;
    munger(globals, &args);
    return static_cast<int32_t>(args.r3);
  };
  const uint32_t text = call(newHandle, 19);
  const uint32_t search = call(newPtr, 5);
  const uint32_t replacement = call(newPtr, 7);
  auto* soundResource = managers.ResourceManager().GetRawResource("snd ", 128);
  check(soundResource && text == allocator.ToIntPtr(&soundResource->handle()) + 12,
        "loaded resources and Memory Manager allocations do not share the Classic heap");
  check(replacement == search + 12, "Memory Manager pointers do not share the Classic heap");
  std::memcpy(allocator.ToPointer<void>(search), "<DST>", 5);
  std::memcpy(allocator.ToPointer<void>(replacement), "[Error]", 7);
  auto* textMaster = allocator.ToPointer<Common::UInt32>(text);
  std::memcpy(allocator.ToPointer<void>(textMaster->Get()), "abc<DST>12345678901", 19);
  check(munge(text, 0, search, 5, replacement, 7) == 10 &&
            call(getSize, text) == 21 &&
            std::memcmp(allocator.ToPointer<void>(textMaster->Get()),
                        "abc[Error]12345678901", 21) == 0,
        "Munger did not grow and replace the observed placeholder");
  const uint32_t grown = textMaster->Get();
  bool grown_has_neighbor = true;
  try {
    allocator.GetInstructionReadPointer(grown - 1, 1);
  } catch (const Common::AccessViolationException&) {
    grown_has_neighbor = false;
  }
  check(grown_has_neighbor, "Munger relocated handle data outside the Classic heap");
  check(munge(text, 0, search, 5, replacement, 7) == -1 &&
            textMaster->Get() == grown && call(getSize, text) == 21,
        "Munger changed the handle on a failed search");
  check(munge(text, 0, replacement, 7, 0, 0) == 3 &&
            call(getSize, text) == 21,
        "Munger search-only changed the handle");
  check(munge(text, 3, 0, 7, 0, 0) == 3 && call(getSize, text) == 14 &&
            std::memcmp(allocator.ToPointer<void>(textMaster->Get()), "abc12345678901", 14) == 0,
        "Munger did not delete the selected bytes");
  check(munge(text, 3, 0, 0, textMaster->Get(), 3) == 6 &&
            call(getSize, text) == 17 &&
            std::memcmp(allocator.ToPointer<void>(textMaster->Get()), "abcabc12345678901", 17) == 0,
        "Munger did not snapshot an aliased insertion");
  call(lock, text);
  const uint32_t lockedData = textMaster->Get();
  check(munge(text, 0, 0, 0, replacement, 2) == 2 &&
            textMaster->Get() == lockedData && call(getSize, text) == 19,
        "Munger could not grow a locked handle within its existing allocation");
  const int32_t lockedResult = munge(text, 0, 0, 0, replacement, 7);
  const int32_t lockedError = static_cast<int32_t>(call(memError, 0));
  check(lockedResult == 0 && lockedError == -108 &&
            textMaster->Get() == lockedData && call(getSize, text) == 19,
        "Munger grew or moved a locked handle");
  call(unlockHandle, text);
  call(disposeHandle, text);
  check(!allocator.GetDetails(grown), "DisposeHandle leaked Munger's relocated data");
  const uint32_t emptyText = call(newHandle, 0);
  check(munge(emptyText, 0, 0, 0, replacement, 7) == 7 &&
            call(getSize, emptyText) == 7 &&
            std::memcmp(allocator.ToPointer<void>(
                            allocator.ToPointer<Common::UInt32>(emptyText)->Get()),
                        "[Error]", 7) == 0,
        "Munger did not insert into a zero-length handle");
  call(disposeHandle, emptyText);
  const uint32_t separateHandle = call(newHandle, 0);
  auto* separateData = static_cast<Common::Allocator&>(allocator).Allocate(
      "separate handle data", 3);
  std::memcpy(separateData, "abc", 3);
  const uint32_t oldSeparate = allocator.ToIntPtr(separateData);
  allocator.ToPointer<Common::UInt32>(separateHandle)->Set(oldSeparate);
  globals->inverseTableData[separateHandle] = oldSeparate;
  check(munge(separateHandle, 0, 0, 0, replacement, 7) == 7 &&
            call(getSize, separateHandle) == 10 &&
            !allocator.GetDetails(oldSeparate) &&
            std::memcmp(allocator.ToPointer<void>(
                            allocator.ToPointer<Common::UInt32>(separateHandle)->Get()),
                        "[Error]abc", 10) == 0,
        "Munger did not preserve independently owned handle data");
  const uint32_t heapSeparate = allocator.ToPointer<Common::UInt32>(separateHandle)->Get();
  auto* isolated = static_cast<Common::Allocator&>(allocator).Allocate("read-only fixture", 10);
  std::memcpy(isolated, allocator.ToPointer<void>(heapSeparate), 10);
  const uint32_t newSeparate = allocator.ToIntPtr(isolated);
  allocator.ToPointer<Common::UInt32>(separateHandle)->Set(newSeparate);
  globals->inverseTableData[separateHandle] = newSeparate;
  globals->handleStates.at(separateHandle).mungerAddress = newSeparate;
  allocator.Deallocate(allocator.ToPointer<void>(heapSeparate));
  check(memory.protect(newSeparate, 10, GuestMemory::kRead),
        "could not protect the search-only fixture");
  check(munge(separateHandle, 0, replacement, 7, 0, 0) == 0,
        "Munger search-only requires writable handle data");
  bool rejectedReadOnly = false;
  try {
    munge(separateHandle, 0, replacement, 7, search, 5);
  } catch (const std::runtime_error&) {
    rejectedReadOnly = true;
  }
  check(rejectedReadOnly, "Munger modified read-only handle data");
  check(memory.protect(newSeparate, 10, GuestMemory::kRead | GuestMemory::kWrite),
        "could not restore the search-only fixture");
  call(disposeHandle, separateHandle);
  check(!allocator.GetDetails(newSeparate), "DisposeHandle leaked separately owned Munger data");
  call(disposePtr, search);
  call(disposePtr, replacement);

  const uint32_t handle = call(newHandle, 16);
  auto* master = allocator.ToPointer<Common::UInt32>(handle);
  const uint32_t data = master->Get();
  std::memset(allocator.ToPointer<uint8_t>(data), 0x5a, 16);
  check(state(handle) == 0, "a new handle is not unlocked and unpurgeable");

  // HPurge only marks the block: it stays allocated with its data.
  call(purge, handle);
  call(purge, handle);
  check(state(handle) == 0x40, "HPurge did not mark the handle purgeable");
  check(master->Get() == data && allocator.IsGuestMemoryAccessible(data, 16) &&
            allocator.ToPointer<uint8_t>(data)[15] == 0x5a,
        "HPurge emptied or moved the handle");
  call(lock, handle);
  check(state(handle) == 0xc0, "a locked block lost its purgeable flag");
  check(call(getState, handle) == 0xffffffc0, "HGetState did not return a sign-extended SInt8");
  call(unlockHandle, handle);
  check(state(handle) == 0x40, "HUnlock changed the purgeable flag");
  call(noPurge, handle);
  check(state(handle) == 0, "HNoPurge did not clear the purgeable flag");
  call(lockHi, handle);
  check(state(handle) == 0x80, "HLockHi did not lock the handle");
  call(unlockHandle, handle);

  auto invalidHandle = [&](uint32_t address, const char* what) {
    check(call(getState, address) == static_cast<uint32_t>(-111), what);
    call(purge, address);
    call(setState, address, 0xe0);
    check(call(getState, address) == static_cast<uint32_t>(-111), what);
    check(globals->handleStates.find(address) == globals->handleStates.end(),
          "an invalid handle acquired a state entry");
  };

  // Mapped memory is not necessarily owned by the Classix allocator.
  const uint32_t untracked = memory.map_alone(
      memory.host_page(), GuestMemory::kRead | GuestMemory::kWrite,
      0x1000, GuestMemory::kSpan);
  check(untracked != 0, "could not map an untracked handle fixture");
  if (untracked) {
    allocator.ToPointer<Common::UInt32>(untracked)->Set(data);
    check(!allocator.GetDetails(untracked), "untracked fixture has allocation metadata");
    invalidHandle(untracked, "mapped untracked memory was accepted as a handle");
    memory.unmap(untracked, memory.host_page());
  }

  // Accessible page padding and a master pointer straddling an allocation's
  // logical end must be rejected before the master pointer is read.
  auto* boundedBytes = static_cast<Common::Allocator&>(allocator).Allocate(
      "bounded handle fixture", 16);
  const uint32_t bounded = allocator.ToIntPtr(boundedBytes);
  std::memset(boundedBytes, 0x5a, 20);
  invalidHandle(bounded + 16, "allocation padding was accepted as a handle");
  invalidHandle(bounded + 14, "a partial master pointer was accepted as a handle");
  std::memset(boundedBytes + 16, 0, 4);
  invalidHandle(bounded + 16, "zero-filled allocation padding was treated as an empty handle");

  // A real master pointer need not be at the allocation's start.
  const uint32_t embedded = bounded + 4;
  allocator.ToPointer<Common::UInt32>(embedded)->Set(data);
  check(state(embedded) == 0, "an embedded handle was rejected");
  call(purge, embedded);
  call(lock, embedded);
  check(state(embedded) == 0xc0, "an embedded handle did not retain its flags");
  call(noPurge, embedded);
  call(unlockHandle, embedded);
  check(state(embedded) == 0, "an embedded handle's flags could not be cleared");
  allocator.Deallocate(boundedBytes);

  // HSetState restores what HGetState returned, ignoring the reserved low bits.
  call(lock, handle);
  call(setRBit, handle);
  const uint32_t saved = call(getState, handle);
  check(static_cast<uint8_t>(saved) == 0xa0, "HSetRBit did not mark a resource handle");
  call(setState, handle, 0x5f);
  check(state(handle) == 0x40, "HSetState did not replace the flags");
  call(setState, handle, saved);
  check(state(handle) == 0xa0, "HSetState did not restore the saved state");
  call(clrRBit, handle);
  check(state(handle) == 0x80, "HClrRBit did not clear the resource flag");
  call(unlockHandle, handle);

  // An empty handle has no block, so no flags: nilHandleErr, and nothing changes.
  master->Set(0);
  check(call(getState, handle) == static_cast<uint32_t>(-109), "an empty handle did not give nilHandleErr");
  call(purge, handle);
  master->Set(data);
  check(state(handle) == 0, "HPurge changed an empty handle");

  check(call(getState, 0) == static_cast<uint32_t>(-109), "a null handle did not give nilHandleErr");
  check(throws(purge) && throws(noPurge) && throws(setRBit) && throws(clrRBit),
        "a null handle was accepted by HPurge, HNoPurge, HSetRBit or HClrRBit");

  // Flags belong to the allocation: a later handle at the same address starts afresh.
  call(purge, handle);
  call(lock, handle);
  call(disposeHandle, handle);
  const uint32_t reused = call(newHandle, 16);
  check(state(reused) == 0, "a new handle inherited a disposed handle's flags");
  call(purge, reused);
  allocator.Deallocate(allocator.ToPointer<void>(reused));
  const uint32_t again = call(newHandle, 16);
  check(again == reused, "allocation reuse fixture did not reuse the handle address");
  check(state(again) == 0, "a new handle inherited flags from a freed allocation");
  call(disposeHandle, again);

  // A resource handle starts from its resLocked and resPurgeable attributes.
  PPCVM::MachineState resourceState{};
  resourceState.r3 = 0x736e6420;
  resourceState.r4 = 128;
  getResource(globals, &resourceState);
  const uint32_t sound = resourceState.r3;
  check(sound != 0, "GetResource did not find the test sound");
  if (sound) {
    check(state(sound) == 0xe0, "a resource handle did not start locked, purgeable and a resource");
    call(unlockHandle, sound);
    call(noPurge, sound);
    check(state(sound) == 0x20, "HUnlock or HNoPurge did not change a resource handle");
    const uint32_t resourceInput = call(newPtr, 6);
    std::memcpy(allocator.ToPointer<void>(resourceInput), "XYZ123", 6);
    check(munge(sound, 2, 0, 0, resourceInput, 6) == 8 &&
              call(getSize, sound) == 10 &&
              std::memcmp(managers.ResourceManager().ResourceForHandle(sound)->begin(),
                          "abXYZ123cd", 10) == 0 &&
              managers.ResourceManager().ResourceForHandle(sound)->end() -
                  managers.ResourceManager().ResourceForHandle(sound)->begin() == 10,
          "Munger did not update a resized resource");
    call(disposePtr, resourceInput);
    call(detachResource, sound);
    check(state(sound) == 0, "DetachResource left the resource flag");
    const uint32_t detachedData = allocator.ToPointer<Common::UInt32>(sound)->Get();
    call(disposeHandle, sound);
    check(!allocator.GetDetails(detachedData), "disposing a resized resource leaked its data");
    PPCVM::MachineState reopened{};
    reopened.r3 = 0x736e6420;
    reopened.r4 = 128;
    getResource(globals, &reopened);
    auto* entry = managers.ResourceManager().ResourceForHandle(reopened.r3);
    check(entry && entry->end() - entry->begin() == 10 &&
              std::memcmp(entry->begin(), "abXYZ123cd", 10) == 0,
          "detaching a resized resource did not preserve the catalog copy");
  }

  // AddResource turns an existing handle into a resource handle without losing its flags.
  const uint32_t added = call(newHandle, 4);
  call(purge, added);
  PPCVM::MachineState addState{};
  addState.r3 = added;
  addState.r4 = 0x54455354;
  addState.r5 = 200;
  addResource(globals, &addState);
  check(state(added) == 0x60, "AddResource did not mark the handle as a resource");

  // Limit free guest addresses without replacing any live allocations.
  const uint32_t grow = memory.map_alone(4, GuestMemory::kRead | GuestMemory::kWrite,
                                         0x1000, GuestMemory::kSpan);
  const uint64_t hostPage = memory.host_page();
  const uint32_t gap = 0x10000000;
  const uint64_t gapSize = 10 * hostPage + GuestMemory::kPageSize;
  check(grow != 0 && !memory.any_mapped(gap, gapSize),
        "could not prepare MaxMem fixture");
  if (grow && !memory.any_mapped(gap, gapSize)) {
    memory.w32(grow, 0x12345678);
    check(memory.protect(grow, 4, GuestMemory::kRead), "could not protect grow pointer");
    bool rejectedReadOnly = false;
    try {
      call(maxMem, grow);
    } catch (const std::invalid_argument&) {
      rejectedReadOnly = true;
    }
    check(rejectedReadOnly && memory.r32(grow) == 0x12345678,
          "MaxMem accepted a read-only grow pointer");
    check(memory.protect(grow, 4, GuestMemory::kRead | GuestMemory::kWrite),
          "could not restore grow pointer");
    uint64_t start = 0;
    for (uint64_t address = 0x1000; address < GuestMemory::kSpan;
         address += GuestMemory::kPageSize) {
      const bool free = (address < gap || address >= gap + gapSize) &&
          !memory.any_mapped(static_cast<uint32_t>(address), GuestMemory::kPageSize);
      if (free && !start) start = address;
      if (!free && start) {
        check(memory.map(static_cast<uint32_t>(start), address - start, 0),
              "could not mask guest address range");
        start = 0;
      }
    }
    if (start)
      check(memory.map(static_cast<uint32_t>(start), GuestMemory::kSpan - start, 0),
            "could not mask final guest address range");

    auto maximum = [&] {
      memory.w32(grow, 0x12345678);
      const uint32_t result = call(maxMem, grow);
      check(memory.r32(grow) == 0, "MaxMem did not write zero grow in guest byte order");
      return result;
    };
    const uint32_t expected = maximum();
    check(expected > gapSize, "MaxMem did not include available heap space");
    const uint32_t ptr = call(newPtr, expected);
    check(ptr && memory.range_ok(ptr, expected, GuestMemory::kWrite),
          "MaxMem result was not allocatable by NewPtr");
    if (ptr) call(disposePtr, ptr);
    const uint32_t reported = maximum();
    const uint32_t maximumHandle = call(newHandle, reported);
    check(reported == expected && maximumHandle &&
              memory.range_ok(memory.r32(maximumHandle), reported, GuestMemory::kWrite),
          "MaxMem result was not allocatable by NewHandle");
    if (maximumHandle) call(disposeHandle, maximumHandle);
    bool tooLarge = false;
    try {
      call(newHandle, expected + 1);
    } catch (const std::bad_alloc&) {
      tooLarge = true;
    }
    check(tooLarge, "handle larger than the available range was allocated");
    check(state(added) == 0x60 && memory.r32(added) != 0,
          "MaxMem unexpectedly purged a resource handle");

    const uint32_t reserved = memory.find_free(3 * hostPage, gap, gap + 3 * hostPage);
    check(reserved == gap && maximum() == expected,
          "MaxMem lost existing heap capacity after reserving guest pages");
    if (reserved) {
      check(memory.map(reserved, 3 * hostPage, 0), "could not release reservation");
      memory.unmap(reserved, 3 * hostPage);
    }
    check(memory.map(gap + static_cast<uint32_t>(4 * hostPage),
                     GuestMemory::kPageSize, 0), "could not map fragment");
    check(maximum() == expected, "MaxMem lost existing heap capacity after a guest mapping");
    const uint32_t shared = memory.map_shared(
        hostPage, 0, gap, gap + 4 * hostPage, [](void*, uint64_t) { return true; },
        GuestMemory::kPageSize);
    check(shared && memory.largest_free_run(shared - GuestMemory::kPageSize, shared) == 0,
          "unmapped shared pages were counted as free");
    check(memory.map(gap, gapSize, 0), "could not close final free range");
    check(maximum() == expected, "MaxMem lost existing heap capacity without a free range");
  }

  unload(globals);
  return failed ? 1 : 0;
}
