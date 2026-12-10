#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace classic68k_vbl {

struct Memory {
  std::function<bool(uint32_t, uint32_t)> valid;
  std::function<uint16_t(uint32_t)> read16;
  std::function<uint32_t(uint32_t)> read32;
  std::function<void(uint32_t, uint16_t)> write16;
  std::function<void(uint32_t, uint32_t)> write32;
  std::function<bool()> external;
  uint32_t system_task = 0;
  uint32_t system_procedure = 0;
};

class Manager {
 public:
  explicit Manager(Memory memory = {});

  std::vector<uint32_t>& tasks();
  const std::vector<uint32_t>& tasks() const;
  std::vector<uint32_t>& pending();

  void initialize_system_task(bool trace = false);
  void update_links();
  bool sync_queue();
  int operation(uint32_t task, bool install);

 private:
  Memory memory_;
  std::vector<uint32_t> tasks_;
  std::vector<uint32_t> pending_;
};

}  // namespace classic68k_vbl
