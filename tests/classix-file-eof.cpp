#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace {
bool check(bool value, const char* message) {
  if (!value) std::fprintf(stderr, "GetEOF: %s\n", message);
  return value;
}

struct Fixture {
  std::string root, cocaine, volume, file, link, application, pilot;
  bool create() {
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd))) return false;
    root = std::string(cwd) + "/.classix-eof-" + std::to_string(getpid());
    if (mkdir(root.c_str(), 0700)) { root.clear(); return false; }
    cocaine = root + "/.cocaine";
    volume = cocaine + "/classix";
    file = volume + "/File";
    link = volume + "/Link";
    if (mkdir(cocaine.c_str(), 0700) || mkdir(volume.c_str(), 0700)) return false;
    char temp[] = "/tmp/cocaine-classix-save-XXXXXX";
    char* app = mkdtemp(temp);
    if (!app) return false;
    application = app;
    pilot = application + "/Pilot";
    const int pilot_fd = open(pilot.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (pilot_fd < 0) return false;
    close(pilot_fd);
    const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return false;
    const bool success = ftruncate(fd, 12) == 0;
    close(fd);
    return success && symlink(file.c_str(), link.c_str()) == 0 &&
           setenv("COCAINE_SYSROOT", root.c_str(), 1) == 0;
  }
  ~Fixture() {
    if (!pilot.empty()) unlink(pilot.c_str());
    if (!application.empty()) rmdir(application.c_str());
    if (!link.empty()) unlink(link.c_str());
    if (!file.empty()) unlink(file.c_str());
    if (!volume.empty()) rmdir(volume.c_str());
    if (!cocaine.empty()) rmdir(cocaine.c_str());
    if (!root.empty()) rmdir(root.c_str());
  }
};
}

