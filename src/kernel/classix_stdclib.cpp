#include "kernel/classix_stdclib.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <unordered_map>
#include <vector>

#include "Interpreter.h"
#include "MachineState.h"

namespace {
using PPCVM::MachineState;

// Guest-visible data exported by StdCLib.
struct DataLayout {
  static constexpr uint32_t kCPhase = 0x000;
  static constexpr uint32_t kExitStatus = 0x010;
  static constexpr uint32_t kIntEnv = 0x020;       // 18 bytes
  static constexpr uint32_t kErrno = 0x040;
  static constexpr uint32_t kPCType = 0x050;       // pointer to the table
  static constexpr uint32_t kNubAt3 = 0x060;
  static constexpr uint32_t kTargetForExit = 0x100;  // 256-byte jump buffer
  static constexpr uint32_t kCType = 0x200;        // 256-byte table
  static constexpr uint32_t kSize = 0x300;
};

constexpr uint32_t kMacEpochOffset = 2082844800u;

struct Globals {
  Common::Allocator& allocator;
  uint8_t* data = nullptr;
  uint32_t data_address = 0;
  std::vector<uint32_t> at_exit;  // transition vectors, in registration order
  uint32_t strtok_next = 0;
  uint32_t random_seed = 1;
  bool exiting = false;

