#include "kernel/classix_allocator.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>

namespace {
constexpr uint32_t kFirstGuestAddress = 0x1000;
constexpr uint32_t kClassicLowMemorySize = 0x1000;
constexpr uint64_t kClassicHeapRegionSize = 16 * 1024 * 1024;

uint64_t align_up(uint64_t value, uint64_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

class MappingGuard {
 public:
  MappingGuard(GuestMemory& memory, uint32_t address, uint64_t size)
      : memory_(memory), address_(address), size_(size) {}
  ~MappingGuard() {
    if (address_) memory_.unmap(address_, size_);
  }
  void release() { address_ = 0; }

 private:
  GuestMemory& memory_;
  uint32_t address_;
  uint64_t size_;
};
}  // namespace

ClassixGuestAllocator::ClassixGuestAllocator(GuestMemory& memory)
    : memory_(memory),
      low_memory_details_(std::make_shared<Common::AllocationDetails>(
          "Classic low-memory globals", kClassicLowMemorySize)) {
  if (!memory_.map(0, kClassicLowMemorySize, GuestMemory::kRead | GuestMemory::kWrite))
    throw std::runtime_error("cannot map Classic low-memory globals");
}

ClassixGuestAllocator::~ClassixGuestAllocator() {
  for (const auto& [address, range] : ranges_)
    if (!range.heap) memory_.unmap(address, range.mapped_size);
  for (const auto& [address, size] : heap_regions_) memory_.unmap(address, size);
  memory_.unmap(0, kClassicLowMemorySize);
}

uint32_t ClassixGuestAllocator::allocate(const Common::AllocationDetails& details, size_t size,
                                         bool invalid) {
  const uint64_t allocation_size = std::max<size_t>(size, 1);
  if (allocation_size > std::numeric_limits<uint32_t>::max()) throw std::bad_alloc();
  const uint64_t physical_size = align_up(allocation_size, sizeof(uint32_t));

  const uint8_t protection = invalid ? 0 : GuestMemory::kRead | GuestMemory::kWrite;
  const uint32_t address = memory_.map_alone(physical_size, protection, kFirstGuestAddress,
                                              GuestMemory::kSpan);
  if (!address) throw std::bad_alloc();
  const uint64_t mapped_size = align_up(physical_size, memory_.host_page());
  MappingGuard mapping(memory_, address, mapped_size);
  // Classic heaps start out zeroed in practice and old programs rely on it, so
  // never scribble a pattern into new blocks.
  if (!invalid) std::memset(memory_.host(address), 0, physical_size);
  // Keep the metadata vtable in the host binary; Classix modules may unload first.
  auto metadata = std::make_shared<Common::AllocationDetails>(details.GetAllocationName(),
                                                               details.Size());
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto [_, inserted] =
        ranges_.emplace(address, Range{(uint64_t)address + allocation_size, mapped_size, invalid, false,
                                       std::move(metadata)});
    if (!inserted) throw std::logic_error("duplicate Classix guest allocation");
  }
  mapping.release();
  return address;
}

uint32_t ClassixGuestAllocator::CreateInvalidAddress(const Common::AllocationDetails& details) {
  return allocate(details, 4, true);
}

uint8_t* ClassixGuestAllocator::Allocate(const Common::AllocationDetails& details, size_t size) {
  return memory_.host(allocate(details, size, false));
}

