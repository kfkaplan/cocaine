#include "kernel/classix_color.h"
#include "kernel/classix_fixmath.h"
#include "kernel/classix_sound.h"

#include "InterfaceLib.h"
#include "Prototypes.h"

#include <sys/socket.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

extern char** environ;

namespace {
const char kGuestScript[] =
#include "classix_color_guest.inc"
;
std::string launcher;
std::string sysroot;

class Helper {
 public:
  Helper() {
    if (launcher.empty() || sysroot.empty())
      throw std::runtime_error("Classix Color Manager helper is not configured");
    int sockets[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0)
      throw std::runtime_error(std::string("Color Manager socket: ") + std::strerror(errno));
    fd_ = sockets[0];
    int no_signal = 1;
    if (setsockopt(fd_, SOL_SOCKET, SO_NOSIGPIPE, &no_signal, sizeof(no_signal)) != 0 ||
        fcntl(fd_, F_SETFD, FD_CLOEXEC) != 0 ||
        fcntl(sockets[1], F_SETFD, FD_CLOEXEC) != 0) {
      const std::string message = std::strerror(errno);
      close(fd_);
      close(sockets[1]);
      fd_ = -1;
      throw std::runtime_error("Color Manager socket setup: " + message);
    }

    std::string python = sysroot + "/usr/bin/python2.5";
    std::vector<std::string> arguments = {
        launcher, "--sysroot", sysroot, "--arch", "ppc",
        "--env", "PYTHONDONTWRITEBYTECODE=1", "--", python, "-c", kGuestScript};
    std::vector<char*> argv;
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, sockets[1], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, sockets[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDERR_FILENO);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
    const int result = posix_spawn(&pid_, launcher.c_str(), &actions, &attributes,
                                   argv.data(), environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    close(sockets[1]);
    if (result != 0) {
      close(fd_);
      fd_ = -1;
      pid_ = -1;
      throw std::runtime_error(std::string("Cannot start Color Manager helper: ") +
                               std::strerror(result));
    }
  }

  ~Helper() {
    if (fd_ >= 0) close(fd_);
    if (pid_ > 0) {
      kill(pid_, SIGKILL);
      while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
    }
  }

  std::vector<uint8_t> run(const std::vector<uint8_t>& request,
                           InterfaceLib::Globals* sound_safe_point = nullptr) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    send_request(request, deadline);
    if (shutdown(fd_, SHUT_WR) != 0)
      throw std::runtime_error("Cannot finish Color Manager request");

    std::vector<uint8_t> response;
    uint8_t bytes[8192];
    for (;;) {
      ready(POLLIN, deadline, sound_safe_point);
      const ssize_t count = recv(fd_, bytes, sizeof(bytes), 0);
      if (count < 0 && errno == EINTR) continue;
      if (count < 0) throw std::runtime_error("Cannot read Color Manager response");
      if (count == 0) break;
      response.insert(response.end(), bytes, bytes + count);
      if (response.size() > 6 + (1 << 15) + 518)
        throw std::runtime_error("Color Manager response is too large");
    }
    int status;
    pid_t waited;
    do { waited = waitpid(pid_, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited != pid_) throw std::runtime_error("Cannot collect Color Manager helper");
    pid_ = -1;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
      throw std::runtime_error("Leopard Color Manager helper failed");
    return response;
  }

  std::vector<uint8_t> persistent(const std::vector<uint8_t>& request, size_t response_size) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    if (!persistent_started_) {
      send_request({'P'}, deadline);
      persistent_started_ = true;
    }
    send_request(request, deadline);
    std::vector<uint8_t> response(response_size);
    size_t received = 0;
    while (received < response.size()) {
      ready(POLLIN, deadline);
      const ssize_t count = recv(fd_, response.data() + received, response.size() - received, 0);
      if (count < 0 && errno == EINTR) continue;
      if (count <= 0) throw std::runtime_error("Cannot read Classic math/ColorPicker response");
      received += static_cast<size_t>(count);
    }
    return response;
  }

 private:
  using Deadline = std::chrono::steady_clock::time_point;

