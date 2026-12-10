#include "kernel/classix_string_compare.h"
#include "kernel/classix_color.h"

#include "InterfaceLib.h"
#include "MachineState.h"

#include <stdexcept>
#include <vector>

namespace {
void append_string(Common::Allocator& allocator, uint32_t address,
                   std::vector<uint8_t>& request) {
  const size_t available = allocator.GetContiguousAccessibleSize(address, 256, false);
  uint8_t length = 0;
  if (!available || !allocator.ReadGuestMemory(address, &length, 1) ||
      available < size_t{length} + 1)
    throw std::invalid_argument("Invalid Pascal string passed to EqualString");
  const size_t offset = request.size();
  request.resize(offset + size_t{length} + 1);
  if (!allocator.ReadGuestMemory(address, request.data() + offset, size_t{length} + 1))
    throw std::invalid_argument("Unreadable Pascal string passed to EqualString");
}
}

void classix_equal_string(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  std::vector<uint8_t> request = {
      40, static_cast<uint8_t>((state->r5 & 0xff) != 0),
      static_cast<uint8_t>((state->r6 & 0xff) != 0)};
  append_string(globals->allocator, state->r3, request);
  append_string(globals->allocator, state->r4, request);
  const auto response = classix_shared_helper_request(request, 1);
  state->r3 = response[0] != 0;
}
