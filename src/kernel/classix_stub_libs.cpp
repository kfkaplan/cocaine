#include "kernel/classix_stub_libs.h"

#include <cstring>
#include <unordered_map>
#include <vector>

#include "MachineState.h"

using PPCVM::MachineState;
using Entry = void (*)(void*, MachineState*);

struct ClassixStubLibrary {
  std::string name;
  std::unordered_map<std::string, Entry> functions;
  std::vector<const char*> symbols;  // null-terminated
};

namespace {
struct StubGlobals {
  Common::Allocator& allocator;
  const ClassixStubLibrary* library;
};

void qt_zero(void*, MachineState* s) { s->r3 = 0; }

// ---- InternetConfigLib ------------------------------------------------------------------
void ic_pref_not_found(void*, MachineState* s) { s->r3 = static_cast<uint32_t>(-666); }

ClassixStubLibrary make(const char* name, std::unordered_map<std::string, Entry> functions) {
  ClassixStubLibrary library{name, std::move(functions), {}};
  for (const auto& [symbol, entry] : library.functions) library.symbols.push_back(symbol.c_str());
  library.symbols.push_back(nullptr);
  return library;
}

const std::unordered_map<std::string, ClassixStubLibrary>& libraries() {
  static const std::unordered_map<std::string, ClassixStubLibrary> table = [] {
    std::unordered_map<std::string, ClassixStubLibrary> result;
    // Internet Config with no configuration file: it starts, every preference
    // is missing (icPrefNotFoundErr) and nothing can be launched or parsed.
    result.emplace("InternetConfigLib",
                   make("InternetConfigLib",
                        {{"ICStart", qt_zero},
                         {"ICStop", qt_zero},
                         {"ICGetComponentInstance", qt_zero},
                         {"ICFindConfigFile", ic_pref_not_found},
                         {"ICGetPref", ic_pref_not_found},
                         {"ICLaunchURL", ic_pref_not_found},
                         {"ICParseURL", ic_pref_not_found}}));
    return result;
  }();
  return table;
}
}  // namespace

const ClassixStubLibrary* classix_stub_library(const std::string& name) {
  // Some fragments carry a creator prefix ("ICAp;InternetConfigLib").
  const size_t prefix = name.find(';');
  const auto found = libraries().find(prefix == std::string::npos ? name : name.substr(prefix + 1));
  return found == libraries().end() ? nullptr : &found->second;
}

void* classix_stub_library_load(const ClassixStubLibrary* library, Common::Allocator* allocator) {
  return allocator->Allocate<StubGlobals>("Classix stub library globals", StubGlobals{*allocator, library});
}

SymbolType classix_stub_library_lookup(void* globals, const char* name, void** symbol) {
  const auto* library = static_cast<StubGlobals*>(globals)->library;
  const auto found = library->functions.find(name);
  if (found == library->functions.end()) {
    *symbol = nullptr;
    return SymbolNotFound;
  }
  *symbol = reinterpret_cast<void*>(found->second);
  return CodeSymbol;
}

void classix_stub_library_unload(void* globals) {
  auto* g = static_cast<StubGlobals*>(globals);
  g->allocator.Deallocate(g);
}

const char** classix_stub_library_symbols(const ClassixStubLibrary* library) {
  return const_cast<const char**>(library->symbols.data());
}
