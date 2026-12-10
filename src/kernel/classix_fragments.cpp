#include "kernel/classix_fragments.h"

#include "InterfaceLib.h"
#include "CFM/FragmentManager.h"
#include "CFM/LibraryResolutionException.h"
#include "CFM/PEFSymbolResolver.h"
#include "CFM/SymbolResolutionException.h"
#include "Common/FileMapping.h"
#include "Interpreter.h"
#include "kernel/classix_pef_validate.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
CFM::FragmentManager* fragment_manager = nullptr;

struct Connection {
  uint32_t source, length, refs;
  std::string name;
  std::unique_ptr<CFM::PEFSymbolResolver> resolver;
  uint32_t main = 0, init = 0, term = 0;
  CFM::SymbolResolver* library = nullptr;  // owned by the fragment manager

  CFM::SymbolResolver* symbols() const {
    return library ? library : static_cast<CFM::SymbolResolver*>(resolver.get());
  }
};
using Connections = std::unordered_map<uint32_t, Connection>;
std::unordered_map<InterfaceLib::Globals*, Connections> connections;

bool valid(Common::Allocator& allocator, uint32_t address, size_t size) {
  if (!address || !allocator.IsGuestMemoryAccessible(address, size)) return false;
  const auto details = allocator.GetDetails(address);
  if (!details) return false;
  const size_t offset = allocator.GetAllocationOffset(address);
  return offset <= details->Size() && size <= details->Size() - offset;
}

void result(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
            int16_t code, const std::string& message) {
  if (state->r9) {
    if (!valid(globals->allocator, state->r9, 256))
      throw std::invalid_argument("GetMemFragment requires a writable error string");
    auto* out = globals->allocator.ToPointer<uint8_t>(state->r9);
    const size_t size = std::min<size_t>(message.size(), 255);
    out[0] = static_cast<uint8_t>(size);
    std::memcpy(out + 1, message.data(), size);
  }
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(code));
}

uint32_t run(InterfaceLib::Globals* globals, PPCVM::MachineState* caller,
             uint32_t vector, uint32_t argument) {
  auto& allocator = globals->allocator;
  if (!valid(allocator, vector, 8))
    throw std::runtime_error("invalid fragment transition vector");
  auto* transition = allocator.ToPointer<Common::UInt32>(vector);
  const uint32_t entry = transition[0].Get(), toc = transition[1].Get();
  if (!valid(allocator, entry, 4))
    throw std::runtime_error("invalid fragment entry point");
  PPCVM::MachineState callback = *caller;
  callback.r2 = toc;
  callback.r3 = argument;
  PPCVM::Execution::Interpreter interpreter(allocator, callback);
  callback.lr = allocator.ToIntPtr(interpreter.GetEndAddress());
  auto marker = globals->managers.ThreadManager().CreateExecutionMarker();
  interpreter.Execute(allocator.ToPointer<Common::UInt32>(entry));
  return callback.r3;
}

void dispose(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
             Connections& owned, Connections::iterator item) {
  if (item->second.term && !item->second.library) run(globals, state, item->second.term, 0);
  const uint32_t id = item->first;
  owned.erase(item);
  globals->allocator.Deallocate(globals->allocator.ToPointer<void>(id));
}
}  // namespace

extern "C" void classix_configure_fragments(CFM::FragmentManager* manager) {
  fragment_manager = manager;
}

void classix_release_fragments(InterfaceLib::Globals* globals) {
  auto found = connections.find(globals);
  if (found == connections.end()) return;
  for (const auto& [id, unused] : found->second)
    globals->allocator.Deallocate(globals->allocator.ToPointer<void>(id));
  connections.erase(found);
}

