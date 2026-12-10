#include "audio/classix_music.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace classix_music {
namespace {

constexpr uint32_t kRate = 44100;
constexpr uint32_t kMaxEvents = 1'000'000;
constexpr size_t kMaxSampleFrames = 16 * 1024 * 1024;
constexpr size_t kMaxTotalSampleFrames = 16 * 1024 * 1024;
constexpr uint32_t kReleaseFrames = 8 * (kRate * 11 / 1000);
constexpr float kMasterGain = 0.3f;
constexpr uint32_t fourcc(char a, char b, char c, char d) {
  return (uint32_t(uint8_t(a)) << 24) | (uint32_t(uint8_t(b)) << 16) |
         (uint32_t(uint8_t(c)) << 8) | uint8_t(d);
}
constexpr uint32_t kInstrumentType = fourcc('I', 'N', 'S', 'T');
constexpr uint32_t kSoundType = fourcc('s', 'n', 'd', ' ');

uint16_t be16(const uint8_t* p) {
  return static_cast<uint16_t>((uint16_t(p[0]) << 8) | p[1]);
}

uint32_t be32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) |
         uint32_t(p[3]);
}

struct Song {
  uint16_t midi_id = 0;
  bool use_program_changes = false;
  std::array<int16_t, 128> remap{};
};

bool parse_song(ResourceView resource, Song& song) {
  if (!resource.data || resource.size < 18) return false;
  song.midi_id = be16(resource.data);
  song.use_program_changes = (resource.data[12] & 0x04) != 0;
  song.remap.fill(-1);
  const int16_t count = static_cast<int16_t>(be16(resource.data + 16));
  if (count < 0 || count > 128 ||
      resource.size < 18 + static_cast<size_t>(count) * 4)
    return false;
  for (int16_t i = 0; i < count; ++i) {
    const uint8_t* entry = resource.data + 18 + static_cast<size_t>(i) * 4;
    const int16_t program = static_cast<int16_t>(be16(entry));
    const int16_t instrument = static_cast<int16_t>(be16(entry + 2));
    if (program >= 0 && program < static_cast<int16_t>(song.remap.size()))
      song.remap[program] = instrument;
  }
  return true;
}

struct Event {
  uint64_t frame = 0;
  uint8_t status = 0;
  uint8_t a = 0;
  uint8_t b = 0;
};

struct RawEvent {
  uint64_t tick = 0;
  uint32_t order = 0;
  uint32_t tempo = 0;
  uint8_t status = 0;
  uint8_t a = 0;
  uint8_t b = 0;
};

bool read_vlq(const uint8_t*& p, const uint8_t* end, uint32_t& value) {
  value = 0;
  for (int i = 0; i < 4; ++i) {
    if (p == end) return false;
    const uint8_t byte = *p++;
    value = (value << 7) | (byte & 0x7f);
    if ((byte & 0x80) == 0) return true;
  }
  return false;
}

