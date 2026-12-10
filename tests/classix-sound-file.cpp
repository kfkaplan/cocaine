#include "audio/classic_sound_file.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
bool check(bool value, const char* message) {
  if (!value) std::fprintf(stderr, "FAIL %s\n", message);
  return value;
}
void put16(std::vector<uint8_t>& b, size_t at, uint16_t value) {
  b[at] = value >> 8;
  b[at + 1] = value;
}
void put32(std::vector<uint8_t>& b, size_t at, uint32_t value) {
  put16(b, at, value >> 16);
  put16(b, at + 2, value);
}
std::vector<uint8_t> resource() {
  std::vector<uint8_t> b(40);
  put16(b, 0, 2);
  put16(b, 4, 1);
  put16(b, 6, 0x8051);
  put32(b, 10, 14);
  put32(b, 18, 4);
  put32(b, 22, 22050u << 16);
  b[36] = 0;
  b[37] = 128;
  b[38] = 192;
  b[39] = 255;
  return b;
}
std::vector<uint8_t> aiff(bool aifc = false, const char* compression = "NONE") {
  const size_t comm_size = aifc ? 24 : 18;
  const size_t ssnd = 20 + comm_size;
  std::vector<uint8_t> b(ssnd + 26);
  std::memcpy(b.data(), "FORM", 4);
  put32(b, 4, b.size() - 8);
  std::memcpy(b.data() + 8, aifc ? "AIFC" : "AIFF", 4);
  std::memcpy(b.data() + 12, "COMM", 4);
  put32(b, 16, comm_size);
  put16(b, 20, 2);
  put32(b, 22, 2);
  put16(b, 26, 16);
  // 44100 encoded as an IEEE 80-bit extended value.
  put16(b, 28, 0x400e);
  put32(b, 30, 0xac440000);
  if (aifc) std::memcpy(b.data() + 38, compression, 4);
  std::memcpy(b.data() + ssnd, "SSND", 4);
  put32(b, ssnd + 4, 17);
  put32(b, ssnd + 8, 1);
  const uint8_t samples[] = {0x80, 0x00, 0x40, 0x00};
  std::memcpy(b.data() + ssnd + 17, samples, 4);
  std::memcpy(b.data() + ssnd + 21, samples, 4);
  return b;
}
}  // namespace