  void ready(short events, Deadline deadline, InterfaceLib::Globals* sound_safe_point = nullptr) {
    for (;;) {
      const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
          deadline - std::chrono::steady_clock::now()).count();
      if (remaining <= 0) throw std::runtime_error("Color Manager helper timed out");
      pollfd poll_fd{fd_, events, 0};
      const int timeout = static_cast<int>(sound_safe_point ? std::min<int64_t>(remaining, 10)
                                                            : remaining);
      const int result = poll(&poll_fd, 1, timeout);
      if (result < 0 && errno == EINTR) continue;
      if (result == 0 && sound_safe_point) {
        classix_service_double_buffer(sound_safe_point, nullptr);
        continue;
      }
      if (result <= 0) throw std::runtime_error("Color Manager helper did not respond");
      if (poll_fd.revents & (POLLERR | POLLNVAL))
        throw std::runtime_error("Color Manager helper socket failed");
      return;
    }
  }

  void send_request(const std::vector<uint8_t>& request, Deadline deadline) {
    size_t sent = 0;
    while (sent < request.size()) {
      ready(POLLOUT, deadline);
      const ssize_t count = send(fd_, request.data() + sent, request.size() - sent, 0);
      if (count < 0 && errno == EINTR) continue;
      if (count <= 0) throw std::runtime_error("Cannot send Color Manager request");
      sent += static_cast<size_t>(count);
    }
  }

  int fd_ = -1;
  pid_t pid_ = -1;
  bool persistent_started_ = false;
};

std::mutex shared_mutex;
std::unique_ptr<Helper> shared_helper;

void make_itable(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                 bool allow_sound_safe_point);

std::vector<uint8_t> shared_request(const std::vector<uint8_t>& request, size_t size) {
  std::lock_guard<std::mutex> lock(shared_mutex);
  if (!shared_helper) shared_helper = std::make_unique<Helper>();
  try {
    return shared_helper->persistent(request, size);
  } catch (...) {
    shared_helper.reset();
    throw;
  }
}

uint32_t dereference(Common::Allocator& allocator, uint32_t handle, const char* name) {
  if (!allocator.IsGuestMemoryAccessible(handle, 4))
    throw std::runtime_error(std::string("Invalid ") + name + " handle");
  return allocator.ToPointer<Common::UInt32>(handle)->Get();
}

void require_allocation(Common::Allocator& allocator, uint32_t address, size_t size,
                        const char* name) {
  const auto details = allocator.GetDetails(address);
  if (!details) throw std::runtime_error(std::string("Invalid ") + name);
  const size_t offset = allocator.GetAllocationOffset(address);
  if (offset > details->Size() || size > details->Size() - offset ||
      !allocator.IsGuestMemoryAccessible(address, size))
    throw std::runtime_error(std::string("Truncated ") + name);
}

struct PortColors {
  int16_t depth;
  uint32_t table_handle;
};

uint32_t device_address(InterfaceLib::Globals* globals);

PortColors current_port_colors(InterfaceLib::Globals* globals) {
  auto& allocator = globals->allocator;
  require_allocation(allocator, globals->quickdrawGlobalsAddress,
                     sizeof(InterfaceLib::QDGlobals), "QuickDraw globals");
  const uint32_t port_address =
      allocator.ToPointer<InterfaceLib::QDGlobals>(globals->quickdrawGlobalsAddress)->thePort.Get();
  require_allocation(allocator, port_address, sizeof(InterfaceLib::UGrafPort), "current port");
  auto* port = allocator.ToPointer<InterfaceLib::UGrafPort>(port_address);
  if (!port->IsColor()) return {1, 0};
  const uint32_t pixmap = dereference(allocator, port->color.portPixMap.Get(), "port pixel map");
  require_allocation(allocator, pixmap, 46, "port pixel map");
  auto* support_table = globals->grafPorts.ColorTableOfGrafPort(*port);
  if (support_table && globals->grafPorts.IsSupportPixMap(*port, pixmap)) {
    const uint32_t support_handle =
        allocator.ToPointer<InterfaceLib::PixMap>(pixmap)->pmTable.Get();
    if (allocator.IsGuestMemoryAccessible(support_handle, 4) &&
        allocator.ToPointer<Common::UInt32>(support_handle)->Get() ==
            allocator.ToIntPtr(support_table)) {
      if (&globals->grafPorts.GetScreenPort() == port) {
        const uint32_t device = device_address(globals);
        const uint32_t device_pixmap = dereference(
            allocator, allocator.ToPointer<Common::UInt32>(device + 22)->Get(),
            "device pixel map");
        require_allocation(allocator, device_pixmap, 46, "device pixel map");
        return {8, allocator.ToPointer<Common::UInt32>(device_pixmap + 42)->Get()};
      }
      return {8, support_handle};
    }
  }
  const int16_t depth = allocator.ToPointer<Common::SInt16>(pixmap + 32)->Get();
  return {depth, allocator.ToPointer<Common::UInt32>(pixmap + 42)->Get()};
}

