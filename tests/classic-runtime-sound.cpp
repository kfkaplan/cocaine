#include "classic-runtime-support.h"

int sound_manager_version_callback_test() {
  Bytes memory(0x10000);
  const Bytes code = words({0x598f, 0x203c, 0x000c, 0x0008, 0xa800, 0x201f, 0x4e75});
  std::copy(code.begin(), code.end(), memory.begin() + 0x3000);
  Classic68kMemory bridge;
  bridge.valid = [&](uint32_t address, uint32_t size) {
    return static_cast<uint64_t>(address) + size <= memory.size();
  };
  bridge.read = [&](uint32_t address) { return memory[address]; };
  bridge.write = [&](uint32_t address, uint8_t value) { memory[address] = value; };
  uint32_t result = 0;
  std::string error;
  if (!run_classic68k_callback(0x3000, 0x8000, {}, bridge, result, error) ||
      result != 0x03008000) {
    std::fprintf(stderr, "68k callback SndSoundManagerVersion failed: %s result=0x%08x\n",
                 error.c_str(), result);
    return 1;
  }
  const Bytes new_channel = words({
      0x554f, 0x486d, 0xfff0, 0x3f3c, 5,
      0x2f3c, 0, 0x80, 0x42a7, 0xa807, 0x301f, 0x4e75});
  std::copy(new_channel.begin(), new_channel.end(), memory.begin() + 0x3100);
  if (!run_classic68k_callback(0x3100, 0x8000, {}, bridge, result, error,
                               0, 0, 0x6000) ||
      static_cast<uint16_t>(result) != static_cast<uint16_t>(-4) ||
      r32(memory, 0x5ff0) != 0) {
    std::fprintf(stderr, "68k callback SndNewChannel fallback failed: %s result=0x%08x\n",
                 error.c_str(), result);
    return 1;
  }
  std::puts("68k callback Sound Manager traps passed");
  return 0;
}
int sound_input_test() {
  struct Capture final : classic_sound::InputCapture {
    size_t position = 0;
    int available() override { return 0; }
    int start(classic_sound::InputFormat) override { return 0; }
    int read(std::span<uint8_t> bytes, size_t& count, uint16_t& level) override {
      constexpr uint8_t samples[]{0x10, 0x80, 0xfe, 0xff};
      count = std::min<size_t>(2, 4 - position);
      std::copy_n(samples + position, count, bytes.begin());
      position += count; level = 255;
      return 0;
    }
    int pause(bool) override { return 0; }
    void stop() override {}
  };
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 256); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  Bytes code = words({0, 1});
  std::vector<unsigned> failures;
  auto emit = [&](std::initializer_list<unsigned> list) {
    const Bytes bytes = words(list);
    code.insert(code.end(), bytes.begin(), bytes.end());
  };
  auto fail_if = [&] {
    emit({0x6600});
    failures.push_back(code.size());
    emit({0});
  };
  emit({0x203c, 0x736e, 0x6420, 0xa1ad, 0x2208,
        0x0281, 0, 0x0028, 0x0c81, 0, 0x0028});
  fail_if();
  emit({0x554f, 0x42a7, 0x3f3c, 1, 0x486d, 0xffc0,
        0x203c, 0x0518, 0x0014, 0xa800, 0x4a5f});
  fail_if();
  emit({0x2b6d, 0xffc0, 0xff80,
        0x2b7c, 0, 4, 0xff84, 0x2b7c, 0, 4, 0xff8c,
        0x41ed, 0xffd0, 0x2b48, 0xff90, 0x41fa});
  const unsigned callback_reference = code.size();
  emit({0, 0x2b48, 0xff94, 0x426d, 0xffe0,
        0x554f, 0x486d, 0xff80, 0x3f3c, 0x0100,
        0x203c, 0x0320, 0x0014, 0xa800, 0x4a5f});
  fail_if();
  emit({0x283c, 0x1234, 0x5678, 0x4a6d, 0xffa0, 0x66fa,
        0x0cad, 0x1080, 0xfeff, 0xffd0});
  fail_if();
  emit({0x0c6d, 1, 0xffe0}); fail_if();
  emit({0x0c84, 0x1234, 0x5678}); fail_if();
  emit({0x554f, 0x2f2d, 0xffc0, 0x203c, 0x021c, 0x0014, 0xa800, 0x4a5f});
  fail_if();
  emit({0xa9f4});
  const unsigned failure = code.size();
  emit({0xafff});
  const unsigned callback = code.size();
  emit({0x206f, 4, 0x43ed, 0xff80, 0xb3c8}); fail_if();
  emit({0x3b7c, 1, 0xffe0, 0x7800, 0x4e74, 4});
  w16(code, callback_reference, callback - callback_reference);
  for (unsigned branch : failures) w16(code, branch, failure - branch);
  const int result = run(zero, code, words({8, 1, 0x4e75}), 100000, {}, nullptr,
                         {}, nullptr, {}, nullptr, {},
                         [] { return std::make_unique<Capture>(); });
  if (!result) std::puts("68k SoundDispatch microphone buffer and Pascal completion passed");
  return result;
}
int sound_recording_test() {
  for (unsigned scenario = 0; scenario < 5; ++scenario) {
    const bool supplied = scenario != 2, canceled = scenario == 3, oversized = scenario == 4;
    const size_t sample_count = scenario == 0 ? 79958 : 4;
    Bytes zero(32);
    w32(zero, 0, 128); w32(zero, 4, 256); w32(zero, 8, 16); w32(zero, 12, 32);
    w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
    w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail_if = [&] {
      emit({0x6600}); failures.push_back(code.size()); emit({0});
    };
    if (supplied)
      emit({0x203c, 1, 0x3880, 0xa122, 0x2b48, 0xfff8, 0x2b48, 0xfff4,
            0x2250, 0x22bc, 0x1122, 0x3344});
    else emit({0x42ad, 0xfff8});
    emit({0x554f, 0x42a7, 0x42a7, 0x2f3c, 0x6265, 0x7374, 0x486d, 0xfff8,
          0x203c, 0x0804, 0x0014, 0xa800,
          0x0c5f, canceled ? 0xff80u : oversized ? 0xffceu : 0u});
    fail_if();
    if (supplied) {
      emit({0x222d, 0xfff8, 0xb2ad, 0xfff4}); fail_if();
    }
    const unsigned size = supplied ? 80000 : 42 + sample_count;
    emit({0x206d, 0xfff8, 0xa025, 0x0c80, size >> 16, size & 0xffff}); fail_if();
    emit({0x206d, 0xfff8, 0x2250});
    if (canceled || oversized) {
      emit({0x0c91, 0x1122, 0x3344}); fail_if();
    } else {
      emit({0x0c51, 1}); fail_if();
      emit({0x0c69, 0x8051, 12}); fail_if();
      emit({0x0ca9, 0, 20, 16}); fail_if();
      emit({0x0ca9, unsigned(sample_count >> 16), unsigned(sample_count & 0xffff), 24});
      fail_if();
      if (scenario == 1) {
        emit({0x0c29, 0x80, 46}); fail_if();
      }
      emit({0x554f, 0x486d, 0xfff0, 0x3f3c, 5, 0x2f3c, 0, 0x80, 0x42a7,
            0xa807, 0x4a5f}); fail_if();
      emit({0x206d, 0xfff8, 0x2250, 0x41e9, 20,
            0x3b7c, 81, 0xffe0, 0x426d, 0xffe2, 0x2b48, 0xffe4,
            0x554f, 0x2f2d, 0xfff0, 0x486d, 0xffe0, 0xa804, 0x4a5f});
      fail_if();
    }
    emit({0xa9f4});
    const unsigned failure = code.size();
    emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    bool dialog_called = false, played = false;
    const classic_sound::InputDialog dialog = [&](Bytes& samples, size_t limit) {
      dialog_called = true;
      if (limit != (supplied ? 79958u : 60 * 22050u)) return -50;
      if (canceled) return -128;
      samples.assign(oversized ? limit + 1 : sample_count, 0x90);
      return 0;
    };
    const ClassicSoundManagerOutput output =
        [&](std::span<const uint8_t> bytes, uint32_t channels, uint32_t bits,
            double rate, float, float, bool) -> std::shared_ptr<ClassicSoundPlayback> {
      if (bytes.size() != sample_count || channels != 1 || bits != 8 || rate != 22050 ||
          !std::all_of(bytes.begin(), bytes.end(), [](uint8_t b) { return b == 0x90; }))
        return {};
      played = true;
      return std::make_shared<TestSoundPlayback>();
    };
    if (run(zero, code, words({8, 1, 0x4e75}), 1000, {}, nullptr, {}, nullptr,
            output, nullptr, {}, {}, dialog) != 0 ||
        !dialog_called || played != (!canceled && !oversized)) return 1;
  }
  std::puts("68k recording capacity, format-1 playback, cancellation and overflow checks passed");
  return 0;
}
