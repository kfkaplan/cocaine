#include "classic-runtime-support.h"

int text_width_test() {
  struct WidthDraw : TextQuickDraw {
    std::vector<Bytes> measured;
    bool text_width(const ClassicTextStyle& style, std::span<const uint8_t> text,
                    int16_t& width) override {
      if (style.font != 4 || style.size != 12) return false;
      measured.emplace_back(text.begin(), text.end());
      width = text.empty() ? 0 : 0x1357;
      return true;
    }
  };
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  for (bool callable : {false, true}) {
    for (unsigned scenario = 0; scenario < 4; ++scenario) {
      Bytes code = words({0, 1});
      std::vector<unsigned> failures;
      auto emit = [&](std::initializer_list<unsigned> list) {
        const Bytes bytes = words(list);
        code.insert(code.end(), bytes.begin(), bytes.end());
      };
      auto check = [&] { emit({0x6600, 0}); failures.push_back(code.size() - 2); };
      emit({0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
            0x3f3c, 4, 0xa887, 0x3f3c, 12, 0xa88a, 0x2e0f,
            0x23fc, 0x0041, 0x0042, 0x0010, 0x1000,
            0x23fc, 0x4300, 0, 0x0010, 0x1004});
      if (scenario == 0) {
        for (unsigned offset = 0; offset < 300; offset += 4)
          emit({0x23fc, 0x4141, 0x4141, 0x0010, 0x1300 + offset});
      }
      auto measure = [&](uint32_t pointer, uint16_t first, uint16_t count) {
        emit({0x558f, 0x2f3c, pointer >> 16, pointer & 0xffff,
              0x3f3c, first, 0x3f3c, count});
        if (callable) emit({0x303c, 0xa886, 0xa746, 0x4e90});
        else emit({0xa886});
      };
      if (scenario == 0) {
        measure(0x00101003, 0xfffe, 4);
        emit({0x301f, 0x0c40, 0x1357}); check();
        emit({0xbfc7}); check();
        measure(0, 0, 0);
        emit({0x301f, 0x4a40}); check();
        measure(0x00101300, 0, 300);
        emit({0x301f, 0x0c40, 0x1357}); check();
        emit({0xbfc7}); check();
      } else if (scenario == 1) {
        measure(0x00101000, 0, 0xffff);
      } else if (scenario == 2) {
        measure(0xfffffff0, 0x20, 1);
      } else {
        measure(0, 0, 1);
      }
      emit({0xa9f4});
      const unsigned failure = code.size();
      emit({0xafff});
      for (unsigned branch : failures) w16(code, branch, failure - branch);
      WidthDraw qd;
      const int status = run(zero, code, {}, 5000, {}, nullptr, {}, nullptr, {}, &qd);
      if (status != (scenario ? 126 : 0) ||
          (scenario && !qd.measured.empty()) ||
          (!scenario && (qd.measured.size() != 3 ||
            qd.measured[0] != Bytes{'A', 0, 'B', 'C'} || !qd.measured[1].empty() ||
            qd.measured[2] != Bytes(300, 'A')))) {
        std::fprintf(stderr, "68k TextWidth failed: callable=%d scenario=%u status=%d\n",
                     callable, scenario, status);
        return 1;
      }
    }
  }
  return 0;
}

