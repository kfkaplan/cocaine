#include "audio/classic_sound_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace classic_sound {
namespace {
constexpr size_t kMaxBytes = 16 * 1024 * 1024;
constexpr int32_t kBadFormat = -206, kBadFileFormat = -208, kCompression = -223;

uint16_t be16(std::span<const uint8_t> b, size_t at) {
  return uint16_t(b[at]) << 8 | b[at + 1];
}
uint32_t be32(std::span<const uint8_t> b, size_t at) {
  return uint32_t(be16(b, at)) << 16 | be16(b, at + 2);
}
bool tag(std::span<const uint8_t> b, size_t at, const char* text) {
  return std::memcmp(b.data() + at, text, 4) == 0;
}

int32_t pcm(std::span<const uint8_t> bytes, uint32_t channels, uint32_t bits,
            double rate, bool signed8, bool little, FileSound& out, int32_t malformed) {
  if ((channels != 1 && channels != 2) || !std::isfinite(rate) ||
      rate < 1000 || rate > 192000 || bytes.empty())
    return malformed;
  if (bits != 8 && bits != 16) return kCompression;
  if (bytes.size() > kMaxBytes) return -207;
  if (bytes.size() % (channels * (bits / 8))) return malformed;
  FileSound result;
  result.channels = channels;
  result.rate = rate;
  result.samples.resize(bytes.size() / (bits / 8));
  for (size_t i = 0; i < result.samples.size(); ++i) {
    if (bits == 8) {
      const int sample = signed8 ? static_cast<int8_t>(bytes[i]) : int(bytes[i]) - 128;
      result.samples[i] = sample / 128.0f;
    } else {
      const uint16_t value = little ? uint16_t(bytes[i * 2 + 1]) << 8 | bytes[i * 2]
                                    : be16(bytes, i * 2);
      result.samples[i] = static_cast<int16_t>(value) / 32768.0f;
    }
  }
  out = std::move(result);
  return 0;
}

int32_t resource_sound(std::span<const uint8_t> b, FileSound& sound) {
  if (b.size() < 6) return kBadFormat;
  const uint16_t format = be16(b, 0);
  size_t commands = 4;
  if (format == 1) {
    const size_t modifiers = be16(b, 2);
    if (modifiers > (b.size() - 6) / 6) return kBadFormat;
    commands += modifiers * 6;
    for (size_t i = 0; i < modifiers; ++i)
      if (be16(b, 4 + i * 6) != 5) return kBadFormat;
  } else if (format != 2) {
    return kBadFormat;
  }
  const size_t count = be16(b, commands);
  if (count != 1 || b.size() - commands - 2 < 8) return kBadFormat;
  commands += 2;
  // On-disk snd resources use dataOffsetFlag and a resource-relative header.
  if (be16(b, commands) != 0x8051 && be16(b, commands) != 0x8050) return kBadFormat;
  const size_t header = be32(b, commands + 4);
  if (header < commands + 8 || header > b.size() || b.size() - header < 22)
    return kBadFormat;
  b = b.subspan(header);
  if (be32(b, 0) != 0) return kBadFormat;
  uint32_t channels = 1, bits = 8;
  uint64_t length = be32(b, 4);
  size_t offset = 22;
  if (b[20] == 0xff) {
    if (b.size() < 64) return kBadFormat;
    channels = be32(b, 4);
    bits = be16(b, 48);
    if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16))
      return kCompression;
    length = uint64_t(be32(b, 22)) * channels * (bits / 8);
    offset = 64;
  } else if (b[20] == 0xfe) {
    return kCompression;
  } else if (b[20] != 0) {
    return kBadFormat;
  }
  if (length > b.size() - offset) return kBadFormat;
  return pcm(b.subspan(offset, static_cast<size_t>(length)), channels, bits,
             be32(b, 8) / 65536.0, false, false, sound, kBadFormat);
}