  explicit Globals(Common::Allocator& allocator) : allocator(allocator) {}
};

uint8_t* mem(Globals& g, uint32_t address) { return g.allocator.ToPointer<uint8_t>(address); }

uint32_t rd32(Globals& g, uint32_t address) {
  const uint8_t* p = mem(g, address);
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
void wr32(Globals& g, uint32_t address, uint32_t value) {
  uint8_t* p = mem(g, address);
  p[0] = value >> 24;
  p[1] = value >> 16;
  p[2] = value >> 8;
  p[3] = value;
}
std::string cstr(Globals& g, uint32_t address) {
  return address ? std::string(reinterpret_cast<const char*>(mem(g, address))) : std::string();
}

// ---- guest calls ------------------------------------------------------------------------

uint32_t call_guest(Globals& g, MachineState* caller, uint32_t vector,
                    std::initializer_list<uint32_t> arguments) {
  MachineState state = *caller;
  uint32_t* registers[] = {&state.r3, &state.r4, &state.r5, &state.r6,
                           &state.r7, &state.r8, &state.r9, &state.r10};
  size_t index = 0;
  for (uint32_t argument : arguments)
    if (index < 8) *registers[index++] = argument;
  state.r1 = (caller->r1 - 128) & ~15u;
  state.r2 = rd32(g, vector + 4);
  PPCVM::Execution::Interpreter interpreter(g.allocator, state);
  state.lr = g.allocator.ToIntPtr(interpreter.GetEndAddress());
  interpreter.Execute(g.allocator.ToPointer<Common::UInt32>(rd32(g, vector)));
  return state.r3;
}

// ---- varargs ----------------------------------------------------------------------------

class Arguments {
 public:
  virtual ~Arguments() = default;
  virtual uint32_t word() = 0;
  double real() {
    const uint64_t high = word();
    const uint64_t bits = high << 32 | word();
    double value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
  }
};

// Arguments of a call: r3-r10, then the parameter area above the linkage area.
class RegisterArguments final : public Arguments {
 public:
  RegisterArguments(Globals& g, MachineState* state, unsigned first_slot)
      : g_(g), state_(state), slot_(first_slot) {}
  uint32_t word() override {
    const unsigned slot = slot_++;
    return slot < 8 ? state_->gpr[3 + slot] : rd32(g_, state_->r1 + 24 + 4 * slot);
  }

 private:
  Globals& g_;
  MachineState* state_;
  unsigned slot_;
};

// A va_list is a pointer into the spilled parameter area.
class ListArguments final : public Arguments {
 public:
  ListArguments(Globals& g, uint32_t address) : g_(g), address_(address) {}
  uint32_t word() override {
    const uint32_t value = rd32(g_, address_);
    address_ += 4;
    return value;
  }

 private:
  Globals& g_;
  uint32_t address_;
};

std::string format(Globals& g, uint32_t format_address, Arguments& args) {
  const std::string text = cstr(g, format_address);
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '%') {
      out += text[i];
      continue;
    }
    std::string spec = "%";
    ++i;
    int long_count = 0;
    bool half = false;
    for (; i < text.size(); ++i) {
      const char c = text[i];
      if (c == '*') {
        spec += std::to_string(static_cast<int32_t>(args.word()));
      } else if (std::strchr("-+ #0123456789.", c)) {
        spec += c;
      } else if (c == 'l') {
        ++long_count;
      } else if (c == 'h') {
        half = true;
      } else if (c == 'L' || c == 'z' || c == 't' || c == 'j') {
        // Long double is a double on this ABI; sizes match int otherwise.
      } else {
        break;
      }
    }
    if (i >= text.size()) break;
    const char conversion = text[i];
    char buffer[512];
    switch (conversion) {
      case '%':
        out += '%';
        break;
      case 'd':
      case 'i':
        if (long_count >= 2) {
          const uint64_t high = args.word();
          const long long value = static_cast<long long>(high << 32 | args.word());
          std::snprintf(buffer, sizeof buffer, (spec + "lld").c_str(), value);
        } else {
          int32_t value = static_cast<int32_t>(args.word());
          if (half) value = static_cast<int16_t>(value);
          std::snprintf(buffer, sizeof buffer, (spec + "d").c_str(), value);
        }
        out += buffer;
        break;
      case 'u':
      case 'x':
      case 'X':
      case 'o':
        if (long_count >= 2) {
          const uint64_t high = args.word();
          const unsigned long long value = high << 32 | args.word();
          std::snprintf(buffer, sizeof buffer, (spec + "ll" + conversion).c_str(), value);
        } else {
          uint32_t value = args.word();
          if (half) value = static_cast<uint16_t>(value);
          std::snprintf(buffer, sizeof buffer, (spec + conversion).c_str(), value);
        }
        out += buffer;
        break;
      case 'c':
        std::snprintf(buffer, sizeof buffer, (spec + "c").c_str(), static_cast<int>(args.word() & 0xFF));
        out += buffer;
        break;
      case 's': {
        const uint32_t address = args.word();
        const std::string value = address ? cstr(g, address) : "(null)";
        if (spec == "%") {
          out += value;
        } else {
          std::vector<char> wide(value.size() + 512);
          std::snprintf(wide.data(), wide.size(), (spec + "s").c_str(), value.c_str());
          out += wide.data();
        }
        break;
      }
      case 'p':
        std::snprintf(buffer, sizeof buffer, "%08X", args.word());
        out += buffer;
        break;
      case 'f':
      case 'F':
      case 'e':
      case 'E':
      case 'g':
      case 'G':
        std::snprintf(buffer, sizeof buffer, (spec + conversion).c_str(), args.real());
        out += buffer;
        break;
      case 'n':
        args.word();
        break;
      default:
        out += spec;
        out += conversion;
    }
  }
  return out;
}

uint32_t store_string(Globals& g, uint32_t destination, const std::string& text) {
  std::memcpy(mem(g, destination), text.c_str(), text.size() + 1);
  return static_cast<uint32_t>(text.size());
}

// ---- natives ----------------------------------------------------------------------------

#define STDC(name)                                                                  \
  void stdc_##name(Globals& g, MachineState* state);                                \
  void native_##name(void* globals, MachineState* state) {                          \
    stdc_##name(*static_cast<Globals*>(globals), state);                            \
  }                                                                                 \
  void stdc_##name([[maybe_unused]] Globals& g, [[maybe_unused]] MachineState* state)

