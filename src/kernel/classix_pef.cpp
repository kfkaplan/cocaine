#include "kernel/classix_pef.h"

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <execinfo.h>
#include <map>
#include <memory>
#include <vector>
#include <mach-o/dyld.h>
#include <signal.h>
#include <unistd.h>

#include "CFM/FragmentManager.h"
#include "CFM/LibraryResolver.h"
#include "CFM/PEFSymbolResolver.h"
#include "Classix/VirtualMachine.h"
#include "Common/AccessViolationException.h"
#include "Common/FileMapping.h"
#include "Libraries/NativeLibrary.h"
#include "Libraries/NativeSymbolResolver.h"
#include "MathLib.h"
#include "OSEnvironment/Managers.h"
#include "OSEnvironment/ThreadManager.h"
#include "InterpreterException.h"
#include "kernel/classix_allocator.h"
#include "kernel/classix_stdclib.h"
#include "kernel/classix_stub_libs.h"
#include "kernel/classix_threads.h"
#include "mem/guest_memory.h"

#include <CoreFoundation/CoreFoundation.h>
#include <sstream>
#include <stdexcept>

namespace {
ClassixGuestAllocator* active_classix_allocator = nullptr;
GuestMemory* active_classix_memory = nullptr;

void on_classix_host_fault(int signal, siginfo_t* info, void*) {
  std::fprintf(stderr, "cocaine: Classix host fault signal=%d address=%p\n", signal,
               info ? info->si_addr : nullptr);
  if (active_classix_allocator && active_classix_memory && info) {
    const uintptr_t host_address = reinterpret_cast<uintptr_t>(info->si_addr);
    const uintptr_t memory_base =
        reinterpret_cast<uintptr_t>(active_classix_memory->base());
    uint32_t guest_address = 0;
    bool has_guest_address = false;
    if (host_address >= memory_base &&
        host_address - memory_base < GuestMemory::kSpan) {
      guest_address = static_cast<uint32_t>(host_address - memory_base);
      has_guest_address = true;
    } else if (host_address <= UINT32_MAX) {
      guest_address = static_cast<uint32_t>(host_address);
      has_guest_address = true;
      std::fprintf(stderr,
                   "cocaine: Classix fault is outside guest backing; checking low "
                   "32-bit address 0x%08x\n",
                   guest_address);
    } else {
      std::fprintf(stderr, "cocaine: Classix host address is outside guest memory\n");
    }
    if (has_guest_address) {
      try {
        std::shared_ptr<const Common::AllocationDetails> details;
        uint32_t offset = 0;
        if (!active_classix_allocator->TryGetAllocationInfo(guest_address, details, offset)) {
          std::fprintf(stderr, "cocaine: Classix guest allocator busy; allocation unknown\n");
        } else if (details) {
          std::fprintf(stderr, "cocaine: Classix guest address 0x%08x matches allocation "
                               "%s+0x%x\n",
                       guest_address, details->GetAllocationName().c_str(), offset);
        } else {
          std::fprintf(stderr, "cocaine: Classix guest address 0x%08x is unallocated\n",
                       guest_address);
        }
      } catch (const std::exception& exception) {
        std::fprintf(stderr, "cocaine: could not identify Classix guest address: %s\n",
                     exception.what());
      }
    }
  }
  if (std::getenv("COCAINE_FAULT_CODE")) {
    void* frames[32];
    backtrace_symbols_fd(frames, backtrace(frames, 32), STDERR_FILENO);
  }

  struct sigaction default_action {};
  default_action.sa_handler = SIG_DFL;
  sigemptyset(&default_action.sa_mask);
  sigaction(signal, &default_action, nullptr);
  (void)raise(signal);
  _exit(128 + signal);
}

void install_classix_fault_handlers() {
  struct sigaction action {};
  action.sa_sigaction = on_classix_host_fault;
  action.sa_flags = SA_SIGINFO;
  sigemptyset(&action.sa_mask);
  sigaction(SIGSEGV, &action, nullptr);
  sigaction(SIGBUS, &action, nullptr);
}

class LoadedInterfaceLibrary final : public ClassixCore::NativeLibrary {
 public:
  using DisplayLookup = SymbolType (*)(const char*, void**);
  LoadedInterfaceLibrary(const std::string& path, const std::string& sysroot,
                         CFM::FragmentManager& fragments) {
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(
        kCFAllocatorDefault, reinterpret_cast<const UInt8*>(path.c_str()), path.size(), true);
    if (!url) throw std::runtime_error("Could not create a URL for Classix InterfaceLib");
    bundle_ = CFBundleCreate(kCFAllocatorDefault, url);
    CFRelease(url);
    if (!bundle_ || !CFBundleLoadExecutable(bundle_))
      throw std::runtime_error("Could not load the Classix InterfaceLib bundle");

    try {
      OnLoad = load_function<OnLoadFunction>(CFSTR("LibraryLoad"));
      Lookup = load_function<LookupFunction>(CFSTR("LibraryLookup"));
      display_lookup_ = load_function<DisplayLookup>(CFSTR("classix_display_library_lookup"));
      quicktime_lookup_ = load_function<DisplayLookup>(CFSTR("classix_quicktime_library_lookup"));
      quicktime_release_ = load_function<void (*)(void*)>(CFSTR("classix_quicktime_release"));
      OnUnload = load_function<OnUnloadFunction>(CFSTR("LibraryUnload"));
      BeforeCall = load_function<ExportedFunction>(CFSTR("classix_before_native_call"));
      auto configure_color = load_function<void (*)(const char*, const char*)>(
          CFSTR("classix_configure_color_manager"));
      auto configure_filesystem = load_function<void (*)(const char*, const char*)>(
          CFSTR("classix_configure_filesystem"));
      auto configure_fragments = load_function<void (*)(CFM::FragmentManager*)>(
          CFSTR("classix_configure_fragments"));
      configure_fragments(&fragments);
      uint32_t executable_size = 0;
      _NSGetExecutablePath(nullptr, &executable_size);
      std::vector<char> executable(executable_size);
      if (_NSGetExecutablePath(executable.data(), &executable_size) != 0)
        throw std::runtime_error("Cannot locate the Color Manager launcher");
      configure_color(executable.data(), sysroot.c_str());
      configure_filesystem(executable.data(), sysroot.c_str());
      CodeSymbols = load_data<const char**>(CFSTR("LibraryCodeSymbolNames"));
      DataSymbols = load_data<const char**>(CFSTR("LibraryDataSymbolNames"));
      Path = path;
      Name = "InterfaceLib";
      const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
      if (!trace || std::strcmp(trace, "0") != 0)
        std::fprintf(stderr, "Classix Sound: InterfaceLib loaded\n");
    } catch (...) {
      CFBundleUnloadExecutable(bundle_);
      CFRelease(bundle_);
      bundle_ = nullptr;
      throw;
    }
  }