int32_t aiff_sound(std::span<const uint8_t> b, FileSound& sound) {
  if (b.size() < 12 || !tag(b, 0, "FORM") ||
      (!tag(b, 8, "AIFF") && !tag(b, 8, "AIFC")))
    return kBadFileFormat;
  const bool aifc = tag(b, 8, "AIFC");
  const uint64_t end = uint64_t(be32(b, 4)) + 8;
  if (end < 12 || end > b.size()) return kBadFileFormat;
  b = b.first(static_cast<size_t>(end));
  std::span<const uint8_t> comm, data;
  for (size_t at = 12; at < b.size();) {
    if (b.size() - at < 8) return kBadFileFormat;
    const size_t size = be32(b, at + 4);
    if (size > b.size() - at - 8) return kBadFileFormat;
    auto chunk = b.subspan(at + 8, size);
    if (tag(b, at, "COMM")) {
      if (!comm.empty() || size < (aifc ? 22u : 18u)) return kBadFileFormat;
      comm = chunk;
    } else if (tag(b, at, "SSND")) {
      if (!data.empty() || size < 8) return kBadFileFormat;
      data = chunk;
    }
    at += 8 + size;
    if (size & 1) {
      if (at == b.size()) return kBadFileFormat;
      ++at;
    }
  }
  if (comm.empty() || data.empty()) return kBadFileFormat;
  bool little = false, signed8 = true;
  if (aifc) {
    little = tag(comm, 18, "sowt");
    signed8 = !tag(comm, 18, "raw ");
    if (!little && signed8 && !tag(comm, 18, "NONE") && !tag(comm, 18, "twos"))
      return kCompression;
  }
  const uint16_t exponent = be16(comm, 8);
  const uint64_t mantissa = uint64_t(be32(comm, 10)) << 32 | be32(comm, 14);
  if ((exponent & 0x8000) || exponent == 0 || exponent == 0x7fff ||
      !(mantissa & (uint64_t(1) << 63))) return kBadFileFormat;
  const double rate = std::ldexp(static_cast<double>(mantissa), int(exponent) - 16383 - 63);
  const uint32_t channels = be16(comm, 0), bits = be16(comm, 6);
  if ((channels != 1 && channels != 2) || !std::isfinite(rate) ||
      rate < 1000 || rate > 192000) return kBadFileFormat;
  if (bits != 8 && bits != 16) return kCompression;
  const uint64_t length = uint64_t(be32(comm, 2)) * channels * (bits / 8);
  const size_t offset = be32(data, 0);
  if (offset > data.size() - 8 || length > data.size() - 8 - offset)
    return kBadFileFormat;
  return pcm(data.subspan(8 + offset, static_cast<size_t>(length)), channels, bits, rate,
             signed8, little, sound, kBadFileFormat);
}

uint32_t fixed_time(double frames, double rate) {
  return static_cast<uint32_t>(std::min<double>(UINT32_MAX, frames * 65536.0 / rate));
}
}  // namespace

int32_t decode_file_sound(std::span<const uint8_t> bytes, bool resource, FileSound& sound) {
  return resource ? resource_sound(bytes, sound) : aiff_sound(bytes, sound);
}

int32_t select_file_sound(FileSound& sound, uint32_t unit, uint32_t start, uint32_t end) {
  if (unit == 0xffff) return 0;
  if (unit != 0 || start >= end || sound.channels == 0 || sound.rate <= 0) return -50;
  const size_t frames = sound.samples.size() / sound.channels;
  const double first = std::floor(start * sound.rate / 65536.0);
  const double last = std::floor(end * sound.rate / 65536.0);
  if (first >= frames || last > frames || first >= last) return -50;
  const size_t begin = static_cast<size_t>(first) * sound.channels;
  const size_t finish = static_cast<size_t>(last) * sound.channels;
  sound.samples = std::vector<float>(sound.samples.begin() + begin, sound.samples.begin() + finish);
  sound.start_time += fixed_time(first, sound.rate);
  return 0;
}

FilePlayback::FilePlayback(FileSound sound, float left, float right, bool interpolate)
    : sound_(std::move(sound)), left_(left), right_(right), interpolate_(interpolate) {}

void FilePlayback::mix(float* stereo, size_t frames) noexcept {
  std::lock_guard lock(mutex_);
  if (paused_) return;
  const size_t count = sound_.samples.size() / sound_.channels;
  for (size_t i = 0; i < frames && position_ < count; ++i) {
    const size_t first = static_cast<size_t>(position_);
    const size_t next = std::min(first + 1, count - 1);
    const float fraction = interpolate_ ? static_cast<float>(position_ - first) : 0;
    for (size_t channel = 0; channel < 2; ++channel) {
      const size_t c = sound_.channels == 1 ? 0 : channel;
      const float a = sound_.samples[first * sound_.channels + c];
      const float b = sound_.samples[next * sound_.channels + c];
      stereo[i * 2 + channel] += (a + (b - a) * fraction) * (channel ? right_ : left_);
    }
    position_ = std::min<double>(count, position_ + sound_.rate / 44100.0);
  }
}

bool FilePlayback::busy() const {
  std::lock_guard lock(mutex_);
  return position_ < sound_.samples.size() / sound_.channels;
}
bool FilePlayback::paused() const {
  std::lock_guard lock(mutex_);
  return paused_;
}
bool FilePlayback::toggle_pause() {
  std::lock_guard lock(mutex_);
  if (position_ >= sound_.samples.size() / sound_.channels) return false;
  paused_ = !paused_;
  return true;
}
void FilePlayback::stop() {
  std::lock_guard lock(mutex_);
  position_ = sound_.samples.size() / sound_.channels;
  paused_ = false;
}
void FilePlayback::set_gain(float left, float right) {
  std::lock_guard lock(mutex_);
  left_ = left;
  right_ = right;
}
uint32_t FilePlayback::start_time() const {
  return sound_.start_time;
}
uint32_t FilePlayback::current_time() const {
  std::lock_guard lock(mutex_);
  return std::min<uint64_t>(UINT32_MAX,
      uint64_t(sound_.start_time) + fixed_time(position_, sound_.rate));
}
uint32_t FilePlayback::end_time() const {
  return std::min<uint64_t>(UINT32_MAX, uint64_t(sound_.start_time) +
      fixed_time(sound_.samples.size() / sound_.channels, sound_.rate));
}
}  // namespace classic_sound
