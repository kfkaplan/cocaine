#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace classic_sound {
class MusicRenderer {
 public:
  virtual ~MusicRenderer() = default;
  virtual void mix(float* interleaved_stereo, size_t frames) noexcept = 0;
};

class DoubleBufferPlayback {
 public:
  struct Diagnostics {
    size_t underrun_frames = 0;
    size_t boundary_frames = 0;
    size_t large_source_steps = 0;
    float boundary_correction_peak = 0;
    float source_step_peak = 0;
    float underrun_edge_peak = 0;
  };
  DoubleBufferPlayback(double rate, float left, float right);
  bool submit(unsigned index, std::vector<float> samples, uint32_t channels, bool last);
  void mix(float* stereo, size_t frames) noexcept;
  bool take_completed(unsigned& index, bool& last);
  bool busy() const;
  void stop();
  void set_gain(float left, float right);
  Diagnostics take_diagnostics();

 private:
  struct Buffer {
    std::vector<float> samples;
    uint32_t channels = 1;
    bool ready = false;
    bool completed = false;
    bool last = false;
  };
  void advance_buffers() noexcept;
  mutable std::mutex mutex_;
  std::array<Buffer, 2> buffers_;
  std::array<unsigned, 2> completed_{};
  unsigned completed_head_ = 0, completed_count_ = 0;
  double rate_, position_ = 0;
  float left_, right_;
  unsigned current_ = 0;
  Diagnostics diagnostics_;
  std::array<float, 2> last_frame_{};
  std::array<float, 2> previous_source_frame_{};
  bool has_previous_source_frame_ = false;
  bool underrunning_ = false;
  bool measure_ = false;
  bool stopped_ = false;
};

class SoundBaseQueue {
 public:
  bool push(std::span<const float> stereo);
  bool mix(float* stereo, size_t frames) noexcept;
  void clear() noexcept;

 private:
  static constexpr size_t kPrerollFrames = 8 * 735;
  static constexpr size_t kCapacityFrames = 16 * 735;
  std::array<float, kCapacityFrames * 2> samples_{};
  uint64_t head_ = 0, tail_ = 0;
  bool playing_ = false;
};

class SoundBaseResampler {
 public:
  bool convert(std::span<const float> samples, double sample_rate, std::vector<float>& output);
  void clear() noexcept;

 private:
  double sample_rate_ = 0;
  double position_ = 0;
  float previous_ = 0;
  bool has_previous_ = false;
};

bool decode_pcm(const uint8_t* samples, size_t size, uint32_t channels, uint32_t bits,
                std::vector<float>& output);
bool decode_soundbase(const uint8_t* bytes, size_t size, size_t first_byte,
                      std::vector<float>& output);
void apply_system_volume(std::span<float> samples, uint8_t level);
void set_system_volume(uint8_t level);
bool enqueue(const std::vector<float>& samples, uint32_t channels, double sample_rate,
             float left_gain, float right_gain);
bool enqueue_soundbase(const std::vector<float>& samples, double sample_rate);
void clear_soundbase();
bool enqueue_tone(uint32_t frequency, uint32_t duration_ms, float left_gain, float right_gain);
bool set_music_renderer(std::unique_ptr<MusicRenderer> renderer);
bool start_double_buffer_playback(const std::shared_ptr<DoubleBufferPlayback>& playback);
void report_double_buffer_timing(const std::shared_ptr<DoubleBufferPlayback>& playback);
void clear();

}  // namespace classic_sound