InterfaceLib::ColorTable* color_table(Common::Allocator& allocator, uint32_t handle) {
  const uint32_t address = dereference(allocator, handle, "color table");
  require_allocation(allocator, address, sizeof(InterfaceLib::ColorTable), "color table");
  auto* table = allocator.ToPointer<InterfaceLib::ColorTable>(address);
  const int16_t last = table->count.Get();
  if (last < 0 || last > 255)
    throw std::runtime_error("Color conversion requires 1 to 256 color entries");
  require_allocation(allocator, address,
                     sizeof(InterfaceLib::ColorTable) +
                         (static_cast<size_t>(last) + 1) * sizeof(InterfaceLib::ColorSpec),
                     "color table");
  return table;
}

uint32_t device_address(InterfaceLib::Globals* globals) {
  PPCVM::MachineState device_state{};
  InterfaceLib_GetGDevice(globals, &device_state);
  auto& allocator = globals->allocator;
  const uint32_t device = dereference(allocator, device_state.r3, "graphics device");
  require_allocation(allocator, device, 26, "graphics device");
  return device;
}

uint32_t inverse_for_table(InterfaceLib::Globals* globals, uint32_t table_handle,
                           const InterfaceLib::ColorTable& table) {
  auto& allocator = globals->allocator;
  const uint32_t device = device_address(globals);
  const uint32_t pixmap = dereference(
      allocator, allocator.ToPointer<Common::UInt32>(device + 22)->Get(), "device pixel map");
  require_allocation(allocator, pixmap, 46, "device pixel map");
  const bool device_table =
      allocator.ToPointer<Common::UInt32>(pixmap + 42)->Get() == table_handle;
  uint32_t handle = device_table ? allocator.ToPointer<Common::UInt32>(device + 6)->Get() : 0;
  if (!device_table) {
    const auto found = globals->portInverseTables.find(table_handle);
    if (found != globals->portInverseTables.end()) handle = found->second;
  }
  bool rebuild = !handle;
  if (handle) {
    const uint32_t data = dereference(allocator, handle, "inverse table");
    if (!data) {
      rebuild = true;
    } else {
      require_allocation(allocator, data, 6, "inverse table");
      rebuild = allocator.ToPointer<Common::UInt32>(data)->Get() !=
          static_cast<uint32_t>(table.seed.Get());
    }
  }
  if (rebuild) {
    bool created = false;
    if (!device_table && !handle) {
      auto* allocated = allocator.Allocate<Common::UInt32>("port inverse table handle");
      handle = allocator.ToIntPtr(allocated);
      try {
        globals->portInverseTables.emplace(table_handle, handle);
      } catch (...) {
        allocator.Deallocate(allocated);
        throw;
      }
      created = true;
    }
    PPCVM::MachineState request{};
    request.r3 = table_handle;
    request.r4 = handle;
    request.r5 = 0;
    try {
      make_itable(globals, &request, false);
    } catch (...) {
      if (created) {
        globals->portInverseTables.erase(table_handle);
        allocator.Deallocate(allocator.ToPointer<void>(handle));
      }
      throw;
    }
    if (device_table && !handle)
      handle = allocator.ToPointer<Common::UInt32>(device + 6)->Get();
  }
  return dereference(allocator, handle, "inverse table");
}
}  // namespace

extern "C" void classix_configure_color_manager(const char* executable, const char* root) {
  if (!executable || !*executable || !root || !*root)
    throw std::invalid_argument("Color Manager requires a launcher and system root");
  std::lock_guard<std::mutex> lock(shared_mutex);
  shared_helper.reset();
  launcher = executable;
  sysroot = root;
}

void classix_release_color_manager() {
  std::lock_guard<std::mutex> lock(shared_mutex);
  shared_helper.reset();
}

std::vector<uint8_t> classix_shared_helper_request(const std::vector<uint8_t>& request,
                                                    size_t response_size) {
  return shared_request(request, response_size);
}

