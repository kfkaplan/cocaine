#include "kernel/classix_standard_file.h"

#include "InterfaceLib.h"
#include "Prototypes.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
uint32_t read32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

void put16(uint8_t* p, uint16_t value) {
  p[0] = value >> 8;
  p[1] = value;
}

void put32(uint8_t* p, uint32_t value) {
  put16(p, value >> 16);
  put16(p + 2, value);
}

std::string pascal(Common::Allocator& allocator, uint32_t address) {
  if (!address) return {};
  uint8_t length;
  if (!allocator.ReadGuestMemory(address, &length, 1) ||
      uint64_t(address) + 1 + length > uint64_t(UINT32_MAX) + 1)
    throw std::invalid_argument("Invalid Standard File prompt");
  std::string result(length, '\0');
  if (length && !allocator.ReadGuestMemory(address + 1, result.data(), length))
    throw std::invalid_argument("Invalid Standard File prompt");
  return result;
}

bool excluded(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
              uint32_t filter, const ClassixFileChoice& choice,
              ClassixOpenRoot open_root) {
  if (!filter || choice.folder) return false;
  auto storage = globals->allocator.AllocateAuto("Standard File filter catalog", 108 + 32);
  auto* bytes = storage.ToPointer<uint8_t>();
  std::memset(bytes, 0, 108 + 32);
  const uint32_t address = globals->allocator.ToIntPtr(bytes);
  put32(bytes + 18, address + 108);
  put16(bytes + 22, static_cast<uint16_t>(-100));
  put32(bytes + 48, choice.directory);
  bytes[108] = static_cast<uint8_t>(choice.result_name.size());
  std::memcpy(bytes + 109, choice.result_name.data(), choice.result_name.size());
  PPCVM::MachineState call = *state;
  call.r3 = address;
  classix_get_cat_info(globals, &call, open_root);
  if (static_cast<int16_t>(call.r3)) return true;
  call = *state;
  call.r3 = filter;
  call.r4 = 0xd0; // Pascal Boolean FileFilter(CInfoPBPtr).
  call.r5 = address;
  InterfaceLib_CallUniversalProc(globals, &call);
  return static_cast<uint8_t>(call.r3) != 0;
}

}

extern "C" void classix_standard_file(InterfaceLib::Globals* globals,
    PPCVM::MachineState* state, bool standard_reply, ClassixOpenRoot open_root,
    ClassixFileChooser chooser) {
  auto& allocator = globals->allocator;
  const uint32_t reply = standard_reply ? state->r6 : state->r9;
  const size_t size = standard_reply ? 88 : 74;
  if (!reply || !allocator.IsGuestMemoryAccessible(reply, size)) return;
  std::array<uint8_t, 88> output{};
  // Cancel first, including exceptions, malformed input, and unsupported hooks.
  // Snapshot all arguments before writing: callers may alias the input and reply.
  const uint32_t point = standard_reply ? UINT32_MAX : state->r3;
  const uint32_t prompt_address = standard_reply ? 0 : state->r4;
  const uint32_t filter = standard_reply ? state->r3 : state->r5;
  const int16_t count = static_cast<int16_t>(standard_reply ? state->r4 : state->r6);
  const uint32_t types_address = standard_reply ? state->r5 : state->r7;
  const uint32_t hook = standard_reply ? 0 : state->r8;
  if (!chooser) {
    classix_native_standard_file(globals, state, standard_reply, false, open_root);
    return;
  }
  try {
    const std::string prompt = pascal(allocator, prompt_address);
    std::array<uint8_t, 16> types{};
    const bool valid_types = count >= -1 && count <= 4 &&
        (count <= 0 || (types_address &&
          allocator.ReadGuestMemory(types_address, types.data(), count * 4)));
    allocator.WriteGuestMemory(reply, output.data(), size);
    if (!valid_types) return;
    if (hook) {
      std::fprintf(stderr, "Classix Standard File: dialog hooks require a guest dialog; cancelled\n");
      return;
    }
    uint32_t directory = globals->classixStandardFileDirectory ?
        globals->classixStandardFileDirectory : globals->classixDefaultDirectory;
    for (;;) {
      std::vector<ClassixFileChoice> entries;
      if (classix_file_choices(globals, directory, open_root, entries)) {
        if (directory == 2) return;
        directory = 2;
        continue;
      }
      entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const auto& entry) {
        if (entry.folder) return false;
        bool matches = count == -1;
        for (int i = 0; i < count; ++i)
          matches |= read32(types.data() + i * 4) == entry.type;
        return !matches || excluded(globals, state, filter, entry, open_root);
      }), entries.end());
      std::string folder = directory == 2 ? "Classic documents" :
          directory == 3 ? "Application folder" : "Macintosh HD";
      const auto location = globals->classixDirectories.find(directory);
      if (location != globals->classixDirectories.end()) {
        const auto slash = location->second.second.find_last_of('/');
        folder = location->second.second.substr(slash == std::string::npos ? 0 : slash + 1);
      }
      const int32_t selection = chooser(globals, point, prompt, folder, entries);
      if (!selection) {
        globals->classixStandardFileDirectory = directory;
        return;
      }
      if (selection == -1) {
        const uint32_t parent = classix_parent_directory(globals, directory);
        if (parent) directory = parent;
        continue;
      }
      if (selection == -2 || selection == -3) {
        if (selection == -2 || !globals->classixApplicationDirectory.empty())
          directory = selection == -2 ? 2 : 3;
        continue;
      }
      if (selection < 1 || static_cast<size_t>(selection) > entries.size()) return;
      const auto selected = entries[static_cast<size_t>(selection) - 1];
      if (!classix_validate_file_choice(globals, directory, selected, open_root)) continue;
      if (selected.folder) {
        directory = selected.directory;
        continue;
      }
      if (excluded(globals, state, filter, selected, open_root)) continue;
      if (!classix_validate_file_choice(globals, directory, selected, open_root)) continue;
      put32(output.data() + 2, selected.type);
      if (standard_reply) {
        put16(output.data() + 6, static_cast<uint16_t>(-100));
        put32(output.data() + 8, selected.directory);
        output[12] = static_cast<uint8_t>(selected.result_name.size());
        std::memcpy(output.data() + 13, selected.result_name.data(), selected.result_name.size());
      } else {
        const int16_t wd = classix_working_directory(globals, selected.directory);
        if (!wd) return;
        put16(output.data() + 6, static_cast<uint16_t>(wd));
        output[10] = static_cast<uint8_t>(selected.result_name.size());
        std::memcpy(output.data() + 11, selected.result_name.data(), selected.result_name.size());
      }
      output[0] = 1;
      if (allocator.WriteGuestMemory(reply, output.data(), size))
        globals->classixStandardFileDirectory = directory;
      return;
    }
  } catch (const std::exception& exception) {
    output.fill(0);
    allocator.WriteGuestMemory(reply, output.data(), size);
    std::fprintf(stderr, "Classix Standard File: cancelled (%s)\n", exception.what());
  }
}