// Memory and strings.
STDC(memcpy) { std::memmove(mem(g, state->r3), mem(g, state->r4), state->r5); }
STDC(memmove) { std::memmove(mem(g, state->r3), mem(g, state->r4), state->r5); }
STDC(memset) { std::memset(mem(g, state->r3), static_cast<int>(state->r4), state->r5); }
STDC(memcmp) { state->r3 = std::memcmp(mem(g, state->r3), mem(g, state->r4), state->r5); }
STDC(memchr) {
  const void* found = std::memchr(mem(g, state->r3), static_cast<int>(state->r4), state->r5);
  state->r3 = found ? state->r3 + static_cast<uint32_t>(static_cast<const uint8_t*>(found) - mem(g, state->r3)) : 0;
}
STDC(strlen) { state->r3 = static_cast<uint32_t>(std::strlen(reinterpret_cast<char*>(mem(g, state->r3)))); }
STDC(strcpy) {
  std::strcpy(reinterpret_cast<char*>(mem(g, state->r3)), reinterpret_cast<char*>(mem(g, state->r4)));
}
STDC(strncpy) {
  std::strncpy(reinterpret_cast<char*>(mem(g, state->r3)), reinterpret_cast<char*>(mem(g, state->r4)), state->r5);
}
STDC(strcat) {
  std::strcat(reinterpret_cast<char*>(mem(g, state->r3)), reinterpret_cast<char*>(mem(g, state->r4)));
}
STDC(strncat) {
  std::strncat(reinterpret_cast<char*>(mem(g, state->r3)), reinterpret_cast<char*>(mem(g, state->r4)), state->r5);
}
STDC(strcmp) {
  state->r3 = std::strcmp(reinterpret_cast<char*>(mem(g, state->r3)), reinterpret_cast<char*>(mem(g, state->r4)));
}
STDC(strncmp) {
  state->r3 = std::strncmp(reinterpret_cast<char*>(mem(g, state->r3)),
                           reinterpret_cast<char*>(mem(g, state->r4)), state->r5);
}
STDC(strchr) {
  const char* base = reinterpret_cast<char*>(mem(g, state->r3));
  const char* found = std::strchr(base, static_cast<int>(state->r4));
  state->r3 = found ? state->r3 + static_cast<uint32_t>(found - base) : 0;
}
STDC(strrchr) {
  const char* base = reinterpret_cast<char*>(mem(g, state->r3));
  const char* found = std::strrchr(base, static_cast<int>(state->r4));
  state->r3 = found ? state->r3 + static_cast<uint32_t>(found - base) : 0;
}
STDC(strstr) {
  const char* base = reinterpret_cast<char*>(mem(g, state->r3));
  const char* found = std::strstr(base, reinterpret_cast<char*>(mem(g, state->r4)));
  state->r3 = found ? state->r3 + static_cast<uint32_t>(found - base) : 0;
}
STDC(strpbrk) {
  const char* base = reinterpret_cast<char*>(mem(g, state->r3));
  const char* found = std::strpbrk(base, reinterpret_cast<char*>(mem(g, state->r4)));
  state->r3 = found ? state->r3 + static_cast<uint32_t>(found - base) : 0;
}
STDC(strspn) {
  state->r3 = static_cast<uint32_t>(std::strspn(reinterpret_cast<char*>(mem(g, state->r3)),
                                                reinterpret_cast<char*>(mem(g, state->r4))));
}
STDC(strcspn) {
  state->r3 = static_cast<uint32_t>(std::strcspn(reinterpret_cast<char*>(mem(g, state->r3)),
                                                 reinterpret_cast<char*>(mem(g, state->r4))));
}
STDC(strtok) {
  uint32_t start = state->r3 ? state->r3 : g.strtok_next;
  const std::string delimiters = cstr(g, state->r4);
  if (!start) {
    state->r3 = 0;
    return;
  }
  char* text = reinterpret_cast<char*>(mem(g, start));
  text += std::strspn(text, delimiters.c_str());
  if (!*text) {
    g.strtok_next = 0;
    state->r3 = 0;
    return;
  }
  const uint32_t token = start + static_cast<uint32_t>(text - reinterpret_cast<char*>(mem(g, start)));
  char* end = text + std::strcspn(text, delimiters.c_str());
  if (*end) {
    *end = 0;
    g.strtok_next = token + static_cast<uint32_t>(end - text) + 1;
  } else {
    g.strtok_next = 0;
  }
  state->r3 = token;
}
STDC(strerror) { state->r3 = 0; }

