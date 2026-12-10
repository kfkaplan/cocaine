#include "audio/classix_music.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

namespace {

bool check(bool condition, const char* message) {
  if (!condition) std::fprintf(stderr, "FAIL %s\n", message);
  return condition;
}

void put16(std::vector<uint8_t>& data, size_t offset, uint16_t value) {
  data[offset] = static_cast<uint8_t>(value >> 8);
  data[offset + 1] = static_cast<uint8_t>(value);
}

void put32(std::vector<uint8_t>& data, size_t offset, uint32_t value) {
  data[offset] = static_cast<uint8_t>(value >> 24);
  data[offset + 1] = static_cast<uint8_t>(value >> 16);
  data[offset + 2] = static_cast<uint8_t>(value >> 8);
  data[offset + 3] = static_cast<uint8_t>(value);
}

uint32_t fourcc(char a, char b, char c, char d) {
  return (uint32_t(uint8_t(a)) << 24) | (uint32_t(uint8_t(b)) << 16) |
         (uint32_t(uint8_t(c)) << 8) | uint8_t(d);
}

using Key = std::pair<uint32_t, uint16_t>;
using Resources = std::map<Key, std::vector<uint8_t>>;

bool lookup(void* context, uint32_t type, uint16_t id, classix_music::ResourceView& result) {
  auto& resources = *static_cast<Resources*>(context);
  const auto found = resources.find({type, id});
  if (found == resources.end()) return false;
  result = {found->second.data(), found->second.size()};
  return true;
}

std::vector<uint8_t> make_song() {
  std::vector<uint8_t> song(22);
  put16(song, 0, 7);
  put16(song, 16, 1);
  put16(song, 18, 0);
  put16(song, 20, 1);
  return song;
}

std::vector<uint8_t> make_midi() {
  const uint8_t bytes[] = {
      'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 96,
      'M', 'T', 'r', 'k', 0, 0, 0, 12,
      0, 0x90, 60, 127,
      96, 0x80, 60, 0,
      0, 0xff, 0x2f, 0};
  return {std::begin(bytes), std::end(bytes)};
}

std::vector<uint8_t> make_instrument() {
  std::vector<uint8_t> instrument(8);
  put16(instrument, 0, 10);
  put16(instrument, 2, 60);
  return instrument;
}

std::vector<uint8_t> make_sound() {
  constexpr size_t header = 14;
  constexpr size_t sample_count = 4096;
  std::vector<uint8_t> sound(header + 22 + sample_count);
  put16(sound, 0, 2);
  put16(sound, 2, 0);
  put16(sound, 4, 1);
  put16(sound, 6, 0x8051);
  put32(sound, 10, header);
  put32(sound, header + 4, sample_count);
  put32(sound, header + 8, 22254u << 16);
  put32(sound, header + 12, 0);
  put32(sound, header + 16, sample_count);
  sound[header + 20] = 0;
  sound[header + 21] = 60;
  for (size_t i = 0; i < sample_count; ++i) {
    const double phase = 2.0 * 3.141592653589793 * i / 64.0;
    sound[header + 22 + i] = static_cast<uint8_t>(128 + std::sin(phase) * 100);
  }
  return sound;
}

}  // namespace

int main() {
  bool ok = true;
  Resources resources;
  resources[{fourcc('I', 'N', 'S', 'T'), 1}] = make_instrument();
  resources[{fourcc('s', 'n', 'd', ' '), 10}] = make_sound();
  const auto song = make_song();
  const auto midi = make_midi();
  auto renderer = classix_music::create_renderer(
      {song.data(), song.size()}, {midi.data(), midi.size()}, 7, lookup, &resources);
  ok &= check(renderer != nullptr, "create renderer from SONG, MIDI, INST, and snd resources");

  std::vector<float> output(44100 * 2);
  if (renderer) renderer->mix(output.data(), output.size() / 2);
  bool audible = false;
  for (float sample : output)
    if (std::abs(sample) > 0.001f) {
      audible = true;
      break;
    }
  ok &= check(audible, "render MIDI note from the mapped sample");

  auto malformed = midi;
  malformed[0] = 'X';
  auto rejected = classix_music::create_renderer(
      {song.data(), song.size()}, {malformed.data(), malformed.size()}, 7, lookup, &resources);
  ok &= check(rejected == nullptr, "reject malformed MIDI data");
  return ok ? 0 : 1;
}
