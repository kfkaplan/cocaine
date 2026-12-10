#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "kernel/classic68k.h"

namespace InterfaceLib {
struct Globals;
}

namespace PPCVM {
struct MachineState;
}

class Classix68kMemoryBridge {
 public:
  explicit Classix68kMemoryBridge(InterfaceLib::Globals* globals,
                                 PPCVM::MachineState* ppc_state = nullptr);
  Classix68kMemoryBridge(const Classix68kMemoryBridge&) = delete;
  Classix68kMemoryBridge& operator=(const Classix68kMemoryBridge&) = delete;
  Classix68kMemoryBridge(Classix68kMemoryBridge&&) = delete;
  Classix68kMemoryBridge& operator=(Classix68kMemoryBridge&&) = delete;

  Classic68kMemory& memory() { return memory_; }
  uint32_t low_memory_base() const { return low_memory_base_; }
  void add_alias(uint32_t base, uint32_t size);
  bool has_vbl_tasks() const;
  void begin_soundbase_capture(uint32_t address);
  std::optional<uint32_t> soundbase_first_write() const { return soundbase_first_write_; }

 private:
  uint32_t resolve_address(uint32_t address, uint32_t size) const;

  InterfaceLib::Globals* globals_;
  PPCVM::MachineState* ppc_state_;
  uint32_t low_memory_base_;
  uint32_t soundbase_capture_base_ = 0;
  std::optional<uint32_t> soundbase_first_write_;
  std::vector<std::pair<uint32_t, uint32_t>> aliases_;
  Classic68kMemory memory_;
};

void classix_service_mixed_mode_vbl(InterfaceLib::Globals* globals,
                                    PPCVM::MachineState* ppc_state);
void classix_service_window_vbl(InterfaceLib::Globals* globals,
                                PPCVM::MachineState* ppc_state);
bool classix_mixed_mode_vbl_active(InterfaceLib::Globals* globals);
void classix_release_mixed_mode_state(InterfaceLib::Globals* globals);
void classix_snd_new_channel(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_snd_play(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_snd_play_double_buffer(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_service_double_buffer(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_poll_sound_callbacks(void* globals, void* state);
bool classix_double_buffer_active(InterfaceLib::Globals* globals);
void classix_snd_do_command(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_snd_dispose_channel(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_snd_channel_status(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_snd_manager_status(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_snd_control(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_snd_version(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_snd_start_file_play(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_snd_pause_file_play(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_snd_stop_file_play(InterfaceLib::Globals*, PPCVM::MachineState*);