bool parse_midi(ResourceView resource, std::vector<Event>& events) {
  if (!resource.data || resource.size < 14 || resource.size > 64 * 1024 * 1024 ||
      std::memcmp(resource.data, "MThd", 4) != 0)
    return false;
  const uint32_t header_size = be32(resource.data + 4);
  if (header_size < 6 || header_size > resource.size - 8) return false;
  const uint16_t format = be16(resource.data + 8);
  const uint16_t track_count = be16(resource.data + 10);
  const uint16_t division = be16(resource.data + 12);
  if (format > 1 || track_count == 0 || (division & 0x8000) != 0 || division == 0)
    return false;

  const uint8_t* file_end = resource.data + resource.size;
  const uint8_t* track = resource.data + 8 + header_size;
  std::vector<RawEvent> raw;
  uint32_t order = 0;
  for (uint16_t track_index = 0; track_index < track_count; ++track_index) {
    if (track > file_end || static_cast<size_t>(file_end - track) < 8 ||
        std::memcmp(track, "MTrk", 4) != 0)
      return false;
    const uint32_t track_size = be32(track + 4);
    if (track_size > static_cast<size_t>(file_end - (track + 8))) return false;
    const uint8_t* p = track + 8;
    const uint8_t* end = p + track_size;
    uint64_t tick = 0;
    uint8_t running_status = 0;
    while (p < end) {
      uint32_t delta;
      if (!read_vlq(p, end, delta) || tick > std::numeric_limits<uint64_t>::max() - delta)
        return false;
      tick += delta;
      if (p == end) return false;

      uint8_t status = *p;
      if (status == 0xff) {
        ++p;
        if (p == end) return false;
        const uint8_t meta_type = *p++;
        uint32_t length;
        if (!read_vlq(p, end, length) || length > static_cast<size_t>(end - p)) return false;
        if (meta_type == 0x51 && length == 3) {
          RawEvent event;
          event.tick = tick;
          event.order = order++;
          event.status = 0xff;
          event.tempo = (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
          raw.push_back(event);
          if (raw.size() > kMaxEvents) return false;
        }
        p += length;
        running_status = 0;
        continue;
      }
      if (status == 0xf0 || status == 0xf7) {
        ++p;
        uint32_t length;
        if (!read_vlq(p, end, length) || length > static_cast<size_t>(end - p)) return false;
        p += length;
        running_status = 0;
        continue;
      }
      if (status & 0x80) {
        ++p;
        if (status < 0xf0)
          running_status = status;
        else
          running_status = 0;
      } else {
        if (running_status == 0) return false;
        status = running_status;
      }
      if (status >= 0xf0) return false;
      const uint8_t kind = status & 0xf0;
      const uint8_t data_count = (kind == 0xc0 || kind == 0xd0) ? 1 : 2;
      if (static_cast<size_t>(end - p) < data_count || (*p & 0x80) != 0 ||
          (data_count == 2 && (p[1] & 0x80) != 0))
        return false;
      const uint8_t a = *p++;
      const uint8_t b = data_count == 2 ? *p++ : 0;
      if (kind == 0x80 || kind == 0x90 || kind == 0xb0 || kind == 0xc0) {
        RawEvent event;
        event.tick = tick;
        event.order = order++;
        event.status = status;
        event.a = a;
        event.b = b;
        raw.push_back(event);
        if (raw.size() > kMaxEvents) return false;
      }
    }
    track = end;
  }

  std::stable_sort(raw.begin(), raw.end(), [](const RawEvent& a, const RawEvent& b) {
    return a.tick < b.tick || (a.tick == b.tick && a.order < b.order);
  });
  events.clear();
  events.reserve(raw.size());
  uint64_t previous_tick = 0;
  double seconds = 0.0;
  uint32_t tempo = 500000;
  for (const RawEvent& event : raw) {
    seconds += static_cast<double>(event.tick - previous_tick) * tempo /
               (static_cast<double>(division) * 1'000'000.0);
    previous_tick = event.tick;
    if (event.status == 0xff) {
      if (event.tempo != 0) tempo = event.tempo;
      continue;
    }
    if (!std::isfinite(seconds) || seconds > 3600.0) return false;
    events.push_back(Event{static_cast<uint64_t>(std::llround(seconds * kRate)), event.status,
                           event.a, event.b});
  }
  return true;
}

struct Sample {
  std::vector<float> pcm;
  double rate = 0;
  uint32_t loop_start = 0;
  uint32_t loop_end = 0;
  uint8_t base = 60;
};

bool parse_sample(ResourceView resource, Sample& sample) {
  if (!resource.data || resource.size < 6) return false;
  const uint16_t format = be16(resource.data);
  size_t p = 2;
  if (format == 1) {
    if (resource.size - p < 2) return false;
    const uint16_t format_count = be16(resource.data + p);
    p += 2;
    if (format_count > (resource.size - p) / 6) return false;
    p += static_cast<size_t>(format_count) * 6;
  } else if (format == 2) {
    p += 2;
  } else {
    return false;
  }
  if (resource.size - p < 2) return false;
  const uint16_t command_count = be16(resource.data + p);
  p += 2;
  if (command_count > (resource.size - p) / 8) return false;
  uint32_t header_offset = 0;
  bool found_header = false;
  for (uint16_t i = 0; i < command_count; ++i, p += 8) {
    if ((be16(resource.data + p) & 0x7fff) == 0x51) {
      header_offset = be32(resource.data + p + 4);
      found_header = true;
    }
  }
  if (!found_header || header_offset > resource.size ||
      resource.size - header_offset < 22)
    return false;
  const uint8_t* header = resource.data + header_offset;
  const uint32_t length = be32(header + 4);
  const uint32_t rate = be32(header + 8);
  const uint8_t encoding = header[20];
  if (encoding != 0 || length == 0 || length > kMaxSampleFrames ||
      length > resource.size - header_offset - 22 || rate == 0)
    return false;
  sample.rate = static_cast<double>(rate) / 65536.0;
  if (!std::isfinite(sample.rate) || sample.rate < 1000.0 || sample.rate > 192000.0)
    return false;
  sample.loop_start = be32(header + 12);
  sample.loop_end = be32(header + 16);
  sample.base = header[21];
  sample.pcm.resize(length);
  const uint8_t* pcm = header + 22;
  for (size_t i = 0; i < length; ++i)
    sample.pcm[i] = (static_cast<int>(pcm[i]) - 128) / 128.0f;
  return true;
}

struct Instrument {
  int16_t sound_id = -1;
  int16_t root = 0;
};

class Renderer final : public classic_sound::MusicRenderer {
 public:
  Renderer(Song song, std::vector<Event> events, std::unordered_map<int16_t, Instrument> instruments,
           std::unordered_map<int16_t, Sample> samples)
      : song_(std::move(song)),
        events_(std::move(events)),
        instruments_(std::move(instruments)),
        samples_(std::move(samples)) {
    for (size_t channel = 0; channel < channel_volume_.size(); ++channel) {
      channel_volume_[channel] = 1.0f;
      programs_[channel] = 0;
    }
    if (!events_.empty()) last_event_frame_ = events_.back().frame;
  }

  void mix(float* output, size_t frames) noexcept override {
    if (!output || ended_) return;
    for (size_t frame = 0; frame < frames; ++frame, ++position_) {
      while (next_event_ < events_.size() && events_[next_event_].frame <= position_)
        handle(events_[next_event_++]);
      float sample = 0.0f;
      for (Voice& voice : voices_) {
        if (!voice.active) continue;
        const Sample& source = *voice.sample;
        const size_t index = static_cast<size_t>(voice.position);
        if (index + 1 >= source.pcm.size()) {
          voice.active = false;
          continue;
        }
        const float fraction = static_cast<float>(voice.position - index);
        const float a = source.pcm[index];
        const float b = source.pcm[index + 1];
        sample += (a + (b - a) * fraction) * voice.gain * voice.envelope;
        voice.position += voice.step;
        if (!voice.releasing && source.loop_end > source.loop_start + 2 &&
            voice.position >= source.loop_end) {
          const double loop_length = source.loop_end - source.loop_start;
          voice.position = source.loop_start +
                           std::fmod(voice.position - source.loop_start, loop_length);
        } else if (voice.releasing) {
          if (voice.release_remaining != 0) {
            --voice.release_remaining;
          } else {
            voice.envelope -= 1.0f / static_cast<float>(kRate * 11 / 1000);
            if (voice.envelope <= 0.0f) voice.active = false;
          }
        }
      }
      const float mixed = std::clamp(sample * kMasterGain, -1.0f, 1.0f);
      output[frame * 2] += mixed;
      output[frame * 2 + 1] += mixed;
      if (next_event_ == events_.size() && position_ > last_event_frame_ + 2ull * kRate) {
        ended_ = true;
        for (Voice& voice : voices_) voice.active = false;
        break;
      }
    }
  }

 private:
  struct Voice {
    const Sample* sample = nullptr;
    double position = 0;
    double step = 0;
    float gain = 0;
    float envelope = 1;
    uint64_t age = 0;
    uint32_t release_remaining = 0;
    uint8_t channel = 0;
    uint8_t note = 0;
    bool active = false;
    bool releasing = false;
  };

  Voice* allocate_voice() noexcept {
    for (Voice& voice : voices_)
      if (!voice.active) return &voice;
    Voice* candidate = nullptr;
    for (Voice& voice : voices_)
      if (voice.releasing && (!candidate || voice.age < candidate->age)) candidate = &voice;
    if (candidate) return candidate;
    for (Voice& voice : voices_)
      if (!candidate || voice.age < candidate->age) candidate = &voice;
    return candidate;
  }

  void note_on(uint8_t channel, uint8_t note, uint8_t velocity) noexcept {
    const int program = song_.use_program_changes ? programs_[channel] : channel;
    const int16_t instrument_id = song_.remap[program];
    const auto instrument = instruments_.find(instrument_id);
    if (instrument == instruments_.end()) return;
    const auto sample = samples_.find(instrument->second.sound_id);
    if (sample == samples_.end() || sample->second.pcm.size() < 2) return;
    Voice* voice = allocate_voice();
    if (!voice) return;
    const Sample& source = sample->second;
    const int base = source.base +
                     (instrument->second.root == 0 ? 0 : instrument->second.root - 60);
    const double step =
        std::pow(2.0, static_cast<double>(static_cast<int>(note) - base) / 12.0) *
        source.rate / kRate;
    if (!std::isfinite(step) || step <= 0.0) return;
    *voice = Voice{&source,
                   0,
                   step,
                   (static_cast<float>(velocity) / 127.0f) * channel_volume_[channel],
                   1.0f,
                   ++age_,
                   0,
                   channel,
                   note,
                   true,
                   false};
  }

  void note_off(uint8_t channel, uint8_t note) noexcept {
    Voice* youngest = nullptr;
    for (Voice& voice : voices_) {
      if (voice.active && !voice.releasing && voice.channel == channel && voice.note == note &&
          (!youngest || voice.age > youngest->age))
        youngest = &voice;
    }
    if (youngest) {
      youngest->releasing = true;
      youngest->release_remaining = kReleaseFrames;
    }
  }

  void release_channel(uint8_t channel) noexcept {
    for (Voice& voice : voices_) {
      if (voice.active && !voice.releasing && voice.channel == channel) {
        voice.releasing = true;
        voice.release_remaining = kReleaseFrames;
      }
    }
  }

  void handle(const Event& event) noexcept {
    const uint8_t channel = event.status & 0x0f;
    switch (event.status & 0xf0) {
      case 0x80:
        note_off(channel, event.a);
        break;
      case 0x90:
        if (event.b == 0)
          note_off(channel, event.a);
        else
          note_on(channel, event.a, event.b);
        break;
      case 0xb0:
        if (event.a == 7)
          channel_volume_[channel] = static_cast<float>(event.b) / 127.0f;
        else if (event.a == 120 || event.a == 123)
          release_channel(channel);
        break;
      case 0xc0:
        programs_[channel] = event.a;
        break;
      default:
        break;
    }
  }

  Song song_;
  std::vector<Event> events_;
  std::unordered_map<int16_t, Instrument> instruments_;
  std::unordered_map<int16_t, Sample> samples_;
  std::array<Voice, 32> voices_{};
  std::array<float, 16> channel_volume_{};
  std::array<uint8_t, 16> programs_{};
  size_t next_event_ = 0;
  uint64_t position_ = 0;
  uint64_t last_event_frame_ = 0;
  uint64_t age_ = 0;
  bool ended_ = false;
};

}  // namespace

