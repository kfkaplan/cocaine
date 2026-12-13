#include "kernel/classix_filesystem_client.h"

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <stdexcept>

extern char** environ;

namespace {
const char kGuestScript[] =
#include "classic_filesystem_guest.inc"
;
constexpr size_t kMaxPayload = 1024 * 1024;
std::mutex configuration_mutex;
std::string configured_launcher, configured_sysroot;
std::shared_ptr<ClassixFilesystemClient> configured_client;
using Clock = std::chrono::steady_clock;

void ready(int fd, bool sending, Clock::time_point deadline) {
  for (;;) {
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - Clock::now()).count();
    if (remaining <= 0) throw std::runtime_error("Leopard filesystem service timed out");
    pollfd event{fd, static_cast<short>(sending ? POLLOUT : POLLIN), 0};
    int ready;
    do { ready = poll(&event, 1, static_cast<int>(remaining)); }
    while (ready < 0 && errno == EINTR);
    if (ready <= 0 || (event.revents & (POLLERR | POLLNVAL)))
      throw std::runtime_error("Leopard filesystem service socket failed");
    return;
  }
}

void transfer(int fd, const uint8_t* input, uint8_t* output, size_t size,
              Clock::time_point deadline) {
  while (size) {
    const bool sending = input != nullptr;
    ready(fd, sending, deadline);
    const ssize_t count = sending ? send(fd, input, size, MSG_DONTWAIT)
                                  : recv(fd, output, size, MSG_DONTWAIT);
    if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (count <= 0) throw std::runtime_error("Leopard filesystem service disconnected");
    if (sending) input += count;
    else output += count;
    size -= static_cast<size_t>(count);
  }
}
}

ClassixFilesystemClient::ClassixFilesystemClient(const std::string& launcher,
                                                 const std::string& sysroot) {
  int sockets[2];
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0)
    throw std::runtime_error(std::string("Leopard filesystem socket: ") + std::strerror(errno));
  int no_signal = 1;
  if (setsockopt(sockets[0], SOL_SOCKET, SO_NOSIGPIPE, &no_signal, sizeof(no_signal)) != 0 ||
      fcntl(sockets[0], F_SETFD, FD_CLOEXEC) != 0 ||
      fcntl(sockets[1], F_SETFD, FD_CLOEXEC) != 0) {
    const std::string error = std::strerror(errno);
    close(sockets[0]);
    close(sockets[1]);
    throw std::runtime_error("Leopard filesystem socket setup: " + error);
  }

  std::vector<std::string> arguments = {
      launcher, "--sysroot", sysroot, "--arch", "ppc",
      "--env", "PYTHONDONTWRITEBYTECODE=1", "--env", "COCAINE_FILESYSTEM_SOCKET=1",
      "--env", "COCAINE_NO_VIEWER=1", "--",
      sysroot + "/usr/bin/python2.5", "-c", kGuestScript};
  std::vector<char*> argv;
  for (auto& argument : arguments) argv.push_back(argument.data());
  argv.push_back(nullptr);
  std::vector<char*> environment;
  for (char** item = environ; *item; ++item)
    if (std::strncmp(*item, "PYTHON", 6) != 0 &&
        std::strncmp(*item, "DYLD_", 5) != 0)
      environment.push_back(*item);
  environment.push_back(nullptr);
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attributes;
  int error = posix_spawn_file_actions_init(&actions);
  if (error) {
    close(sockets[0]); close(sockets[1]);
    throw std::runtime_error(std::string("Leopard filesystem spawn setup: ") + std::strerror(error));
  }
  error = posix_spawn_file_actions_adddup2(&actions, sockets[1], STDIN_FILENO);
  if (!error) error = posix_spawn_file_actions_adddup2(&actions, sockets[1], STDOUT_FILENO);
  if (!error) error = posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDERR_FILENO);
  bool attributes_initialized = false;
  if (!error) {
    error = posix_spawnattr_init(&attributes);
    attributes_initialized = !error;
  }
  if (!error) error = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
  pid_t child = -1;
  if (!error) error = posix_spawn(&child, launcher.c_str(), &actions, &attributes,
                                  argv.data(), environment.data());
  if (attributes_initialized) posix_spawnattr_destroy(&attributes);
  posix_spawn_file_actions_destroy(&actions);
  close(sockets[1]);
  if (error) {
    close(sockets[0]);
    throw std::runtime_error(std::string("Cannot start Leopard filesystem service: ") +
                             std::strerror(error));
  }
  socket_ = sockets[0];
  pid_ = child;
}

