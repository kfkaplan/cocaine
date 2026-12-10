#pragma once

#include <array>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {
uint16_t classix_math_word(const uint8_t* bytes) {
  return static_cast<uint16_t>((uint16_t{bytes[0]} << 8) | bytes[1]);
}

void classix_math_read(Common::Allocator& allocator, uint32_t address, void* data, size_t size) {
  if (!allocator.ReadGuestMemory(address, data, size))
    throw std::runtime_error("Invalid MathLib input pointer");
}

void classix_math_output(Common::Allocator& allocator, uint32_t address, size_t size) {
  if (!allocator.IsGuestMemoryAccessible(address, size))
    throw std::runtime_error("Invalid MathLib output pointer");
}

void classix_math_write(Common::Allocator& allocator, uint32_t address,
                        const void* data, size_t size) {
  classix_math_output(allocator, address, size);
  std::memcpy(allocator.ToPointer<void>(address), data, size);
}

decform classix_math_form(Common::Allocator& allocator, uint32_t address) {
  std::array<uint8_t, 4> raw;
  classix_math_read(allocator, address, raw.data(), raw.size());
  decform form{};
  form.style = static_cast<char>(raw[0]);
  form.unused = static_cast<char>(raw[1]);
  form.digits = static_cast<int16_t>(classix_math_word(raw.data() + 2));
  return form;
}

decimal classix_math_decimal(Common::Allocator& allocator, uint32_t address) {
  static_assert(sizeof(decimal) == 42);
  std::array<uint8_t, 42> raw;
  classix_math_read(allocator, address, raw.data(), raw.size());
  decimal value;
  std::memcpy(&value, raw.data(), raw.size());
  value.exp = static_cast<int16_t>(classix_math_word(raw.data() + 2));
  return value;
}

void classix_math_write_decimal(Common::Allocator& allocator, uint32_t address,
                                const decimal& value) {
  std::array<uint8_t, 42> raw;
  std::memcpy(raw.data(), &value, raw.size());
  const uint16_t exponent = static_cast<uint16_t>(value.exp);
  raw[2] = static_cast<uint8_t>(exponent >> 8);
  raw[3] = static_cast<uint8_t>(exponent);
  classix_math_write(allocator, address, raw.data(), raw.size());
}

std::string classix_math_string(Common::Allocator& allocator, uint32_t address) {
  std::string text;
  for (;;) {
    char ch;
    classix_math_read(allocator, address, &ch, 1);
    if (!ch) return text;
    text.push_back(ch);
    if (address == UINT32_MAX) throw std::runtime_error("Unterminated MathLib string");
    ++address;
  }
}
}

static void classix_mathlib_decimal(MathLib::Globals* globals, PPCVM::MachineState* state,
                                   unsigned operation) {
  auto& allocator = globals->allocator;
  switch (operation) {
    case 0: {
      const auto form = classix_math_form(allocator, state->r3);
      classix_math_output(allocator, state->r6, sizeof(decimal));
      decimal value = classix_math_decimal(allocator, state->r6);
      ::num2dec(&form, state->fpr[1], &value);
      classix_math_write_decimal(allocator, state->r6, value);
      return;
    }
    case 1:
    case 2:
    case 3:
    case 4: {
      const decimal value = classix_math_decimal(allocator, state->r3);
      if (value.sig.length > SIGDIGLEN)
        throw std::runtime_error("Invalid MathLib decimal length");
      if (operation == 1) state->fpr[1] = ::dec2num(&value);
      else if (operation == 2) state->fpr[1] = ::dec2f(&value);
      else if (operation == 3) state->r3 = static_cast<uint32_t>(::dec2s(&value));
      else state->r3 = static_cast<uint32_t>(::dec2l(&value));
      return;
    }
    case 5: {
      const auto form = classix_math_form(allocator, state->r3);
      const auto value = classix_math_decimal(allocator, state->r4);
      if (value.sig.length > SIGDIGLEN)
        throw std::runtime_error("Invalid MathLib decimal length");
      std::array<char, DECSTROUTLEN> output{};
      ::dec2str(&form, &value, output.data());
      const size_t size = strnlen(output.data(), output.size());
      if (size == output.size()) throw std::runtime_error("Invalid MathLib decimal string");
      classix_math_write(allocator, state->r5, output.data(), size + 1);
      return;
    }
    case 6: {
      classix_math_output(allocator, state->r4, 2);
      classix_math_output(allocator, state->r5, sizeof(decimal));
      classix_math_output(allocator, state->r6, 2);
      const std::string text = classix_math_string(allocator, state->r3);
      uint8_t raw_index[2], raw_valid[2];
      classix_math_read(allocator, state->r4, raw_index, 2);
      classix_math_read(allocator, state->r6, raw_valid, 2);
      short index = static_cast<int16_t>(classix_math_word(raw_index));
      if (index < 0 || static_cast<size_t>(index) > text.size())
        throw std::runtime_error("Invalid MathLib decimal string index");
      short valid = static_cast<int16_t>(classix_math_word(raw_valid));
      decimal value = classix_math_decimal(allocator, state->r5);
      ::str2dec(text.c_str(), &index, &value, &valid);
      const uint8_t index_output[] = {static_cast<uint8_t>(static_cast<uint16_t>(index) >> 8),
                                      static_cast<uint8_t>(index)};
      const uint8_t valid_output[] = {static_cast<uint8_t>(static_cast<uint16_t>(valid) >> 8),
                                      static_cast<uint8_t>(valid)};
      classix_math_write(allocator, state->r4, index_output, 2);
      classix_math_write_decimal(allocator, state->r5, value);
      classix_math_write(allocator, state->r6, valid_output, 2);
      return;
    }
    case 7: {
      Common::Real64 input;
      classix_math_read(allocator, state->r3, &input, sizeof(input));
      classix_math_output(allocator, state->r4, 10);
      const double value = input.Get();
      extended80 output{};
      ::dtox80(&value, &output);
      static_assert(sizeof(output) == 10);
      classix_math_write(allocator, state->r4, &output, sizeof(output));
      return;
    }
    case 8: {
      extended80 value{};
      classix_math_read(allocator, state->r3, &value, sizeof(value));
      state->fpr[1] = ::x80tod(&value);
      return;
    }
    default: throw std::invalid_argument("Invalid MathLib decimal operation");
  }
}
