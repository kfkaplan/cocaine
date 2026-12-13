#include "kernel/classix_sound.h"
#include "kernel/classix_window_def.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "audio/classic_sound.h"
#include "audio/classic_sound_file.h"
#include "kernel/classix_file_manager.h"
#include "kernel/classix_pointer_memory.h"
#include "CommonDefinitions.h"
#include "InterfaceLib.h"
#include "MachineState.h"
#include "Prototypes.h"

namespace {
constexpr int32_t kNoErr = 0;
constexpr int32_t kUnimpErr = -4;
constexpr int32_t kMemFullErr = -108;
constexpr int32_t kParamErr = -50;
constexpr uint16_t kFreqDurationCmd = 40;
constexpr uint16_t kVolumeCmd = 46;
constexpr uint16_t kBufferCmd = 81;
constexpr uint16_t kQuietCmd = 3;
constexpr uint16_t kFlushCmd = 4;
constexpr uint16_t kFirstSoundFormat = 1;
constexpr uint16_t kSecondSoundFormat = 2;
constexpr uint8_t kStandardSoundHeader = 0x00;
constexpr uint8_t kExtendedSoundHeader = 0xff;
constexpr uint8_t kCompressedSoundHeader = 0xfe;
constexpr size_t kMaxSoundBytes = 16 * 1024 * 1024;
constexpr size_t kSndChannelQueueLength = 128;
constexpr uint16_t kSndChannelEnabled = 1;
constexpr uint32_t kMixedModeLowMemorySize = 0x3000;
constexpr uint32_t kVBLSystemTask = 0x2210;
constexpr uint32_t kVIAAddress = 0x01d4;
constexpr uint32_t kVIARegisterSize = 0x2000;
constexpr uint32_t kSdVolumeAddress = 0x0260;
constexpr uint32_t kSoundBaseAddress = 0x0266;
constexpr uint32_t kSoundBufferSamples = 370;
constexpr uint32_t kSoundBufferSize = kSoundBufferSamples * 2;
constexpr uint32_t kSoundBufferCount = 2;
constexpr uint32_t kSoundBufferAllocationSize =
    kSoundBufferCount * kSoundBufferSize;
constexpr double kSoundBaseSampleRate = 60.0 * kSoundBufferSamples;

struct GuestSndCommand {
  Common::UInt16 cmd;
  Common::SInt16 param1;
  Common::SInt32 param2;
};

struct GuestSndChannel {
  Common::UInt32 next_channel;
  Common::UInt32 first_modifier;
  Common::UInt32 callback;
  Common::SInt32 user_info;
  Common::SInt32 wait;
  GuestSndCommand command_in_progress;
  Common::SInt16 flags;
  Common::SInt16 queue_length;
  Common::SInt16 queue_head;
  Common::SInt16 queue_tail;
  GuestSndCommand queue[kSndChannelQueueLength];
};
static_assert(sizeof(GuestSndChannel) == 1060);

struct Channel {
  float left = 1.0f;
  float right = 1.0f;
  uint32_t attributes = 0;
  bool owns_record = true;
};

std::mutex g_channels_mutex;
std::unordered_map<uint32_t, Channel> g_channels;
Channel g_global_channel;
struct FilePlay {
  std::shared_ptr<classic_sound::FilePlayback> playback;
};
std::unordered_map<InterfaceLib::Globals*, std::unordered_map<uint32_t, FilePlay>> g_file_plays;
struct DoublePlay {
  std::shared_ptr<classic_sound::DoubleBufferPlayback> playback;
  uint32_t channel, buffers[2], callback;
  PPCVM::MachineState context;
  uint32_t channels, bits;
  std::thread::id thread;
};
std::recursive_mutex g_double_mutex;
std::unordered_map<InterfaceLib::Globals*, std::unordered_map<uint32_t, std::shared_ptr<DoublePlay>>>
    g_double_plays;

std::shared_ptr<DoublePlay> double_play(InterfaceLib::Globals* globals, uint32_t channel) {
  std::lock_guard lock(g_double_mutex);
  const auto owner = g_double_plays.find(globals);
  if (owner == g_double_plays.end()) return {};
  const auto found = owner->second.find(channel);
  return found == owner->second.end() ? nullptr : found->second;
}

void forget_double_play(InterfaceLib::Globals* globals, uint32_t channel) {
  std::lock_guard lock(g_double_mutex);
  const auto owner = g_double_plays.find(globals);
  if (owner == g_double_plays.end()) return;
  const auto found = owner->second.find(channel);
  if (found != owner->second.end()) {
    found->second->playback->stop();
    owner->second.erase(found);
  }
}

std::shared_ptr<classic_sound::FilePlayback> file_play(InterfaceLib::Globals* globals,
                                                      uint32_t channel) {
  std::lock_guard lock(g_channels_mutex);
  const auto owner = g_file_plays.find(globals);
  if (owner == g_file_plays.end()) return {};
  const auto found = owner->second.find(channel);
  return found == owner->second.end() ? nullptr : found->second.playback;
}

void forget_file_play(InterfaceLib::Globals* globals, uint32_t channel) {
  std::lock_guard lock(g_channels_mutex);
  const auto owner = g_file_plays.find(globals);
  if (owner == g_file_plays.end()) return;
  const auto found = owner->second.find(channel);
  if (found != owner->second.end()) {
    found->second.playback->stop();
    owner->second.erase(found);
  }
}
std::mutex g_mixed_mode_mutex;
std::unordered_map<InterfaceLib::Globals*, uint32_t> g_mixed_mode_low_memory;
std::unordered_map<InterfaceLib::Globals*, uint32_t> g_mixed_mode_via;
std::unordered_map<InterfaceLib::Globals*, uint32_t> g_mixed_mode_sound_buffer;
std::unordered_map<InterfaceLib::Globals*, Classix68kPointerMemory> g_mixed_mode_pointers;
std::unordered_map<InterfaceLib::Globals*, std::unordered_set<uint32_t>>
    g_mixed_mode_detached_handles;
std::unordered_map<InterfaceLib::Globals*,
                   std::unordered_map<uint32_t, std::weak_ptr<const Common::AllocationDetails>>>
    g_mixed_mode_allocated_handles;
struct VBLContext {
  uint32_t a4 = 0;
  uint32_t a5 = 0;
};
std::unordered_map<InterfaceLib::Globals*,
                   std::unordered_map<uint32_t, VBLContext>> g_vbl_contexts;
std::unordered_map<InterfaceLib::Globals*, std::chrono::steady_clock::time_point>
    g_next_vbl;
std::atomic<bool> g_soundbase_reported{false};
std::atomic<uint32_t> g_soundbase_trace_blocks{0};
std::atomic<uint32_t> g_via_write_trace_count{0};
std::atomic<uint32_t> g_via_read_trace_count{0};
std::atomic<uint32_t> g_soundbase_non_silence_write_trace_count{0};
std::atomic<uint32_t> g_mdrv_resource_trace_count{0};

bool trace_sound() {
  const char* value = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
  return !value || std::strcmp(value, "0") != 0;
}

void trace_sound_call(const char* name) {
  if (trace_sound()) std::fprintf(stderr, "Classix Sound: %s\n", name);
}

bool read_bytes(InterfaceLib::Globals& globals, uint32_t address, void* output, size_t size) {
  return globals.allocator.ReadGuestMemory(address, output, size);
}

bool write_bytes(InterfaceLib::Globals& globals, uint32_t address, const void* input,
                 size_t size) {
  if (address == 0 || size == 0) return false;
  std::vector<uint8_t> checked(size);
  if (!read_bytes(globals, address, checked.data(), size)) return false;
  std::memcpy(globals.allocator.ToPointer<void>(address), input, size);
  return true;
}

bool read_u16(InterfaceLib::Globals& globals, uint32_t address, uint16_t& value) {
  uint8_t bytes[2];
  if (!read_bytes(globals, address, bytes, sizeof(bytes))) return false;
  value = static_cast<uint16_t>((uint16_t(bytes[0]) << 8) | bytes[1]);
  return true;
}

bool read_u32(InterfaceLib::Globals& globals, uint32_t address, uint32_t& value) {
  uint8_t bytes[4];
  if (!read_bytes(globals, address, bytes, sizeof(bytes))) return false;
  value = (uint32_t(bytes[0]) << 24) | (uint32_t(bytes[1]) << 16) |
          (uint32_t(bytes[2]) << 8) | bytes[3];
  return true;
}

bool add_offset(uint32_t address, uint32_t offset, uint32_t& result) {
  if (address > std::numeric_limits<uint32_t>::max() - offset) return false;
  result = address + offset;
  return true;
}

bool channel_gain(uint32_t address, Channel& result) {
  std::lock_guard lock(g_channels_mutex);
  if (address == 0) {
    result = g_global_channel;
    return true;
  }
  const auto found = g_channels.find(address);
  if (found == g_channels.end()) return false;
  result = found->second;
  return true;
}

int32_t play_header(InterfaceLib::Globals& globals, uint32_t header, const Channel& channel) {
  uint8_t standard[22];
  if (!read_bytes(globals, header, standard, sizeof(standard))) return kParamErr;

  const uint32_t sample_pointer = (uint32_t(standard[0]) << 24) |
                                  (uint32_t(standard[1]) << 16) |
                                  (uint32_t(standard[2]) << 8) | standard[3];
  const uint32_t length = (uint32_t(standard[4]) << 24) |
                          (uint32_t(standard[5]) << 16) |
                          (uint32_t(standard[6]) << 8) | standard[7];
  const uint32_t rate_fixed = (uint32_t(standard[8]) << 24) |
                              (uint32_t(standard[9]) << 16) |
                              (uint32_t(standard[10]) << 8) | standard[11];
  const uint8_t encoding = standard[20];

  uint32_t channels = 1;
  uint32_t bits = 8;
  uint32_t sample_size = length;
  uint32_t data_offset = sizeof(standard);
  if (encoding == kExtendedSoundHeader) {
    uint32_t channels_address, frames_address, sample_size_address;
    if (!add_offset(header, 4, channels_address) || !add_offset(header, 22, frames_address) ||
        !add_offset(header, 48, sample_size_address))
      return kParamErr;
    uint32_t frame_count;
    uint16_t extended_sample_bits;
    if (!read_u32(globals, channels_address, channels) ||
        !read_u32(globals, frames_address, frame_count) ||
        !read_u16(globals, sample_size_address, extended_sample_bits) || channels == 0 ||
        channels > 2 || (extended_sample_bits != 8 && extended_sample_bits != 16))
      return kParamErr;
    bits = extended_sample_bits;
    const uint32_t bytes_per_sample = bits / 8;
    if (frame_count > kMaxSoundBytes / (channels * bytes_per_sample)) return kParamErr;
    sample_size = frame_count * channels * bytes_per_sample;
    data_offset = 64;
  } else if (encoding == kCompressedSoundHeader) {
    return kUnimpErr;
  } else if (encoding != kStandardSoundHeader) {
    return kUnimpErr;
  }
  if (sample_size == 0 || sample_size > kMaxSoundBytes) return kParamErr;

  uint32_t sample_address = sample_pointer;
  if (sample_address == 0 && !add_offset(header, data_offset, sample_address)) return kParamErr;
  const uint32_t rate_integer = rate_fixed >> 16;
  if (rate_integer < 1000 || rate_integer > 192000) return kParamErr;

  std::vector<uint8_t> bytes(sample_size);
  if (!read_bytes(globals, sample_address, bytes.data(), bytes.size())) return kParamErr;
  std::vector<float> samples;
  if (!classic_sound::decode_pcm(bytes.data(), bytes.size(), channels, bits, samples))
    return kParamErr;
  return classic_sound::enqueue(samples, channels, rate_fixed / 65536.0, channel.left,
                                channel.right)
             ? kNoErr
             : kUnimpErr;
}

int32_t execute_command(InterfaceLib::Globals& globals, uint32_t channel_address,
                        uint32_t command_address) {
  Channel channel;
  if (!channel_gain(channel_address, channel)) return kParamErr;

  uint16_t command, parameter1;
  uint32_t parameter2;
  uint32_t address;
  if (!read_u16(globals, command_address, command) ||
      !add_offset(command_address, 2, address) || !read_u16(globals, address, parameter1) ||
      !add_offset(command_address, 4, address) || !read_u32(globals, address, parameter2))
    return kParamErr;

  if (command == kBufferCmd) return play_header(globals, parameter2, channel);
  if (command == kFreqDurationCmd) {
    const uint32_t duration = parameter2 & 0xffff;
    return classic_sound::enqueue_tone(parameter1, duration, channel.left, channel.right)
               ? kNoErr
               : kParamErr;
  }
  if (command == kVolumeCmd) {
    channel.left = ((parameter2 >> 16) & 0xffff) / 256.0f;
    channel.right = (parameter2 & 0xffff) / 256.0f;
    if (auto playback = file_play(&globals, channel_address))
      playback->set_gain(channel.left, channel.right);
    if (auto playback = double_play(&globals, channel_address))
      playback->playback->set_gain(channel.left, channel.right);
    std::lock_guard lock(g_channels_mutex);
    if (channel_address == 0) {
      g_global_channel = channel;
    } else {
      auto found = g_channels.find(channel_address);
      if (found == g_channels.end()) return kParamErr;
      found->second = channel;
    }
    return kNoErr;
  }
  if (command == kQuietCmd || command == kFlushCmd) {
    forget_file_play(&globals, channel_address);
    forget_double_play(&globals, channel_address);
    classic_sound::clear();
    return kNoErr;
  }
  if (command == 11 || command == 12) {
    if (auto playback = file_play(&globals, channel_address);
        playback && playback->busy() && playback->paused() != (command == 11))
      playback->toggle_pause();
    return kNoErr;
  }
  switch (command) {
    case 2:   // freeCmd
    case 5:   // reInitCmd
    case 10:  // waitCmd
    case 13:  // callBackCmd
    case 14:  // syncCmd
    case 41:  // restCmd
    case 42:  // freqCmd
    case 43:  // ampCmd
    case 44:  // timbreCmd
    case 46:  // volumeCmd was handled above
    case 82:  // rateCmd
    case 83:  // continueCmd
      return kNoErr;
    default:
      return kUnimpErr;
  }
}

bool clear_output(InterfaceLib::Globals& globals, uint32_t address, size_t length) {
  if (length == 0) return true;
  if (address == 0 || length > 4096) return false;
  std::vector<uint8_t> checked(length);
  if (!read_bytes(globals, address, checked.data(), checked.size())) return false;
  auto* destination = globals.allocator.ToPointer<uint8_t>(address);
  std::memset(destination, 0, length);
  return true;
}

}  // namespace

