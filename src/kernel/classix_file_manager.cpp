#include "kernel/classix_file_manager.h"
#include "kernel/classix_filesystem_client.h"

#include "InterfaceLib.h"

#include <CoreFoundation/CoreFoundation.h>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <strings.h>
#include <stdexcept>
#include <sys/attr.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <limits>
#include <new>
#include <vector>

namespace {
constexpr uint32_t kHostRoot = 0x7ffffffe;

int16_t file_error(int error) {
  switch (error) {
    case ENOENT: return -43;
    case ENOTDIR: return -120;
    case EEXIST: return -48;
    case EINVAL: return -50;
    case ENOSPC: return -34;
    case EROFS: return -44;
    case ELOOP:
    case EACCES:
    case EPERM: return -54;
    case EMFILE:
    case ENFILE: return -42;
    default: return -36;
  }
}

int16_t finder_info(int fd, uint8_t (&finder)[32]) {
  std::vector<uint8_t> bytes;
  bool configured = false;
  const int16_t error = classix_remote_finder_info(fd, bytes, configured);
  if (configured) {
    if (error == -39) return 0;
    if (error) return error;
    if (bytes.size() != sizeof(finder)) return -36;
    std::copy(bytes.begin(), bytes.end(), finder);
    return 0;
  }
  const ssize_t size = ::fgetxattr(fd, "com.apple.FinderInfo", finder, sizeof(finder), 0, 0);
  if (size < 0) return errno == ENOATTR ? 0 : file_error(errno);
  return size == sizeof(finder) ? 0 : -36;
}

bool private_home_path(const std::string& path) {
  const passwd* user = getpwuid(getuid());
  if (!user || !user->pw_dir) return true;
  char home[PATH_MAX];
  if (!realpath(user->pw_dir, home)) return true;
  const std::string prefix = std::string(home) + "/";
  if (path.compare(0, prefix.size(), prefix) != 0) return false;
  const std::string first = path.substr(prefix.size(), path.find('/', prefix.size()) - prefix.size());
  return strcasecmp(first.c_str(), "Library") == 0 ||
      (first.size() > 1 && first[0] == '.');
}

uint32_t directory_id(InterfaceLib::Globals* globals, uint32_t root, const std::string& path) {
  if (path.empty()) return root;
  CFStringRef input = CFStringCreateWithBytes(nullptr,
      reinterpret_cast<const UInt8*>(path.data()), path.size(), kCFStringEncodingUTF8, false);
  if (!input) throw std::runtime_error("Invalid Classix directory path encoding");
  CFMutableStringRef normalized = CFStringCreateMutableCopy(nullptr, 0, input);
  CFRelease(input);
  if (!normalized) throw std::runtime_error("Cannot normalize Classix directory path");
  CFStringNormalize(normalized, kCFStringNormalizationFormC);
  const CFIndex size = CFStringGetMaximumSizeForEncoding(CFStringGetLength(normalized),
                                                         kCFStringEncodingUTF8) + 1;
  std::vector<char> bytes(static_cast<size_t>(size));
  const bool converted = CFStringGetCString(normalized, bytes.data(), size, kCFStringEncodingUTF8);
  CFRelease(normalized);
  if (!converted) throw std::runtime_error("Cannot normalize Classix directory path");
  const std::string canonical(bytes.data());
  for (const auto& entry : globals->classixDirectories)
    if (entry.second.first == root && entry.second.second == canonical) return entry.first;
  if (globals->classixNextDirectoryID >= kHostRoot)
    throw std::runtime_error("Classix directory ID space exhausted");
  const uint32_t id = globals->classixNextDirectoryID++;
  globals->classixDirectories.emplace(id, std::make_pair(root, canonical));
  return id;
}

bool directory_location(InterfaceLib::Globals* globals, uint32_t directory,
                        uint32_t& root, std::string& path) {
  if (directory == 0) directory = globals->classixDefaultDirectory;
  if (directory == 2 || directory == 3 || directory == kHostRoot) {
    root = directory;
    path.clear();
    return directory != 3 || !globals->classixApplicationDirectory.empty();
  }
  const auto found = globals->classixDirectories.find(directory);
  if (found == globals->classixDirectories.end()) return false;
  root = found->second.first;
  path = found->second.second;
  return true;
}

bool within_path(const std::string& path, const std::string& base) {
  return path == base || (path.size() > base.size() &&
      path.compare(0, base.size(), base) == 0 &&
      (base == "/" || path[base.size()] == '/'));
}
bool mac_catalog_name(const std::string& name, std::string& result);
}

int classix_check_descriptor(InterfaceLib::Globals* globals, uint32_t directory,
                            int fd, ClassixOpenRoot open_root, bool write) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) { errno = ENOTDIR; return -1; }
  char actual[PATH_MAX];
  if (::fcntl(fd, F_GETPATH, actual) < 0) return -1;
  bool in_documents = false;
  if (root == 2) {
    const int base = open_root();
    if (base < 0) return -1;
    char documents[PATH_MAX];
    const int result = ::fcntl(base, F_GETPATH, documents);
    const int error = errno;
    ::close(base);
    if (result < 0) { errno = error; return -1; }
    in_documents = within_path(actual, documents);
  }
  if (!in_documents && private_home_path(actual)) { errno = EACCES; return -1; }
  const char* configured = std::getenv("COCAINE_SYSROOT");
  if (write && !in_documents && configured && *configured) {
    char sysroot[PATH_MAX];
    if (!realpath(configured, sysroot)) return -1;
    if (within_path(actual, sysroot)) { errno = EACCES; return -1; }
  }
  return 0;
}

int classix_open_item(InterfaceLib::Globals* globals, uint32_t directory, int parent,
                      const std::string& name, int flags, ClassixOpenRoot open_root, bool write) {
  const int fd = ::openat(parent, name.c_str(), flags | O_CLOEXEC);
  if (fd < 0) return -1;
  if (classix_check_descriptor(globals, directory, fd, open_root, write) < 0) {
    const int error = errno;
    ::close(fd);
    errno = error;
    return -1;
  }
  return fd;
}

bool classix_resolve_file_volume(InterfaceLib::Globals* globals, int16_t volume,
                                 uint32_t& directory) {
  if (volume == 0 || volume == -100) return true;
  const auto found = globals->classixWorkingDirectories.find(volume);
  if (found == globals->classixWorkingDirectories.end()) return false;
  if (!directory) directory = found->second;
  return true;
}

int16_t classix_working_directory(InterfaceLib::Globals* globals, uint32_t directory) {
  if (!directory) directory = globals->classixDefaultDirectory;
  if (directory == 2) return -100;
  for (const auto& entry : globals->classixWorkingDirectories)
    if (entry.second == directory) return entry.first;
  for (int reference = -101; reference >= INT16_MIN; --reference) {
    if (globals->classixWorkingDirectories.emplace(static_cast<int16_t>(reference),
                                                   directory).second)
      return static_cast<int16_t>(reference);
  }
  return 0;
}

void classix_get_working_directory_info(InterfaceLib::Globals* globals,
                                        PPCVM::MachineState* state) {
  const uint32_t address = state->r3;
  auto& allocator = globals->allocator;
  uint8_t pb[52];
  if (!address || !allocator.IsGuestMemoryAccessible(address, sizeof(pb)) ||
      !allocator.ReadGuestMemory(address, pb, sizeof(pb))) {
    state->r3 = static_cast<uint32_t>(-50);
    return;
  }
  auto word = [&](size_t offset) { return uint16_t(uint16_t(pb[offset]) << 8 | pb[offset + 1]); };
  uint32_t directory = 0;
  int16_t error = word(26) ? -35 : 0;
  if (!error && !classix_resolve_file_volume(globals, static_cast<int16_t>(word(22)),
                                            directory)) error = -35;
  if (!directory) directory = globals->classixDefaultDirectory;
  const uint32_t name = uint32_t(pb[18]) << 24 | uint32_t(pb[19]) << 16 |
      uint32_t(pb[20]) << 8 | pb[21];
  constexpr uint8_t volume[] = {12, 'M', 'a', 'c', 'i', 'n', 't', 'o', 's', 'h', ' ', 'H', 'D'};
  if (!error && name && (!allocator.IsGuestMemoryAccessible(name, sizeof(volume)) ||
      (uint64_t(name) < uint64_t(address) + sizeof(pb) &&
       uint64_t(name) + sizeof(volume) > address))) error = -50;
  if (!error) {
    std::memset(pb + 28, 0, 4);
    pb[32] = 0xff; pb[33] = 0x9c;
    for (unsigned i = 0; i < 4; ++i) pb[48 + i] = directory >> ((3 - i) * 8);
    if (name) allocator.WriteGuestMemory(name, volume, sizeof(volume));
  }
  pb[16] = static_cast<uint16_t>(error) >> 8; pb[17] = error;
  allocator.WriteGuestMemory(address, pb, sizeof(pb));
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
}

uint32_t classix_parent_directory(InterfaceLib::Globals* globals, uint32_t directory) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) return 0;
  if (relative.empty()) {
    if (root != 3 || globals->classixApplicationDirectory == "/") return root;
    const std::string& path = globals->classixApplicationDirectory;
    const auto slash = path.find_last_of('/');
    return directory_id(globals, kHostRoot, slash == 0 ? "" : path.substr(1, slash - 1));
  }
  const size_t slash = relative.find_last_of('/');
  return directory_id(globals, root, slash == std::string::npos ? "" : relative.substr(0, slash));
}

int16_t classix_read_resource_fork(int fd, std::vector<uint8_t>& bytes) {
  int16_t error = 0;
  auto fork = classix_open_remote_fork(fd, true, 1, error);
  if (error) return error;
  if (!fork) {
    const ssize_t size = ::fgetxattr(fd, "com.apple.ResourceFork", nullptr, 0, 0, 0);
    if (size < 0) return errno == ENOATTR ? -39 : file_error(errno);
    if (!size) return -39;
    bytes.resize(static_cast<size_t>(size));
    const ssize_t read = ::fgetxattr(fd, "com.apple.ResourceFork", bytes.data(),
                                    bytes.size(), 0, 0);
    if (read < 0) return file_error(errno);
    return read == size ? 0 : -199;
  }
  int64_t size = 0;
  error = classix_remote_fork_size(*fork, size);
  if (error) return error;
  if (!size) return -39;
  if (static_cast<uint64_t>(size) > SIZE_MAX) return -36;
  bytes.clear();
  bytes.reserve(static_cast<size_t>(size));
  while (static_cast<int64_t>(bytes.size()) < size) {
    const size_t count = std::min<int64_t>(size - bytes.size(), 1024 * 1024 - 14);
    std::vector<uint8_t> chunk(count);
    uint32_t actual = 0;
    error = classix_remote_fork_transfer(*fork, false, bytes.size(), chunk, actual);
    if (error) return error;
    if (actual != count) return -199;
    bytes.insert(bytes.end(), chunk.begin(), chunk.end());
  }
  return 0;
}

void classix_register_resource_fork(InterfaceLib::Globals* globals, int16_t reference,
                                   uint32_t directory, const std::string& name,
                                   int fd, bool writable, bool shared_write) {
  const int open_error = errno;
  ClassixOpenFile file{reference, directory, 0, writable, shared_write, name, nullptr};
  if (fd < 0) {
    file.metadata_error = file_error(open_error);
  } else {
    const int retained = ::fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (retained < 0) file.metadata_error = file_error(errno);
    else file.descriptor = std::shared_ptr<int>(new int(retained), [](int* value) {
      ::close(*value);
      delete value;
    });
  }
  struct stat status{};
  if (!file.metadata_error) {
    if (::fstat(*file.descriptor, &status) < 0) file.metadata_error = file_error(errno);
    else if (!S_ISREG(status.st_mode)) file.metadata_error = -50;
    else file.file_id = static_cast<uint32_t>(status.st_ino);
  }
  auto& files = globals->classixOpenFiles;
  files.erase(std::remove_if(files.begin(), files.end(), [reference](const ClassixOpenFile& file) {
    return file.reference == reference;
  }), files.end());
  files.push_back(std::move(file));
}

