#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "Allocator.h"
#include "AllocationDetails.h"
#include "mem/guest_memory.h"

class ClassixGuestAllocator final : public Common::Allocator {
 public:
  explicit ClassixGuestAllocator(GuestMemory& memory);
  ~ClassixGuestAllocator() override;

  uint32_t CreateInvalidAddress(const Common::AllocationDetails& details) override;
  uint8_t* Allocate(const Common::AllocationDetails& details, size_t size) override;
  uint8_t* AllocateClassicHeap(const std::string& name, size_t size) override;
  void Deallocate(void* address) override;
  std::shared_ptr<const Common::AllocationDetails> GetDetails(uint32_t address) const override;
  bool TryGetAllocationInfo(uint32_t address,
                            std::shared_ptr<const Common::AllocationDetails>& details,
                            uint32_t& offset) const;
  uint32_t GetUpperAllocation(uint32_t address) const override;
  uint32_t GetAllocationOffset(uint32_t address) const override;
  uint32_t LargestClassixHandlePayload() const override;
  void* GetInstructionReadPointer(uint32_t address, size_t size) const override;
  void* GetInstructionWritePointer(uint32_t address, size_t size) const override;
  void* GetInstructionReadPointer(uint32_t address, size_t size,
                                  Common::InstructionAccessCache& cache) const override;
  void* GetInstructionWritePointer(uint32_t address, size_t size,
                                   Common::InstructionAccessCache& cache) const override;
  void RefreshInstructionAccessCache(Common::InstructionAccessCache& cache) const override;
  size_t GetContiguousAccessibleSize(uint32_t address, size_t maximum,
                                     bool writable = true) const override;
  bool IsGuestMemoryAccessible(uint32_t address, size_t size) const override;
  bool ReadGuestMemory(uint32_t address, void* destination,
                       size_t size) const override;
  bool WriteGuestMemory(uint32_t address, const void* source,
                        size_t size) const override;
  void SetGuestCallbackPoll(void* context, GuestCallbackPoll callback) override;
  void PollGuestCallbacks(void* state) override;
  void EnterGuestNative() override;
  void LeaveGuestNative() override;
  unsigned GuestNativeDepth() const override;

 protected:
  void* IntPtrToPointer(uint32_t address) const override;
  uint32_t PointerToIntPtr(const void* address) const override;

 private:
  struct Range {
    uint64_t end;
    uint64_t mapped_size;
    bool invalid;
    bool heap;
    std::shared_ptr<const Common::AllocationDetails> details;
  };

  uint32_t allocate(const Common::AllocationDetails& details, size_t size, bool invalid);
  std::map<uint32_t, Range>::const_iterator find_range(uint32_t address) const;

  GuestMemory& memory_;
  std::shared_ptr<const Common::AllocationDetails> low_memory_details_;
  // Every load and store the interpreter makes is checked here, and the
  // checks take locks. Each interpreter (or, for callers without one, each
  // thread) remembers a few ranges a check passed for (a page or less), until
  // this or the guest memory's generation moves: frees here, mappings and
  // protections there.
  using Passed = Common::InstructionAccessCache::Entry;
  bool passed(const Passed* cache, uint32_t address, size_t size, uint64_t generation,
              uint64_t memory_generation) const;
  void pass(Passed* cache, uint32_t address, size_t size, uint32_t lo, uint64_t hi,
            uint64_t generation, uint64_t memory_generation) const;
  void* read_pointer(uint32_t address, size_t size, Passed* cache) const;
  void* write_pointer(uint32_t address, size_t size, Passed* cache) const;
  // Starts where no earlier allocator's did: one made at a freed one's
  // address must not match what threads remember of that one.
  std::atomic<uint64_t> generation_{next_generation()};
  static uint64_t next_generation();

  mutable std::mutex mutex_;
  std::map<uint32_t, Range> ranges_;
  std::map<uint32_t, uint64_t> heap_regions_;
  std::map<uint32_t, uint64_t> heap_free_;
  std::recursive_mutex callback_mutex_;
  std::vector<std::pair<void*, GuestCallbackPoll>> callback_polls_;
};