int main(int argc, char** argv) {
  if (argc != 2 && argc != 4) return 1;
  Fixture fixture;
  if (!fixture.create()) return 1;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) { std::fprintf(stderr, "%s\n", dlerror()); return 1; }
  if (argc == 4) {
    using Configure = void (*)(const char*, const char*);
    auto configure = reinterpret_cast<Configure>(dlsym(library, "classix_configure_filesystem"));
    if (!configure) return 1;
    configure(argv[2], argv[3]);
  }
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Unload = void (*)(InterfaceLib::Globals*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto open_file = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_HOpen"));
  auto close_file = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSClose"));
  auto get_eof = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetEOF"));
  auto get_pos = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetFPos"));
  auto set_pos = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetFPos"));
  auto fs_read = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSRead"));
  auto fs_write = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSWrite"));
  auto set_eof = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetEOF"));
  auto delete_file = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSpDelete"));
  if (!load || !unload || !open_file || !close_file || !get_eof || !get_pos || !set_pos ||
      !fs_read || !fs_write || !set_eof || !delete_file) return 1;
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) return 1;
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  auto* globals = load(&allocator, &managers);
  auto& alloc = static_cast<Common::Allocator&>(allocator);
  auto* name = alloc.Allocate("file name", 32);
  auto* output = alloc.Allocate("file reference and length", 4);
  auto* word = reinterpret_cast<Common::UInt32*>(output);
  const uint32_t output_address = allocator.ToIntPtr(output);
  PPCVM::MachineState state{};
  auto hopen = [&](const char* text, int permission = 1, uint32_t directory = 2) {
    name[0] = std::strlen(text);
    std::memcpy(name + 1, text, name[0]);
    state = {};
    state.r3 = static_cast<uint32_t>(-100);
    state.r4 = directory;
    state.r5 = allocator.ToIntPtr(name);
    state.r6 = permission;
    state.r7 = output_address;
    open_file(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  auto eof = [&](int16_t reference, uint32_t destination) {
    state = {};
    state.r3 = static_cast<uint32_t>(static_cast<int32_t>(reference));
    state.r4 = destination;
    get_eof(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  auto position = [&](int16_t reference, uint32_t destination) {
    state = {};
    state.r3 = static_cast<uint32_t>(static_cast<int32_t>(reference));
    state.r4 = destination;
    get_pos(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  auto seek = [&](int16_t reference, uint16_t mode, int32_t offset) {
    state = {};
    state.r3 = static_cast<uint32_t>(static_cast<int32_t>(reference));
    state.r4 = mode;
    state.r5 = static_cast<uint32_t>(offset);
    set_pos(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  bool ok = check(hopen("Link") == 0, "HOpen follows a file symlink");
  state.r3 = static_cast<uint32_t>(static_cast<int32_t>(
      reinterpret_cast<Common::SInt16*>(output)->Get()));
  close_file(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == 0, "close symlinked file");
  ok &= check(hopen("File") == 0, "HOpen data fork");
  if (argc == 4)
    ok &= check(globals->classixOpenFiles.back().remote != nullptr,
                "HOpen attaches the Leopard filesystem service");
  const int16_t reference = reinterpret_cast<Common::SInt16*>(output)->Get();
  ok &= check(reference == -2 && eof(reference, output_address) == 0 &&
                  word->Get() == 12, "HOpen negative refnum and data length");
  ok &= check(position(reference, output_address) == 0 && word->Get() == 0 &&
                  seek(reference, 1, 6) == 0 &&
                  position(reference, output_address) == 0 && word->Get() == 6,
              "GetFPos and SetFPos from start on read-only fork");
  ok &= check(seek(reference, 3, -3) == 0 && position(reference, output_address) == 0 &&
                  word->Get() == 3 && seek(reference, 2, -2) == 0 &&
                  position(reference, output_address) == 0 && word->Get() == 10,
              "signed offsets relative to mark and logical EOF");
  ok &= check(seek(reference, 0, INT32_MIN) == 0 &&
                  position(reference, output_address) == 0 && word->Get() == 10,
              "fsAtMark ignores the offset");
  ok &= check(seek(reference, 1, -1) == -40 &&
                  position(reference, output_address) == 0 && word->Get() == 10 &&
                  seek(reference, 3, INT32_MIN) == -40 &&
                  position(reference, output_address) == 0 && word->Get() == 10,
              "before-start offsets return posErr without changing the mark");
  ok &= check(seek(reference, 1, 20) == -39 && position(reference, output_address) == 0 &&
                  word->Get() == 12 && seek(reference, 2, 1) == -39 &&
                  position(reference, output_address) == 0 && word->Get() == 12,
              "past EOF returns eofErr and moves mark to EOF");
  ok &= check(seek(reference, 4, 0) == -50 && seek(123, 1, 0) == -51 &&
                  position(reference, 0) == -50 && position(reference, 0xffffffff) == -50,
              "invalid modes, references and output pointers");
  word->Set(0x12345678);
  ok &= check(position(123, output_address) == -51 && word->Get() == 0x12345678,
              "bad GetFPos reference preserves output");
  word->Set(0x12345678);
  ok &= check(eof(123, output_address) == -51 && word->Get() == 0x12345678,
              "unknown reference returns rfNumErr and preserves output");
  ok &= check(eof(reference, 0) == -50 && eof(reference, 0xffffffff) == -50,
              "invalid output pointers return paramErr");
  const int fd = open(fixture.file.c_str(), O_RDWR);
  ok &= check(fd >= 0, "open host fixture");
  if (fd >= 0) {
    const int guest_fd = *globals->classixOpenFiles.back().descriptor;
    ok &= check(lseek(guest_fd, 5, SEEK_SET) == 5 && eof(reference, output_address) == 0 &&
                    lseek(guest_fd, 0, SEEK_CUR) == 5, "GetEOF preserves file position");
    ok &= check(ftruncate(fd, 0) == 0 && eof(reference, output_address) == 0 &&
                    word->Get() == 0, "empty data fork");
    ok &= check(ftruncate(fd, 37) == 0 && eof(reference, output_address) == 0 &&
                    word->Get() == 37, "length reflects changes to the open file");
    ok &= check(ftruncate(fd, INT32_MAX) == 0 && eof(reference, output_address) == 0 &&
                    word->Get() == INT32_MAX, "maximum Classic signed length");
    ok &= check(seek(reference, 2, 0) == 0 &&
                    seek(reference, 3, INT32_MAX) == -39 &&
                    position(reference, output_address) == 0 && word->Get() == INT32_MAX,
                "overflowing relative offsets clamp at maximum representable EOF");
    word->Set(0x12345678);
    ok &= check(ftruncate(fd, static_cast<off_t>(INT32_MAX) + 1) == 0 &&
                    eof(reference, output_address) == -36 && word->Get() == 0x12345678,
                "unrepresentable length returns ioErr and preserves output");
    auto resource_file = globals->classixOpenFiles.back();
    resource_file.reference = -123;
    resource_file.resource_fork = true;
    globals->classixOpenFiles.push_back(resource_file);
    ok &= check(eof(-123, output_address) == 0 && word->Get() == 0,
                "absent resource fork has zero length");
    const char resource[] = "resource";
    ok &= check(fsetxattr(fd, "com.apple.ResourceFork", resource, sizeof(resource), 0, 0) == 0 &&
                    eof(-123, output_address) == 0 && word->Get() == sizeof(resource),
                "resource fork length is independent of data fork");
    ok &= check(seek(-123, 1, 3) == 0 && position(-123, output_address) == 0 &&
                    word->Get() == 3 && lseek(guest_fd, 0, SEEK_CUR) == INT32_MAX,
                "resource fork mark is independent of data descriptor");
    globals->classixOpenFiles.pop_back();
    close(fd);
  }
  state.r3 = static_cast<uint32_t>(static_cast<int32_t>(reference));
  close_file(globals, &state);
  ok &= check(state.r3 == 0 && eof(reference, output_address) == -51 &&
                  position(reference, output_address) == -51 &&
                  seek(reference, 1, 0) == -51,
              "closed reference returns rfNumErr");
  auto* count = alloc.Allocate("file transfer count", 4);
  auto* data = alloc.Allocate("file transfer data", 16);
  auto* count_word = reinterpret_cast<Common::SInt32*>(count);
  const uint32_t count_address = allocator.ToIntPtr(count);
  const uint32_t data_address = allocator.ToIntPtr(data);
  auto io = [&](Call call, int16_t ref, int32_t size, uint32_t buffer) {
    count_word->Set(size);
    state = {};
    state.r3 = static_cast<uint32_t>(static_cast<int32_t>(ref));
    state.r4 = count_address;
    state.r5 = buffer;
    call(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  auto close_ref = [&](int16_t ref) {
    state = {};
    state.r3 = static_cast<uint32_t>(static_cast<int32_t>(ref));
    close_file(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  auto ref = [&]() { return reinterpret_cast<Common::SInt16*>(output)->Get(); };
  auto truncate = [&](int16_t r, int32_t size) {
    state = {};
    state.r3 = static_cast<uint32_t>(static_cast<int32_t>(r));
    state.r4 = static_cast<uint32_t>(size);
    set_eof(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  ok &= check(hopen("Link", 3) == 0 && close_ref(ref()) == 0,
              "writable HOpen follows a file symlink");
  globals->classixApplicationDirectory = fixture.volume;
  ok &= check(hopen("File", 3, 3) == -54, "application access cannot write the system root");
  globals->classixApplicationDirectory = fixture.application;
  ok &= check(hopen("Pilot", 3, 3) == 0, "open application-relative save for writing");
  int16_t pilot_ref = ref();
  std::memcpy(data, "saved", 5);
  ok &= check(io(fs_write, pilot_ref, 5, data_address) == 0 && close_ref(pilot_ref) == 0 &&
                  hopen("Pilot", 1, 3) == 0, "write and reopen application-relative save");
  pilot_ref = ref();
  std::memset(data, 0, 5);
  ok &= check(io(fs_read, pilot_ref, 5, data_address) == 0 &&
                  std::memcmp(data, "saved", 5) == 0 && close_ref(pilot_ref) == 0,
              "application-relative save persists across close and reopen");
  char persisted_pilot[5]{};
  const int pilot_host = open(fixture.pilot.c_str(), O_RDONLY);
  ok &= check(pilot_host >= 0 &&
                  read(pilot_host, persisted_pilot, sizeof(persisted_pilot)) == sizeof(persisted_pilot) &&
                  std::memcmp(persisted_pilot, "saved", sizeof(persisted_pilot)) == 0,
              "application-relative save persists in the host file");
  if (pilot_host >= 0) close(pilot_host);
  ok &= check(hopen("File", 1) == 0, "reopen read-only");
  int16_t ro = ref();
  ok &= check(io(fs_write, ro, 1, data_address) == -61 && truncate(ro, 0) == -61,
              "read-only fork rejects writes and truncation");
  ok &= check(close_ref(ro) == 0, "close read-only fork");
  const std::string hardlink = fixture.volume + "/HardLink";
  ok &= check(link(fixture.file.c_str(), hardlink.c_str()) == 0 &&
                  hopen("HardLink", 3) == -54, "writable HOpen rejects hard links");
  unlink(hardlink.c_str());
  ok &= check(hopen("File", 3) == 0, "open read-write fork");
  int16_t rw = ref();
  ok &= check(link(fixture.file.c_str(), hardlink.c_str()) == 0 &&
                  io(fs_write, rw, 1, data_address) == -54 && truncate(rw, 0) == -54,
              "new hard links prevent writes through an already open descriptor");
  unlink(hardlink.c_str());
  ok &= check(hopen("File", 3) == -49, "exclusive write opens conflict");
  ok &= check(hopen("File", 0) == 0, "current permission falls back to read-only");
  ro = ref();
  ok &= check(io(fs_write, ro, 1, data_address) == -61 && close_ref(ro) == 0,
              "fallback fork cannot write");
  ok &= check(truncate(rw, 0) == 0, "truncate read-write fork");
  std::memcpy(data, "prefs", 5);
  ok &= check(io(fs_write, rw, 5, data_address) == 0 && count_word->Get() == 5 &&
                  eof(rw, output_address) == 0 && word->Get() == 5,
              "FSWrite updates the fork and GetEOF");
  if (argc == 4) {
    char persisted[5]{};
    const int host = open(fixture.file.c_str(), O_RDONLY);
    ok &= check(host >= 0 && read(host, persisted, sizeof(persisted)) == sizeof(persisted) &&
                    std::memcmp(persisted, "prefs", sizeof(persisted)) == 0,
                "Leopard-backed Classix write is visible through the host filesystem");
    if (host >= 0) close(host);
  }
  ok &= check(position(rw, output_address) == 0 && word->Get() == 5 &&
                  seek(rw, 1, 1) == 0 && io(fs_write, rw, 1, data_address) == 0 &&
                  position(rw, output_address) == 0 && word->Get() == 2,
              "FSWrite and SetFPos share the same mark");
  ok &= check(seek(rw, 2, 0) == 0, "position mark at EOF");
  ok &= check(truncate(rw, 2) == 0 &&
                  lseek(*globals->classixOpenFiles.back().descriptor, 0, SEEK_CUR) == 2,
              "SetEOF truncates and clips the mark");
  ok &= check(truncate(rw, -1) == -50 && io(fs_write, rw, -1, data_address) == -50,
              "negative lengths and counts return paramErr");
  ok &= check(io(fs_write, rw, 1, 0xffffffff) == -50 &&
                  eof(rw, output_address) == 0 && word->Get() == 2,
              "invalid write buffers cannot change the file");
  ok &= check(close_ref(rw) == 0 && hopen("File", 1) == 0, "reopen persisted fork");
  ro = ref();
  std::memset(data, 0, 16);
  ok &= check(seek(ro, 1, 1) == 0 && io(fs_read, ro, 1, data_address) == 0 &&
                  position(ro, output_address) == 0 && word->Get() == 2,
              "FSRead advances the position set by SetFPos");
  ok &= check(seek(ro, 1, 0) == 0, "rewind read-only fork");
  ok &= check(io(fs_read, ro, 8, data_address) == -39 && count_word->Get() == 2 &&
                  std::memcmp(data, "pp", 2) == 0, "FSRead returns partial data and eofErr");
  ok &= check(close_ref(ro) == 0 && hopen("File", 2) == 0, "open write-only fork");
  const int16_t wo = ref();
  if (argc == 4)
    ok &= check(globals->classixOpenFiles.back().remote != nullptr,
                "write-only fork attaches the Leopard filesystem service");
  ok &= check(io(fs_read, wo, 1, data_address) == -54 &&
                  io(fs_write, wo, 1, data_address) == 0 && close_ref(wo) == 0,
              "write-only fork rejects reads but accepts writes");
  ok &= check(hopen("File", 4) == 0, "open shared-write fork");
  const int16_t shared1 = ref();
  ok &= check(hopen("File", 4) == 0, "second shared-write fork");
  const int16_t shared2 = ref();
  ok &= check(seek(shared1, 1, 1) == 0 &&
                  position(shared2, output_address) == 0 && word->Get() == 0,
              "separate opens retain independent marks");
  ok &= check(io(fs_write, shared1, 1, data_address) == 0 &&
                  io(fs_write, shared2, 1, data_address) == 0 &&
                  hopen("File", 3) == -49 && close_ref(shared2) == 0 &&
                  close_ref(shared1) == 0, "shared writers conflict with exclusive writer");
  ok &= check(hopen("File", 0) == 0, "open current permission");
  const int16_t current = ref();
  ok &= check(io(fs_write, current, 1, data_address) == 0 && close_ref(current) == 0,
              "current permission grants writable access when available");
  ok &= check(hopen("File", 5) == -50, "invalid open permission");
  auto* spec = alloc.Allocate("delete FSSpec", 38);
  const uint32_t spec_address = allocator.ToIntPtr(spec);
  auto remove_spec = [&](int16_t volume, uint32_t dir, const char* text) {
    std::memset(spec, 0, 38);
    spec[0] = static_cast<uint16_t>(volume) >> 8;
    spec[1] = static_cast<uint16_t>(volume);
    spec[2] = dir >> 24; spec[3] = dir >> 16;
    spec[4] = dir >> 8; spec[5] = dir;
    spec[6] = std::strlen(text);
    std::memcpy(spec + 7, text, spec[6]);
    state = {};
    state.r3 = spec_address;
    delete_file(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  state = {};
  delete_file(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == -50 &&
                  remove_spec(-99, 2, "File") == -35 &&
                  remove_spec(-100, 99999, "File") == -120 &&
                  remove_spec(-100, 99999, "") == -120 &&
                  remove_spec(-100, 2, "") == -54 &&
                  remove_spec(-100, 2, "Missing") == -43 &&
                  remove_spec(-100, 2, "..") == -37 &&
                  remove_spec(-100, 2, "a/b") == -37,
              "FSpDelete validates pointers, volume, directory and filename");
  globals->classixDirectories.emplace(9002, std::make_pair(2, "Vanished"));
  ok &= check(remove_spec(-100, 9002, "File") == -120 &&
                  remove_spec(-100, 9002, "") == -120,
              "a vanished parent directory returns dirNFErr");
  globals->classixDirectories.erase(9002);
  globals->classixDirectories.emplace(9003, std::make_pair(2, "File"));
  ok &= check(remove_spec(-100, 9003, "") == -120 &&
                  access(fixture.file.c_str(), F_OK) == 0,
              "stale directory ID cannot delete a replacement file");
  globals->classixDirectories.erase(9003);
  struct stat link_status{};
  ok &= check(remove_spec(-100, 2, "Link") == 0 &&
                  lstat(fixture.link.c_str(), &link_status) < 0 &&
                  access(fixture.file.c_str(), F_OK) == 0,
              "FSpDelete removes a symlink without deleting its target");
  const std::string pipe = fixture.volume + "/Pipe";
  ok &= check(mkfifo(pipe.c_str(), 0600) == 0 &&
                  remove_spec(-100, 2, "Pipe") == -54 &&
                  lstat(pipe.c_str(), &link_status) == 0 && S_ISFIFO(link_status.st_mode),
              "FSpDelete refuses special files");
  unlink(pipe.c_str());
  const std::string locked = fixture.volume + "/Locked";
  const int locked_fd = open(locked.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  ok &= check(locked_fd >= 0, "create locked-file fixture");
  if (locked_fd >= 0) {
    if (fchflags(locked_fd, UF_IMMUTABLE) == 0) {
      ok &= check(remove_spec(-100, 2, "Locked") == -45 &&
                      access(locked.c_str(), F_OK) == 0,
                  "locked file returns fLckdErr");
      ok &= check(fchflags(locked_fd, 0) == 0, "unlock fixture");
    }
    close(locked_fd);
  }
  unlink(locked.c_str());
  const std::string outside = fixture.root + "/Outside";
  int outside_fd = open(outside.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  ok &= check(outside_fd >= 0, "create synthetic host file");
  if (outside_fd >= 0) close(outside_fd);
  globals->classixApplicationDirectory = fixture.root;
  ok &= check(remove_spec(-100, 3, "Outside") == -54 &&
                  access(outside.c_str(), F_OK) == 0,
              "FSpDelete cannot delete application-relative host files");
  const std::string outside_link = fixture.volume + "/OutsideLink";
  ok &= check(link(outside.c_str(), outside_link.c_str()) == 0 &&
                  remove_spec(-100, 2, "OutsideLink") == -54 &&
                  access(outside.c_str(), F_OK) == 0 &&
                  access(outside_link.c_str(), F_OK) == 0,
              "FSpDelete refuses hard links to host files");
  const std::string outside_dir_link = fixture.volume + "/OutsideDir";
  ok &= check(symlink(fixture.root.c_str(), outside_dir_link.c_str()) == 0,
              "create directory symlink fixture");
  globals->classixDirectories.emplace(9001, std::make_pair(2, "OutsideDir"));
  const int32_t linked_result = remove_spec(-100, 9001, "Outside");
  ok &= check((linked_result == -54 || linked_result == -120) &&
                  access(outside.c_str(), F_OK) == 0,
              "FSpDelete refuses symlinked parent directories");
  globals->classixDirectories.erase(9001);
  unlink(outside_dir_link.c_str());
  unlink(outside_link.c_str());
  unlink(outside.c_str());

  const std::string roman_file = fixture.volume + "/Caf\xc3\xa9";
  const int roman_fd = open(roman_file.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  ok &= check(roman_fd >= 0, "create MacRoman filename fixture");
  if (roman_fd >= 0) close(roman_fd);
  ok &= check(remove_spec(-100, 2, "Caf\x8e") == 0 &&
                  access(roman_file.c_str(), F_OK) != 0,
              "FSpDelete converts MacRoman names");
  unlink(roman_file.c_str());

  ok &= check(hopen("File", 1) == 0, "open file before deletion");
  const int16_t busy = ref();
  ok &= check(remove_spec(-100, 2, "File") == -47 &&
                  access(fixture.file.c_str(), F_OK) == 0,
              "open data fork prevents deletion");
  if (!globals->classixOpenFiles.empty()) {
    auto resource_file = globals->classixOpenFiles.back();
    resource_file.reference = -123;
    resource_file.resource_fork = true;
    globals->classixOpenFiles.push_back(resource_file);
    ok &= check(close_ref(busy) == 0 && remove_spec(-100, 2, "File") == -47,
                "open resource fork prevents deletion");
    globals->classixOpenFiles.pop_back();
  } else {
    ok = false;
  }
  ok &= check(remove_spec(-100, 2, "File") == 0 &&
                  access(fixture.file.c_str(), F_OK) != 0,
              "FSpDelete removes data and resource forks together");

  const std::string folder = fixture.volume + "/Folder";
  const std::string child = folder + "/Child";
  ok &= check(mkdir(folder.c_str(), 0700) == 0, "create synthetic directory");
  int child_fd = open(child.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  ok &= check(child_fd >= 0, "create synthetic directory child");
  if (child_fd >= 0) close(child_fd);
  constexpr uint32_t folder_id = 9000;
  globals->classixDirectories.emplace(folder_id, std::make_pair(2, "Folder"));
  ok &= check(remove_spec(-100, 2, "Folder") == -47 &&
                  remove_spec(-100, folder_id, "") == -47 &&
                  access(child.c_str(), F_OK) == 0,
              "nonempty directory returns fBsyErr");
  ok &= check(remove_spec(-100, folder_id, "Child") == 0,
              "delete a file in a mapped guest directory");
  globals->classixDefaultDirectory = folder_id;
  ok &= check(remove_spec(-100, 2, "Folder") == -47 &&
                  remove_spec(-100, folder_id, "") == -47,
              "current working directory cannot be deleted");
  globals->classixDefaultDirectory = 2;
  ok &= check(remove_spec(-100, folder_id, "") == 0 &&
                  globals->classixDirectories.count(folder_id) == 0 &&
                  remove_spec(-100, folder_id, "Child") == -120,
              "empty directory deletion invalidates its directory ID");
  unlink(child.c_str());
  rmdir(folder.c_str());
  alloc.Deallocate(spec);
  alloc.Deallocate(count);
  alloc.Deallocate(data);
  alloc.Deallocate(name);
  alloc.Deallocate(output);
  unload(globals);
  dlclose(library);
  return ok ? 0 : 1;
}