int monochrome_bitmap_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  struct BitmapDraw : TextQuickDraw {
    unsigned selections = 0, draws = 0;
    bool select_monochrome_surface(uint16_t w, uint16_t h, uint16_t row) override {
      ++selections;
      return w == 13 && h == 3 && row == 4;
    }
    bool draw_shape(ClassicShape, ClassicRectOperation, const std::array<int16_t, 4>&,
                    const std::array<int16_t, 2>&, const ClassicClip& clip,
                    int16_t, int16_t, int16_t, bool, const std::array<uint16_t, 3>&,
                    const std::array<uint16_t, 3>&, const std::array<uint8_t, 8>&,
                    const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                    std::span<uint8_t> pixels) override {
      ++draws;
      if (clip != ClassicClip{{0, 0, 3, 13}} || pixels.size() != 12) return false;
      pixels[0] = 0xa5;
      return true;
    }
  };
  for (unsigned scenario = 0; scenario < 13; ++scenario) {
    Bytes code = words({0, 1, 0x486d, 0xffc0, 0xa86e,
                        0x706c, 0xa11e, 0x2848, 0x2f0c, 0xa86f});
    auto emit = [&](std::initializer_list<unsigned> list) {
      const auto bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    if (scenario == 1 || scenario == 10)
      emit({0x700c, 0xa122, 0x2448, 0x2652}); // NewHandle -> A2, pixels -> A3
    else if (scenario == 2)
      emit({0x4fef, 0xfff4, 0x264f});
    else if (scenario == 3)
      emit({0x47ed, 0xff80});
    else
      emit({0x700c, 0xa11e, 0x2648});
    emit({0x294b, 2, 0x397c, 4, 6, 0x42ac, 8, 0x297c, 3, 13, 12,
          0x42ac, 16, 0x297c, 3, 13, 20,
          0x23fc, 0, 0, 0, 0x4800, 0x23fc, 3, 13, 0, 0x4804});
    if (scenario == 4) emit({0x397c, 1, 6});
    if (scenario == 5) emit({0x397c, 0x8004, 6});
    if (scenario == 6) emit({0x397c, 33, 14});
    if (scenario == 7) emit({0x42ac, 2});
    if (scenario == 8) emit({0x204b, 0xa01f});
    if (scenario == 9) emit({0x294b, 2, 0x397c, 4, 12});
    if (scenario == 10) emit({0x204a, 0xa023});
    if (scenario == 11) emit({0x426c, 6});
    if (scenario == 12) emit({0x2f0c, 0xa87d});
    emit({0x4878, 0x4800, 0xa8a2});
    if (scenario < 4)
      emit({0x0c13, 0x00a5, 0x6602, 0xa9f4, 0xafff});
    BitmapDraw qd;
    const int result = run(zero, code, {}, 500, {}, nullptr, {}, nullptr, {}, &qd);
    if (result != (scenario < 4 ? 0 : 126) ||
        qd.draws != (scenario < 4 ? 1u : 0u) ||
        qd.selections != (scenario < 4 ? 1u : 0u)) {
      std::fprintf(stderr, "68k monochrome bitmap validation failed: scenario=%u result=%d\n",
                   scenario, result);
      return 1;
    }
  }
  std::puts("68k monochrome bitmap routing, live storage and validation passed");
  return 0;
}
int port_size_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  struct PortDraw : TextQuickDraw {
    std::vector<ClassicClip> clips;
    std::vector<std::array<int16_t, 2>> origins;
    bool set_origin(int16_t h, int16_t v) override {
      origins.push_back({h, v}); return true;
    }
    bool draw_shape(ClassicShape, ClassicRectOperation, const std::array<int16_t, 4>&,
                    const std::array<int16_t, 2>&, const ClassicClip& clip,
                    int16_t, int16_t, int16_t, bool, const std::array<uint16_t, 3>&,
                    const std::array<uint16_t, 3>&, const std::array<uint8_t, 8>&,
                    const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                    std::span<uint8_t>) override {
      clips.push_back(clip); return true;
    }
  };
  for (unsigned scenario = 0; scenario < 5; ++scenario) for (bool callable : {false, true}) {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail = [&](unsigned branch = 0x6600) {
      emit({branch}); failures.push_back(code.size()); emit({0});
    };
    emit({0x2b4f, 0xfff8, 0x486d, 0xffc0, 0xa86e});
    if (scenario == 0) {
      emit({0x706c, 0xa11e, 0x2848, 0x2f0c, 0xa86f});
    } else if (scenario == 1) {
      emit({0x486d, 0xffe0, 0xa874, 0x286d, 0xffe0,
            0x3f3c, 30, 0x3f3c, 40, 0xa878});
    } else if (scenario == 2) {
      emit({0xa8fe, 0xa912,
            0x23fc, 30, 40, 0, 0x4800, 0x23fc, 130, 240, 0, 0x4804,
            0x11fc, 0, 0x4810,
            0x598f, 0x42a7, 0x4878, 0x4800, 0x4878, 0x4810,
            0x3f3c, 0x0100, 0x4267, 0x2f3c, 0xffff, 0xffff, 0x4267,
            0x42a7, 0xa913, 0x285f, 0x2f0c, 0xa873});
    } else if (scenario == 3) {
      emit({0x23fc, 40, 30, 0, 0x4810, 0x23fc, 140, 130, 0, 0x4814,
            0x558f, 0x4878, 0x4800, 0x3f3c, 8, 0x4878, 0x4810,
            0x42a7, 0x42a7, 0x42a7, 0x203c, 0x0016, 0, 0xab1d,
            0x301f, 0x4a40}); fail();
      emit({0x2878, 0x4800, 0x2f0c, 0xa873});
    } else {
      emit({0xa8fe, 0xa912, 0x4878, 0x4800, 0xa910,
            0x2878, 0x4800, 0x2f0c, 0xa873});
    }
    const unsigned top = scenario == 1 || scenario == 3 ? 40 : 0;
    const unsigned left = scenario == 1 || scenario == 3 ? 30 : 0;
    emit({0x23fc, top + 5, left + 5, 0, 0x4820,
          0x23fc, top + 60, left + 70, 0, 0x4824,
          0x4878, 0x4820, 0xa87b,
          0x226c, 24, 0x2251, 0x2829, 2, 0x2a29, 6});
    emit({0x3f3c, 20, 0x3f3c, 15});
    if (callable) emit({0x303c, 0xa876, 0xa746, 0x4e90});
    else emit({0xa876});
    emit({0xbfed, 0xfff8}); fail();
    emit({0x0c6c, top, 16}); fail();
    emit({0x0c6c, left, 18}); fail();
    emit({0x0c6c, top + 15, 20}); fail();
    emit({0x0c6c, left + 20, 22}); fail();
    emit({0xb8a9, 2}); fail();
    emit({0xbaa9, 6}); fail();
    emit({0x226c, 28, 0x2251,
          0x0ca9, top + 5, left + 5, 2}); fail();
    emit({0x0ca9, top + 60, left + 70, 6}); fail();
    if (scenario == 2) {
      emit({0x226c, 118, 0x2251, 0x0ca9, 30, 40, 2}); fail();
      emit({0x0ca9, 130, 240, 6}); fail();
    }
    if (scenario != 0) {
      emit({0x4878, 0x4820, 0xa8a2});
      emit({0x3f3c, 70, 0x3f3c, 60, 0xa876, 0x4878, 0x4820, 0xa8a2});
      emit({0x4267, 0x3f3c, 15, 0xa876, 0x4878, 0x4820, 0xa8a2});
      if (scenario == 1 || scenario == 4) {
        emit({0x3f3c, 50, 0x3f3c, 60, 0xa878,
              0x0c6c, 60, 16}); fail();
        emit({0x0c6c, 50, 18}); fail();
        emit({0x0c6c, 75, 20}); fail();
        emit({0x0c6c, 50, 22}); fail();
        emit({0x226c, 24, 0x2251, 0x0ca9, 60, 50, 2}); fail();
        emit({0x0ca9, 540, 690, 6}); fail();
        emit({0x4878, 0x4820, 0xa8a2});
      }
    } else {
      emit({0x3f3c, 0xffff, 0x3f3c, 0xfffe, 0xa876,
            0x0c6c, 0xfffe, 20}); fail();
      emit({0x0c6c, 0xffff, 22}); fail();
    }
    emit({0xa9f4});
    const unsigned failure = code.size(); emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    PortDraw qd;
    if (run(zero, code, {}, 1500, {}, nullptr, {}, nullptr, {},
            scenario ? &qd : nullptr) != 0) {
      std::fprintf(stderr, "68k PortSize record test failed: scenario=%u callable=%d\n",
                   scenario, callable);
      return 1;
    }
    const ClassicClip expected = {scenario == 2
        ? std::array<int16_t, 4>{35, 45, 45, 60}
        : std::array<int16_t, 4>{5, 5, 15, 20}};
    const ClassicClip grown = {scenario == 2
        ? std::array<int16_t, 4>{35, 45, 90, 110}
        : std::array<int16_t, 4>{5, 5, 60, 70}};
    const size_t expected_draws = scenario == 1 || scenario == 4 ? 4 : 3;
    if (scenario && (qd.clips.size() != expected_draws || qd.clips[0] != expected ||
                     qd.clips[1] != grown || !qd.clips[2].empty() ||
                     (expected_draws == 4 && !qd.clips[3].empty()))) {
      std::fprintf(stderr, "68k PortSize bridge clip failed: scenario=%u\n", scenario);
      return 1;
    }
    if ((scenario == 1 || scenario == 4) &&
        (qd.origins.empty() || qd.origins.back() != std::array<int16_t, 2>{50, 60})) {
      std::fprintf(stderr, "68k PortSize origin synchronization failed: scenario=%u\n", scenario);
      return 1;
    }
  }
  const Bytes unmanaged = words({0, 1, 0x486d, 0xffc0, 0xa86e,
      0x23fc, 40, 30, 0, 0x4810, 0x23fc, 0x1234, 0x5678, 0, 0x4818,
      0x23fc, 0x9abc, 0xdef0, 0, 0x481c, 0x4878, 0x4800, 0xa873,
      0x3f3c, 20, 0x3f3c, 15, 0xa876,
      0x0cb8, 55, 50, 0x4814, 0x6616,
      0x0cb8, 0x1234, 0x5678, 0x4818, 0x660c,
      0x0cb8, 0x9abc, 0xdef0, 0x481c, 0x6602, 0xa9f4, 0xafff});
  if (run(zero, unmanaged, {}, 200) != 0) return 1;
  const Bytes invalid = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x42a7, 0xa873,
                               0x3f3c, 20, 0x3f3c, 15, 0xa876});
  if (run(zero, invalid, {}, 200) != 126 ||
      run(zero, words({0, 1, 0x2e7c, 0, 1, 0xa876}), {}, 100) != 126)
    return 1;
  std::puts("68k PortSize managed-port and drawing clips passed");
  return 0;
}
int pixel_pattern_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  Bytes pixpat(103);
  w16(pixpat, 0, 1); w32(pixpat, 2, 28); w32(pixpat, 6, 78);
  w16(pixpat, 32, 0x8001); w16(pixpat, 38, 1); w16(pixpat, 40, 2);
  w16(pixpat, 60, 4); w16(pixpat, 62, 1); w16(pixpat, 64, 4);
  w32(pixpat, 70, 79); pixpat[78] = 0x0f;
  w16(pixpat, 85, 1); w16(pixpat, 87, 0); w16(pixpat, 89, 0xffff);
  w16(pixpat, 95, 15); w16(pixpat, 101, 0xffff);
  Bytes mono(28); mono[20] = 0xa5;
  for (bool callable : {false, true}) {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail = [&](unsigned branch = 0x6600) {
      emit({branch}); failures.push_back(code.size()); emit({0});
    };
    auto get = [&](unsigned id) {
      emit({0x598f, 0x3f3c, id});
      if (callable) emit({0x303c, 0xaa0c, 0xa746, 0x4e90});
      else emit({0xaa0c});
    };
    emit({0x2b4f, 0xfff8});
    get(129); emit({0x201f, 0x4a80}); fail();
    emit({0x0c78, 0xff40, 0x0a60}); fail();
    get(128); emit({0x245f, 0x200a}); fail(0x6700);
    emit({0x204a, 0xa023, 0x0c80, 0xffff, 0xff90}); fail();
    emit({0x204a, 0x203c, 0, 8, 0xa024, 0x0c80, 0xffff, 0xff90}); fail();
    emit({0x204a, 0xa02b, 0x0c80, 0xffff, 0xff90}); fail();
    emit({0x2052, 0x0c50, 1}); fail();
    emit({0x2268, 2, 0x2009}); fail(0x6700);
    emit({0x2251, 0x0c69, 4, 32}); fail();
    emit({0x2669, 42, 0x200b}); fail(0x6700);
    emit({0x2653, 0x0c6b, 1, 6}); fail();
    emit({0x206a, 0, 0x2268, 6, 0x2251, 0x0c11, 0x000f}); fail();
    emit({0x2f0a, 0xaa08});
    get(130); emit({0x245f, 0x200a}); fail(0x6700);
    emit({0x2052, 0x4a50}); fail();
    emit({0x0c28, 0x00a5, 20}); fail();
    emit({0x4aa8, 2}); fail();
    emit({0x2f0a, 0xaa08, 0xbfed, 0xfff8}); fail();
    emit({0xa9f4});
    const unsigned failure = code.size(); emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    TextQuickDraw qd;
    if (run(zero, code, {}, 1000, {{0x70706174, 128, pixpat},
                                    {0x70706174, 130, mono}},
            nullptr, {}, nullptr, {}, &qd) != 0) {
      std::fprintf(stderr, "68k GetPixPat lifecycle test failed: callable=%d\n", callable);
      return 1;
    }
  }
  struct PatternQuickDraw : TextQuickDraw {
    Bytes pattern;
    ClassicClip region;
    bool fill_color_region(const ClassicClip& rectangles, const ClassicClip&,
                           std::span<const uint8_t> data, int16_t, int16_t, int16_t, bool,
                           const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                           const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                           std::span<uint8_t>) override {
      region = rectangles;
      pattern.assign(data.begin(), data.end());
      return true;
    }
  };
  for (bool callable : {false, true}) {
    Bytes code = words({0, 1});
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    emit({0x486d, 0xffc0, 0xa86e, 0x706c, 0xa11e, 0x2848, 0x2f0c, 0xaa00,
          0x598f, 0xa8d8, 0x265f, 0x2f0b,
          0x3f3c, 10, 0x3f3c, 20, 0x3f3c, 30, 0x3f3c, 40, 0xa8de,
          0x598f, 0xa8d8, 0x245f, 0x2f0a,
          0x3f3c, 20, 0x3f3c, 30, 0x3f3c, 40, 0x3f3c, 50, 0xa8de,
          0x2f0b, 0x2f0a, 0x2f0b, 0xa8e5, 0x2f0a, 0xa8d9,
          0x598f, 0x3f3c, 128, 0xaa0c, 0x245f, 0x2b4f, 0xfff8,
          0x2f0b, 0x2f0a});
    if (callable) emit({0x303c, 0xaa12, 0xa746, 0x4e90});
    else emit({0xaa12});
    emit({0xbfed, 0xfff8, 0x660e, 0x2f0a, 0xaa08, 0x2f0b, 0xa8d9,
          0x2f0c, 0xaa02, 0xa9f4, 0xafff});
    PatternQuickDraw qd;
    if (run(zero, code, {}, 1000, {{0x70706174, 128, pixpat}},
            nullptr, {}, nullptr, {}, &qd) != 0 ||
        qd.region != ClassicClip{{20, 10, 30, 30}, {30, 10, 40, 40}, {40, 20, 50, 40}} ||
        qd.pattern.size() != pixpat.size() || r32(qd.pattern, 2) != 28 ||
        r32(qd.pattern, 6) != 78 || r32(qd.pattern, 70) != 79 ||
        qd.pattern[78] != 0x0f) {
      std::fprintf(stderr, "68k FillCRgn pattern test failed: callable=%d\n", callable);
      return 1;
    }
  }
  {
    const Bytes invalid_pattern = words({0, 1, 0x486d, 0xffc0, 0xa86e,
        0x706c, 0xa11e, 0x2848, 0x2f0c, 0xaa00, 0x598f, 0xa8d8, 0x265f,
        0x598f, 0x3f3c, 128, 0xaa0c, 0x245f, 0x2052, 0x42a8, 2,
        0x2f0b, 0x2f0a, 0xaa12, 0xa9f4});
    PatternQuickDraw qd;
    if (run(zero, invalid_pattern, {}, 1000, {{0x70706174, 128, pixpat}},
            nullptr, {}, nullptr, {}, &qd) != 126 || !qd.pattern.empty()) {
      std::fprintf(stderr, "68k FillCRgn accepted a damaged pixel pattern\n");
      return 1;
    }
  }
  auto truncated = pixpat; truncated.pop_back();
  auto overlapping = pixpat; w32(overlapping, 70, 78);
  auto invalid_depth = pixpat; w16(invalid_depth, 60, 3);
  auto unsupported_type = pixpat; w16(unsupported_type, 0, 2);
  for (const Bytes& invalid : {truncated, Bytes(10), overlapping, invalid_depth, unsupported_type}) {
    const Bytes code = words({0, 1, 0x598f, 0x3f3c, 128, 0xaa0c, 0xa9f4});
    if (run(zero, code, {}, 200, {{0x70706174, 128, invalid}}) != 126) return 1;
  }
  struct SystemPatterns : TextQuickDraw {
    Bytes pattern;
    bool system_resource(uint32_t type, int16_t id, std::vector<uint8_t>& out,
                         bool& found) override {
      found = type == 0x70706174 && id == 128;
      out = found ? pattern : Bytes{};
      return true;
    }
  } qd;
  qd.pattern = mono;
  const Bytes system_code = words({0, 1, 0x598f, 0x3f3c, 128, 0xaa0c, 0x245f,
      0x200a, 0x670e, 0x2052, 0x0c28, 0x00a5, 20, 0x6604, 0x2f0a, 0xaa08,
      0xa9f4, 0xafff});
  if (run(zero, system_code, {}, 200, {}, nullptr, {}, nullptr, {}, &qd) != 0) return 1;
  for (unsigned trap : {0xaa0au, 0xaa0bu}) {
    const Bytes code = words({0, 1, 0x598f, 0x3f3c, 128, 0xaa0c, trap, 0xa9f4});
    if (run(zero, code, {}, 200, {{0x70706174, 128, pixpat}}) != 126) return 1;
  }
  std::puts("68k GetPixPat resource and disposal tests passed");
  return 0;
}