void classix_get_mem_fragment(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  const uint32_t source = state->r3, length = state->r4, nameAddress = state->r5;
  const uint32_t options = state->r6, connOut = state->r7, mainOut = state->r8;
  if (!fragment_manager) throw std::runtime_error("Classix fragment manager is not configured");
  if ((connOut && !valid(allocator, connOut, 4)) ||
      (mainOut && !valid(allocator, mainOut, 4)) ||
      (state->r9 && !valid(allocator, state->r9, 256)))
    throw std::invalid_argument("GetMemFragment received an invalid output pointer");
  if (connOut) allocator.ToPointer<Common::UInt32>(connOut)->Set(0);
  if (mainOut) allocator.ToPointer<Common::UInt32>(mainOut)->Set(0);
  if (options != 1 && options != 2 && options != 5) {
    result(globals, state, -50, "unsupported fragment load options");
    return;
  }
  if (!valid(allocator, source, length)) {
    result(globals, state, -50, "invalid fragment memory range");
    return;
  }
  std::string name;
  if (nameAddress) {
    if (!valid(allocator, nameAddress, 1))
      throw std::invalid_argument("GetMemFragment received an invalid name");
    const auto* p = allocator.ToPointer<const uint8_t>(nameAddress);
    if (p[0] > 63 || !valid(allocator, nameAddress, size_t(p[0]) + 1))
      throw std::invalid_argument("GetMemFragment received an invalid Pascal name");
    name.assign(reinterpret_cast<const char*>(p + 1), p[0]);
  }
  auto& owned = connections[globals];
  if (options != 5) {
    for (auto& [id, connection] : owned) {
      if (connection.source != source || connection.length != length || connection.name != name)
        continue;
      if (options == 1) ++connection.refs;
      if (connOut) allocator.ToPointer<Common::UInt32>(connOut)->Set(id);
      if (mainOut) allocator.ToPointer<Common::UInt32>(mainOut)->Set(connection.main);
      result(globals, state, 0, "");
      return;
    }
    if (options == 2) {
      result(globals, state, -2804, "fragment is not loaded");
      return;
    }
  }
  const auto* bytes = allocator.ToPointer<const uint8_t>(source);
  std::string error;
  std::vector<std::string> libraries;
  if (!classix_validate_memory_pef(bytes, length, libraries, error)) {
    result(globals, state, -2820, error);
    return;
  }
  for (const auto& library : libraries) {
    if (!fragment_manager->GetSymbolResolver(library)) {
      result(globals, state, -2804, "fragment imports a library that is not already loaded: " + library);
      return;
    }
  }
  Common::FileMapping mapping(bytes, length);
  std::unique_ptr<CFM::PEFSymbolResolver> resolver;
  try {
    resolver = std::make_unique<CFM::PEFSymbolResolver>(
        allocator, *fragment_manager, std::move(mapping));
  } catch (const CFM::LibraryResolutionException& exception) {
    result(globals, state, -2804, exception.what());
    return;
  } catch (const CFM::SymbolResolutionException& exception) {
    result(globals, state, -2807, exception.what());
    return;
  } catch (const std::bad_alloc&) {
    result(globals, state, -2810, "cannot allocate fragment sections");
    return;
  }
  Connection connection{source, length, 1, name, std::move(resolver)};
  for (const auto& entry : connection.resolver->GetEntryPoints()) {
    if (entry.Name == CFM::SymbolResolver::MainSymbolName) connection.main = entry.Address;
    else if (entry.Name == CFM::SymbolResolver::InitSymbolName) connection.init = entry.Address;
    else if (entry.Name == CFM::SymbolResolver::TermSymbolName) connection.term = entry.Address;
  }
  auto* idBytes = allocator.Allocate("CFM connection", 4);
  const uint32_t id = allocator.ToIntPtr(idBytes);
  std::memset(idBytes, 0, 4);
  const auto inserted = owned.emplace(id, std::move(connection));
  if (!inserted.second) {
    allocator.Deallocate(static_cast<void*>(idBytes));
    throw std::logic_error("duplicate CFM connection");
  }
  struct Guard {
    Common::Allocator& allocator;
    Connections& owned;
    uint32_t id;
    bool committed = false;
    ~Guard() {
      if (committed) return;
      if (owned.erase(id)) allocator.Deallocate(allocator.ToPointer<void>(id));
    }
  } guard{allocator, owned, id};
  if (inserted.first->second.init) {
    auto init = allocator.AllocateAuto("CFM init block", 36 + 64);
    auto* block = init.ToPointer<uint8_t>();
    std::memset(block, 0, 36 + 64);
    auto* words = reinterpret_cast<Common::UInt32*>(block);
    words[2].Set(id);
    words[4].Set(source);
    words[5].Set(length);
    words[7].Set(init.GetVirtualAddress() + 36);
    block[36] = static_cast<uint8_t>(name.size());
    std::memcpy(block + 37, name.data(), name.size());
    const int16_t initResult = static_cast<int16_t>(
        run(globals, state, inserted.first->second.init, init.GetVirtualAddress()));
    if (initResult) {
      result(globals, state, initResult, "fragment initialization failed");
      return;
    }
  }
  const auto initialized = owned.find(id);
  if (initialized == owned.end())
    throw std::runtime_error("fragment connection was closed during initialization");
  if (connOut) allocator.ToPointer<Common::UInt32>(connOut)->Set(id);
  if (mainOut) allocator.ToPointer<Common::UInt32>(mainOut)->Set(initialized->second.main);
  result(globals, state, 0, "");
  guard.committed = true;
}