// Pascal strings.
STDC(PLstrlen) { state->r3 = mem(g, state->r3)[0]; }
STDC(PLstrcpy) {
  uint8_t* destination = mem(g, state->r3);
  const uint8_t* source = mem(g, state->r4);
  std::memmove(destination, source, source[0] + 1u);
}
STDC(PLstrcat) {
  uint8_t* destination = mem(g, state->r3);
  const uint8_t* source = mem(g, state->r4);
  const unsigned length = std::min<unsigned>(source[0], 255u - destination[0]);
  std::memcpy(destination + 1 + destination[0], source + 1, length);
  destination[0] = static_cast<uint8_t>(destination[0] + length);
}
STDC(PLstrcmp) {
  const uint8_t* a = mem(g, state->r3);
  const uint8_t* b = mem(g, state->r4);
  const int order = std::memcmp(a + 1, b + 1, std::min(a[0], b[0]));
  state->r3 = order ? (order < 0 ? -1 : 1) : (a[0] == b[0] ? 0 : (a[0] < b[0] ? -1 : 1));
}
STDC(PLstrncmp) {
  const uint8_t* a = mem(g, state->r3);
  const uint8_t* b = mem(g, state->r4);
  const unsigned count = state->r5;
  const unsigned la = std::min<unsigned>(a[0], count), lb = std::min<unsigned>(b[0], count);
  const int order = std::memcmp(a + 1, b + 1, std::min(la, lb));
  state->r3 = order ? (order < 0 ? -1 : 1) : (la == lb ? 0 : (la < lb ? -1 : 1));
}
STDC(PLstrncpy) {
  uint8_t* destination = mem(g, state->r3);
  const uint8_t* source = mem(g, state->r4);
  const unsigned length = std::min<unsigned>(source[0], state->r5);
  std::memmove(destination + 1, source + 1, length);
  destination[0] = static_cast<uint8_t>(length);
}

// Character classification (the C locale; Mac Roman high bytes are not classed).
STDC(toupper) { state->r3 = std::toupper(static_cast<int>(state->r3)); }
STDC(tolower) { state->r3 = std::tolower(static_cast<int>(state->r3)); }
STDC(toascii) { state->r3 &= 0x7F; }
#define CTYPE(name)                                                        \
  STDC(name) {                                                             \
    const int c = static_cast<int>(state->r3);                             \
    state->r3 = c >= 0 && c < 256 && std::name(c) ? 1 : 0;                 \
  }
CTYPE(isalnum) CTYPE(isalpha) CTYPE(iscntrl) CTYPE(isdigit) CTYPE(isgraph)
CTYPE(islower) CTYPE(isprint) CTYPE(ispunct) CTYPE(isspace) CTYPE(isupper)
CTYPE(isxdigit)
STDC(isascii) { state->r3 = state->r3 < 128; }

// Numbers.
STDC(abs) { const int32_t v = static_cast<int32_t>(state->r3); state->r3 = v < 0 ? -v : v; }
STDC(labs) { const int32_t v = static_cast<int32_t>(state->r3); state->r3 = v < 0 ? -v : v; }
STDC(rand) {
  g.random_seed = g.random_seed * 1103515245u + 12345u;
  state->r3 = (g.random_seed >> 16) & 0x7FFF;
}
STDC(srand) { g.random_seed = state->r3; }
STDC(atoi) { state->r3 = static_cast<uint32_t>(std::atoi(reinterpret_cast<char*>(mem(g, state->r3)))); }
STDC(atol) { state->r3 = static_cast<uint32_t>(static_cast<int32_t>(std::strtol(reinterpret_cast<char*>(mem(g, state->r3)), nullptr, 10))); }
STDC(atof) { state->fpr[1] = std::atof(reinterpret_cast<char*>(mem(g, state->r3))); }
void convert_integer(Globals& g, MachineState* state, bool is_signed) {
  char* end = nullptr;
  char* text = reinterpret_cast<char*>(mem(g, state->r3));
  const long long value = is_signed ? std::strtoll(text, &end, static_cast<int>(state->r5))
                                    : static_cast<long long>(std::strtoull(text, &end, static_cast<int>(state->r5)));
  if (state->r4) wr32(g, state->r4, state->r3 + static_cast<uint32_t>(end - text));
  if (is_signed) {
    const long long clamped = std::clamp<long long>(value, INT32_MIN, INT32_MAX);
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(clamped));
  } else {
    state->r3 = static_cast<uint32_t>(std::min<unsigned long long>(static_cast<unsigned long long>(value), UINT32_MAX));
  }
}
STDC(strtol) { convert_integer(g, state, true); }
STDC(strtoul) { convert_integer(g, state, false); }
STDC(strtod) {
  char* end = nullptr;
  char* text = reinterpret_cast<char*>(mem(g, state->r3));
  const double value = std::strtod(text, &end);
  if (state->r4) wr32(g, state->r4, state->r3 + static_cast<uint32_t>(end - text));
  state->fpr[1] = value;
}

