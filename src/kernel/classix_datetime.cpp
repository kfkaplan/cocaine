#include "kernel/classix_datetime.h"
#include "kernel/classix_color.h"

#include "InterfaceLib.h"
#include "MachineState.h"

#include <array>
#include <cstring>
#include <ctime>
#include <stdexcept>
#include <vector>

namespace {
uint32_t real_local_seconds() {
  const std::time_t now = std::time(nullptr);
  if (now == static_cast<std::time_t>(-1))
    throw std::runtime_error("Cannot read the system clock");
  std::tm local{};
  if (!localtime_r(&now, &local))
    throw std::runtime_error("Cannot convert the local system clock");
  const std::time_t wall = timegm(&local);
  return static_cast<uint32_t>(wall) + 2082844800u;
}

void require_output(Common::Allocator& allocator, uint32_t address, size_t size) {
  if (!allocator.IsGuestMemoryAccessible(address, size))
    throw std::runtime_error("Invalid DateTime output");
}

void write_seconds(Common::Allocator& allocator, uint32_t address, uint32_t value) {
  require_output(allocator, address, 4);
  Common::UInt32 output(value);
  std::memcpy(allocator.ToPointer<void>(address), &output, sizeof(output));
}

void write_date(Common::Allocator& allocator, uint32_t address, uint32_t value) {
  require_output(allocator, address, 14);
  const std::time_t unix_seconds = static_cast<int64_t>(value) - 2082844800LL;
  std::tm date{};
  if (!gmtime_r(&unix_seconds, &date))
    throw std::runtime_error("Cannot convert Classic date");
  const std::array<int, 7> fields = {date.tm_year + 1900, date.tm_mon + 1,
      date.tm_mday, date.tm_hour, date.tm_min, date.tm_sec, date.tm_wday + 1};
  std::array<Common::SInt16, 7> output;
  for (size_t i = 0; i < fields.size(); ++i) output[i] = fields[i];
  std::memcpy(allocator.ToPointer<void>(address), output.data(), sizeof(output));
}

uint32_t date_seconds(Common::Allocator& allocator, uint32_t address) {
  std::vector<uint8_t> request(15);
  request[0] = 36;
  if (!allocator.ReadGuestMemory(address, request.data() + 1, 14))
    throw std::runtime_error("Invalid DateTime input");
  const auto response = classix_shared_helper_request(request, 4);
  return (uint32_t{response[0]} << 24) | (uint32_t{response[1]} << 16) |
         (uint32_t{response[2]} << 8) | response[3];
}
}

uint32_t classix_datetime_current(InterfaceLib::Globals* globals) {
  return real_local_seconds() + static_cast<uint32_t>(globals->classixTimeOffset.load());
}

void classix_datetime(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                      unsigned operation) {
  auto& allocator = globals->allocator;
  switch (operation) {
    case 0:
      require_output(allocator, state->r4, 4);
      write_seconds(allocator, state->r4, date_seconds(allocator, state->r3));
      return;
    case 1:
      write_seconds(allocator, state->r3, classix_datetime_current(globals));
      return;
    case 2:
      write_date(allocator, state->r3, classix_datetime_current(globals));
      return;
    case 3:
      write_seconds(allocator, state->r3, classix_datetime_current(globals));
      state->r3 = 0;
      return;
    case 4:
      write_date(allocator, state->r4, state->r3);
      return;
    case 5:
      globals->classixTimeOffset.store(static_cast<int64_t>(state->r3) -
                                       static_cast<int64_t>(real_local_seconds()));
      state->r3 = 0;
      return;
    case 6:
      globals->classixTimeOffset.store(static_cast<int64_t>(date_seconds(allocator, state->r3)) -
                                       static_cast<int64_t>(real_local_seconds()));
      return;
    case 7:
    case 8:
    case 9: {
      const size_t input_size = operation == 8 ? 8 : 28;
      const uint32_t output_address = operation == 9 ? state->r5 : state->r4;
      const size_t output_size = operation == 8 ? 28 : 8;
      require_output(allocator, output_address, output_size);
      std::vector<uint8_t> request(1 + input_size);
      request[0] = static_cast<uint8_t>(operation + 30);
      if (!allocator.ReadGuestMemory(state->r3, request.data() + 1, input_size))
        throw std::runtime_error("Invalid DateTime input");
      if (operation == 9) {
        request.push_back(static_cast<uint8_t>(state->r4 >> 24));
        request.push_back(static_cast<uint8_t>(state->r4 >> 16));
        request.push_back(static_cast<uint8_t>(state->r4 >> 8));
        request.push_back(static_cast<uint8_t>(state->r4));
        request.push_back(output_address ? 1 : 0);
      }
      if (operation == 8 || operation == 9) {
        const size_t offset = request.size();
        request.resize(offset + output_size);
        if (output_address &&
            !allocator.ReadGuestMemory(output_address, request.data() + offset, output_size))
          throw std::runtime_error("Invalid DateTime output");
      }
      const auto response = classix_shared_helper_request(
          request, output_size + (operation == 9 ? 2 : 0));
      if (output_address)
        std::memcpy(allocator.ToPointer<void>(output_address),
                    response.data() + (operation == 9 ? 2 : 0), output_size);
      if (operation == 9)
        state->r3 = static_cast<uint32_t>(static_cast<int16_t>(
            (uint16_t{response[0]} << 8) | response[1]));
      return;
    }
    default: throw std::invalid_argument("Invalid DateTime operation");
  }
}