  ~LoadedInterfaceLibrary() override {
    if (bundle_) {
      CFBundleUnloadExecutable(bundle_);
      CFRelease(bundle_);
    }
  }

  DisplayLookup display_lookup() const { return display_lookup_; }
  DisplayLookup quicktime_lookup() const { return quicktime_lookup_; }
  void release_quicktime(void* globals) const { quicktime_release_(globals); }

 private:
  template <typename T>
  T load_function(CFStringRef name) {
    void* symbol = CFBundleGetFunctionPointerForName(bundle_, name);
    if (!symbol) throw std::runtime_error("Classix InterfaceLib is missing an entry point");
    return reinterpret_cast<T>(symbol);
  }

  template <typename T>
  T load_data(CFStringRef name) {
    void* symbol = CFBundleGetDataPointerForName(bundle_, name);
    if (!symbol) throw std::runtime_error("Classix InterfaceLib is missing its symbol table");
    return reinterpret_cast<T>(symbol);
  }

  CFBundleRef bundle_ = nullptr;
  DisplayLookup display_lookup_ = nullptr;
  DisplayLookup quicktime_lookup_ = nullptr;
  void (*quicktime_release_)(void*) = nullptr;
};

class LoadedMathLibrary final : public ClassixCore::NativeLibrary {
 public:
  LoadedMathLibrary() {
    Name = "MathLib";
    Path = "MathLib (Classix)";
    OnLoad = [](Common::Allocator* allocator, OSEnvironment::Managers* managers) -> void* {
      return LibraryLoad(allocator, managers);
    };
    Lookup = [](void* globals, const char* name, void** result) {
      if (std::strcmp(name, "_FE_DFL_ENV") == 0) {
        std::fprintf(stderr, "cocaine: Classix MathLib _FE_DFL_ENV is not implemented\n");
        *result = nullptr;
        return SymbolNotFound;
      }
      return LibraryLookup(static_cast<MathLib::Globals*>(globals), name, result);
    };
    OnUnload = [](void* globals) { LibraryUnload(static_cast<MathLib::Globals*>(globals)); };
    CodeSymbols = LibraryCodeSymbolNames;
    DataSymbols = LibraryDataSymbolNames;
  }
};

class LoadedStdCLibrary final : public ClassixCore::NativeLibrary {
 public:
  LoadedStdCLibrary() {
    Name = "StdCLib";
    Path = "StdCLib (Classix)";
    OnLoad = classix_stdclib_load;
    Lookup = classix_stdclib_lookup;
    OnUnload = classix_stdclib_unload;
    CodeSymbols = classix_stdclib_code_symbols;
    DataSymbols = classix_stdclib_data_symbols;
  }
};

class LoadedThreadsLibrary final : public ClassixCore::NativeLibrary {
 public:
  LoadedThreadsLibrary() {
    Name = "ThreadsLib";
    Path = "ThreadsLib (Classix)";
    OnLoad = classix_threads_load;
    Lookup = classix_threads_lookup;
    OnUnload = classix_threads_unload;
    CodeSymbols = classix_threads_symbols;
    static const char* none[] = {nullptr};
    DataSymbols = none;
  }
};

class LoadedStubLibrary final : public ClassixCore::NativeLibrary {
 public:
  explicit LoadedStubLibrary(const std::string& name, const ClassixStubLibrary* library) {
    Name = name;
    Path = name + " (Classix stub)";
    OnLoad = [](Common::Allocator* allocator, OSEnvironment::Managers*) -> void* {
      return classix_stub_library_load(pending_, allocator);
    };
    Lookup = classix_stub_library_lookup;
    OnUnload = classix_stub_library_unload;
    CodeSymbols = classix_stub_library_symbols(library);
    static const char* none[] = {nullptr};
    DataSymbols = none;
    library_ = library;
  }
  // The library whose globals the next NativeSymbolResolver will load.
  void prepare() const { pending_ = library_; }

