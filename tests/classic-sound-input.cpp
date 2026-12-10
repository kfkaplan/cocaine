#include "kernel/classic_sound_input.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <deque>

namespace {
struct Source {
  std::deque<std::vector<uint8_t>> chunks;
  int start_error = 0;
  unsigned starts = 0, stops = 0;
  bool paused = false;
};
struct FakeInput final : classic_sound::InputCapture {
  explicit FakeInput(Source& source) : source(source) {}
  Source& source;
  int available() override { return 0; }
  int start(classic_sound::InputFormat) override { ++source.starts; return source.start_error; }
  int read(std::span<uint8_t> bytes, size_t& count, uint16_t& level) override {
    count = 0; level = 123;
    if (!source.chunks.empty()) {
      count = std::min(bytes.size(), source.chunks.front().size());
      std::copy_n(source.chunks.front().begin(), count, bytes.begin());
      source.chunks.pop_front();
    }
    return 0;
  }
  int pause(bool value) override { source.paused = value; return 0; }
  void stop() override { ++source.stops; }
};
struct Fixture {
  static constexpr uint32_t stack = 0xf000, pb = 0x2000, data = 0x3000, ref = 0x4000;
  Source source;
  std::vector<uint8_t> memory = std::vector<uint8_t>(65536);
  ClassicSoundInput input{memory, [this] { return std::make_unique<FakeInput>(source); }};
  uint16_t r16(uint32_t p) { return uint16_t(memory[p]) << 8 | memory[p + 1]; }
  uint32_t r32(uint32_t p) { return uint32_t(r16(p)) << 16 | r16(p + 2); }
  void w16(uint32_t p, uint16_t n) { memory[p] = n >> 8; memory[p + 1] = n; }
  void w32(uint32_t p, uint32_t n) { w16(p, n >> 16); w16(p + 2, n); }
  int call(uint32_t selector) {
    uint32_t popped = 0;
    assert(input.dispatch(selector, stack, popped));
    assert(popped == (selector >> 24) * 2);
    return int16_t(r16(stack + popped));
  }
  void open() {
    w32(stack, ref); w16(stack + 4, 1); w32(stack + 6, 0);
    assert(call(0x05180014) == 0);
    assert(r32(ref) != 0 && source.starts == 0);
  }
  void parameter(uint32_t count, uint32_t callback = 0) {
    w32(pb, r32(ref)); w32(pb + 4, count); w32(pb + 8, 0);
    w32(pb + 12, count); w32(pb + 16, data); w32(pb + 20, callback);
  }
  int record(bool asynchronous = true) {
    w16(stack, asynchronous ? 0x0100 : 0); w32(stack + 2, pb);
    return call(0x03200014);
  }
  void status() {
    for (unsigned i = 0; i < 6; ++i) w32(stack + i * 4, 0x5000 + i * 4);
    w32(stack + 24, r32(ref));
    assert(call(0x0e340014) == 0);
  }
};
}

int main() {
  {
    Fixture f;
    f.open(); f.parameter(4, 0x6000);
    assert(f.record() == 0 && f.r16(f.pb + 32) == 1);
    f.source.chunks.push_back({0x00, 0x7f});
    f.status();
    assert(f.r32(0x5008) == 2 && f.r32(0x500c) == 4);
    assert(f.r16(0x5010) == 123 && f.r16(0x5014) == 1);
    assert(f.memory[f.data] == 0x00 && f.memory[f.data + 1] == 0x7f);
    f.source.chunks.push_back({0x80, 0xff});
    f.input.poll();
    assert(f.r32(f.pb + 4) == 4 && f.r16(f.pb + 32) == 0);
    assert(f.memory[f.data + 2] == 0x80 && f.memory[f.data + 3] == 0xff);
    uint32_t procedure = 0, parameter = 0;
    assert(f.input.take_completion(procedure, parameter));
    assert(procedure == 0x6000 && parameter == f.pb);
    assert(!f.input.take_completion(procedure, parameter));
    f.status();
    assert(f.r16(0x5014) == 0 && f.source.stops == 1);
  }
  {
    Fixture f;
    f.open(); f.parameter(8, 0x6000); assert(f.record() == 0);
    f.source.chunks.push_back({1, 2});
    f.input.poll();
    f.w32(f.stack, f.r32(f.ref));
    assert(f.call(0x02280014) == 0 && f.source.paused);
    f.source.chunks.push_back({3, 4});
    f.status();
    assert(f.r16(0x5014) == uint16_t(-1) && f.r32(0x5008) == 2);
    f.w32(f.stack, f.r32(f.ref));
    assert(f.call(0x022c0014) == 0 && !f.source.paused);
    f.input.poll();
    f.w32(f.stack, f.r32(f.ref));
    assert(f.call(0x02300014) == 0);
    assert(f.r32(f.pb + 4) == 4 && f.r16(f.pb + 32) == 0);
    uint32_t procedure = 0, parameter = 0;
    assert(f.input.take_completion(procedure, parameter) && parameter == f.pb);
    assert(f.call(0x021c0014) == 0);
    assert(f.call(0x02300014) == -229);
  }
  {
    Fixture f;
    f.open(); f.parameter(3); f.source.chunks.push_back({4, 5, 6});
    assert(f.record(false) == 0 && f.r32(f.pb + 4) == 3);
    assert(f.memory[f.data] == 4 && f.memory[f.data + 2] == 6);
    uint32_t procedure = 0, parameter = 0;
    assert(!f.input.take_completion(procedure, parameter));
  }
  {
    Fixture f;
    f.open(); f.parameter(4); f.source.start_error = -54;
    assert(f.record() == -54 && int16_t(f.r16(f.pb + 32)) == -54);
    assert(f.memory[f.data] == 0 && f.r32(f.pb + 4) == 4);
  }
  {
    Fixture f;
    f.open(); f.parameter(4); f.w32(f.pb + 16, 65534);
    assert(f.record() == -50 && f.source.starts == 0);
    f.parameter(4); f.w32(f.pb + 24, 0x6000);
    assert(f.record() == -4 && f.source.starts == 0);
    f.w32(f.pb + 24, 0); f.w32(f.pb + 16, 0);
    assert(f.record(false) == -222);
  }
  {
    Fixture f;
    f.open(); f.parameter(0); f.w32(f.pb + 16, 0);
    assert(f.record() == 0);
    f.source.chunks.push_back({1, 2, 3});
    f.status();
    assert(f.r32(0x5008) == 3 && f.r16(0x5010) == 123);
    f.w32(f.stack, f.r32(f.ref)); assert(f.call(0x02300014) == 0);
    assert(f.r32(f.pb + 4) == 3);
  }
  {
    Fixture f;
    f.open(); f.parameter(0);
    f.w32(f.pb + 8, 1); f.w32(f.pb + 12, 23);
    f.source.chunks.push_back(std::vector<uint8_t>(23, 0x91));
    assert(f.record(false) == 0);
    assert(f.r32(f.pb + 4) == 23 && f.r32(f.pb + 8) == 1);
  }
  std::puts("Classic microphone PCM, status, callbacks, pause/stop, and error checks passed");
}
