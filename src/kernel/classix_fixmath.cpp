#include "kernel/classix_fixmath.h"

#include "MachineState.h"
#include "InterfaceLib.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>

namespace {
int32_t saturate(int64_t value) {
  return static_cast<int32_t>(std::max<int64_t>(INT32_MIN, std::min<int64_t>(INT32_MAX, value)));
}

int64_t rounded_shift(int64_t value, unsigned shift) {
  const int64_t divisor = int64_t{1} << shift;
  value += divisor / 2;
  int64_t result = value / divisor;
  if (value < 0 && value % divisor) --result;
  return result;
}

int32_t divide(int32_t numerator, int32_t denominator, unsigned shift) {
  if (!denominator) return numerator < 0 ? INT32_MIN : INT32_MAX;
  const bool negative = (numerator < 0) != (denominator < 0);
  const int64_t n = numerator < 0 ? -int64_t{numerator} : numerator;
  const int64_t d = denominator < 0 ? -int64_t{denominator} : denominator;
  const int64_t scaled = n * (int64_t{1} << shift);
  int64_t result = scaled / d;
  const int64_t remainder = scaled % d;
  if (negative ? remainder * 2 > d : remainder * 2 >= d) ++result;
  return saturate(negative ? -result : result);
}
}

void classix_fixmath(PPCVM::MachineState* state, unsigned operation) {
  const int32_t a = static_cast<int32_t>(state->r3);
  const int32_t b = static_cast<int32_t>(state->r4);
  int32_t result;
  switch (operation) {
    case 0: result = saturate(int64_t{a} * 16384); break; // Fix2Frac
    case 1: result = static_cast<int32_t>(rounded_shift(a, 16)); break; // Fix2Long
    case 2: state->fpr[1] = a / 65536.0; return; // Fix2X
    case 3: // FixATan2
    case 10: // FracCos
    case 13: // FracSin
    case 14: // FracSqrt
      state->r3 = classix_fixmath_leopard(operation, state->r3, state->r4);
      return;
    case 4: result = divide(a, b, 16); break; // FixDiv
    case 5: result = saturate(rounded_shift(int64_t{a} * b, 16)); break; // FixMul
    case 6: result = divide(static_cast<int16_t>(state->r3),
                            static_cast<int16_t>(state->r4), 16); break; // FixRatio
    case 7: result = std::min<int32_t>(32767,
                    static_cast<int32_t>(rounded_shift(a, 16))); break; // FixRound
    case 8: result = static_cast<int32_t>(rounded_shift(a, 14)); break; // Frac2Fix
    case 9: state->fpr[1] = a / 1073741824.0; return; // Frac2X
    case 11: result = divide(a, b, 30); break; // FracDiv
    case 12: result = saturate(rounded_shift(int64_t{a} * b, 30)); break; // FracMul
    case 15: result = saturate(int64_t{a} * 65536); break; // Long2Fix
    case 16: // X2Fix
    case 17: { // X2Frac
      static_assert(sizeof(double) == sizeof(uint64_t));
      uint64_t bits;
      std::memcpy(&bits, &state->fpr[1], sizeof(bits));
      state->r3 = classix_fixmath_leopard(operation, bits >> 32, bits);
      return;
    }
    default: throw std::invalid_argument("Invalid FixMath operation");
  }
  state->r3 = static_cast<uint32_t>(result);
}

void classix_widemath(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                     unsigned operation) {
  if (operation < 18 || operation > 27)
    throw std::invalid_argument("Invalid wide math operation");
  auto& allocator = globals->allocator;
  const bool multiply = operation == 22;
  const bool compare = operation == 20;
  const bool divide = operation == 21;
  const bool wide_divide = operation == 27;
  const bool sqrt = operation == 25;
  const bool second_wide = operation == 18 || compare || operation == 26;
  const uint32_t target = multiply ? state->r5 : state->r3;
  const bool writes_target = !compare && !divide && !sqrt;
  if (writes_target && !allocator.IsGuestMemoryAccessible(target, 8))
    throw std::runtime_error("Invalid wide math output");

  auto read_wide = [&](uint32_t address, size_t index, std::array<uint32_t, 6>& args) {
    uint8_t bytes[8];
    if (!allocator.ReadGuestMemory(address, bytes, sizeof(bytes)))
      throw std::runtime_error("Invalid wide math input");
    for (size_t word = 0; word < 2; ++word) {
      const auto* p = bytes + word * 4;
      args[index + word] = (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) |
                           (uint32_t{p[2]} << 8) | p[3];
    }
  };
  std::array<uint32_t, 6> args{};
  if (!multiply) read_wide(state->r3, 0, args);
  if (second_wide) read_wide(state->r4, 2, args);
  args[4] = multiply ? state->r3 : state->r4;
  args[5] = multiply ? state->r4 : 0;
  if (divide || wide_divide) {
    const uint32_t remainder = state->r5;
    if (remainder == UINT32_MAX && divide) {
      args[5] = 2;
    } else if (remainder) {
      if (!allocator.IsGuestMemoryAccessible(remainder, 4))
        throw std::runtime_error("Invalid wide math remainder");
      args[5] = 1;
    }
  }
  const auto response = classix_widemath_leopard(operation, args);
  auto write_word = [&](uint32_t address, uint32_t value) {
    auto* p = allocator.ToPointer<uint8_t>(address);
    p[0] = static_cast<uint8_t>(value >> 24);
    p[1] = static_cast<uint8_t>(value >> 16);
    p[2] = static_cast<uint8_t>(value >> 8);
    p[3] = static_cast<uint8_t>(value);
  };
  if ((divide || wide_divide) && args[5] == 1) write_word(state->r5, response[3]);
  if (writes_target) {
    write_word(target, response[0]);
    write_word(target + 4, response[1]);
  }
  state->r3 = (compare || divide || sqrt) ? response[2] : target;
}