// Formatting.
STDC(sprintf) {
  RegisterArguments args(g, state, 2);
  state->r3 = store_string(g, state->r3, format(g, state->r4, args));
}
STDC(vsprintf) {
  ListArguments args(g, state->r5);
  state->r3 = store_string(g, state->r3, format(g, state->r4, args));
}

// Memory management.
STDC(malloc) {
  state->r3 = state->r3 ? g.allocator.ToIntPtr(g.allocator.Allocate("StdCLib malloc", state->r3)) : 0;
}
STDC(calloc) {
  const uint64_t size = uint64_t(state->r3) * state->r4;
  if (!size || size > 0x7FFFFFFF) { state->r3 = 0; return; }
  uint8_t* block = g.allocator.Allocate("StdCLib calloc", static_cast<size_t>(size));
  std::memset(block, 0, static_cast<size_t>(size));
  state->r3 = g.allocator.ToIntPtr(block);
}
STDC(free) { if (state->r3) g.allocator.Deallocate(mem(g, state->r3)); }
STDC(realloc) {
  const uint32_t old = state->r3, size = state->r4;
  if (!old) { stdc_malloc(g, state); return; }
  if (!size) { g.allocator.Deallocate(mem(g, old)); state->r3 = 0; return; }
  uint8_t* block = g.allocator.Allocate("StdCLib realloc", size);
  const auto details = g.allocator.GetDetails(old);
  const size_t copy = std::min<size_t>(size, details ? details->Size() : size);
  std::memcpy(block, mem(g, old), copy);
  g.allocator.Deallocate(mem(g, old));
  state->r3 = g.allocator.ToIntPtr(block);
}

// Sorting and searching with guest comparison procedures.
STDC(qsort) {
  const uint32_t base = state->r3, count = state->r4, size = state->r5, compare = state->r6;
  if (count < 2 || !size) return;
  std::vector<uint8_t> swap(size);
  auto at = [&](uint32_t index) { return base + index * size; };
  auto less = [&](uint32_t a, uint32_t b) {
    return static_cast<int32_t>(call_guest(g, state, compare, {at(a), at(b)})) < 0;
  };
  auto exchange = [&](uint32_t a, uint32_t b) {
    std::memcpy(swap.data(), mem(g, at(a)), size);
    std::memcpy(mem(g, at(a)), mem(g, at(b)), size);
    std::memcpy(mem(g, at(b)), swap.data(), size);
  };
  auto sift = [&](uint32_t root, uint32_t end) {
    for (;;) {
      uint32_t child = root * 2 + 1;
      if (child >= end) return;
      if (child + 1 < end && less(child, child + 1)) ++child;
      if (!less(root, child)) return;
      exchange(root, child);
      root = child;
    }
  };
  for (uint32_t start = count / 2; start-- > 0;) sift(start, count);
  for (uint32_t end = count; end-- > 1;) {
    exchange(0, end);
    sift(0, end);
  }
}
STDC(bsearch) {
  const uint32_t key = state->r3, base = state->r4, count = state->r5, size = state->r6;
  const uint32_t compare = state->r7;
  uint32_t low = 0, high = count;
  while (low < high) {
    const uint32_t middle = low + (high - low) / 2;
    const int32_t order = static_cast<int32_t>(call_guest(g, state, compare, {key, base + middle * size}));
    if (order == 0) { state->r3 = base + middle * size; return; }
    if (order < 0) high = middle; else low = middle + 1;
  }
  state->r3 = 0;
}

