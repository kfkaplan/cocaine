#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class ClassixFilesystemClient {
 public:
  ClassixFilesystemClient(const std::string& launcher, const std::string& sysroot);
  ~ClassixFilesystemClient();
  ClassixFilesystemClient(const ClassixFilesystemClient&) = delete;
  ClassixFilesystemClient& operator=(const ClassixFilesystemClient&) = delete;

  int16_t request(uint8_t operation, const std::vector<uint8_t>& input,
                  std::vector<uint8_t>& output);
  int16_t open_descriptor(int descriptor, bool resource, uint8_t permission,
                          std::vector<uint8_t>& output);
  int16_t finder_info(int descriptor, std::vector<uint8_t>& output);
  int16_t set_finder_info(int descriptor, const std::vector<uint8_t>& input);
  int16_t catalog_info(int descriptor, std::vector<uint8_t>& output);
  int16_t new_alias(int descriptor, int source, std::vector<uint8_t>& output,
                    bool minimal = false);
  int16_t resolve_alias(int source, const std::vector<uint8_t>& alias,
                        std::vector<uint8_t>& output);
  int16_t resolve_alias_file(int descriptor, bool chains, std::vector<uint8_t>& output);
  int16_t list_directory(int descriptor, std::vector<std::string>& names, size_t limit);
  int16_t write_resource(int descriptor, const std::vector<uint8_t>& bytes);
  int16_t read_descriptor(int descriptor, uint64_t position, uint32_t length,
                          std::vector<uint8_t>& output);
  // QuickTime objects belong to this persistent Leopard process.
  int16_t quicktime_request(const std::vector<uint8_t>& input,
                            std::vector<uint8_t>& output, int descriptor = -1);

 private:
  int16_t request_with_descriptor(uint8_t operation, const std::vector<uint8_t>& input,
                                  std::vector<uint8_t>& output, int descriptor);
  int socket_ = -1;
  int pid_ = -1;
  std::mutex mutex_;
};

struct ClassixRemoteFork {
  std::shared_ptr<ClassixFilesystemClient> client;
  int16_t reference;
  ~ClassixRemoteFork();
  int16_t close();
};

// Leopard's FSGetCatalogInfo for an open node. Dates are UTC seconds
// since 1904. `configured` is false when the service isn't running or
// Leopard can't reach the node by path; the caller then reads the descriptor.
struct ClassixCatalogInfo {
  bool directory = false;
  uint32_t created = 0, modified = 0, backup = 0;
  uint64_t data_length = 0, data_allocated = 0, resource_length = 0, resource_allocated = 0;
};

extern "C" void classix_configure_filesystem(const char* launcher, const char* sysroot);
std::shared_ptr<ClassixFilesystemClient> classix_quicktime_client();
std::shared_ptr<ClassixRemoteFork> classix_open_remote_fork(
    int descriptor, bool resource, uint8_t permission, int16_t& error);
int16_t classix_remote_finder_info(int descriptor, std::vector<uint8_t>& info,
                                   bool& configured);
int16_t classix_remote_set_finder_info(int descriptor, const std::vector<uint8_t>& info,
                                       bool& configured);
int16_t classix_remote_catalog_info(int descriptor, ClassixCatalogInfo& info,
                                    bool& configured);
int16_t classix_remote_new_alias(int descriptor, int source, std::vector<uint8_t>& output,
                                bool minimal);
int16_t classix_remote_resolve_alias(int source, const std::vector<uint8_t>& alias,
                                    std::vector<uint8_t>& output);
int16_t classix_remote_resolve_alias_file(int descriptor, bool chains,
                                         std::vector<uint8_t>& output);
int16_t classix_remote_list_directory(int descriptor, std::vector<std::string>& names,
                                     size_t limit, bool& configured);
int16_t classix_remote_write_resource(int descriptor, const std::vector<uint8_t>& bytes,
                                     bool& configured);
int16_t classix_write_managed_fork(int descriptor, bool resource,
                                  const std::vector<uint8_t>& bytes, bool& configured);
int16_t classix_remote_fork_resize(const ClassixRemoteFork& fork, int64_t size);
int16_t classix_remote_fork_size(const ClassixRemoteFork& fork, int64_t& size);
int16_t classix_remote_fork_transfer(const ClassixRemoteFork& fork, bool write,
                                     int64_t position, std::vector<uint8_t>& bytes,
                                     uint32_t& actual);
