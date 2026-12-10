#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"
#include "CFM/FragmentManager.h"
#include "Interpreter.h"

#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <vector>

namespace {
void put16(std::vector<uint8_t>& data, size_t offset, uint16_t value) {
  data[offset] = value >> 8;
  data[offset + 1] = value;
}
void put32(std::vector<uint8_t>& data, size_t offset, uint32_t value) {
  put16(data, offset, value >> 16);
  put16(data, offset + 2, value);
}

std::vector<uint8_t> fragment() {
  constexpr size_t code = 124, data = code + 44, loader = data + 24;
  std::vector<uint8_t> bytes(loader + 74);
  std::memcpy(bytes.data(), "Joy!peffpwpc", 12);
  put32(bytes, 12, 1);
  put16(bytes, 32, 3);
  put16(bytes, 34, 2);
  auto section = [&](size_t index, uint32_t size, uint32_t offset, uint8_t kind) {
    const size_t h = 40 + index * 28;
    put32(bytes, h, UINT32_MAX);
    put32(bytes, h + 8, size);
    put32(bytes, h + 12, size);
    put32(bytes, h + 16, size);
    put32(bytes, h + 20, offset);
    bytes[h + 24] = kind;
    bytes[h + 25] = 1;
    bytes[h + 26] = 2;
  };
  section(0, 44, code, 0);
  section(1, 24, data, 1);
  section(2, 74, loader, 4);
  const uint32_t instructions[] = {
      0x3860002a, 0x4e800020,
      0x80a30014, 0x38800500, 0x90a40000, 0x38600000, 0x4e800020,
      0x38800504, 0x38a00001, 0x90a40000, 0x4e800020};
  for (size_t i = 0; i < 11; ++i) put32(bytes, code + i * 4, instructions[i]);
  put32(bytes, data + 8, 8);
  put32(bytes, data + 16, 28);
  put32(bytes, loader, 1);
  put32(bytes, loader + 8, 1);
  put32(bytes, loader + 12, 8);
  put32(bytes, loader + 16, 1);
  put32(bytes, loader + 20, 16);
  put32(bytes, loader + 32, 1);
  put32(bytes, loader + 36, 68);
  put32(bytes, loader + 40, 70);
  put32(bytes, loader + 44, 70);
  put16(bytes, loader + 56, 1);
  put32(bytes, loader + 60, 1);
  put16(bytes, loader + 68, 0x4602);
  return bytes;
}

std::vector<uint8_t> importingFragment() {
  auto bytes = fragment();
  constexpr size_t loader = 192;
  bytes.insert(bytes.begin() + loader + 56, 28, 0);
  bytes.resize(loader + 114);
  put32(bytes, 40 + 2 * 28 + 8, 114);
  put32(bytes, 40 + 2 * 28 + 12, 114);
  put32(bytes, 40 + 2 * 28 + 16, 114);
  put32(bytes, loader + 8, UINT32_MAX);
  put32(bytes, loader + 16, UINT32_MAX);
  put32(bytes, loader + 24, 1);
  put32(bytes, loader + 28, 1);
  put32(bytes, loader + 36, 96);
  put32(bytes, loader + 40, 98);
  put32(bytes, loader + 44, 110);
  put32(bytes, loader + 56, 0);
  put32(bytes, loader + 68, 1);
  put32(bytes, loader + 72, 0);
  put32(bytes, loader + 80, 8);
  put16(bytes, loader + 96, 0x6000);
  std::memcpy(bytes.data() + loader + 98, "TestLib\0foo\0", 12);
  return bytes;
}

class TestSymbols : public CFM::SymbolResolver {
 public:
  const std::string* FilePath() const override { return nullptr; }
  std::vector<std::string> CodeSymbolList() const override { return {}; }
  std::vector<std::string> DataSymbolList() const override { return {"foo"}; }
  CFM::ResolvedSymbol ResolveSymbol(const std::string& name) override {
    return name == "foo" ? CFM::ResolvedSymbol::PowerPCSymbol(name, 0x1234)
                         : CFM::ResolvedSymbol::Invalid;
  }
  std::vector<CFM::ResolvedSymbol> GetEntryPoints() override { return {}; }
};

class TestLibrary : public CFM::LibraryResolver {
 public:
  TestSymbols symbols;
  CFM::SymbolResolver* ResolveLibrary(const std::string& name) override {
    return name == "TestLib" ? &symbols : nullptr;
  }
};

bool check(bool condition, const char* message) {
  if (!condition) std::fprintf(stderr, "FAIL: %s\n", message);
  return condition;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    std::fprintf(stderr, "cannot load InterfaceLib: %s\n", dlerror());
    return 1;
  }
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Unload = void (*)(InterfaceLib::Globals*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto configure = reinterpret_cast<void (*)(CFM::FragmentManager*)>(
      dlsym(library, "classix_configure_fragments"));
  auto get = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetMemFragment"));
  auto close = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CloseConnection"));
  if (!load || !unload || !configure || !get || !close) return 2;
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) return 3;
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  CFM::FragmentManager fragments;
  configure(&fragments);
  auto* globals = load(&allocator, &managers);
  auto& alloc = static_cast<Common::Allocator&>(allocator);
  auto image = fragment();
  auto* source = alloc.Allocate("memory fragment fixture", image.size());
  std::memcpy(source, image.data(), image.size());
  auto* outputs = alloc.Allocate("fragment outputs", 264);
  std::memset(outputs, 0, 264);
  const uint32_t sourceAddress = allocator.ToIntPtr(source);
  const uint32_t outputAddress = allocator.ToIntPtr(outputs);
  PPCVM::MachineState state{};
  auto getFragment = [&](uint32_t length, uint32_t options) {
    state.r3 = sourceAddress;
    state.r4 = length;
    state.r5 = 0;
    state.r6 = options;
    state.r7 = outputAddress;
    state.r8 = outputAddress + 4;
    state.r9 = outputAddress + 8;
    get(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  bool ok = check(getFragment(image.size() - 1, 5) != 0, "reject truncated fragment");
  ok &= check(getFragment(image.size(), 5) == 0, "load private memory fragment");
  const uint32_t id = allocator.ToPointer<Common::UInt32>(outputAddress)->Get();
  const uint32_t main = allocator.ToPointer<Common::UInt32>(outputAddress + 4)->Get();
  ok &= check(id && main && memory.r32(0x500) == image.size(),
              "return connection and main vector and run initializer");
  std::memset(source, 0, image.size());
  auto* vector = allocator.ToPointer<Common::UInt32>(main);
  PPCVM::MachineState callback{};
  PPCVM::Execution::Interpreter interpreter(allocator, callback);
  callback.r2 = vector[1].Get();
  callback.lr = allocator.ToIntPtr(interpreter.GetEndAddress());
  interpreter.Execute(allocator.ToPointer<Common::UInt32>(vector[0].Get()));
  ok &= check(callback.r3 == 42, "execute relocated code after source changes");
  ok &= check(getFragment(image.size(), 1) == 0 &&
                  allocator.ToPointer<Common::UInt32>(outputAddress)->Get() == id,
              "reference existing fragment");
  state.r3 = outputAddress;
  close(globals, &state);
  ok &= check(state.r3 == 0 && memory.r32(0x504) == 0 && allocator.GetDetails(id),
              "first close retains referenced fragment");
  allocator.ToPointer<Common::UInt32>(outputAddress)->Set(id);
  state.r3 = outputAddress;
  close(globals, &state);
  ok &= check(state.r3 == 0 && memory.r32(0x504) == 1 && !allocator.GetDetails(id),
              "last close runs terminator and releases connection");
  allocator.ToPointer<Common::UInt32>(outputAddress)->Set(id);
  state.r3 = outputAddress;
  close(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == -2801, "reject stale connection");
  ok &= check(getFragment(image.size(), 2) == -2804, "find missing fragment");
  auto imports = importingFragment();
  auto* importSource = alloc.Allocate("importing fragment fixture", imports.size());
  std::memcpy(importSource, imports.data(), imports.size());
  state.r3 = allocator.ToIntPtr(importSource);
  state.r4 = imports.size();
  state.r5 = 0;
  state.r6 = 5;
  state.r7 = outputAddress;
  state.r8 = outputAddress + 4;
  state.r9 = outputAddress + 8;
  get(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == -2804,
              "report an unavailable imported library");
  TestLibrary testLibrary;
  fragments.LibraryResolvers.push_back(&testLibrary);
  ok &= check(fragments.LoadContainer("TestLib"), "load test library");
  state.r3 = allocator.ToIntPtr(importSource);
  state.r4 = imports.size();
  state.r5 = 0;
  state.r6 = 5;
  state.r7 = outputAddress;
  state.r8 = outputAddress + 4;
  state.r9 = outputAddress + 8;
  get(globals, &state);
  const uint32_t importedMain = allocator.ToPointer<Common::UInt32>(outputAddress + 4)->Get();
  ok &= check(state.r3 == 0 && importedMain &&
                  allocator.ToPointer<Common::UInt32>(importedMain)->Get() == 0x1234,
              "resolve and relocate an imported symbol");
  state.r3 = outputAddress;
  close(globals, &state);
  ok &= check(state.r3 == 0, "close importing fragment");
  alloc.Deallocate(static_cast<void*>(importSource));
  alloc.Deallocate(static_cast<void*>(source));
  alloc.Deallocate(static_cast<void*>(outputs));
  unload(globals);
  configure(nullptr);
  dlclose(library);
  return ok ? 0 : 4;
}
