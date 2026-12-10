#include "kernel/classic_fs.h"

#include <cstdio>
#include <cstring>
#include <cerrno>
#include <algorithm>
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>

#include "kernel/process.h"
#include "kernel/classix_filesystem_client.h"

bool classic_native_file_dialog(ClassicFileDialog& dialog);

namespace {
constexpr uint32_t kRef = 0;
constexpr uint32_t kCatalog = 80;
constexpr uint32_t kIsDirectory = 336;
constexpr uint32_t kParameterBlock = 340;
constexpr uint32_t kVolumeName = 392;
constexpr uint32_t kPath = 424;
}

LeopardClassicFileSystem::LeopardClassicFileSystem(Process& process, Thread& thread,
                                                   const std::string& directory,
                                                   const std::string& application, int resource_fork)
    : process_(process), thread_(thread), directory_(directory), application_(application),
      resource_fork_(resource_fork) {}

bool LeopardClassicFileSystem::standard_file_dialog(ClassicFileDialog& dialog) {
  dialog.native = true;
  if (dialog_directory_.empty()) dialog_directory_ = process_.host_path(directory_);
  dialog.path = dialog_directory_;
  for (;;) {
    if (!classic_native_file_dialog(dialog)) return false;
    if (!dialog.selection) return true;
    if (dialog.selection == -4) continue;

    const size_t slash = dialog.path.rfind('/');
    if (slash == std::string::npos || slash + 1 == dialog.path.size()) {
      dialog.error = "The selected path is invalid.";
      dialog.path = dialog_directory_;
      continue;
    }
    const std::string leaf = dialog.path.substr(slash + 1);
    const std::string parent = slash ? dialog.path.substr(0, slash) : "/";
    char canonical[PATH_MAX], mapped[PATH_MAX], root[PATH_MAX];
    if (!realpath(parent.c_str(), canonical)) {
      dialog.error = "The selected folder is no longer available.";
      dialog.path = dialog_directory_;
      continue;
    }
    if (!realpath(process_.opt_.sysroot.c_str(), root)) {
      std::fprintf(stderr, "cocaine: cannot resolve Classic system root: %s\n", std::strerror(errno));
      return false;
    }
    dialog_directory_ = canonical;
    const std::string guest_parent = process_.guest_path(dialog_directory_);
    const std::string guest_file = guest_parent + (guest_parent == "/" ? "" : "/") + leaf;
    const std::string host_file = process_.host_path(guest_file, false);
    const size_t mapped_slash = host_file.rfind('/');
    const std::string mapped_parent = mapped_slash == 0 ? "/" : host_file.substr(0, mapped_slash);
    const bool same_parent = mapped_slash != std::string::npos &&
        host_file.substr(mapped_slash + 1) == leaf && realpath(mapped_parent.c_str(), mapped) &&
        dialog_directory_ == mapped;
    const bool system_root = dialog_directory_ == root ||
         (dialog_directory_.size() > std::strlen(root) &&
          dialog_directory_.compare(0, std::strlen(root), root) == 0 &&
          dialog_directory_[std::strlen(root)] == '/');
    if (!same_parent || (dialog.save && system_root)) {
      dialog.error = "This location is protected or is not accessible to the Classic application.";
      dialog.path = dialog_directory_;
      continue;
    }
    struct stat status{};
    if (lstat(dialog.path.c_str(), &status) == 0) {
      char actual_file[PATH_MAX], mapped_file[PATH_MAX], checked_file[PATH_MAX];
      if (!realpath(dialog.path.c_str(), actual_file) ||
          !realpath(process_.host_path(guest_file).c_str(), mapped_file) ||
          std::strcmp(actual_file, mapped_file) ||
          !realpath(process_.host_path(process_.guest_path(actual_file)).c_str(), checked_file) ||
          std::strcmp(actual_file, checked_file) ||
          (dialog.save &&
           std::string(actual_file).compare(0, std::strlen(root), root) == 0 &&
           (actual_file[std::strlen(root)] == '/' || actual_file[std::strlen(root)] == '\0'))) {
        dialog.error = "This file is protected or is not accessible to the Classic application.";
        dialog.path = dialog_directory_;
        continue;
      }
    } else if (errno != ENOENT || !dialog.save) {
      dialog.error = "The selected file is no longer available.";
      dialog.path = dialog_directory_;
      continue;
    }

    ClassicFileArgument make_ref[3];
    make_ref[0].pointer = true;
    make_ref[0].bytes.assign(guest_parent.begin(), guest_parent.end());
    make_ref[0].bytes.push_back(0);
    make_ref[1].pointer = make_ref[1].output = true;
    make_ref[1].bytes.resize(80);
    make_ref[2].pointer = make_ref[2].output = true;
    make_ref[2].bytes.resize(1);
    uint32_t result;
    if (!call_file_manager("FSPathMakeRef", make_ref, result)) return false;
    if ((int16_t)result || !make_ref[2].bytes[0]) {
      dialog.error = "The Classic File Manager cannot access this folder.";
      dialog.path = dialog_directory_;
      continue;
    }
    ClassicFileArgument catalog[6];
    catalog[0].pointer = true;
    catalog[0].bytes = std::move(make_ref[1].bytes);
    catalog[1].value = 0x14;
    catalog[2].pointer = catalog[2].output = true;
    catalog[2].bytes.resize(256);
    if (!call_file_manager("FSGetCatalogInfo", catalog, result)) return false;
    if ((int16_t)result) {
      dialog.error = "The Classic File Manager cannot identify this folder.";
      dialog.path = dialog_directory_;
      continue;
    }
    const auto& info = catalog[2].bytes;
    dialog.volume = (int16_t)((uint16_t(info[2]) << 8) | info[3]);
    dialog.directory = uint32_t(info[8]) << 24 | uint32_t(info[9]) << 16 |
                       uint32_t(info[10]) << 8 | info[11];
    dialog.path = dialog_directory_;
    return true;
  }
}