void classix_color_picker_convert(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                                  uint8_t operation) {
  if (operation >= 6) throw std::invalid_argument("Invalid ColorPicker conversion");
  auto& allocator = globals->allocator;
  require_allocation(allocator, state->r3, 6, "ColorPicker input");
  require_allocation(allocator, state->r4, 6, "ColorPicker output");
  const auto* input = allocator.ToPointer<uint8_t>(state->r3);
  std::vector<uint8_t> request{operation};
  request.insert(request.end(), input, input + 6);
  const auto response = shared_request(request, 6);
  std::memcpy(allocator.ToPointer<uint8_t>(state->r4), response.data(), response.size());
}

void classix_color_picker_fraction(PPCVM::MachineState* state, uint8_t operation) {
  if (operation != 6 && operation != 7)
    throw std::invalid_argument("Invalid ColorPicker fraction conversion");
  const uint32_t value = state->r3;
  const auto response = shared_request({operation, static_cast<uint8_t>(value >> 24),
      static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8),
      static_cast<uint8_t>(value)}, 4);
  state->r3 = (static_cast<uint32_t>(response[0]) << 24) |
              (static_cast<uint32_t>(response[1]) << 16) |
              (static_cast<uint32_t>(response[2]) << 8) | response[3];
}

uint32_t classix_fixmath_leopard(unsigned operation, uint32_t first, uint32_t second) {
  std::vector<uint8_t> request{static_cast<uint8_t>(operation + 8)};
  for (const uint32_t value : {first, second}) {
    request.push_back(static_cast<uint8_t>(value >> 24));
    request.push_back(static_cast<uint8_t>(value >> 16));
    request.push_back(static_cast<uint8_t>(value >> 8));
    request.push_back(static_cast<uint8_t>(value));
  }
  const auto response = shared_request(request, 4);
  return (static_cast<uint32_t>(response[0]) << 24) |
         (static_cast<uint32_t>(response[1]) << 16) |
         (static_cast<uint32_t>(response[2]) << 8) | response[3];
}

std::array<uint32_t, 4> classix_widemath_leopard(
    unsigned operation, const std::array<uint32_t, 6>& arguments) {
  std::vector<uint8_t> request{static_cast<uint8_t>(operation + 8)};
  for (const uint32_t value : arguments) {
    request.push_back(static_cast<uint8_t>(value >> 24));
    request.push_back(static_cast<uint8_t>(value >> 16));
    request.push_back(static_cast<uint8_t>(value >> 8));
    request.push_back(static_cast<uint8_t>(value));
  }
  const auto response = shared_request(request, 16);
  std::array<uint32_t, 4> result{};
  for (size_t i = 0; i < result.size(); ++i) {
    const auto* p = response.data() + i * 4;
    result[i] = (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) |
                (uint32_t{p[2]} << 8) | p[3];
  }
  return result;
}

void classix_get_color(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  if (!state->r4 || !state->r5 || !state->r6) {
    state->r3 = static_cast<uint8_t>(-50);
    return;
  }
  auto& allocator = globals->allocator;
  std::array<uint8_t, 256> prompt{};
  if (!allocator.ReadGuestMemory(state->r4, prompt.data(), 1) ||
      !allocator.ReadGuestMemory(state->r4, prompt.data(), static_cast<size_t>(prompt[0]) + 1))
    throw std::runtime_error("Invalid ColorPicker prompt");
  InterfaceLib::RGBColor color{};
  if (!allocator.ReadGuestMemory(state->r5, &color, sizeof(color)))
    throw std::runtime_error("Invalid ColorPicker input");
  if (!allocator.IsGuestMemoryAccessible(state->r6, sizeof(InterfaceLib::RGBColor)))
    throw std::runtime_error("Invalid ColorPicker output");
  if (!globals->uiChannel) throw std::runtime_error("ColorPicker requires a host UI");
  const std::string text(reinterpret_cast<const char*>(prompt.data() + 1), prompt[0]);
  const auto point = InterfaceLib::Point::FromWord(state->r3);
  const uint64_t result = globals->ipc().PerformAction<uint64_t>(
      InterfaceLib::IPCMessage::ChooseColor, point, text, color);
  if ((result >> 48) > 1) throw std::runtime_error("Invalid ColorPicker response");
  if (result >> 48) {
    auto* output = allocator.ToPointer<InterfaceLib::RGBColor>(state->r6);
    output->red = static_cast<uint16_t>(result >> 32);
    output->green = static_cast<uint16_t>(result >> 16);
    output->blue = static_cast<uint16_t>(result);
    state->r3 = 1;
  } else {
    state->r3 = 0;
  }
}