 private:
  static inline const ClassixStubLibrary* pending_ = nullptr;
  const ClassixStubLibrary* library_;
};

// PrivateInterfaceLib exports a few Toolbox routines that InterfaceLib keeps
// under other names or only as low-memory accessors; its functions run against
// InterfaceLib's own globals.
class LoadedPrivateInterfaceLibrary final : public ClassixCore::NativeLibrary {
 public:
  LoadedPrivateInterfaceLibrary(ClassixCore::NativeLibrary& interface_library,
                                void* interface_globals) {
    source_ = &interface_library;
    source_globals_ = interface_globals;
    Name = "PrivateInterfaceLib";
    Path = "PrivateInterfaceLib (Classix)";
    OnLoad = [](Common::Allocator*, OSEnvironment::Managers*) -> void* {
      return source_globals_;
    };
    Lookup = [](void*, const char* name, void** result) {
      if (std::strcmp(name, "LMGetKeyMap") == 0) {
        *result = reinterpret_cast<void*>(&key_map_pointer);
        return CodeSymbol;
      }
      // IUMagWString compares text with the same arguments as IUMagString.
      const char* target = std::strcmp(name, "IUMagWString") == 0 ? "IUMagString" : name;
      return source_->Lookup(source_globals_, target, result);
    };
    OnUnload = [](void*) {};
    static const char* code[] = {"IUMagWString", "LMGetKeyMap", nullptr};
    static const char* data[] = {nullptr};
    CodeSymbols = code;
    DataSymbols = data;
  }

