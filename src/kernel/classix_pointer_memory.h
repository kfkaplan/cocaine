#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "Allocator.h"

class Classix68kPointerMemory {
 public:
  explicit Classix68kPointerMemory(Common::Allocator& allocator) : allocator_(allocator) {}

  int allocate(uint32_t size, bool clear, uint32_t& address) {
    address = 0;
    if (size > 0x7fffffff) return -108;
    const uint32_t allocation_size = std::max<uint32_t>(4, (size + 3) & ~3u);
    uint8_t* allocation = nullptr;
    struct AllocationGuard {
      Common::Allocator& allocator;
      uint8_t*& allocation;
      ~AllocationGuard() {
        if (allocation) allocator.Deallocate(static_cast<void*>(allocation));
      }
    } guard{allocator_, allocation};
    try {
      allocation = allocator_.Allocate("Mixed Mode 68k Ptr", allocation_size);
      if (clear) std::memset(allocation, 0, allocation_size);
      const uint32_t allocated_address = allocator_.ToIntPtr(allocation);
      auto details = allocator_.GetDetails(allocated_address);
      if (!details) throw std::logic_error("68k pointer allocation has no metadata");
      pointers_.insert_or_assign(allocated_address, Pointer{size, std::move(details)});
      address = allocated_address;
      allocation = nullptr;
      return 0;
    } catch (const std::bad_alloc&) {
      return -108;
    }
  }

  int operation(uint32_t address, bool dispose) {
    auto found = pointers_.find(address);
    if (found == pointers_.end()) return -111;
    if (allocator_.GetDetails(address) != found->second.details) {
      pointers_.erase(found);
      return -111;
    }
    const int size = static_cast<int>(found->second.size);
    if (!dispose) return size;
    allocator_.Deallocate(allocator_.ToPointer<void>(address));
    pointers_.erase(found);
    return 0;
  }

  uint32_t resolve_alias(uint32_t address, uint32_t size) const {
    uint32_t match = 0;
    for (const auto& [base, pointer] : pointers_) {
      if (base <= 0x00ffffff || allocator_.GetDetails(base) != pointer.details) continue;
      const uint32_t alias = base & 0x00ffffff;
      const uint32_t allocated = std::max<uint32_t>(4, (pointer.size + 3) & ~3u);
      if (address < alias || uint64_t(address - alias) + size > allocated) continue;
      if (match) return 0;
      match = base + (address - alias);
    }
    return match;
  }

  void release() {
    for (const auto& [address, pointer] : pointers_) {
      if (allocator_.GetDetails(address) == pointer.details)
        allocator_.Deallocate(allocator_.ToPointer<void>(address));
    }
    pointers_.clear();
  }

 private:
  struct Pointer {
    uint32_t size;
    std::shared_ptr<const Common::AllocationDetails> details;
  };
  Common::Allocator& allocator_;
  std::unordered_map<uint32_t, Pointer> pointers_;
};