uint8_t* ClassixGuestAllocator::AllocateClassicHeap(const std::string& name, size_t size) {
  const uint64_t logical_size = std::max<size_t>(size, 1);
  if (logical_size > std::numeric_limits<uint32_t>::max()) throw std::bad_alloc();
  // Keep zero-length handle targets distinct from the next block's address.
  const uint64_t block_size = align_up(logical_size, sizeof(uint32_t)) + sizeof(uint32_t);
  auto metadata = std::make_shared<Common::AllocationDetails>(name, size);
  std::lock_guard<std::mutex> lock(mutex_);
  auto free = std::find_if(heap_free_.begin(), heap_free_.end(),
                           [block_size](const auto& block) { return block.second >= block_size; });
  if (free == heap_free_.end()) {
    uint64_t region_size = align_up(std::max(kClassicHeapRegionSize, block_size),
                                    memory_.host_page());
    uint32_t region = memory_.map_alone(region_size, GuestMemory::kRead | GuestMemory::kWrite,
                                        kFirstGuestAddress, GuestMemory::kSpan);
    if (!region && block_size < kClassicHeapRegionSize) {
      region_size = align_up(block_size, memory_.host_page());
      region = memory_.map_alone(region_size, GuestMemory::kRead | GuestMemory::kWrite,
                                 kFirstGuestAddress, GuestMemory::kSpan);
    }
    if (!region) throw std::bad_alloc();
    MappingGuard mapping(memory_, region, region_size);
    const auto [region_it, inserted] = heap_regions_.emplace(region, region_size);
    if (!inserted) throw std::logic_error("duplicate Classix heap region");
    try {
      const auto [free_it, free_inserted] = heap_free_.emplace(region, region_size);
      if (!free_inserted) throw std::logic_error("duplicate Classix heap free block");
      free = free_it;
    } catch (...) {
      heap_regions_.erase(region_it);
      throw;
    }
    mapping.release();
  }
  const uint32_t address = free->first;
  const auto [_, inserted] =
      ranges_.emplace(address, Range{uint64_t{address} + logical_size, block_size, false, true,
                                     std::move(metadata)});
  if (!inserted) throw std::logic_error("duplicate Classix heap allocation");
  auto remainder = heap_free_.extract(free);
  if (remainder.mapped() > block_size) {
    remainder.key() += static_cast<uint32_t>(block_size);
    remainder.mapped() -= block_size;
    heap_free_.insert(std::move(remainder));
  }
  std::memset(memory_.host(address), 0, block_size);
  return memory_.host(address);
}

void ClassixGuestAllocator::Deallocate(void* address) {
  if (!address) return;
  const uint32_t guest_address = PointerToIntPtr(address);
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = ranges_.find(guest_address);
  if (found == ranges_.end() || found->second.invalid) return;
  if (found->second.heap) {
    auto [free, inserted] = heap_free_.emplace(guest_address, found->second.mapped_size);
    if (!inserted) throw std::logic_error("duplicate Classix heap free block");
    auto region = heap_regions_.upper_bound(guest_address);
    if (region == heap_regions_.begin()) throw std::logic_error("missing Classix heap region");
    --region;
    const uint64_t region_end = uint64_t{region->first} + region->second;
    auto next = std::next(free);
    if (next != heap_free_.end() && next->first < region_end &&
        uint64_t{free->first} + free->second == next->first) {
      free->second += next->second;
      heap_free_.erase(next);
    }
    if (free != heap_free_.begin()) {
      auto previous = std::prev(free);
      if (previous->first >= region->first &&
          uint64_t{previous->first} + previous->second == free->first) {
        previous->second += free->second;
        heap_free_.erase(free);
      }
    }
  } else {
    memory_.unmap(guest_address, found->second.mapped_size);
  }
  ranges_.erase(found);
}

std::map<uint32_t, ClassixGuestAllocator::Range>::const_iterator
ClassixGuestAllocator::find_range(uint32_t address) const {
  auto found = ranges_.upper_bound(address);
  if (found == ranges_.begin()) return ranges_.end();
  --found;
  return address < found->second.end ? found : ranges_.end();
}

std::shared_ptr<const Common::AllocationDetails> ClassixGuestAllocator::GetDetails(
    uint32_t address) const {
  if (address > 0 && address < kClassicLowMemorySize) return low_memory_details_;
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = find_range(address);
  return found == ranges_.end() ? nullptr : found->second.details;
}