namespace {
void make_itable(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                 bool allow_sound_safe_point) {
  auto& allocator = globals->allocator;
  PPCVM::MachineState device_state{};
  InterfaceLib_GetGDevice(globals, &device_state);
  const uint32_t device = dereference(allocator, device_state.r3, "graphics device");
  require_allocation(allocator, device, 26, "graphics device");
  uint32_t table_handle = state->r3;
  if (!table_handle) {
    const uint32_t pixmap_handle = allocator.ToPointer<Common::UInt32>(device + 22)->Get();
    const uint32_t pixmap = dereference(allocator, pixmap_handle, "device pixel map");
    require_allocation(allocator, pixmap, 46, "device pixel map");
    table_handle = allocator.ToPointer<Common::UInt32>(pixmap + 42)->Get();
  }
  const uint32_t table = dereference(allocator, table_handle, "color table");
  require_allocation(allocator, table, 8, "color table");
  const int16_t last_index = allocator.ToPointer<Common::SInt16>(table + 6)->Get();
  if (last_index < 0 || last_index > 255)
    throw std::runtime_error("MakeITable requires a color table of 1 to 256 entries");
  const size_t table_size = 8 + (static_cast<size_t>(last_index) + 1) * 8;
  require_allocation(allocator, table, table_size, "color table");

  int16_t resolution = static_cast<int16_t>(state->r5);
  if (resolution == 0) {
    resolution = allocator.ToPointer<Common::SInt16>(device + 10)->Get();
    if (resolution == 0) resolution = 4;
  }
  const uint16_t encoded_resolution = static_cast<uint16_t>(resolution);
  std::vector<uint8_t> request = {
      'I',
      static_cast<uint8_t>(table_size >> 24), static_cast<uint8_t>(table_size >> 16),
      static_cast<uint8_t>(table_size >> 8), static_cast<uint8_t>(table_size),
      static_cast<uint8_t>(encoded_resolution >> 8), static_cast<uint8_t>(encoded_resolution)};
  const auto* table_bytes = allocator.ToPointer<uint8_t>(table);
  request.insert(request.end(), table_bytes, table_bytes + table_size);
  // Programs copy one table into many offscreen worlds (HandToHand), and each
  // helper run starts a Leopard process, so share answers for identical tables.
  static std::mutex inverse_cache_mutex;
  static std::map<std::vector<uint8_t>, std::vector<uint8_t>> inverse_cache;
  std::vector<uint8_t> response;
  {
    std::lock_guard<std::mutex> lock(inverse_cache_mutex);
    const auto cached = inverse_cache.find(request);
    if (cached != inverse_cache.end()) response = cached->second;
  }
  if (response.empty()) {
    response = Helper().run(request, allow_sound_safe_point ? globals : nullptr);
    std::lock_guard<std::mutex> lock(inverse_cache_mutex);
    if (inverse_cache.size() >= 64) inverse_cache.clear();
    inverse_cache.emplace(request, response);
  }
  if (response.size() < 6 || std::memcmp(response.data(), request.data() + 7, 4) != 0)
    throw std::runtime_error("Leopard returned an invalid inverse table");
  const unsigned actual_resolution = (static_cast<unsigned>(response[4]) << 8) | response[5];
  if (actual_resolution < 3 || actual_resolution > 5 ||
      response.size() != 6 + (size_t{1} << (3 * actual_resolution)) + 518)
    throw std::runtime_error("Leopard returned an invalid inverse-table size");

  if (allow_sound_safe_point) {
    PPCVM::MachineState current_device{};
    InterfaceLib_GetGDevice(globals, &current_device);
    if (current_device.r3 != device_state.r3 ||
        dereference(allocator, device_state.r3, "graphics device") != device ||
        dereference(allocator, table_handle, "color table") != table) {
      throw std::runtime_error("MakeITable inputs changed during the helper wait");
    }
    require_allocation(allocator, device, 26, "graphics device");
    require_allocation(allocator, table, table_size, "color table");
    if (!state->r3) {
      const uint32_t pixmap_handle = allocator.ToPointer<Common::UInt32>(device + 22)->Get();
      const uint32_t pixmap = dereference(allocator, pixmap_handle, "device pixel map");
      require_allocation(allocator, pixmap, 46, "device pixel map");
      if (allocator.ToPointer<Common::UInt32>(pixmap + 42)->Get() != table_handle)
        throw std::runtime_error("MakeITable device table changed during the helper wait");
    }
    if (std::memcmp(allocator.ToPointer<const uint8_t>(table), request.data() + 7, table_size))
      throw std::runtime_error("MakeITable color table changed during the helper wait");
  }
  uint32_t inverse_handle = state->r4;
  if (!inverse_handle) {
    auto* handle_field = allocator.ToPointer<Common::UInt32>(device + 6);
    inverse_handle = handle_field->Get();
    if (!inverse_handle) {
      auto* handle = allocator.Allocate<Common::UInt32>("device inverse table handle");
      inverse_handle = allocator.ToIntPtr(handle);
      handle_field->Set(inverse_handle);
    }
  }
  require_allocation(allocator, inverse_handle, 4, "inverse-table handle");
  auto* handle = allocator.ToPointer<Common::UInt32>(inverse_handle);
  auto [entry, inserted] = globals->inverseTableData.try_emplace(inverse_handle, 0);
  uint8_t* data;
  try {
    data = allocator.Allocate("inverse color table", response.size());
  } catch (...) {
    if (inserted) globals->inverseTableData.erase(entry);
    throw;
  }
  std::memcpy(data, response.data(), response.size());
  const uint32_t address = allocator.ToIntPtr(data);
  const uint32_t old_data = entry->second;
  entry->second = address;
  handle->Set(address);
  if (old_data) allocator.Deallocate(allocator.ToPointer<void>(old_data));
  globals->quickdrawError = 0;
}
}