void classix_register_application_fork(InterfaceLib::Globals* globals, int16_t reference,
                                      const std::string& application,
                                      const std::string& resource_path) {
  const size_t slash = application.find_last_of('/');
  const std::string basename = application.substr(slash == std::string::npos ? 0 : slash + 1);
  CFStringRef input = CFStringCreateWithCString(nullptr, basename.c_str(), kCFStringEncodingUTF8);
  uint8_t bytes[31]{};
  CFIndex used = 0;
  bool converted = false;
  if (input) {
    CFMutableStringRef normalized = CFStringCreateMutableCopy(nullptr, 0, input);
    if (normalized) {
      CFStringNormalize(normalized, kCFStringNormalizationFormC);
      const CFIndex length = CFStringGetLength(normalized);
      converted = length > 0 &&
          CFStringGetBytes(normalized, CFRangeMake(0, length),
                           kCFStringEncodingMacRoman, 0, false, bytes, sizeof(bytes), &used) == length;
      CFRelease(normalized);
    }
    CFRelease(input);
  }
  const int fd = ::open(resource_path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  classix_register_resource_fork(globals, reference, 3,
      std::string(reinterpret_cast<char*>(bytes), static_cast<size_t>(used)),
      fd, false, false);
  if (fd >= 0) ::close(fd);
  globals->classixOpenFiles.back().name_error = converted ? 0 : -37;
}

int16_t classix_open_data_fork(InterfaceLib::Globals* globals, uint32_t directory,
                              const std::string& name, uint8_t permission,
                              uint32_t output, ClassixOpenRoot root, bool resource) {
  if (!output || !globals->allocator.IsGuestMemoryAccessible(output, 2)) return -50;
  if (permission > 4) return -50;
  if (!directory) directory = globals->classixDefaultDirectory;
  const int16_t name_error = classix_filename_error(globals, directory, name);
  if (name_error) return name_error;
  uint32_t directory_root;
  std::string relative;
  if (!directory_location(globals, directory, directory_root, relative)) return -120;
  int reference = -2;
  for (; reference >= INT16_MIN; --reference) {
    if (std::none_of(globals->classixOpenFiles.begin(), globals->classixOpenFiles.end(),
                     [reference](const auto& file) { return file.reference == reference; }))
      break;
  }
  if (reference < INT16_MIN) return -42;
  bool writable = permission != 1;
  int dir = writable ? classix_open_writable_directory(globals, directory, root) :
                       classix_open_directory(globals, directory, root);
  if (dir < 0 && permission == 0) {
    writable = false;
    dir = classix_open_directory(globals, directory, root);
  }
  if (dir < 0) return file_error(errno);
  bool readable = permission != 2;
  const int flags = O_NONBLOCK;
  int fd = classix_open_item(globals, directory, dir, name, flags |
      (writable ? (readable ? O_RDWR : O_WRONLY) : O_RDONLY), root, writable);
  if (fd < 0 && permission == 0 && writable) {
    writable = false;
    fd = classix_open_item(globals, directory, dir, name, flags | O_RDONLY, root, false);
  }
  const int error = errno;
  ::close(dir);
  if (fd < 0) return file_error(error);
  struct stat status{};
  if (::fstat(fd, &status) < 0) {
    const int16_t result = file_error(errno);
    ::close(fd);
    return result;
  }
  if (!S_ISREG(status.st_mode) || (writable && status.st_nlink != 1)) {
    const int16_t result = !S_ISREG(status.st_mode) ? -50 : -54;
    ::close(fd);
    return result;
  }
  for (const auto& file : globals->classixOpenFiles) {
    if (file.resource_fork || !file.descriptor || file.resource_stream != resource) continue;
    struct stat other{};
    if (::fstat(*file.descriptor, &other) == 0 &&
        other.st_dev == status.st_dev && other.st_ino == status.st_ino &&
        writable && file.writable && (permission != 4 || !file.shared_write)) {
      if (permission == 0) {
        ::close(fd);
        const int parent = classix_open_directory(globals, directory, root);
        if (parent < 0) return file_error(errno);
        fd = classix_open_item(globals, directory, parent, name, flags | O_RDONLY, root, false);
        const int open_error = errno;
        ::close(parent);
        if (fd < 0) return file_error(open_error);
        writable = false;
        break;
      }
      ::close(fd);
      return -49;
    }
  }
  std::string mac_name;
  if (!mac_catalog_name(name, mac_name)) {
    ::close(fd);
    return -37;
  }
  int16_t remote_error = 0;
  const uint8_t remote_permission = writable ? (readable ? (permission == 4 ? 4 : 3) : 2) : 1;
  auto remote = classix_open_remote_fork(fd, resource, remote_permission, remote_error);
  if (remote_error || (resource && !remote)) {
    ::close(fd);
    return remote_error ? remote_error : -4;
  }
  classix_register_resource_fork(globals, static_cast<int16_t>(reference), directory,
                                 mac_name, fd, writable, permission == 4);
  ::close(fd);
  auto& file = globals->classixOpenFiles.back();
  file.remote = std::move(remote);
  file.resource_fork = false;
  file.resource_stream = resource;
  file.readable = readable;
  if (file.metadata_error) {
    const int16_t error = file.metadata_error;
    globals->classixOpenFiles.pop_back();
    return error;
  }
  globals->allocator.ToPointer<Common::SInt16>(output)->Set(reference);
  return 0;
}

int16_t classix_close_data_fork(InterfaceLib::Globals* globals, int16_t reference) {
  auto& files = globals->classixOpenFiles;
  const auto found = std::find_if(files.begin(), files.end(), [reference](const auto& file) {
    return file.reference == reference && !file.resource_fork;
  });
  if (found == files.end()) return -51;
  if (found->remote) {
    const int16_t error = found->remote->close();
    if (error) return error;
  }
  files.erase(found);
  return 0;
}

int16_t classix_delete_file(InterfaceLib::Globals* globals, uint32_t directory,
                            const std::string& name, ClassixOpenRoot open_root) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) return -120;
  std::string leaf = name;
  const bool self = leaf.empty();
  if (leaf.empty()) {
    if (relative.empty()) return -54;
    const size_t slash = relative.find_last_of('/');
    leaf = slash == std::string::npos ? relative : relative.substr(slash + 1);
    const std::string parent_path = slash == std::string::npos ? "" : relative.substr(0, slash);
    directory = directory_id(globals, root, parent_path);
  }
  if (const int16_t error = classix_writable_filename_error(globals, directory, leaf, open_root)) return error;
  const int parent = classix_open_writable_directory(globals, directory, open_root);
  if (parent < 0) return errno == ENOENT ? -120 : file_error(errno);
  struct stat target{};
  if (::fstatat(parent, leaf.c_str(), &target, AT_SYMLINK_NOFOLLOW) < 0) {
    const int16_t error = self && errno == ENOENT ? -120 : file_error(errno);
    ::close(parent);
    return error;
  }
  const bool is_directory = S_ISDIR(target.st_mode);
  int16_t error = 0;
  if ((!is_directory && !S_ISREG(target.st_mode) && !S_ISLNK(target.st_mode)) ||
      (S_ISREG(target.st_mode) && target.st_nlink != 1))
    error = -54;
  else if (self && !is_directory)
    error = -120;
  else if (target.st_flags & (UF_IMMUTABLE | SF_IMMUTABLE))
    error = -45;
  if (!error && !is_directory) {
    for (const auto& file : globals->classixOpenFiles) {
      if (!file.descriptor) continue;
      struct stat opened{};
      if (::fstat(*file.descriptor, &opened) == 0 &&
          opened.st_dev == target.st_dev && opened.st_ino == target.st_ino) {
        error = -47;
        break;
      }
    }
  }
  std::vector<uint32_t> directory_ids;
  if (!error && is_directory) {
    for (const auto& entry : globals->classixDirectories) {
      if (entry.second.first != root) continue;
      const int fd = classix_open_directory(globals, entry.first, open_root);
      if (fd < 0) continue;
      struct stat opened{};
      const bool same = ::fstat(fd, &opened) == 0 &&
          opened.st_dev == target.st_dev && opened.st_ino == target.st_ino;
      ::close(fd);
      if (same) directory_ids.push_back(entry.first);
    }
    if (std::find(directory_ids.begin(), directory_ids.end(),
                  globals->classixDefaultDirectory) != directory_ids.end())
      error = -47;
  }
  if (!error && ::unlinkat(parent, leaf.c_str(), is_directory ? AT_REMOVEDIR : 0) < 0) {
    const int result = errno;
    error = result == ENOTEMPTY || result == EEXIST || result == EBUSY
        ? -47 : file_error(result);
  }
  ::close(parent);
  if (!error)
    for (const uint32_t id : directory_ids) globals->classixDirectories.erase(id);
  return error;
}

namespace {
ClassixOpenFile* find_open_file(InterfaceLib::Globals* globals, int16_t reference) {
  for (auto& file : globals->classixOpenFiles)
    if (file.reference == reference) return &file;
  return nullptr;
}

int16_t fork_length(const ClassixOpenFile& file, int32_t& length) {
  int64_t value = 0;
  if (!file.resource_fork && file.remote) {
    const int16_t error = classix_remote_fork_size(*file.remote, value);
    if (error) return error;
  } else if (file.resource_fork) {
    const ssize_t size = ::fgetxattr(*file.descriptor, "com.apple.ResourceFork",
                                     nullptr, 0, 0, 0);
    if (size < 0 && errno != ENOATTR) return file_error(errno);
    if (size >= 0) value = size;
  } else {
    struct stat status{};
    if (::fstat(*file.descriptor, &status) < 0) return file_error(errno);
    value = status.st_size;
  }
  if (value < 0 || value > INT32_MAX) return -36;
  length = static_cast<int32_t>(value);
  return 0;
}

int16_t file_position(const ClassixOpenFile& file, int32_t& position) {
  const off_t value = file.resource_fork ? file.resource_position :
      ::lseek(*file.descriptor, 0, SEEK_CUR);
  if (value < 0) return file_error(errno);
  if (value > INT32_MAX) return -36;
  position = static_cast<int32_t>(value);
  return 0;
}
}

void classix_get_eof(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const int16_t reference = static_cast<int16_t>(state->r3);
  const uint32_t output = state->r4;
  auto& allocator = globals->allocator;
  if (!allocator.IsGuestMemoryAccessible(output, 4)) {
    state->r3 = static_cast<uint32_t>(-50);
    return;
  }
  const ClassixOpenFile* file = find_open_file(globals, reference);
  int16_t error = 0;
  int32_t length = 0;
  if (!file) error = -51;
  else if (file->metadata_error) error = file->metadata_error;
  else if (!file->descriptor) error = -51;
  else error = fork_length(*file, length);
  if (!error)
    allocator.ToPointer<Common::SInt32>(output)->Set(length);
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
}

void classix_get_fpos(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto finish = [&](int16_t error) {
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
  };
  if (!globals->allocator.IsGuestMemoryAccessible(state->r4, 4)) return finish(-50);
  const ClassixOpenFile* file = find_open_file(globals, static_cast<int16_t>(state->r3));
  if (!file) return finish(-51);
  if (file->metadata_error) return finish(file->metadata_error);
  if (!file->descriptor) return finish(-51);
  int32_t position = 0;
  const int16_t error = file_position(*file, position);
  if (!error) globals->allocator.ToPointer<Common::SInt32>(state->r4)->Set(position);
  finish(error);
}

void classix_set_fpos(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto finish = [&](int16_t error) {
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
  };
  const uint16_t mode = static_cast<uint16_t>(state->r4);
  if (mode > 3) return finish(-50);
  ClassixOpenFile* file = find_open_file(globals, static_cast<int16_t>(state->r3));
  if (!file) return finish(-51);
  if (file->metadata_error) return finish(file->metadata_error);
  if (!file->descriptor) return finish(-51);
  if (mode == 0) return finish(0);
  int32_t length = 0;
  int16_t error = fork_length(*file, length);
  if (error) return finish(error);
  int32_t base = 0;
  if (mode == 2) base = length;
  else if (mode == 3) {
    error = file_position(*file, base);
    if (error) return finish(error);
  }
  const int64_t target = int64_t{base} + static_cast<int32_t>(state->r5);
  if (target < 0) return finish(-40);
  const int32_t actual = static_cast<int32_t>(std::min<int64_t>(target, length));
  if (file->resource_fork) file->resource_position = actual;
  else if (::lseek(*file->descriptor, actual, SEEK_SET) < 0) return finish(file_error(errno));
  finish(target > length ? -39 : 0);
}