 private:
  // LMGetKeyMap: the KeyMap (low memory 0x174) refreshed from the keyboard.
  static void key_map_pointer(void* globals, PPCVM::MachineState* state) {
    constexpr uint32_t kKeyMap = 0x174;
    void* get_keys = nullptr;
    if (source_->Lookup(globals, "GetKeys", &get_keys) == CodeSymbol && get_keys) {
      PPCVM::MachineState call = *state;
      call.r3 = kKeyMap;
      reinterpret_cast<void (*)(void*, PPCVM::MachineState*)>(get_keys)(globals, &call);
    }
    state->r3 = kKeyMap;
  }

  static inline ClassixCore::NativeLibrary* source_ = nullptr;
  static inline void* source_globals_ = nullptr;
};

class LoadedDisplayLibrary final : public ClassixCore::NativeLibrary {
 public:
  LoadedDisplayLibrary(void* interface_globals, LoadedInterfaceLibrary::DisplayLookup lookup)
      : globals_(interface_globals) {
    display_lookup_ = lookup;
    Name = "DisplayLib";
    Path = "DisplayLib (Classix)";
    OnLoad = [](Common::Allocator*, OSEnvironment::Managers*) -> void* {
      return pending_globals_;
    };
    Lookup = [](void*, const char* name, void** result) {
      return display_lookup_(name, result);
    };
    OnUnload = [](void*) {};
    static const char* code[] = {"DMNewDisplayModeList", "DMDisposeList",
                                 "DMGetIndexedDisplayModeFromList", "DMGetDisplayMode", nullptr};
    static const char* data[] = {nullptr};
    CodeSymbols = code;
    DataSymbols = data;
  }
  void prepare() const { pending_globals_ = globals_; }

 private:
  void* globals_;
  static inline thread_local void* pending_globals_ = nullptr;
  static inline LoadedInterfaceLibrary::DisplayLookup display_lookup_ = nullptr;
};

class LoadedQuickTimeLibrary final : public ClassixCore::NativeLibrary {
 public:
  LoadedQuickTimeLibrary(void* globals, LoadedInterfaceLibrary::DisplayLookup lookup)
      : globals_(globals) {
    quicktime_lookup_ = lookup;
    Name = "QuickTimeLib";
    Path = "QuickTimeLib (Leopard bridge)";
    OnLoad = [](Common::Allocator*, OSEnvironment::Managers*) -> void* {
      return pending_globals_;
    };
    Lookup = [](void*, const char* name, void** result) {
      return quicktime_lookup_(name, result);
    };
    OnUnload = [](void*) {};
    static const char* code[] = {
        "EnterMovies", "ExitMovies", "GetMoviesError", "OpenMovieFile", "CloseMovieFile",
        "NewMovieFromFile", "DisposeMovie", "GetMovieBox", "StartMovie", "StopMovie",
        "MoviesTask", "IsMovieDone", "NewMovieController", "DisposeMovieController",
        "SetMovieGWorld", "UpdateMovie", "GetMoviePreferredRate", "PrerollMovie",
        "GoToBeginningOfMovie", nullptr};
    static const char* data[] = {nullptr};
    CodeSymbols = code;
    DataSymbols = data;
  }
  void prepare() const { pending_globals_ = globals_; }

 private:
  void* globals_;
  static inline thread_local void* pending_globals_ = nullptr;
  static inline LoadedInterfaceLibrary::DisplayLookup quicktime_lookup_ = nullptr;
};

class SysrootPefResolver final : public CFM::LibraryResolver {
 public:
  // Libraries beside the application (Warcraft II's Storm, for example) are
  // found as a classic CFM search of the application's folder would.
  void set_application_directory(std::string directory) {
    application_directory_ = std::move(directory);
  }

  SysrootPefResolver(Common::Allocator& allocator, CFM::FragmentManager& fragments,
                     OSEnvironment::Managers& managers, std::string sysroot,
                     std::string interface_library_path)
      : allocator_(allocator),
        fragments_(fragments),
        managers_(managers),
        sysroot_(std::move(sysroot)),
        interface_library_path_(std::move(interface_library_path)) {}

  ~SysrootPefResolver() override {
    if (quicktime_library_ && interface_resolver_)
      interface_library_->release_quicktime(interface_resolver_->GetGlobals());
  }

