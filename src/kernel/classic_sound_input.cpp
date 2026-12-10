#include "kernel/classic_sound_input.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <limits>
#include <thread>

namespace {
constexpr uint32_t code(const char (&value)[5]) {
  return uint32_t(value[0]) << 24 | uint32_t(value[1]) << 16 |
         uint32_t(value[2]) << 8 | uint32_t(value[3]);
}
}

ClassicSoundInput::ClassicSoundInput(std::span<uint8_t> memory,
                                   classic_sound::InputFactory factory)
    : memory_(memory), factory_(std::move(factory)) {}

bool ClassicSoundInput::valid(uint32_t address, uint32_t size) const {
  return address >= 0x1000 && address <= memory_.size() && size <= memory_.size() - address;
}
bool ClassicSoundInput::output(uint32_t address, uint32_t size) const {
  return !(address & 1) && valid(address, size) &&
      !(address < stack_end_ && uint64_t(address) + size > stack_);
}
uint16_t ClassicSoundInput::r16(uint32_t p) const {
  return uint16_t(memory_[p]) << 8 | memory_[p + 1];
}
uint32_t ClassicSoundInput::r32(uint32_t p) const {
  return uint32_t(r16(p)) << 16 | r16(p + 2);
}
void ClassicSoundInput::w16(uint32_t p, uint16_t value) {
  memory_[p] = value >> 8; memory_[p + 1] = value;
}
void ClassicSoundInput::w32(uint32_t p, uint32_t value) {
  w16(p, value >> 16); w16(p + 2, value);
}

bool ClassicSoundInput::handles(uint32_t selector) {
  switch (selector) {
    case 0x05140014: case 0x05180014: case 0x021c0014:
    case 0x03200014: case 0x04240014: case 0x02280014:
    case 0x022c0014: case 0x02300014: case 0x0e340014:
    case 0x06380014: case 0x063c0014: case 0x04400014:
    case 0x04440014: case 0x07080014: return true;
    default: return false;
  }
}

uint32_t ClassicSoundInput::attributes() {
  auto probe = factory_ ? factory_() : nullptr;
  return 0x08u | (probe && !probe->available() ? 0x20u : 0);
}

int ClassicSoundInput::start() {
  if (capturing_) return 0;
  const int error = capture_->start(format_);
  if (!error) capturing_ = true;
  return error;
}

void ClassicSoundInput::finish(int error) {
  if (recording_) {
    w32(parameter_ + 4, recorded_);
    w32(parameter_ + 8, uint64_t(recorded_) * 1000 /
        (format_.rate * format_.channels * (format_.bits / 8)));
    w16(parameter_ + 32, (uint16_t)error);
    if (asynchronous_ && completion_) completions_.emplace_back(completion_, parameter_);
  }
  recording_ = paused_ = false;
  if (capturing_ && (error || (!meter_ && !continuous_))) {
    capture_->stop();
    capturing_ = false;
  }
}

void ClassicSoundInput::poll() {
  if (!capturing_ || paused_) return;
  std::array<uint8_t, 8192> bytes{};
  size_t count = 0;
  const int error = capture_->read(bytes, count, level_);
  if (error || count > bytes.size() || count % (format_.channels * (format_.bits / 8))) {
    std::fprintf(stderr, "cocaine: Classic microphone read failed (%d)\n", error ? error : -50);
    finish(error ? error : -50);
    return;
  }
  if (!recording_) return;
  if (requested_) count = std::min<size_t>(count, requested_ - recorded_);
  if (buffer_) std::copy_n(bytes.begin(), count, memory_.begin() + buffer_ + recorded_);
  if (count > UINT32_MAX - recorded_) {
    std::fprintf(stderr, "cocaine: Classic microphone recording exceeds 32-bit sample count\n");
    finish(-50);
    return;
  }
  recorded_ += count;
  if (requested_ && recorded_ == requested_) finish(0);
}

bool ClassicSoundInput::take_completion(uint32_t& procedure, uint32_t& parameter) {
  if (completions_.empty()) return false;
  const auto completion = completions_.front();
  completions_.pop_front();
  procedure = completion.first;
  parameter = completion.second;
  return true;
}