namespace {
int16_t writable_file_error(const ClassixOpenFile& file) {
  if (!file.writable) return -61;
  struct stat status{};
  if (::fstat(*file.descriptor, &status) < 0) return file_error(errno);
  return S_ISREG(status.st_mode) && status.st_nlink == 1 ? 0 : -54;
}
}

void classix_file_io(InterfaceLib::Globals* globals, PPCVM::MachineState* state, bool write) {
  auto finish = [&](int16_t error) {
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
  };
  auto& allocator = globals->allocator;
  const uint32_t count_address = state->r4;
  const uint32_t buffer = state->r5;
  if (!allocator.IsGuestMemoryAccessible(count_address, 4)) return finish(-50);
  auto* count = allocator.ToPointer<Common::SInt32>(count_address);
  const int32_t requested = count->Get();
  if (requested < 0 || (requested && (!buffer ||
      uint64_t{buffer} + static_cast<uint32_t>(requested) > uint64_t{UINT32_MAX} + 1)))
    return finish(-50);
  ClassixOpenFile* file = find_open_file(globals, static_cast<int16_t>(state->r3));
  if (!file) return finish(-51);
  if (file->metadata_error) return finish(file->metadata_error);
  if (!file->descriptor) return finish(-51);
  if (file->resource_fork) return finish(-4);
  if (write) {
    const int16_t error = writable_file_error(*file);
    if (error) return finish(error);
  } else if (!file->readable) return finish(-54);

  std::vector<uint8_t> bytes(std::min<int32_t>(requested, 65536));
  if (requested && !write && !allocator.IsGuestMemoryAccessible(buffer, requested))
    return finish(-50);
  if (write) {
    for (uint32_t offset = 0; offset < static_cast<uint32_t>(requested);) {
      const size_t chunk = std::min<size_t>(bytes.size(), requested - offset);
      if (!allocator.ReadGuestMemory(buffer + offset, bytes.data(), chunk)) return finish(-50);
      offset += chunk;
    }
  }
  const off_t position = ::lseek(*file->descriptor, 0, SEEK_CUR);
  if (position < 0) return finish(file_error(errno));
  if (position > INT32_MAX || int64_t{position} + requested > INT32_MAX)
    return finish(-40);
  int32_t transferred = 0;
  int16_t error = 0;
  while (transferred < requested) {
    const size_t chunk = std::min<size_t>(bytes.size(), requested - transferred);
    if (write && !allocator.ReadGuestMemory(buffer + transferred, bytes.data(), chunk)) {
      error = -50;
      break;
    }
    ssize_t result;
    if (file->remote) {
      std::vector<uint8_t> transfer(bytes.begin(), bytes.begin() + chunk);
      uint32_t actual = 0;
      const int16_t remote_error = classix_remote_fork_transfer(
          *file->remote, write, position + transferred, transfer, actual);
      if (!write && actual) std::copy(transfer.begin(), transfer.end(), bytes.begin());
      result = actual;
      if (result && ::lseek(*file->descriptor, position + transferred + result, SEEK_SET) < 0) {
        error = file_error(errno);
        break;
      }
      if (remote_error && !(remote_error == -39 && !write)) {
        error = remote_error;
        if (result > 0) {
          if (!write && !allocator.WriteGuestMemory(buffer + transferred, bytes.data(), result))
            error = -50;
          else transferred += static_cast<int32_t>(result);
        }
        break;
      }
      if (remote_error == -39 && !write && result > 0) {
        if (!allocator.WriteGuestMemory(buffer + transferred, bytes.data(), result)) {
          error = -50;
          break;
        }
        transferred += static_cast<int32_t>(result);
        error = -39;
        break;
      }
    } else {
      result = write ? ::write(*file->descriptor, bytes.data(), chunk)
                     : ::read(*file->descriptor, bytes.data(), chunk);
    }
    if (result < 0 && errno == EINTR) continue;
    if (result < 0) { error = file_error(errno); break; }
    if (result == 0) { error = write ? -36 : -39; break; }
    if (!write && !allocator.WriteGuestMemory(buffer + transferred, bytes.data(), result)) {
      error = -50;
      break;
    }
    transferred += static_cast<int32_t>(result);
  }
  count->Set(transferred);
  finish(error);
}

void classix_set_eof(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto finish = [&](int16_t error) {
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
  };
  const int32_t length = static_cast<int32_t>(state->r4);
  if (length < 0) return finish(-50);
  ClassixOpenFile* file = find_open_file(globals, static_cast<int16_t>(state->r3));
  if (!file) return finish(-51);
  if (file->metadata_error) return finish(file->metadata_error);
  if (!file->descriptor) return finish(-51);
  if (file->resource_fork) return finish(-4);
  const int16_t error = writable_file_error(*file);
  if (error) return finish(error);
  const int fd = *file->descriptor;
  const off_t position = ::lseek(fd, 0, SEEK_CUR);
  if (position < 0) return finish(file_error(errno));
  if (file->remote) {
    const int16_t remote_error = classix_remote_fork_resize(*file->remote, length);
    if (remote_error) return finish(remote_error);
  } else if (::ftruncate(fd, length) < 0) return finish(file_error(errno));
  if (position > length && ::lseek(fd, length, SEEK_SET) < 0) return finish(file_error(errno));
  finish(0);
}

int16_t classix_read_sound_file(InterfaceLib::Globals* globals, int16_t reference,
                               std::vector<uint8_t>& bytes) {
  const auto& files = globals->classixOpenFiles;
  const auto found = std::find_if(files.begin(), files.end(), [reference](const auto& file) {
    return file.reference == reference;
  });
  if (found == files.end()) return -51;
  if (found->metadata_error) return found->metadata_error;
  if (found->resource_fork) return -208;
  if (!found->descriptor) return -51;
  struct stat status{};
  if (::fstat(*found->descriptor, &status) < 0) return -36;
  int64_t size = status.st_size;
  if (found->remote) {
    const int16_t error = classix_remote_fork_size(*found->remote, size);
    if (error) return error;
  }
  if (!S_ISREG(status.st_mode) || size < 12) return -208;
  if (size > 64 * 1024 * 1024) return -207;
  if (!found->readable) return -36;
  bytes.resize(static_cast<size_t>(size));
  size_t offset = 0;
  while (offset < bytes.size()) {
    if (found->remote) {
      const size_t count = std::min<size_t>(bytes.size() - offset, 65536);
      std::vector<uint8_t> chunk(count);
      uint32_t actual = 0;
      const int16_t error = classix_remote_fork_transfer(
          *found->remote, false, offset, chunk, actual);
      if (error) return error;
      if (!actual) return -39;
      std::copy(chunk.begin(), chunk.end(), bytes.begin() + offset);
      offset += actual;
      continue;
    }
    const ssize_t count = ::pread(*found->descriptor, bytes.data() + offset,
                                   bytes.size() - offset, offset);
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) return -36;
    if (count == 0) return -39;
    offset += static_cast<size_t>(count);
  }
  return 0;
}

void classix_get_fcb_info(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  const uint32_t address = state->r3;
  if (!allocator.IsGuestMemoryAccessible(address, 62)) {
    state->r3 = static_cast<uint32_t>(-50);
    return;
  }
  auto* pb = allocator.ToPointer<uint8_t>(address);
  auto read16 = [&](size_t offset) { return uint16_t(uint16_t(pb[offset]) << 8 | pb[offset + 1]); };
  auto read32 = [&](size_t offset) { return uint32_t(read16(offset)) << 16 | read16(offset + 2); };
  auto write16 = [&](size_t offset, uint16_t value) {
    pb[offset] = value >> 8; pb[offset + 1] = value;
  };
  auto write32 = [&](size_t offset, uint32_t value) {
    write16(offset, value >> 16); write16(offset + 2, value);
  };
  const uint32_t name_address = read32(18);
  const int16_t volume = static_cast<int16_t>(read16(22));
  const int16_t reference = static_cast<int16_t>(read16(24));
  const int16_t index = static_cast<int16_t>(read16(28));
  int16_t error = 0;
  const ClassixOpenFile* selected = nullptr;
  if (index < 0) {
    error = -50;
  } else if (index == 0) {
    for (const auto& file : globals->classixOpenFiles)
      if (file.reference == reference) { selected = &file; break; }
    if (!selected) error = -51;
  } else if (volume != 0 && volume != -100) {
    error = -35;
  } else if (static_cast<size_t>(index) > globals->classixOpenFiles.size()) {
    error = -38;
  } else {
    selected = &globals->classixOpenFiles[static_cast<size_t>(index) - 1];
  }
  uint32_t size = 0;
  if (selected) {
    error = selected->metadata_error;
    if (!error) {
      struct stat status{};
      if (::fstat(*selected->descriptor, &status) < 0) error = file_error(errno);
      else if (!selected->resource_fork) {
        int64_t length = status.st_size;
        if (selected->remote) error = classix_remote_fork_size(*selected->remote, length);
        if (!error && (length < 0 || uint64_t(length) > UINT32_MAX)) error = -36;
        if (!error) size = static_cast<uint32_t>(length);
      } else {
        auto remote = classix_open_remote_fork(*selected->descriptor, true, 1, error);
        int64_t length = 0;
        if (!error && remote) error = classix_remote_fork_size(*remote, length);
        else if (!error) {
          length = ::fgetxattr(*selected->descriptor, "com.apple.ResourceFork",
                               nullptr, 0, 0, 0);
          if (length < 0) error = errno == ENOATTR ? -39 : file_error(errno);
        }
        if (!error && uint64_t(length) > UINT32_MAX) error = -36;
        if (!error) size = static_cast<uint32_t>(length);
      }
    }
    if (!error && name_address) error = selected->name_error;
    if (error) selected = nullptr;
  }
  if (selected && name_address &&
      (!allocator.IsGuestMemoryAccessible(name_address, selected->name.size() + 1) ||
       (uint64_t{name_address} < uint64_t{address} + 62 &&
        uint64_t{name_address} + selected->name.size() + 1 > address))) {
    selected = nullptr;
    error = -50;
  }
  write32(12, 0);
  write16(16, static_cast<uint16_t>(error));
  if (selected) {
    write16(24, static_cast<uint16_t>(selected->reference));
    write32(32, selected->file_id);
    write16(36, (selected->resource_fork || selected->resource_stream ? 0x0200 : 0) | (selected->writable ? 0x0100 : 0) |
        (selected->shared_write ? 0x1000 : 0));
    write16(38, 0);
    write32(40, size);
    write32(44, size);
    write32(48, 0);
    write16(52, static_cast<uint16_t>(-100));
    write32(54, 0);
    write32(58, selected->directory);
    if (name_address) {
      auto* name = allocator.ToPointer<uint8_t>(name_address);
      name[0] = static_cast<uint8_t>(selected->name.size());
      std::memcpy(name + 1, selected->name.data(), selected->name.size());
    }
  }
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
}

void classix_initialize_application_directory(InterfaceLib::Globals* globals,
                                              const std::string& application) {
  char resolved[PATH_MAX];
  if (!realpath(application.c_str(), resolved))
    throw std::runtime_error("Cannot resolve Classix application path: " +
                             std::string(std::strerror(errno)));
  std::string path(resolved);
  const auto slash = path.find_last_of('/');
  if (slash == std::string::npos) throw std::runtime_error("Invalid Classix application path");
  path = slash == 0 ? "/" : path.substr(0, slash);
  if (private_home_path(path)) {
    std::fprintf(stderr, "cocaine: Classix application directory is private to the host\n");
    globals->classixApplicationDirectory.clear();
    globals->classixDefaultDirectory = 3;
    return;
  }
  globals->classixApplicationDirectory = path;
  globals->classixDefaultDirectory = 3;
}

std::string classix_mac_filename(const std::string& name) {
  CFStringRef input = CFStringCreateWithBytes(nullptr,
      reinterpret_cast<const UInt8*>(name.data()), name.size(), kCFStringEncodingMacRoman, false);
  if (!input) throw std::runtime_error("Cannot decode Classic filename");
  const CFIndex size = CFStringGetMaximumSizeForEncoding(CFStringGetLength(input),
                                                         kCFStringEncodingUTF8) + 1;
  std::vector<char> bytes(static_cast<size_t>(size));
  const bool converted = CFStringGetCString(input, bytes.data(), size, kCFStringEncodingUTF8);
  CFRelease(input);
  if (!converted) throw std::runtime_error("Cannot convert Classic filename");
  return std::string(bytes.data());
}