ClassixFilesystemClient::~ClassixFilesystemClient() {
  if (socket_ >= 0) close(socket_);
  if (pid_ > 0) {
    kill(pid_, SIGKILL);
    while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
  }
}

int16_t ClassixFilesystemClient::request(uint8_t operation, const std::vector<uint8_t>& input,
                                         std::vector<uint8_t>& output) {
  return request_with_descriptor(operation, input, output, -1);
}

int16_t ClassixFilesystemClient::open_descriptor(int descriptor, bool resource, uint8_t permission,
                                                  std::vector<uint8_t>& output) {
  return request_with_descriptor('D', {static_cast<uint8_t>(resource), permission}, output,
                                 descriptor);
}

int16_t ClassixFilesystemClient::quicktime_request(const std::vector<uint8_t>& input,
                                                    std::vector<uint8_t>& output,
                                                    int descriptor) {
  return request_with_descriptor('x', input, output, descriptor);
}

int16_t ClassixFilesystemClient::finder_info(int descriptor, std::vector<uint8_t>& output) {
  return request_with_descriptor('I', {}, output, descriptor);
}

int16_t ClassixFilesystemClient::set_finder_info(int descriptor, const std::vector<uint8_t>& input) {
  std::vector<uint8_t> output;
  const int16_t error = request_with_descriptor('H', input, output, descriptor);
  if (!error && !output.empty()) throw std::runtime_error("Invalid Finder info update response");
  return error;
}

int16_t ClassixFilesystemClient::catalog_info(int descriptor, std::vector<uint8_t>& output) {
  return request_with_descriptor('M', {}, output, descriptor);
}

namespace {
int16_t alias_source(int descriptor, std::vector<uint8_t>& input) {
  input = {0, 0};
  if (descriptor < 0) return 0;
  char path[PATH_MAX];
  struct stat status{};
  if (fcntl(descriptor, F_GETPATH, path) < 0 || fstat(descriptor, &status) < 0)
    return -36;
  const size_t length = std::strlen(path);
  if (!length || length > 4095) return -50;
  input[0] = length >> 8;
  input[1] = length;
  for (uint64_t value : {static_cast<uint64_t>(status.st_dev),
                         static_cast<uint64_t>(status.st_ino)})
    for (int shift = 56; shift >= 0; shift -= 8) input.push_back(value >> shift);
  input.insert(input.end(), path, path + length);
  return 0;
}
}

int16_t ClassixFilesystemClient::new_alias(int descriptor, int source,
                                           std::vector<uint8_t>& output, bool minimal) {
  std::vector<uint8_t> input;
  if (minimal && source >= 0) return -50;
  const int16_t error = alias_source(source, input);
  return error ? error : request_with_descriptor(minimal ? 'L' : 'N', input, output, descriptor);
}

int16_t ClassixFilesystemClient::resolve_alias(int source, const std::vector<uint8_t>& alias,
                                               std::vector<uint8_t>& output) {
  std::vector<uint8_t> input;
  const int16_t error = alias_source(source, input);
  if (error) return error;
  input.insert(input.end(), alias.begin(), alias.end());
  return request('Y', input, output);
}

int16_t ClassixFilesystemClient::resolve_alias_file(int descriptor, bool chains,
                                                    std::vector<uint8_t>& output) {
  return request_with_descriptor('Q', {static_cast<uint8_t>(chains)}, output, descriptor);
}

int16_t ClassixFilesystemClient::read_descriptor(int descriptor, uint64_t position,
                                                 uint32_t length,
                                                 std::vector<uint8_t>& output) {
  if (position > INT64_MAX || length > 65536) return -50;
  std::vector<uint8_t> request;
  for (int shift = 56; shift >= 0; shift -= 8) request.push_back(position >> shift);
  for (int shift = 24; shift >= 0; shift -= 8) request.push_back(length >> shift);
  const int16_t error = request_with_descriptor('V', request, output, descriptor);
  if (output.size() > length || (!error && output.size() != length))
    throw std::runtime_error("Invalid filesystem descriptor read response");
  return error;
}

