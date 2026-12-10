#include "kernel/classic68k_sane.h"

#include <CoreServices/CoreServices.h>

#include <algorithm>
#include <cfenv>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <utility>

#include "common.h"
#include "m68k.h"
#include "m68kcpu.h"

namespace classic68k_sane {

Manager::Manager(Memory memory) : memory_(std::move(memory)) {}

bool Manager::execute(uint32_t sp) {
    if ((sp & 1) || !memory_.valid(sp, 2)) {
      std::fprintf(stderr, "cocaine: invalid 68k FP68K stack\n");
      return false;
    }
    const uint16_t selector = memory_.read16(sp);
    const uint16_t operation = selector & 0x1f;
    const uint16_t format = selector & 0x3800;
    const bool wide = selector & 0x20;
    const bool environment = operation == 1 || operation == 3 ||
        operation == 0x17 || operation == 0x19 || operation == 0x1b;
    const bool unary = environment || operation == 0x0d || operation == 0x0f ||
        operation == 0x12 || operation == 0x14 || operation == 0x16;
    const bool binary = operation <= 0x0c && !(operation & 1);
    const bool classification = operation == 0x1c;
    const bool decimal_conversion = operation == 9 &&
        (format == 0x0800 || format == 0x1000) && !wide;
    const bool conversion = operation == 0x0e || operation == 0x10 || decimal_conversion;
    const unsigned typed_size = format == 0 ? (wide ? 12 : 10) :
        format == 0x1000 || format == 0x2800 ? 4 :
        format == 0x2000 ? 2 : 8;
    if ((selector & ~0x383f) || format == 0x1800 || format == 0x3800 ||
        (!unary && !binary && !conversion && !classification) ||
        (unary && (format || (wide && environment)))) {
      std::fprintf(stderr, "cocaine: unsupported 68k FP68K selector 0x%04x\n", selector);
      return false;
    }
    const uint32_t args = unary ? 6 : 10;
    if (!memory_.valid(sp, args)) {
      std::fprintf(stderr, "cocaine: invalid 68k FP68K argument stack\n");
      return false;
    }
    const uint32_t destination = memory_.read32(sp + 2);
    const uint32_t source = unary ? destination : memory_.read32(sp + 6);
    const unsigned destination_size = environment || classification ? 2 :
        operation == 0x10 || decimal_conversion ? typed_size : wide ? 12 : 10;
    const unsigned source_size = unary ? destination_size :
        decimal_conversion ? 5 : operation == 0x10 ? (wide ? 12 : 10) : typed_size;
    if ((destination & 1) || destination < 0x1000 || !memory_.valid(destination, destination_size) ||
        (source & 1) || source < 0x1000 || !memory_.valid(source, source_size)) {
      std::fprintf(stderr, "cocaine: invalid 68k FP68K operands (selector=0x%04x "
                           "source=0x%08x destination=0x%08x)\n",
                   selector, source, destination);
      return false;
    }
    if (environment) {
      if (operation == 1) environment_ = memory_.read16(destination);
      else if (operation == 3) memory_.write16(destination, environment_);
      else if (operation == 0x17) {
        memory_.write16(destination, environment_);
        environment_ = 0;
      } else if (operation == 0x19) {
        environment_ = (memory_.read16(destination) & ~0x1f00) | (environment_ & 0x1f00);
      } else {
        const uint16_t mask = memory_.read16(destination) & 0xff;
        memory_.write16(destination, mask | ((mask & (environment_ >> 8)) ? 0x100 : 0));
      }
      m68k_set_reg(M68K_REG_SP, sp + args);
      return true;
    }
    struct RestoreSoftFloat {
      int8 rounding = float_rounding_mode;
      int8 precision = floatx80_rounding_precision;
      int8 exceptions = float_exception_flags;
      ~RestoreSoftFloat() {
        float_rounding_mode = rounding;
        floatx80_rounding_precision = precision;
        float_exception_flags = exceptions;
      }
    } restore;
    const int8 rounding[] = {float_round_nearest_even, float_round_up,
                             float_round_down, float_round_to_zero};
    float_rounding_mode = rounding[(environment_ >> 13) & 3];
    floatx80_rounding_precision = (environment_ & 0x40) ? 32 :
        (environment_ & 0x20) ? 64 : 80;
    float_exception_flags = 0;
    const auto read64 = [&](uint32_t address) {
      return (uint64_t)memory_.read32(address) << 32 | memory_.read32(address + 4);
    };
    const auto write64 = [&](uint32_t address, uint64_t value) {
      memory_.write32(address, (uint32_t)(value >> 32));
      memory_.write32(address + 4, (uint32_t)value);
    };
    const auto read_extended = [&](uint32_t address) {
      return floatx80{memory_.read16(address), read64(address + (wide ? 4 : 2))};
    };
    const auto write_extended = [&](uint32_t address, floatx80 value) {
      memory_.write16(address, value.high);
      if (wide) memory_.write16(address + 2, 0);
      write64(address + (wide ? 4 : 2), value.low);
    };
    const auto read_typed = [&](uint32_t address) {
      switch (format) {
        case 0: return read_extended(address);
        case 0x0800: return float64_to_floatx80(read64(address));
        case 0x1000: return float32_to_floatx80(memory_.read32(address));
        case 0x2000: return int32_to_floatx80((int16_t)memory_.read16(address));
        case 0x2800: return int32_to_floatx80((int32_t)memory_.read32(address));
        default: {
          const uint64_t bits = read64(address);
          return bits == 0x8000000000000000ULL
              ? floatx80{0x7fff, 0xc000000000000000ULL}
              : int64_to_floatx80((int64_t)bits);
        }
      }
    };
    if (classification) {
      int16_t kind;
      bool negative;
      if (format == 0) {
        const uint16_t high = memory_.read16(source);
        const uint64_t significand = read64(source + (wide ? 4 : 2));
        const uint16_t exponent = high & 0x7fff;
        negative = high & 0x8000;
        kind = exponent == 0x7fff
            ? (significand == 0x8000000000000000ULL ? 3 :
               (significand & 0x4000000000000000ULL ? 2 : 1))
            : !exponent && !significand ? 4 : !exponent ? 6 : 5;
      } else if (format == 0x0800 || format == 0x1000) {
        const uint64_t bits = format == 0x0800 ? read64(source) : memory_.read32(source);
        const unsigned fraction_bits = format == 0x0800 ? 52 : 23;
        const uint64_t fraction = bits & ((uint64_t{1} << fraction_bits) - 1);
        const uint64_t exponent_mask = format == 0x0800 ? 0x7ff : 0xff;
        const uint64_t exponent = (bits >> fraction_bits) & exponent_mask;
        negative = (bits >> (fraction_bits + (format == 0x0800 ? 11 : 8))) != 0;
        kind = exponent == exponent_mask
            ? (!fraction ? 3 : (fraction & (uint64_t{1} << (fraction_bits - 1)) ? 2 : 1))
            : !exponent && !fraction ? 4 : !exponent ? 6 : 5;
      } else {
        const uint64_t bits = format == 0x2000 ? memory_.read16(source) :
            format == 0x2800 ? memory_.read32(source) : read64(source);
        const unsigned sign_bit = format == 0x2000 ? 15 : format == 0x2800 ? 31 : 63;
        negative = (bits >> sign_bit) != 0;
        kind = format == 0x3000 && bits == 0x8000000000000000ULL ? 2 : bits ? 5 : 4;
      }
      memory_.write16(destination, (uint16_t)(negative ? -kind : kind));
      m68k_set_reg(M68K_REG_SP, sp + args);
      return true;
    }
    floatx80 value{};
    if (decimal_conversion) {
      decimal number{};
      number.sgn = memory_.read8(source);
      number.exp = (int16_t)memory_.read16(source + 2);
      number.sig.length = memory_.read8(source + 4);
      if (number.sig.length > SIGDIGLEN ||
          !memory_.valid(source, 5u + number.sig.length)) {
        std::fprintf(stderr, "cocaine: invalid 68k SANE decimal record\n");
        return false;
      }
      for (unsigned i = 0; i < number.sig.length; ++i)
        number.sig.text[i] = memory_.read8(source + 5 + i);
      fenv_t host_environment;
      if (feholdexcept(&host_environment) != 0) {
        std::fprintf(stderr, "cocaine: cannot save host floating-point environment\n");
        return false;
      }
      const int host_rounding[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
      if (fesetround(host_rounding[(environment_ >> 13) & 3]) != 0) {
        if (fesetenv(&host_environment) != 0)
          std::fprintf(stderr, "cocaine: cannot restore host floating-point environment\n");
        std::fprintf(stderr, "cocaine: cannot set host floating-point rounding\n");
        return false;
      }
      uint64_t bits = 0;
      uint32_t single_bits = 0;
      if (format == 0x0800) {
        const double result = dec2num(&number);
        std::memcpy(&bits, &result, sizeof(bits));
      } else {
        const float result = dec2f(&number);
        std::memcpy(&single_bits, &result, sizeof(single_bits));
      }
      const int flags = fetestexcept(FE_ALL_EXCEPT);
      if (fesetenv(&host_environment) != 0) {
        std::fprintf(stderr, "cocaine: cannot restore host floating-point environment\n");
        return false;
      }
      if (flags & FE_INVALID) float_raise(float_flag_invalid);
      if (flags & FE_UNDERFLOW) float_raise(float_flag_underflow);
      if (flags & FE_OVERFLOW) float_raise(float_flag_overflow);
      if (flags & FE_DIVBYZERO) float_raise(float_flag_divbyzero);
      if (flags & FE_INEXACT) float_raise(float_flag_inexact);
      if (format == 0x0800) write64(destination, bits);
      else memory_.write32(destination, single_bits);
    } else {
      value = operation == 0x0e ? read_typed(source) : read_extended(
          operation == 0x10 ? source : destination);
    }
    if (binary) {
      const floatx80 operand = read_typed(source);
      if (operation == 0) value = floatx80_add(value, operand);
      else if (operation == 2) value = floatx80_sub(value, operand);
      else if (operation == 4) value = floatx80_mul(value, operand);
      else if (operation == 6) value = floatx80_div(value, operand);
      else if (operation == 0x0c) {
        int quotient = 0;
        if ((value.high & 0x7fff) != 0x7fff &&
            (operand.high & 0x7fff) != 0x7fff && value.low && operand.low) {
          int dividend_exponent = std::max<int>(value.high & 0x7fff, 1);
          int divisor_exponent = std::max<int>(operand.high & 0x7fff, 1);
          uint64_t dividend = value.low, divisor = operand.low;
          while (!(dividend >> 63)) { dividend <<= 1; --dividend_exponent; }
          while (!(divisor >> 63)) { divisor <<= 1; --divisor_exponent; }
          const int shift = dividend_exponent - divisor_exponent;
          if (shift >= 0) {
            __uint128_t remainder = dividend;
            // Retain only seven quotient bits without overflowing on huge ratios.
            for (int bit = shift; bit >= 0; --bit) {
              const bool subtract = remainder >= divisor;
              if (subtract) remainder -= divisor;
              quotient = ((quotient << 1) | subtract) & 127;
              if (bit) remainder <<= 1;
            }
            if (remainder * 2 > divisor ||
                (remainder * 2 == divisor && (quotient & 1)))
              quotient = (quotient + 1) & 127;
          } else if (shift == -1 && dividend > divisor) quotient = 1;
          if ((value.high ^ operand.high) & 0x8000) quotient = -quotient;
        }
        value = floatx80_rem(value, operand);
        m68k_set_reg(M68K_REG_D0, (m68k_get_reg(nullptr, M68K_REG_D0) & 0xffff0000) |
            (uint16_t)quotient);
      }
      else {
        const bool unordered = ((value.high & 0x7fff) == 0x7fff &&
            (value.low & 0x7fffffffffffffffULL)) ||
            ((operand.high & 0x7fff) == 0x7fff &&
             (operand.low & 0x7fffffffffffffffULL));
        const bool equal = floatx80_eq(value, operand);
        const bool less = !unordered && floatx80_lt(value, operand);
        if (operation == 0x0a && unordered) float_raise(float_flag_invalid);
        const uint16_t condition = unordered ? 2 : equal ? 4 : less ? 0x19 : 0;
        m68k_set_reg(M68K_REG_SR, (m68k_get_reg(nullptr, M68K_REG_SR) & ~0x1f) | condition);
      }
    } else if (operation == 0x0d) value.high ^= 0x8000;
    else if (operation == 0x0f) value.high &= 0x7fff;
    else if (operation == 0x12) value = floatx80_sqrt(value);
    else if (operation == 0x14 || operation == 0x16) {
      if (operation == 0x16) float_rounding_mode = float_round_to_zero;
      value = floatx80_round_to_int(value);
    }
    if (operation == 0x10) {
      switch (format) {
        case 0: write_extended(destination, value); break;
        case 0x0800: write64(destination, floatx80_to_float64(value)); break;
        case 0x1000: memory_.write32(destination, floatx80_to_float32(value)); break;
        case 0x2000: {
          const int32_t integer = floatx80_to_int32(value);
          if (integer < INT16_MIN || integer > INT16_MAX) float_raise(float_flag_invalid);
          memory_.write16(destination, (float_exception_flags & float_flag_invalid)
              ? (uint16_t)INT16_MIN : (uint16_t)integer);
          break;
        }
        case 0x2800: memory_.write32(destination, (uint32_t)floatx80_to_int32(value)); break;
        default: {
          const int64_t integer = floatx80_to_int64(value);
          if (integer == INT64_MIN) float_raise(float_flag_invalid);
          const bool invalid = float_exception_flags & float_flag_invalid;
          write64(destination, invalid ? 0x8000000000000000ULL : (uint64_t)integer);
          break;
        }
      }
    } else if (!decimal_conversion && operation != 8 && operation != 0x0a)
      write_extended(destination, value);
    uint16_t exceptions = 0;
    if (float_exception_flags & float_flag_invalid) exceptions |= 1;
    if (float_exception_flags & float_flag_underflow) exceptions |= 2;
    if (float_exception_flags & float_flag_overflow) exceptions |= 4;
    if (float_exception_flags & float_flag_divbyzero) exceptions |= 8;
    if (float_exception_flags & float_flag_inexact) exceptions |= 16;
    environment_ |= exceptions << 8;
    if (exceptions & environment_ & 0x1f) {
      std::fprintf(stderr, "cocaine: unsupported 68k SANE exception halt (flags=0x%02x)\n",
                   exceptions);
      return false;
    }
    m68k_set_reg(M68K_REG_SP, sp + args);
    return true;
}

}  // namespace classic68k_sane