Classix68kMemoryBridge::Classix68kMemoryBridge(
    InterfaceLib::Globals* globals, PPCVM::MachineState* ppc_state)
    : globals_(globals), ppc_state_(ppc_state), low_memory_base_(0) {
  if (!globals_) throw std::invalid_argument("68k memory bridge requires InterfaceLib globals");
  uint32_t via_base = 0;
  uint32_t sound_buffer_base = 0;
  {
    std::lock_guard lock(g_mixed_mode_mutex);
    g_mixed_mode_pointers.try_emplace(globals_, globals_->allocator);
    auto found = g_mixed_mode_low_memory.find(globals_);
    if (found == g_mixed_mode_low_memory.end()) {
      void* allocation = globals_->allocator.Allocate(
          "Mixed Mode 68k low memory", kMixedModeLowMemorySize);
      std::memset(allocation, 0, kMixedModeLowMemorySize);
      static_cast<uint8_t*>(allocation)[kSdVolumeAddress] = 7;
      low_memory_base_ = globals_->allocator.ToIntPtr(allocation);
      g_mixed_mode_low_memory.emplace(globals_, low_memory_base_);
    } else {
      low_memory_base_ = found->second;
    }

    auto via = g_mixed_mode_via.find(globals_);
    if (via == g_mixed_mode_via.end()) {
      void* allocation =
          globals_->allocator.Allocate("Mixed Mode 68k virtual VIA", kVIARegisterSize);
      std::memset(allocation, 0, kVIARegisterSize);
      via_base = globals_->allocator.ToIntPtr(allocation);
      g_mixed_mode_via.emplace(globals_, via_base);
    } else {
      via_base = via->second;
    }
    auto sound_buffer = g_mixed_mode_sound_buffer.find(globals_);
    if (sound_buffer == g_mixed_mode_sound_buffer.end()) {
      auto* allocation = static_cast<uint8_t*>(
          globals_->allocator.Allocate("Mixed Mode 68k SoundBase buffer",
                                       kSoundBufferAllocationSize));
      std::memset(allocation, 0, kSoundBufferAllocationSize);
      for (uint32_t buffer = 0; buffer < kSoundBufferCount; ++buffer) {
        for (uint32_t i = 0; i < kSoundBufferSamples; ++i)
          allocation[buffer * kSoundBufferSize + i * 2] = 0x80;
      }
      sound_buffer_base = globals_->allocator.ToIntPtr(allocation);
      g_mixed_mode_sound_buffer.emplace(globals_, sound_buffer_base);
    } else {
      sound_buffer_base = sound_buffer->second;
    }
  }
  memory_.valid = [this](uint32_t address, uint32_t size) {
    if (address < kMixedModeLowMemorySize)
      return size <= kMixedModeLowMemorySize - address;
    return resolve_address(address, size) != 0;
  };
  memory_.read = [this, via_base](uint32_t address) {
    if (address >= 0x0cd0 && address < 0x0cd4 &&
        globals_->allocator.IsGuestMemoryAccessible(address, 1))
      return *globals_->allocator.ToPointer<uint8_t>(address);
    const uint32_t resolved =
        address < kMixedModeLowMemorySize
            ? low_memory_base_ + address
            : resolve_address(address, 1);
    const uint8_t value = *globals_->allocator.ToPointer<uint8_t>(resolved);
    if (resolved >= via_base && resolved - via_base < kVIARegisterSize &&
        trace_sound()) {
      const uint32_t offset = resolved - via_base;
      if (g_via_read_trace_count.fetch_add(1) < 64)
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k VIA read offset=0x%04x "
                     "value=0x%02x\n",
                     offset, value);
    }
    return value;
  };
  memory_.write = [this, via_base, sound_buffer_base](uint32_t address,
                                                       uint8_t value) {
    if (address >= 0x0cd0 && address < 0x0cd4 &&
        globals_->allocator.IsGuestMemoryAccessible(address, 1)) {
      *globals_->allocator.ToPointer<uint8_t>(address) = value;
      return;
    }
    const uint32_t resolved =
        address < kMixedModeLowMemorySize
            ? low_memory_base_ + address
            : resolve_address(address, 1);
    if (soundbase_capture_base_ && !soundbase_first_write_ &&
        resolved >= soundbase_capture_base_) {
      const uint32_t offset = resolved - soundbase_capture_base_;
      if (offset < kSoundBufferAllocationSize && offset % 2 == 0)
        soundbase_first_write_ = offset;
    }
    if (resolved >= via_base && resolved - via_base < kVIARegisterSize &&
        trace_sound()) {
      const uint32_t offset = resolved - via_base;
      if (g_via_write_trace_count.fetch_add(1) < 64)
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k VIA write offset=0x%04x value=0x%02x\n",
                     offset, value);
    }
    if (resolved >= sound_buffer_base &&
        resolved - sound_buffer_base < kSoundBufferAllocationSize &&
        trace_sound()) {
      const uint32_t buffer_offset = resolved - sound_buffer_base;
      const uint32_t sample_offset = buffer_offset % kSoundBufferSize;
      const bool silence_byte =
          ((sample_offset & 1) == 0 && value == 0x80) ||
          ((sample_offset & 1) != 0 && value == 0x00);
      if (!silence_byte &&
          g_soundbase_non_silence_write_trace_count.fetch_add(1) < 32)
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k SoundBase non-silence write "
                     "buffer=%u offset=0x%03x value=0x%02x\n",
                     buffer_offset / kSoundBufferSize, sample_offset, value);
    }
    *globals_->allocator.ToPointer<uint8_t>(resolved) = value;
  };
  uint32_t current_via = 0;
  for (uint32_t i = 0; i < 4; ++i)
    current_via = (current_via << 8) | memory_.read(kVIAAddress + i);
  if (current_via == 0 || !memory_.valid(current_via, kVIARegisterSize)) {
    for (uint32_t i = 0; i < 4; ++i)
      memory_.write(kVIAAddress + i,
                    static_cast<uint8_t>(via_base >> (24 - i * 8)));
    if (trace_sound())
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k virtual VIA pointer "
                   "replaced 0x%08x with 0x%08x\n",
                   current_via, via_base);
  }
  uint32_t current_sound_buffer = 0;
  for (uint32_t i = 0; i < 4; ++i)
    current_sound_buffer = (current_sound_buffer << 8) |
                           memory_.read(kSoundBaseAddress + i);
  if (current_sound_buffer == 0 ||
      !memory_.valid(current_sound_buffer, kSoundBufferAllocationSize)) {
    for (uint32_t i = 0; i < 4; ++i)
      memory_.write(kSoundBaseAddress + i,
                    static_cast<uint8_t>(sound_buffer_base >> (24 - i * 8)));
    if (trace_sound())
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k SoundBase buffer pointer "
                   "replaced 0x%08x with 0x%08x\n",
                   current_sound_buffer, sound_buffer_base);
  }
  memory_.new_pointer = [this](uint32_t size, bool clear, bool, uint32_t& address) {
    std::lock_guard lock(g_mixed_mode_mutex);
    auto pointers = g_mixed_mode_pointers.find(globals_);
    if (pointers == g_mixed_mode_pointers.end())
      throw std::runtime_error("Mixed Mode pointer allocation has no active memory");
    return pointers->second.allocate(size, clear, address);
  };
  memory_.new_handle = [this](uint32_t size, bool clear, bool, uint32_t& handle) {
    handle = 0;
    if (size > INT32_MAX - 4) return static_cast<int>(kMemFullErr);
    PPCVM::MachineState call{};
    call.r3 = size;
    try {
      (clear ? InterfaceLib_NewHandleClear : InterfaceLib_NewHandle)(globals_, &call);
      handle = call.r3;
      const auto details = globals_->allocator.GetDetails(handle);
      if (!handle || !details) throw std::bad_alloc();
      std::lock_guard lock(g_mixed_mode_mutex);
      g_mixed_mode_allocated_handles[globals_][handle] = details;
      return 0;
    } catch (const std::bad_alloc&) {
      if (handle) {
        PPCVM::MachineState dispose{};
        dispose.r3 = handle;
        InterfaceLib_DisposeHandle(globals_, &dispose);
        handle = 0;
      }
      return static_cast<int>(kMemFullErr);
    }
  };
  memory_.pointer_operation = [this](uint32_t address, bool dispose) {
    const uint32_t actual = resolve_address(address, 1);
    if (!actual) return -111;
    std::lock_guard lock(g_mixed_mode_mutex);
    auto pointers = g_mixed_mode_pointers.find(globals_);
    if (pointers == g_mixed_mode_pointers.end())
      throw std::runtime_error("Mixed Mode pointer operation has no active memory");
    return pointers->second.operation(actual, dispose);
  };
  memory_.get_trap_address = [](uint32_t number) {
    return 0xff000000u | classic68k_toolbox_trap_opcode(number);
  };
  memory_.window_manager_port = [this] {
    auto output = globals_->allocator.AllocateAuto("68k WDEF Window Manager port", sizeof(Common::UInt32));
    PPCVM::MachineState call{};
    call.r3 = globals_->allocator.ToIntPtr(output.ToPointer<void>());
    InterfaceLib_GetWMgrPort(globals_, &call);
    return output.ToPointer<Common::UInt32>()->Get();
  };
  memory_.color_window_manager_port = [this] {
    auto output = globals_->allocator.AllocateAuto("68k WDEF color Window Manager port", sizeof(Common::UInt32));
    PPCVM::MachineState call{};
    call.r3 = globals_->allocator.ToIntPtr(output.ToPointer<void>());
    InterfaceLib_GetCWMgrPort(globals_, &call);
    return output.ToPointer<Common::UInt32>()->Get();
  };
  memory_.main_graphics_device = [this] {
    PPCVM::MachineState call{};
    InterfaceLib_GetMainDevice(globals_, &call);
    return call.r3;
  };
  memory_.get_aux_window = [this](uint32_t window, uint32_t& handle, bool& found) {
    found = classix_get_aux_window(globals_, window, handle);
    return true;
  };
  memory_.set_pen_size = [this](uint32_t address, int16_t width, int16_t height) {
    if (!address || (address != globals_->windowManagerPortAddress &&
                     address != globals_->colorWindowManagerPortAddress) ||
        !globals_->allocator.IsGuestMemoryAccessible(address, sizeof(InterfaceLib::UGrafPort)))
      return false;
    auto& previous = globals_->grafPorts.GetCurrentPort();
    struct RestorePort {
      InterfaceLib::GrafPortManager& ports;
      InterfaceLib::UGrafPort& previous;
      ~RestorePort() { ports.SetCurrentPort(previous); }
    } restore{globals_->grafPorts, previous};
    PPCVM::MachineState call{};
    call.r3 = address;
    InterfaceLib_SetPort(globals_, &call);
    call.r3 = static_cast<uint32_t>(width);
    call.r4 = static_cast<uint32_t>(height);
    InterfaceLib_PenSize(globals_, &call);
    return true;
  };
  memory_.pen_pattern = [this](uint32_t port, std::array<uint8_t, 8>& pattern, bool write) {
    if (!port || (port != globals_->windowManagerPortAddress &&
                  port != globals_->colorWindowManagerPortAddress))
      return false;
    auto storage = globals_->allocator.AllocateAuto("68k WDEF pen state", 18);
    auto& previous = globals_->grafPorts.GetCurrentPort();
    struct RestorePort {
      InterfaceLib::GrafPortManager& ports;
      InterfaceLib::UGrafPort& previous;
      ~RestorePort() { ports.SetCurrentPort(previous); }
    } restore{globals_->grafPorts, previous};
    PPCVM::MachineState call{};
    call.r3 = port;
    InterfaceLib_SetPort(globals_, &call);
    call.r3 = globals_->allocator.ToIntPtr(storage.ToPointer<void>());
    if (write) {
      std::copy(pattern.begin(), pattern.end(), storage.ToPointer<uint8_t>());
      InterfaceLib_PenPat(globals_, &call);
    } else {
      InterfaceLib_GetPenState(globals_, &call);
      std::copy_n(storage.ToPointer<uint8_t>() + 10, pattern.size(), pattern.begin());
    }
    return true;
  };
  memory_.background_pattern = [this](uint32_t address, std::array<uint8_t, 8>& pattern,
                                      bool write) {
    if (!address || (address != globals_->windowManagerPortAddress &&
                     address != globals_->colorWindowManagerPortAddress))
      return false;
    auto& port = *globals_->allocator.ToPointer<InterfaceLib::UGrafPort>(address);
    if (!write) {
      if (!port.IsColor()) {
        std::copy_n(port.gray.bkPat.pat, pattern.size(), pattern.begin());
        return true;
      }
      const uint32_t handle = port.color.bkPixPat.Get();
      if (!handle) {
        pattern.fill(0);
        return true;
      }
      if (!globals_->allocator.IsGuestMemoryAccessible(handle, sizeof(Common::UInt32)))
        return false;
      const uint32_t record = globals_->allocator.ToPointer<Common::UInt32>(handle)->Get();
      if (!record || !globals_->allocator.IsGuestMemoryAccessible(record, 28) ||
          globals_->allocator.ToPointer<Common::UInt16>(record)->Get() != 0)
        return false;
      std::copy_n(globals_->allocator.ToPointer<uint8_t>(record + 20), pattern.size(),
                  pattern.begin());
      return true;
    }
    auto storage = globals_->allocator.AllocateAuto("68k WDEF background pattern", 8);
    std::copy(pattern.begin(), pattern.end(), storage.ToPointer<uint8_t>());
    auto& previous = globals_->grafPorts.GetCurrentPort();
    struct RestorePort {
      InterfaceLib::GrafPortManager& ports;
      InterfaceLib::UGrafPort& previous;
      ~RestorePort() { ports.SetCurrentPort(previous); }
    } restore{globals_->grafPorts, previous};
    PPCVM::MachineState call{};
    call.r3 = address;
    InterfaceLib_SetPort(globals_, &call);
    call.r3 = globals_->allocator.ToIntPtr(storage.ToPointer<void>());
    InterfaceLib_BackPat(globals_, &call);
    return true;
  };
  memory_.port_color = [this](uint32_t address, std::array<uint16_t, 3>& color,
                              bool foreground, bool write) {
    if (!address || (address != globals_->windowManagerPortAddress &&
                     address != globals_->colorWindowManagerPortAddress))
      return false;
    auto storage = globals_->allocator.AllocateAuto("68k WDEF port color", 6);
    auto* components = storage.ToPointer<Common::UInt16>();
    auto& previous = globals_->grafPorts.GetCurrentPort();
    struct RestorePort {
      InterfaceLib::GrafPortManager& ports;
      InterfaceLib::UGrafPort& previous;
      ~RestorePort() { ports.SetCurrentPort(previous); }
    } restore{globals_->grafPorts, previous};
    PPCVM::MachineState call{};
    call.r3 = address;
    InterfaceLib_SetPort(globals_, &call);
    call.r3 = globals_->allocator.ToIntPtr(components);
    if (write) {
      for (size_t i = 0; i < color.size(); ++i) components[i].Set(color[i]);
      if (foreground) InterfaceLib_RGBForeColor(globals_, &call);
      else InterfaceLib_RGBBackColor(globals_, &call);
    }
    call.r3 = globals_->allocator.ToIntPtr(components);
    if (foreground) InterfaceLib_GetForeColor(globals_, &call);
    else InterfaceLib_GetBackColor(globals_, &call);
    for (size_t i = 0; i < color.size(); ++i) color[i] = components[i].Get();
    return true;
  };
  memory_.get_resource = [this](uint32_t type, uint16_t id) {
    auto* resource =
        globals_->resources().GetRawResource(Common::FourCharCode(type), id);
    const uint32_t handle =
        resource == nullptr
            ? 0u
            : globals_->allocator.ToIntPtr(&resource->handle());
    const bool music_resource =
        type == 0x4d445256 || type == 0x534f4e47 || type == 0x4d494449 ||
        type == 0x494e5354 || type == 0x736e6420;
    if (trace_sound() && music_resource &&
        g_mdrv_resource_trace_count.fetch_add(1) < 64) {
      const uint8_t* data = resource == nullptr ? nullptr : resource->begin();
      const size_t size =
          resource == nullptr
              ? 0
              : static_cast<size_t>(resource->end() - resource->begin());
      std::fprintf(stderr,
                   "Classix Sound: MixedMode GetResource type=0x%08x id=%u "
                   "handle=0x%08x data=0x%08x size=%zu first="
                   "%02x%02x%02x%02x\n",
                   type, id, handle,
                   data == nullptr ? 0u : globals_->allocator.ToIntPtr(data),
                   size, size > 0 ? data[0] : 0, size > 1 ? data[1] : 0,
                   size > 2 ? data[2] : 0, size > 3 ? data[3] : 0);
    }
    return handle;
  };
  memory_.detach_resource = [this](uint32_t handle) {
    if (!globals_->resources().DetachResource(handle)) return -192;
    std::lock_guard lock(g_mixed_mode_mutex);
    g_mixed_mode_detached_handles[globals_].insert(handle);
    return 0;
  };
  memory_.release_resource = [this](uint32_t handle) {
    PPCVM::MachineState call{};
    call.r3 = handle;
    InterfaceLib_ReleaseResource(globals_, &call);
    InterfaceLib_ResError(globals_, &call);
    return static_cast<int16_t>(call.r3);
  };
  memory_.gestalt = [this](uint32_t selector, uint32_t& response) {
    auto output = globals_->allocator.AllocateAuto("68k Gestalt response", sizeof(Common::UInt32));
    output.ToPointer<Common::UInt32>()->Set(0);
    PPCVM::MachineState call{};
    call.r3 = selector;
    call.r4 = globals_->allocator.ToIntPtr(output.ToPointer<void>());
    InterfaceLib_Gestalt(globals_, &call);
    response = output.ToPointer<Common::UInt32>()->Get();
    return static_cast<int16_t>(call.r3);
  };
  memory_.handle_size = [this](uint32_t data) {
    if (data >= sizeof(Common::UInt32)) {
      const uint32_t handle = data - sizeof(Common::UInt32);
      const auto master = globals_->allocator.GetDetails(handle);
      Common::UInt32 stored;
      if (master && globals_->allocator.GetAllocationOffset(handle) == 0 &&
          master->Size() == sizeof(Common::UInt32) &&
          globals_->allocator.ReadGuestMemory(handle, &stored, sizeof(stored)) &&
          stored.Get() == data)
        return 0;
    }
    const uint32_t resolved = resolve_address(data, 1);
    if (resolved == 0) return -111;
    const auto details = globals_->allocator.GetDetails(resolved);
    if (!details) return -111;
    const size_t offset = globals_->allocator.GetAllocationOffset(resolved);
    if (offset > details->Size() || details->Size() - offset > INT32_MAX)
      return -111;
    return static_cast<int>(details->Size() - offset);
  };
  memory_.recover_handle = [this](uint32_t data) -> uint32_t {
    const uint32_t resolved = resolve_address(data, 1);
    if (resolved < sizeof(Common::UInt32) ||
        !globals_->allocator.GetDetails(resolved) ||
        globals_->allocator.GetAllocationOffset(resolved) != sizeof(Common::UInt32))
      return 0;
    const uint32_t handle = resolved - sizeof(Common::UInt32);
    Common::UInt32 master;
    return globals_->allocator.ReadGuestMemory(handle, &master, sizeof(master)) &&
                   master.Get() == resolved
        ? handle : 0;
  };
  memory_.toolbox_trap =
      [this](uint16_t opcode, uint32_t& stack, uint32_t& d0, uint32_t a0,
             std::string& error) {
        uint32_t argument_size = 0;
        uint32_t result_offset = 0;
        PPCVM::MachineState state = ppc_state_ ? *ppc_state_ : PPCVM::MachineState{};
        switch (opcode) {
          case 0xa029: case 0xa02a: case 0xa049: case 0xa04a:
          case 0xa067: case 0xa068: case 0xa069: case 0xa06a: {
            const uint32_t handle = a0 ? resolve_address(a0, sizeof(Common::UInt32)) : 0;
            state.r3 = handle;
            InterfaceLib_HGetState(globals_, &state);
            if (!a0 || !handle || state.r3 == uint32_t(-109) || state.r3 == uint32_t(-111)) {
              d0 = !a0 ? uint32_t(-109) : uint32_t(-111);
              return true;
            }
            if (opcode == 0xa069) {
              d0 = state.r3;
              return true;
            }
            state.r3 = handle;
            state.r4 = d0;
            switch (opcode) {
              case 0xa029: InterfaceLib_HLock(globals_, &state); break;
              case 0xa02a: InterfaceLib_HUnlock(globals_, &state); break;
              case 0xa049: InterfaceLib_HPurge(globals_, &state); break;
              case 0xa04a: InterfaceLib_HNoPurge(globals_, &state); break;
              case 0xa067: InterfaceLib_HSetRBit(globals_, &state); break;
              case 0xa068: InterfaceLib_HClrRBit(globals_, &state); break;
              case 0xa06a: InterfaceLib_HSetState(globals_, &state); break;
            }
            d0 = 0;
            return true;
          }
          case 0xa800: {
            if (d0 == 0x00200008) {
              argument_size = 8;
              result_offset = 8;
              if (stack > UINT32_MAX - 10 ||
                  globals_->allocator.GetContiguousAccessibleSize(stack, 10, true) < 10) {
                error = "68k callback SndPlayDoubleBuffer has an invalid stack";
                return true;
              }
              uint32_t header, channel;
              if (!read_u32(*globals_, stack, header) ||
                  !read_u32(*globals_, stack + 4, channel)) {
                error = "68k callback SndPlayDoubleBuffer has invalid arguments";
                return true;
              }
              state.r3 = channel;
              state.r4 = header;
              classix_snd_play_double_buffer(globals_, &state);
            } else if (d0 == 0x00100008 || d0 == 0x05100008) {
              argument_size = 10;
              result_offset = 10;
              if (stack > UINT32_MAX - 12 ||
                  globals_->allocator.GetContiguousAccessibleSize(stack, 12, true) < 12) {
                error = "68k callback SndChannelStatus has an invalid stack";
                return true;
              }
              uint32_t status, channel;
              uint16_t length;
              if (!read_u32(*globals_, stack, status) ||
                  !read_u16(*globals_, stack + 4, length) ||
                  !read_u32(*globals_, stack + 6, channel)) {
                error = "68k callback SndChannelStatus has invalid arguments";
                return true;
              }
              state.r3 = channel;
              state.r4 = length;
              state.r5 = status;
              classix_snd_channel_status(globals_, &state);
            } else {
              return false;
            }
            break;
          }
          case 0xa807: {
            argument_size = 14;
            result_offset = 14;
            if (stack > UINT32_MAX - 16 ||
                globals_->allocator.GetContiguousAccessibleSize(stack, 16, true) < 16) {
              error = "68k callback SndNewChannel has an invalid stack";
              return true;
            }
            uint32_t callback, attributes, output;
            uint16_t synth;
            if (!read_u32(*globals_, stack, callback) ||
                !read_u32(*globals_, stack + 4, attributes) ||
                !read_u16(*globals_, stack + 8, synth) ||
                !read_u32(*globals_, stack + 10, output)) {
              error = "68k callback SndNewChannel has invalid arguments";
              return true;
            }
            const uint64_t stack_end = uint64_t(stack) + 16;
            if ((output & 1) || output < 0x1000 ||
                globals_->allocator.GetContiguousAccessibleSize(output, 4, true) < 4 ||
                (output < stack_end && uint64_t(output) + 4 > stack)) {
              state.r3 = static_cast<uint32_t>(-50);
            } else {
              state.r3 = output;
              state.r4 = synth;
              state.r5 = attributes;
              state.r6 = callback;
              classix_snd_new_channel(globals_, &state);
            }
            break;
          }
          case 0xa801: {
            argument_size = 6;
            result_offset = 6;
            if (stack > UINT32_MAX - 8 ||
                globals_->allocator.GetContiguousAccessibleSize(stack, 8, true) < 8) {
              error = "68k callback SndDisposeChannel has an invalid stack";
              return true;
            }
            uint32_t channel;
            if (!read_u32(*globals_, stack + 2, channel)) {
              error = "68k callback SndDisposeChannel has invalid arguments";
              return true;
            }
            state.r3 = channel;
            state.r4 = memory_.read(stack);
            classix_snd_dispose_channel(globals_, &state);
            break;
          }
          case 0xa803:
          case 0xa804: {
            const bool immediate = opcode == 0xa804;
            argument_size = immediate ? 8 : 10;
            result_offset = argument_size;
            const uint32_t total_size = argument_size + 2;
            if (stack > UINT32_MAX - total_size ||
                globals_->allocator.GetContiguousAccessibleSize(stack, total_size, true) <
                    total_size) {
              error = immediate
                  ? "68k callback SndDoImmediate has an invalid stack"
                  : "68k callback SndDoCommand has an invalid stack";
              return true;
            }
            uint32_t command, channel;
            if (!read_u32(*globals_, stack + (immediate ? 0 : 2), command) ||
                !read_u32(*globals_, stack + (immediate ? 4 : 6), channel)) {
              error = immediate
                  ? "68k callback SndDoImmediate has invalid arguments"
                  : "68k callback SndDoCommand has invalid arguments";
              return true;
            }
            state.r3 = channel;
            state.r4 = command;
            classix_snd_do_command(globals_, &state);
            break;
          }
          default:
            return false;
        }
        const uint16_t sound_error = static_cast<uint16_t>(state.r3);
        const uint8_t result[2] = {
            static_cast<uint8_t>(sound_error >> 8),
            static_cast<uint8_t>(sound_error)};
        if (!write_bytes(*globals_, stack + result_offset, result, sizeof(result))) {
          error = "68k callback Sound Manager result stack is not writable";
          return true;
        }
        stack += argument_size;
        return true;
      };
  memory_.dispose_handle = [this](uint32_t handle) {
    if (!handle) return -109;
    bool allocated = false;
    {
      std::lock_guard lock(g_mixed_mode_mutex);
      auto owner = g_mixed_mode_allocated_handles.find(globals_);
      if (owner != g_mixed_mode_allocated_handles.end()) {
        auto found = owner->second.find(handle);
        if (found != owner->second.end()) {
          const auto details = found->second.lock();
          allocated = details && details == globals_->allocator.GetDetails(handle);
          owner->second.erase(found);
        }
      }
      if (!allocated) {
        auto handles = g_mixed_mode_detached_handles.find(globals_);
        if (handles == g_mixed_mode_detached_handles.end() ||
            handles->second.erase(handle) == 0)
          return -111;
      } else {
        auto handles = g_mixed_mode_detached_handles.find(globals_);
        if (handles != g_mixed_mode_detached_handles.end()) handles->second.erase(handle);
      }
    }
    if (allocated) {
      PPCVM::MachineState dispose{};
      dispose.r3 = handle;
      InterfaceLib_DisposeHandle(globals_, &dispose);
      return 0;
    }
    globals_->allocator.Deallocate(globals_->allocator.ToPointer<void>(handle));
    return 0;
  };
  memory_.vbl_task_installed = [this](uint32_t task, uint32_t a4, uint32_t a5) {
    std::lock_guard lock(g_mixed_mode_mutex);
    g_vbl_contexts[globals_][task] = {a4, a5};
  };
  memory_.vbl_task_removed = [this](uint32_t task) {
    std::lock_guard lock(g_mixed_mode_mutex);
    auto found = g_vbl_contexts.find(globals_);
    if (found != g_vbl_contexts.end()) found->second.erase(task);
  };
  memory_.vbl_task_context = [this](uint32_t task, uint32_t& a4, uint32_t& a5) {
    std::lock_guard lock(g_mixed_mode_mutex);
    auto found = g_vbl_contexts.find(globals_);
    if (found == g_vbl_contexts.end()) return;
    auto context = found->second.find(task);
    if (context == found->second.end()) return;
    a4 = context->second.a4;
    a5 = context->second.a5;
  };
  memory_.mixed_mode_ppc_target_valid = [this](uint32_t routine_address) {
    return resolve_address(routine_address, 4) != 0;
  };
  memory_.call_mixed_mode_ppc =
      [this](uint32_t proc_info, uint32_t routine_flags, uint32_t routine_address,
             std::span<const uint32_t> arguments, uint32_t& result,
             std::string& error) {
        if (!ppc_state_) {
          error = "PPC callback has no execution context";
          return false;
        }
        if (proc_info != 0x000000c1 || arguments.size() != 1) {
          error = "unsupported PPC callback procInfo or argument count";
          return false;
        }
        if (routine_flags & 1) {
          error = "relative PPC callback routine descriptors are unsupported";
          return false;
        }
        const uint32_t target = resolve_address(routine_address, 4);
        if (target == 0) {
          char message[128];
          std::snprintf(message, sizeof(message),
                        "PPC callback target 0x%08x is not mapped",
                        routine_address);
          error = message;
          return false;
        }

        auto* descriptor =
            globals_->allocator.AllocateVariableSize<InterfaceLib::RoutineDescriptor,
                                                      InterfaceLib::RoutineRecord>(
                "Mixed Mode PPC callback descriptor", 1);
        auto dispose_descriptor = [this](InterfaceLib::RoutineDescriptor* value) {
          globals_->allocator.Deallocate(value);
        };
        std::unique_ptr<InterfaceLib::RoutineDescriptor,
                        decltype(dispose_descriptor)>
            descriptor_guard(descriptor, dispose_descriptor);
        descriptor->goMixedModeTrap = InterfaceLib::RoutineDescriptor::kMixedModeMagic;
        descriptor->version = 7;
        descriptor->routineDescriptorFlags = 0;
        descriptor->reserved1 = 0;
        descriptor->reserved2 = 0;
        descriptor->selectorInfo = 0;
        descriptor->routineCount = 0;
        descriptor->routineRecords[0].procInfo = proc_info;
        descriptor->routineRecords[0].reserved1 = 0;
        descriptor->routineRecords[0].ISA =
            InterfaceLib::RoutineRecord::kPowerPCISA;
        descriptor->routineRecords[0].routineFlags = routine_flags;
        descriptor->routineRecords[0].procDescriptor = target;
        descriptor->routineRecords[0].reserved2 = 0;
        descriptor->routineRecords[0].selector = 0;

        PPCVM::MachineState callback_state = *ppc_state_;
        callback_state.r3 = globals_->allocator.ToIntPtr(descriptor);
        callback_state.r4 = 0;
        callback_state.r5 = arguments[0];
        callback_state.r6 = 0;
        callback_state.r7 = 0;
        callback_state.r8 = 0;
        callback_state.r9 = 0;
        callback_state.r10 = 0;
        if (trace_sound())
          std::fprintf(stderr,
                       "Classix Sound: MixedMode PPC callback target=0x%08x "
                       "resolved=0x%08x procInfo=0x%08x arg=0x%08x\n",
                       routine_address, target, proc_info, arguments[0]);
        InterfaceLib_CallUniversalProc(globals_, &callback_state);
        result = callback_state.r3;
        return true;
      };
}

