#include "audio/classic_sound.h"
#include "audio/classic_sound_file.h"

#include <AudioUnit/AudioUnit.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <numbers>
#include <vector>

namespace classic_sound {
namespace {
constexpr double kOutputRate = 44100.0;
constexpr uint32_t kOutputChannels = 2;
constexpr size_t kRingFrames = 1 << 18;

bool sound_timing_enabled() {
  static const bool enabled = [] {
    const char* value = std::getenv("COCAINE_CLASSIC_SOUND_TIMING");
    return value && *value && std::strcmp(value, "0") != 0;
  }();
  return enabled;
}

struct Output {
  ~Output() {
    if (!unit) return;
    const OSStatus stopped = AudioOutputUnitStop(unit);
    const OSStatus uninitialized = AudioUnitUninitialize(unit);
    const OSStatus disposed = AudioComponentInstanceDispose(unit);
    if (stopped != noErr || uninitialized != noErr || disposed != noErr)
      std::fprintf(stderr, "cocaine: Classic Core Audio shutdown failed (%d, %d, %d)\n",
                   static_cast<int>(stopped), static_cast<int>(uninitialized),
                   static_cast<int>(disposed));
  }

  std::mutex mutex;
  std::array<float, kRingFrames * kOutputChannels> ring{};
  uint64_t head = 0;
  uint64_t tail = 0;
  std::unique_ptr<MusicRenderer> music;
  std::vector<std::shared_ptr<FilePlayback>> files;
  std::vector<std::shared_ptr<DoubleBufferPlayback>> double_buffers;
  AudioUnit unit = nullptr;
  std::once_flag start_once;
  bool ready = false;
  bool overflow_reported = false;
  SoundBaseQueue soundbase;
  SoundBaseResampler soundbase_resampler;
  bool soundbase_overflow_reported = false;
  size_t soundbase_underruns = 0;
  bool soundbase_timing = false;
  std::chrono::steady_clock::time_point soundbase_underrun_time;
  size_t timing_frames = 0;
  size_t timing_clipped_samples = 0;
  float timing_peak = 0;
  size_t timing_render_callbacks = 0, timing_sample_gaps = 0, timing_slow_callbacks = 0;
  double timing_next_sample = 0;
  bool timing_has_sample = false;
  int64_t timing_max_lock_us = 0, timing_max_render_us = 0;
  uint8_t system_volume = 7;
};

Output g_output;

OSStatus render(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp* timestamp, UInt32, UInt32 frames,
                AudioBufferList* buffers) {
  if (!buffers || buffers->mNumberBuffers == 0 || !buffers->mBuffers[0].mData) return noErr;
  auto* destination = static_cast<float*>(buffers->mBuffers[0].mData);
  const bool timing = sound_timing_enabled();
  const auto started = timing ? std::chrono::steady_clock::now()
                              : std::chrono::steady_clock::time_point{};
  std::lock_guard lock(g_output.mutex);
  if (timing) {
    const auto locked = std::chrono::steady_clock::now();
    g_output.timing_max_lock_us = std::max<int64_t>(g_output.timing_max_lock_us,
        std::chrono::duration_cast<std::chrono::microseconds>(locked - started).count());
    ++g_output.timing_render_callbacks;
    if (timestamp && (timestamp->mFlags & kAudioTimeStampSampleTimeValid)) {
      if (g_output.timing_has_sample &&
          std::abs(timestamp->mSampleTime - g_output.timing_next_sample) > 0.5)
        ++g_output.timing_sample_gaps;
      g_output.timing_next_sample = timestamp->mSampleTime + frames;
      g_output.timing_has_sample = true;
    } else {
      g_output.timing_has_sample = false;
    }
  }
  for (UInt32 frame = 0; frame < frames; ++frame) {
    if (g_output.tail < g_output.head) {
      const size_t index = (g_output.tail & (kRingFrames - 1)) * kOutputChannels;
      destination[frame * 2] = g_output.ring[index];
      destination[frame * 2 + 1] = g_output.ring[index + 1];
      ++g_output.tail;
    } else {
      destination[frame * 2] = 0;
      destination[frame * 2 + 1] = 0;
    }
  }
  if (g_output.soundbase.mix(destination, frames)) {
    if (g_output.soundbase_timing && g_output.soundbase_underruns == 0)
      g_output.soundbase_underrun_time = std::chrono::steady_clock::now();
    ++g_output.soundbase_underruns;
  }
  if (g_output.music) g_output.music->mix(destination, frames);
  for (const auto& file : g_output.files) file->mix(destination, frames);
  std::erase_if(g_output.files, [](const auto& file) { return !file->busy(); });
  for (const auto& buffer : g_output.double_buffers) buffer->mix(destination, frames);
  std::erase_if(g_output.double_buffers, [](const auto& buffer) { return !buffer->busy(); });
  apply_system_volume(std::span<float>(destination, frames * kOutputChannels),
                      g_output.system_volume);
  if (g_output.soundbase_timing) {
    g_output.timing_frames += frames;
    for (size_t i = 0; i < frames * kOutputChannels; ++i) {
      const float magnitude = std::abs(destination[i]);
      g_output.timing_peak = std::max(g_output.timing_peak, magnitude);
      if (magnitude > 1.0f) ++g_output.timing_clipped_samples;
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - started).count();
    g_output.timing_max_render_us = std::max<int64_t>(g_output.timing_max_render_us, elapsed);
    if (elapsed > frames * 1000000.0 / kOutputRate) ++g_output.timing_slow_callbacks;
  }
  return noErr;
}

bool start_output() {
  std::call_once(g_output.start_once, [] {
    g_output.soundbase_timing = sound_timing_enabled();
    const AudioComponentDescription description = {
        kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput, kAudioUnitManufacturer_Apple, 0, 0};
    AudioComponent component = AudioComponentFindNext(nullptr, &description);
    if (!component || AudioComponentInstanceNew(component, &g_output.unit) != noErr) {
      std::fprintf(stderr, "cocaine: Classic sound has no default Core Audio output\n");
      g_output.unit = nullptr;
      return;
    }

    AudioStreamBasicDescription format{};
    format.mSampleRate = kOutputRate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    format.mBytesPerPacket = format.mBytesPerFrame = sizeof(float) * kOutputChannels;
    format.mFramesPerPacket = 1;
    format.mChannelsPerFrame = kOutputChannels;
    format.mBitsPerChannel = sizeof(float) * 8;

    AURenderCallbackStruct callback{render, nullptr};
    OSStatus status = AudioUnitSetProperty(g_output.unit, kAudioUnitProperty_StreamFormat,
                                           kAudioUnitScope_Input, 0, &format, sizeof(format));
    if (status == noErr)
      status = AudioUnitSetProperty(g_output.unit, kAudioUnitProperty_SetRenderCallback,
                                    kAudioUnitScope_Input, 0, &callback, sizeof(callback));
    if (status == noErr) status = AudioUnitInitialize(g_output.unit);
    if (status == noErr) status = AudioOutputUnitStart(g_output.unit);
    if (status != noErr) {
      std::fprintf(stderr, "cocaine: Classic Core Audio output failed (%d)\n",
                   static_cast<int>(status));
      AudioComponentInstanceDispose(g_output.unit);
      g_output.unit = nullptr;
      return;
    }
    g_output.ready = true;
  });
  return g_output.ready;
}
}  // namespace

void apply_system_volume(std::span<float> samples, uint8_t level) {
  const float gain = (level & 7) / 7.0f;
  for (float& sample : samples) sample *= gain;
}

void set_system_volume(uint8_t level) {
  std::lock_guard lock(g_output.mutex);
  g_output.system_volume = level & 7;
}

DoubleBufferPlayback::DoubleBufferPlayback(double rate, float left, float right)
    : rate_(rate), left_(left), right_(right), measure_(sound_timing_enabled()) {}

bool DoubleBufferPlayback::submit(unsigned index, std::vector<float> samples,
                                  uint32_t channels, bool last) {
  if (index >= buffers_.size() || (channels != 1 && channels != 2) ||
      samples.empty() || samples.size() % channels != 0 ||
      !std::isfinite(rate_) || rate_ < 1000 || rate_ > 192000)
    return false;
  std::lock_guard lock(mutex_);
  Buffer& buffer = buffers_[index];
  if (stopped_ || buffer.ready || buffer.completed) return false;
  if (measure_) {
    for (size_t i = channels; i < samples.size(); ++i) {
      const float step = std::abs(samples[i] - samples[i - channels]);
      diagnostics_.source_step_peak = std::max(diagnostics_.source_step_peak, step);
      if (step > 0.5f) ++diagnostics_.large_source_steps;
    }
  }
  buffer.samples = std::move(samples);
  buffer.channels = channels;
  buffer.last = last;
  buffer.ready = true;
  return true;
}

void DoubleBufferPlayback::advance_buffers() noexcept {
  while (!stopped_) {
    Buffer& consumed = buffers_[current_];
    if (!consumed.ready) break;
    const size_t available = consumed.samples.size() / consumed.channels;
    // Drain the filter history before reporting the final completion.
    const size_t tail = consumed.last && rate_ != kOutputRate ? 1 : 0;
    if (position_ < available + tail) break;
    position_ -= available;
    for (size_t channel = 0; channel < previous_source_frame_.size(); ++channel)
      previous_source_frame_[channel] =
          consumed.samples[(available - 1) * consumed.channels +
                           (consumed.channels == 1 ? 0 : channel)];
    has_previous_source_frame_ = true;
    consumed.ready = false;
    consumed.completed = true;
    completed_[(completed_head_ + completed_count_++) % completed_.size()] = current_;
    if (consumed.last) stopped_ = true;
    else current_ ^= 1;
  }
}

void DoubleBufferPlayback::mix(float* stereo, size_t frames) noexcept {
  std::lock_guard lock(mutex_);
  // A high-rate step may span a buffer that was not ready in the last callback.
  advance_buffers();
  for (size_t frame = 0; frame < frames && !stopped_; ++frame) {
    Buffer& buffer = buffers_[current_];
    if (!buffer.ready) {
      if (measure_ && !underrunning_)
        for (float sample : last_frame_)
          diagnostics_.underrun_edge_peak = std::max(diagnostics_.underrun_edge_peak,
                                                      std::abs(sample));
      underrunning_ = true;
      diagnostics_.underrun_frames += frames - frame;
      break;
    }
    const size_t count = buffer.samples.size() / buffer.channels;
    const size_t first = static_cast<size_t>(position_);
    const float fraction = static_cast<float>(position_ - first);
    const bool crosses_boundary = first == 0 && has_previous_source_frame_ &&
                                  rate_ != kOutputRate;
    if (measure_ && crosses_boundary) ++diagnostics_.boundary_frames;
    for (size_t channel = 0; channel < 2; ++channel) {
      const size_t c = buffer.channels == 1 ? 0 : channel;
      const float b = buffer.samples[std::min(first, count - 1) * buffer.channels + c];
      // Streaming interpolation must not depend on a future refill.
      float a = b;
      if (rate_ != kOutputRate && first < count) {
        if (first) a = buffer.samples[(first - 1) * buffer.channels + c];
        else if (has_previous_source_frame_) a = previous_source_frame_[channel];
      }
      if (measure_ && crosses_boundary)
        diagnostics_.boundary_correction_peak =
            std::max(diagnostics_.boundary_correction_peak, std::abs((b - a) * fraction));
      const float sample = (a + (b - a) * fraction) * (channel ? right_ : left_);
      stereo[frame * 2 + channel] += sample;
      if (measure_) {
        if (underrunning_)
          diagnostics_.underrun_edge_peak =
              std::max(diagnostics_.underrun_edge_peak, std::abs(sample));
        last_frame_[channel] = sample;
      }
    }
    underrunning_ = false;
    position_ += rate_ / kOutputRate;
    advance_buffers();
  }
}

bool DoubleBufferPlayback::take_completed(unsigned& index, bool& last) {
  std::lock_guard lock(mutex_);
  if (!completed_count_) return false;
  index = completed_[completed_head_];
  completed_head_ = (completed_head_ + 1) % completed_.size();
  --completed_count_;
  last = buffers_[index].last;
  buffers_[index].completed = false;
  return true;
}

bool DoubleBufferPlayback::busy() const {
  std::lock_guard lock(mutex_);
  return !stopped_;
}

void DoubleBufferPlayback::stop() {
  std::lock_guard lock(mutex_);
  stopped_ = true;
  completed_count_ = 0;
  for (auto& buffer : buffers_) buffer.completed = false;
}

void DoubleBufferPlayback::set_gain(float left, float right) {
  std::lock_guard lock(mutex_);
  left_ = left;
  right_ = right;
}

DoubleBufferPlayback::Diagnostics DoubleBufferPlayback::take_diagnostics() {
  std::lock_guard lock(mutex_);
  const Diagnostics result = diagnostics_;
  diagnostics_ = {};
  return result;
}

bool SoundBaseQueue::push(std::span<const float> stereo) {
  const size_t frames = stereo.size() / 2;
  const size_t queued = head_ - tail_;
  const bool fits = frames <= kCapacityFrames - queued;
  if (!fits) tail_ += frames - (kCapacityFrames - queued);
  const size_t skip = frames > kCapacityFrames ? frames - kCapacityFrames : 0;
  head_ += skip;
  for (size_t frame = skip; frame < frames; ++frame) {
    const size_t index = (head_++ % kCapacityFrames) * 2;
    samples_[index] = stereo[frame * 2];
    samples_[index + 1] = stereo[frame * 2 + 1];
  }
  return fits;
}

bool SoundBaseQueue::mix(float* stereo, size_t frames) noexcept {
  const size_t queued = head_ - tail_;
  if (!playing_ && queued < kPrerollFrames) return false;
  const size_t available = std::min(frames, queued);
  for (size_t frame = 0; frame < available; ++frame) {
    const size_t index = (tail_++ % kCapacityFrames) * 2;
    for (size_t channel = 0; channel < 2; ++channel) {
      float& destination = stereo[frame * 2 + channel];
      destination = std::clamp(destination + samples_[index + channel], -1.0f, 1.0f);
    }
  }
  playing_ = available == frames;
  return !playing_;
}

void SoundBaseQueue::clear() noexcept {
  tail_ = head_;
  playing_ = false;
}

bool SoundBaseResampler::convert(std::span<const float> samples, double sample_rate,
                                 std::vector<float>& output) {
  if (samples.empty() || !std::isfinite(sample_rate) || sample_rate < 1000.0 ||
      sample_rate > 192000.0)
    return false;
  if (sample_rate_ != sample_rate) clear();
  sample_rate_ = sample_rate;
  const size_t count = samples.size() + (has_previous_ ? 1 : 0);
  auto sample_at = [&](size_t index) {
    return has_previous_ ? (index == 0 ? previous_ : samples[index - 1]) : samples[index];
  };
  output.clear();
  while (position_ < count - 1) {
    const size_t first = static_cast<size_t>(position_);
    const float fraction = static_cast<float>(position_ - first);
    const float a = sample_at(first);
    const float value = a + (sample_at(first + 1) - a) * fraction;
    output.push_back(value);
    output.push_back(value);
    position_ += sample_rate / kOutputRate;
  }
  position_ -= count - 1;
  previous_ = samples.back();
  has_previous_ = true;
  return true;
}

void SoundBaseResampler::clear() noexcept {
  sample_rate_ = 0;
  position_ = 0;
  previous_ = 0;
  has_previous_ = false;
}

bool decode_pcm(const uint8_t* samples, size_t size, uint32_t channels, uint32_t bits,
                std::vector<float>& output) {
  if (!samples || (channels != 1 && channels != 2) || (bits != 8 && bits != 16)) return false;
  const size_t bytes_per_sample = bits / 8;
  const size_t stride = bytes_per_sample * channels;
  if (size == 0 || size % stride != 0) return false;

  output.resize(size / bytes_per_sample);
  for (size_t sample = 0; sample < output.size(); ++sample) {
    if (bits == 8) {
      output[sample] = (static_cast<int>(samples[sample]) - 128) / 128.0f;
    } else {
      const size_t offset = sample * 2;
      const int16_t value = static_cast<int16_t>(
          (static_cast<uint16_t>(samples[offset]) << 8) | samples[offset + 1]);
      output[sample] = value / 32768.0f;
    }
  }
  return true;
}

bool decode_soundbase(const uint8_t* bytes, size_t size, size_t first_byte,
                      std::vector<float>& output) {
  if (!bytes || size % 2 != 0 || first_byte >= size || first_byte % 2 != 0)
    return false;
  output.resize(size / 2);
  size_t offset = first_byte;
  for (float& sample : output) {
    sample = (static_cast<int>(bytes[offset]) - 128) / 128.0f;
    offset += 2;
    if (offset == size) offset = 0;
  }
  return true;
}

namespace {
bool convert_for_output(const std::vector<float>& samples, uint32_t channels,
                        double sample_rate, float left_gain, float right_gain,
                        std::vector<float>& converted) {
  if (samples.empty() || (channels != 1 && channels != 2) || !std::isfinite(sample_rate) ||
      sample_rate < 1000.0 || sample_rate > 192000.0)
    return false;

  const size_t input_frames = samples.size() / channels;
  if (input_frames == 0 || samples.size() % channels != 0) return false;
  const size_t output_frames = std::max<size_t>(
      1, static_cast<size_t>(std::ceil(input_frames * kOutputRate / sample_rate)));
  converted.resize(output_frames * kOutputChannels);
  for (size_t frame = 0; frame < output_frames; ++frame) {
    const double position = frame * sample_rate / kOutputRate;
    const size_t first = std::min(static_cast<size_t>(position), input_frames - 1);
    const size_t second = std::min(first + 1, input_frames - 1);
    const float fraction = static_cast<float>(position - first);
    for (uint32_t channel = 0; channel < channels; ++channel) {
      const float a = samples[first * channels + channel];
      const float b = samples[second * channels + channel];
      const float value = a + (b - a) * fraction;
      const float gain = channel == 0 ? left_gain : right_gain;
      converted[frame * 2 + channel] = value * gain;
      if (channels == 1) converted[frame * 2 + 1] = value * right_gain;
    }
  }
  return true;
}
}  // namespace

bool enqueue(const std::vector<float>& samples, uint32_t channels, double sample_rate,
             float left_gain, float right_gain) {
  std::vector<float> converted;
  if (!convert_for_output(samples, channels, sample_rate, left_gain, right_gain, converted) ||
      !start_output())
    return false;

  std::lock_guard lock(g_output.mutex);
  if (converted.size() / 2 > kRingFrames) {
    const size_t skip = converted.size() / 2 - kRingFrames;
    converted.erase(converted.begin(), converted.begin() + skip * 2);
  }
  const size_t frames = converted.size() / 2;
  const size_t queued = static_cast<size_t>(g_output.head - g_output.tail);
  if (queued + frames > kRingFrames) {
    g_output.tail += queued + frames - kRingFrames;
    if (!g_output.overflow_reported) {
      std::fprintf(stderr, "cocaine: Classic sound queue overran; dropping older samples\n");
      g_output.overflow_reported = true;
    }
  }
  for (size_t frame = 0; frame < frames; ++frame) {
    const size_t index = (g_output.head & (kRingFrames - 1)) * 2;
    g_output.ring[index] = converted[frame * 2];
    g_output.ring[index + 1] = converted[frame * 2 + 1];
    ++g_output.head;
  }
  return true;
}

bool enqueue_soundbase(const std::vector<float>& samples, double sample_rate) {
  if (samples.empty() || !std::isfinite(sample_rate) || sample_rate < 1000.0 ||
      sample_rate > 192000.0 || !start_output()) return false;
  std::vector<float> converted;
  converted.reserve(static_cast<size_t>(std::ceil((samples.size() + 1) * kOutputRate /
                                                  sample_rate)) * kOutputChannels);
  bool report_overflow;
  size_t underruns;
  bool timing;
  std::chrono::steady_clock::time_point underrun_time;
  {
    std::lock_guard lock(g_output.mutex);
    if (!g_output.soundbase_resampler.convert(samples, sample_rate, converted)) return false;
    report_overflow = !g_output.soundbase.push(converted) && !g_output.soundbase_overflow_reported;
    g_output.soundbase_overflow_reported |= report_overflow;
    underruns = g_output.soundbase_underruns;
    underrun_time = g_output.soundbase_underrun_time;
    timing = g_output.soundbase_timing;
    g_output.soundbase_underruns = 0;
  }
  if (report_overflow)
    std::fprintf(stderr, "cocaine: Classic SoundBase queue overran; dropping older samples\n");
  if (underruns != 0)
    std::fprintf(stderr, "cocaine: Classic SoundBase underrun; refilling music buffer\n");
  if (timing && (report_overflow || underruns)) {
    auto millis = [](std::chrono::steady_clock::time_point time) {
      return static_cast<long long>(
          std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count());
    };
    if (underruns)
      std::fprintf(stderr, "Classic Sound timing: t=%lld ms underruns=%zu\n",
                   millis(underrun_time), underruns);
    if (report_overflow)
      std::fprintf(stderr, "Classic Sound timing: t=%lld ms queue overrun\n",
                   millis(std::chrono::steady_clock::now()));
  }
  return true;
}

void clear_soundbase() {
  std::lock_guard lock(g_output.mutex);
  g_output.soundbase.clear();
  g_output.soundbase_resampler.clear();
  g_output.soundbase_overflow_reported = false;
  g_output.soundbase_underruns = 0;
}

bool enqueue_tone(uint32_t frequency, uint32_t duration_ms, float left_gain, float right_gain) {
  if (frequency == 0 || frequency > 20000 || duration_ms == 0 || duration_ms > 30000)
    return false;
  const size_t frames = static_cast<size_t>(kOutputRate * duration_ms / 1000.0);
  std::vector<float> samples(frames);
  for (size_t frame = 0; frame < frames; ++frame) {
    const double phase = 2.0 * std::numbers::pi * frequency * frame / kOutputRate;
    samples[frame] = static_cast<float>(std::sin(phase) * 0.2);
  }
  return enqueue(samples, 1, kOutputRate, left_gain, right_gain);
}

bool set_music_renderer(std::unique_ptr<MusicRenderer> renderer) {
  if (renderer && !start_output()) return false;
  std::lock_guard lock(g_output.mutex);
  g_output.music = std::move(renderer);
  return true;
}

bool start_file_playback(const std::shared_ptr<FilePlayback>& playback) {
  if (!playback || !playback->busy() || !start_output()) return false;
  std::lock_guard lock(g_output.mutex);
  g_output.files.push_back(playback);
  return true;
}

bool start_double_buffer_playback(const std::shared_ptr<DoubleBufferPlayback>& playback) {
  if (!playback || !playback->busy() || !start_output()) return false;
  std::lock_guard lock(g_output.mutex);
  g_output.double_buffers.push_back(playback);
  return true;
}

void report_double_buffer_timing(const std::shared_ptr<DoubleBufferPlayback>& playback) {
  std::lock_guard lock(g_output.mutex);
  if (!g_output.soundbase_timing) return;
  const auto diagnostics = playback->take_diagnostics();
  const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
  std::fprintf(stderr,
               "Classic Sound timing: t=%lld ms double-buffer underrun_frames=%zu "
               "underrun_edge_peak=%.4f output_frames=%zu clipped_samples=%zu peak=%.4f "
               "boundary_frames=%zu boundary_correction_peak=%.4f source_step_peak=%.4f "
               "source_large_steps=%zu render_callbacks=%zu sample_gaps=%zu "
               "slow_callbacks=%zu max_lock_us=%lld max_render_us=%lld\n",
               static_cast<long long>(timestamp), diagnostics.underrun_frames,
               diagnostics.underrun_edge_peak, g_output.timing_frames,
               g_output.timing_clipped_samples,
               g_output.timing_peak, diagnostics.boundary_frames, diagnostics.boundary_correction_peak,
               diagnostics.source_step_peak, diagnostics.large_source_steps,
               g_output.timing_render_callbacks, g_output.timing_sample_gaps,
               g_output.timing_slow_callbacks, static_cast<long long>(g_output.timing_max_lock_us),
               static_cast<long long>(g_output.timing_max_render_us));
  g_output.timing_frames = g_output.timing_clipped_samples = 0;
  g_output.timing_peak = 0;
  g_output.timing_render_callbacks = g_output.timing_sample_gaps =
      g_output.timing_slow_callbacks = 0;
  g_output.timing_max_lock_us = g_output.timing_max_render_us = 0;
}

void clear() {
  std::lock_guard lock(g_output.mutex);
  g_output.tail = g_output.head;
}

}  // namespace classic_sound
