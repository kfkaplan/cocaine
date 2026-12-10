#include <cstdlib>
#include <pwd.h>

namespace {
passwd* test_getpwuid(uid_t uid) {
  passwd* original = getpwuid(uid);
  const char* home = std::getenv("COCAINE_TEST_HOME");
  if (!original || !home || !*home) return original;
  static thread_local passwd copy;
  copy = *original;
  copy.pw_dir = const_cast<char*>(home);
  return &copy;
}

__attribute__((used, section("__DATA,__interpose")))
const struct { decltype(&getpwuid) replacement, original; } interpose = {
    test_getpwuid, getpwuid};
}
