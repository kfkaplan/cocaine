#include "kernel/classix_ipc_io.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <thread>
#include <tuple>

int main() {
  int fds[2];
  if (pipe(fds) != 0) return 1;
  const uint32_t key = 0x12345678;
  const uint32_t origin = 0x23456789;
  const std::array<uint8_t, 8> rect{1, 2, 3, 4, 5, 6, 7, 8};
  std::thread writer([&] {
    const auto writePart = [&](const void* data, size_t size) {
      if (write(fds[1], data, size) != static_cast<ssize_t>(size))
        std::terminate();
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    };
    writePart(&key, sizeof key);
    writePart(&origin, sizeof origin);
    writePart(rect.data(), 3);
    writePart(rect.data() + 3, 5);
    close(fds[1]);
  });
  std::tuple<uint32_t, uint32_t, std::array<uint8_t, 8>> result{};
  classix_read_ipc_tuple(fds[0], result, std::make_index_sequence<3>{});
  bool truncated = false;
  try {
    uint32_t extra;
    classix_read_ipc_exact(fds[0], &extra, sizeof extra);
  } catch (const std::runtime_error&) {
    truncated = true;
  }
  writer.join();
  close(fds[0]);
  return std::get<0>(result) == key && std::get<1>(result) == origin &&
      std::get<2>(result) == rect && truncated ? 0 : 2;
}