  CFM::SymbolResolver* ResolveLibrary(const std::string& name) override {
    if (name == "InterfaceLib" && interface_resolver_) return interface_resolver_;
    if (name == "InterfaceLib" || name == "MathLib") {
      ClassixCore::NativeLibrary* library;
      if (name == "InterfaceLib") {
        if (!interface_library_)
          interface_library_ = std::make_unique<LoadedInterfaceLibrary>(
              interface_library_path_, sysroot_, fragments_);
        library = interface_library_.get();
      } else {
        if (!math_library_) math_library_ = std::make_unique<LoadedMathLibrary>();
        library = math_library_.get();
      }
      auto resolver = std::make_unique<ClassixCore::NativeSymbolResolver>(
          allocator_, managers_, *library);
      CFM::SymbolResolver* result = resolver.get();
      if (name == "InterfaceLib") interface_resolver_ = resolver.get();
      loaded_.push_back(name + " (Classix)");
      native_resolvers_.push_back(std::move(resolver));
      return result;
    }

    if (name == "StdCLib" || name == "ThreadsLib" || name == "PrivateInterfaceLib") {
      ClassixCore::NativeLibrary* library;
      if (name == "StdCLib") {
        if (!stdc_library_) stdc_library_ = std::make_unique<LoadedStdCLibrary>();
        library = stdc_library_.get();
      } else if (name == "ThreadsLib") {
        if (!threads_library_) threads_library_ = std::make_unique<LoadedThreadsLibrary>();
        library = threads_library_.get();
      } else {
        ResolveLibrary("InterfaceLib");
        if (!interface_resolver_) return nullptr;
        if (!private_library_)
          private_library_ = std::make_unique<LoadedPrivateInterfaceLibrary>(
              *interface_library_, interface_resolver_->GetGlobals());
        library = private_library_.get();
      }
      auto resolver = std::make_unique<ClassixCore::NativeSymbolResolver>(
          allocator_, managers_, *library);
      CFM::SymbolResolver* result = resolver.get();
      loaded_.push_back(name + " (Classix)");
      native_resolvers_.push_back(std::move(resolver));
      return result;
    }

    const size_t prefix = name.find(';');
    const std::string bare_name = prefix == std::string::npos ? name : name.substr(prefix + 1);
    if (bare_name == "DisplayLib" && find_library(name).empty()) {
      ResolveLibrary("InterfaceLib");
      if (!interface_resolver_) return nullptr;
      if (!display_library_)
        display_library_ = std::make_unique<LoadedDisplayLibrary>(
            interface_resolver_->GetGlobals(), interface_library_->display_lookup());
      display_library_->prepare();
      auto resolver = std::make_unique<ClassixCore::NativeSymbolResolver>(
          allocator_, managers_, *display_library_);
      CFM::SymbolResolver* result = resolver.get();
      loaded_.push_back(name + " (Classix)");
      native_resolvers_.push_back(std::move(resolver));
      return result;
    }

    if (bare_name == "QuickTimeLib" && find_library(name).empty()) {
      ResolveLibrary("InterfaceLib");
      if (!interface_resolver_) return nullptr;
      if (!quicktime_library_)
        quicktime_library_ = std::make_unique<LoadedQuickTimeLibrary>(
            interface_resolver_->GetGlobals(), interface_library_->quicktime_lookup());
      quicktime_library_->prepare();
      auto resolver = std::make_unique<ClassixCore::NativeSymbolResolver>(
          allocator_, managers_, *quicktime_library_);
      CFM::SymbolResolver* result = resolver.get();
      loaded_.push_back(name + " (Leopard bridge)");
      native_resolvers_.push_back(std::move(resolver));
      return result;
    }

    if (const ClassixStubLibrary* stub = classix_stub_library(name)) {
      // A library beside the application or in the system takes precedence.
      std::string found = find_library(name);
      if (found.empty()) {
        auto& library = stub_libraries_.emplace_back(name, stub);
        library.prepare();
        auto resolver = std::make_unique<ClassixCore::NativeSymbolResolver>(
            allocator_, managers_, library);
        CFM::SymbolResolver* result = resolver.get();
        loaded_.push_back(name + " (Classix stub)");
        native_resolvers_.push_back(std::move(resolver));
        return result;
      }
    }

    const std::string path = find_library(name);
    if (path.empty()) return nullptr;

    auto resolver = std::make_unique<CFM::PEFSymbolResolver>(allocator_, fragments_, path);
    CFM::SymbolResolver* result = resolver.get();
    loaded_.push_back(name);
    resolvers_.push_back(std::move(resolver));
    return result;
  }