namespace {
bool mac_catalog_name(const std::string& name, std::string& result) {
  CFStringRef input = CFStringCreateWithBytes(nullptr,
      reinterpret_cast<const UInt8*>(name.data()), name.size(), kCFStringEncodingUTF8, false);
  if (!input) return false;
  CFMutableStringRef normalized = CFStringCreateMutableCopy(nullptr, 0, input);
  CFRelease(input);
  if (!normalized) return false;
  CFStringNormalize(normalized, kCFStringNormalizationFormC);
  uint8_t bytes[31];
  CFIndex used = 0;
  const CFIndex length = CFStringGetLength(normalized);
  const bool ok = length > 0 &&
      CFStringGetBytes(normalized, CFRangeMake(0, length), kCFStringEncodingMacRoman,
                       0, false, bytes, sizeof(bytes), &used) == length;
  CFRelease(normalized);
  if (ok) result.assign(reinterpret_cast<char*>(bytes), static_cast<size_t>(used));
  return ok && result.find_first_of(std::string("\0/:", 3)) == std::string::npos;
}

int16_t catalog_entries(int fd, std::vector<std::string>& names,
                         size_t limit = std::numeric_limits<size_t>::max()) {
  bool configured = false;
  const int16_t remote_error = classix_remote_list_directory(fd, names, limit, configured);
  if (configured) {
    if (!remote_error) std::sort(names.begin(), names.end());
    return remote_error;
  }
  const int copy = ::openat(fd, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (copy < 0) return file_error(errno);
  DIR* dir = ::fdopendir(copy);
  if (!dir) {
    const int error = errno;
    ::close(copy);
    return file_error(error);
  }
  errno = 0;
  while (dirent* entry = ::readdir(dir)) {
    if (std::strcmp(entry->d_name, ".") && std::strcmp(entry->d_name, "..")) {
      if (names.size() == limit) {
        ::closedir(dir);
        return -108;
      }
      names.emplace_back(entry->d_name);
    }
    errno = 0;
  }
  const int error = errno;
  ::closedir(dir);
  if (error) return file_error(error);
  std::sort(names.begin(), names.end());
  return 0;
}

bool catalog_date(time_t seconds, uint32_t& result) {
  tm local{};
  if (!::localtime_r(&seconds, &local)) return false;
  const int64_t value = static_cast<int64_t>(seconds) + local.tm_gmtoff + INT64_C(2082844800);
  if (value < 0 || value > UINT32_MAX) return false;
  result = static_cast<uint32_t>(value);
  return true;
}
}

void classix_get_cat_info(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                         ClassixOpenRoot open_root) {
  auto& allocator = globals->allocator;
  const uint32_t address = state->r3;
  if (!allocator.IsGuestMemoryAccessible(address, 108)) {
    state->r3 = static_cast<uint32_t>(-50);
    return;
  }
  auto* pb = allocator.ToPointer<uint8_t>(address);
  auto read16 = [&](size_t offset) { return uint16_t(uint16_t(pb[offset]) << 8 | pb[offset + 1]); };
  auto read32 = [&](size_t offset) { return uint32_t(read16(offset)) << 16 | read16(offset + 2); };
  auto write16 = [&](size_t offset, uint16_t value) {
    pb[offset] = value >> 8; pb[offset + 1] = value;
  };
  auto write32 = [&](size_t offset, uint32_t value) {
    write16(offset, value >> 16); write16(offset + 2, value);
  };
  auto finish = [&](int16_t error) {
    write32(12, 0);
    write16(16, static_cast<uint16_t>(error));
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
  };
  const uint32_t name_address = read32(18);
  const int16_t volume = static_cast<int16_t>(read16(22));
  const int16_t index = static_cast<int16_t>(read16(28));
  uint32_t directory = read32(48);
  if (volume != 0 && volume != -100) return finish(-35);
  if (!directory) directory = globals->classixDefaultDirectory;
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) return finish(-120);
  if (classix_filename_error(globals, directory, "")) return finish(-54);

  std::string host_name;
  if (index == 0 && name_address) {
    uint8_t length;
    if (!allocator.ReadGuestMemory(name_address, &length, 1) ||
        uint64_t{name_address} + 1 + length > uint64_t{UINT32_MAX} + 1)
      return finish(-50);
    std::string name(length, '\0');
    if (!allocator.ReadGuestMemory(name_address + 1, name.data(), length)) return finish(-50);
    if (name.find_first_of(std::string("\0/", 2)) != std::string::npos) return finish(-37);
    if (!name.empty() && name.front() != ':' && name.find(':') != std::string::npos) {
      const size_t colon = name.find(':');
      if (strcasecmp(name.substr(0, colon).c_str(), "Macintosh HD") != 0) return finish(-35);
      directory = root = kHostRoot;
      relative.clear();
      name.erase(0, colon + 1);
    }
    if (!name.empty() && name.front() == ':') name.erase(0, 1);
    if (!name.empty() && name.back() == ':') name.pop_back();
    size_t start = 0;
    while (start < name.size()) {
      const size_t end = name.find(':', start);
      const std::string part = name.substr(start, end - start);
      if (part.empty()) {
        const uint32_t previous = directory;
        directory = classix_parent_directory(globals, directory);
        if (!directory || directory == previous ||
            !directory_location(globals, directory, root, relative)) return finish(-54);
      } else {
        if (part.size() > 31 || part == "." || part == "..") return finish(-37);
        host_name = classix_mac_filename(part);
        if (end != std::string::npos) {
          if (const int16_t error = classix_filename_error(globals, directory, host_name))
            return finish(error);
          const int parent = classix_open_directory(globals, directory, open_root);
          if (parent < 0) return finish(errno == ENOENT ? -120 : file_error(errno));
          const int child = classix_open_item(globals, directory, parent, host_name,
              O_RDONLY | O_DIRECTORY, open_root, false);
          const int error = errno;
          ::close(parent);
          if (child < 0) return finish(error == ENOENT ? -120 : file_error(error));
          ::close(child);
          if (!relative.empty()) relative += '/';
          relative += host_name;
          directory = directory_id(globals, root, relative);
          host_name.clear();
        }
      }
      if (end == std::string::npos) break;
      start = end + 1;
    }
  }
  int parent = classix_open_directory(globals, directory, open_root);
  if (parent < 0) return finish(errno == ENOENT ? -120 : file_error(errno));
  if (index > 0) {
    std::vector<std::string> names;
    const int16_t error = catalog_entries(parent, names);
    if (error || static_cast<size_t>(index) > names.size()) {
      ::close(parent);
      return finish(error ? error : -43);
    }
    host_name = names[static_cast<size_t>(index) - 1];
  }
  if (!host_name.empty()) {
    const int16_t error = classix_filename_error(globals, directory, host_name);
    if (error) { ::close(parent); return finish(error); }
  }
  const int fd = host_name.empty() ? parent :
      classix_open_item(globals, directory, parent, host_name,
                        O_RDONLY | O_NONBLOCK, open_root, false);
  const int open_error = errno;
  if (!host_name.empty()) ::close(parent);
  if (fd < 0) return finish(file_error(open_error));
  struct stat status{};
  int16_t error = 0;
  if (::fstat(fd, &status) < 0) error = file_error(errno);
  else if (!S_ISDIR(status.st_mode) && !S_ISREG(status.st_mode)) error = -4;
  const bool is_directory = S_ISDIR(status.st_mode);
  std::string mac_name;
  if (!error && !host_name.empty() && !mac_catalog_name(host_name, mac_name)) error = -37;
  uint32_t parent_id = directory;
  uint32_t item_id = 0;
  if (!error && is_directory) {
    if (host_name.empty()) {
      item_id = directory;
      if (relative.empty() && root == 2) {
        host_name = "Macintosh HD";
        parent_id = 1;
      } else if (relative.empty()) {
        if (root == kHostRoot || globals->classixApplicationDirectory == "/") {
          host_name = "Macintosh HD";
          parent_id = 1;
        } else {
          const std::string& path = globals->classixApplicationDirectory;
          host_name = path.substr(path.find_last_of('/') + 1);
          parent_id = classix_parent_directory(globals, directory);
        }
      } else {
        const size_t slash = relative.find_last_of('/');
        host_name = slash == std::string::npos ? relative : relative.substr(slash + 1);
        parent_id = directory_id(globals, root,
            slash == std::string::npos ? "" : relative.substr(0, slash));
      }
    } else {
      item_id = directory_id(globals, root, relative.empty() ? host_name : relative + "/" + host_name);
    }
  } else if (!error) {
    item_id = static_cast<uint32_t>(status.st_ino);
  }
  if (!error && mac_name.empty() && !mac_catalog_name(host_name, mac_name)) error = -37;
  if (!error && name_address &&
      (!allocator.IsGuestMemoryAccessible(name_address, mac_name.size() + 1) ||
       (uint64_t{name_address} < uint64_t{address} + 108 &&
        uint64_t{name_address} + mac_name.size() + 1 > address))) error = -50;
  uint8_t finder[32]{};
  if (!error) error = finder_info(fd, finder);
  ClassixCatalogInfo leopard;
  bool configured = false;
  if (!error) {
    error = classix_remote_catalog_info(fd, leopard, configured);
    if (!error && configured && leopard.directory != is_directory) error = -36;
  }
  // Leopard's dates are UTC; Classic catalog dates are local time.
  const auto leopard_date = [](uint32_t utc, uint32_t& result) {
    result = 0;
    return !utc || catalog_date(static_cast<time_t>(utc) - INT64_C(2082844800), result);
  };
  uint32_t created = 0, modified = 0, backup = 0;
  if (!error && configured &&
      (!leopard_date(leopard.created, created) || !leopard_date(leopard.modified, modified) ||
       !leopard_date(leopard.backup, backup))) error = -4;
  if (!error && !configured && (!catalog_date(status.st_birthtimespec.tv_sec, created) ||
                                !catalog_date(status.st_mtimespec.tv_sec, modified))) error = -4;
  if (!error && !configured) {
    struct attrlist attrs{};
    attrs.bitmapcount = ATTR_BIT_MAP_COUNT;
    attrs.commonattr = ATTR_CMN_BKUPTIME;
    struct __attribute__((packed, aligned(4))) { uint32_t length; timespec time; } value{};
    if (::fgetattrlist(fd, &attrs, &value, sizeof(value), 0) < 0) error = file_error(errno);
    else if (value.length < sizeof(value)) error = -36;
    else if (value.time.tv_sec && !catalog_date(value.time.tv_sec, backup)) error = -4;
  }
  uint16_t count = 0;
  if (!error && is_directory) {
    std::vector<std::string> names;
    error = catalog_entries(fd, names);
    if (!error && names.size() > UINT16_MAX) error = -4;
    else if (!error) count = static_cast<uint16_t>(names.size());
  }
  uint32_t data_length = 0, data_allocated = 0, resource_length = 0, resource_allocated = 0;
  if (!error && !is_directory && configured) {
    if (leopard.data_length > INT32_MAX || leopard.data_allocated > INT32_MAX ||
        leopard.resource_length > INT32_MAX || leopard.resource_allocated > INT32_MAX)
      error = -4;
    else {
      data_length = static_cast<uint32_t>(leopard.data_length);
      data_allocated = static_cast<uint32_t>(leopard.data_allocated);
      resource_length = static_cast<uint32_t>(leopard.resource_length);
      resource_allocated = static_cast<uint32_t>(leopard.resource_allocated);
    }
  } else if (!error && !is_directory) {
    struct attrlist attrs{};
    attrs.bitmapcount = ATTR_BIT_MAP_COUNT;
    attrs.fileattr = ATTR_FILE_DATALENGTH | ATTR_FILE_DATAALLOCSIZE |
        ATTR_FILE_RSRCLENGTH | ATTR_FILE_RSRCALLOCSIZE;
    struct __attribute__((packed, aligned(4))) {
      uint32_t length;
      off_t data_length;
      off_t data_allocated;
      off_t resource_length;
      off_t resource_allocated;
    } value{};
    if (::fgetattrlist(fd, &attrs, &value, sizeof(value), 0) < 0)
      error = errno == ENOTSUP || errno == EINVAL ? -4 : file_error(errno);
    else if (value.length != sizeof(value)) error = -36;
    else if (value.data_length < 0 || value.data_length > INT32_MAX ||
             value.data_allocated < 0 || value.data_allocated > INT32_MAX ||
             value.resource_length < 0 || value.resource_length > INT32_MAX ||
             value.resource_allocated < 0 || value.resource_allocated > INT32_MAX)
      error = -4;
    else {
      data_length = static_cast<uint32_t>(value.data_length);
      data_allocated = static_cast<uint32_t>(value.data_allocated);
      resource_length = static_cast<uint32_t>(value.resource_length);
      resource_allocated = static_cast<uint32_t>(value.resource_allocated);
    }
  }
  ::close(fd);
  if (error) return finish(error);
  pb[30] = (is_directory ? 0x10 : 0) | ((status.st_flags & UF_IMMUTABLE) ? 1 : 0);
  std::memcpy(pb + 32, finder, 16);
  write32(48, item_id);
  if (is_directory) write16(52, count);
  else {
    write16(24, 0);
    for (const auto& file : globals->classixOpenFiles) {
      if (file.directory == parent_id && file.name == mac_name) {
        write16(24, file.reference);
        pb[30] |= 0x84;
        break;
      }
    }
    // HFS catalog dataStartBlock and rsrcStartBlock are unused and set to zero
    // (Apple hfs_format.h, HFSCatalogFile); allocation is described by extents.
    write16(52, 0);
    write32(54, data_length);
    write32(58, data_allocated);
    write16(62, 0);
    write32(64, resource_length);
    write32(68, resource_allocated);
    // Zero selects the volume's default clump size.
    write32(104, 0);
  }
  write32(72, created);
  write32(76, modified);
  write32(80, backup);
  std::memcpy(pb + 84, finder + 16, 16);
  write32(100, parent_id);
  if (name_address) {
    auto* out = allocator.ToPointer<uint8_t>(name_address);
    out[0] = static_cast<uint8_t>(mac_name.size());
    std::memcpy(out + 1, mac_name.data(), mac_name.size());
  }
  finish(0);
}

