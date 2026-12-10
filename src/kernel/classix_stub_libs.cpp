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

void put32(void* globals, uint32_t address, uint32_t value) {
  if (!address) return;
  auto& g = *static_cast<StubGlobals*>(globals);
  uint8_t* p = g.allocator.ToPointer<uint8_t>(address);
  p[0] = value >> 24;
  p[1] = value >> 16;
  p[2] = value >> 8;
  p[3] = value;
}

constexpr uint32_t kNoMovieFound = static_cast<uint32_t>(-2009);
constexpr uint32_t kBadComponentInstance = 0x80008001u;
constexpr uint32_t kParamErr = static_cast<uint32_t>(-50);

int32_t quicktime_error = 0;

// ---- QuickTimeLib: QuickTime starts, but there is no movie to open ------------------------
void qt_zero(void*, MachineState* s) { s->r3 = 0; }
void qt_true(void*, MachineState* s) { s->r3 = 1; }
void qt_enter(void*, MachineState* s) { quicktime_error = 0; s->r3 = 0; }
void qt_errno(void*, MachineState* s) { s->r3 = static_cast<uint32_t>(quicktime_error); }
void qt_open_file(void* g, MachineState* s) {  // OpenMovieFile(spec, short* refNum, perm)
  if (s->r4) {  // the 16-bit refNum reads as zero
    auto& globals = *static_cast<StubGlobals*>(g);
    std::memset(globals.allocator.ToPointer<uint8_t>(s->r4), 0, 2);
  }
  quicktime_error = static_cast<int32_t>(kNoMovieFound);
  s->r3 = kNoMovieFound;
}
void qt_new_from_file(void* g, MachineState* s) {  // NewMovieFromFile(Movie*, ...)
  put32(g, s->r3, 0);
  quicktime_error = static_cast<int32_t>(kNoMovieFound);
  s->r3 = kNoMovieFound;
}
void qt_component_error(void*, MachineState* s) { s->r3 = kBadComponentInstance; }
void qt_preferred_rate(void*, MachineState* s) { s->r3 = 0x00010000; }
void qt_zero_rect(void* g, MachineState* s) {  // GetMovieBox(Movie, Rect*)
  if (s->r4) {
    auto& globals = *static_cast<StubGlobals*>(g);
    std::memset(globals.allocator.ToPointer<uint8_t>(s->r4), 0, 8);
  }
}

// ---- DisplayLib: the Display Manager reports no display modes -----------------------------
void dm_new_list(void* g, MachineState* s) {
  // DMNewDisplayModeList(id, flags, reserved, unsigned long* count, DMListIndexType* list)
  put32(g, s->r6, 0);
  put32(g, s->r7, 0);
  s->r3 = 0;
}
void dm_param_err(void*, MachineState* s) { s->r3 = kParamErr; }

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
    result.emplace("QuickTimeLib",
                   make("QuickTimeLib",
                        {{"EnterMovies", qt_enter},
                         {"ExitMovies", qt_zero},
                         {"GetMoviesError", qt_errno},
                         {"OpenMovieFile", qt_open_file},
                         {"CloseMovieFile", qt_zero},
                         {"NewMovieFromFile", qt_new_from_file},
                         {"DisposeMovie", qt_zero},
                         {"SetMovieGWorld", qt_zero},
                         {"GoToBeginningOfMovie", qt_zero},
                         {"IsMovieDone", qt_true},
                         {"PrerollMovie", qt_zero},
                         {"GetMovieBox", qt_zero_rect},
                         {"GetMoviePreferredRate", qt_preferred_rate},
                         {"AlignScreenRect", qt_zero},
                         {"NewMovieController", qt_zero},
                         {"DisposeMovieController", qt_zero},
                         {"MCMovieChanged", qt_zero},
                         {"MCDoAction", qt_component_error}}));
    result.emplace("DisplayLib",
                   make("DisplayLib",
                        {{"DMNewDisplayModeList", dm_new_list},
                         {"DMDisposeList", qt_zero},
                         {"DMGetIndexedDisplayModeFromList", dm_param_err},
                         {"DMGetDisplayMode", dm_param_err}}));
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
