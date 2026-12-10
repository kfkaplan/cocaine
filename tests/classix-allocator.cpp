#include "kernel/classix_allocator.h"
#include "kernel/classix_pointer_memory.h"
#include "Interpreter.h"

#include <cstdio>
#include <cstring>
#include <limits>

namespace {
bool check(bool condition, const char* message) {
  if (!condition) std::fprintf(stderr, "FAIL %s\n", message);
  return condition;
}
}  // namespace

int main() {
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
    return 1;
  }

  bool ok = true;
  {
    ClassixGuestAllocator allocator(memory);
    ok &= check(allocator.LargestClassixHandlePayload() ==
                    static_cast<uint32_t>(std::numeric_limits<int32_t>::max()),
                "large MaxMem snapshots must fit in a signed Classic Size");
    const auto low_memory = allocator.GetDetails(0x0b22);
    ok &= check(low_memory && low_memory->GetAllocationName() == "Classic low-memory globals",
                "Classic low-memory globals must be tracked");
    ok &= check(!allocator.GetDetails(0), "the null guest pointer must remain invalid");
    ok &= check(allocator.ToPointer<uint8_t>(0) == nullptr,
                "null pointers must remain null in APIs");
    ok &= check(memory.range_ok(0x0b22, 2, GuestMemory::kRead | GuestMemory::kWrite),
                "Classic low-memory globals must be readable and writable");
    ok &= check(memory.r16(0x0b22) == 0, "Classic low-memory globals must start zeroed");
    memory.w16(0x0b22, 0x0200);
    ok &= check(memory.r16(0x0b22) == 0x0200, "Classic low-memory globals must retain writes");

    PPCVM::MachineState cpu{};
    PPCVM::Execution::Interpreter interpreter(allocator, cpu);
    memory.w32(0, 0x12345678);
    cpu.r4 = 0;
    interpreter.lbz(PPCVM::Instruction(0x88640000));
    ok &= check(cpu.r3 == 0x12, "PPC byte loads read the mapped zero address");
    interpreter.lhz(PPCVM::Instruction(0xa0640000));
    ok &= check(cpu.r3 == 0x1234, "PPC halfword loads read mapped low memory");
    interpreter.lwz(PPCVM::Instruction(0x80640000));
    ok &= check(cpu.r3 == 0x12345678, "PPC word loads read mapped low memory");
    cpu.r5 = 0;
    interpreter.lbzx(PPCVM::Instruction((31u << 26) | (3u << 21) |
                                       (4u << 16) | (5u << 11) | (87u << 1)));
    ok &= check(cpu.r3 == 0x12, "indexed PPC loads read mapped low memory");
    interpreter.lmw(PPCVM::Instruction(0xbbe40000));
    ok &= check(cpu.gpr[31] == 0x12345678, "PPC multiple loads read mapped low memory");
    interpreter.lswi(PPCVM::Instruction((31u << 26) | (3u << 21) |
                                       (4u << 11) | (597u << 1)));
    ok &= check(cpu.r3 == 0x12345678, "PPC string loads read mapped low memory");
    bool rejected_large_read = false;
    try {
      allocator.GetInstructionReadPointer(0, 0x1001);
    } catch (const Common::AccessViolationException&) {
      rejected_large_read = true;
    }
    ok &= check(rejected_large_read, "PPC low-memory reads stay within the mapped page");
    memory.w8(0, 0);
    memory.w8(0x80, 0);
    cpu.r4 = 0;
    interpreter.lbz(PPCVM::Instruction(0x88040000));
    ok &= check(cpu.r0 == 0, "a zero low-memory byte is not substituted");
    cpu.r4 = 0x80;
    interpreter.lbz(PPCVM::Instruction(0x88040000));
    ok &= check(cpu.r0 == 0, "PPC loads can continue through low memory");
    cpu.r4 = 0;
    bool rejected_store = false;
    try {
      interpreter.stb(PPCVM::Instruction(0x98640000));
    } catch (const Common::AccessViolationException&) {
      rejected_store = true;
    }
    ok &= check(rejected_store && memory.r8(0) == 0,
                "PPC stores through a null pointer still fail");
    memory.w32(0, 0);

    Common::AllocationDetails details("test allocation", 64);
    auto* bytes = allocator.Allocate(details, 64);
    const uint32_t address = allocator.ToIntPtr(bytes);
    ok &= check(address != 0, "guest pointers must have nonzero addresses");
    ok &= check(allocator.ToPointer<uint8_t>(address) == bytes, "pointer conversion must round-trip");
    ok &= check(memory.range_ok(address, 64, GuestMemory::kRead | GuestMemory::kWrite),
                "ordinary allocations must be readable and writable");
    bytes[63] = 0x5a;
    ok &= check(memory.r8(address + 63) == 0x5a, "host and guest must share allocation bytes");
    uint8_t copied = 0;
    ok &= check(allocator.ReadGuestMemory(address + 63, &copied, 1) && copied == 0x5a,
                "guest memory reads must accept tracked allocations");
    const auto tail_details = allocator.GetDetails(address + 63);
    ok &= check(tail_details && tail_details->GetAllocationName() == "test allocation",
                "allocation metadata must cover its full range");
    ok &= check(allocator.GetAllocationOffset(address + 63) == 63, "allocation offsets must be exact");
    std::shared_ptr<const Common::AllocationDetails> try_details;
    uint32_t try_offset = 0;
    ok &= check(allocator.TryGetAllocationInfo(address + 63, try_details, try_offset) &&
                    try_details && try_details->GetAllocationName() == "test allocation" &&
                    try_offset == 63,
                "nonblocking allocation lookup must return metadata and offset");
    ok &= check(allocator.GetUpperAllocation(address) > address, "upper allocation lookup must advance");
    allocator.Deallocate(bytes);
    ok &= check(!allocator.GetDetails(address), "deallocated addresses must lose metadata");
    ok &= check(!memory.any_mapped(address, memory.host_page()), "deallocation must release mapped pages");

    auto* handleBytes = allocator.Allocate(
        Common::AllocationDetails("Classic handle with word tail", 9646 + 4), 9646 + 4);
    const uint32_t handleAddress = allocator.ToIntPtr(handleBytes);
    handleBytes[9648] = 0x12;
    handleBytes[9649] = 0x34;
    cpu.gpr[29] = handleAddress + 9648;
    bool tailReadable = true;
    try {
      interpreter.lwz(PPCVM::Instruction(0x801d0000));
    } catch (const Common::AccessViolationException&) {
      tailReadable = false;
    }
    ok &= check(tailReadable && cpu.r0 == 0x12340000,
                "PPC word-tail reads may include zeroed physical heap alignment padding");
    ok &= check(allocator.GetDetails(handleAddress)->Size() == 9650 &&
                    allocator.GetContiguousAccessibleSize(handleAddress + 9648, 4) == 2,
                "physical alignment padding must not change logical allocation sizes");
    bool slackReadable = true;
    try {
      slackReadable = *static_cast<uint8_t*>(
                          allocator.GetInstructionReadPointer(handleAddress + 9652, 1)) == 0;
    } catch (const Common::AccessViolationException&) {
      slackReadable = false;
    }
    ok &= check(slackReadable, "PPC reads just past a block see zeroed heap slack");
    const uint32_t mappedEnd = handleAddress +
        static_cast<uint32_t>((9650 + memory.host_page() - 1) & ~(memory.host_page() - 1));
    bool mappedEndRejected = false;
    try {
      allocator.GetInstructionReadPointer(mappedEnd, 1);
    } catch (const Common::AccessViolationException&) {
      mappedEndRejected = true;
    }
    ok &= check(mappedEndRejected, "PPC reads must not pass the block's mapped pages");
    allocator.Deallocate(handleBytes);
    bool freedTailRejected = false;
    try {
      allocator.GetInstructionReadPointer(handleAddress + 9648, 4);
    } catch (const Common::AccessViolationException&) {
      freedTailRejected = true;
    }
    ok &= check(freedTailRejected, "alignment padding must not make freed blocks readable");

    Classix68kPointerMemory pointers(allocator);
    uint32_t callback_pointer = 0;
    ok &= check(pointers.allocate(7, true, callback_pointer) == 0 && callback_pointer,
                "68k callback pointer allocation succeeds");
    ok &= check(memory.r8(callback_pointer) == 0 && memory.r8(callback_pointer + 6) == 0,
                "cleared 68k callback pointer is initialized");
    ok &= check(pointers.operation(callback_pointer, false) == 7,
                "a later callback can query the original requested pointer size");
    ok &= check(pointers.operation(callback_pointer + 1, true) == -111,
                "interior addresses cannot dispose a callback pointer");
    ok &= check(pointers.operation(callback_pointer, true) == 0 &&
                    !allocator.GetDetails(callback_pointer),
                "a later callback can dispose its pointer");
    ok &= check(pointers.operation(callback_pointer, true) == -111,
                "a callback pointer cannot be disposed twice");

    uint32_t externally_freed = 0;
    ok &= check(pointers.allocate(8, false, externally_freed) == 0,
                "allocate pointer for external disposal");
    allocator.Deallocate(allocator.ToPointer<void>(externally_freed));
    auto* replacement = allocator.Allocate(Common::AllocationDetails("replacement", 8), 8);
    const uint32_t replacement_address = allocator.ToIntPtr(replacement);
    ok &= check(replacement_address == externally_freed,
                "test exercises reuse of the freed guest address");
    ok &= check(pointers.operation(externally_freed, true) == -111,
                "externally freed pointer must not dispose a reused allocation");
    pointers.release();
    ok &= check(allocator.GetDetails(replacement_address) != nullptr,
                "pointer cleanup must leave unrelated allocations intact");
    allocator.Deallocate(static_cast<void*>(replacement));

    ok &= check(pointers.allocate(8, false, externally_freed) == 0,
                "allocate pointer for unload after external disposal");
    allocator.Deallocate(allocator.ToPointer<void>(externally_freed));
    replacement = allocator.Allocate(Common::AllocationDetails("replacement at unload", 8), 8);
    ok &= check(allocator.ToIntPtr(replacement) == externally_freed,
                "test exercises a reused guest address during cleanup");
    pointers.release();
    ok &= check(allocator.GetDetails(externally_freed) != nullptr,
                "guest unload must not free a replacement allocation");
    allocator.Deallocate(static_cast<void*>(replacement));

    auto* padding = allocator.Allocate(
        Common::AllocationDetails("alias test padding", 0x1000000), 0x1000000);
    uint32_t aliased_pointer = 0;
    ok &= check(pointers.allocate(7, false, aliased_pointer) == 0 &&
                    aliased_pointer > 0x00ffffff,
                "allocate a 68k callback pointer above the 24-bit range");
    const uint32_t alias = aliased_pointer & 0x00ffffff;
    ok &= check(pointers.resolve_alias(alias + 6, 1) == aliased_pointer + 6,
                "a later callback resolves the pointer's 24-bit alias");
    ok &= check(pointers.resolve_alias(alias + 8, 1) == 0,
                "the alias does not extend beyond the allocation");
    ok &= check(pointers.operation(aliased_pointer, true) == 0 &&
                    pointers.resolve_alias(alias, 1) == 0,
                "disposing a pointer removes its alias");
    allocator.Deallocate(static_cast<void*>(padding));

    uint32_t pending = 0;
    ok &= check(pointers.allocate(0, false, pending) == 0 &&
                    pointers.operation(pending, false) == 0,
                "zero-sized pointers preserve their logical size");
    pointers.release();
    ok &= check(!allocator.GetDetails(pending),
                "remaining callback pointers are released with their guest");
    pending = 1;
    ok &= check(pointers.allocate(0x80000000, false, pending) == -108 && pending == 0,
                "oversized callback allocations fail without returning a pointer");

    constexpr uint32_t stackAddress = 0x400000;
    ok &= check(memory.map(stackAddress, 64, GuestMemory::kRead | GuestMemory::kWrite),
                "test guest stack must be mappable");
    memory.w8(stackAddress, 3);
    memory.copy_out(stackAddress + 1, "abc", 3);
    char stackString[3] = {};
    ok &= check(!allocator.GetDetails(stackAddress),
                "guest stack memory must not appear as a tracked allocation");
    ok &= check(allocator.ReadGuestMemory(stackAddress + 1, stackString,
                                          sizeof(stackString)) &&
                    std::memcmp(stackString, "abc", sizeof(stackString)) == 0,
                "guest memory reads must support mapped stack memory");
    ok &= check(!allocator.ReadGuestMemory(stackAddress + GuestMemory::kPageSize,
                                           &copied, 1),
                "guest memory reads must reject unmapped ranges");
    memory.unmap(stackAddress, 64);

    const uint32_t invalid = allocator.CreateInvalidAddress(
        Common::AllocationDetails("invalid sentinel", 4));
    ok &= check(invalid != 0 && !memory.range_ok(invalid, 1, GuestMemory::kRead),
                "invalid sentinels must remain inaccessible");
    const auto invalid_details = allocator.GetDetails(invalid);
    ok &= check(invalid_details && invalid_details->GetAllocationName() == "invalid sentinel",
                "invalid sentinels must retain diagnostic metadata");

    const uint32_t automatic_address = [&allocator] {
      auto allocation = allocator.AllocateAuto("automatic allocation", 32);
      return allocation.GetVirtualAddress();
    }();
    ok &= check(automatic_address != 0 && !allocator.GetDetails(automatic_address),
                "RAII allocations must release their guest range");

    auto* first = allocator.AllocateClassicHeap("first heap block", 100);
    auto* middle = allocator.AllocateClassicHeap("middle heap block", 200);
    auto* last = allocator.AllocateClassicHeap("last heap block", 100);
    const uint32_t first_address = allocator.ToIntPtr(first);
    const uint32_t middle_address = allocator.ToIntPtr(middle);
    const uint32_t last_address = allocator.ToIntPtr(last);
    ok &= check(middle_address == first_address + 104 && last_address == middle_address + 204,
                "Classic heap blocks share backing without host-page gaps");
    first[96] = 0x12;
    first[97] = 0x34;
    first[98] = 0x56;
    first[99] = 0x78;
    cpu.r4 = middle_address - 8;
    interpreter.lwz(PPCVM::Instruction(0x80640000));
    ok &= check(cpu.r3 == 0x12345678, "PPC reads see actual neighboring heap bytes");
    ok &= check(allocator.GetDetails(middle_address)->Size() == 200 &&
                    allocator.GetContiguousAccessibleSize(middle_address + 199, 4) == 1,
                "shared backing does not extend logical allocation bounds");
    allocator.Deallocate(first);
    ok &= check(!allocator.GetDetails(first_address) &&
                    allocator.GetContiguousAccessibleSize(first_address, 4) == 0,
                "freed heap blocks lose logical allocation access");
    cpu.r4 = middle_address - 8;
    interpreter.lwz(PPCVM::Instruction(0x80640000));
    ok &= check(cpu.r3 == 0x12345678, "freed heap bytes remain physically readable");
    allocator.Deallocate(middle);
    auto* reused = allocator.AllocateClassicHeap("coalesced heap block", 300);
    ok &= check(allocator.ToIntPtr(reused) == first_address && reused[96] == 0 &&
                    allocator.GetDetails(last_address) != nullptr,
                "adjacent free blocks coalesce and reuse clears only the new block");
    allocator.Deallocate(reused);
    allocator.Deallocate(last);
    bool huge_rejected = false;
    try {
      allocator.AllocateClassicHeap("oversized heap block",
                                    uint64_t{std::numeric_limits<uint32_t>::max()} + 1);
    } catch (const std::bad_alloc&) {
      huge_rejected = true;
    }
    ok &= check(huge_rejected, "oversized Classic heap allocations fail");
    bool invalid_read_rejected = false;
    try {
      allocator.GetInstructionReadPointer(invalid, 1);
    } catch (const Common::AccessViolationException&) {
      invalid_read_rejected = true;
    }
    ok &= check(invalid_read_rejected, "shared heap does not expose invalid sentinels");
  }
  {
    GuestMemory constrained;
    if (!constrained.init(true, error)) {
      std::fprintf(stderr, "cannot initialize constrained guest memory: %s\n", error.c_str());
      return 1;
    }
    constexpr uint32_t gap = 0x10000000;
    const uint64_t page = constrained.host_page();
    const uint64_t gap_size = 10 * page + GuestMemory::kPageSize;
    uint32_t region_address = 0;
    {
      ClassixGuestAllocator allocator(constrained);
      ok &= check(constrained.map(0x1000, gap - 0x1000, 0) &&
                      constrained.map(gap + gap_size, GuestMemory::kSpan - gap - gap_size, 0),
                  "constrain guest address space for heap capacity");
      const uint32_t expected = static_cast<uint32_t>(((gap_size - page) / page) * page - 8);
      ok &= check(allocator.LargestClassixHandlePayload() == expected,
                  "heap capacity accounts for mapping and handle overhead");
      bool rejected = false;
      try {
        allocator.AllocateClassicHeap("oversized constrained handle", uint64_t{expected} + 5);
      } catch (const std::bad_alloc&) {
        rejected = true;
      }
      ok &= check(rejected, "allocation above constrained capacity fails");
      auto* block = allocator.AllocateClassicHeap("constrained handle", expected + 4);
      region_address = allocator.ToIntPtr(block);
      ok &= check(region_address && allocator.LargestClassixHandlePayload() < expected,
                  "heap falls back to a smaller region when the default cannot fit");
      bool boundary_rejected = false;
      try {
        allocator.GetInstructionReadPointer(region_address + 9 * page - 1, 2);
      } catch (const Common::AccessViolationException&) {
        boundary_rejected = true;
      }
      ok &= check(boundary_rejected, "PPC reads cannot cross the end of a heap region");
      allocator.Deallocate(block);
      ok &= check(allocator.LargestClassixHandlePayload() == expected,
                  "freed heap space remains available when guest address space is exhausted");
    }
    ok &= check(!constrained.any_mapped(region_address, 1),
                "allocator destruction unmaps its shared heap regions");
  }
  return ok ? 0 : 1;
}