void classix_close_connection(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  if (!valid(allocator, state->r3, 4))
    throw std::invalid_argument("CloseConnection requires a writable connection pointer");
  auto* address = allocator.ToPointer<Common::UInt32>(state->r3);
  const uint32_t id = address->Get();
  auto group = connections.find(globals);
  if (group == connections.end()) {
    state->r3 = static_cast<uint32_t>(-2801);
    return;
  }
  auto item = group->second.find(id);
  if (item == group->second.end()) {
    state->r3 = static_cast<uint32_t>(-2801);
    return;
  }
  if (item->second.refs == 1) dispose(globals, state, group->second, item);
  else --item->second.refs;
  address->Set(0);
  state->r3 = 0;
}

namespace {
constexpr int16_t kConnectionIDErr = -2801;
constexpr int16_t kLibraryNotFound = -2804;
constexpr int16_t kSymbolNotFound = -2805;
constexpr int16_t kParamErr = -50;

std::string pascal(Common::Allocator& allocator, uint32_t address) {
  if (!valid(allocator, address, 1)) return {};
  const auto* p = allocator.ToPointer<const uint8_t>(address);
  if (!valid(allocator, address, size_t(p[0]) + 1)) return {};
  return std::string(reinterpret_cast<const char*>(p + 1), p[0]);
}

void write_pascal(Common::Allocator& allocator, uint32_t address, const std::string& text) {
  if (!valid(allocator, address, 1)) return;
  const size_t size = std::min<size_t>(text.size(), 255);
  if (!valid(allocator, address, size + 1)) return;
  auto* out = allocator.ToPointer<uint8_t>(address);
  out[0] = static_cast<uint8_t>(size);
  std::memcpy(out + 1, text.data(), size);
}

void store(Common::Allocator& allocator, uint32_t address, uint32_t value) {
  if (valid(allocator, address, 4)) allocator.ToPointer<Common::UInt32>(address)->Set(value);
}

void answer(PPCVM::MachineState* state, int16_t code) {
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(code));
}

Connection* connection(InterfaceLib::Globals* globals, uint32_t id) {
  auto group = connections.find(globals);
  if (group == connections.end()) return nullptr;
  auto item = group->second.find(id);
  return item == group->second.end() ? nullptr : &item->second;
}

std::vector<std::pair<std::string, bool>> symbol_list(const Connection& c) {
  std::vector<std::pair<std::string, bool>> list;
  for (auto& name : c.symbols()->CodeSymbolList()) list.emplace_back(name, false);
  for (auto& name : c.symbols()->DataSymbolList()) list.emplace_back(name, true);
  return list;
}

bool is_data(const Connection& c, const std::string& name) {
  const auto data = c.symbols()->DataSymbolList();
  return std::find(data.begin(), data.end(), name) != data.end();
}
}  // namespace