namespace {
bool catalog_choice(InterfaceLib::Globals* globals, uint32_t directory, uint32_t root,
                    const std::string& relative, int parent, const std::string& name,
                    ClassixOpenRoot open_root, ClassixFileChoice& choice) {
  std::string mac;
  if (name.empty() || name.front() == '.' ||
      classix_filename_error(globals, directory, name) ||
      !mac_catalog_name(name, mac)) return false;
  const int fd = classix_open_item(globals, directory, parent, name,
                                   O_RDONLY | O_NONBLOCK, open_root, false);
  if (fd < 0) return false;
  struct stat status{};
  uint8_t finder[32]{};
  const bool valid = ::fstat(fd, &status) == 0 &&
      (S_ISDIR(status.st_mode) || S_ISREG(status.st_mode));
  const bool metadata = valid && finder_info(fd, finder) == 0;
  ::close(fd);
  if (!metadata || (finder[8] & 0x40)) return false;
  bool folder = S_ISDIR(status.st_mode);
  uint32_t target_directory = folder ? directory_id(globals, root,
      relative.empty() ? name : relative + "/" + name) : directory,
      type = uint32_t(finder[0]) << 24 | uint32_t(finder[1]) << 16 |
      uint32_t(finder[2]) << 8 | finder[3];
  std::string result_name = mac;
  struct stat target_status = status;
  if (finder[8] & 0x80) {
    auto storage = globals->allocator.AllocateAuto("Standard File alias", 72);
    auto* spec = storage.ToPointer<uint8_t>();
    std::memset(spec, 0, 72);
    spec[0] = 0xff; spec[1] = 0x9c;
    for (unsigned i = 0; i < 4; ++i) spec[2 + i] = directory >> (24 - 8 * i);
    spec[6] = static_cast<uint8_t>(mac.size());
    std::memcpy(spec + 7, mac.data(), mac.size());
    PPCVM::MachineState state{};
    state.r3 = globals->allocator.ToIntPtr(spec);
    state.r4 = 1;
    state.r5 = state.r3 + 70;
    state.r6 = state.r3 + 71;
    classix_resolve_alias_file(globals, &state, open_root);
    if (static_cast<int16_t>(state.r3) || !spec[71]) return false;
    target_directory = uint32_t(spec[2]) << 24 | uint32_t(spec[3]) << 16 |
                       uint32_t(spec[4]) << 8 | spec[5];
    result_name.assign(reinterpret_cast<const char*>(spec + 7), spec[6]);
    folder = spec[70] != 0;
    if (folder) {
      target_directory = classix_child_directory(globals, target_directory,
                                                  classix_mac_filename(result_name));
      if (!target_directory) return false;
      const int target = classix_open_directory(globals, target_directory, open_root);
      if (target < 0) return false;
      const int result = ::fstat(target, &target_status);
      ::close(target);
      if (result < 0) return false;
    } else {
      const int target_parent = classix_open_directory(globals, target_directory, open_root);
      if (target_parent < 0) return false;
      const int target = classix_open_item(globals, target_directory, target_parent,
          classix_mac_filename(result_name), O_RDONLY | O_NONBLOCK, open_root, false);
      ::close(target_parent);
      if (target < 0) return false;
      uint8_t target_finder[32]{};
      const int16_t target_error = ::fstat(target, &target_status) < 0 ||
          !S_ISREG(target_status.st_mode) ? -50 : finder_info(target, target_finder);
      ::close(target);
      if (target_error) return false;
      type = uint32_t(target_finder[0]) << 24 | uint32_t(target_finder[1]) << 16 |
             uint32_t(target_finder[2]) << 8 | target_finder[3];
    }
  }
  choice = {mac, target_directory, type, folder,
      static_cast<uint64_t>(status.st_dev), static_cast<uint64_t>(status.st_ino), result_name,
      static_cast<uint64_t>(target_status.st_dev), static_cast<uint64_t>(target_status.st_ino)};
  return true;
}
}  // namespace

bool classix_file_choice(InterfaceLib::Globals* globals, uint32_t directory,
                         const std::string& name, ClassixOpenRoot open_root,
                         ClassixFileChoice& choice) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative) ||
      classix_filename_error(globals, directory, "")) return false;
  const int parent = classix_open_directory(globals, directory, open_root);
  if (parent < 0) return false;
  const bool found = catalog_choice(globals, directory, root, relative, parent, name,
                                    open_root, choice);
  ::close(parent);
  return found;
}

int16_t classix_file_choices(InterfaceLib::Globals* globals, uint32_t directory,
                             ClassixOpenRoot open_root,
                             std::vector<ClassixFileChoice>& choices) {
  choices.clear();
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) return -120;
  if (classix_filename_error(globals, directory, "")) return -54;
  const int parent = classix_open_directory(globals, directory, open_root);
  if (parent < 0) return file_error(errno);
  std::vector<std::string> names;
  const int16_t error = catalog_entries(parent, names, 10000);
  if (error || names.size() > 10000) {
    ::close(parent);
    return error ? error : -108;
  }
  for (const auto& name : names) {
    ClassixFileChoice choice;
    if (catalog_choice(globals, directory, root, relative, parent, name, open_root, choice))
      choices.push_back(std::move(choice));
  }
  ::close(parent);
  std::stable_sort(choices.begin(), choices.end(), [](const auto& a, const auto& b) {
    return a.folder > b.folder;
  });
  return 0;
}

bool classix_validate_file_choice(InterfaceLib::Globals* globals, uint32_t directory,
                                  const ClassixFileChoice& choice, ClassixOpenRoot open_root) {
  ClassixFileChoice current;
  return classix_file_choice(globals, directory, classix_mac_filename(choice.name),
                             open_root, current) &&
    current.name == choice.name && current.folder == choice.folder &&
        current.type == choice.type && current.device == choice.device &&
        current.inode == choice.inode && current.directory == choice.directory &&
        current.result_name == choice.result_name && current.target_device == choice.target_device &&
        current.target_inode == choice.target_inode;
}

int classix_open_directory(InterfaceLib::Globals* globals, uint32_t directory,
                          ClassixOpenRoot open_root) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) {
    errno = ENOTDIR;
    return -1;
  }
  int fd = root == 2 ? open_root() :
      ::open(root == kHostRoot ? "/" : globals->classixApplicationDirectory.c_str(),
             O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd < 0) return -1;
  if (classix_check_descriptor(globals, directory, fd, open_root, false) < 0) {
    const int error = errno;
    ::close(fd);
    errno = error;
    return -1;
  }
  size_t start = 0;
  while (start < relative.size()) {
    const size_t end = relative.find('/', start);
    const std::string component = relative.substr(start, end - start);
    const int next = classix_open_item(globals, directory, fd, component,
                                       O_RDONLY | O_DIRECTORY, open_root, false);
    const int error = errno;
    ::close(fd);
    if (next < 0) {
      errno = error;
      return -1;
    }
    fd = next;
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return fd;
}

int classix_open_writable_directory(InterfaceLib::Globals* globals, uint32_t directory,
                                   ClassixOpenRoot open_root) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) {
    errno = ENOTDIR;
    return -1;
  }
  const int fd = classix_open_directory(globals, directory, open_root);
  if (fd < 0) return fd;
  if (classix_check_descriptor(globals, directory, fd, open_root, true) < 0) {
    const int error = errno;
    ::close(fd);
    errno = error;
    return -1;
  }
  return fd;
}

bool classix_dialog_directory_path(InterfaceLib::Globals* globals, uint32_t directory,
                                   ClassixOpenRoot open_root, std::string& path) {
  const int fd = classix_open_directory(globals, directory, open_root);
  if (fd < 0) return false;
  char resolved[PATH_MAX];
  const bool ok = ::fcntl(fd, F_GETPATH, resolved) == 0;
  ::close(fd);
  if (ok) path = resolved;
  return ok;
}

bool classix_dialog_directory(InterfaceLib::Globals* globals, const std::string& path,
                              ClassixOpenRoot open_root, bool write, uint32_t& directory) {
  char resolved[PATH_MAX], documents[PATH_MAX];
  if (path.empty() || path[0] != '/' || !realpath(path.c_str(), resolved)) return false;
  const int root_fd = open_root();
  if (root_fd < 0) return false;
  const bool have_root = ::fcntl(root_fd, F_GETPATH, documents) == 0;
  ::close(root_fd);
  if (!have_root) return false;
  const std::string actual(resolved), document_root(documents);
  const bool in_documents = within_path(actual, document_root);
  const uint32_t root = in_documents ? 2 : kHostRoot;
  const std::string relative = in_documents
      ? actual.substr(document_root == "/" ? 1 : document_root.size() +
                      (actual.size() > document_root.size() ? 1 : 0))
      : actual.substr(1);
  const uint32_t candidate = directory_id(globals, root, relative);
  const int fd = write ? classix_open_writable_directory(globals, candidate, open_root) :
                         classix_open_directory(globals, candidate, open_root);
  if (fd < 0) return false;
  char checked[PATH_MAX];
  const bool ok = ::fcntl(fd, F_GETPATH, checked) == 0 && actual == checked;
  ::close(fd);
  if (!ok) return false;
  directory = candidate;
  return true;
}

int16_t classix_filename_error(InterfaceLib::Globals* globals, uint32_t directory,
                               const std::string& name) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) return -120;
  if (root == 2) return 0;
  const std::string base = root == kHostRoot ? "/" : globals->classixApplicationDirectory;
  return private_home_path(base +
      (base == "/" ? "" : "/") +
      (relative.empty() ? "" : relative + "/") + name) ? -54 : 0;
}

int16_t classix_writable_filename_error(InterfaceLib::Globals* globals, uint32_t directory,
                                        const std::string& name, ClassixOpenRoot open_root) {
  if (const int16_t error = classix_filename_error(globals, directory, name)) return error;
  const char* configured = std::getenv("COCAINE_SYSROOT");
  if (!configured || !*configured) return 0;
  const int fd = classix_open_directory(globals, directory, open_root);
  if (fd < 0) return errno == ENOENT ? -120 : file_error(errno);
  char parent[PATH_MAX], sysroot[PATH_MAX];
  const bool valid = ::fcntl(fd, F_GETPATH, parent) == 0 && realpath(configured, sysroot);
  const int error = errno;
  ::close(fd);
  if (!valid) return file_error(error);
  const std::string path = std::string(parent) + (std::strcmp(parent, "/") ? "/" : "") + name;
  const std::string system(sysroot);
  return path == system || (system.size() > path.size() &&
      system.compare(0, path.size(), path) == 0 && system[path.size()] == '/') ? -54 : 0;
}