namespace {
ClassixNativeFileReply choose_native(InterfaceLib::Globals* globals, bool save,
    const std::string& prompt, const std::string& directory,
    const std::string& suggested, const std::string& error) {
  if (!globals->uiChannel) return {};
  return globals->ipc().PerformAction<ClassixNativeFileReply>(
      InterfaceLib::IPCMessage::ChooseNativeFile, save, prompt, directory, suggested, error);
}
}

extern "C" void classix_native_standard_file(InterfaceLib::Globals* globals,
    PPCVM::MachineState* state, bool standard_reply, bool save, ClassixOpenRoot open_root,
    ClassixNativeChooser chooser) {
  auto& allocator = globals->allocator;
  const uint32_t reply = save ? (standard_reply ? state->r5 : state->r7) :
                                (standard_reply ? state->r6 : state->r9);
  const size_t size = standard_reply ? 88 : 74;
  if (!reply || !allocator.IsGuestMemoryAccessible(reply, size)) return;
  std::array<uint8_t, 88> output{};
  const uint32_t prompt_address = save ? (standard_reply ? state->r3 : state->r4) :
                                        (standard_reply ? 0 : state->r4);
  const uint32_t name_address = save ? (standard_reply ? state->r4 : state->r5) : 0;
  const uint32_t filter = save ? 0 : (standard_reply ? state->r3 : state->r5);
  const int16_t count = save ? 0 : static_cast<int16_t>(standard_reply ? state->r4 : state->r6);
  const uint32_t types_address = save ? 0 : (standard_reply ? state->r5 : state->r7);
  const uint32_t hook = !save && !standard_reply ? state->r8 : 0;
  try {
    const std::string prompt = pascal(allocator, prompt_address);
    std::string suggested = pascal(allocator, name_address);
    std::array<uint8_t, 16> types{};
    const bool valid_types = save || (count >= -1 && count <= 4 &&
        (count <= 0 || (types_address &&
          allocator.ReadGuestMemory(types_address, types.data(), count * 4))));
    allocator.WriteGuestMemory(reply, output.data(), size);
    if (!valid_types) return;
    if (hook) {
      std::fprintf(stderr, "Classix Standard File: dialog hooks require a guest dialog; cancelled\n");
      return;
    }
    if (!chooser) chooser = choose_native;
    uint32_t directory = globals->classixStandardFileDirectory ?
        globals->classixStandardFileDirectory : globals->classixDefaultDirectory;
    std::string folder;
    if (!classix_dialog_directory_path(globals, directory, open_root, folder)) {
      directory = 2;
      if (!classix_dialog_directory_path(globals, directory, open_root, folder)) {
        std::fprintf(stderr, "Classix Standard File: cannot open initial directory\n");
        return;
      }
    }
    std::string error;
    for (;;) {
      const auto answer = chooser(globals, save, prompt, folder, suggested, error);
      error.clear();
      if (!answer.code) return;
      if (answer.code == -1) {
        error = "Classic filenames must be at most 31 Mac Roman characters without a colon.";
        continue;
      }
      if (answer.code != 1 || !std::memchr(answer.path, 0, sizeof(answer.path)) ||
          answer.name[0] == 0 || answer.name[0] > 31) {
        std::fprintf(stderr, "Classix Standard File: invalid native panel reply\n");
        return;
      }
      const std::string path(answer.path);
      const size_t slash = path.find_last_of('/');
      const std::string name(reinterpret_cast<const char*>(answer.name + 1), answer.name[0]);
      std::string catalog_name;
      if (slash == std::string::npos || slash + 1 == path.size() ||
          !classix_catalog_name(path.substr(slash + 1), catalog_name) ||
          catalog_name != name || name.find(':') != std::string::npos) {
        error = "The selected filename cannot be used by a Classic application.";
        continue;
      }
      const std::string parent = slash ? path.substr(0, slash) : "/";
      uint32_t selected_directory;
      if (!classix_dialog_directory(globals, parent, open_root, save, selected_directory)) {
        error = "This folder is protected or is not accessible to the Classic application.";
        continue;
      }
      directory = selected_directory;
      if (!classix_dialog_directory_path(globals, directory, open_root, folder)) {
        error = "The selected folder is no longer available.";
        continue;
      }
      const std::string host = path.substr(slash + 1);
      bool replacing = false;
      std::string result_name = name;
      if (save) {
        suggested = name;
        if (classix_writable_filename_error(globals, directory, host, open_root)) {
          error = "This file is protected or is not accessible to the Classic application.";
          continue;
        }
        const int fd = classix_open_writable_directory(globals, directory, open_root);
        if (fd < 0) {
          error = "The selected folder is no longer writable.";
          continue;
        }
        struct stat status{};
        replacing = ::fstatat(fd, host.c_str(), &status, AT_SYMLINK_NOFOLLOW) == 0;
        const int stat_error = errno;
        if (replacing) {
          const int target = classix_open_item(globals, directory, fd, host,
              O_RDONLY | O_NONBLOCK, open_root, true);
          const bool valid = target >= 0 && ::fstat(target, &status) == 0 &&
                             S_ISREG(status.st_mode);
          if (target >= 0) ::close(target);
          if (!valid) {
            ::close(fd);
            error = "This file is protected or is not available for replacement.";
            continue;
          }
        }
        ::close(fd);
        if (!replacing && stat_error != ENOENT) {
          error = "The selected file could not be inspected.";
          continue;
        }
      } else {
        ClassixFileChoice choice;
        if (!classix_file_choice(globals, directory, host, open_root, choice) || choice.folder) {
          error = "The Classic application cannot open this file.";
          continue;
        }
        bool matches = count == -1;
        for (int i = 0; i < count; ++i) matches |= read32(types.data() + i * 4) == choice.type;
        if (!matches || excluded(globals, state, filter, choice, open_root) ||
            !classix_validate_file_choice(globals, directory, choice, open_root)) {
          error = "This file is not supported or is no longer available.";
          continue;
        }
        put32(output.data() + 2, choice.type);
        selected_directory = choice.directory;
        result_name = choice.result_name;
      }
      if (standard_reply) {
        output[1] = replacing;
        put16(output.data() + 6, static_cast<uint16_t>(-100));
        put32(output.data() + 8, selected_directory);
        output[12] = static_cast<uint8_t>(result_name.size());
        std::memcpy(output.data() + 13, result_name.data(), result_name.size());
      } else {
        const int16_t wd = classix_working_directory(globals, selected_directory);
        if (!wd) return;
        put16(output.data() + 6, static_cast<uint16_t>(wd));
        output[10] = static_cast<uint8_t>(result_name.size());
        std::memcpy(output.data() + 11, result_name.data(), result_name.size());
      }
      output[0] = 1;
      if (allocator.WriteGuestMemory(reply, output.data(), size))
        globals->classixStandardFileDirectory = directory;
      return;
    }
  } catch (const std::exception& exception) {
    output.fill(0);
    allocator.WriteGuestMemory(reply, output.data(), size);
    std::fprintf(stderr, "Classix Standard File: cancelled (%s)\n", exception.what());
  }
}

extern "C" void classix_standard_put_file(InterfaceLib::Globals* globals,
    PPCVM::MachineState* state, bool standard_reply, ClassixOpenRoot open_root) {
  classix_native_standard_file(globals, state, standard_reply, true, open_root);
}