void classix_make_itable(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  make_itable(globals, state, true);
}

void classix_get_ctable(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const int16_t identifier = static_cast<int16_t>(state->r3);
  std::vector<uint8_t> bytes;
  auto* resource = globals->resources().GetRawResource(
      Common::FourCharCode("clut"), static_cast<uint16_t>(identifier));
  if (resource) {
    bytes.assign(resource->begin(), resource->end());
  } else {
    const uint16_t encoded = static_cast<uint16_t>(identifier);
    const std::vector<uint8_t> request = {
        'G', static_cast<uint8_t>(encoded >> 8), static_cast<uint8_t>(encoded)};
    const auto response = Helper().run(request);
    if (response.size() < 2)
      throw std::runtime_error("Leopard returned an invalid color table response");
    const int16_t error =
        static_cast<int16_t>((static_cast<uint16_t>(response[0]) << 8) | response[1]);
    if (error) {
      if (response.size() != 2)
        throw std::runtime_error("Leopard returned an invalid color table error");
      globals->quickdrawError = error;
      state->r3 = 0;
      return;
    }
    bytes.assign(response.begin() + 2, response.end());
  }
  if (bytes.size() < 8)
    throw std::runtime_error("GetCTable received a truncated color table");
  const int16_t last = static_cast<int16_t>((static_cast<uint16_t>(bytes[6]) << 8) | bytes[7]);
  if (last < -1 || last > 255 || bytes.size() < 8 + static_cast<size_t>(last + 1) * 8)
    throw std::runtime_error("GetCTable received an invalid color table");
  const size_t size = std::max<size_t>(bytes.size(), 8 + 256 * 8);
  auto* handle = globals->allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
      "GetCTable writable copy", size);
  auto* data = reinterpret_cast<uint8_t*>(handle + 1);
  std::memset(data, 0, size);
  std::memcpy(data, bytes.data(), bytes.size());
  handle->Set(globals->allocator.ToIntPtr(data));
  state->r3 = globals->allocator.ToIntPtr(handle);
  globals->quickdrawError = 0;
}