bool ClassixGuestAllocator::TryGetAllocationInfo(
    uint32_t address, std::shared_ptr<const Common::AllocationDetails>& details,
    uint32_t& offset) const {
  if (address > 0 && address < kClassicLowMemorySize) {
    details = low_memory_details_;
    offset = address;
    return true;
  }
  std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
  if (!lock.owns_lock()) return false;
  const auto found = find_range(address);
  if (found == ranges_.end()) {
    details.reset();
    offset = 0;
  } else {
    details = found->second.details;
    offset = address - found->first;
  }
  return true;
}

uint32_t ClassixGuestAllocator::GetUpperAllocation(uint32_t address) const {
  if (address < kClassicLowMemorySize) return kClassicLowMemorySize;
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = ranges_.upper_bound(address);
  return found == ranges_.end() ? std::numeric_limits<uint32_t>::max() : found->first;
}

uint32_t ClassixGuestAllocator::GetAllocationOffset(uint32_t address) const {
  if (address > 0 && address < kClassicLowMemorySize) return address;
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = find_range(address);
  if (found == ranges_.end()) throw std::out_of_range("Classix guest address is not allocated");
  return address - found->first;
}

uint32_t ClassixGuestAllocator::LargestClassixHandlePayload() const {
  static std::once_flag warning;
  std::call_once(warning, [] {
    std::fprintf(stderr, "Classix: MaxMem reports available guest address space; "
                         "Classic heap purging and compaction are unsupported\n");
  });
  const uint64_t run = memory_.largest_free_run(kFirstGuestAddress, GuestMemory::kSpan);
  const uint64_t page = memory_.host_page();
  // map_alone searches for the rounded allocation plus one host page.
  uint64_t capacity = run > page ? ((run - page) / page) * page : 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [_, size] : heap_free_) capacity = std::max(capacity, size);
  }
  const uint64_t overhead = 2 * sizeof(uint32_t);
  const uint64_t payload = capacity > overhead ? capacity - overhead : 0;
  return static_cast<uint32_t>(
      std::min<uint64_t>(payload, std::numeric_limits<int32_t>::max()));
}

void* ClassixGuestAllocator::GetInstructionReadPointer(uint32_t address, size_t size) const {
  if (address == 0 && size != 0 && size <= kClassicLowMemorySize &&
      memory_.range_ok(address, size, GuestMemory::kRead))
    return memory_.host(address);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto region = heap_regions_.upper_bound(address);
    if (region != heap_regions_.begin()) {
      --region;
      const uint64_t end = uint64_t{region->first} + region->second;
      if (address < end && size <= end - address &&
          memory_.range_ok(address, size, GuestMemory::kRead))
        return memory_.host(address);
    }
    auto found = ranges_.upper_bound(address);
    if (found != ranges_.begin()) {
      --found;
      // On a Classic Mac a load just past a block reads the neighbouring heap
      // bytes; programs rely on that (word-tail loops, off-by-one table reads).
      // Allow loads within the block's own zero-filled mapped pages.
      const uint64_t physical_end = uint64_t{found->first} + found->second.mapped_size;
      if (!found->second.heap && !found->second.invalid && uint64_t{address} < physical_end &&
          size <= physical_end - address &&
          memory_.range_ok(address, size, GuestMemory::kRead))
        return memory_.host(address);
    }
  }
  if (!memory_.range_ok(address, size, GuestMemory::kRead))
    throw Common::AccessViolationException(*this, address, size);
  return Common::Allocator::GetInstructionReadPointer(address, size);
}