int ClassicSoundInput::record(uint32_t pb, bool asynchronous) {
  if (!output(pb, 38)) return -50;
  int error = 0;
  const uint32_t bytes_per_frame = format_.channels * (format_.bits / 8);
  uint64_t requested = r32(pb + 4);
  if (!requested && r32(pb + 8))
    requested = ((uint64_t(r32(pb + 8)) * format_.rate + 999) / 1000) * bytes_per_frame;
  const uint32_t buffer = r32(pb + 16), completion = r32(pb + 20);
  if (r32(pb) != reference_ || !reference_) error = -229;
  else if (recording_) error = -227;
  else if (!asynchronous && !buffer) error = -222;
  else if (r32(pb + 24)) {
    std::fprintf(stderr, "cocaine: Classic microphone interrupt routines are unsupported\n");
    error = -4;
  } else if (r32(pb + 34) || (completion && ((completion & 1) || !valid(completion, 2))) ||
             requested > UINT32_MAX || requested % bytes_per_frame ||
             (buffer && (!requested || requested > r32(pb + 12) ||
                         !valid(buffer, (uint32_t)requested) ||
                         (buffer < uint64_t(pb) + 38 && uint64_t(buffer) + requested > pb) ||
                         (buffer < stack_end_ && uint64_t(buffer) + requested > stack_))) ||
             (!asynchronous && !requested)) error = -50;
  else error = start();
  if (error) {
    w16(pb + 32, (uint16_t)error);
    return error;
  }
  parameter_ = pb;
  buffer_ = buffer;
  requested_ = (uint32_t)requested;
  recorded_ = 0;
  completion_ = completion;
  asynchronous_ = asynchronous;
  recording_ = true;
  paused_ = false;
  w16(pb + 32, 1);
  if (!asynchronous) {
    while (recording_) {
      poll();
      if (recording_) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return (int16_t)r16(pb + 32);
  }
  return 0;
}

int ClassicSoundInput::device_info(uint32_t type, uint32_t data, bool set) {
  const bool long_value = type == code("srat") || type == code("comp");
  if (!output(data, long_value ? 4 : 2)) return -50;
  const uint32_t value = long_value ? r32(data) : r16(data);
  if (set && recording_ && type != code("lmet")) return -227;
  auto short_value = [&](uint16_t result) { w16(data, result); return 0; };
  switch (type) {
    case code("dcon"): return set ? -231 : short_value(1);
    case code("asyn"): return set ? -231 : short_value(1);
    case code("chan"):
    case code("ssiz"):
    case code("srat"):
      if (!set) {
        if (type == code("srat")) { w32(data, format_.rate << 16); return 0; }
        return short_value(type == code("chan") ? format_.channels : format_.bits);
      }
      if ((type == code("chan") && value != 1 && value != 2) ||
          (type == code("ssiz") && value != 8 && value != 16) ||
          (type == code("srat") && value != (11025u << 16) &&
              value != (22050u << 16) && value != (44100u << 16)))
        return type == code("ssiz") ? -226 : type == code("srat") ? -225 : -50;
      if (capturing_) { capture_->stop(); capturing_ = false; }
      if (type == code("chan")) format_.channels = value;
      else if (type == code("ssiz")) format_.bits = value;
      else format_.rate = value >> 16;
      return meter_ ? start() : 0;
    case code("comp"):
      if (set) return value == code("NONE") ? 0 : -223;
      w32(data, code("NONE")); return 0;
    case code("lmet"):
      if (!set) return short_value(meter_);
      if (value > 1) return -50;
      if (value) {
        const int error = start();
        if (error) return error;
      }
      meter_ = value;
      if (!meter_ && !recording_ && !continuous_ && capturing_) {
        capture_->stop(); capturing_ = false;
      }
      return 0;
    case code("cont"):
      if (!set) return short_value(continuous_);
      if (value > 1) return -50;
      continuous_ = value;
      if (!continuous_ && !meter_ && !recording_ && capturing_) {
        capture_->stop(); capturing_ = false;
      }
      return 0;
    default:
      std::fprintf(stderr, "cocaine: unsupported Classic microphone device info 0x%08x\n", type);
      return -231;
  }
}

bool ClassicSoundInput::dispatch(uint32_t selector, uint32_t sp, uint32_t& popped) {
  if (!handles(selector)) return false;
  popped = ((selector >> 24) & 0xff) * 2;
  if ((sp & 1) || !valid(sp, popped + 2)) {
    std::fprintf(stderr, "cocaine: invalid Classic Sound Input stack\n");
    return false;
  }
  stack_ = sp;
  stack_end_ = sp + popped + 2;
  poll();
  int error = 0;
  if (selector == 0x05140014) {
    const uint32_t icon = r32(sp), name = r32(sp + 4);
    constexpr char label[] = "Default Microphone";
    if (!output(icon, 4) || !valid(name, sizeof(label)))
      error = -50;
    else if (r16(sp + 8) != 1) error = -221;
    else {
      auto probe = factory_ ? factory_() : nullptr;
      error = probe ? probe->available() : -220;
      if (!error) {
        memory_[name] = sizeof(label) - 1;
        std::copy_n(label, sizeof(label) - 1, memory_.begin() + name + 1);
        w32(icon, 0);
      }
    }
  } else if (selector == 0x05180014) {
    const uint32_t result = r32(sp), name = r32(sp + 6);
    if (!output(result, 4) || (name && (!valid(name, 1) ||
        !valid(name, uint32_t(memory_[name]) + 1))) || r16(sp + 4) > 1) error = -50;
    else {
      w32(result, 0);
      constexpr char label[] = "Default Microphone";
      if (name && memory_[name] &&
          (memory_[name] != sizeof(label) - 1 ||
           !std::equal(label, label + sizeof(label) - 1, memory_.begin() + name + 1)))
        error = -228;
      else if (reference_) error = -227;
      else {
        capture_ = factory_ ? factory_() : nullptr;
        error = capture_ ? capture_->available() : -220;
        if (!error) {
          reference_ = next_reference_++;
          w32(result, reference_);
        }
      }
    }
  } else if (selector == 0x03200014) {
    error = record(r32(sp + 2), memory_[sp] != 0);
  } else if (selector == 0x04240014 || selector == 0x07080014) {
    std::fprintf(stderr, "cocaine: Classic direct-to-file microphone recording is unsupported\n");
    error = -4;
  } else {
    const uint32_t ref = selector == 0x0e340014 ? r32(sp + 24) :
        (selector == 0x06380014 || selector == 0x063c0014) ? r32(sp + 8) :
        (selector == 0x04400014 || selector == 0x04440014) ? r32(sp + 4) : r32(sp);
    if (!reference_ || ref != reference_) error = -229;
    else if (selector == 0x021c0014 || selector == 0x02300014) {
      finish(0);
      if (capturing_) { capture_->stop(); capturing_ = false; }
      if (selector == 0x021c0014) {
        reference_ = 0; meter_ = continuous_ = false;
      }
    } else if (selector == 0x02280014 || selector == 0x022c0014) {
      if (!recording_) error = -229;
      else {
        const bool pause = selector == 0x02280014;
        error = capture_->pause(pause);
        if (!error) paused_ = pause;
      }
    } else if (selector == 0x06380014 || selector == 0x063c0014) {
      error = device_info(r32(sp + 4), r32(sp), selector == 0x063c0014);
    } else if (selector == 0x0e340014) {
      for (uint32_t offset = 0; offset < 24; offset += 4) {
        const uint32_t pointer = r32(sp + offset);
        if (pointer && !output(pointer, offset >= 16 ? 2 : 4)) error = -50;
      }
      if (!error) {
        const uint32_t frame = format_.channels * (format_.bits / 8);
        const std::array<uint32_t, 6> values{
            uint32_t(uint64_t(recorded_) * 1000 / (format_.rate * frame)),
            uint32_t(uint64_t(requested_) * 1000 / (format_.rate * frame)),
            recorded_ / frame, requested_ / frame, level_,
            recording_ ? (paused_ ? uint32_t(uint16_t(-1)) : 1u) : 0u};
        for (size_t i = 0; i < values.size(); ++i) {
          const uint32_t pointer = r32(sp + i * 4);
          if (pointer) {
            if (i >= 4) w16(pointer, values[i]);
            else w32(pointer, values[i]);
          }
        }
      }
    } else {
      const uint32_t pointer = r32(sp);
      if (!output(pointer, 4) || (int32_t)r32(pointer) < 0) error = -50;
      else {
        const uint64_t frame = format_.channels * (format_.bits / 8);
        const uint64_t value = selector == 0x04400014 ?
            ((uint64_t(r32(pointer)) * format_.rate + 999) / 1000) * frame :
            uint64_t(r32(pointer)) * 1000 / (format_.rate * frame);
        if (value > INT32_MAX) error = -50;
        else w32(pointer, value);
      }
    }
  }
  if (error) std::fprintf(stderr, "cocaine: Classic Sound Input selector 0x%08x returned %d\n",
                          selector, error);
  w16(sp + popped, (uint16_t)error);
  return true;
}