namespace {
void classix_finfo(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                   ClassixOpenRoot open_root, bool write) {
  auto finish = [&](int16_t error) {
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
  };
  auto& allocator = globals->allocator;
  const uint32_t spec_address = state->r3;
  const uint32_t info_address = state->r4;
  uint8_t spec[38]{};
  uint8_t new_info[16];
  if ((write ? !allocator.ReadGuestMemory(info_address, new_info, sizeof(new_info)) :
               !allocator.IsGuestMemoryAccessible(info_address, 16)) ||
      !allocator.ReadGuestMemory(spec_address, spec, 7))
    return finish(-50);
  const uint8_t length = spec[6];
  if (length > 31) return finish(-37);
  if (uint64_t{spec_address} + 7 + length > uint64_t{UINT32_MAX} + 1 ||
      (length && !allocator.ReadGuestMemory(spec_address + 7, spec + 7, length)))
    return finish(-50);
  const int16_t volume = static_cast<int16_t>(uint16_t(spec[0]) << 8 | spec[1]);
  if (volume != 0 && volume != -100) return finish(-35);
  const uint32_t directory = uint32_t(spec[2]) << 24 | uint32_t(spec[3]) << 16 |
      uint32_t(spec[4]) << 8 | spec[5];
  const std::string name(reinterpret_cast<const char*>(spec + 7), length);
  if (name == "." || name == ".." ||
      name.find_first_of(std::string("\0/:", 3)) != std::string::npos)
    return finish(-37);
  const std::string host = classix_mac_filename(name);
  if (const int16_t error = write ?
      classix_writable_filename_error(globals, directory, host, open_root) :
      classix_filename_error(globals, directory, host))
    return finish(error);
  const int parent = write ? classix_open_writable_directory(globals, directory, open_root) :
                             classix_open_directory(globals, directory, open_root);
  if (parent < 0) return finish(errno == ENOENT ? -120 : file_error(errno));
  int fd = name.empty() ? parent :
      classix_open_item(globals, directory, parent, host, (write ? O_RDWR : O_RDONLY) |
                        O_NONBLOCK, open_root, write);
  if (fd < 0 && write && !name.empty() && errno == EISDIR)
    fd = classix_open_item(globals, directory, parent, host,
                           O_RDONLY | O_DIRECTORY, open_root, true);
  const int open_error = errno;
  if (!name.empty()) ::close(parent);
  if (fd < 0) return finish(file_error(open_error));
  struct stat status{};
  int16_t error = 0;
  if (::fstat(fd, &status) < 0) error = file_error(errno);
  else if (!S_ISREG(status.st_mode) && !S_ISDIR(status.st_mode)) error = -50;
  else if (write && S_ISREG(status.st_mode) && status.st_nlink != 1) error = -54;
  uint8_t finder[32]{};
  if (!error && write) {
    bool configured = false;
    error = classix_remote_set_finder_info(fd, std::vector<uint8_t>(new_info, new_info + 16),
                                           configured);
    if (!configured) {
      error = finder_info(fd, finder);
      if (!error) {
        std::memcpy(finder, new_info, 16);
        if (::fsetxattr(fd, "com.apple.FinderInfo", finder, sizeof(finder), 0, 0) < 0)
          error = file_error(errno);
      }
    }
  } else if (!error) error = finder_info(fd, finder);
  ::close(fd);
  if (error) return finish(error);
  if (!write) std::memcpy(allocator.ToPointer<uint8_t>(info_address), finder, 16);
  finish(0);
}
}

void classix_get_finfo(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                       ClassixOpenRoot open_root) {
  classix_finfo(globals, state, open_root, false);
}

void classix_set_finfo(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                       ClassixOpenRoot open_root) {
  classix_finfo(globals, state, open_root, true);
}

namespace {
int16_t alias_spec_for_path(InterfaceLib::Globals*, ClassixOpenRoot, const std::string&,
                            uint64_t, uint64_t, uint8_t (&)[70]);
}

void classix_resolve_alias_file(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                               ClassixOpenRoot open_root) {
  auto finish = [&](int16_t error) {
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
  };
  auto& allocator = globals->allocator;
  const uint32_t address = state->r3;
  const uint32_t folder_address = state->r5;
  const uint32_t aliased_address = state->r6;
  if (!allocator.IsGuestMemoryAccessible(address, 70) ||
      !allocator.IsGuestMemoryAccessible(folder_address, 1) ||
      !allocator.IsGuestMemoryAccessible(aliased_address, 1) ||
      folder_address == aliased_address ||
      (uint64_t{folder_address} >= address && uint64_t{folder_address} < uint64_t{address} + 70) ||
      (uint64_t{aliased_address} >= address && uint64_t{aliased_address} < uint64_t{address} + 70))
    return finish(-50);

  uint8_t spec[70];
  if (!allocator.ReadGuestMemory(address, spec, sizeof(spec))) return finish(-50);
  const int16_t volume = static_cast<int16_t>(uint16_t(spec[0]) << 8 | spec[1]);
  if (volume != 0 && volume != -100) return finish(-35);
  const uint32_t directory = uint32_t(spec[2]) << 24 | uint32_t(spec[3]) << 16 |
      uint32_t(spec[4]) << 8 | spec[5];
  if (spec[6] > 31) return finish(-37);
  const std::string name(reinterpret_cast<const char*>(spec + 7), spec[6]);
  if (name == "." || name == ".." ||
      name.find_first_of(std::string("\0/:", 3)) != std::string::npos)
    return finish(-37);
  const std::string host = classix_mac_filename(name);
  if (const int16_t error = classix_filename_error(globals, directory, host))
    return finish(error);
  const int parent = classix_open_directory(globals, directory, open_root);
  if (parent < 0) return finish(errno == ENOENT ? -120 : file_error(errno));
  // An empty FSSpec name denotes the directory itself.
  int fd = name.empty() ? parent :
      classix_open_item(globals, directory, parent, host,
                         O_RDONLY | O_NONBLOCK, open_root, false);
  const int open_error = errno;
  if (!name.empty()) ::close(parent);
  if (fd < 0) return finish(file_error(open_error));
  struct stat status{};
  int16_t error = 0;
  if (::fstat(fd, &status) < 0) error = file_error(errno);
  else if (!S_ISREG(status.st_mode) && !S_ISDIR(status.st_mode)) error = -50;
  uint8_t finder[32]{};
  uint8_t resolved_spec[70];
  uint8_t folder = S_ISDIR(status.st_mode) ? 1 : 0;
  uint8_t aliased = 0;
  std::vector<std::pair<uint64_t, uint64_t>> visited;
  while (!error) {
    error = finder_info(fd, finder);
    if (error || !(finder[8] & 0x80)) break;
    const auto identity = std::make_pair(static_cast<uint64_t>(status.st_dev),
                                         static_cast<uint64_t>(status.st_ino));
    if (visited.size() == 256 ||
        std::find(visited.begin(), visited.end(), identity) != visited.end()) {
      error = -36;
      break;
    }
    visited.push_back(identity);
    {
      std::vector<uint8_t> response;
      error = classix_remote_resolve_alias_file(fd, false, response);
      if (!error) {
        if (response.size() < 20 || response[0] > 1 || response[1] > 1)
          error = -36;
        else {
          const size_t size = size_t(response[2]) << 8 | response[3];
          uint64_t device = 0, inode = 0;
          for (size_t i = 0; i < 8; ++i) {
            device = device << 8 | response[4 + i];
            inode = inode << 8 | response[12 + i];
          }
          if (!size || size != response.size() - 20) error = -36;
          else {
            const std::string path(response.begin() + 20, response.end());
            if (path.find('\0') != std::string::npos) error = -36;
            else if (response[1])
              error = alias_spec_for_path(globals, open_root, path, device, inode, resolved_spec);
            if (!error && response[1]) {
              folder = response[0];
              aliased = 1;
              if (state->r4 & 0xff) {
                const uint32_t next_directory = uint32_t(resolved_spec[2]) << 24 |
                    uint32_t(resolved_spec[3]) << 16 | uint32_t(resolved_spec[4]) << 8 |
                    resolved_spec[5];
                const std::string next_name(reinterpret_cast<const char*>(resolved_spec + 7),
                                            resolved_spec[6]);
                const int next_parent = classix_open_directory(globals, next_directory, open_root);
                if (next_parent < 0) error = file_error(errno);
                else {
                  const int next_fd = next_name.empty() ? next_parent :
                      classix_open_item(globals, next_directory, next_parent,
                          classix_mac_filename(next_name), O_RDONLY | O_NONBLOCK, open_root, false);
                  const int next_error = errno;
                  if (!next_name.empty()) ::close(next_parent);
                  if (next_fd < 0) error = file_error(next_error);
                  else {
                    ::close(fd);
                    fd = next_fd;
                    if (::fstat(fd, &status) < 0) error = file_error(errno);
                    else if (static_cast<uint64_t>(status.st_dev) != device ||
                             static_cast<uint64_t>(status.st_ino) != inode) error = -43;
                  }
                }
              }
            } else if (!error) break;
          }
        }
      }
    }
    if (!(state->r4 & 0xff)) break;
  }
  ::close(fd);
  if (error) return finish(error);
  if (aliased) allocator.WriteGuestMemory(address, resolved_spec, sizeof(resolved_spec));
  *allocator.ToPointer<uint8_t>(folder_address) = folder;
  *allocator.ToPointer<uint8_t>(aliased_address) = aliased;
  finish(0);
}

namespace {
struct AliasDescriptor {
  int fd = -1;
  ~AliasDescriptor() { if (fd >= 0) ::close(fd); }
};

int16_t open_alias_spec(InterfaceLib::Globals* globals, uint32_t address,
                        ClassixOpenRoot open_root, AliasDescriptor& result) {
  uint8_t spec[70];
  if (!address || !globals->allocator.ReadGuestMemory(address, spec, sizeof(spec)))
    return -50;
  uint32_t directory = uint32_t(spec[2]) << 24 | uint32_t(spec[3]) << 16 |
                       uint32_t(spec[4]) << 8 | spec[5];
  const int16_t volume = static_cast<int16_t>(uint16_t(spec[0]) << 8 | spec[1]);
  if (!classix_resolve_file_volume(globals, volume, directory)) return -35;
  if (spec[6] > 31) return -37;
  const std::string name(reinterpret_cast<const char*>(spec + 7), spec[6]);
  if (name == "." || name == ".." ||
      name.find_first_of(std::string("\0/:", 3)) != std::string::npos) return -37;
  const std::string host = classix_mac_filename(name);
  if (const int16_t error = classix_filename_error(globals, directory, host)) return error;
  const int parent = classix_open_directory(globals, directory, open_root);
  if (parent < 0) return file_error(errno);
  if (name.empty()) result.fd = parent;
  else {
    result.fd = classix_open_item(globals, directory, parent, host,
                                   O_RDONLY | O_NONBLOCK, open_root, false);
    const int error = errno;
    ::close(parent);
    if (result.fd < 0) return file_error(error);
  }
  struct stat status{};
  if (::fstat(result.fd, &status) < 0) return file_error(errno);
  return S_ISREG(status.st_mode) || S_ISDIR(status.st_mode) ? 0 : -50;
}

int16_t alias_spec_for_path(InterfaceLib::Globals* globals, ClassixOpenRoot open_root,
                            const std::string& path, uint64_t device, uint64_t inode,
                            uint8_t (&spec)[70]) {
  for (uint32_t root : {3u, 2u, kHostRoot}) {
    AliasDescriptor base;
    base.fd = classix_open_directory(globals, root, open_root);
    if (base.fd < 0) continue;
    char root_path[PATH_MAX];
    if (::fcntl(base.fd, F_GETPATH, root_path) < 0) return file_error(errno);
    if (path == root_path) {
      struct stat status{};
      if (::fstat(base.fd, &status) < 0) return file_error(errno);
      if (static_cast<uint64_t>(status.st_dev) != device ||
          static_cast<uint64_t>(status.st_ino) != inode) return -43;
      std::memset(spec, 0, sizeof(spec));
      spec[0] = 0xff; spec[1] = 0x9c;
      for (unsigned i = 0; i < 4; ++i) spec[2 + i] = root >> (24 - 8 * i);
      return 0;
    }
    const std::string prefix = std::string(root_path) == "/" ? "/" : std::string(root_path) + "/";
    if (path.compare(0, prefix.size(), prefix) != 0) continue;
    const std::string relative = path.substr(prefix.size());
    const size_t slash = relative.find_last_of('/');
    const std::string parent = slash == std::string::npos ? "" : relative.substr(0, slash);
    const std::string name = slash == std::string::npos ? relative : relative.substr(slash + 1);
    if (name.empty()) return -50;
    for (size_t start = 0; start < relative.size();) {
      const size_t end = relative.find('/', start);
      const std::string component = relative.substr(start, end - start);
      if (component.empty() || component == "." || component == "..") return -50;
      if (end == std::string::npos) break;
      start = end + 1;
    }
    std::string mac_name;
    if (!mac_catalog_name(name, mac_name)) return -37;
    const uint32_t directory = directory_id(globals, root, parent);
    if (const int16_t error = classix_filename_error(globals, directory, name)) return error;
    AliasDescriptor folder, target;
    folder.fd = classix_open_directory(globals, directory, open_root);
    if (folder.fd < 0) return file_error(errno);
    target.fd = classix_open_item(globals, directory, folder.fd, name,
                                  O_RDONLY | O_NONBLOCK, open_root, false);
    if (target.fd < 0) return file_error(errno);
    struct stat status{};
    if (::fstat(target.fd, &status) < 0) return file_error(errno);
    if (static_cast<uint64_t>(status.st_dev) != device ||
        static_cast<uint64_t>(status.st_ino) != inode) return -43;
    std::memset(spec, 0, sizeof(spec));
    spec[0] = 0xff; spec[1] = 0x9c;
    for (unsigned i = 0; i < 4; ++i) spec[2 + i] = directory >> (24 - 8 * i);
    spec[6] = mac_name.size();
    std::memcpy(spec + 7, mac_name.data(), mac_name.size());
    return 0;
  }
  return -54;
}
}