int16_t ClassixFilesystemClient::write_resource(int descriptor,
                                                const std::vector<uint8_t>& bytes) {
  if (bytes.size() > UINT32_MAX) return -36;
  const uint32_t size = static_cast<uint32_t>(bytes.size());
  std::vector<uint8_t> header = {static_cast<uint8_t>(size >> 24),
      static_cast<uint8_t>(size >> 16), static_cast<uint8_t>(size >> 8),
      static_cast<uint8_t>(size)};
  std::vector<uint8_t> reference;
  int16_t error = request_with_descriptor('U', header, reference, descriptor);
  if (error) return error;
  if (reference.size() != 4) throw std::runtime_error("Invalid resource update reference");
  std::vector<uint8_t> response;
  for (size_t offset = 0; offset < bytes.size() && !error;) {
    const size_t count = std::min<size_t>(bytes.size() - offset, 65536);
    std::vector<uint8_t> chunk(reference);
    chunk.insert(chunk.end(), bytes.begin() + offset, bytes.begin() + offset + count);
    error = request('A', chunk, response);
    if (!response.empty()) throw std::runtime_error("Invalid resource update response");
    offset += count;
  }
  const int16_t finish = request(error ? 'B' : 'Z', reference, response);
  if (!response.empty()) throw std::runtime_error("Invalid resource update result");
  return finish ? finish : error;
}

int16_t ClassixFilesystemClient::list_directory(int descriptor,
                                                std::vector<std::string>& names,
                                                size_t limit) {
  std::vector<uint8_t> reference;
  int16_t error = request_with_descriptor('E', {}, reference, descriptor);
  if (error) return error;
  if (reference.size() != 4) throw std::runtime_error("Invalid directory enumeration reference");
  std::vector<uint8_t> response;
  bool done = false;
  while (!done && !error) {
    error = request('J', reference, response);
    if (error) break;
    if (response.empty() || response[0] > 1)
      throw std::runtime_error("Invalid directory enumeration response");
    done = response[0] != 0;
    size_t cursor = 1;
    while (cursor < response.size()) {
      if (response.size() - cursor < 2)
        throw std::runtime_error("Truncated directory enumeration response");
      const size_t size = size_t(response[cursor]) << 8 | response[cursor + 1];
      cursor += 2;
      if (!size || size > response.size() - cursor)
        throw std::runtime_error("Invalid directory enumeration name");
      if (names.size() == limit) { error = -108; break; }
      names.emplace_back(reinterpret_cast<const char*>(response.data() + cursor), size);
      cursor += size;
    }
    if (!done && response.size() == 1)
      throw std::runtime_error("Empty directory enumeration page");
  }
  const int16_t close_error = request('K', reference, response);
  if (close_error) return close_error;
  if (!response.empty()) throw std::runtime_error("Invalid directory enumeration close response");
  return error;
}

int16_t ClassixFilesystemClient::request_with_descriptor(uint8_t operation,
    const std::vector<uint8_t>& input, std::vector<uint8_t>& output, int descriptor) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (input.size() > kMaxPayload) throw std::runtime_error("Leopard filesystem request too large");
  uint8_t header[5] = {operation, static_cast<uint8_t>(input.size() >> 24),
                       static_cast<uint8_t>(input.size() >> 16),
                       static_cast<uint8_t>(input.size() >> 8),
                       static_cast<uint8_t>(input.size())};
  const auto deadline = Clock::now() + std::chrono::seconds(30);
  if (descriptor >= 0) {
    char control[CMSG_SPACE(sizeof(int))] = {};
    iovec iov{header, 1};
    msghdr message{};
    message.msg_iov = &iov;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);
    cmsghdr* entry = CMSG_FIRSTHDR(&message);
    entry->cmsg_len = CMSG_LEN(sizeof(int));
    entry->cmsg_level = SOL_SOCKET;
    entry->cmsg_type = SCM_RIGHTS;
    std::memcpy(CMSG_DATA(entry), &descriptor, sizeof(descriptor));
    ssize_t sent;
    do {
      ready(socket_, true, deadline);
      sent = sendmsg(socket_, &message, MSG_DONTWAIT);
    } while (sent < 0 && (errno == EINTR || errno == EAGAIN));
    if (sent != 1) throw std::runtime_error("Cannot pass file to Leopard filesystem service");
    transfer(socket_, header + 1, nullptr, sizeof(header) - 1, deadline);
  } else {
    transfer(socket_, header, nullptr, sizeof(header), deadline);
  }
  if (!input.empty())
    transfer(socket_, input.data(), nullptr, input.size(), deadline);
  uint8_t response[6];
  transfer(socket_, nullptr, response, sizeof(response), deadline);
  const int16_t error = static_cast<int16_t>(uint16_t(response[0]) << 8 | response[1]);
  const uint32_t size = uint32_t(response[2]) << 24 | uint32_t(response[3]) << 16 |
                        uint32_t(response[4]) << 8 | response[5];
  if (size > kMaxPayload) throw std::runtime_error("Leopard filesystem response too large");
  output.resize(size);
  if (size) transfer(socket_, nullptr, output.data(), size, deadline);
  return error;
}

