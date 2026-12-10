#include "kernel/classix_toolbox_internal.h"

#include "NativeCall.h"
#include "PEF/Structures.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <iterator>
#include <mutex>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace {
constexpr uint32_t kUnimplementedError = static_cast<uint32_t>(-4);

std::unordered_map<std::string, ClassixToolboxHandler>& registry() {
  static std::unordered_map<std::string, ClassixToolboxHandler> handlers;
  return handlers;
}

const char* bare_name(const char* function) {
  constexpr char kPrefix[] = "InterfaceLib_";
  return std::strncmp(function, kPrefix, sizeof(kPrefix) - 1) == 0
             ? function + sizeof(kPrefix) - 1
             : function;
}

const char* const kValueReturning[] = {
#include "kernel/classix_toolbox_values.inc"
};

struct NativeVector {
  PPCVM::Execution::NativeCall call;
  PEF::TransitionVector vector;
  explicit NativeVector(PPCVM::Execution::NativeCallback& callback) : call(callback) {}
};
}  // namespace

bool classix_toolbox_register(const char* name, ClassixToolboxHandler handler) {
  registry()[name] = handler;
  return true;
}

ClassixToolboxHandler classix_toolbox_handler(const char* function) {
  const auto found = registry().find(bare_name(function));
  return found == registry().end() ? nullptr : found->second;
}

bool classix_toolbox_returns_value(const char* name) {
  return std::binary_search(std::begin(kValueReturning), std::end(kValueReturning), name,
                            [](const char* a, const char* b) { return std::strcmp(a, b) < 0; });
}

void classix_toolbox_unavailable(InterfaceLib::Globals*, PPCVM::MachineState* state,
                                 const char* function) {
  const char* name = bare_name(function);
  const bool value = classix_toolbox_returns_value(name);
  static std::mutex mutex;
  static std::set<std::string> reported;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (reported.insert(name).second)
      std::fprintf(stderr, "cocaine: Classix %s is not available on this Mac; answering %s\n",
                   name, value ? "0" : "unimpErr");
  }
  state->r3 = value ? 0 : kUnimplementedError;
}

uint32_t classix_toolbox_call_guest(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                                    uint32_t procedure, uint32_t proc_info,
                                    std::initializer_list<uint32_t> arguments) {
  if (arguments.size() > 6)
    throw std::invalid_argument("classix_toolbox_call_guest takes at most six arguments");
  PPCVM::MachineState call = *state;
  call.r3 = procedure;
  call.r4 = proc_info;
  uint32_t* registers[] = {&call.r5, &call.r6, &call.r7, &call.r8, &call.r9, &call.r10};
  size_t index = 0;
  for (uint32_t argument : arguments) *registers[index++] = argument;
  InterfaceLib_CallUniversalProc(globals, &call);
  return call.r3;
}

uint32_t classix_toolbox_vector(InterfaceLib::Globals* globals, const char* name) {
  static std::unordered_map<std::string, uint32_t> vectors;
  const auto existing = vectors.find(name);
  if (existing != vectors.end()) return existing->second;
  const std::string symbol = std::string("InterfaceLib_") + name;
  void* function = dlsym(RTLD_SELF, symbol.c_str());
  if (!function) throw std::invalid_argument("no InterfaceLib function " + symbol);
  auto& callback = *reinterpret_cast<PPCVM::Execution::NativeCallback*>(function);
  auto* thunk = globals->allocator.Allocate<NativeVector>(
      "Transition Vector [Classix " + std::string(name) + "]", callback);
  thunk->vector.EntryPoint = globals->allocator.ToIntPtr(&thunk->call);
  thunk->vector.TableOfContents = globals->allocator.ToIntPtr(globals);
  const uint32_t address = globals->allocator.ToIntPtr(&thunk->vector);
  vectors.emplace(name, address);
  return address;
}

std::string classix_pascal_string(InterfaceLib::Globals* globals, uint32_t address) {
  if (!address) return {};
  const auto* bytes = globals->allocator.ToPointer<uint8_t>(address);
  return std::string(reinterpret_cast<const char*>(bytes + 1), bytes[0]);
}

void classix_write_pascal_string(InterfaceLib::Globals* globals, uint32_t address,
                                 const std::string& text, size_t capacity) {
  if (!address) return;
  const size_t length = std::min({text.size(), capacity, size_t{255}});
  auto* bytes = globals->allocator.ToPointer<uint8_t>(address);
  bytes[0] = static_cast<uint8_t>(length);
  std::memcpy(bytes + 1, text.data(), length);
}

std::string classix_c_string(InterfaceLib::Globals* globals, uint32_t address) {
  if (!address) return {};
  return std::string(globals->allocator.ToPointer<const char>(address));
}

namespace classix_tb {
std::string pstring(Globals* g, uint32_t address) { return classix_pascal_string(g, address); }
void write_pascal(Globals* g, uint32_t address, const std::string& text, size_t capacity) {
  classix_write_pascal_string(g, address, text, capacity);
}
std::string c_string(Globals* g, uint32_t address) { return classix_c_string(g, address); }
InterfaceLib::UGrafPort& current_port(Globals* g) { return g->grafPorts.GetCurrentPort(); }
uint32_t current_port_address(Globals* g) { return g->allocator.ToIntPtr(&g->grafPorts.GetCurrentPort()); }
}  // namespace classix_tb
