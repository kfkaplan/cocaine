#pragma once

#include <CoreServices/CoreServices.h>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

#undef FE_DFL_ENV

static double classix_mathlib_round(PPCVM::MachineState* state, double value) {
  if (!std::isfinite(value) || value == 0.0) return value;
  double result;
  switch (state->fpscr.RN) {
    case 1: result = std::trunc(value); break;
    case 2: result = std::ceil(value); break;
    case 3: result = std::floor(value); break;
    default: {
      const double lower = std::floor(value);
      const double fraction = value - lower;
      result = fraction < 0.5 ? lower : fraction > 0.5 ? lower + 1 :
               std::fmod(lower, 2.0) == 0 ? lower : lower + 1;
    }
  }
  return result == 0.0 ? std::copysign(0.0, value) : result;
}

static void classix_mathlib_extra(MathLib::Globals* globals, PPCVM::MachineState* state,
                                 unsigned operation) {
  const double a = state->fpr[1];
  const double b = state->fpr[2];
  auto writable = [&](uint32_t address, size_t size) {
    if (!globals->allocator.IsGuestMemoryAccessible(address, size))
      throw std::runtime_error("Invalid MathLib output pointer");
  };
  auto write = [&](uint32_t address, const auto& value) {
    std::memcpy(globals->allocator.ToPointer<void>(address), &value, sizeof(value));
  };
  switch (operation) {
    case 0: state->fpr[1] = std::sin(a); return;
    case 1: state->fpr[1] = std::numeric_limits<double>::infinity(); return;
    case 2: state->r3 = std::fpclassify(a); return;
    case 3: state->r3 = std::fpclassify(static_cast<float>(a)); return;
    case 4: state->r3 = std::isfinite(a); return;
    case 5: state->r3 = std::isfinite(static_cast<float>(a)); return;
    case 6: state->r3 = std::isnan(a); return;
    case 7: state->r3 = std::isnan(static_cast<float>(a)); return;
    case 8: state->r3 = std::isnormal(a); return;
    case 9: state->r3 = std::isnormal(static_cast<float>(a)); return;
    case 10: state->r3 = std::signbit(a); return;
    case 11: state->r3 = std::signbit(static_cast<float>(a)); return;
    case 12: state->fpr[1] = std::nextafter(a, b); return;
    case 13: state->fpr[1] = std::nextafter(static_cast<float>(a), static_cast<float>(b)); return;
    case 14: state->fpr[1] = std::tgamma(a); return;
    case 15: state->fpr[1] = ::compound(a, b); return;
    case 16: state->fpr[1] = ::annuity(a, b); return;
    case 17:
      state->r3 = std::isunordered(a, b) ? 3 : a > b ? 0 : a < b ? 1 : 2;
      return;
    case 18: {
      writable(state->r5, sizeof(Common::Real64));
      double integral;
      const double fraction = std::modf(a, &integral);
      Common::Real64 output;
      output = integral;
      write(state->r5, output);
      state->fpr[1] = fraction;
      return;
    }
    case 19: {
      writable(state->r4, sizeof(Common::Real32));
      float integral;
      const float fraction = std::modf(static_cast<float>(a), &integral);
      Common::Real32 output;
      output = integral;
      write(state->r4, output);
      state->fpr[1] = fraction;
      return;
    }
    case 20: {
      writable(state->r3, sizeof(Common::Real64));
      Common::Real64 input;
      if (!globals->allocator.ReadGuestMemory(state->r3, &input, sizeof(input)))
        throw std::runtime_error("Invalid MathLib randomx input");
      double value = input.Get();
      const double result = ::randomx(&value);
      Common::Real64 output;
      output = value;
      write(state->r3, output);
      state->fpr[1] = result;
      return;
    }
    case 21: {
      writable(state->r5, sizeof(Common::SInt32));
      int exponent;
      const double fraction = std::frexp(a, &exponent);
      Common::SInt32 output;
      output = exponent;
      write(state->r5, output);
      state->fpr[1] = fraction;
      return;
    }
    case 22: {
      writable(state->r7, sizeof(Common::SInt32));
      int quotient;
      const double remainder = std::remquo(a, b, &quotient);
      Common::SInt32 output;
      output = quotient;
      write(state->r7, output);
      state->fpr[1] = remainder;
      return;
    }
    case 23:
    case 24: {
      std::string tag;
      uint32_t address = state->r3;
      for (;;) {
        char ch;
        if (!globals->allocator.ReadGuestMemory(address, &ch, 1))
          throw std::runtime_error("Invalid MathLib NaN tag");
        if (!ch) break;
        tag.push_back(ch);
        if (address == UINT32_MAX)
          throw std::runtime_error("Unterminated MathLib NaN tag");
        ++address;
      }
      state->fpr[1] = operation == 23 ? std::nan(tag.c_str()) : std::nanf(tag.c_str());
      return;
    }
    case 25:
    case 26: {
      double rounded;
      if (operation == 26) {
        rounded = std::round(a);
      } else rounded = classix_mathlib_round(state, a);
      int32_t result;
      if (std::isnan(rounded))
        result = operation == 25 ? INT32_MIN : INT32_MAX;
      else if (rounded >= 2147483648.0) result = INT32_MAX;
      else if (rounded <= -2147483648.0) result = INT32_MIN;
      else result = static_cast<int32_t>(rounded);
      state->r3 = static_cast<uint32_t>(result);
      return;
    }
    case 27:
    case 28:
      state->fpr[1] = classix_mathlib_round(state, a);
      return;
    default: throw std::invalid_argument("Invalid MathLib operation");
  }
}
