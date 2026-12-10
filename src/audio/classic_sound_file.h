#pragma once

#include "audio/classic_sound.h"

#include <mutex>

namespace classic_sound {

struct FileSound {
  std::vector<float> samples;
  uint32_t channels = 1;
  double rate = 0;
  uint32_t start_time = 0;
};

// Sound Manager errors, not host decoder errors.
int32_t decode_file_sound(std::span<const uint8_t> bytes, bool resource, FileSound& sound);
int32_t select_file_sound(FileSound& sound, uint32_t unit, uint32_t start, uint32_t end);

class FilePlayback {
 public:
  FilePlayback(FileSound sound, float left, float right, bool interpolate = true);
  void mix(float* stereo, size_t frames) noexcept;
  bool busy() const;
  bool paused() const;
  bool toggle_pause();
  void stop();
  void set_gain(float left, float right);
  uint32_t start_time() const;
  uint32_t current_time() const;
  uint32_t end_time() const;

 private:
  mutable std::mutex mutex_;
  FileSound sound_;
  double position_ = 0;
  float left_, right_;
  bool paused_ = false;
  bool interpolate_ = true;
};

bool start_file_playback(const std::shared_ptr<FilePlayback>& playback);

}  // namespace classic_sound
