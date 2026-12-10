#include "kernel/classix_allocator.h"
#include "Interpreter.h"

#include <array>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {
uint64_t bits(const double& value) {
  uint64_t result;
  std::memcpy(&result, &value, sizeof(result));
  return result;
}

void set_bits(double& value, uint64_t raw) {
  std::memcpy(&value, &raw, sizeof(raw));
}
}

int main() {
  static_assert(sizeof(double) == sizeof(uint64_t) &&
                std::numeric_limits<double>::is_iec559, "IEEE binary64 required");
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
    return 1;
  }
  ClassixGuestAllocator allocator(memory);
  PPCVM::MachineState state;
  PPCVM::Execution::Interpreter interpreter(allocator, state);
  auto* code = allocator.Allocate(Common::AllocationDetails("fneg test", 8), 8);
  auto* instruction = reinterpret_cast<Common::UInt32*>(code);
  const std::array<uint64_t, 12> values = {
      0, 0x8000000000000000ull, 0x3ff8000000000000ull, 0xbff8000000000000ull,
      1, 0x8000000000000001ull, 0x7ff0000000000000ull, 0xfff0000000000000ull,
      0x7ff8000000001234ull, 0xfff8000000005678ull,
      0x7ff0000000001234ull, 0xfff0000000005678ull};
  for (uint64_t input : values) {
    for (unsigned rc = 0; rc < 2; ++rc) {
      for (unsigned scenario = 0; scenario < 3; ++scenario) {
        for (unsigned flags = 0; flags < 16; ++flags) {
          const unsigned source = scenario == 0 ? 0 : 7;
          const unsigned destination = scenario == 2 ? 13 : source;
          for (unsigned i = 0; i < 32; ++i)
            set_bits(state.fpr[i], 0x3ff0000000000000ull + i);
          set_bits(state.fpr[source], input);
          std::array<uint64_t, 32> before{};
          for (unsigned i = 0; i < 32; ++i) before[i] = bits(state.fpr[i]);
          state.SetCR(0x12345678);
          state.fpscr.hex = (flags << 28) | 0x0a55c3b9;
          state.gpr[3] = 0x12345678;
          state.xer = 0x87654321;
          state.lr = 0x98765432;
          state.ctr = 0xabcdef01;
          const uint32_t fpscr = state.fpscr.hex;
          const uint32_t encoded = 0xfc000050u | (destination << 21) |
                                   (source << 11) | rc;
          *instruction = encoded;
          std::feclearexcept(FE_ALL_EXCEPT);
          if (interpreter.ExecuteOne(instruction) != instruction + 1 ||
              std::fetestexcept(FE_ALL_EXCEPT) || state.fpscr.hex != fpscr ||
              state.gpr[3] != 0x12345678 || state.xer != 0x87654321 ||
              state.lr != 0x98765432 || state.ctr != 0xabcdef01 ||
              state.GetCR() != (rc ? (0x10345678u | (flags << 24)) : 0x12345678u)) {
            std::fprintf(stderr, "fneg status/advance failed for %016llx rc=%u scenario=%u flags=%x\n",
                         static_cast<unsigned long long>(input), rc, scenario, flags);
            return 1;
          }
          for (unsigned i = 0; i < 32; ++i) {
            const uint64_t expected = i == destination ? input ^ 0x8000000000000000ull : before[i];
            if (bits(state.fpr[i]) != expected) {
              std::fprintf(stderr, "fneg register %u failed for %016llx rc=%u scenario=%u\n",
                           i, static_cast<unsigned long long>(input), rc, scenario);
              return 1;
            }
          }
        }
      }
    }
  }
  for (unsigned op = 28; op <= 31; ++op) {
    for (unsigned rc = 0; rc < 2; ++rc) {
      state.fpr[1] = 2;
      state.fpr[31] = 3;
      state.fpr[0] = 4;
      state.fpscr.hex = 0xa0000000;
      state.SetCR(0x12345678);
      *instruction = 0xfc0107c0u | (op << 1) | rc;
      const double expected = op == 28 ? 2 : op == 29 ? 10 : op == 30 ? -2 : -10;
      if (interpreter.ExecuteOne(instruction) != instruction + 1 ||
          state.fpr[0] != expected || state.fpscr.hex != 0xa0000000 ||
          state.GetCR() != (rc ? 0x1a345678u : 0x12345678u)) {
        std::fprintf(stderr, "fused PPC operation %u rc=%u failed\n", op, rc);
        return 2;
      }
    }
  }
  for (unsigned op : {28u, 30u}) {
    state.fpr[1] = 1.0 + std::ldexp(1.0, -27);
    state.fpr[31] = 1.0 - std::ldexp(1.0, -27);
    state.fpr[0] = 1;
    *instruction = 0xfc0107c0u | (op << 1);
    interpreter.ExecuteOne(instruction);
    if (state.fpr[0] != (op == 28 ? -1 : 1) * std::ldexp(1.0, -54)) {
      std::fprintf(stderr, "fused PPC operation %u rounded twice\n", op);
      return 3;
    }
  }
  for (unsigned op : {30u, 31u}) {
    state.fpr[1] = state.fpr[31] = 1;
    state.fpr[0] = op == 30 ? 1 : -1;
    *instruction = 0xfc0107c0u | (op << 1);
    interpreter.ExecuteOne(instruction);
    if (bits(state.fpr[0]) != 0x8000000000000000ull) {
      std::fprintf(stderr, "negated fused PPC operation %u lost negative zero\n", op);
      return 4;
    }
    set_bits(state.fpr[0], 0x7ff8000000001234ull);
    const double input = state.fpr[0];
    const double expected = std::fma(1.0, 1.0, op == 30 ? -input : input);
    interpreter.ExecuteOne(instruction);
    if (bits(state.fpr[0]) != bits(expected)) {
      std::fprintf(stderr, "negated fused PPC operation %u changed its NaN\n", op);
      return 5;
    }
  }
  allocator.Deallocate(code);
  return 0;
}
