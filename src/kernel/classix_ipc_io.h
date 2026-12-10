#pragma once

#include <cerrno>
#include <cstddef>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <unistd.h>

inline void classix_read_ipc_exact(int fd, void* data, size_t size) {
  auto* bytes = static_cast<unsigned char*>(data);
  while (size) {
    const ssize_t count = ::read(fd, bytes, size);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) throw std::runtime_error("Classix IPC response ended during a value");
    bytes += count;
    size -= static_cast<size_t>(count);
  }
}

template<typename Tuple, size_t... I>
void classix_read_ipc_tuple(int fd, Tuple& tuple, std::index_sequence<I...>) {
  (classix_read_ipc_exact(fd, &std::get<I>(tuple), sizeof(std::get<I>(tuple))), ...);
}