void Classix68kMemoryBridge::add_alias(uint32_t base, uint32_t size) {
  aliases_.emplace_back(base, size);
}

extern "C" void InterfaceLib_SetSoundVol(InterfaceLib::Globals* globals,
                                        PPCVM::MachineState* state) {
  Classix68kMemoryBridge bridge(globals, state);
  const uint8_t level = state->r3 & 7;
  auto& memory = bridge.memory();
  memory.write(kSdVolumeAddress, (memory.read(kSdVolumeAddress) & ~7u) | level);
  classic_sound::set_system_volume(level);
  if (trace_sound()) std::fprintf(stderr, "Classix Sound: SetSoundVol level=%u\n", level);
}

extern "C" void InterfaceLib_GetSoundVol(InterfaceLib::Globals* globals,
                                        PPCVM::MachineState* state) {
  Classix68kMemoryBridge bridge(globals, state);
  const uint8_t level[] = {0, static_cast<uint8_t>(bridge.memory().read(kSdVolumeAddress) & 7)};
  if (!globals->allocator.WriteGuestMemory(state->r3, level, sizeof(level)))
    throw std::invalid_argument("GetSoundVol requires a writable short pointer");
}

uint32_t Classix68kMemoryBridge::resolve_address(uint32_t address,
                                                 uint32_t size) const {
  auto allocation_contains = [this](uint32_t candidate, uint32_t length) {
    if (candidate == 0) return false;
    const auto details = globals_->allocator.GetDetails(candidate);
    if (!details) return false;
    const uint32_t offset = globals_->allocator.GetAllocationOffset(candidate);
    return offset <= details->Size() && length <= details->Size() - offset;
  };
  auto report_ambiguous_alias = [this, address, size](uint32_t first, uint32_t second) {
    if (!trace_sound()) return;
    const auto first_details = globals_->allocator.GetDetails(first);
    const auto second_details = globals_->allocator.GetDetails(second);
    std::fprintf(stderr,
                 "Classix Sound: MixedMode ambiguous 24-bit alias address=0x%08x "
                 "size=%u candidates=0x%08x (%s), 0x%08x (%s)\n",
                 address, size, first,
                 first_details ? first_details->GetAllocationName().c_str() : "mapped guest page",
                 second,
                 second_details ? second_details->GetAllocationName().c_str() : "mapped guest page");
  };
  // Full guest pointers retain their identity even when a callback stack or
  // high allocation has a truncated 24-bit alias covering the same address.
  if (allocation_contains(address, size)) return address;
  if (address < 0x01000000) {
    for (const auto& [base, allocation_size] : aliases_) {
      const uint32_t alias = base & 0x00ffffff;
      if (base > 0x00ffffff && address >= alias &&
          static_cast<uint64_t>(address - alias) + size <= allocation_size &&
          allocation_contains(base + (address - alias), size))
        return base + (address - alias);
    }
    {
      std::lock_guard lock(g_mixed_mode_mutex);
      const auto pointers = g_mixed_mode_pointers.find(globals_);
      if (pointers != g_mixed_mode_pointers.end()) {
        const uint32_t resolved = pointers->second.resolve_alias(address, size);
        if (resolved) return resolved;
      }
    }
  }
  uint32_t match = 0;
  if (address < 0x01000000) {
    for (uint32_t high = 1; high < 0x100; ++high) {
      const uint32_t candidate = address | (high << 24);
      if (!allocation_contains(candidate, size)) {
        // No later candidate before the next allocation can contain this range.
        const uint32_t next = globals_->allocator.GetUpperAllocation(candidate);
        high = std::max(high, (next >> 24) - 1);
        continue;
      }
      if (match) {
        report_ambiguous_alias(match, candidate);
        return 0;
      }
      match = candidate;
    }
    if (match) return match;
  }
  if (globals_->allocator.IsGuestMemoryAccessible(address, size)) return address;
  if (address >= 0x01000000) return 0;
  for (uint32_t high = 1; high < 0x100; ++high) {
    const uint32_t candidate = address | (high << 24);
    if (!globals_->allocator.IsGuestMemoryAccessible(candidate, size)) continue;
    if (match) {
      report_ambiguous_alias(match, candidate);
      return 0;
    }
    match = candidate;
  }
  return match;
}