// GetSharedLibrary(libName, archType, options, &connID, &mainAddr, errMessage)
void classix_get_shared_library(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  const std::string name = pascal(allocator, state->r3);
  const uint32_t options = state->r5, connOut = state->r6, mainOut = state->r7, error = state->r8;
  store(allocator, connOut, 0);
  store(allocator, mainOut, 0);
  if (name.empty() || !fragment_manager) {
    write_pascal(allocator, error, name);
    answer(state, kParamErr);
    return;
  }
  CFM::SymbolResolver* library = fragment_manager->GetSymbolResolver(name);
  if (!library && options != 2) {
    try {
      if (fragment_manager->LoadContainer(name)) library = fragment_manager->GetSymbolResolver(name);
    } catch (const std::exception&) {
      library = nullptr;
    }
  }
  if (!library) {
    write_pascal(allocator, error, name);
    answer(state, kLibraryNotFound);
    return;
  }
  auto& owned = connections[globals];
  uint32_t id = 0;
  for (auto& [existing, c] : owned)
    if (c.library == library) {
      id = existing;
      if (options != 2) ++c.refs;
      break;
    }
  if (!id) {
    auto* idBytes = allocator.Allocate("CFM library connection", 4);
    std::memset(idBytes, 0, 4);
    id = allocator.ToIntPtr(idBytes);
    Connection c{0, 0, 1, name, nullptr};
    c.library = library;
    for (const auto& entry : library->GetEntryPoints())
      if (entry.Name == CFM::SymbolResolver::MainSymbolName) c.main = entry.Address;
    owned.emplace(id, std::move(c));
  }
  store(allocator, connOut, id);
  store(allocator, mainOut, owned.at(id).main);
  write_pascal(allocator, error, "");
  answer(state, 0);
}

// FindSymbol(connID, symName, &symAddr, &symClass)
void classix_find_symbol(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  Connection* c = connection(globals, state->r3);
  store(allocator, state->r5, 0);
  if (!c) return answer(state, kConnectionIDErr);
  const std::string name = pascal(allocator, state->r4);
  CFM::ResolvedSymbol symbol = CFM::ResolvedSymbol::Invalid;
  try {
    symbol = c->symbols()->ResolveSymbol(name);
  } catch (const std::exception&) {
    symbol = CFM::ResolvedSymbol::Invalid;
  }
  if (symbol.Universe == CFM::SymbolUniverse::LostInTimeAndSpace) return answer(state, kSymbolNotFound);
  store(allocator, state->r5, symbol.Address);
  if (valid(allocator, state->r6, 1))
    *allocator.ToPointer<uint8_t>(state->r6) = is_data(*c, name) ? 1 : 2;
  answer(state, 0);
}

// CountSymbols(connID, &symCount)
void classix_count_symbols(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  Connection* c = connection(globals, state->r3);
  if (!c) return answer(state, kConnectionIDErr);
  store(globals->allocator, state->r4, static_cast<uint32_t>(symbol_list(*c).size()));
  answer(state, 0);
}

// GetIndSymbol(connID, symIndex, symName, &symAddr, &symClass); the index is zero-based.
void classix_get_ind_symbol(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  Connection* c = connection(globals, state->r3);
  if (!c) return answer(state, kConnectionIDErr);
  const auto list = symbol_list(*c);
  const int32_t index = static_cast<int32_t>(state->r4);
  if (index < 0 || static_cast<size_t>(index) >= list.size()) return answer(state, kSymbolNotFound);
  const auto& [name, data] = list[static_cast<size_t>(index)];
  uint32_t address = 0;
  try {
    address = c->symbols()->ResolveSymbol(name).Address;
  } catch (const std::exception&) {
  }
  write_pascal(allocator, state->r5, name);
  store(allocator, state->r6, address);
  if (valid(allocator, state->r7, 1)) *allocator.ToPointer<uint8_t>(state->r7) = data ? 1 : 2;
  answer(state, 0);
}
