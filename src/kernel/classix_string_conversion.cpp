#include "InterfaceLib.h"
#include "Prototypes.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {
constexpr size_t kPascalStringMaximum = 255;
constexpr size_t kCStringBufferMaximum = kPascalStringMaximum + 1;
constexpr uint64_t kGuestAddressLimit = uint64_t{1} << 32;

size_t readable_writable_bytes(Common::Allocator& allocator, uint32_t address,
                               size_t limit) {
  return allocator.GetContiguousAccessibleSize(address, limit);
}

uint8_t* checked_buffer(InterfaceLib::Globals* globals, uint32_t address,
                        size_t size, const char* function) {
  if (!address || uint64_t{address} + size > kGuestAddressLimit ||
      !globals->allocator.IsGuestMemoryAccessible(address, size))
    throw std::invalid_argument(std::string("Invalid guest buffer passed to ") + function);
  return globals->allocator.ToPointer<uint8_t>(address);
}
}  // namespace

void classix_p2cstr(InterfaceLib::Globals* globals, MachineState* state) {
  const uint32_t address = state->r3;
  const size_t available =
      readable_writable_bytes(globals->allocator, address, kCStringBufferMaximum);
  if (!available)
    throw std::invalid_argument("Invalid guest buffer passed to p2cstr");

  const uint8_t length = globals->allocator.ToPointer<const uint8_t>(address)[0];
  const size_t converted_size = static_cast<size_t>(length) + 1;
  if (available < converted_size)
    throw std::invalid_argument("Pascal string exceeds its guest allocation");

  uint8_t* bytes = checked_buffer(globals, address, converted_size, "p2cstr");
  std::memmove(bytes, bytes + 1, length);
  bytes[length] = 0;
  state->r3 = address;
}

void classix_c2pstr(InterfaceLib::Globals* globals, MachineState* state) {
  const uint32_t address = state->r3;
  const size_t available =
      readable_writable_bytes(globals->allocator, address, kCStringBufferMaximum);
  if (!available)
    throw std::invalid_argument("Invalid guest buffer passed to c2pstr");

  const uint8_t* input = globals->allocator.ToPointer<const uint8_t>(address);
  size_t length = 0;
  while (length < kPascalStringMaximum && length < available && input[length] != 0)
    ++length;

  if (available < length + 1)
    throw std::invalid_argument("C string exceeds its guest allocation");
  uint8_t* bytes = checked_buffer(globals, address, length + 1, "c2pstr");
  std::memmove(bytes + 1, bytes, length);
  bytes[0] = static_cast<uint8_t>(length);
  state->r3 = address;
}