bool Classix68kMemoryBridge::has_vbl_tasks() const {
  auto read32 = [this](uint32_t address) {
    uint32_t value = 0;
    for (uint32_t i = 0; i < 4; ++i)
      value = (value << 8) | memory_.read(address + i);
    return value;
  };
  uint32_t task = read32(0x162);
  for (uint32_t count = 0; task && count < 4096; ++count) {
    if (task != kVBLSystemTask) return true;
    if (!memory_.valid(task, 4)) return true;
    task = read32(task);
  }
  return task != 0;
}

void Classix68kMemoryBridge::begin_soundbase_capture(uint32_t address) {
  soundbase_capture_base_ = resolve_address(address, kSoundBufferAllocationSize);
  if (!soundbase_capture_base_)
    throw std::runtime_error("Classix 68k SoundBase buffer is invalid");
  soundbase_first_write_.reset();
}

bool classix_mixed_mode_vbl_active(InterfaceLib::Globals* globals) {
  Classix68kMemoryBridge bridge(globals);
  return bridge.has_vbl_tasks();
}

extern "C" void classix_before_native_call(void* globals, PPCVM::MachineState* state) {
  classix_service_window_vbl(static_cast<InterfaceLib::Globals*>(globals), state);
}

void classix_service_window_vbl(InterfaceLib::Globals* globals,
                                PPCVM::MachineState* ppc_state) {
  {
    std::lock_guard lock(g_mixed_mode_mutex);
    auto next = g_next_vbl.find(globals);
    if (next == g_next_vbl.end() || std::chrono::steady_clock::now() < next->second)
      return;
  }
  classix_service_mixed_mode_vbl(globals, ppc_state);
}