std::unique_ptr<classic_sound::MusicRenderer> create_renderer(
    ResourceView song_resource, ResourceView midi_resource, uint16_t midi_id,
    ResourceLookup lookup, void* context) {
  if (!lookup || !midi_resource.data || midi_resource.size < 2) return nullptr;
  Song song;
  std::vector<Event> events;
  if (!parse_song(song_resource, song) || song.midi_id != midi_id ||
      !parse_midi(midi_resource, events))
    return nullptr;

  std::unordered_map<int16_t, Instrument> instruments;
  std::unordered_map<int16_t, Sample> samples;
  size_t total_sample_frames = 0;
  for (int16_t instrument_id : song.remap) {
    if (instrument_id < 0 || instruments.contains(instrument_id)) continue;
    ResourceView instrument_resource;
    if (!lookup(context, kInstrumentType, static_cast<uint16_t>(instrument_id),
                instrument_resource) ||
        !instrument_resource.data || instrument_resource.size < 8)
      continue;
    Instrument instrument{static_cast<int16_t>(be16(instrument_resource.data)),
                          static_cast<int16_t>(be16(instrument_resource.data + 2))};
    instruments.emplace(instrument_id, instrument);
    if (instrument.sound_id < 0 || samples.contains(instrument.sound_id)) continue;
    ResourceView sound_resource;
    Sample sample;
    if (lookup(context, kSoundType, static_cast<uint16_t>(instrument.sound_id), sound_resource) &&
        parse_sample(sound_resource, sample) &&
        sample.pcm.size() <= kMaxTotalSampleFrames - total_sample_frames) {
      total_sample_frames += sample.pcm.size();
      samples.emplace(instrument.sound_id, std::move(sample));
    }
  }
  if (instruments.empty() || samples.empty()) return nullptr;
  return std::make_unique<Renderer>(std::move(song), std::move(events), std::move(instruments),
                                    std::move(samples));
}

}  // namespace classix_music
