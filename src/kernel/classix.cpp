#include "kernel/hooks.h"

#include <cstdlib>
#include <cstring>

#include "kernel/classix_math.h"

namespace {
void ceil_hook(GuestCall& c) {
  log_debug("Classix MathLib ceil");
  c.ret_f(classix_ceil(c.d()));
}

const HookSpec kMath[] = {{"ceil", ceil_hook}};
const HookLibrary kLibraries[] = {{"/usr/lib/libSystem.B.dylib", "", kMath, 1, false}};
}

const HookLibrary* classix_hook_libraries(size_t& n) {
  const char* enabled = std::getenv("COCAINE_CLASSIX_MATH");
  n = enabled && std::strcmp(enabled, "1") == 0 ? 1 : 0;
  return kLibraries;
}