void classix_service_mixed_mode_vbl(InterfaceLib::Globals* globals,
                                    PPCVM::MachineState* ppc_state) {
  static thread_local bool servicing = false;
  if (servicing || classic68k_execution_active()) return;
  servicing = true;
  struct ServiceGuard {
    bool& servicing;
    ~ServiceGuard() { servicing = false; }
  } service_guard{servicing};

  Classix68kMemoryBridge bridge(globals, ppc_state);
  if (!bridge.has_vbl_tasks()) {
    bool was_active;
    {
      std::lock_guard lock(g_mixed_mode_mutex);
      was_active = g_next_vbl.erase(globals) != 0;
    }
    if (was_active) classic_sound::clear_soundbase();
    return;
  }

  using Clock = std::chrono::steady_clock;
  constexpr auto period = std::chrono::nanoseconds(16666667);
  const auto now = Clock::now();
  unsigned ticks = 0;
  {
    std::lock_guard lock(g_mixed_mode_mutex);
    auto [found, inserted] = g_next_vbl.emplace(globals, now + period);
    if (inserted) return;
    while (now >= found->second && ticks < 60) {
      ++ticks;
      found->second += period;
    }
    if (ticks == 60 && now >= found->second) found->second = now + period;
  }
  if (ticks >= 4 && trace_sound())
    std::fprintf(stderr, "Classix Sound: MixedMode VBL late, servicing %u ticks\n", ticks);

  for (unsigned tick = 0; tick < ticks; ++tick) {
    Classic68kMemory& memory = bridge.memory();
    uint32_t sound_buffer = 0;
    for (uint32_t byte = 0; byte < 4; ++byte)
      sound_buffer = (sound_buffer << 8) | memory.read(kSoundBaseAddress + byte);
    bridge.begin_soundbase_capture(sound_buffer);
    std::string error;
    if (!run_classic68k_vbl_tick(memory, error))
      throw std::runtime_error("Classix 68k VBL scheduler failed: " + error);
    const auto first_write = bridge.soundbase_first_write();
    if (!first_write) continue;

    // MDRV starts partway into the buffer and wraps before finishing the frame.
    const uint32_t block = *first_write / kSoundBufferSize;
    const uint32_t start = *first_write % kSoundBufferSize;
    const uint32_t buffer_address = sound_buffer + block * kSoundBufferSize;
    std::array<uint8_t, kSoundBufferSize> bytes{};
    for (uint32_t byte = 0; byte < kSoundBufferSize; byte += 2)
      bytes[byte] = memory.read(buffer_address + byte);
    std::vector<float> samples;
    if (!classic_sound::decode_soundbase(bytes.data(), bytes.size(), start, samples))
      throw std::runtime_error("Classix 68k SoundBase buffer has an invalid format");
    const uint32_t trace_block = g_soundbase_trace_blocks.fetch_add(1);
    if (trace_sound() &&
        (!g_soundbase_reported.exchange(true) || trace_block < 8 || trace_block % 60 == 0)) {
      float peak = 0;
      for (float sample : samples) peak = std::max(peak, std::abs(sample));
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k SoundBase block=%u samples=%u "
                   "rate=%.0f peak=%.4f buffer=%u start=0x%03x\n",
                   trace_block + 1, kSoundBufferSamples, kSoundBaseSampleRate,
                   peak, block, start);
    }
    if (!classic_sound::enqueue_soundbase(samples, kSoundBaseSampleRate))
      throw std::runtime_error("Classix 68k SoundBase could not start Core Audio output");
  }
}

