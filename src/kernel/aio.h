#pragma once
// The guest's outstanding asynchronous I/O requests (aio.cpp).

#include <cstddef>
#include <map>
#include <memory>
#include <mutex>

#include "common.h"

struct AioRequest;

// Owns every request the host kernel has been given for this process. The
// host kernel only ever sees memory owned here, never guest memory, so a
// guest unmapping a buffer can't make it write into freed or reused pages.
// Destroying the table cancels and waits for whatever is still running.
struct AioTable {
  AioTable() = default;
  AioTable(const AioTable&) = delete;
  AioTable& operator=(const AioTable&) = delete;
  ~AioTable();

  std::mutex mu;
  std::map<u32, std::shared_ptr<AioRequest>> requests;  // by guest control block
  size_t buffered = 0;  // bytes of bounce buffers outstanding
};
