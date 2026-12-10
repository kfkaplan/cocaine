#include "kernel/classix_math.h"

#include "MachineState.h"
#include "MathLibFunctions.h"

double classix_ceil(double value) {
  PPCVM::MachineState state;
  state.fpr[1] = value;
  // MathLib_ceil does not use its library globals or guest memory.
  MathLib_ceil(nullptr, &state);
  return state.fpr[1];
}