void classix_release_mixed_mode_state(InterfaceLib::Globals* globals) {
  {
    std::lock_guard lock(g_double_mutex);
    auto owner = g_double_plays.find(globals);
    if (owner != g_double_plays.end()) {
      for (auto& [channel, play] : owner->second) play->playback->stop();
      g_double_plays.erase(owner);
    }
  }
  {
    std::lock_guard lock(g_channels_mutex);
    const auto owner = g_file_plays.find(globals);
    if (owner != g_file_plays.end()) {
      for (auto& [channel, play] : owner->second) play.playback->stop();
      g_file_plays.erase(owner);
    }
  }
  uint32_t low_memory_base = 0;
  uint32_t via_base = 0;
  uint32_t sound_buffer_base = 0;
  std::unordered_set<uint32_t> detached_handles;
  std::unordered_map<uint32_t, std::weak_ptr<const Common::AllocationDetails>> allocated_handles;
  {
    std::lock_guard lock(g_mixed_mode_mutex);
    auto found = g_mixed_mode_low_memory.find(globals);
    if (found != g_mixed_mode_low_memory.end()) {
      low_memory_base = found->second;
      g_mixed_mode_low_memory.erase(found);
    }
    auto via = g_mixed_mode_via.find(globals);
    if (via != g_mixed_mode_via.end()) {
      via_base = via->second;
      g_mixed_mode_via.erase(via);
    }
    auto sound_buffer = g_mixed_mode_sound_buffer.find(globals);
    if (sound_buffer != g_mixed_mode_sound_buffer.end()) {
      sound_buffer_base = sound_buffer->second;
      g_mixed_mode_sound_buffer.erase(sound_buffer);
    }
    g_vbl_contexts.erase(globals);
    g_next_vbl.erase(globals);
    auto pointers = g_mixed_mode_pointers.find(globals);
    if (pointers != g_mixed_mode_pointers.end()) {
      pointers->second.release();
      g_mixed_mode_pointers.erase(pointers);
    }
    auto detached = g_mixed_mode_detached_handles.find(globals);
    if (detached != g_mixed_mode_detached_handles.end()) {
      detached_handles = std::move(detached->second);
      g_mixed_mode_detached_handles.erase(detached);
    }
    auto allocated = g_mixed_mode_allocated_handles.find(globals);
    if (allocated != g_mixed_mode_allocated_handles.end()) {
      allocated_handles = std::move(allocated->second);
      g_mixed_mode_allocated_handles.erase(allocated);
    }
  }
  for (const auto& [handle, weak] : allocated_handles) {
    const auto details = weak.lock();
    if (details && globals->allocator.GetDetails(handle) == details) {
      detached_handles.erase(handle);
      PPCVM::MachineState dispose{};
      dispose.r3 = handle;
      InterfaceLib_DisposeHandle(globals, &dispose);
    }
  }
  for (const auto handle : detached_handles)
    globals->allocator.Deallocate(globals->allocator.ToPointer<void>(handle));
  if (low_memory_base)
    globals->allocator.Deallocate(globals->allocator.ToPointer<void>(low_memory_base));
  if (via_base)
    globals->allocator.Deallocate(globals->allocator.ToPointer<void>(via_base));
  if (sound_buffer_base) {
    classic_sound::clear_soundbase();
    globals->allocator.Deallocate(globals->allocator.ToPointer<void>(sound_buffer_base));
  }
}

void classix_snd_new_channel(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  trace_sound_call("SndNewChannel");
  const uint32_t output_address = state->r3;
  uint8_t output_slot[4];
  if (output_address == 0 ||
      !read_bytes(*globals, output_address, output_slot, sizeof(output_slot))) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    if (trace_sound())
      std::fprintf(stderr,
                   "Classix Sound: SndNewChannel invalid out=0x%08x result=%d\n", output_address,
                   kParamErr);
    return;
  }
  try {
    const uint32_t supplied = (uint32_t(output_slot[0]) << 24) |
                              (uint32_t(output_slot[1]) << 16) |
                              (uint32_t(output_slot[2]) << 8) | output_slot[3];
    uint16_t queue_length = kSndChannelQueueLength;
    if (supplied) {
      uint32_t queue_length_address;
      const uint64_t globals_start = globals->allocator.ToIntPtr(globals);
      const uint64_t globals_end = globals_start + sizeof(*globals);
      if (!add_offset(supplied, offsetof(GuestSndChannel, queue_length), queue_length_address) ||
          !read_u16(*globals, queue_length_address, queue_length) ||
          queue_length == 0 || queue_length > 0x7fff ||
          (uint64_t{supplied} < globals_end &&
           uint64_t{supplied} + offsetof(GuestSndChannel, queue) +
               size_t(queue_length) * sizeof(GuestSndCommand) > globals_start) ||
          globals->allocator.GetContiguousAccessibleSize(
              supplied, offsetof(GuestSndChannel, queue) + size_t(queue_length) *
                  sizeof(GuestSndCommand)) <
              offsetof(GuestSndChannel, queue) + size_t(queue_length) * sizeof(GuestSndCommand)) {
        state->r3 = static_cast<uint32_t>(-205);
        return;
      }
    }
    auto* storage = supplied
        ? globals->allocator.ToPointer<uint8_t>(supplied)
        : globals->allocator.Allocate("Classic Sound Manager channel", sizeof(GuestSndChannel));
    auto free_storage = [globals](uint8_t* value) { globals->allocator.Deallocate(value); };
    std::unique_ptr<uint8_t, decltype(free_storage)> storage_guard(
        supplied ? nullptr : storage, free_storage);
    if (!supplied) std::memset(storage, 0, sizeof(GuestSndChannel));
    auto* channel = reinterpret_cast<GuestSndChannel*>(storage);
    const uint32_t address = globals->allocator.ToIntPtr(storage);
    {
      std::lock_guard lock(g_channels_mutex);
      if (!g_channels.emplace(address, Channel{1.0f, 1.0f, state->r5, !supplied}).second) {
        state->r3 = static_cast<uint32_t>(-205);
        return;
      }
      channel->callback = state->r6;
      channel->flags = kSndChannelEnabled;
      channel->queue_length = queue_length;
      channel->queue_head = 0;
      channel->queue_tail = 0;
    }
    storage_guard.release();
    globals->allocator.ToPointer<Common::UInt32>(output_address)->Set(address);
    state->r3 = kNoErr;
    if (trace_sound())
      std::fprintf(stderr,
                   "Classix Sound: SndNewChannel synth=%d init=0x%08x callback=0x%08x "
                   "channel=0x%08x result=%d\n",
                   static_cast<int16_t>(state->r4), state->r5, state->r6, address, kNoErr);
  } catch (const std::bad_alloc&) {
    state->r3 = static_cast<uint32_t>(kMemFullErr);
    if (trace_sound()) std::fprintf(stderr, "Classix Sound: SndNewChannel result=%d\n", kMemFullErr);
  }
}