// setjmp, longjmp and program exit.
void save_context(Globals& g, MachineState* state, uint32_t buffer) {
  uint32_t at = buffer;
  wr32(g, at, state->lr); at += 4;
  wr32(g, at, state->r1); at += 4;
  wr32(g, at, state->r2); at += 4;
  wr32(g, at, state->GetCR()); at += 4;
  for (int i = 13; i < 32; ++i, at += 4) wr32(g, at, state->gpr[i]);
}
void restore_context(Globals& g, MachineState* state, uint32_t buffer, uint32_t value) {
  uint32_t at = buffer;
  state->lr = rd32(g, at); at += 4;
  state->r1 = rd32(g, at); at += 4;
  state->r2 = rd32(g, at); at += 4;
  state->SetCR(rd32(g, at)); at += 4;
  for (int i = 13; i < 32; ++i, at += 4) state->gpr[i] = rd32(g, at);
  state->r3 = value ? value : 1;
}
STDC(__setjmp) {
  save_context(g, state, state->r3);
  state->r3 = 0;
}
STDC(longjmp) { restore_context(g, state, state->r3, state->r4); }
STDC(atexit) {
  g.at_exit.push_back(state->r3);
  state->r3 = 0;
}
// Metrowerks' start-up code saves its context in __target_for_exit; exit runs
// the atexit procedures and unwinds there so the program returns normally.
void leave(Globals& g, MachineState* state, uint32_t status) {
  wr32(g, g.data_address + DataLayout::kExitStatus, status);
  if (!g.exiting) {
    g.exiting = true;
    while (!g.at_exit.empty()) {
      const uint32_t vector = g.at_exit.back();
      g.at_exit.pop_back();
      call_guest(g, state, vector, {});
    }
  }
  const uint32_t target = g.data_address + DataLayout::kTargetForExit;
  if (rd32(g, target + 4) == 0) {
    std::fflush(nullptr);
    std::_Exit(static_cast<int>(status));
  }
  restore_context(g, state, target, 1);
}
STDC(exit) { leave(g, state, state->r3); }
STDC(_exit) { leave(g, state, state->r3); }
STDC(abort) { leave(g, state, 134); }
STDC(_BreakPoint) { std::fprintf(stderr, "cocaine: StdCLib _BreakPoint\n"); }

// Time.
STDC(time) {
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr)) + kMacEpochOffset;
  if (state->r3) wr32(g, state->r3, now);
  state->r3 = now;
}
STDC(clock) { state->r3 = static_cast<uint32_t>(std::clock() * 60 / CLOCKS_PER_SEC); }
STDC(getenv) { state->r3 = 0; }

// The Mac OS Toolbox is always present here; individual traps answer for
// themselves when called.
STDC(TrapAvailable) { state->r3 = 1; }

using Entry = void (*)(void*, MachineState*);
#define E(name) {#name, native_##name}
const std::unordered_map<std::string, Entry>& entries() {
  static const std::unordered_map<std::string, Entry> table = {
      E(memcpy), E(memmove), E(memset), E(memcmp), E(memchr), E(strlen), E(strcpy),
      E(strncpy), E(strcat), E(strncat), E(strcmp), E(strncmp), E(strchr), E(strrchr),
      E(strstr), E(strpbrk), E(strspn), E(strcspn), E(strtok), E(strerror), E(PLstrlen),
      E(PLstrcpy), E(PLstrcat), E(PLstrcmp), E(PLstrncmp), E(PLstrncpy), E(toupper),
      E(tolower), E(toascii), E(isalnum), E(isalpha), E(iscntrl), E(isdigit), E(isgraph),
      E(islower), E(isprint), E(ispunct), E(isspace), E(isupper), E(isxdigit), E(isascii),
      E(abs), E(labs), E(rand), E(srand), E(atoi), E(atol), E(atof), E(strtol), E(strtoul),
      E(strtod), E(sprintf), E(vsprintf), E(malloc), E(calloc), E(free), E(realloc),
      E(qsort), E(bsearch), E(longjmp), E(atexit), E(exit), E(abort), E(_BreakPoint),
      E(time), E(clock), E(getenv), E(TrapAvailable),
      {"__setjmp", native___setjmp}, {"_exit", native__exit},
  };
  return table;
}