size_t ClassixGuestAllocator::GetContiguousAccessibleSize(uint32_t address,
                                                          size_t maximum,
                                                          bool writable) const {
  if (!address || !maximum) return 0;
  const uint8_t required = GuestMemory::kRead | (writable ? GuestMemory::kWrite : 0);
  if (address < kClassicLowMemorySize) {
    if (!memory_.range_ok(address, 1, required)) return 0;
    return std::min<size_t>(maximum, kClassicLowMemorySize - address);
  }

  std::lock_guard<std::mutex> lock(mutex_);
  auto region = heap_regions_.upper_bound(address);
  if (region != heap_regions_.begin()) {
    --region;
    if (uint64_t{address} < uint64_t{region->first} + region->second) {
      const auto found = find_range(address);
      if (found == ranges_.end() || !found->second.heap ||
          !memory_.range_ok(address, 1, required)) return 0;
      return std::min<uint64_t>(maximum, found->second.end - address);
    }
  }
  auto found = ranges_.upper_bound(address);
  if (found != ranges_.begin()) {
    --found;
    if (address < found->second.end) {
      if (found->second.invalid || !memory_.range_ok(address, 1, required)) return 0;
      return std::min<uint64_t>(maximum, found->second.end - address);
    }
    if (uint64_t{address} < uint64_t{found->first} + found->second.mapped_size)
      return 0;
  }

  uint32_t start = 0;
  uint32_t length = 0;
  uint8_t protection = 0;
  if (!memory_.region_at(address, start, length, protection) || address < start ||
      uint64_t{address} >= uint64_t{start} + length ||
      (protection & required) != required)
    return 0;
  return std::min<uint64_t>(maximum, uint64_t{start} + length - address);
}

bool ClassixGuestAllocator::IsGuestMemoryAccessible(uint32_t address, size_t size) const {
  return address != 0 &&
      memory_.range_ok(address, size, GuestMemory::kRead | GuestMemory::kWrite);
}

bool ClassixGuestAllocator::ReadGuestMemory(uint32_t address, void* destination,
                                            size_t size) const {
  if (address == 0 || (size != 0 && destination == nullptr)) return false;
  return memory_.copy_in(destination, address, size);
}

bool ClassixGuestAllocator::WriteGuestMemory(uint32_t address, const void* source,
                                             size_t size) const {
  if (address == 0 || (size != 0 && source == nullptr) ||
      !memory_.range_ok(address, size, GuestMemory::kWrite)) return false;
  return memory_.copy_out(address, source, size);
}

void ClassixGuestAllocator::SetGuestCallbackPoll(void* context, GuestCallbackPoll callback) {
  std::lock_guard lock(callback_mutex_);
  std::erase_if(callback_polls_, [context](const auto& entry) {
    return entry.first == context;
  });
  if (callback) callback_polls_.emplace_back(context, callback);
}

namespace {
thread_local unsigned guest_native_depth = 0;
}

void ClassixGuestAllocator::EnterGuestNative() { ++guest_native_depth; }
void ClassixGuestAllocator::LeaveGuestNative() { --guest_native_depth; }
unsigned ClassixGuestAllocator::GuestNativeDepth() const { return guest_native_depth; }

void ClassixGuestAllocator::PollGuestCallbacks(void* state) {
  if (guest_native_depth) return;
  std::lock_guard lock(callback_mutex_);
  if (callback_polls_.empty()) return;
  if (callback_polls_.size() == 1) {
    const auto entry = callback_polls_.front();
    entry.second(entry.first, state);
    return;
  }
  const auto callbacks = callback_polls_;
  for (const auto& entry : callbacks) {
    if (std::find(callback_polls_.begin(), callback_polls_.end(), entry) != callback_polls_.end())
      entry.second(entry.first, state);
  }
}

void* ClassixGuestAllocator::IntPtrToPointer(uint32_t address) const {
  return address ? memory_.host(address) : nullptr;
}

uint32_t ClassixGuestAllocator::PointerToIntPtr(const void* address) const {
  if (!address) return 0;
  const uintptr_t base = reinterpret_cast<uintptr_t>(memory_.base());
  const uintptr_t pointer = reinterpret_cast<uintptr_t>(address);
  if (pointer < base || pointer - base >= GuestMemory::kSpan)
    throw std::out_of_range("Classix pointer is outside the guest address space");
  return static_cast<uint32_t>(pointer - base);
}
