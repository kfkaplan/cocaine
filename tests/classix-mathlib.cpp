#include "kernel/classix_allocator.h"
#include "MathLib.h"
#include "MathLibFunctions.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

int main() {
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
    return 1;
  }
  ClassixGuestAllocator allocator(memory);
  MathLib::Globals* globals = LibraryLoad(&allocator, nullptr);
  PPCVM::MachineState state{};
  using Call = void (*)(MathLib::Globals*, PPCVM::MachineState*);
  auto call = [&](Call function, double a, double b = 0.0) {
    state.fpr[1] = a;
    state.fpr[2] = b;
    function(globals, &state);
  };
  call(MathLib_sin, 0.5);
  if (std::fabs(state.fpr[1] - 0.479425538604203) > 1e-15) return 2;
  call(MathLib_sin, -0.0);
  if (state.fpr[1] != 0.0 || !std::signbit(state.fpr[1])) return 3;
  call(MathLib___inf, 0.0);
  if (!std::isinf(state.fpr[1]) || std::signbit(state.fpr[1])) return 4;

  const double nan = std::numeric_limits<double>::quiet_NaN();
  struct Classification { Call function; double input; uint32_t expected; };
  const Classification classes[] = {
    {MathLib___fpclassifyd, nan, 1},
    {MathLib___fpclassifyd, INFINITY, 2},
    {MathLib___fpclassifyd, -0.0, 3},
    {MathLib___fpclassifyd, 1.0, 4},
    {MathLib___fpclassifyd, 1e-310, 5},
    {MathLib___fpclassifyf, 1e-40, 5},
    {MathLib___isfinited, INFINITY, 0},
    {MathLib___isfinitef, 1.0, 1},
    {MathLib___isnand, nan, 1},
    {MathLib___isnanf, 0.0, 0},
    {MathLib___isnormald, 1e-310, 0},
    {MathLib___isnormalf, 1.0, 1},
    {MathLib___signbitd, -0.0, 1},
    {MathLib___signbitf, -1.0, 1},
  };
  for (const auto& test : classes) {
    call(test.function, test.input);
    if (state.r3 != test.expected) return 5;
  }
  call(MathLib_nextafterd, 0.0, 1.0);
  if (state.fpr[1] != std::numeric_limits<double>::denorm_min()) return 6;
  call(MathLib_nextafterf, 0.0, -1.0);
  if (state.fpr[1] != -std::numeric_limits<float>::denorm_min()) return 7;
  call(MathLib_gamma, -0.5);
  if (std::fabs(state.fpr[1] - -3.5449077018110318) > 1e-14) return 8;
  call(MathLib_compound, 0.1, 2.0);
  if (std::fabs(state.fpr[1] - 1.21) > 1e-14) return 9;
  call(MathLib_annuity, 0.0, 5.0);
  if (state.fpr[1] != 5.0) return 10;
  for (const auto& item : {0, 1, 2, 3}) {
    call(MathLib_relation, item == 0 ? 2 : item == 3 ? nan : 1,
         item == 1 ? 2 : 1);
    if (state.r3 != static_cast<uint32_t>(item)) return 11;
  }
  call(MathLib_roundtol, -2.5);
  if (static_cast<int32_t>(state.r3) != -3) return 12;
  call(MathLib_roundtol, nan);
  if (state.r3 != INT32_MAX) return 13;
  for (unsigned mode = 0; mode < 4; ++mode) {
    state.fpscr.RN = mode;
    call(MathLib_rinttol, -1.5);
    const int32_t expected[] = {-2, -1, -1, -2};
    if (static_cast<int32_t>(state.r3) != expected[mode]) return 14;
    call(MathLib_rint, -0.5);
    const double rounded[] = {-0.0, -0.0, -0.0, -1.0};
    if (state.fpr[1] != rounded[mode] ||
        (state.fpr[1] == 0.0 && !std::signbit(state.fpr[1]))) return 43;
    call(MathLib_nearbyint, 1.5);
    const double nearby[] = {2, 1, 2, 1};
    if (state.fpr[1] != nearby[mode]) return 44;
  }
  state.fpscr.RN = 0;
  call(MathLib_rinttol, nan);
  if (state.r3 != static_cast<uint32_t>(INT32_MIN)) return 15;

  constexpr uint32_t page = 0x35000000;
  if (!memory.map(page, GuestMemory::kPageSize, GuestMemory::kRead | GuestMemory::kWrite))
    return 16;
  state.r5 = page + 1;
  call(MathLib_modf, -3.25);
  Common::Real64 real64;
  if (!memory.copy_in(&real64, page + 1, sizeof(real64)) ||
      real64.Get() != -3.0 || state.fpr[1] != -0.25) return 17;
  state.r4 = page + 1;
  call(MathLib_modff, 2.75);
  Common::Real32 real32;
  if (!memory.copy_in(&real32, page + 1, sizeof(real32)) ||
      real32.Get() != 2.0f || state.fpr[1] != 0.75) return 18;
  call(MathLib_frexp, 8.0);
  Common::SInt32 integer;
  if (!memory.copy_in(&integer, page + 1, sizeof(integer)) ||
      integer.Get() != 4 || state.fpr[1] != 0.5) return 19;
  state.r7 = page + 1;
  call(MathLib_remquo, 7.0, 2.0);
  if (!memory.copy_in(&integer, page + 1, sizeof(integer)) ||
      integer.Get() != 4 || state.fpr[1] != -1.0) return 20;
  state.r4 = 7;
  state.r5 = static_cast<uint32_t>(-2);
  call(MathLib_ldexp, 8.0);
  if (state.fpr[1] != 2.0) return 45;
  real64 = 12345.0;
  if (!memory.copy_out(page + 1, &real64, sizeof(real64))) return 21;
  state.r3 = page + 1;
  call(MathLib_randomx, 0.0);
  if (!memory.copy_in(&real64, page + 1, sizeof(real64)) ||
      real64.Get() != 207482415.0 || state.fpr[1] != 207482415.0) return 22;
  const char tag[] = "0xff";
  if (!memory.copy_out(page + 1, tag, sizeof(tag))) return 23;
  state.r3 = page + 1;
  call(MathLib_nan, 0.0);
  uint64_t bits;
  std::memcpy(&bits, &state.fpr[1], sizeof(bits));
  if (bits != UINT64_C(0x7ff80000000000ff)) return 24;
  call(MathLib_nanf, 0.0);
  const float single = static_cast<float>(state.fpr[1]);
  uint32_t singleBits;
  std::memcpy(&singleBits, &single, sizeof(singleBits));
  if (singleBits != UINT32_C(0x7fc000ff)) return 25;

  const uint8_t form[] = {0, 0, 0, 5};
  if (!memory.copy_out(page + 64, form, sizeof(form))) return 31;
  state.r3 = page + 64;
  state.r6 = page + 80;
  call(MathLib_num2dec, -2.5);
  uint8_t decimalBytes[42];
  if (!memory.copy_in(decimalBytes, page + 80, sizeof(decimalBytes)) ||
      decimalBytes[0] != 1 || decimalBytes[2] != 0xff || decimalBytes[3] != 0xfc ||
      decimalBytes[4] != 5 || std::memcmp(decimalBytes + 5, "25000", 5)) return 32;
  state.r3 = page + 80;
  call(MathLib_dec2num, 0.0);
  if (state.fpr[1] != -2.5) return 33;
  state.r3 = page + 80;
  call(MathLib_dec2f, 0.0);
  if (state.fpr[1] != -2.5) return 34;
  state.r3 = page + 80;
  call(MathLib_dec2s, 0.0);
  if (static_cast<int32_t>(state.r3) != -2) return 35;
  state.r3 = page + 80;
  call(MathLib_dec2l, 0.0);
  if (static_cast<int32_t>(state.r3) != -2) return 36;
  state.r3 = page + 64;
  state.r4 = page + 80;
  state.r5 = page + 128;
  call(MathLib_dec2str, 0.0);
  char formatted[11];
  if (!memory.copy_in(formatted, page + 128, sizeof(formatted)) ||
      std::strcmp(formatted, "-2.5000e+0")) return 37;
  const char inputText[] = "-12.5e2 xyz";
  const uint8_t initialShort[] = {0, 1};
  if (!memory.copy_out(page + 160, inputText, sizeof(inputText)) ||
      !memory.copy_out(page + 180, initialShort, 2)) return 38;
  state.r3 = page + 160;
  state.r4 = page + 180;
  state.r5 = page + 80;
  state.r6 = page + 182;
  call(MathLib_str2dec, 0.0);
  state.r3 = page + 80;
  call(MathLib_dec2num, 0.0);
  if (state.fpr[1] != 1250.0) return 39;
  real64 = 1.5;
  if (!memory.copy_out(page + 200, &real64, sizeof(real64))) return 40;
  state.r3 = page + 200;
  state.r4 = page + 210;
  call(MathLib_dtox80, 0.0);
  const uint8_t expected80[] = {0x3f, 0xff, 0xc0, 0, 0, 0, 0, 0, 0, 0};
  uint8_t extended[10];
  if (!memory.copy_in(extended, page + 210, sizeof(extended)) ||
      std::memcmp(extended, expected80, sizeof(extended))) return 41;
  state.r3 = page + 210;
  call(MathLib_x80tod, 0.0);
  if (state.fpr[1] != 1.5) return 42;
  const uint8_t invalidLength = 37;
  if (!memory.copy_out(page + 84, &invalidLength, 1)) return 46;
  bool rejectedDecimal = false;
  try {
    state.r3 = page + 80;
    call(MathLib_dec2num, 0.0);
  } catch (const std::runtime_error&) {
    rejectedDecimal = true;
  }
  if (!rejectedDecimal) return 47;
  const uint8_t invalidIndex[] = {0, 100};
  if (!memory.copy_out(page + 180, invalidIndex, 2)) return 48;
  bool rejectedIndex = false;
  try {
    state.r3 = page + 160;
    state.r4 = page + 180;
    state.r5 = page + 80;
    state.r6 = page + 182;
    call(MathLib_str2dec, 0.0);
  } catch (const std::runtime_error&) {
    rejectedIndex = true;
  }
  if (!rejectedIndex) return 49;
  if (!memory.copy_out(page + 80, decimalBytes, sizeof(decimalBytes))) return 50;

  const char unterminated = '1';
  if (!memory.copy_out(page + GuestMemory::kPageSize - 1, &unterminated, 1)) return 29;
  if (!memory.protect(page, GuestMemory::kPageSize, GuestMemory::kRead)) return 26;
  state.r3 = page + 80;
  call(MathLib_dec2num, 0.0);
  if (state.fpr[1] != -2.5) return 51;
  for (const Call function : {MathLib_modf, MathLib_modff, MathLib_frexp,
                              MathLib_remquo, MathLib_randomx}) {
    bool rejected = false;
    try {
      state.r3 = state.r4 = state.r5 = state.r7 = page + 1;
      call(function, 2.5, 1.0);
    } catch (const std::runtime_error&) {
      rejected = true;
    }
    if (!rejected || state.fpr[1] != 2.5) return 27;
  }
  state.r3 = page + 1;
  call(MathLib_nan, 0.0);
  if (!std::isnan(state.fpr[1])) return 28;
  bool rejectedTag = false;
  try {
    state.r3 = page + GuestMemory::kPageSize - 1;
    call(MathLib_nan, 0.0);
  } catch (const std::runtime_error&) {
    rejectedTag = true;
  }
  if (!rejectedTag) return 30;
  memory.unmap(page, GuestMemory::kPageSize);
  LibraryUnload(globals);
  return 0;
}