void classix_snd_play(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  trace_sound_call("SndPlay");
  const uint32_t handle = state->r4;
  uint32_t resource;
  Channel channel;
  if (handle == 0 || !channel_gain(state->r3, channel) ||
      !read_u32(*globals, handle, resource) || resource == 0) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    return;
  }

  uint16_t format;
  uint32_t command_count_address;
  if (!read_u16(*globals, resource, format)) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    return;
  }
  if (format == kFirstSoundFormat) {
    uint16_t modifier_count;
    uint32_t modifier_count_address, modifier_bytes;
    if (!add_offset(resource, 2, modifier_count_address) ||
        !read_u16(*globals, modifier_count_address, modifier_count) || modifier_count > 64) {
      state->r3 = static_cast<uint32_t>(kParamErr);
      return;
    }
    modifier_bytes = uint32_t(modifier_count) * 6;
    if (!add_offset(resource, 4 + modifier_bytes, command_count_address)) {
      state->r3 = static_cast<uint32_t>(kParamErr);
      return;
    }
  } else if (format == kSecondSoundFormat) {
    if (!add_offset(resource, 4, command_count_address)) {
      state->r3 = static_cast<uint32_t>(kParamErr);
      return;
    }
  } else {
    state->r3 = static_cast<uint32_t>(kUnimpErr);
    return;
  }

  uint16_t count;
  uint32_t command_address;
  if (!read_u16(*globals, command_count_address, count) || count == 0 || count > 64 ||
      !add_offset(command_count_address, 2, command_address)) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    return;
  }

  int32_t result = kUnimpErr;
  for (uint16_t i = 0; i < count; ++i) {
    uint32_t offset = uint32_t(i) * 8;
    uint32_t current;
    if (!add_offset(command_address, offset, current)) {
      result = kParamErr;
      break;
    }
    uint16_t command;
    if (!read_u16(*globals, current, command)) {
      result = kParamErr;
      break;
    }
    if (command == kBufferCmd || command == kFreqDurationCmd) {
      result = execute_command(*globals, state->r3, current);
      if (result != kNoErr) break;
    }
  }
  if (trace_sound())
    std::fprintf(stderr, "Classix Sound: SndPlay format=%u commands=%u result=%d\n", format,
                 count, result);
  state->r3 = static_cast<uint32_t>(result);
}

void classix_snd_do_command(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  trace_sound_call("SndDoCommand");
  const uint32_t channel = state->r3, command = state->r4;
  state->r3 = static_cast<uint32_t>(execute_command(*globals, channel, command));
  uint16_t code = 0;
  uint32_t parameter = 0, parameter_address;
  if (trace_sound() && read_u16(*globals, command, code) &&
      add_offset(command, 4, parameter_address) && read_u32(*globals, parameter_address, parameter))
    std::fprintf(stderr, "Classix Sound: command channel=0x%08x cmd=%u param2=0x%08x result=%d\n",
                 channel, code, parameter, static_cast<int32_t>(state->r3));
}

namespace {
bool double_guest_range(InterfaceLib::Globals& globals, uint32_t address, size_t size,
                        bool writable) {
  const uint64_t globals_start = globals.allocator.ToIntPtr(&globals);
  const uint64_t globals_end = globals_start + sizeof(globals);
  return address && uint64_t(address) + size <= uint64_t(UINT32_MAX) + 1 &&
      !(uint64_t(address) < globals_end && uint64_t(address) + size > globals_start) &&
      globals.allocator.GetContiguousAccessibleSize(address, size, writable) >= size;
}

bool submit_double_buffer(InterfaceLib::Globals* globals, DoublePlay& play, unsigned index) {
  const uint32_t address = play.buffers[index];
  uint32_t frames, flags, flag_address, data_address;
  if (!double_guest_range(*globals, address, 16, true) ||
      !add_offset(address, 4, flag_address) || !add_offset(address, 16, data_address) ||
      !read_u32(*globals, address, frames) || !read_u32(*globals, flag_address, flags) ||
      !(flags & 1) || !frames || frames > kMaxSoundBytes / (play.channels * (play.bits / 8)))
    return false;
  const size_t size = size_t(frames) * play.channels * (play.bits / 8);
  if (!double_guest_range(*globals, data_address, size, false)) return false;
  std::vector<uint8_t> bytes(size);
  if (!read_bytes(*globals, data_address, bytes.data(), size)) return false;
  std::vector<float> samples;
  return classic_sound::decode_pcm(bytes.data(), bytes.size(), play.channels, play.bits, samples) &&
      play.playback->submit(index, std::move(samples), play.channels, (flags & 4) != 0);
}
}

bool classix_double_buffer_active(InterfaceLib::Globals* globals) {
  std::lock_guard lock(g_double_mutex);
  const auto owner = g_double_plays.find(globals);
  return owner != g_double_plays.end() && !owner->second.empty();
}

void classix_service_double_buffer(InterfaceLib::Globals* globals, PPCVM::MachineState*) {
  static thread_local bool servicing = false;
  if (servicing || classic68k_execution_active() || globals->allocator.GuestNativeDepth() > 1)
    return;
  std::lock_guard lock(g_double_mutex);
  auto owner = g_double_plays.find(globals);
  if (owner == g_double_plays.end()) return;
  servicing = true;
  struct Guard { bool& value; ~Guard() { value = false; } } guard{servicing};
  std::vector<std::shared_ptr<DoublePlay>> plays;
  for (const auto& [channel, play] : owner->second)
    if (play->thread == std::this_thread::get_id()) plays.push_back(play);
  for (const auto& play : plays) {
    static thread_local auto last_report = std::chrono::steady_clock::now();
    static const bool timing = [] {
      const char* value = std::getenv("COCAINE_CLASSIC_SOUND_TIMING");
      return value && *value && std::strcmp(value, "0") != 0;
    }();
    if (timing && std::chrono::steady_clock::now() - last_report >= std::chrono::seconds(1)) {
      classic_sound::report_double_buffer_timing(play->playback);
      last_report = std::chrono::steady_clock::now();
    }
    unsigned index;
    bool last;
    while (double_play(globals, play->channel) == play &&
           play->playback->take_completed(index, last)) {
      uint32_t flags, flag_address;
      if (!double_guest_range(*globals, play->buffers[index], 16, true) ||
          !add_offset(play->buffers[index], 4, flag_address) ||
          !read_u32(*globals, flag_address, flags)) {
        forget_double_play(globals, play->channel);
        break;
      }
      const uint8_t bytes[] = {static_cast<uint8_t>((flags & ~1u) >> 24),
                               static_cast<uint8_t>((flags & ~1u) >> 16),
                               static_cast<uint8_t>((flags & ~1u) >> 8),
                               static_cast<uint8_t>(flags & ~1u)};
      if (!globals->allocator.WriteGuestMemory(flag_address, bytes, sizeof(bytes))) {
        forget_double_play(globals, play->channel);
        break;
      }
      try {
        auto stack = globals->allocator.AllocateAuto("Sound doubleback stack", 65536);
        PPCVM::MachineState callback = play->context;
        callback.r1 = (globals->allocator.ToIntPtr(stack.ToPointer<void>()) + 65536 - 64) & ~15u;
        callback.r3 = play->callback;
        callback.r4 = 0x3c0;
        callback.r5 = play->channel;
        callback.r6 = play->buffers[index];
        InterfaceLib_CallUniversalProc(globals, &callback);
      } catch (const std::exception& error) {
        std::fprintf(stderr, "Classix Sound: doubleback callback failed: %s\n", error.what());
        forget_double_play(globals, play->channel);
        break;
      }
      if (double_play(globals, play->channel) != play) break;
      if (last) {
        forget_double_play(globals, play->channel);
        break;
      }
      if (play->playback->busy() && !submit_double_buffer(globals, *play, index)) {
        forget_double_play(globals, play->channel);
        break;
      }
    }
  }
}

void classix_poll_sound_callbacks(void* globals, void* state) {
  classix_service_double_buffer(static_cast<InterfaceLib::Globals*>(globals),
                              static_cast<PPCVM::MachineState*>(state));
}

