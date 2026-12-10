#include "FileMapping.h"

#include <sys/mman.h>

#include <cstring>
#include <stdexcept>

namespace Common {

FileMapping::FileMapping(const void* data, size_t size)
    : fileSize(size), address(nullptr), file("<memory fragment>") {
  if (!data || !size) throw std::invalid_argument("empty memory fragment");
  address = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  if (address == MAP_FAILED) {
    address = nullptr;
    throw std::runtime_error("cannot allocate memory fragment mapping");
  }
  std::memcpy(address, data, size);
}

}  // namespace Common