const std::unordered_map<std::string, uint32_t>& data_entries() {
  static const std::unordered_map<std::string, uint32_t> table = {
      {"__C_phase", DataLayout::kCPhase},      {"_exit_status", DataLayout::kExitStatus},
      {"_IntEnv", DataLayout::kIntEnv},        {"errno", DataLayout::kErrno},
      {"__p_CType", DataLayout::kPCType},      {"__NubAt3", DataLayout::kNubAt3},
      {"__target_for_exit", DataLayout::kTargetForExit},
  };
  return table;
}

uint8_t ctype_class(int c) {
  uint8_t flags = 0;
  if (std::isupper(c)) flags |= 0x01;
  if (std::islower(c)) flags |= 0x02;
  if (std::isdigit(c)) flags |= 0x04;
  if (std::isspace(c)) flags |= 0x08;
  if (std::ispunct(c)) flags |= 0x10;
  if (std::iscntrl(c)) flags |= 0x20;
  if (c == ' ') flags |= 0x40;
  if (std::isxdigit(c)) flags |= 0x80;
  return flags;
}
}  // namespace

const char* classix_stdclib_code_symbols[] = {
    "memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "strcpy", "strncpy",
    "strcat", "strncat", "strcmp", "strncmp", "strchr", "strrchr", "strstr", "strpbrk",
    "strspn", "strcspn", "strtok", "strerror", "PLstrlen", "PLstrcpy", "PLstrcat",
    "PLstrcmp", "PLstrncmp", "PLstrncpy", "toupper", "tolower", "toascii", "isalnum",
    "isalpha", "iscntrl", "isdigit", "isgraph", "islower", "isprint", "ispunct", "isspace",
    "isupper", "isxdigit", "isascii", "abs", "labs", "rand", "srand", "atoi", "atol",
    "atof", "strtol", "strtoul", "strtod", "sprintf", "vsprintf", "malloc", "calloc",
    "free", "realloc", "qsort", "bsearch", "longjmp", "atexit", "exit", "abort",
    "_BreakPoint", "time", "clock", "getenv", "TrapAvailable", "__setjmp", "_exit", nullptr};
const char* classix_stdclib_data_symbols[] = {
    "__C_phase", "_exit_status", "_IntEnv", "errno", "__p_CType", "__NubAt3",
    "__target_for_exit", nullptr};

void* classix_stdclib_load(Common::Allocator* allocator, OSEnvironment::Managers*) {
  auto* g = allocator->Allocate<Globals>("StdCLib Globals", *allocator);
  g->data = allocator->Allocate("StdCLib data", DataLayout::kSize);
  std::memset(g->data, 0, DataLayout::kSize);
  g->data_address = allocator->ToIntPtr(g->data);
  for (int c = 0; c < 256; ++c) g->data[DataLayout::kCType + c] = c < 128 ? ctype_class(c) : 0;
  wr32(*g, g->data_address + DataLayout::kPCType, g->data_address + DataLayout::kCType);
  return g;
}

SymbolType classix_stdclib_lookup(void* globals, const char* name, void** symbol) {
  auto* g = static_cast<Globals*>(globals);
  *symbol = nullptr;
  const auto data = data_entries().find(name);
  if (data != data_entries().end()) {
    *symbol = g->data + data->second;
    return DataSymbol;
  }
  const auto code = entries().find(name);
  if (code == entries().end()) return SymbolNotFound;
  *symbol = reinterpret_cast<void*>(code->second);
  return CodeSymbol;
}

void classix_stdclib_unload(void* globals) {
  auto* g = static_cast<Globals*>(globals);
  Common::Allocator& allocator = g->allocator;
  allocator.Deallocate(g->data);
  allocator.Deallocate(g);  // runs ~Globals
}