  const std::vector<std::string>& loaded() const { return loaded_; }

 private:
  // The application's folder first, then the system's CFM support folder.
  std::string find_library(const std::string& name) const {
    if (!application_directory_.empty() && name.find('/') == std::string::npos) {
      const std::string beside = application_directory_ + "/" + name;
      if (is_file(beside)) return beside;
    }
    const std::string system = sysroot_ + "/System/Library/CFMSupport/" + name;
    return is_file(system) ? system : std::string();
  }

  static bool is_file(const std::string& path) {
    struct stat status {};
    return stat(path.c_str(), &status) == 0 && S_ISREG(status.st_mode);
  }

  Common::Allocator& allocator_;
  CFM::FragmentManager& fragments_;
  OSEnvironment::Managers& managers_;
  std::string sysroot_;
  std::string interface_library_path_;
  std::unique_ptr<LoadedInterfaceLibrary> interface_library_;
  std::unique_ptr<LoadedMathLibrary> math_library_;
  std::unique_ptr<LoadedStdCLibrary> stdc_library_;
  std::unique_ptr<LoadedThreadsLibrary> threads_library_;
  std::unique_ptr<LoadedPrivateInterfaceLibrary> private_library_;
  std::unique_ptr<LoadedDisplayLibrary> display_library_;
  std::unique_ptr<LoadedQuickTimeLibrary> quicktime_library_;
  std::deque<LoadedStubLibrary> stub_libraries_;
  std::string application_directory_;
  ClassixCore::NativeSymbolResolver* interface_resolver_ = nullptr;
  std::vector<std::string> loaded_;
  std::deque<std::unique_ptr<CFM::SymbolResolver>> native_resolvers_;
  std::deque<std::unique_ptr<CFM::PEFSymbolResolver>> resolvers_;
};

// Fragments that the application's 'cfrg' resource places inside its data fork
// at a nonzero offset (Director projectors, for example, prefix the PEF with a
// private header and carry their import libraries beside it).
struct EmbeddedFragment {
  std::string name;
  uint8_t usage = 0;
  std::vector<uint8_t> bytes;
};

std::vector<uint8_t> read_whole_file(const std::string& path) {
  std::vector<uint8_t> bytes;
  struct stat status {};
  if (stat(path.c_str(), &status) != 0 || !S_ISREG(status.st_mode)) return bytes;
  FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) return bytes;
  uint8_t buffer[65536];
  size_t count;
  while ((count = std::fread(buffer, 1, sizeof buffer, file)) > 0)
    bytes.insert(bytes.end(), buffer, buffer + count);
  std::fclose(file);
  return bytes;
}

uint32_t be_u32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
uint16_t be_u16(const uint8_t* p) { return uint16_t((p[0] << 8) | p[1]); }

