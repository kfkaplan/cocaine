#include "audio/classic_sound.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
bool check(bool condition, const char* message) {
  if (!condition) std::fprintf(stderr, "FAIL %s\n", message);
  return condition;
}
}  // namespace

int main() {
  setenv("COCAINE_CLASSIC_SOUND_TIMING", "1", 1);
  bool ok = true;
  std::vector<float> volume_samples = {1.0f, -0.5f};
  classic_sound::apply_system_volume(volume_samples, 0);
  ok &= check(volume_samples[0] == 0.0f && volume_samples[1] == 0.0f,
              "system volume zero mutes both channels");
  volume_samples = {1.0f, -0.5f};
  classic_sound::apply_system_volume(volume_samples, 7);
  ok &= check(volume_samples[0] == 1.0f && volume_samples[1] == -0.5f,
              "maximum system volume preserves samples");
  volume_samples = {1.0f, -0.5f};
  classic_sound::apply_system_volume(volume_samples, 3);
  ok &= check(std::abs(volume_samples[0] - 3.0f / 7.0f) < 0.00001f &&
                  std::abs(volume_samples[1] + 1.5f / 7.0f) < 0.00001f,
              "system volume attenuates both channels");
  std::vector<float> decoded;
  const uint8_t mono8[] = {0x00, 0x80, 0xff};
  ok &= check(classic_sound::decode_pcm(mono8, sizeof(mono8), 1, 8, decoded),
              "decode unsigned 8-bit mono PCM");
  ok &= check(decoded.size() == 3 && decoded[0] == -1.0f && decoded[1] == 0.0f &&
                  std::abs(decoded[2] - 127.0f / 128.0f) < 0.00001f,
              "center 8-bit samples around silence");

  const uint8_t stereo16[] = {0x80, 0x00, 0x40, 0x00};
  ok &= check(classic_sound::decode_pcm(stereo16, sizeof(stereo16), 2, 16, decoded),
              "decode big-endian 16-bit stereo PCM");
  ok &= check(decoded.size() == 2 && decoded[0] == -1.0f && decoded[1] == 0.5f,
              "convert signed 16-bit samples to float");
  const uint8_t sound_base[] = {0x00, 0xaf, 0x80, 0x81, 0xff, 0xff};
  ok &= check(classic_sound::decode_soundbase(sound_base, sizeof(sound_base), 4, decoded),
              "decode a SoundBase frame from its first write");
  ok &= check(decoded.size() == 3 && decoded[0] == 127.0f / 128.0f &&
                  decoded[1] == -1.0f && decoded[2] == 0.0f,
              "wrap SoundBase samples in render order and ignore the odd bytes");
  ok &= check(!classic_sound::decode_pcm(mono8, 1, 1, 16, decoded),
              "reject a partial sample frame");
  ok &= check(!classic_sound::decode_soundbase(sound_base, 1, 0, decoded),
              "reject a partial SoundBase frame");
  ok &= check(!classic_sound::decode_soundbase(sound_base, sizeof(sound_base), 1, decoded) &&
                  !classic_sound::decode_soundbase(sound_base, sizeof(sound_base), 6, decoded),
              "reject unaligned or out-of-range SoundBase start offsets");
  ok &= check(!classic_sound::decode_pcm(mono8, sizeof(mono8), 3, 8, decoded),
              "reject unsupported channel counts");

  classic_sound::DoubleBufferPlayback double_buffer(44100, 1, 1);
  ok &= double_buffer.submit(0, {0.25f, 0.5f}, 1, false);
  ok &= double_buffer.submit(1, {-0.25f, -0.5f}, 1, true);
  std::vector<float> double_output(8, 0);
  double_buffer.mix(double_output.data(), 4);
  unsigned completed_index = 2;
  bool completed_last = false;
  ok &= check(double_output == std::vector<float>({0.25f, 0.25f, 0.5f, 0.5f,
                                                   -0.25f, -0.25f, -0.5f, -0.5f}) &&
                  !double_buffer.busy(),
              "double buffers play in order and stop after the last buffer");
  ok &= check(double_buffer.take_completed(completed_index, completed_last) &&
                  completed_index == 0 && !completed_last &&
                  double_buffer.take_completed(completed_index, completed_last) &&
                  completed_index == 1 && completed_last &&
                  !double_buffer.take_completed(completed_index, completed_last),
              "exhausted double buffers are reported once in playback order");

  classic_sound::DoubleBufferPlayback starved(44100, 1, 1);
  ok &= starved.submit(0, {0.25f}, 1, false);
  double_output.assign(6, 0);
  starved.mix(double_output.data(), 3);
  ok &= check(double_output == std::vector<float>({0.25f, 0.25f, 0, 0, 0, 0}) &&
                  starved.busy() &&
                  starved.take_completed(completed_index, completed_last) &&
                  completed_index == 0,
              "an underrun outputs silence and reports the exhausted buffer");
  const auto starvation = starved.take_diagnostics();
  ok &= check(starvation.underrun_frames == 2 && starvation.underrun_edge_peak == 0.25f &&
                  starved.take_diagnostics().underrun_frames == 0,
              "underrun diagnostics count missing output frames once");
  ok &= starved.submit(1, {0.75f}, 1, false);
  double_output.assign(2, 0);
  starved.mix(double_output.data(), 1);
  ok &= check(double_output == std::vector<float>({0.75f, 0.75f}),
              "double-buffer playback resumes after a refill");
  ok &= check(starved.take_diagnostics().underrun_edge_peak == 0.75f,
              "underrun diagnostics also measure the transition out of silence");
  starved.stop();
  ok &= check(!starved.busy() && !starved.take_completed(completed_index, completed_last),
              "stopping discards pending callbacks");

  classic_sound::DoubleBufferPlayback measured(22050, 1, 1);
  ok &= measured.submit(0, {0.0f, 1.0f}, 1, false);
  ok &= measured.submit(1, {-1.0f, 0.0f}, 1, true);
  double_output.assign(12, 0);
  measured.mix(double_output.data(), 6);
  const auto measurement = measured.take_diagnostics();
  ok &= check(measurement.boundary_frames == 2 &&
                  measurement.boundary_correction_peak == 1.0f &&
                  measurement.source_step_peak == 1.0f &&
                  measurement.large_source_steps == 2,
              "diagnostics measure source steps and cross-buffer interpolation correction");

  classic_sound::DoubleBufferPlayback tail(22050, 1, 1);
  ok &= tail.submit(0, {0, 0, 1}, 1, true);
  double_output.assign(16, 0);
  tail.mix(double_output.data(), 8);
  ok &= check(double_output == std::vector<float>({0, 0, 0, 0, 0, 0, 0, 0,
                                                   0, 0, 0.5f, 0.5f, 1, 1, 1, 1}) &&
                  !tail.busy(),
              "the last buffer drains the streaming interpolation history");

  const std::vector<float> stereo_stream = {
      0.0f, 0.2f, 0.2f, 0.4f, 0.4f, 0.6f, 0.6f, 0.8f,
      -0.5f, -0.7f, -0.3f, -0.5f, -0.1f, -0.3f, 0.1f, -0.1f};
  for (double rate : {11025.0, 22050.0, 44100.0, 48000.0, 96000.0, 192000.0}) {
    classic_sound::DoubleBufferPlayback whole(rate, 1, 1), split(rate, 1, 1);
    ok &= whole.submit(0, stereo_stream, 2, true);
    ok &= split.submit(0, {stereo_stream.begin(), stereo_stream.begin() + 8}, 2, false);
    ok &= split.submit(1, {stereo_stream.begin() + 8, stereo_stream.end()}, 2, true);
    const size_t frames = static_cast<size_t>(std::ceil(8 * 44100.0 / rate));
    std::vector<float> expected(frames * 2), actual(frames * 2);
    whole.mix(expected.data(), frames);
    for (size_t i = 0; i < frames; ++i) split.mix(actual.data() + i * 2, 1);
    ok &= check(std::equal(actual.begin(), actual.end(), expected.begin(),
                           [](float a, float b) { return std::abs(a - b) < 0.00001f; }),
                "double-buffer resampling is independent of buffer and render boundaries");
  }

  for (double rate : {22254.55, 48000.0, 96000.0, 192000.0}) {
    for (size_t gap : {size_t(0), size_t(7)}) {
      classic_sound::DoubleBufferPlayback whole(rate, 1, 1), refilled(rate, 1, 1);
      std::vector<float> signal(100);
      for (size_t i = 0; i < signal.size(); ++i) signal[i] = i / 100.0f;
      ok &= whole.submit(0, signal, 1, true);
      ok &= refilled.submit(0, {signal.begin(), signal.begin() + 10}, 1, false);
      const size_t first_frames = static_cast<size_t>(std::ceil(10 * 44100.0 / rate));
      std::vector<float> expected(first_frames * 2), actual(first_frames * 2);
      whole.mix(expected.data(), first_frames);
      refilled.mix(actual.data(), first_frames);
      ok &= check(actual == expected,
                  "a future refill cannot change samples already sent to the device");
      ok &= check(refilled.take_completed(completed_index, completed_last) &&
                      completed_index == 0 && !completed_last,
                  "a refill can arrive between render callbacks without an underrun");
      std::vector<float> missing(gap * 2, 0.125f);
      if (gap) refilled.mix(missing.data(), gap);
      ok &= check(std::all_of(missing.begin(), missing.end(),
                              [](float value) { return value == 0.125f; }),
                  "a delayed refill leaves other mixer sources untouched");
      ok &= refilled.submit(1, {signal.begin() + 10, signal.end()}, 1, true);
      expected.assign(40, 0);
      actual.assign(40, 0);
      whole.mix(expected.data(), 20);
      refilled.mix(actual.data(), 20);
      ok &= check(actual == expected && refilled.take_diagnostics().underrun_frames == gap,
                  "just-in-time and delayed refills preserve the source resampling phase");
    }
  }

  classic_sound::DoubleBufferPlayback skipped(192000, 1, 1), continuous(192000, 1, 1);
  ok &= continuous.submit(0, {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f}, 1, true);
  ok &= skipped.submit(0, {0.0f}, 1, false);
  ok &= skipped.submit(1, {0.1f}, 1, false);
  double_output.assign(2, 0);
  skipped.mix(double_output.data(), 1);
  ok &= skipped.take_completed(completed_index, completed_last);
  ok &= skipped.take_completed(completed_index, completed_last);
  ok &= skipped.submit(0, {0.2f}, 1, false);
  ok &= skipped.submit(1, {0.3f}, 1, false);
  double_output.assign(2, 0);
  skipped.mix(double_output.data(), 1);
  ok &= check(double_output == std::vector<float>({0, 0}) &&
                  skipped.take_completed(completed_index, completed_last) &&
                  completed_index == 0 &&
                  skipped.take_completed(completed_index, completed_last) &&
                  completed_index == 1,
              "high-rate overshoot safely consumes short refills without reading past them");
  ok &= skipped.submit(0, {0.4f, 0.5f}, 1, true);
  double_output.assign(2, 0);
  skipped.mix(double_output.data(), 1);
  std::vector<float> continuous_output(4, 0);
  continuous.mix(continuous_output.data(), 2);
  ok &= check(double_output[0] == continuous_output[2] &&
                  double_output[1] == continuous_output[3] && !skipped.busy(),
              "high-rate playback retains its source position across skipped refills");

  classic_sound::SoundBaseResampler resampler;
  std::vector<float> converted;
  const std::vector<float> first_block(370, 0.0f);
  const std::vector<float> second_block(370, 1.0f);
  ok &= check(resampler.convert(first_block, 22200.0, converted) && converted.size() == 734 * 2,
              "retain the last SoundBase sample for cross-block interpolation");
  ok &= check(resampler.convert(second_block, 22200.0, converted) &&
                  std::abs(converted[0] - (734.0 * 22200.0 / 44100.0 - 369.0)) < 0.00001 &&
                  converted[0] == converted[1],
              "interpolate the SoundBase boundary in both channels");
  resampler.clear();
  size_t total_frames = 0;
  for (unsigned tick = 0; tick < 600; ++tick) {
    ok &= resampler.convert(first_block, 22200.0, converted);
    total_frames += converted.size() / 2;
  }
  ok &= check(total_frames == 600 * 735 - 1,
              "SoundBase conversion preserves the output rate over successive ticks");

  const std::vector<float> signal = {0.0f, 0.8f, -0.5f, 0.7f, -0.2f, 0.3f, 0.1f, -0.8f};
  for (double rate : {11025.0, 22200.0, 48000.0, 96000.0, 192000.0}) {
    classic_sound::SoundBaseResampler whole, split;
    std::vector<float> expected, actual, part;
    ok &= whole.convert(signal, rate, expected);
    for (float sample : signal) {
      ok &= split.convert(std::span<const float>(&sample, 1), rate, part);
      actual.insert(actual.end(), part.begin(), part.end());
    }
    ok &= check(actual.size() == expected.size() &&
                    std::equal(actual.begin(), actual.end(), expected.begin(),
                               [](float a, float b) { return std::abs(a - b) < 0.00001f; }),
                "SoundBase conversion is independent of chunk boundaries");
  }
  resampler.clear();
  ok &= check(resampler.convert(first_block, 22200.0, converted) && converted.size() == 734 * 2 &&
                  converted[0] == 0.0f,
              "clearing SoundBase resets the interpolation history and phase");

  classic_sound::SoundBaseQueue music;
  constexpr size_t tick_frames = 735;
  const std::vector<float> note(tick_frames * 2, 0.25f);
  std::vector<float> output(tick_frames * 2, 0.125f);
  for (unsigned tick = 0; tick < 7; ++tick) {
    ok &= music.push(note);
    music.mix(output.data(), tick_frames);
  }
  ok &= check(std::all_of(output.begin(), output.end(), [](float v) { return v == 0.125f; }),
              "preroll delays only music, not sound effects");
  ok &= music.push(note);
  output.resize(6 * tick_frames * 2, 0.125f);
  music.mix(output.data(), 6 * tick_frames);
  ok &= check(std::all_of(output.begin(), output.end(), [](float v) { return v == 0.375f; }),
              "music plays continuously through a 100 ms stall in the guest event loop");

  const std::vector<float> next_note(6 * tick_frames * 2, -0.25f);
  ok &= music.push(next_note);
  output.assign(8 * tick_frames * 2, 0.0f);
  music.mix(output.data(), 8 * tick_frames);
  const auto change = output.begin() + 2 * tick_frames * 2;
  ok &= check(std::all_of(output.begin(), change, [](float v) { return v == 0.25f; }) &&
                  std::all_of(change, output.end(), [](float v) { return v == -0.25f; }),
              "catch-up frames follow the buffered frames without dropping or repeating samples");
  ok &= music.push(note);
  output.assign(tick_frames * 2, 0.0f);
  ok &= check(!music.mix(output.data(), tick_frames) &&
                  std::all_of(output.begin(), output.end(), [](float v) { return v == 0.25f; }),
              "draining exactly to a callback boundary does not interrupt arriving music");
  output.assign(tick_frames * 2, 0.0f);
  ok &= check(music.mix(output.data(), tick_frames), "report a real playback underrun");
  ok &= music.push(note);
  ok &= check(!music.mix(output.data(), tick_frames), "report an underrun only once while refilling");
  ok &= check(std::all_of(output.begin(), output.end(), [](float v) { return v == 0.0f; }),
              "after depletion, music waits for preroll rather than stuttering");
  music.clear();
  ok &= music.push(next_note);
  ok &= music.push(note);
  music.mix(output.data(), tick_frames);
  ok &= check(std::all_of(output.begin(), output.end(), [](float v) { return v == 0.0f; }),
              "clearing music discards queued samples before restarting playback");

  const std::vector<float> backlog(16 * tick_frames * 2, -0.5f);
  ok &= check(!music.push(backlog), "an oversized catch-up burst exceeds the latency budget");
  music.mix(output.data(), tick_frames);
  ok &= check(std::all_of(output.begin(), output.end(), [](float v) { return v == -0.5f; }),
              "catch-up overflow discards stale music instead of increasing latency");
  return ok ? 0 : 1;
}
