#include "kernel/classix_color.h"

#include "InterfaceLib.h"
#include "Prototypes.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

namespace {
void append32(std::vector<uint8_t>& output, uint32_t value) {
  output.push_back(value >> 24);
  output.push_back(value >> 16);
  output.push_back(value >> 8);
  output.push_back(value);
}

uint32_t read32(const uint8_t* bytes) {
  return (uint32_t(bytes[0]) << 24) | (uint32_t(bytes[1]) << 16) |
         (uint32_t(bytes[2]) << 8) | bytes[3];
}

void append_guest(std::vector<uint8_t>& output, Common::Allocator& allocator,
                  uint32_t address, uint32_t size) {
  if (!size) return;
  const auto details = allocator.GetDetails(address);
  if (details) {
    const size_t offset = allocator.GetAllocationOffset(address);
    if (offset > details->Size() || size > details->Size() - offset)
      throw std::out_of_range("Munger input exceeds its allocation");
  }
  const size_t start = output.size();
  output.resize(start + size);
  if (!allocator.ReadGuestMemory(address, output.data() + start, size))
    throw std::invalid_argument("Munger received an invalid input pointer");
}
}

void classix_munger(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  const uint32_t handle = state->r3;
  PPCVM::MachineState lookup{};
  lookup.r3 = handle;
  InterfaceLib_HGetState(globals, &lookup);
  if (lookup.r3 == static_cast<uint32_t>(-109) ||
      lookup.r3 == static_cast<uint32_t>(-111))
    throw std::invalid_argument("Munger requires a valid nonempty handle");
  const bool locked = (lookup.r3 & 0x80) != 0;
  lookup.r3 = handle;
  InterfaceLib_GetHandleSize(globals, &lookup);
  const uint32_t size = lookup.r3;
  const int32_t offset = static_cast<int32_t>(state->r4);
  const int32_t search_size = static_cast<int32_t>(state->r6);
  const int32_t replace_size = static_cast<int32_t>(state->r8);
  if (offset < 0 || static_cast<uint32_t>(offset) > size ||
      search_size < 0 || replace_size < 0 ||
      (!state->r5 && static_cast<uint32_t>(search_size) > size - offset))
    throw std::invalid_argument("Munger received an invalid offset or length");
  const uint64_t max_size = uint64_t(size) + (state->r7 ? replace_size : 0);
  if (max_size > std::numeric_limits<int32_t>::max())
    throw std::length_error("Munger result exceeds the Classic handle size limit");

  auto* master = allocator.ToPointer<Common::UInt32>(handle);
  const uint32_t data_address = master->Get();
  std::vector<uint8_t> request{41};
  append32(request, size);
  append32(request, static_cast<uint32_t>(offset));
  append32(request, static_cast<uint32_t>(search_size));
  append32(request, static_cast<uint32_t>(replace_size));
  request.push_back((state->r5 ? 1 : 0) | (state->r7 ? 2 : 0));
  append_guest(request, allocator, data_address, size);
  if (state->r5) append_guest(request, allocator, state->r5, search_size);
  if (state->r7) append_guest(request, allocator, state->r7, replace_size);

  const auto response = classix_shared_helper_request(request, 10 + max_size);
  const uint32_t result = read32(response.data());
  const uint32_t new_size = read32(response.data() + 4);
  const int16_t memory_error = static_cast<int16_t>(
      (uint16_t(response[8]) << 8) | response[9]);
  if (new_size > max_size)
    throw std::runtime_error("Leopard Munger returned an invalid handle size");
  if (master->Get() != data_address)
    throw std::runtime_error("Munger handle changed while awaiting Leopard");
  if (new_size == size &&
      (size == 0 || std::memcmp(response.data() + 10, request.data() + 18, size) == 0)) {
    globals->mungerMemoryError = memory_error;
    state->r3 = result;
    return;
  }

  auto& tracked = globals->handleStates.at(handle);
  uint32_t new_address = data_address;
  const auto data_details = allocator.GetDetails(data_address);
  const size_t data_offset = data_details ? allocator.GetAllocationOffset(data_address) : 0;
  const size_t capacity = data_details ? data_details->Size() - data_offset : 0;
  if (new_size > capacity) {
    if (locked) {
      globals->mungerMemoryError = -108;
      state->r3 = result - static_cast<uint32_t>(replace_size);
      return;
    }
    auto separate = globals->inverseTableData.find(handle);
    const bool separately_owned =
        separate != globals->inverseTableData.end() && separate->second == data_address;
    if ((!tracked.mungerData && !separately_owned &&
         data_details != allocator.GetDetails(handle) &&
         !(size == 0 && data_address == handle + sizeof(Common::UInt32))))
      throw std::runtime_error("Munger cannot relocate this separately owned handle");
    uint8_t* new_data;
    try {
      new_data = allocator.AllocateClassicHeap("Munger handle data", std::max<uint32_t>(new_size, 1));
    } catch (const std::bad_alloc&) {
      globals->mungerMemoryError = -108;
      state->r3 = result - static_cast<uint32_t>(replace_size);
      return;
    }
    new_address = allocator.ToIntPtr(new_data);
    if (new_size) std::memcpy(new_data, response.data() + 10, new_size);
    master->Set(new_address);
    if (separately_owned) {
      separate->second = new_address;
      allocator.Deallocate(allocator.ToPointer<void>(data_address));
    } else {
      if (tracked.mungerData)
        allocator.Deallocate(allocator.ToPointer<void>(tracked.mungerData));
      tracked.mungerData = new_address;
    }
  } else if (new_size &&
             !allocator.WriteGuestMemory(data_address, response.data() + 10, new_size)) {
    throw std::runtime_error("Munger handle data is not writable");
  }
  if (new_size != size || tracked.mungerSizeValid) {
    tracked.mungerAddress = new_address;
    tracked.mungerSize = new_size;
    tracked.mungerSizeValid = true;
  }
  if (auto* resource = globals->resources().ResourceForHandle(handle)) {
    resource->_resourceBegin = allocator.ToPointer<uint8_t>(new_address);
    resource->_end = resource->_resourceBegin + new_size;
  }
  globals->mungerMemoryError = memory_error;
  state->r3 = result;
}