namespace {
void append16(std::vector<uint8_t>& bytes, int16_t value) {
  bytes.push_back(static_cast<uint16_t>(value) >> 8);
  bytes.push_back(static_cast<uint16_t>(value));
}
void append64(std::vector<uint8_t>& bytes, uint64_t value) {
  for (int shift = 56; shift >= 0; shift -= 8) bytes.push_back(value >> shift);
}
}

extern "C" void classix_configure_filesystem(const char* launcher, const char* sysroot) {
  if (!launcher || !*launcher || !sysroot || !*sysroot)
    throw std::runtime_error("Leopard filesystem service configuration is incomplete");
  std::lock_guard<std::mutex> lock(configuration_mutex);
  configured_launcher = launcher;
  configured_sysroot = sysroot;
  configured_client.reset();
}

namespace {
std::shared_ptr<ClassixFilesystemClient> filesystem_client() {
  std::lock_guard<std::mutex> lock(configuration_mutex);
  if (configured_launcher.empty()) {
    static std::once_flag warning;
    std::call_once(warning, [] {
      std::fprintf(stderr, "cocaine: Classix filesystem service is not configured; "
                           "using legacy file I/O\n");
    });
    return nullptr;
  }
  if (!configured_client)
    configured_client = std::make_shared<ClassixFilesystemClient>(configured_launcher,
                                                                  configured_sysroot);
  return configured_client;
}
}

std::shared_ptr<ClassixFilesystemClient> classix_quicktime_client() {
  std::lock_guard<std::mutex> lock(configuration_mutex);
  if (configured_launcher.empty()) return nullptr;
  return std::make_shared<ClassixFilesystemClient>(configured_launcher, configured_sysroot);
}

int16_t classix_remote_finder_info(int descriptor, std::vector<uint8_t>& info,
                                   bool& configured) {
  auto client = filesystem_client();
  configured = client != nullptr;
  return client ? client->finder_info(descriptor, info) : 0;
}

int16_t classix_remote_set_finder_info(int descriptor, const std::vector<uint8_t>& info,
                                       bool& configured) {
  auto client = filesystem_client();
  configured = client != nullptr;
  return client ? client->set_finder_info(descriptor, info) : 0;
}

int16_t classix_remote_catalog_info(int descriptor, ClassixCatalogInfo& info,
                                    bool& configured) {
  auto client = filesystem_client();
  configured = client != nullptr;
  if (!client) return 0;
  std::vector<uint8_t> bytes;
  const int16_t error = client->catalog_info(descriptor, bytes);
  if (error == 1) {
    configured = false;
    return 0;
  }
  if (error) return error;
  if (bytes.size() != 46) throw std::runtime_error("Invalid Leopard catalog information");
  size_t cursor = 0;
  const auto next = [&](size_t size) {
    uint64_t value = 0;
    for (size_t i = 0; i < size; ++i) value = value << 8 | bytes[cursor++];
    return value;
  };
  info.directory = (next(2) & 0x10) != 0;
  info.created = static_cast<uint32_t>(next(4));
  info.modified = static_cast<uint32_t>(next(4));
  info.backup = static_cast<uint32_t>(next(4));
  info.data_length = next(8);
  info.data_allocated = next(8);
  info.resource_length = next(8);
  info.resource_allocated = next(8);
  return 0;
}

int16_t classix_remote_new_alias(int descriptor, int source, std::vector<uint8_t>& output,
                                 bool minimal) {
  auto client = filesystem_client();
  return client ? client->new_alias(descriptor, source, output, minimal) : -4;
}

int16_t classix_remote_resolve_alias(int source, const std::vector<uint8_t>& alias,
                                    std::vector<uint8_t>& output) {
  auto client = filesystem_client();
  return client ? client->resolve_alias(source, alias, output) : -4;
}

int16_t classix_remote_resolve_alias_file(int descriptor, bool chains,
                                         std::vector<uint8_t>& output) {
  auto client = filesystem_client();
  return client ? client->resolve_alias_file(descriptor, chains, output) : -4;
}

int16_t classix_remote_list_directory(int descriptor, std::vector<std::string>& names,
                                     size_t limit, bool& configured) {
  auto client = filesystem_client();
  configured = client != nullptr;
  return client ? client->list_directory(descriptor, names, limit) : 0;
}

int16_t classix_remote_write_resource(int descriptor, const std::vector<uint8_t>& bytes,
                                     bool& configured) {
  auto client = filesystem_client();
  configured = client != nullptr;
  return client ? client->write_resource(descriptor, bytes) : 0;
}