bool classix_get_pict_palette(InterfaceLib::Globals* globals,
                             std::array<uint32_t, 256>& colors,
                             std::array<bool, 256>& present) {
  auto port_colors = current_port_colors(globals);
  auto& allocator = globals->allocator;
  auto& port = globals->grafPorts.GetCurrentPort();
  bool device_table = &port == &globals->grafPorts.GetScreenPort();
  if (port.IsColor() &&
      globals->windowRegionAllocations.count(allocator.ToIntPtr(&port))) {
    const uint32_t pixmap = dereference(allocator, port.color.portPixMap.Get(), "port pixel map");
    if (globals->grafPorts.IsSupportPixMap(port, pixmap)) {
      const uint32_t device = device_address(globals);
      const uint32_t device_pixmap = dereference(
          allocator, allocator.ToPointer<Common::UInt32>(device + 22)->Get(),
          "device pixel map");
      require_allocation(allocator, device_pixmap, 46, "device pixel map");
      port_colors = {
          allocator.ToPointer<Common::SInt16>(device_pixmap + 32)->Get(),
          allocator.ToPointer<Common::UInt32>(device_pixmap + 42)->Get()};
      device_table = true;
    }
  }
  if (port_colors.depth <= 1 || port_colors.depth > 8) return false;
  const auto* table = color_table(allocator, port_colors.table_handle);
  colors.fill(0);
  present.fill(false);
  const size_t count = static_cast<size_t>(table->count.Get()) + 1;
  const size_t capacity = size_t{1} << port_colors.depth;
  if (count > capacity) throw std::runtime_error("PICT destination has too many colors");
  for (size_t i = 0; i < count; ++i) {
    const auto& spec = table->table[i];
    const size_t index = device_table || (uint16_t(table->flags.Get()) & 0x8000)
        ? i : uint16_t(spec.value.Get());
    if (index >= capacity) throw std::runtime_error("PICT destination has an invalid color index");
    const auto& color = spec.rgb;
    colors[index] = (uint32_t(uint16_t(color.red.Get()) >> 8) << 16) |
        (uint32_t(uint16_t(color.green.Get()) >> 8) << 8) |
        (uint16_t(color.blue.Get()) >> 8);
    present[index] = true;
  }
  return true;
}

void classix_dispose_ctable(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  if (!state->r3) {
    globals->quickdrawError = -50;
    return;
  }
  auto& allocator = globals->allocator;
  const uint32_t handle = state->r3;
  require_allocation(allocator, handle, 4, "color table handle");
  if (allocator.GetAllocationOffset(handle) != 0)
    throw std::invalid_argument("DisposeCTable requires an owned color table handle");
  const uint32_t data = dereference(allocator, handle, "color table");
  if (data) require_allocation(allocator, data, 8, "color table");
  classix_discard_color_cache(globals, handle);
  globals->resources().DetachResource(handle);
  if (data && allocator.GetAllocationOffset(data) == 0 && data != handle)
    allocator.Deallocate(allocator.ToPointer<void>(data));
  allocator.Deallocate(allocator.ToPointer<void>(handle));
  globals->quickdrawError = 0;
}

void classix_invalidate_device_inverse(InterfaceLib::Globals* globals) {
  auto& allocator = globals->allocator;
  const uint32_t device = device_address(globals);
  const uint32_t handle = allocator.ToPointer<Common::UInt32>(device + 6)->Get();
  if (!handle) return;
  const uint32_t inverse = dereference(allocator, handle, "inverse table");
  if (!inverse) return;
  require_allocation(allocator, inverse, 4, "inverse table");
  const uint32_t pixmap = dereference(
      allocator, allocator.ToPointer<Common::UInt32>(device + 22)->Get(), "device pixel map");
  require_allocation(allocator, pixmap, 46, "device pixel map");
  const uint32_t table_handle = allocator.ToPointer<Common::UInt32>(pixmap + 42)->Get();
  const auto* table = color_table(allocator, table_handle);
  allocator.ToPointer<Common::UInt32>(inverse)->Set(~static_cast<uint32_t>(table->seed.Get()));
}

void classix_discard_color_cache(InterfaceLib::Globals* globals, uint32_t table_handle) {
  const auto cached = globals->portInverseTables.find(table_handle);
  if (cached != globals->portInverseTables.end()) {
    PPCVM::MachineState dispose{};
    dispose.r3 = cached->second;
    InterfaceLib_DisposeHandle(globals, &dispose);
    globals->portInverseTables.erase(cached);
  }
}

void classix_invert_color(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  require_allocation(allocator, state->r3, sizeof(InterfaceLib::RGBColor), "RGB color");
  auto* color = allocator.ToPointer<InterfaceLib::RGBColor>(state->r3);
  color->red = static_cast<uint16_t>(~color->red.Get());
  color->green = static_cast<uint16_t>(~color->green.Get());
  color->blue = static_cast<uint16_t>(~color->blue.Get());
  globals->quickdrawError = 0;
}