void classix_snd_play_double_buffer(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  trace_sound_call("SndPlayDoubleBuffer");
  struct Trace {
    PPCVM::MachineState* state;
    uint32_t channel, header;
    ~Trace() {
      if (trace_sound())
        std::fprintf(stderr, "Classix Sound: SndPlayDoubleBuffer channel=0x%08x header=0x%08x result=%d\n",
                     channel, header, static_cast<int32_t>(state->r3));
    }
  } trace{state, state->r3, state->r4};
  std::lock_guard lock(g_double_mutex);
  Channel channel;
  const uint32_t address = state->r3, header = state->r4;
  if (!address || !channel_gain(address, channel)) {
    state->r3 = static_cast<uint32_t>(-205);
    return;
  }
  if (double_play(globals, address) || (file_play(globals, address) &&
                                         file_play(globals, address)->busy())) {
    state->r3 = static_cast<uint32_t>(-209);
    return;
  }
  uint8_t bytes[24];
  if (!double_guest_range(*globals, header, sizeof(bytes), false) ||
      !read_bytes(*globals, header, bytes, sizeof(bytes))) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    return;
  }
  auto u16 = [&bytes](unsigned at) { return uint16_t(bytes[at] << 8 | bytes[at + 1]); };
  auto u32 = [&bytes](unsigned at) {
    return uint32_t(bytes[at]) << 24 | uint32_t(bytes[at + 1]) << 16 |
           uint32_t(bytes[at + 2]) << 8 | bytes[at + 3];
  };
  const uint32_t channels = u16(0), bits = u16(2), rate = u32(8), callback = u32(20);
  if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16) ||
      u16(4) != 0 || !callback || !globals->allocator.GetDetails(callback)) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    return;
  }
  try {
    auto play = std::make_shared<DoublePlay>();
    play->playback = std::make_shared<classic_sound::DoubleBufferPlayback>(
        rate / 65536.0, channel.left, channel.right);
    play->channel = address;
    play->buffers[0] = u32(12);
    play->buffers[1] = u32(16);
    play->callback = callback;
    play->context = *state;
    play->thread = std::this_thread::get_id();
    play->channels = channels;
    play->bits = bits;
    if (play->buffers[0] == play->buffers[1] ||
        !submit_double_buffer(globals, *play, 0) || !submit_double_buffer(globals, *play, 1)) {
      state->r3 = static_cast<uint32_t>(kParamErr);
      return;
    }
    if (!classic_sound::start_double_buffer_playback(play->playback)) {
      state->r3 = static_cast<uint32_t>(kUnimpErr);
      return;
    }
    g_double_plays[globals][address] = std::move(play);
    state->r3 = kNoErr;
  } catch (const std::bad_alloc&) {
    state->r3 = static_cast<uint32_t>(kMemFullErr);
  }
}

void classix_snd_dispose_channel(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  trace_sound_call("SndDisposeChannel");
  std::lock_guard double_lock(g_double_mutex);
  const uint32_t address = state->r3;
  forget_double_play(globals, address);
  if (auto playback = file_play(globals, address); playback && !state->r4) {
    // Let pending audio drain, including a previously paused file play.
    if (playback->paused()) playback->toggle_pause();
    while (playback->busy()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  forget_file_play(globals, address);
  bool owns_record;
  {
    std::lock_guard lock(g_channels_mutex);
    const auto channel = g_channels.find(address);
    if (channel == g_channels.end()) {
      state->r3 = static_cast<uint32_t>(kParamErr);
      return;
    }
    owns_record = channel->second.owns_record;
    g_channels.erase(channel);
  }
  if (owns_record) globals->allocator.Deallocate(globals->allocator.ToPointer<void>(address));
  state->r3 = kNoErr;
}

void classix_snd_channel_status(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  trace_sound_call("SndChannelStatus");
  classix_service_double_buffer(globals, state);
  Channel channel;
  const uint32_t address = state->r3;
  const uint16_t length = static_cast<uint16_t>(state->r4);
  const uint32_t status_address = state->r5;
  if (!channel_gain(address, channel)) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    return;
  }
  if (!clear_output(*globals, status_address, length)) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    return;
  }
  uint8_t status[24]{};
  auto put32 = [&status](size_t offset, uint32_t value) {
    for (size_t i = 0; i < 4; ++i) status[offset + i] = value >> (24 - i * 8);
  };
  put32(16, channel.attributes);
  if (auto playback = file_play(globals, address); playback && playback->busy()) {
    put32(0, playback->start_time());
    put32(4, playback->end_time());
    put32(8, playback->current_time());
    status[12] = playback->busy();
    status[14] = playback->busy() && playback->paused();
  }
  if (auto playback = double_play(globals, address); playback && playback->playback->busy())
    status[12] = 1;
  if (length) write_bytes(*globals, status_address, status, std::min<size_t>(length, sizeof(status)));
  state->r3 = kNoErr;
}

void classix_snd_start_file_play(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const uint32_t channel_address = state->r3;
  const int16_t reference = static_cast<int16_t>(state->r4);
  const uint16_t resource_id = static_cast<uint16_t>(state->r5);
  const int32_t buffer_size = static_cast<int32_t>(state->r6);
  const uint32_t buffer = state->r7, selection = state->r8, completion = state->r9;
  const bool async = (state->r10 & 0xff) != 0;
  auto start = [&]() -> int32_t {
    std::unique_lock double_lock(g_double_mutex);
    Channel channel;
    if ((!channel_address && async) || !channel_gain(channel_address, channel)) return -205;
    if (auto playing = file_play(globals, channel_address); playing && playing->busy())
      return -209;
    if (double_play(globals, channel_address)) return -209;
    // Arbitrary native-call boundaries are not safe points for guest completions.
    if (async && completion) return kUnimpErr;
    if (buffer_size < 0 || (buffer && buffer_size == 0)) return -50;
    if (buffer_size == 1) return -210;
    if (buffer) {
      // InterfaceLib globals are host objects in guest memory, not guest audio storage.
      const uint64_t globals_start = globals->allocator.ToIntPtr(globals);
      const uint64_t globals_end = globals_start + sizeof(*globals);
      if ((uint64_t{buffer} < globals_end && uint64_t{buffer} + buffer_size > globals_start) ||
          globals->allocator.GetContiguousAccessibleSize(buffer, buffer_size) <
              static_cast<size_t>(buffer_size))
        return kParamErr;
    }
    if (reference && resource_id) return -50;
    classic_sound::FileSound sound;
    int32_t error;
    if (!reference) {
      auto* resource = globals->resources().GetRawResource(
          Common::FourCharCode(0x736e6420), resource_id);
      if (!resource) return -192;
      if (resource->attributes & 1) return -206;
      error = classic_sound::decode_file_sound(
          {resource->begin(), static_cast<size_t>(resource->end() - resource->begin())}, true,
          sound);
    } else {
      std::vector<uint8_t> bytes;
      error = classix_read_sound_file(globals, reference, bytes);
      if (!error) error = classic_sound::decode_file_sound(bytes, false, sound);
    }
    if (error) return error;
    if (selection) {
      uint8_t bytes[12];
      if (!read_bytes(*globals, selection, bytes, sizeof(bytes))) return -50;
      auto get32 = [&bytes](size_t at) {
        return uint32_t(bytes[at]) << 24 | uint32_t(bytes[at + 1]) << 16 |
            uint32_t(bytes[at + 2]) << 8 | bytes[at + 3];
      };
      error = classic_sound::select_file_sound(sound, get32(0), get32(4), get32(8));
      if (error) return error;
    }
    auto playback = std::make_shared<classic_sound::FilePlayback>(
        std::move(sound), channel.left, channel.right);
    {
      std::lock_guard lock(g_channels_mutex);
      g_file_plays[globals][channel_address] = {playback};
    }
    try {
      if (!classic_sound::start_file_playback(playback)) {
        forget_file_play(globals, channel_address);
        return -201;
      }
    } catch (...) {
      forget_file_play(globals, channel_address);
      throw;
    }
    double_lock.unlock();
    if (!async) {
      while (playback->busy()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      if (!channel_address) forget_file_play(globals, channel_address);
    }
    return 0;
  };
  int32_t error;
  try {
    error = start();
  } catch (const std::bad_alloc&) {
    error = -207;
  }
  if (trace_sound())
    std::fprintf(stderr,
                 "Classix Sound: SndStartFilePlay channel=0x%08x file=%d resource=%d "
                 "bufferSize=%d buffer=0x%08x async=%d result=%d\n",
                 channel_address, reference, static_cast<int16_t>(resource_id),
                 buffer_size, buffer, async, error);
  state->r3 = static_cast<uint32_t>(error);
}

void classix_snd_pause_file_play(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  Channel channel;
  if (!state->r3 || !channel_gain(state->r3, channel)) {
    state->r3 = static_cast<uint32_t>(-205);
    return;
  }
  auto playback = file_play(globals, state->r3);
  state->r3 = playback && playback->toggle_pause() ? 0 : static_cast<uint32_t>(-211);
}

void classix_snd_stop_file_play(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  Channel channel;
  const uint32_t address = state->r3;
  if (!address || !channel_gain(address, channel)) {
    state->r3 = static_cast<uint32_t>(-205);
    return;
  }
  if (auto playback = file_play(globals, address); playback && !state->r4) {
    if (playback->paused()) playback->toggle_pause();
    while (playback->busy()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  forget_file_play(globals, address);
  state->r3 = 0;
}

void classix_snd_manager_status(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const int16_t length = static_cast<int16_t>(state->r3);
  const uint32_t status_address = state->r4;
  if (length < 6) {
    state->r3 = static_cast<uint32_t>(kParamErr);
    if (trace_sound())
      std::fprintf(stderr, "Classix Sound: SndManagerStatus short length=%d result=%d\n",
                   static_cast<int>(length), kParamErr);
    return;
  }
  uint16_t channel_count;
  {
    std::lock_guard lock(g_channels_mutex);
    channel_count = static_cast<uint16_t>(std::min<size_t>(g_channels.size(), 0x7fff));
  }
  const uint8_t status[6] = {0, 0, static_cast<uint8_t>(channel_count >> 8),
                             static_cast<uint8_t>(channel_count), 0, 0};
  const bool written = write_bytes(*globals, status_address, status, sizeof(status));
  state->r3 = written ? kNoErr : static_cast<uint32_t>(kParamErr);
  if (trace_sound())
    std::fprintf(stderr, "Classix Sound: SndManagerStatus channels=%u length=%d result=%d\n",
                 channel_count, static_cast<int>(length), written ? kNoErr : kParamErr);
}

void classix_snd_control(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  trace_sound_call("SndControl");
  state->r3 = static_cast<uint32_t>(execute_command(*globals, 0, state->r4));
}

void classix_snd_version(InterfaceLib::Globals*, PPCVM::MachineState* state) {
  trace_sound_call("SndSoundManagerVersion");
  state->r3 = 0x03008000;
}
