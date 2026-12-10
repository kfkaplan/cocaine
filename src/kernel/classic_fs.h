#pragma once

#include <unordered_map>

#include "kernel/classic68k.h"

class ClassixFilesystemClient;
class Process;
struct Thread;

class LeopardClassicFileSystem final : public ClassicFileSystem {
 public:
  LeopardClassicFileSystem(Process& process, Thread& thread, const std::string& directory,
                           const std::string& application, int resource_fork);
  bool get_volume(bool hierarchical, bool want_name, ClassicVolumeInfo& info) override;
  bool get_application_fcb(bool want_name, ClassicFCBInfo& info) override;
  bool read_resource(int descriptor, uint64_t offset, std::span<uint8_t> bytes) override;
  bool open_resource_fork(std::span<const uint8_t> name, ClassicResourceFork& info) override;
  bool open_resource_fork_spec(std::span<const uint8_t> spec, ClassicResourceFork& info) override;
  bool call_file_manager(const char* routine, std::span<ClassicFileArgument> arguments,
                         uint32_t& result) override;
  bool standard_file_dialog(ClassicFileDialog& dialog) override;
  bool native_standard_file_dialog() const override { return true; }

 private:
  bool initialize();

  Process& process_;
  Thread& thread_;
  std::string directory_;
  std::string application_;
  int resource_fork_;
  uint32_t scratch_ = 0, fcb_scratch_ = 0;
  uint32_t transfer_ = 0, transfer_size_ = 0;
  uint32_t get_hierarchical_volume_ = 0;
  std::unordered_map<std::string, uint32_t> routines_;
  std::shared_ptr<ClassixFilesystemClient> client_;
  std::string dialog_directory_;
};