void classix_index_to_color(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  const int32_t index = static_cast<int32_t>(state->r3);
  require_allocation(allocator, state->r4, sizeof(InterfaceLib::RGBColor), "RGB output");
  auto* output = allocator.ToPointer<InterfaceLib::RGBColor>(state->r4);
  const auto port = current_port_colors(globals);
  if (port.depth == 32) {
    const uint32_t value = static_cast<uint32_t>(index);
    output->red = static_cast<uint16_t>(((value >> 16) & 0xff) * 257);
    output->green = static_cast<uint16_t>(((value >> 8) & 0xff) * 257);
    output->blue = static_cast<uint16_t>((value & 0xff) * 257);
  } else if (port.depth == 16) {
    const uint32_t value = static_cast<uint32_t>(index);
    auto expand = [](uint32_t component) {
      return static_cast<uint16_t>((component << 11) | (component << 6) |
                                   (component << 1) | (component >> 4));
    };
    output->red = expand((value >> 10) & 31);
    output->green = expand((value >> 5) & 31);
    output->blue = expand(value & 31);
  } else if (port.depth == 1 && !port.table_handle) {
    const uint16_t value = index == 0 ? 65535 : 0;
    output->red = value;
    output->green = value;
    output->blue = value;
  } else if (port.depth > 0 && port.depth <= 8) {
    if (index < 0) throw std::invalid_argument("Index2Color received a negative index");
    const auto* table = color_table(allocator, port.table_handle);
    const int32_t selected = std::min<int32_t>(index, table->count.Get());
    *output = table->table[selected].rgb;
  } else {
    throw std::runtime_error("Index2Color does not support this pixel depth");
  }
  globals->quickdrawError = 0;
}

void classix_color_to_index(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  require_allocation(allocator, state->r3, sizeof(InterfaceLib::RGBColor), "RGB input");
  const auto& color = *allocator.ToPointer<InterfaceLib::RGBColor>(state->r3);
  const uint32_t red = color.red.Get(), green = color.green.Get(), blue = color.blue.Get();
  const auto port = current_port_colors(globals);
  if (port.depth == 32) {
    state->r3 = ((red >> 8) << 16) | ((green >> 8) << 8) | (blue >> 8);
  } else if (port.depth == 16) {
    state->r3 = ((red >> 11) << 10) | ((green >> 11) << 5) | (blue >> 11);
  } else if (port.depth == 1 && !port.table_handle) {
    state->r3 = (5 * red + 9 * green + 2 * blue) >= 16 * 32768 ? 0 : 1;
  } else if (port.depth > 0 && port.depth <= 8) {
    const auto* table = color_table(allocator, port.table_handle);
    bool grayscale = true;
    for (int i = 0; i <= table->count.Get(); ++i) {
      const auto& entry = table->table[i];
      if (entry.rgb.red.Get() != entry.rgb.green.Get() ||
          entry.rgb.red.Get() != entry.rgb.blue.Get()) {
        grayscale = false;
        break;
      }
    }
    if (grayscale) {
      const int brightness = static_cast<int>((5 * red + 9 * green + 2 * blue) >> 12);
      int closest = -1;
      int best_distance = std::numeric_limits<int>::max();
      int best_level = std::numeric_limits<int>::max();
      for (int i = 0; i <= table->count.Get(); ++i) {
        const auto& entry = table->table[i];
        if (static_cast<uint16_t>(entry.value.Get()) & 0x4000) continue;
        const int level = entry.rgb.red.Get() >> 8;
        const int distance = std::abs(brightness - level);
        if (distance < best_distance || (distance == best_distance && level <= best_level)) {
          closest = i;
          best_distance = distance;
          best_level = level;
        }
      }
      if (closest < 0)
        throw std::runtime_error("Color2Index has no unreserved color entries");
      state->r3 = static_cast<uint32_t>(closest);
    } else {
      const uint32_t inverse = inverse_for_table(globals, port.table_handle, *table);
      require_allocation(allocator, inverse, 6, "inverse table");
      const uint16_t resolution = allocator.ToPointer<Common::UInt16>(inverse + 4)->Get();
      if (resolution < 3 || resolution > 5)
        throw std::runtime_error("Color2Index received an invalid inverse table");
      const uint32_t index = ((red >> (16 - resolution)) << (2 * resolution)) |
                             ((green >> (16 - resolution)) << resolution) |
                             (blue >> (16 - resolution));
      require_allocation(allocator, inverse, 6 + static_cast<size_t>(index) + 1, "inverse table");
      state->r3 = *allocator.ToPointer<uint8_t>(inverse + 6 + index);
    }
  } else {
    throw std::runtime_error("Color2Index does not support this pixel depth");
  }
  globals->quickdrawError = 0;
}
