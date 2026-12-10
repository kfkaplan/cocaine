#pragma once

#include "audio/classic_sound_input.h"

#include <deque>
#include <span>
#include <utility>

class ClassicSoundInput {
 public:
  explicit ClassicSoundInput(std::span<uint8_t> memory,
      classic_sound::InputFactory factory = classic_sound::make_input_capture);
  static bool handles(uint32_t selector);
  uint32_t attributes();
  bool dispatch(uint32_t selector, uint32_t stack, uint32_t& popped);
  void poll();
  bool take_completion(uint32_t& procedure, uint32_t& parameter);

 private:
  bool valid(uint32_t address, uint32_t size) const;
  bool output(uint32_t address, uint32_t size) const;
  uint16_t r16(uint32_t address) const;
  uint32_t r32(uint32_t address) const;
  void w16(uint32_t address, uint16_t value);
  void w32(uint32_t address, uint32_t value);
  int start();
  void finish(int error);
  int record(uint32_t parameter, bool asynchronous);
  int device_info(uint32_t type, uint32_t data, bool set);

  std::span<uint8_t> memory_;
  classic_sound::InputFactory factory_;
  std::unique_ptr<classic_sound::InputCapture> capture_;
  classic_sound::InputFormat format_;
  std::deque<std::pair<uint32_t, uint32_t>> completions_;
  uint32_t reference_ = 0, next_reference_ = 1;
  uint32_t stack_ = 0, stack_end_ = 0;
  uint32_t parameter_ = 0, buffer_ = 0, requested_ = 0, recorded_ = 0;
  uint32_t completion_ = 0;
  uint16_t level_ = 0;
  bool capturing_ = false, recording_ = false, paused_ = false;
  bool meter_ = false, continuous_ = false, asynchronous_ = false;
};