std::shared_ptr<ClassixRemoteFork> classix_open_remote_fork(
    int descriptor, bool resource, uint8_t permission, int16_t& error) {
  auto client = filesystem_client();
  if (!client) {
    error = 0;
    return nullptr;
  }
  std::vector<uint8_t> response;
  error = client->open_descriptor(descriptor, resource, permission, response);
  if (error) return nullptr;
  if (response.size() != 2) throw std::runtime_error("Invalid Leopard filesystem open response");
  const int16_t reference = static_cast<int16_t>(uint16_t(response[0]) << 8 | response[1]);
  return std::shared_ptr<ClassixRemoteFork>(new ClassixRemoteFork{client, reference});
}

int16_t classix_write_managed_fork(int descriptor, bool resource,
                                  const std::vector<uint8_t>& bytes, bool& configured) {
  if (resource) return classix_remote_write_resource(descriptor, bytes, configured);
  int16_t error = 0;
  auto fork = classix_open_remote_fork(descriptor, false, 2, error);
  configured = fork != nullptr || error != 0;
  if (error || !fork) return error;
  error = classix_remote_fork_resize(*fork, 0);
  for (size_t offset = 0; offset < bytes.size() && !error;) {
    const size_t count = std::min<size_t>(bytes.size() - offset, 65536);
    std::vector<uint8_t> chunk(bytes.begin() + offset, bytes.begin() + offset + count);
    uint32_t actual = 0;
    error = classix_remote_fork_transfer(*fork, true, offset, chunk, actual);
    if (!error && actual != count) error = -36;
    offset += actual;
  }
  const int16_t close_error = fork->close();
  return close_error ? close_error : error;
}

int16_t ClassixRemoteFork::close() {
  if (!client) return 0;
  std::vector<uint8_t> request, response;
  append16(request, reference);
  const int16_t error = client->request('C', request, response);
  if (!response.empty()) throw std::runtime_error("Invalid Leopard filesystem close response");
  if (!error) client.reset();
  return error;
}

ClassixRemoteFork::~ClassixRemoteFork() {
  if (!client) return;
  try {
    const int16_t error = close();
    if (error) std::fprintf(stderr, "cocaine: Leopard filesystem close failed: %d\n", error);
  } catch (const std::exception& error) {
    std::fprintf(stderr, "cocaine: Leopard filesystem close failed: %s\n", error.what());
  }
}

int16_t classix_remote_fork_size(const ClassixRemoteFork& fork, int64_t& size) {
  std::vector<uint8_t> request, response;
  append16(request, fork.reference);
  const int16_t error = fork.client->request('G', request, response);
  if (error) return error;
  if (response.size() != 8) throw std::runtime_error("Invalid Leopard filesystem size response");
  uint64_t value = 0;
  for (uint8_t byte : response) value = value << 8 | byte;
  if (value > INT64_MAX) return -36;
  size = static_cast<int64_t>(value);
  return 0;
}

int16_t classix_remote_fork_resize(const ClassixRemoteFork& fork, int64_t size) {
  std::vector<uint8_t> request, response;
  append16(request, fork.reference);
  append64(request, static_cast<uint64_t>(size));
  const int16_t error = fork.client->request('T', request, response);
  if (!response.empty()) throw std::runtime_error("Invalid Leopard filesystem resize response");
  return error;
}

int16_t classix_remote_fork_transfer(const ClassixRemoteFork& fork, bool write, int64_t position,
                                     std::vector<uint8_t>& bytes, uint32_t& actual) {
  std::vector<uint8_t> request, response;
  append16(request, fork.reference);
  append64(request, static_cast<uint64_t>(position));
  const uint32_t size = static_cast<uint32_t>(bytes.size());
  for (int shift = 24; shift >= 0; shift -= 8) request.push_back(size >> shift);
  if (write) request.insert(request.end(), bytes.begin(), bytes.end());
  const int16_t error = fork.client->request(write ? 'W' : 'R', request, response);
  if (response.size() < 4) throw std::runtime_error("Invalid Leopard filesystem transfer response");
  actual = uint32_t(response[0]) << 24 | uint32_t(response[1]) << 16 |
           uint32_t(response[2]) << 8 | response[3];
  if (actual > size || response.size() != 4 + (write ? 0 : actual))
    throw std::runtime_error("Invalid Leopard filesystem transfer count");
  if (!write) bytes.assign(response.begin() + 4, response.end());
  return error;
}
