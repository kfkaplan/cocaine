#pragma once

#include <cstdint>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }
struct ClassixRemoteFork;

struct ClassixOpenFile {
  int16_t reference;
  uint32_t directory;
  uint32_t file_id;
  bool writable;
  bool shared_write;
  std::string name;
  std::shared_ptr<int> descriptor;
  int16_t metadata_error = 0;
  int16_t name_error = 0;
  bool resource_fork = true;
  // A resource fork opened as bytes (OpenRF), not through the Resource Manager.
  bool resource_stream = false;
  bool readable = true;
  int32_t resource_position = 0;
  std::shared_ptr<ClassixRemoteFork> remote;
};

using ClassixOpenRoot = int (*)();

struct ClassixFileChoice {
  std::string name; // MacRoman catalog name, never a host path.
  uint32_t directory = 0;
  uint32_t type = 0;
  bool folder = false;
  uint64_t device = 0;
  uint64_t inode = 0;
  std::string result_name;
  uint64_t target_device = 0;
  uint64_t target_inode = 0;
};

int16_t classix_file_choices(InterfaceLib::Globals*, uint32_t, ClassixOpenRoot,
                             std::vector<ClassixFileChoice>&);
bool classix_file_choice(InterfaceLib::Globals*, uint32_t, const std::string& host_name,
                         ClassixOpenRoot, ClassixFileChoice&);
bool classix_validate_file_choice(InterfaceLib::Globals*, uint32_t,
                                  const ClassixFileChoice&, ClassixOpenRoot);
bool classix_dialog_directory(InterfaceLib::Globals*, const std::string& path,
                              ClassixOpenRoot, bool write, uint32_t& directory);
bool classix_dialog_directory_path(InterfaceLib::Globals*, uint32_t directory,
                                   ClassixOpenRoot, std::string& path);
uint32_t classix_parent_directory(InterfaceLib::Globals*, uint32_t);
bool classix_resolve_file_volume(InterfaceLib::Globals*, int16_t, uint32_t&);
int16_t classix_working_directory(InterfaceLib::Globals*, uint32_t);
void classix_get_working_directory_info(InterfaceLib::Globals*, PPCVM::MachineState*);

void classix_initialize_application_directory(InterfaceLib::Globals*, const std::string&);
void classix_register_resource_fork(InterfaceLib::Globals*, int16_t, uint32_t,
                                   const std::string&, int, bool, bool);
void classix_register_application_fork(InterfaceLib::Globals*, int16_t,
                                      const std::string&, const std::string&);
int16_t classix_read_resource_fork(int, std::vector<uint8_t>&);
void classix_get_fcb_info(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_get_cat_info(InterfaceLib::Globals*, PPCVM::MachineState*, ClassixOpenRoot);
void classix_get_finfo(InterfaceLib::Globals*, PPCVM::MachineState*, ClassixOpenRoot);
void classix_set_finfo(InterfaceLib::Globals*, PPCVM::MachineState*, ClassixOpenRoot);
int classix_open_directory(InterfaceLib::Globals*, uint32_t, ClassixOpenRoot);
int classix_open_writable_directory(InterfaceLib::Globals*, uint32_t, ClassixOpenRoot);
int classix_check_descriptor(InterfaceLib::Globals*, uint32_t, int, ClassixOpenRoot, bool);
int classix_open_item(InterfaceLib::Globals*, uint32_t, int, const std::string&,
                      int, ClassixOpenRoot, bool);
int16_t classix_writable_filename_error(InterfaceLib::Globals*, uint32_t,
                                        const std::string&, ClassixOpenRoot);
int16_t classix_filename_error(InterfaceLib::Globals*, uint32_t, const std::string&);
std::string classix_mac_filename(const std::string&);
int16_t classix_open_data_fork(InterfaceLib::Globals*, uint32_t directory,
                              const std::string& name, uint8_t permission,
                              uint32_t output, ClassixOpenRoot, bool resource = false);
int16_t classix_close_data_fork(InterfaceLib::Globals*, int16_t reference);
// Open an FSSpec through the same sandbox and sharing rules as the File Manager.
int16_t classix_open_spec_data_fork(InterfaceLib::Globals*, uint32_t spec,
                                    uint8_t permission, uint32_t reference_out);
int16_t classix_delete_file(InterfaceLib::Globals*, uint32_t directory,
                            const std::string& name, ClassixOpenRoot);
void classix_get_eof(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_get_fpos(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_set_fpos(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_file_io(InterfaceLib::Globals*, PPCVM::MachineState*, bool write);
void classix_set_eof(InterfaceLib::Globals*, PPCVM::MachineState*);
int16_t classix_read_sound_file(InterfaceLib::Globals*, int16_t reference,
                               std::vector<uint8_t>& bytes);
void classix_make_fsspec(InterfaceLib::Globals*, PPCVM::MachineState*, ClassixOpenRoot);
void classix_resolve_alias_file(InterfaceLib::Globals*, PPCVM::MachineState*, ClassixOpenRoot);
void classix_new_alias(InterfaceLib::Globals*, PPCVM::MachineState*, ClassixOpenRoot, bool);
void classix_resolve_alias(InterfaceLib::Globals*, PPCVM::MachineState*, ClassixOpenRoot);

int16_t classix_errno_error(int);
uint32_t classix_directory_root(InterfaceLib::Globals*, uint32_t directory);
uint32_t classix_child_directory(InterfaceLib::Globals*, uint32_t directory,
                                 const std::string& host_name);
int16_t classix_create_file(InterfaceLib::Globals*, uint32_t directory, const std::string& name,
                            uint32_t creator, uint32_t type, ClassixOpenRoot);
int16_t classix_create_directory(InterfaceLib::Globals*, uint32_t directory,
                                 const std::string& name, uint32_t& created, ClassixOpenRoot);
int16_t classix_rename_file(InterfaceLib::Globals*, uint32_t directory, const std::string& name,
                            const std::string& new_name, ClassixOpenRoot);
int16_t classix_move_file(InterfaceLib::Globals*, uint32_t directory, const std::string& name,
                          uint32_t destination, ClassixOpenRoot);
int16_t classix_exchange_files(InterfaceLib::Globals*, uint32_t directory, const std::string& name,
                               uint32_t other_directory, const std::string& other_name,
                               ClassixOpenRoot);
int16_t classix_set_file_lock(InterfaceLib::Globals*, uint32_t directory, const std::string& name,
                              bool locked, ClassixOpenRoot);
// A host (UTF-8) name as a MacRoman catalog name; false if it has no such form.
bool classix_catalog_name(const std::string& host_name, std::string& mac_name);
// A folder's own host name; empty for the volume roots.
std::string classix_directory_host_name(InterfaceLib::Globals*, uint32_t directory);
