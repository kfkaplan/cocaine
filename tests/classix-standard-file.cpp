#include "kernel/classix_allocator.h"
#include "kernel/classix_standard_file.h"
#include "InterfaceLib.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace {
std::string root;
int step = 0;
int mode = 0;
bool failed = false;
uint32_t selected_directory = 0;
std::string native_path;
bool native_error = false;

void require(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "Standard File: %s\n", message);
    failed = true;
  }
}
uint32_t get32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
void put32(uint8_t* p, uint32_t n) {
  p[0] = n >> 24; p[1] = n >> 16; p[2] = n >> 8; p[3] = n;
}
int open_root() {
  return open(root.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}
void file(const std::string& path, const char* type = "TEST", bool invisible = false) {
  int fd = open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
  if (fd < 0) throw std::runtime_error("creating fixture");
  uint8_t finder[32]{};
  std::memcpy(finder, type, 4);
  if (invisible) finder[8] = 0x40;
  bool ok = write(fd, "original", 8) == 8 &&
      fsetxattr(fd, "com.apple.FinderInfo", finder, sizeof(finder), 0, 0) == 0;
  close(fd);
  if (!ok) throw std::runtime_error("writing fixture");
}

int32_t chooser(InterfaceLib::Globals*, uint32_t point, const std::string& prompt,
                const std::string&, const std::vector<ClassixFileChoice>& entries) {
  ++step;
  require(point == 0x00640050 || point == UINT32_MAX, "Point PPC argument packing");
  if (point != UINT32_MAX)
    require(prompt == std::string("Caf\x8e", 4), "MacRoman prompt must be unchanged");
  for (const auto& entry : entries) {
    require((entry.name != "Wrong" || mode == 6) && entry.name != "Hidden" &&
        entry.name != "Escape" && entry.name != "Secret" && entry.name != ".private" &&
        entry.name != std::string(32, 'x'), "ineligible/private file leaked into chooser");
  }
  auto row = [&](const std::string& name) -> int32_t {
    for (size_t i = 0; i < entries.size(); ++i)
      if (entries[i].name == name) return static_cast<int32_t>(i + 1);
    require(false, "expected row missing");
    return 0;
  };
  if (mode == 0) {
    if (step == 1) return row("Pilots");
    const int32_t result = row(std::string("Caf\x8e", 4));
    if (result) selected_directory = entries[result - 1].directory;
    return result;
  }
  if (mode == 1) return 0;
  if (mode == 2) {
    require(entries.empty(), "zero types or rejecting filter must hide files");
    return 0;
  }
  if (mode == 3) {
    if (step == 1) {
      require(unlink((root + "/Pilots/Caf\xc3\xa9").c_str()) == 0, "remove selected fixture");
      require(symlink("/etc/passwd", (root + "/Pilots/Caf\xc3\xa9").c_str()) == 0,
          "replace selected file with symlink");
      return row(std::string("Caf\x8e", 4));
    }
    require(entries.empty(), "stale symlink selection must disappear");
    return 0;
  }
  if (mode == 4) return row(std::string("Caf\x8e", 4));
  if (mode == 5) {
    if (step == 1) return -1;
    require(std::any_of(entries.begin(), entries.end(), [](const auto& e) {
      return e.folder && e.name == "Pilots";
    }), "up navigates within virtual root");
    return 0;
  }
  if (mode == 6) return row("Wrong");
  if (mode == 7) {
    if (step == 1) return -1;
    return row("Sibling");
  }
  if (mode == 8) {
    if (step == 1) return row("PilotLink");
    const int32_t result = row(std::string("Caf\x8e", 4));
    if (result) selected_directory = entries[result - 1].directory;
    return result;
  }
  return 0;
}

ClassixNativeFileReply native_chooser(InterfaceLib::Globals*, bool, const std::string&,
    const std::string&, const std::string&, const std::string& error) {
  ++step;
  ClassixNativeFileReply answer{};
  if (step > 1) {
    native_error = !error.empty();
    return answer;
  }
  std::string name;
  const size_t slash = native_path.find_last_of('/');
  if (slash == std::string::npos ||
      !classix_catalog_name(native_path.substr(slash + 1), name) ||
      native_path.size() >= sizeof(answer.path)) {
    require(false, "invalid native test selection");
    return answer;
  }
  answer.code = 1;
  std::memcpy(answer.path, native_path.c_str(), native_path.size() + 1);
  answer.name[0] = static_cast<uint8_t>(name.size());
  std::memcpy(answer.name + 1, name.data(), name.size());
  return answer;
}
}

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  const std::string fixture = "cocaine-standard-file-" + std::to_string(getpid());
  const std::string data = fixture + "/.cocaine";
  const std::string home = fixture + "/Home";
  root = data + "/classix";
  if (mkdir(fixture.c_str(), 0700) || mkdir(home.c_str(), 0700) || mkdir(data.c_str(), 0700) ||
      mkdir(root.c_str(), 0700) || mkdir((root + "/Pilots").c_str(), 0700)) return 1;
  struct Cleanup {
    std::string fixture, data;
    ~Cleanup() {
      for (const char* name : {"Caf\xc3\xa9", "Wrong", "Hidden", "Escape", ".private"})
        unlink((root + "/Pilots/" + name).c_str());
      unlink((root + "/Pilots/" + std::string(32, 'x')).c_str());
      rmdir((root + "/Pilots").c_str());
      unlink((root + "/PilotLink").c_str());
      unlink((fixture + "/Linked").c_str());
      unlink((fixture + "/Sibling").c_str());
      unlink((fixture + "/Created/Draft").c_str());
      unlink((fixture + "/Created/Renamed").c_str());
      rmdir((fixture + "/Created").c_str());
      unlink((fixture + "/Home/Created/Draft").c_str());
      rmdir((fixture + "/Home/Created").c_str());
      unlink((fixture + "/Home/SystemLink").c_str());
      unlink((fixture + "/Home/PrivateLink").c_str());
      unlink((fixture + "/Home/HomeDoc").c_str());
      unlink((fixture + "/Home/SystemRoot/Protected").c_str());
      rmdir((fixture + "/Home/SystemRoot").c_str());
      unlink((fixture + "/Home/Library/Container/Secret").c_str());
      rmdir((fixture + "/Home/Library/Container").c_str());
      rmdir((fixture + "/Home/Library").c_str());
      rmdir(root.c_str()); rmdir(data.c_str()); rmdir((fixture + "/Home").c_str());
      rmdir(fixture.c_str());
    }
  } cleanup{fixture, data};
  file(root + "/Pilots/Caf\xc3\xa9");
  file(fixture + "/Sibling");
  file(home + "/HomeDoc");
  file(root + "/Pilots/Wrong", "NOPE");
  file(root + "/Pilots/Hidden", "TEST", true);
  file(root + "/Pilots/.private");
  file(root + "/Pilots/" + std::string(32, 'x'));
  char absolute[PATH_MAX];
  if (!realpath(fixture.c_str(), absolute) || setenv("COCAINE_SYSROOT", absolute, 1)) return 1;
  const std::string fakeHome = std::string(absolute) + "/Home";
  if (setenv("COCAINE_TEST_HOME", fakeHome.c_str(), 1)) return 1;
  if (mkdir((home + "/Library").c_str(), 0700) ||
      mkdir((home + "/Library/Container").c_str(), 0700) ||
      symlink((fakeHome + "/Library").c_str(), (fixture + "/Linked").c_str())) return 1;
  file(home + "/Library/Container/Secret");
  char rootAbsolute[PATH_MAX];
  if (!realpath(root.c_str(), rootAbsolute) ||
      symlink((std::string(rootAbsolute) + "/Pilots").c_str(), (root + "/PilotLink").c_str()) ||
      symlink((fakeHome + "/Library/Container/Secret").c_str(), (root + "/Pilots/Escape").c_str()))
    return 1;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) { std::fprintf(stderr, "%s\n", dlerror()); return 1; }
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Unload = void (*)(InterfaceLib::Globals*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using Standard = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*, bool,
                             ClassixOpenRoot, ClassixFileChooser);
  using Native = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*, bool, bool,
                           ClassixOpenRoot, ClassixNativeChooser);
  const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  const auto standard = reinterpret_cast<Standard>(dlsym(library, "classix_standard_file"));
  const auto native = reinterpret_cast<Native>(dlsym(library, "classix_native_standard_file"));
  const auto setVol = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetVol"));
  const auto getVol = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetVol"));
  const auto wdInfo = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PBGetWDInfoSync"));
  const auto makeSpec = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSMakeFSSpec"));
  const auto fsOpen = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSOpen"));
  const auto closeFile = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSClose"));
  const auto legacy = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SFGetFile"));
  if (!load || !unload || !standard || !native || !setVol || !getVol || !wdInfo || !makeSpec || !fsOpen ||
      !closeFile || !legacy) return 1;
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) return 1;
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  auto* globals = load(&allocator, &managers);
  auto* bytes = allocator.Allocate(Common::AllocationDetails("Standard File test", 512), 512);
  const uint32_t base = allocator.ToIntPtr(bytes);
  bytes[0] = 4;
  std::memcpy(bytes + 1, "Caf\x8e", 4);
  std::memcpy(bytes + 16, "TEST", 4);
  PPCVM::MachineState state{};
  auto run = [&](bool modern, int16_t count = 1, uint32_t filter = 0) {
    step = 0;
    std::memset(bytes + 64, 0xa5, 96);
    state = {};
    if (modern) {
      state.r3 = filter; state.r4 = static_cast<uint32_t>(count);
      state.r5 = base + 16; state.r6 = base + 64;
    } else {
      state.r3 = 0x00640050; state.r4 = base; state.r5 = filter;
      state.r6 = static_cast<uint32_t>(count); state.r7 = base + 16;
      state.r9 = base + 64;
    }
    standard(globals, &state, modern, open_root, chooser);
  };
  auto run_native = [&](bool save, bool modern, const std::string& path, int16_t count = 1,
                        uint32_t filter = 0) {
    native_path = path;
    native_error = false;
    step = 0;
    std::memset(bytes + 64, 0xa5, 96);
    state = {};
    if (save) {
      if (modern) state.r5 = base + 64;
      else state.r7 = base + 64;
    } else if (modern) {
      state.r3 = filter; state.r4 = static_cast<uint32_t>(count);
      state.r5 = base + 16; state.r6 = base + 64;
    } else {
      state.r5 = filter; state.r6 = static_cast<uint32_t>(count);
      state.r7 = base + 16; state.r9 = base + 64;
    }
    native(globals, &state, modern, save, open_root, native_chooser);
  };
  globals->classixApplicationDirectory = fakeHome;
  globals->classixDefaultDirectory = 3;
  for (bool modern : {false, true}) {
    globals->classixStandardFileDirectory = 0;
    run_native(false, modern, fakeHome + "/HomeDoc");
    const unsigned name_offset = modern ? 76 : 74;
    require(step == 1 && bytes[64] == 1 && get32(bytes + 66) == 0x54455354 &&
        bytes[name_offset] == 7 && !std::memcmp(bytes + name_offset + 1, "HomeDoc", 7),
        "native open selects a file in the shared home directory");
    if (!modern) {
      const int16_t wd = static_cast<int16_t>(uint16_t(bytes[70]) << 8 | bytes[71]);
      bytes[0] = 7; std::memcpy(bytes + 1, "HomeDoc", 7);
      state = {}; state.r3 = base; state.r4 = wd; state.r5 = base + 300;
      fsOpen(globals, &state);
      require(state.r3 == 0, "native open legacy WD opens the selected home file");
      if (!state.r3) {
        state.r3 = static_cast<int16_t>(uint16_t(bytes[300]) << 8 | bytes[301]);
        closeFile(globals, &state);
      }
      bytes[0] = 4; std::memcpy(bytes + 1, "Caf\x8e", 4);
    }
  }
  globals->classixStandardFileDirectory = 0;
  mode = 7; run(true);
  require(step == 2 && bytes[64] == 1 && bytes[76] == 7 &&
      !std::memcmp(bytes + 77, "Sibling", 7),
      "Up leaves the application folder and selects a sibling file");
  const uint32_t parent_directory = get32(bytes + 72);
  const std::string system_root = fakeHome + "/SystemRoot";
  require(mkdir(system_root.c_str(), 0700) == 0 &&
      setenv("COCAINE_SYSROOT", system_root.c_str(), 1) == 0, "prepare protected system root");
  file(system_root + "/Protected");
  require(symlink((system_root + "/Protected").c_str(), (fakeHome + "/SystemLink").c_str()) == 0 &&
      symlink((fakeHome + "/Library/Container/Secret").c_str(), (fakeHome + "/PrivateLink").c_str()) == 0,
      "prepare protected symlink targets");
  run_native(false, true, fakeHome + "/Library/Container/Secret");
  require(step == 2 && native_error && bytes[64] == 0,
      "native open rejects the real private home Library");
  run_native(false, true, fakeHome + "/PrivateLink");
  require(step == 2 && native_error && bytes[64] == 0,
      "native open rejects symlinks into the private home");
  run_native(true, true, fakeHome + "/SystemLink");
  require(step == 2 && native_error && bytes[64] == 0,
      "native save rejects symlinks into the system root");
  run_native(true, true, system_root + "/Protected");
  require(step == 2 && native_error && bytes[64] == 0,
      "native save rejects files in the system root");
  for (bool modern : {false, true}) {
    run_native(true, modern, fakeHome + "/NewDoc");
    const unsigned name_offset = modern ? 76 : 74;
    require(step == 1 && bytes[64] == 1 && !bytes[65] &&
        bytes[name_offset] == 6 && !std::memcmp(bytes + name_offset + 1, "NewDoc", 6),
        "native save returns a destination in the shared home directory");
    run_native(true, modern, std::string(rootAbsolute) + "/Pilots/Draft");
    require(step == 1 && bytes[64] == 1 && !bytes[65] &&
        bytes[name_offset] == 5 && !std::memcmp(bytes + name_offset + 1, "Draft", 5),
        "native save returns a new file without creating it");
    require(access((root + "/Pilots/Draft").c_str(), F_OK) != 0,
        "native save selection does not create the file");
    run_native(true, modern, std::string(rootAbsolute) + "/Pilots/Caf\xc3\xa9");
    require(step == 1 && bytes[64] == 1 && bytes[65] == (modern ? 1 : 0),
        "native save returns an existing file and replacement flag");
  }
  run_native(false, true, std::string(rootAbsolute) + "/Pilots/Wrong");
  require(step == 2 && native_error && bytes[64] == 0,
      "native open rejects an unsupported Finder type");
  const int app_directory = classix_open_directory(globals, 3, open_root);
  if (app_directory >= 0) {
    const int private_file = classix_open_item(globals, 3, app_directory, "PrivateLink",
                                               O_RDONLY, open_root, false);
    require(private_file < 0 && errno == EACCES, "symlink cannot read private home files");
    if (private_file >= 0) close(private_file);
    const int system_file = classix_open_item(globals, 3, app_directory, "SystemLink",
                                              O_RDWR, open_root, true);
    require(system_file < 0 && errno == EACCES, "symlink cannot write system-root files");
    if (system_file >= 0) close(system_file);
    close(app_directory);
  } else {
    require(false, "open application directory for protected symlink tests");
  }
  const uint32_t host_home = classix_child_directory(globals, parent_directory, "Home");
  require(classix_filename_error(globals, host_home, "Library") == -54 &&
      classix_filename_error(globals, host_home, ".private") == -54,
      "host-root navigation preserves home privacy");
  uint32_t created_directory = 0;
  const int16_t directory_error =
      classix_create_directory(globals, 3, "Created", created_directory, open_root);
  const int16_t file_error = directory_error ? directory_error :
      classix_create_file(globals, created_directory, "Draft", 0x54455354, 0x54455354, open_root);
  if (directory_error || file_error)
    std::fprintf(stderr, "Standard File: create folder %d, file %d\n", directory_error, file_error);
  require(!directory_error && !file_error, "create files and folders in the application folder");
  require(classix_move_file(globals, 3, "Created", parent_directory, open_root) == 0,
      "move a folder out of the application folder");
  require(classix_rename_file(globals, created_directory, "Draft", "Renamed", open_root) == 0 &&
      classix_delete_file(globals, created_directory, "Renamed", open_root) == 0 &&
      classix_delete_file(globals, created_directory, "", open_root) == 0,
      "moved folder IDs remain usable for rename and delete");
  require(classix_rename_file(globals, 3, "SystemRoot", "MovedSystem", open_root) == -54 &&
      classix_delete_file(globals, 3, "SystemRoot", open_root) == -54,
      "system root cannot be renamed or deleted through its parent");
  require(setenv("COCAINE_SYSROOT", absolute, 1) == 0, "restore test system root");
  unlink((fakeHome + "/SystemLink").c_str());
  unlink((fakeHome + "/PrivateLink").c_str());
  unlink((system_root + "/Protected").c_str());
  rmdir(system_root.c_str());
  globals->classixDefaultDirectory = 2;
  globals->classixStandardFileDirectory = 0;
  mode = 8; run(true);
  require(step == 2 && bytes[64] == 1 && bytes[76] == 4 &&
      !std::memcmp(bytes + 77, "Caf\x8e", 4),
      "open dialog follows a directory symlink and selects its file");
  globals->classixStandardFileDirectory = 0;
  mode = 0;
  run(false);
  require(step == 2 && bytes[64] == 1 && get32(bytes + 66) == 0x54455354 &&
      bytes[74] == 4 && !std::memcmp(bytes + 75, "Caf\x8e", 4) &&
      bytes[138] == 0xa5, "legacy packed SFReply and boundary");
  const int16_t wd = static_cast<int16_t>(uint16_t(bytes[70]) << 8 | bytes[71]);
  require(wd < -100 && globals->classixDefaultDirectory == 2, "independent working directory");
  std::memset(bytes + 320, 0, 52);
  bytes[342] = static_cast<uint16_t>(wd) >> 8; bytes[343] = wd;
  state = {}; state.r3 = base + 320; wdInfo(globals, &state);
  require(state.r3 == 0 && bytes[352] == 0xff && bytes[353] == 0x9c &&
      get32(bytes + 368) == selected_directory,
      "PBGetWDInfo converts SFReply's WD reference to real volume and parent ID");
  state = {}; state.r3 = wd; state.r4 = 0; state.r5 = base; state.r6 = base + 192;
  makeSpec(globals, &state);
  require(state.r3 == 0 && get32(bytes + 194) == selected_directory,
      "FSMakeFSSpec resolves returned WD to selected parent");
  state = {}; state.r3 = base; state.r4 = wd; state.r5 = base + 300;
  fsOpen(globals, &state);
  require(state.r3 == 0, "FSOpen accepts SFReply working directory");
  const int16_t fdref = static_cast<int16_t>(uint16_t(bytes[300]) << 8 | bytes[301]);
  state.r3 = fdref; closeFile(globals, &state);
  state = {}; state.r4 = wd; setVol(globals, &state);
  require(state.r3 == 0 && globals->classixDefaultDirectory == selected_directory,
      "SetVol accepts SFReply working directory");
  state = {}; state.r4 = base + 300; getVol(globals, &state);
  require(static_cast<int16_t>(uint16_t(bytes[300]) << 8 | bytes[301]) == wd,
      "GetVol preserves working directory");
  mode = 4; run(true);
  require(step == 1 && bytes[64] == 1 && bytes[70] == 0xff && bytes[71] == 0x9c &&
      get32(bytes + 72) == selected_directory && bytes[76] == 4 &&
      !std::memcmp(bytes + 77, "Caf\x8e", 4) && bytes[152] == 0xa5,
      "StandardFileReply FSSpec offsets and boundary");
  mode = 6; run(true, -1);
  require(step == 1 && bytes[64] == 1 && get32(bytes + 66) == 0x4e4f5045,
      "minus-one type count displays files of any Finder type");
  mode = 1; run(false);
  require(bytes[64] == 0 && bytes[65] == 0 && get32(bytes + 66) == 0,
      "cancel clears good, copy, and stale type");
  mode = 2; run(true, 0);
  auto* code = allocator.Allocate(Common::AllocationDetails("Instantiable section filter", 8), 8);
  put32(code, 0x38600001); put32(code + 4, 0x4e800020);
  run(true, 1, allocator.ToIntPtr(code));
  require(step == 1 && bytes[64] == 0, "PPC file-filter callback excludes files");
  // Return the low byte of Finder type XOR 'T': the catalog's TEST type accepts.
  auto* accepting = allocator.Allocate(
      Common::AllocationDetails("Instantiable section catalog filter", 12), 12);
  put32(accepting, 0x80630020); put32(accepting + 4, 0x68630054);
  put32(accepting + 8, 0x4e800020);
  mode = 4; run(true, 1, allocator.ToIntPtr(accepting));
  require(step == 1 && bytes[64] == 1, "filter receives real CInfoPBRec Finder info");
  run_native(false, true, std::string(rootAbsolute) + "/Pilots/Caf\xc3\xa9",
             1, allocator.ToIntPtr(accepting));
  require(step == 1 && bytes[64] == 1, "native open runs an accepting PPC file filter");
  run_native(false, true, std::string(rootAbsolute) + "/Pilots/Caf\xc3\xa9",
             1, allocator.ToIntPtr(code));
  require(step == 2 && native_error && bytes[64] == 0,
      "native open reports a rejecting PPC file filter");
  mode = 1; run(true, 5);
  require(step == 0 && bytes[64] == 0, "invalid type count cancels without UI");
  run(true, 1, 0xffffffff);
  require(step == 0 && bytes[64] == 0, "bad callback cancels safely");
  state = {}; state.r3 = 0x00640050; state.r4 = base; state.r6 = 1;
  state.r7 = base + 16; state.r8 = 0xffffffff; state.r9 = base + 64;
  std::memset(bytes + 64, 0xa5, 74);
  legacy(globals, &state);
  require(bytes[64] == 0, "unsupported dialog hook cancels instead of being ignored");
  mode = 5; run(true);
  require(step == 2 && bytes[64] == 0, "up navigation and cancellation");
  globals->classixStandardFileDirectory = selected_directory;
  mode = 3; run(false);
  require(step == 2 && bytes[64] == 0, "selection revalidated against symlink replacement");
  const passwd* user = getpwuid(getuid());
  if (user && user->pw_dir) {
    globals->classixApplicationDirectory = std::string(user->pw_dir) + "/Library";
    std::vector<ClassixFileChoice> entries;
    require(classix_file_choices(globals, 3, open_root, entries) == -54 && entries.empty(),
        "host private Library is denied before enumeration");
    globals->classixApplicationDirectory = std::string(user->pw_dir) + "/.ssh";
    require(classix_file_choices(globals, 3, open_root, entries) == -54 && entries.empty(),
        "host home dot directories are denied before enumeration");
  }
  globals->classixApplicationDirectory = fixture + "/Linked/Container";
  std::vector<ClassixFileChoice> privateEntries;
  require(classix_file_choices(globals, 3, open_root, privateEntries) == -54 &&
      privateEntries.empty(), "physical private folder behind a symlink ancestor is denied");
  const int privateDirectory = classix_open_directory(globals, 3, open_root);
  require(privateDirectory < 0, "all file-manager callers enforce physical home privacy");
  if (privateDirectory >= 0) close(privateDirectory);
  globals->classixStandardFileDirectory = 3;
  mode = 1; run(true);
  require(step == 1 && bytes[64] == 0,
      "private initial folder falls back only to confined Classic documents");
  int original = open((root + "/Pilots/Wrong").c_str(), O_RDONLY);
  char preserved[8]{};
  require(original >= 0 && read(original, preserved, 8) == 8 &&
      !std::memcmp(preserved, "original", 8), "choosing never modifies file data");
  if (original >= 0) close(original);
  allocator.Deallocate(accepting); allocator.Deallocate(code); allocator.Deallocate(bytes);
  unload(globals);
  dlclose(library);
  return failed ? 1 : 0;
}