std::vector<EmbeddedFragment> read_embedded_fragments(const std::string& path) {
  std::vector<EmbeddedFragment> result;
  const std::vector<uint8_t> fork = read_whole_file(path + "/..namedfork/rsrc");
  if (fork.size() < 30) return result;
  const uint64_t data_offset = be_u32(fork.data());
  const uint64_t map_offset = be_u32(fork.data() + 4);
  if (map_offset + 30 > fork.size()) return result;
  const uint8_t* map = fork.data() + map_offset;
  const uint64_t type_list = be_u16(map + 24);
  const uint32_t type_count = uint32_t(be_u16(map + 28)) + 1;
  uint64_t cfrg_offset = 0;
  bool found = false;
  for (uint32_t i = 0; i < type_count; i++) {
    const uint64_t entry = map_offset + 28 + 2 + uint64_t(i) * 8;
    if (entry + 8 > fork.size()) return result;
    if (std::memcmp(fork.data() + entry, "cfrg", 4) != 0) continue;
    const uint64_t references = map_offset + type_list + be_u16(fork.data() + entry + 6);
    if (references + 8 > fork.size()) return result;
    cfrg_offset = data_offset + (be_u32(fork.data() + references + 4) & 0x00ffffffu);
    found = true;
    break;
  }
  if (!found || cfrg_offset + 4 > fork.size()) return result;
  const uint32_t cfrg_size = be_u32(fork.data() + cfrg_offset);
  if (cfrg_offset + 4 + cfrg_size > fork.size() || cfrg_size < 32) return result;
  const uint8_t* cfrg = fork.data() + cfrg_offset + 4;
  const std::vector<uint8_t> data = read_whole_file(path);
  const uint32_t count = be_u32(cfrg + 28);
  uint64_t at = 32;
  for (uint32_t i = 0; i < count && at + 43 <= cfrg_size; i++) {
    const uint8_t* member = cfrg + at;
    const uint16_t member_size = be_u16(member + 40);
    if (member_size < 43 || at + member_size > cfrg_size) break;
    at += member_size;
    const uint8_t usage = member[22];
    const uint8_t where = member[23];
    const uint32_t offset = be_u32(member + 24);
    uint64_t length = be_u32(member + 28);
    if (std::memcmp(member, "pwpc", 4) != 0 || where != 1 || offset == 0) continue;
    if (uint64_t(offset) + 40 > data.size()) continue;
    if (length == 0 || offset + length > data.size()) length = data.size() - offset;
    if (std::memcmp(data.data() + offset, "Joy!peffpwpc", 12) != 0) continue;
    const uint8_t name_length = member[42];
    if (43u + name_length > member_size) continue;
    EmbeddedFragment fragment;
    fragment.name.assign(reinterpret_cast<const char*>(member + 43), name_length);
    fragment.usage = usage;
    fragment.bytes.assign(data.begin() + offset, data.begin() + offset + length);
    result.push_back(std::move(fragment));
  }
  return result;
}

class EmbeddedFragmentResolver final : public CFM::LibraryResolver {
 public:
  EmbeddedFragmentResolver(Common::Allocator& allocator, CFM::FragmentManager& fragments,
                           const std::string& path)
      : allocator_(allocator), fragments_(fragments) {
    for (EmbeddedFragment& fragment : read_embedded_fragments(path)) {
      // An application fragment is the container loaded by path.
      const std::string key = fragment.usage == 1 ? path : fragment.name;
      fragments_by_name_.emplace(key, std::move(fragment.bytes));
    }
  }

  bool empty() const { return fragments_by_name_.empty(); }
  bool has_main(const std::string& path) const { return fragments_by_name_.count(path) != 0; }

  CFM::SymbolResolver* ResolveLibrary(const std::string& name) override {
    auto found = fragments_by_name_.find(name);
    if (found == fragments_by_name_.end()) return nullptr;
    auto resolver = std::make_unique<CFM::PEFSymbolResolver>(
        allocator_, fragments_,
        Common::FileMapping(found->second.data(), found->second.size()));
    CFM::SymbolResolver* result = resolver.get();
    resolvers_.push_back(std::move(resolver));
    return result;
  }

 private:
  Common::Allocator& allocator_;
  CFM::FragmentManager& fragments_;
  std::map<std::string, std::vector<uint8_t>> fragments_by_name_;
  std::deque<std::unique_ptr<CFM::PEFSymbolResolver>> resolvers_;
};
}  // namespace

bool classix_has_embedded_pef(const std::string& path) {
  for (const EmbeddedFragment& fragment : read_embedded_fragments(path))
    if (fragment.usage == 1) return true;
  return false;
}