int main() {
  using namespace classic_sound;
  bool ok = true;
  FileSound sound;
  auto snd = resource();
  ok &= check(decode_file_sound(snd, true, sound) == 0 && sound.channels == 1 &&
                  sound.rate == 22050 && sound.samples == std::vector<float>(
                      {-1, 0, 0.5f, 127.0f / 128}),
              "format-2 snd uses resource-relative bufferCmd, not a guest pointer");
  auto format1 = snd;
  format1.insert(format1.begin() + 4, 6, 0);
  put16(format1, 0, 1);
  put16(format1, 2, 1);
  put16(format1, 4, 5);
  put32(format1, 16, 20);
  ok &= check(decode_file_sound(format1, true, sound) == 0,
              "format-1 sampled-synth modifier locates the command list");
  auto extended = snd;
  extended.insert(extended.begin() + 36, 42, 0);
  put32(extended, 18, 2);
  extended[34] = 0xff;
  put32(extended, 36, 1);
  put16(extended, 62, 16);
  extended[78] = 0x80;
  extended[79] = 0;
  extended[80] = 0x40;
  extended[81] = 0;
  ok &= check(decode_file_sound(extended, true, sound) == 0 &&
                  sound.samples == std::vector<float>({-1, 0.5f}),
              "extended snd headers decode numFrames and big-endian stereo samples");
  auto bad = snd;
  put32(bad, 10, UINT32_MAX);
  ok &= check(decode_file_sound(bad, true, sound) == -206, "reject a wrapped header offset");
  bad = snd;
  bad[34] = 0xfe;
  ok &= check(decode_file_sound(bad, true, sound) == -223,
              "compressed resources fail explicitly instead of producing silence");
  for (size_t size = 0; size < snd.size(); ++size)
    ok &= check(decode_file_sound(std::span(snd).first(size), true, sound) == -206,
                "reject truncated snd metadata or sample payload");
  auto file = aiff();
  ok &= check(decode_file_sound(file, false, sound) == 0 && sound.channels == 2 &&
                  sound.rate == 44100 &&
                  sound.samples == std::vector<float>({-1, 0.5f, -1, 0.5f}),
              "AIFF decodes stereo signed PCM and honors the SSND byte offset");
  for (size_t size = 0; size < file.size(); ++size)
    ok &= check(decode_file_sound(std::span(file).first(size), false, sound) == -208,
                "reject truncated FORM and chunks before reading them");
  file = aiff(true, "sowt");
  ok &= check(decode_file_sound(file, false, sound) == 0 &&
                  sound.samples[0] == 128.0f / 32768 && sound.samples[1] == 64.0f / 32768,
              "AIFF-C sowt uses little-endian samples");
  file = aiff();
  put16(file, 20, 1);
  put16(file, 26, 8);
  ok &= check(decode_file_sound(file, false, sound) == 0 &&
                  sound.samples == std::vector<float>({-1, 0}),
              "AIFF 8-bit PCM is signed, unlike standard snd samples");
  file = aiff(true, "ima4");
  ok &= check(decode_file_sound(file, false, sound) == -223,
              "unsupported AIFF-C codecs return siInvalidCompression");
  file = aiff();
  put32(file, 42, UINT32_MAX);
  ok &= check(decode_file_sound(file, false, sound) == -208, "reject an oversized SSND chunk");
  file = aiff();
  file[28] = 0x7f;
  file[29] = 0xff;
  ok &= check(decode_file_sound(file, false, sound) == -208, "reject a nonfinite extended rate");

  sound = {std::vector<float>(44100 * 2, 0.5f), 1, 44100};
  ok &= check(select_file_sound(sound, 0, 32768, 65536) == 0 &&
                  sound.samples.size() == 22050,
              "AudioSelection fixed-point seconds select frames");
  ok &= check(select_file_sound(sound, 7, 0, 1) == -50 &&
                  select_file_sound(sound, 0, 65536, 32768) == -50,
              "reject unsupported units and reversed selections");
  FilePlayback playback({{0, 1}, 1, 22050}, 1, 0.5f);
  float output[8]{};
  playback.mix(output, 1);
  ok &= check(playback.toggle_pause(), "pause an active file play");
  playback.mix(output + 2, 2);
  ok &= check(output[2] == 0 && output[4] == 0 && playback.busy() && playback.paused(),
              "pausing neither consumes nor mixes samples");
  ok &= check(playback.toggle_pause(), "resume a paused file play");
  playback.mix(output + 2, 3);
  ok &= check(!playback.busy() && output[2] == 0.5f && output[3] == 0.25f &&
                  output[4] == 1 && output[5] == 0.5f && !playback.toggle_pause(),
              "linear resampling and stereo gains complete at the consumed frame");
  FilePlayback nearest({{0, 1}, 1, 22050}, 1, 1, false);
  float unfiltered[8]{};
  nearest.mix(unfiltered, 4);
  ok &= check(unfiltered[0] == 0 && unfiltered[2] == 0 &&
                  unfiltered[4] == 1 && unfiltered[6] == 1,
              "initNoInterp uses the current sample without interpolation");
  FilePlayback long_play({std::vector<float>(7 * 44100, 0.25f), 1, 44100}, 1, 1);
  std::vector<float> mixed(7 * 44100 * 2);
  long_play.mix(mixed.data(), 7 * 44100);
  ok &= check(!long_play.busy() && long_play.current_time() == 7 * 65536 &&
                  std::all_of(mixed.begin(), mixed.end(), [](float v) { return v == 0.25f; }),
              "long file play never truncates the beginning to fit the effects ring");
  FilePlayback first({{1, 1}, 1, 44100}, 1, 1);
  FilePlayback second({{0.25f, 0.5f}, 1, 44100}, 1, 1);
  first.stop();
  float independent[4]{};
  first.mix(independent, 2);
  second.mix(independent, 2);
  ok &= check(independent[0] == 0.25f && independent[2] == 0.5f,
              "stopping one channel leaves another channel's audio intact");
  return ok ? 0 : 1;
}
