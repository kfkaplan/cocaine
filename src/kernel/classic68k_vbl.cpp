#include "kernel/classic68k_vbl.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace classic68k_vbl {

Manager::Manager(Memory memory) : memory_(std::move(memory)) {}

std::vector<uint32_t>& Manager::tasks() { return tasks_; }
const std::vector<uint32_t>& Manager::tasks() const { return tasks_; }
std::vector<uint32_t>& Manager::pending() { return pending_; }

void Manager::initialize_system_task(bool trace) {
  if (trace) {
    std::fprintf(stderr,
                 "Classix Sound: MixedMode 68k empty VBL queue initialized with system task\n");
  }
  tasks_.clear();
  pending_.clear();
  memory_.write32(memory_.system_task, 0);
  memory_.write16(memory_.system_task + 4, 1);
  memory_.write32(memory_.system_task + 6, memory_.system_procedure);
  memory_.write16(memory_.system_task + 10, 1);
  memory_.write16(memory_.system_task + 12, 0);
  memory_.write16(memory_.system_procedure, 0x4e75);
  tasks_.push_back(memory_.system_task);
  update_links();
}

void Manager::update_links() {
  for (size_t index = 0; index < tasks_.size(); ++index)
    memory_.write32(tasks_[index],
                    index + 1 < tasks_.size() ? tasks_[index + 1] : 0);
  memory_.write32(0x162, tasks_.empty() ? 0 : tasks_.front());
  memory_.write32(0x166, tasks_.empty() ? 0 : tasks_.back());
}

bool Manager::sync_queue() {
  std::vector<uint32_t> queue;
  std::unordered_set<uint32_t> seen;
  uint32_t item = memory_.read32(0x162);
  if (memory_.external && memory_.external() && item == 0 &&
      memory_.read32(0x166) == 0) {
    const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
    initialize_system_task(!trace || std::strcmp(trace, "0") != 0);
    return true;
  }
  while (item) {
    if ((item & 1) || item < 0x1000 || !memory_.valid(item, 14) ||
        queue.size() == 4096 || !seen.insert(item).second) {
      std::fprintf(stderr,
                   "cocaine: invalid or unsupported 68k vertical retrace queue entry "
                   "0x%08x (head 0x%08x tail 0x%08x)\n",
                   item, memory_.read32(0x162), memory_.read32(0x166));
      return false;
    }
    if (memory_.read16(item + 4) != 1 || memory_.read16(item + 12) != 0) {
      std::fprintf(stderr,
                   "cocaine: unsupported 68k vertical retrace task type %u or phase %d\n",
                   memory_.read16(item + 4),
                   static_cast<int>(static_cast<int16_t>(memory_.read16(item + 12))));
      return false;
    }
    queue.push_back(item);
    item = memory_.read32(item);
  }
  if (memory_.read32(0x166) != (queue.empty() ? 0 : queue.back())) {
    std::fprintf(stderr, "cocaine: invalid 68k vertical retrace queue tail\n");
    return false;
  }
  tasks_ = std::move(queue);
  std::erase_if(pending_, [&seen](uint32_t task) { return !seen.contains(task); });
  return true;
}

int Manager::operation(uint32_t task, bool install) {
  if ((task & 1) || task < 0x1000 || !memory_.valid(task, 14)) {
    std::fprintf(stderr, "cocaine: invalid 68k vertical retrace task\n");
    return -1;
  }
  if (memory_.read16(task + 4) != 1) return -2;
  if (install) {
    const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
    if (!trace || std::strcmp(trace, "0") != 0)
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k VBL install task=0x%08x "
                   "next=0x%08x proc=0x%08x count=%d phase=%d queue=0x%08x/0x%08x\n",
                   task, memory_.read32(task), memory_.read32(task + 6),
                   static_cast<int>(static_cast<int16_t>(memory_.read16(task + 10))),
                   static_cast<int>(static_cast<int16_t>(memory_.read16(task + 12))),
                   memory_.read32(0x162), memory_.read32(0x166));
  }
  if (!sync_queue()) return -1;
  const auto item = std::find(tasks_.begin(), tasks_.end(), task);
  if (!install) {
    if (item == tasks_.end()) return -1;
    tasks_.erase(item);
    std::erase(pending_, task);
    memory_.write32(task, 0);
    update_links();
    return 0;
  }
  if (item != tasks_.end()) {
    std::fprintf(stderr, "cocaine: duplicate 68k vertical retrace task\n");
    return -1;
  }
  if (memory_.read16(task + 12) != 0) {
    std::fprintf(stderr, "cocaine: 68k vertical retrace phase is not supported\n");
    return -1;
  }
  const uint32_t procedure = memory_.read32(task + 6);
  if ((procedure & 1) || procedure < 0x1000 || !memory_.valid(procedure, 2)) {
    std::fprintf(stderr, "cocaine: invalid 68k vertical retrace procedure\n");
    return -1;
  }
  tasks_.push_back(task);
  update_links();
  return 0;
}

}  // namespace classic68k_vbl