void classix_new_alias(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                       ClassixOpenRoot open_root, bool minimal) {
  const uint32_t source_address = minimal ? 0 : state->r3;
  const uint32_t target_address = minimal ? state->r3 : state->r4;
  const uint32_t output = minimal ? state->r4 : state->r5;
  auto finish = [&](int16_t error) { state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error)); };
  auto& allocator = globals->allocator;
  if (!output || !allocator.IsGuestMemoryAccessible(output, 4)) return finish(-50);
  AliasDescriptor source, target;
  int16_t error = source_address ? open_alias_spec(globals, source_address, open_root, source) : 0;
  if (!error) error = open_alias_spec(globals, target_address, open_root, target);
  std::vector<uint8_t> bytes;
  if (!error) error = classix_remote_new_alias(target.fd, source.fd, bytes, minimal);
  if (error) return finish(error);
  if (bytes.size() < 150 || bytes.size() > 65535 ||
      (size_t(bytes[4]) << 8 | bytes[5]) != bytes.size()) return finish(-36);
  uint8_t* allocation;
  try {
    allocation = allocator.Allocate(
        Common::AllocationDetails("Classix alias handle", bytes.size() + 4), bytes.size() + 4);
  } catch (const std::bad_alloc&) {
    return finish(-108);
  }
  const uint32_t handle = allocator.ToIntPtr(allocation);
  *reinterpret_cast<Common::UInt32*>(allocation) = handle + 4;
  std::memcpy(allocation + 4, bytes.data(), bytes.size());
  const uint8_t encoded[] = {static_cast<uint8_t>(handle >> 24), static_cast<uint8_t>(handle >> 16),
                             static_cast<uint8_t>(handle >> 8), static_cast<uint8_t>(handle)};
  if (!allocator.WriteGuestMemory(output, encoded, sizeof(encoded))) {
    allocator.Deallocate(allocation);
    return finish(-50);
  }
  finish(0);
}

void classix_resolve_alias(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                           ClassixOpenRoot open_root) {
  auto finish = [&](int16_t error) { state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error)); };
  auto& allocator = globals->allocator;
  const uint32_t handle = state->r4, output = state->r5, changed = state->r6;
  if (!output || !changed || !allocator.IsGuestMemoryAccessible(output, 70) ||
      !allocator.IsGuestMemoryAccessible(changed, 1)) return finish(-50);
  const auto overlaps = [](uint32_t a, size_t as, uint32_t b, size_t bs) {
    return uint64_t(a) < uint64_t(b) + bs && uint64_t(b) < uint64_t(a) + as;
  };
  if (overlaps(output, 70, changed, 1) || overlaps(output, 70, handle, 4) ||
      overlaps(changed, 1, handle, 4)) return finish(-50);
  uint8_t pointer[4], header[6];
  if (!handle || !allocator.ReadGuestMemory(handle, pointer, 4)) return finish(-50);
  const uint32_t data = uint32_t(pointer[0]) << 24 | uint32_t(pointer[1]) << 16 |
                        uint32_t(pointer[2]) << 8 | pointer[3];
  if (!data || !allocator.ReadGuestMemory(data, header, sizeof(header))) return finish(-50);
  const size_t size = size_t(header[4]) << 8 | header[5];
  if (size < 150) return finish(-50);
  if (overlaps(output, 70, data, size) || overlaps(changed, 1, data, size))
    return finish(-50);
  std::vector<uint8_t> alias(size);
  if (!allocator.ReadGuestMemory(data, alias.data(), size)) return finish(-50);
  AliasDescriptor source;
  int16_t error = state->r3 ? open_alias_spec(globals, state->r3, open_root, source) : 0;
  std::vector<uint8_t> response;
  if (!error) error = classix_remote_resolve_alias(source.fd, alias, response);
  if (error) return finish(error);
  if (response.size() < 19 || response[0] > 1) return finish(-36);
  const size_t path_size = size_t(response[1]) << 8 | response[2];
  if (!path_size || path_size > response.size() - 19) return finish(-36);
  uint64_t device = 0, inode = 0;
  for (size_t i = 0; i < 8; ++i) {
    device = device << 8 | response[3 + i];
    inode = inode << 8 | response[11 + i];
  }
  const std::string path(response.begin() + 19, response.begin() + 19 + path_size);
  const size_t updated_size = response.size() - 19 - path_size;
  const uint8_t* updated = response.data() + 19 + path_size;
  if (path.find('\0') != std::string::npos || updated_size < 150 || updated_size > 65535 ||
      (size_t(updated[4]) << 8 | updated[5]) != updated_size) return finish(-36);
  uint8_t spec[70];
  error = alias_spec_for_path(globals, open_root, path, device, inode, spec);
  if (error) return finish(error);
  if (response[0]) {
    const auto details = allocator.GetDetails(data);
    if (!details) return finish(-50);
    const size_t offset = allocator.GetAllocationOffset(data);
    if (offset > details->Size()) return finish(-50);
    auto tracked = globals->handleStates.find(handle);
    const bool tracked_size = tracked != globals->handleStates.end() &&
        tracked->second.allocation.lock() == allocator.GetDetails(handle) &&
        tracked->second.mungerSizeValid;
    if (tracked_size && tracked->second.mungerAddress != data) return finish(-50);
    const bool munger_owned = tracked_size && tracked->second.mungerData == data;
    if (updated_size <= details->Size() - offset) {
      if (!allocator.WriteGuestMemory(data, updated, updated_size)) return finish(-50);
      if (tracked_size) tracked->second.mungerSize = static_cast<uint32_t>(updated_size);
    } else {
      const auto master = allocator.GetDetails(handle);
      const auto old = globals->inverseTableData.find(handle);
      if (!master || allocator.GetAllocationOffset(handle) != 0 ||
          (data != handle + 4 && !munger_owned &&
           (old == globals->inverseTableData.end() || old->second != data)) ||
          !allocator.IsGuestMemoryAccessible(handle, 4)) return finish(-108);
      uint8_t* replacement;
      try {
        replacement = allocator.Allocate(
            Common::AllocationDetails("Classix alias data", updated_size), updated_size);
      } catch (const std::bad_alloc&) {
        return finish(-108);
      }
      std::memcpy(replacement, updated, updated_size);
      const uint32_t address = allocator.ToIntPtr(replacement);
      const uint32_t previous = old == globals->inverseTableData.end() ? 0 : old->second;
      if (munger_owned) {
        tracked->second.mungerData = address;
      } else {
        try {
          globals->inverseTableData[handle] = address;
        } catch (const std::bad_alloc&) {
          allocator.Deallocate(replacement);
          return finish(-108);
        }
      }
      *allocator.ToPointer<Common::UInt32>(handle) = address;
      if (tracked_size) {
        tracked->second.mungerAddress = address;
        tracked->second.mungerSize = static_cast<uint32_t>(updated_size);
      }
      if (munger_owned) allocator.Deallocate(allocator.ToPointer<void>(data));
      else if (previous) allocator.Deallocate(allocator.ToPointer<void>(previous));
    }
  }
  allocator.WriteGuestMemory(output, spec, sizeof(spec));
  allocator.WriteGuestMemory(changed, response.data(), 1);
  finish(0);
}

void classix_make_fsspec(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                         ClassixOpenRoot open_root) {
  auto finish = [&](int16_t error) {
    state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
  };
  const int16_t volume = static_cast<int16_t>(state->r3);
  uint32_t directory = state->r4;
  if (!classix_resolve_file_volume(globals, volume, directory)) return finish(-35);
  auto& allocator = globals->allocator;
  if (!allocator.IsGuestMemoryAccessible(state->r6, 70)) return finish(-50);
  uint8_t length;
  if (!allocator.ReadGuestMemory(state->r5, &length, 1) ||
      uint64_t{state->r5} + 1 + length > uint64_t{UINT32_MAX} + 1)
    return finish(-50);
  if (!length) return finish(-37);
  std::string name(length, '\0');
  if (!allocator.ReadGuestMemory(state->r5 + 1, name.data(), length)) return finish(-50);
  if (name.find('\0') != std::string::npos || name.find('/') != std::string::npos)
    return finish(-37);
  bool volume_root = false;
  if (name.front() != ':' && name.find(':') != std::string::npos) {
    const size_t colon = name.find(':');
    if (strcasecmp(name.substr(0, colon).c_str(), "Macintosh HD") != 0) return finish(-35);
    directory = kHostRoot;
    name.erase(0, colon + 1);
    volume_root = name.empty();
  }
  if (!name.empty() && name.front() == ':') name.erase(0, 1);
  if (!name.empty() && name.back() == ':') name.pop_back();
  if (volume_root) {
    uint8_t spec[70]{};
    spec[0] = 0xff; spec[1] = 0x9c;
    for (unsigned i = 0; i < 4; ++i) spec[2 + i] = kHostRoot >> (24 - 8 * i);
    allocator.WriteGuestMemory(state->r6, spec, sizeof(spec));
    return finish(0);
  }
  if (name.empty()) return finish(-37);

  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) return finish(-120);
  size_t start = 0;
  for (;;) {
    const size_t end = name.find(':', start);
    const std::string part = name.substr(start, end - start);
    if (part.empty()) {
      if (end == std::string::npos) return finish(-54);
      const uint32_t current = directory_id(globals, root, relative);
      const uint32_t parent = classix_parent_directory(globals, current);
      if (!parent || parent == current ||
          !directory_location(globals, parent, root, relative)) return finish(-54);
    } else {
      if (part.size() > 31 || part == "." || part == "..") return finish(-37);
      const std::string host = classix_mac_filename(part);
      const uint32_t parent = directory_id(globals, root, relative);
      if (const int16_t error = classix_filename_error(globals, parent, host))
        return finish(error);
      const int fd = classix_open_directory(globals, parent, open_root);
      if (fd < 0) return finish(file_error(errno));
      struct stat status{};
      int result = ::fstatat(fd, host.c_str(), &status, AT_SYMLINK_NOFOLLOW);
      int error = errno;
      if (result == 0 && S_ISLNK(status.st_mode)) {
        const int item = classix_open_item(globals, parent, fd, host,
                                           O_RDONLY | O_NONBLOCK, open_root, false);
        result = item < 0 ? -1 : ::fstat(item, &status);
        error = errno;
        if (item >= 0) ::close(item);
      }
      ::close(fd);
      if (result < 0 && (end != std::string::npos || error != ENOENT))
        return finish(error == ENOENT && end != std::string::npos ? -120 : file_error(error));
      if (end == std::string::npos) {
        uint8_t* spec = allocator.ToPointer<uint8_t>(state->r6);
        spec[0] = 0xff; spec[1] = 0x9c;
        spec[2] = parent >> 24; spec[3] = parent >> 16;
        spec[4] = parent >> 8; spec[5] = parent;
        spec[6] = static_cast<uint8_t>(part.size());
        std::memcpy(spec + 7, part.data(), part.size());
        return finish(result == 0 ? 0 : -43);
      }
      if (!S_ISDIR(status.st_mode)) return finish(-120);
      if (!relative.empty()) relative += '/';
      relative += host;
    }
    start = end + 1;
  }
}