bool LeopardClassicFileSystem::read_resource(int descriptor, uint64_t offset,
                                             std::span<uint8_t> bytes) {
  try {
    if (!client_)
      client_ = std::make_shared<ClassixFilesystemClient>(process_.opt_.self_path,
                                                         process_.opt_.sysroot);
    size_t done = 0;
    while (done < bytes.size()) {
      const uint32_t count = static_cast<uint32_t>(std::min<size_t>(bytes.size() - done, 65536));
      std::vector<uint8_t> chunk;
      const int16_t error = client_->read_descriptor(descriptor, offset + done, count, chunk);
      if (error) {
        std::fprintf(stderr, "cocaine: 68k resource read failed: %d\n", error);
        return false;
      }
      std::copy(chunk.begin(), chunk.end(), bytes.begin() + done);
      done += chunk.size();
    }
    return true;
  } catch (const std::exception& exception) {
    std::fprintf(stderr, "cocaine: 68k filesystem service failed: %s\n", exception.what());
    return false;
  }
}

bool LeopardClassicFileSystem::initialize() {
  if (scratch_) return true;
  const uint32_t make_ref = process_.guest_symbol("FSPathMakeRef");
  const uint32_t catalog = process_.guest_symbol("FSGetCatalogInfo");
  const uint32_t set_volume = process_.guest_symbol("HSetVol");
  get_hierarchical_volume_ = process_.guest_symbol("PBHGetVolSync");
  if (!make_ref || !catalog || !set_volume || !get_hierarchical_volume_ ||
      directory_.empty() || directory_.size() > 4095) {
    std::fprintf(stderr, "cocaine: Leopard Classic filesystem bridge is unavailable "
                 "(FSPathMakeRef %d, FSGetCatalogInfo %d, HSetVol %d, PBHGetVolSync %d, directory %d)\n",
                 !!make_ref, !!catalog, !!set_volume, !!get_hierarchical_volume_,
                 !directory_.empty() && directory_.size() <= 4095);
    return false;
  }
  const uint32_t scratch = process_.guest_scratch(kPath + (uint32_t)directory_.size() + 1);
  if (!scratch) {
    std::fprintf(stderr, "cocaine: cannot allocate Classic filesystem bridge memory\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  std::memset(mem.host(scratch), 0, kPath + directory_.size() + 1);
  if (!mem.copy_out(scratch + kPath, directory_.c_str(), directory_.size() + 1)) {
    std::fprintf(stderr, "cocaine: cannot copy Classic application directory\n");
    return false;
  }
  uint32_t result;
  if (!process_.call_guest_checked(thread_, make_ref,
                                   {scratch + kPath, scratch + kRef, scratch + kIsDirectory}, result)) {
    std::fprintf(stderr, "cocaine: Leopard FSPathMakeRef call failed\n");
    return false;
  }
  if ((int32_t)result != 0 || !mem.r8(scratch + kIsDirectory)) {
    std::fprintf(stderr, "cocaine: cannot resolve Classic application directory (error %d)\n",
                 (int32_t)result);
    return false;
  }
  if (!process_.call_guest_checked(thread_, catalog,
                                   {scratch + kRef, 0x14, scratch + kCatalog, 0, 0, 0}, result)) {
    std::fprintf(stderr, "cocaine: Leopard FSGetCatalogInfo call failed\n");
    return false;
  }
  if ((int16_t)result != 0) {
    std::fprintf(stderr, "cocaine: cannot inspect Classic application directory (error %d)\n",
                 (int)(int16_t)result);
    return false;
  }
  const uint32_t volume = (uint32_t)(int32_t)(int16_t)mem.r16(scratch + kCatalog + 2);
  const uint32_t directory = mem.r32(scratch + kCatalog + 8);
  if (!process_.call_guest_checked(thread_, set_volume, {0, volume, directory}, result)) {
    std::fprintf(stderr, "cocaine: Leopard HSetVol call failed\n");
    return false;
  }
  if ((int16_t)result != 0) {
    std::fprintf(stderr, "cocaine: cannot set Classic application directory (error %d)\n",
                 (int)(int16_t)result);
    return false;
  }
  scratch_ = scratch;
  return true;
}

bool LeopardClassicFileSystem::get_volume(bool hierarchical, bool want_name, ClassicVolumeInfo& info) {
  if (!initialize()) return false;
  GuestMemory& mem = process_.memory();
  const uint32_t pb = scratch_ + kParameterBlock;
  const uint32_t name = scratch_ + kVolumeName;
  std::memset(mem.host(pb), 0, 52);
  std::memset(mem.host(name), 0, info.name.size());
  mem.w32(pb + 18, want_name ? name : 0);
  uint32_t result;
  // The 68k runtime translates SetVol into HSetVol and supplies the legacy
  // working-directory reference and name differences itself.
  if (!process_.call_guest_checked(thread_, get_hierarchical_volume_, {pb}, result)) {
    std::fprintf(stderr, "cocaine: Leopard Classic GetVol call failed\n");
    return false;
  }
  info.error = (int16_t)result;
  if (mem.r16(pb + 16) != (uint16_t)info.error) {
    std::fprintf(stderr, "cocaine: inconsistent Leopard Classic GetVol result\n");
    return false;
  }
  if (info.error) return true;
  info.reference = (int16_t)mem.r16(pb + 22);
  if (hierarchical) {
    info.process_id = mem.r32(pb + 28);
    info.volume_reference = (int16_t)mem.r16(pb + 32);
    info.directory_id = mem.r32(pb + 48);
  }
  if (want_name) {
    if (mem.r8(name) > 31 || !mem.copy_in(info.name.data(), name, info.name.size())) {
      std::fprintf(stderr, "cocaine: invalid Leopard Classic volume name\n");
      return false;
    }
  }
  return true;
}

bool LeopardClassicFileSystem::get_application_fcb(bool want_name, ClassicFCBInfo& info) {
  ClassicVolumeInfo volume;
  if (!get_volume(true, false, volume)) return false;
  if (volume.error) {
    info.error = volume.error;
    return true;
  }

  const uint32_t make_ref = process_.guest_symbol("FSPathMakeRef");
  const uint32_t fork_name = process_.guest_symbol("FSGetResourceForkName");
  const uint32_t open_fork = process_.guest_symbol("FSOpenFork");
  const uint32_t get_fcb = process_.guest_symbol("PBGetFCBInfoSync");
  const uint32_t close_fork = process_.guest_symbol("FSCloseFork");
  if (!make_ref || !fork_name || !open_fork || !get_fcb || !close_fork ||
      application_.empty() || application_.size() > 4095) {
    std::fprintf(stderr, "cocaine: Leopard Classic file-control-block bridge is unavailable\n");
    return false;
  }
  constexpr uint32_t kForkName = 80, kFCB = 592, kName = 654;
  constexpr uint32_t kForkRef = 686, kDirectoryFlag = 688, kApplication = 692;
  if (!fcb_scratch_) fcb_scratch_ = process_.guest_scratch(kApplication + (uint32_t)application_.size() + 1);
  if (!fcb_scratch_) {
    std::fprintf(stderr, "cocaine: cannot allocate Classic file-control-block bridge memory\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  std::memset(mem.host(fcb_scratch_), 0, kApplication + application_.size() + 1);
  if (!mem.copy_out(fcb_scratch_ + kApplication, application_.c_str(), application_.size() + 1)) {
    std::fprintf(stderr, "cocaine: cannot copy Classic application path\n");
    return false;
  }
  uint32_t result;
  if (!process_.call_guest_checked(thread_, make_ref,
                                   {fcb_scratch_ + kApplication, fcb_scratch_,
                                    fcb_scratch_ + kDirectoryFlag}, result)) {
    std::fprintf(stderr, "cocaine: Leopard application FSPathMakeRef call failed\n");
    return false;
  }
  if ((int16_t)result || mem.r8(fcb_scratch_ + kDirectoryFlag)) {
    std::fprintf(stderr, "cocaine: cannot resolve Classic application (error %d)\n", (int)(int16_t)result);
    return false;
  }
  if (!process_.call_guest_checked(thread_, fork_name, {fcb_scratch_ + kForkName}, result) ||
      (int16_t)result || mem.r16(fcb_scratch_ + kForkName) > 255) {
    std::fprintf(stderr, "cocaine: cannot obtain Leopard resource fork name\n");
    return false;
  }
  if (!process_.call_guest_checked(thread_, open_fork,
                                   {fcb_scratch_, mem.r16(fcb_scratch_ + kForkName),
                                    fcb_scratch_ + kForkName + 2, 1, fcb_scratch_ + kForkRef}, result)) {
    std::fprintf(stderr, "cocaine: Leopard resource fork open call failed\n");
    return false;
  }
  if ((int16_t)result) {
    info.error = (int16_t)result;
    return true;
  }
  const int16_t reference = (int16_t)mem.r16(fcb_scratch_ + kForkRef);
  const uint32_t pb = fcb_scratch_ + kFCB;
  mem.w32(pb + 18, want_name ? fcb_scratch_ + kName : 0);
  mem.w16(pb + 24, (uint16_t)reference);
  uint32_t fcb_result = 0, close_result = 0;
  const bool queried = process_.call_guest_checked(thread_, get_fcb, {pb}, fcb_result);
  const bool closed = process_.call_guest_checked(thread_, close_fork,
                                                   {(uint32_t)(int32_t)reference}, close_result);
  if (!queried || !closed || (int16_t)close_result) {
    std::fprintf(stderr, "cocaine: Leopard file-control-block query or close failed\n");
    return false;
  }
  info.error = (int16_t)fcb_result;
  if (mem.r16(pb + 16) != (uint16_t)info.error) {
    std::fprintf(stderr, "cocaine: inconsistent Leopard file-control-block result\n");
    return false;
  }
  if (info.error) return true;
  struct stat original{};
  if (fstat(resource_fork_, &original) != 0 || (uint32_t)original.st_ino != mem.r32(pb + 32)) {
    std::fprintf(stderr, "cocaine: Classic application resource fork identity changed\n");
    return false;
  }
  if (!mem.copy_in(info.fields.data(), pb + 32, info.fields.size()) ||
      (want_name && (mem.r8(fcb_scratch_ + kName) > 31 ||
                     !mem.copy_in(info.name.data(), fcb_scratch_ + kName, info.name.size())))) {
    std::fprintf(stderr, "cocaine: invalid Leopard file-control-block data\n");
    return false;
  }
  info.volume_reference = (int16_t)mem.r16(pb + 52);
  info.working_directory_reference = volume.reference;
  return true;
}

bool LeopardClassicFileSystem::open_resource_fork(std::span<const uint8_t> name,
                                                ClassicResourceFork& info) {
  info = {};
  if (name.empty() || name.size() > 255) {
    std::fprintf(stderr, "cocaine: invalid Classic resource filename length\n");
    info.error = -37;
    return true;
  }
  if (!initialize()) return false;
  std::vector<uint8_t> pascal_name(1 + name.size());
  pascal_name[0] = static_cast<uint8_t>(name.size());
  std::copy(name.begin(), name.end(), pascal_name.begin() + 1);
  ClassicFileArgument arguments[4];
  arguments[2].pointer = true;
  arguments[2].bytes = std::move(pascal_name);
  arguments[3].pointer = arguments[3].output = true;
  arguments[3].bytes.resize(70);
  uint32_t result;
  if (!call_file_manager("FSMakeFSSpec", arguments, result)) return false;
  info.error = (int16_t)result;
  if (info.error) return true;
  return open_resource_fork_spec(arguments[3].bytes, info);
}

bool LeopardClassicFileSystem::open_resource_fork_spec(std::span<const uint8_t> spec,
                                                       ClassicResourceFork& info) {
  info = {};
  if (spec.size() != 70 || spec[6] > 63) {
    std::fprintf(stderr, "cocaine: invalid Classic resource file specification\n");
    info.error = -50;
    return true;
  }
  constexpr uint32_t kPathSize = 4096;
  ClassicFileArgument make_ref[2];
  make_ref[0].pointer = true;
  make_ref[0].bytes.assign(spec.begin(), spec.end());
  make_ref[1].pointer = make_ref[1].output = true;
  make_ref[1].bytes.resize(80);
  uint32_t result;
  if (!call_file_manager("FSpMakeFSRef", make_ref, result)) return false;
  info.error = (int16_t)result;
  if (info.error) return true;
  ClassicFileArgument make_path[3];
  make_path[0].pointer = true;
  make_path[0].bytes = std::move(make_ref[1].bytes);
  make_path[1].pointer = make_path[1].output = true;
  make_path[1].bytes.resize(kPathSize);
  make_path[2].value = kPathSize;
  if (!call_file_manager("FSRefMakePath", make_path, result)) return false;
  info.error = (int16_t)result;
  if (info.error) return true;
  const auto& bytes = make_path[1].bytes;
  const auto end = std::find(bytes.begin(), bytes.end(), 0);
  if (end == bytes.end() || bytes[0] != '/') {
    std::fprintf(stderr, "cocaine: invalid Leopard Classic resource path\n");
    return false;
  }
  const std::string path(bytes.begin(), end);
  const std::string host = process_.host_path(path) + "/..namedfork/rsrc";
  info.descriptor = ::open(host.c_str(), O_RDONLY | O_CLOEXEC);
  if (info.descriptor < 0) {
    switch (errno) {
      case ENOENT: info.error = -43; break;
      case ENOTDIR: info.error = -120; break;
      case EACCES: case EPERM: info.error = -54; break;
      case EMFILE: case ENFILE: info.error = -42; break;
      case ENOMEM: info.error = -108; break;
      default: info.error = -36; break;
    }
  }
  return true;
}

bool LeopardClassicFileSystem::call_file_manager(const char* routine,
                                                 std::span<ClassicFileArgument> arguments,
                                                 uint32_t& result) {
  if (!initialize()) return false;
  uint32_t function;
  if (const auto found = routines_.find(routine); found != routines_.end()) {
    function = found->second;
  } else {
    function = process_.guest_symbol(routine);
    if (!function) {
      std::fprintf(stderr, "cocaine: Leopard File Manager routine %s is unavailable\n", routine);
      return false;
    }
    routines_.emplace(routine, function);
  }
  std::vector<uint64_t> offsets(arguments.size());
  uint64_t total = 0;
  for (size_t i = 0; i < arguments.size(); ++i) {
    if (!arguments[i].pointer) continue;
    offsets[i] = total;
    total += (std::max<uint64_t>(arguments[i].bytes.size(), 1) + 15) & ~uint64_t(15);
    for (const auto& [offset, target] : arguments[i].links)
      if (target >= arguments.size() || !arguments[target].pointer ||
          (uint64_t)offset + 4 > arguments[i].bytes.size()) {
        std::fprintf(stderr, "cocaine: invalid Leopard File Manager argument link\n");
        return false;
      }
  }
  if (total > 0x10000000) {
    std::fprintf(stderr, "cocaine: Leopard File Manager transfer is too large\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  if (total > transfer_size_) {
    if (transfer_) mem.unmap(transfer_, transfer_size_);
    transfer_ = transfer_size_ = 0;
    const uint32_t size = (uint32_t)std::max<uint64_t>((total + 0xffff) & ~uint64_t(0xffff), 0x10000);
    const uint32_t at = mem.find_free(size, 0x10000000u, 0xC0000000u);
    if (!at || !mem.map(at, size, GuestMemory::kRead | GuestMemory::kWrite)) {
      std::fprintf(stderr, "cocaine: cannot map Leopard File Manager transfer memory\n");
      return false;
    }
    transfer_ = at;
    transfer_size_ = size;
  }
  const auto address = [&](size_t index) { return transfer_ + (uint32_t)offsets[index]; };
  std::vector<Process::GuestArg> words;
  for (size_t i = 0; i < arguments.size(); ++i) {
    const auto& argument = arguments[i];
    if (!argument.pointer) {
      words.push_back({argument.value});
      continue;
    }
    if (!argument.bytes.empty() &&
        !mem.copy_out(address(i), argument.bytes.data(), argument.bytes.size())) return false;
    for (const auto& [offset, target] : argument.links) mem.w32(address(i) + offset, address(target));
    words.push_back({address(i)});
  }
  if (!process_.call_guest_args_checked(thread_, function, words, result)) {
    std::fprintf(stderr, "cocaine: Leopard %s call failed\n", routine);
    return false;
  }
  for (size_t i = 0; i < arguments.size(); ++i) {
    auto& argument = arguments[i];
    if (!argument.pointer || !argument.output || argument.bytes.empty()) continue;
    std::vector<uint8_t> original;
    for (const auto& link : argument.links)
      original.insert(original.end(), argument.bytes.begin() + link.first,
                      argument.bytes.begin() + link.first + 4);
    if (!mem.copy_in(argument.bytes.data(), address(i), argument.bytes.size())) return false;
    size_t restored = 0;
    for (const auto& link : argument.links) {
      std::copy_n(original.begin() + restored, 4, argument.bytes.begin() + link.first);
      restored += 4;
    }
  }
  return true;
}
