#include "cpu/ppc/ppc.h"
#include "kernel/classix_math.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {
void put(std::vector<u8>& mem, u32 at, u32 value) {
  for (int i = 0; i < 4; ++i) mem[at + i] = (u8)(value >> (24 - 8 * i));
}
}

int main() {
  std::vector<u8> mem(0x2000);
  put(mem, 0x1000, kPPCHostCall | 0x123);
  put(mem, 0x1004, 0x44000002);  // sc
  const double values[][2] = {{2.25, 3.0}, {-2.25, -2.0}, {0.0, 0.0}, {-0.0, -0.0}};
  for (const auto& pair : values) {
    for (bool jit : {false, true}) {
      PPCState state;
      state.mem = mem.data();
      state.pc = 0x1000;
      state.fpr[1].d = pair[0];
      state.gpr[3] = 0x12345678;
      const PPCStop first = jit ? ppc_run(state, 16) : ppc_interp(state, 16);
      if (first.kind != PPCStopKind::HostCall || first.insn != (kPPCHostCall | 0x123)) {
        std::fprintf(stderr, "PPC host call failed (jit=%d)\n", jit);
        return 1;
      }
      state.fpr[1].d = classix_ceil(state.fpr[1].d);
      const PPCStop second = jit ? ppc_run(state, 16) : ppc_interp(state, 16);
      if (second.kind != PPCStopKind::Syscall || state.gpr[3] != 0x12345678 ||
          state.fpr[1].d != pair[1] || std::signbit(state.fpr[1].d) != std::signbit(pair[1])) {
        std::fprintf(stderr, "Classix ceil failed for %g (jit=%d)\n", pair[0], jit);
        return 1;
      }
    }
  }
  return 0;
}