// Primitives for the toolbox's create/rename/move/lock calls.
int16_t classix_errno_error(int error) { return file_error(error); }

uint32_t classix_directory_root(InterfaceLib::Globals* globals, uint32_t directory) {
  uint32_t root;
  std::string relative;
  return directory_location(globals, directory, root, relative) ? root : 0;
}

uint32_t classix_child_directory(InterfaceLib::Globals* globals, uint32_t directory,
                                 const std::string& host_name) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative)) return 0;
  if (host_name.empty()) return directory ? directory : globals->classixDefaultDirectory;
  return directory_id(globals, root, relative.empty() ? host_name : relative + "/" + host_name);
}

namespace {
int open_writable_parent(InterfaceLib::Globals* globals, uint32_t directory,
                         ClassixOpenRoot open_root, int16_t& error) {
  const int fd = classix_open_writable_directory(globals, directory, open_root);
  if (fd < 0) error = errno == ENOENT ? -120 : file_error(errno);
  return fd;
}

// After a folder moves or is renamed, its ID and its descendants' IDs keep
// pointing at it.
void directory_moved(InterfaceLib::Globals* globals, uint32_t from_directory,
                     const std::string& from_name, uint32_t to_directory,
                     const std::string& to_name) {
  uint32_t from_root, to_root;
  std::string from_relative, to_relative;
  if (!directory_location(globals, from_directory, from_root, from_relative) ||
      !directory_location(globals, to_directory, to_root, to_relative)) return;
  const std::string old_path = from_relative.empty() ? from_name : from_relative + "/" + from_name;
  const std::string new_path = to_relative.empty() ? to_name : to_relative + "/" + to_name;
  for (auto& entry : globals->classixDirectories) {
    auto& path = entry.second.second;
    if (entry.second.first != from_root) continue;
    if (path == old_path) { path = new_path; entry.second.first = to_root; }
    else if (path.size() > old_path.size() && path.compare(0, old_path.size(), old_path) == 0 &&
             path[old_path.size()] == '/') {
      path = new_path + path.substr(old_path.size());
      entry.second.first = to_root;
    }
  }
}

int16_t locked_error(int parent, const std::string& name) {
  struct stat status{};
  if (::fstatat(parent, name.c_str(), &status, AT_SYMLINK_NOFOLLOW) < 0) return file_error(errno);
  return status.st_flags & (UF_IMMUTABLE | SF_IMMUTABLE) ? -45 : 0;
}
}  // namespace

int16_t classix_create_file(InterfaceLib::Globals* globals, uint32_t directory,
                            const std::string& name, uint32_t creator, uint32_t type,
                            ClassixOpenRoot open_root) {
  if (name.empty()) return -37;
  if (const int16_t error = classix_writable_filename_error(globals, directory, name, open_root)) return error;
  int16_t error = 0;
  const int parent = open_writable_parent(globals, directory, open_root, error);
  if (parent < 0) return error;
  const int fd = ::openat(parent, name.c_str(),
                          O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
  if (fd < 0) {
    error = file_error(errno);
    ::close(parent);
    return error;
  }
  uint8_t finder[32]{};
  for (unsigned i = 0; i < 4; ++i) {
    finder[i] = static_cast<uint8_t>(type >> ((3 - i) * 8));
    finder[4 + i] = static_cast<uint8_t>(creator >> ((3 - i) * 8));
  }
  bool configured = false;
  error = classix_remote_set_finder_info(fd, std::vector<uint8_t>(finder, finder + 16), configured);
  if (!configured)
    error = ::fsetxattr(fd, "com.apple.FinderInfo", finder, sizeof(finder), 0, 0) < 0 ?
        file_error(errno) : 0;
  ::close(fd);
  if (error) ::unlinkat(parent, name.c_str(), 0);
  ::close(parent);
  return error;
}

int16_t classix_create_directory(InterfaceLib::Globals* globals, uint32_t directory,
                                 const std::string& name, uint32_t& created,
                                 ClassixOpenRoot open_root) {
  created = 0;
  if (name.empty()) return -37;
  if (const int16_t error = classix_writable_filename_error(globals, directory, name, open_root)) return error;
  int16_t error = 0;
  const int parent = open_writable_parent(globals, directory, open_root, error);
  if (parent < 0) return error;
  error = ::mkdirat(parent, name.c_str(), 0755) < 0 ? file_error(errno) : 0;
  ::close(parent);
  if (!error) created = classix_child_directory(globals, directory, name);
  return error;
}

int16_t classix_rename_file(InterfaceLib::Globals* globals, uint32_t directory,
                            const std::string& name, const std::string& new_name,
                            ClassixOpenRoot open_root) {
  if (name.empty() || new_name.empty()) return -37;
  if (const int16_t error = classix_writable_filename_error(globals, directory, name, open_root)) return error;
  if (const int16_t error = classix_writable_filename_error(globals, directory, new_name, open_root)) return error;
  int16_t error = 0;
  const int parent = open_writable_parent(globals, directory, open_root, error);
  if (parent < 0) return error;
  struct stat status{};
  if (::fstatat(parent, name.c_str(), &status, AT_SYMLINK_NOFOLLOW) < 0) error = file_error(errno);
  else if (!S_ISREG(status.st_mode) && !S_ISDIR(status.st_mode) && !S_ISLNK(status.st_mode)) error = -54;
  else error = locked_error(parent, name);
  // Changing only the case of a name is allowed; any other existing name is a duplicate.
  if (!error && strcasecmp(name.c_str(), new_name.c_str()) == 0)
    error = ::renameat(parent, name.c_str(), parent, new_name.c_str()) < 0 ? file_error(errno) : 0;
  else if (!error)
    error = ::renameatx_np(parent, name.c_str(), parent, new_name.c_str(), RENAME_EXCL) < 0 ?
        file_error(errno) : 0;
  ::close(parent);
  if (!error && (S_ISDIR(status.st_mode) || S_ISLNK(status.st_mode)))
    directory_moved(globals, directory, name, directory, new_name);
  // Open files are known by their catalog (MacRoman) names.
  std::string old_mac, new_mac;
  if (!error && mac_catalog_name(name, old_mac) && mac_catalog_name(new_name, new_mac))
    for (auto& file : globals->classixOpenFiles)
      if (file.directory == directory && file.name == old_mac) file.name = new_mac;
  return error;
}

int16_t classix_move_file(InterfaceLib::Globals* globals, uint32_t directory,
                          const std::string& name, uint32_t destination,
                          ClassixOpenRoot open_root) {
  if (name.empty()) return -37;
  if (const int16_t error = classix_writable_filename_error(globals, directory, name, open_root)) return error;
  if (const int16_t error = classix_writable_filename_error(globals, destination, name, open_root)) return error;
  int16_t error = 0;
  const int from = open_writable_parent(globals, directory, open_root, error);
  if (from < 0) return error;
  const int to = open_writable_parent(globals, destination, open_root, error);
  if (to < 0) {
    ::close(from);
    return error;
  }
  struct stat status{};
  if (::fstatat(from, name.c_str(), &status, AT_SYMLINK_NOFOLLOW) < 0) error = file_error(errno);
  else if (!S_ISREG(status.st_mode) && !S_ISDIR(status.st_mode) && !S_ISLNK(status.st_mode)) error = -54;
  if (!error && S_ISDIR(status.st_mode)) {
    // A folder can't move into itself or one of its own folders (badMovErr).
    struct stat target{};
    const int probe = ::dup(to);
    if (probe >= 0) {
      int current = probe;
      for (int depth = 0; depth < 256 && !error; ++depth) {
        if (::fstat(current, &target) < 0) break;
        if (target.st_dev == status.st_dev && target.st_ino == status.st_ino) error = -122;
        const int up = ::openat(current, "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        struct stat above{};
        const bool top = up < 0 || (::fstat(up, &above) == 0 && above.st_ino == target.st_ino &&
                                    above.st_dev == target.st_dev);
        ::close(current);
        current = up;
        if (top) break;
      }
      if (current >= 0) ::close(current);
    }
  }
  if (!error)
    error = ::renameatx_np(from, name.c_str(), to, name.c_str(), RENAME_EXCL) < 0 ?
        file_error(errno) : 0;
  ::close(from);
  ::close(to);
  if (!error && (S_ISDIR(status.st_mode) || S_ISLNK(status.st_mode)))
    directory_moved(globals, directory, name, destination, name);
  std::string mac;
  if (!error && mac_catalog_name(name, mac))
    for (auto& file : globals->classixOpenFiles)
      if (file.directory == directory && file.name == mac) file.directory = destination;
  return error;
}

int16_t classix_exchange_files(InterfaceLib::Globals* globals, uint32_t directory,
                               const std::string& name, uint32_t other_directory,
                               const std::string& other_name, ClassixOpenRoot open_root) {
  if (name.empty() || other_name.empty()) return -37;
  if (const int16_t error = classix_writable_filename_error(globals, directory, name, open_root)) return error;
  if (const int16_t error = classix_writable_filename_error(globals, other_directory, other_name, open_root)) return error;
  int16_t error = 0;
  const int first = open_writable_parent(globals, directory, open_root, error);
  if (first < 0) return error;
  const int second = open_writable_parent(globals, other_directory, open_root, error);
  if (second < 0) {
    ::close(first);
    return error;
  }
  struct stat a{}, b{};
  if (::fstatat(first, name.c_str(), &a, AT_SYMLINK_NOFOLLOW) < 0 ||
      ::fstatat(second, other_name.c_str(), &b, AT_SYMLINK_NOFOLLOW) < 0) error = file_error(errno);
  else if (!S_ISREG(a.st_mode) || !S_ISREG(b.st_mode)) error = -1302;  // notAFileErr
  if (!error)
    error = ::renameatx_np(first, name.c_str(), second, other_name.c_str(), RENAME_SWAP) < 0 ?
        file_error(errno) : 0;
  ::close(first);
  ::close(second);
  return error;
}

int16_t classix_set_file_lock(InterfaceLib::Globals* globals, uint32_t directory,
                              const std::string& name, bool locked, ClassixOpenRoot open_root) {
  if (name.empty()) return -37;
  if (const int16_t error = classix_writable_filename_error(globals, directory, name, open_root)) return error;
  int16_t error = 0;
  const int parent = open_writable_parent(globals, directory, open_root, error);
  if (parent < 0) return error;
  const int fd = classix_open_item(globals, directory, parent, name,
                                    O_RDONLY | O_NONBLOCK, open_root, true);
  ::close(parent);
  if (fd < 0) return file_error(errno);
  struct stat status{};
  if (::fstat(fd, &status) < 0) error = file_error(errno);
  else if (!S_ISREG(status.st_mode)) error = -1302;
  else {
    const uint32_t flags = locked ? (status.st_flags | UF_IMMUTABLE) : (status.st_flags & ~UF_IMMUTABLE);
    if (flags != status.st_flags && ::fchflags(fd, flags) < 0) error = file_error(errno);
  }
  ::close(fd);
  return error;
}

bool classix_catalog_name(const std::string& host_name, std::string& mac_name) {
  return mac_catalog_name(host_name, mac_name);
}

std::string classix_directory_host_name(InterfaceLib::Globals* globals, uint32_t directory) {
  uint32_t root;
  std::string relative;
  if (!directory_location(globals, directory, root, relative) || relative.empty()) return {};
  const size_t slash = relative.find_last_of('/');
  return slash == std::string::npos ? relative : relative.substr(slash + 1);
}