bool classix_resolve_classic_pef(const std::string& path, const std::string& sysroot,
                                 std::vector<std::string>& libraries, std::string& error) {
  libraries.clear();
  error.clear();

  GuestMemory memory;
  if (!memory.init(true, error)) return false;

  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager thread_manager;
  OSEnvironment::Managers managers(allocator, thread_manager);
  CFM::FragmentManager fragments;
  SysrootPefResolver resolver(allocator, fragments, managers, sysroot,
                              COCAINE_CLASSIX_INTERFACE_LIB_PATH);
  resolver.set_application_directory(path.substr(0, path.find_last_of('/')));
  fragments.LibraryResolvers.push_back(&resolver);
  EmbeddedFragmentResolver embedded(allocator, fragments, path);
  if (!embedded.empty()) fragments.LibraryResolvers.push_front(&embedded);

  try {
    if (embedded.has_main(path)) {
      if (!fragments.LoadContainer(path))
        throw std::runtime_error("cannot load the embedded application fragment");
    } else {
      Common::FileMapping mapping(path);
      CFM::PEFSymbolResolver application(allocator, fragments, std::move(mapping));
    }
    libraries = resolver.loaded();
  } catch (const std::exception& exception) {
    error = exception.what();
    return false;
  }
  return true;
}

bool classix_run_classic_pef(const std::string& path, const std::string& sysroot, int argc,
                             const char** argv, const char** envp, int& status,
                             std::string& error) {
  error.clear();
  // Classix runs outside Process::run, so install its host fault reporter here.
  install_classix_fault_handlers();

  GuestMemory memory;
  if (!memory.init(true, error)) return false;

  ClassixGuestAllocator allocator(memory);
  active_classix_allocator = &allocator;
  active_classix_memory = &memory;
  struct ActiveAllocatorGuard {
    ~ActiveAllocatorGuard() {
      active_classix_allocator = nullptr;
      active_classix_memory = nullptr;
    }
  } active_allocator_guard;
  OSEnvironment::NativeThreadManager thread_manager;
  OSEnvironment::Managers managers(allocator, thread_manager);
  Classix::VirtualMachine vm(allocator, managers);
  SysrootPefResolver resolver(allocator, vm.fragmentManager, managers, sysroot,
                              COCAINE_CLASSIX_INTERFACE_LIB_PATH);
  resolver.set_application_directory(path.substr(0, path.find_last_of('/')));
  vm.AddLibraryResolver(resolver);
  EmbeddedFragmentResolver embedded(allocator, vm.fragmentManager, path);
  if (!embedded.empty()) vm.fragmentManager.LibraryResolvers.push_front(&embedded);

  try {
    Classix::MainStub main = vm.LoadMainContainer(path);
    status = static_cast<int>(main(argc, argv, envp));
  } catch (PPCVM::Execution::InterpreterException& exception) {
    std::ostringstream message;
    const uint32_t guest_pc = exception.GetPC();
    message << exception.what() << " at PPC guest PC 0x" << std::hex << guest_pc;
    uint8_t instruction_bytes[sizeof(uint32_t)]{};
    if (allocator.ReadGuestMemory(guest_pc, instruction_bytes, sizeof(instruction_bytes))) {
      const uint32_t instruction =
          (static_cast<uint32_t>(instruction_bytes[0]) << 24) |
          (static_cast<uint32_t>(instruction_bytes[1]) << 16) |
          (static_cast<uint32_t>(instruction_bytes[2]) << 8) | instruction_bytes[3];
      message << " instruction=0x" << instruction << " op=" << std::dec
              << (instruction >> 26) << " xo=" << ((instruction >> 1) & 0x3ff)
              << " ra=" << ((instruction >> 16) & 0x1f)
              << " rb=" << ((instruction >> 11) & 0x1f);
    }
    const auto reason = exception.GetReason();
    if (const auto* access_violation =
            dynamic_cast<const Common::AccessViolationException*>(reason.get())) {
      const uint32_t address = access_violation->GetAddress();
      if (const auto details = allocator.GetDetails(address)) {
        message << " (" << details->GetAllocationName() << "+0x" << std::hex
                << allocator.GetAllocationOffset(address) << ")";
      } else {
        message << " (unallocated guest address)";
      }
    }
    if (const auto details = allocator.GetDetails(guest_pc)) {
      message << " (" << details->GetAllocationName() << "+0x" << std::hex
              << allocator.GetAllocationOffset(guest_pc) << ")";
    }
    error = message.str();
    return false;
  } catch (const std::exception& exception) {
    error = exception.what();
    return false;
  }
  return true;
}
