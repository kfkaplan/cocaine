#include "classic-runtime-support.h"

static int font_lock_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  const std::vector<Extra> resources = {
      {0x464f4e54, 1, {0x12, 0x34, 0x56, 0x78}},
      {0x4e464e54, 2, {0xab, 0xcd, 0xef, 0x01}},
      {0x54455354, 3, {1, 2, 3, 4}},
      {0x73666e74, 4, {1, 2, 3, 4}, 1},
  };
  for (bool callable : {false, true}) {
    for (unsigned scenario = 0; scenario < 5; ++scenario) {
      Bytes code = words({0, 1});
      std::vector<unsigned> failures;
      auto emit = [&](std::initializer_list<unsigned> list) {
        const Bytes bytes = words(list);
        code.insert(code.end(), bytes.begin(), bytes.end());
      };
      auto check = [&](bool equal = true) {
        emit({equal ? 0x6600u : 0x6700u, 0});
        failures.push_back(code.size() - 2);
      };
      auto font_lock = [&](unsigned value) {
        emit({0x3f3c, value});
        if (callable) emit({0x303c, 0xa903, 0xa746, 0x4e90});
        else emit({0xa903});
      };
      auto purge = [&] { emit({0x203c, 0xffff, 0xffff, 0xa04d}); };
      if (scenario == 0) {
        emit({0x598f, 0x2f3c, 0x464f, 0x4e54, 0x3f3c, 1, 0xa9a0, 0x245f,
              0x598f, 0x2f3c, 0x4e46, 0x4e54, 0x3f3c, 2, 0xa9a0, 0x265f,
              0x2e0f, 0x11fc, 0x0085, 0x0903, 0x21ca, 0x099a});
        font_lock(0x0100);
        emit({0x204a, 0xa069, 0x0c00, 0x0020}); check();
        emit({0x0c38, 0x0085, 0x0903}); check();
        emit({0x21cb, 0x099a});
        font_lock(0x0001); // The high byte is the Pascal Boolean.
        emit({0x204b, 0xa069, 0x0c00, 0x0060}); check();
        emit({0x0c38, 0x00c5, 0x0903}); check();
        purge();
        emit({0x4a92}); check(false);
        emit({0x4a93}); check();
        font_lock(0);
        emit({0x4a93}); check();
        font_lock(0x0100);
        emit({0x2053, 0x0c90, 0xabcd, 0xef01}); check();
        emit({0x204b, 0xa069, 0x0c00, 0x0020}); check();
        emit({0x0c38, 0x0085, 0x0903}); check();
        emit({0x21ca, 0x099a});
        font_lock(0);
        purge();
        emit({0x4a92}); check();
        emit({0x4a93}); check(false);
        emit({0xbfc7}); check();
        emit({0xa9f4});
      } else {
        if (scenario == 1) {
          emit({0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 3, 0xa9a0, 0x245f,
                0x21ca, 0x099a});
        } else if (scenario == 2) {
          emit({0x598f, 0x2f3c, 0x464f, 0x4e54, 0x3f3c, 1, 0xa9a0, 0x245f,
                0x21ca, 0x099a, 0x4292});
        } else if (scenario == 4) {
          emit({0x3f3c, 0, 0xa99b, 0x598f, 0x2f3c, 0x7366, 0x6e74,
                0x3f3c, 4, 0xa9a0, 0x245f, 0x21ca, 0x099a});
        }
        font_lock(0x0100);
        emit({0xa9f4});
      }
      const unsigned failure = code.size();
      emit({0xafff});
      for (unsigned branch : failures) w16(code, branch, failure - branch);
      const int status = run(zero, code, {}, 2000, resources);
      if (status != (scenario ? 126 : 0)) {
        std::fprintf(stderr, "68k SetFontLock failed: callable=%d scenario=%u status=%d\n",
                     callable, scenario, status);
        return 1;
      }
    }
  }
  return 0;
}

int text_width_test() {
  if (font_lock_test() != 0) return 1;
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
  struct EraseDraw : TextQuickDraw {
    uint16_t stride = 0;
    unsigned calls = 0;
    bool select_monochrome_surface(uint16_t w, uint16_t h, uint16_t row) override {
      stride = row;
      return w == 20 && h == 3 && row == 4;
    }
    bool draw_shape(ClassicShape shape, ClassicRectOperation operation,
                    const std::array<int16_t, 4>& rect, const std::array<int16_t, 2>&,
                    const ClassicClip& clip, int16_t, int16_t, int16_t, bool visible,
                    const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                    const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>& back,
                    const std::array<uint8_t, 8>&, std::span<uint8_t> pixels) override {
      ++calls;
      if (shape != ClassicShape::Rectangle || operation != ClassicRectOperation::Erase ||
          pixels.size() != 12 || !visible) return false;
      for (const auto& r : clip)
        for (int y = std::max<int>(r[0], rect[0]); y < std::min<int>(r[2], rect[2]); ++y)
          for (int x = std::max<int>(r[1], rect[1]); x < std::min<int>(r[3], rect[3]); ++x) {
            const uint8_t mask = 0x80 >> (x & 7);
            auto& byte = pixels[size_t(y) * stride + x / 8];
            byte = back[y & 7] & mask ? byte | mask : byte & ~mask;
          }
      return true;
    }
  };
  for (unsigned scenario = 0; scenario < 5; ++scenario) {
    const unsigned allocation = scenario == 2 ? 12 : scenario == 3 ? 6 : 7;
    Bytes code = words({0, 1, 0x486d, 0xffc0, 0xa86e,
                        0x706c, 0xa11e, 0x2848, 0x2f0c, 0xa86f});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const auto bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    emit({0x7000 | allocation, 0xa11e, 0x2648});
    for (unsigned i = 0; i < allocation; ++i) emit({0x177c, 0x55, i});
    emit({0x294b, 2, 0x397c, scenario == 2 ? 4u : 2u, 6,
          0x42ac, 8, 0x297c, 3, 20, 12,
          0x42ac, 16, 0x297c, 3, 20, 20,
          0x297c, 0xff00, 0xff00, 32, 0x297c, 0xff00, 0xff00, 36,
          0x23fc, 0, 0, 0, 0x4800, 0x23fc, 3, 20, 0, 0x4804});
    if (scenario == 1) {
      emit({0x23fc, 0, 16, 0, 0x4810, 0x23fc, 2, 20, 0, 0x4814,
            0x4878, 0x4810, 0xa87b});
    }
    emit({0x4878, 0x4800, scenario == 4 ? 0xa8a2u : 0xa8a3u});
    if (scenario < 3) {
      const Bytes expected = scenario == 0 ? Bytes{0xff, 0xff, 0, 0, 0xff, 0xff, 0xf5} :
                             scenario == 1 ? Bytes{0x55, 0x55, 0xf5, 0x55, 0x05, 0x55, 0x55} :
                             Bytes{0xff, 0xff, 0xf5, 0x55, 0, 0, 0x05, 0x55,
                                   0xff, 0xff, 0xf5, 0x55};
      for (unsigned i = 0; i < expected.size(); ++i) {
        emit({0x0c2b, expected[i], i, 0x6600, 0});
        failures.push_back(code.size() - 2);
      }
    }
    emit({0xa9f4});
    const unsigned failure = code.size();
    emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    EraseDraw qd;
    const int result = run(zero, code, {}, 1000, {}, nullptr, {}, nullptr, {}, &qd);
    const unsigned calls = scenario == 0 ? 3 : scenario == 1 ? 2 : scenario == 2 ? 1 : 0;
    if (result != (scenario < 3 ? 0 : 126) || qd.calls != calls) {
      std::fprintf(stderr, "68k overlapping bitmap erase failed: scenario=%u result=%d calls=%u\n",
                   scenario, result, qd.calls);
      return 1;
    }
  }
  struct OverlapTextDraw : TextQuickDraw {
    unsigned calls = 0;
    bool select_monochrome_surface(uint16_t w, uint16_t h, uint16_t row) override {
      return w == 20 && h == 3 && row == 4;
    }
    bool render(const ClassicTextStyle& style, std::array<int16_t, 2>& point,
                const ClassicClip& clip, std::span<uint8_t> pixels) {
      ++calls;
      if (style.font != 4 || style.size != 24 || style.face != 2 || pixels.size() != 12)
        return false;
      for (const auto& r : clip)
        if (r[0] <= 0 && r[2] > 0 && r[1] <= 16 && r[3] > 16) {
          if (style.mode == 1) pixels[2] |= 0x80;
          else pixels[2] &= 0x7f;
        }
      point[1] += 5;
      return true;
    }
    bool draw_string(const ClassicTextStyle& style, std::span<const uint8_t>,
                     std::array<int16_t, 2>& point, const ClassicClip& clip,
                     const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                     std::span<uint8_t> pixels) override {
      return render(style, point, clip, pixels);
    }
    bool draw_buffer(const ClassicTextStyle& style, std::span<const uint8_t>,
                     std::array<int16_t, 2>& point, const ClassicClip& clip,
                     const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                     std::span<uint8_t> pixels) override {
      return render(style, point, clip, pixels);
    }
  };
  for (unsigned scenario = 0; scenario < 8; ++scenario) {
    const unsigned allocation = scenario == 4 || scenario == 7 ? 6 : 7;
    const unsigned mode = scenario == 1 ? 1 : scenario == 3 ? 0 : 3;
    const unsigned initial = mode == 1 ? 0 : 0xff;
    Bytes code = words({0, 1, 0x486d, 0xffc0, 0xa86e,
                        0x706c, 0xa11e, 0x2848, 0x2f0c, 0xa86f});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const auto bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    emit({0x7000 | allocation, 0xa11e, 0x2648});
    for (unsigned i = 0; i < allocation; ++i) emit({0x177c, initial, i});
    emit({0x294b, 2, 0x397c, 2, 6, 0x42ac, 8, 0x297c, 3, 20, 12,
          0x42ac, 16, 0x297c, 3, 20, 20,
          0x3f3c, 24, 0xa88a, 0x3f3c, 4, 0xa887,
          0x3f3c, 2, 0xa888, 0x3f3c, mode, 0xa889,
          0x3f3c, 1, 0x3f3c, 2, 0xa893, 0x31fc, 0x0141, 0x4820});
    if (scenario == 2)
      emit({0x23fc, 0, 0, 0, 0x4810, 0x23fc, 3, 16, 0, 0x4814,
            0x4878, 0x4810, 0xa87b});
    if (scenario == 5) emit({0xa896});
    if (scenario == 7) {
      for (const auto& check : std::array<std::array<unsigned, 2>, 3>{{
               {74, 24}, {68, 4}, {72, 3}}}) {
        emit({0x0c6c, check[1], check[0], 0x6600, 0});
        failures.push_back(code.size() - 2);
      }
    } else if (scenario == 6) emit({0x4878, 0x4821, 0x4267, 0x3f3c, 1, 0xa885});
    else emit({0x4878, 0x4820, 0xa884});
    if (scenario != 3 && scenario != 4 && scenario != 7) {
      const unsigned expected = scenario == 1 ? 0x80 :
                                scenario == 2 || scenario == 5 ? 0xff : 0x7f;
      emit({0x0c2b, expected, 2, 0x6600, 0});
      failures.push_back(code.size() - 2);
      emit({0x0c6c, 6, 50, 0x6600, 0});
      failures.push_back(code.size() - 2);
    }
    emit({0xa9f4});
    const unsigned failure = code.size();
    emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    OverlapTextDraw qd;
    const int result = run(zero, code, {}, 1000, {}, nullptr, {}, nullptr, {}, &qd);
    if (result != (scenario == 3 || scenario == 4 ? 126 : 0) ||
        qd.calls != (scenario == 3 || scenario == 4 || scenario == 7 ? 0u : 1u)) {
      std::fprintf(stderr, "68k overlapping bitmap text failed: scenario=%u result=%d calls=%u\n",
                   scenario, result, qd.calls);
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
  for (bool color : {false, true}) for (bool callable : {false, true}) {
    Bytes code = words({0, 1, 0x486d, 0xffc0, 0xa86e});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail = [&] {
      emit({0x6600}); failures.push_back(code.size()); emit({0});
    };
    emit({0x706c, 0xa11e, 0x2848, 0x2f0c, color ? 0xaa00u : 0xa86fu,
          0x2f0c, 0xa873});
    emit({0x3f3c, 20, 0x3f3c, 30, 0xa878,
          0x3f3c, 40, 0x3f3c, 50, 0xa876,
          0x2b4f, 0xfff8, 0x3f3c, 10, 0x3f3c, 20});
    if (callable) emit({0x303c, 0xa877, 0xa746, 0x4e90});
    else emit({0xa877});
    emit({0xbfed, 0xfff8}); fail();
    emit({0x0cac, 30, 20, 16}); fail();
    emit({0x0cac, 80, 60, 20}); fail();
    if (color) emit({0x206c, 2, 0x2050});
    else emit({0x41ec, 2});
    emit({0x0ca8, 10, 10, 6}); fail();
    emit({0x0ca8, 490, 650, 10}); fail();
    emit({0x21fc, 30, 20, 0x4800, 0x4878, 0x4800, 0xa870,
          0x0cb8, 20, 10, 0x4800}); fail();
    if (!color) {
      emit({0x21fc, 0, 0x4a00, 0x4800, 0x31fc, 2, 0x4804,
            0x21fc, 12, 13, 0x4806, 0x21fc, 20, 29, 0x480a,
            0x4878, 0x4800});
      if (callable) emit({0x303c, 0xa875, 0xa746, 0x4e90});
      else emit({0xa875});
      emit({0x0cac, 0, 0x4a00, 2}); fail();
      emit({0x0c6c, 2, 6}); fail();
      emit({0x0cac, 12, 13, 8}); fail();
      emit({0x0cac, 20, 29, 12}); fail();
      emit({0x0cac, 30, 20, 16}); fail();
      emit({0x0cac, 80, 60, 20}); fail();
    }
    emit({0x2f0c, color ? 0xaa02u : 0xa87du});
    emit({0xa9f4});
    for (unsigned branch : failures) {
      w16(code, branch, code.size() - branch);
      emit({0xafff});
    }
    TextQuickDraw qd;
    if (run(zero, code, {}, 1000, {}, nullptr, {}, nullptr, {}, &qd) != 0) {
      std::fprintf(stderr, "68k MovePortTo failed: color=%d callable=%d\n", color, callable);
      return 1;
    }
  }
  std::puts("68k PortSize and MovePortTo geometry passed");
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
    ClassicPixelPattern components;
    std::vector<std::array<uint16_t, 3>> colors;
    std::vector<std::array<Bytes, 2>> installed;
    bool set_pixel_patterns(std::span<const uint8_t> pen,
                            std::span<const uint8_t> background) override {
      installed.push_back({Bytes(pen.begin(), pen.end()), Bytes(background.begin(), background.end())});
      return true;
    }
    bool make_pixel_pattern(const std::array<uint16_t, 3>* color,
                            ClassicPixelPattern& out) override {
      out = components;
      out.record[1] = color ? 2 : 1;
      if (color) colors.push_back(*color);
      else out.pixels.clear();
      return true;
    }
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
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail = [&](unsigned branch = 0x6600) {
      emit({branch}); failures.push_back(code.size()); emit({0});
    };
    auto trap = [&](unsigned op) {
      if (callable) emit({0x303c, op, 0xa746, 0x4e90});
      else emit({op});
    };
    emit({0x486d, 0xffc0, 0xa86e, 0x2b4f, 0xfff8, 0x598f});
    trap(0xaa07);
    emit({0x245f, 0x200a}); fail(0x6700);
    emit({0x2052, 0x0c50, 1}); fail();
    emit({0x2268, 6, 0x2009}); fail(0x6700);
    emit({0x2049, 0xa025, 0x4a80}); fail();
    emit({0x31fc, 0x1234, 0x4800, 0x31fc, 0x5678, 0x4802,
          0x31fc, 0x9abc, 0x4804, 0x2f0a, 0x4878, 0x4800});
    trap(0xaa0d);
    emit({0x2052, 0x0c50, 2}); fail();
    emit({0x2268, 6, 0x2049, 0xa025, 0x0c80, 0, 1}); fail();
    emit({0x598f});
    trap(0xaa07);
    emit({0x265f, 0x2f0a, 0x2f0b});
    trap(0xaa09);
    emit({0x2053, 0x0c50, 2}); fail();
    emit({0xbfed, 0xfff8}); fail();
    emit({0x2f0a});
    trap(0xaa08);
    emit({0x2f0b});
    trap(0xaa08);
    emit({0xbfed, 0xfff8}); fail();
    emit({0xa9f4});
    const unsigned failure = code.size(); emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    PatternQuickDraw qd;
    qd.components.record.assign(pixpat.begin(), pixpat.begin() + 28);
    qd.components.map.assign(pixpat.begin() + 28, pixpat.begin() + 78);
    qd.components.pixels.assign(1, pixpat[78]);
    qd.components.table.assign(pixpat.begin() + 79, pixpat.end());
    if (run(zero, code, {}, 1000, {}, nullptr, {}, nullptr, {}, &qd) != 0 ||
        qd.colors != std::vector<std::array<uint16_t, 3>>{{0x1234, 0x5678, 0x9abc}}) {
      std::fprintf(stderr, "68k NewPixPat/MakeRGBPat lifecycle failed: callable=%d\n", callable);
      return 1;
    }
  }
  for (bool pen : {false, true}) for (bool callable : {false, true}) {
    Bytes code = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x706c, 0xa11e,
        0x2848, 0x2f0c, 0xaa00, 0x2f0c, 0xa873, 0x598f, 0x3f3c, 128,
        0xaa0c, 0x245f, 0x2f0a});
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    const unsigned install = pen ? 0xaa0a : 0xaa0b;
    if (callable) emit({0x303c, install, 0xa746, 0x4e90});
    else emit({install});
    emit({0x2f0a, 0xaa08, 0x21fc, 10, 20, 0x4800,
          0x21fc, 30, 40, 0x4804, 0x4878, 0x4800, pen ? 0xa8a1u : 0xa8a3u});
    if (pen) emit({0xa89e});
    else emit({0x21fc, 0xffff, 0xffff, 0x4900, 0x21fc, 0xffff, 0xffff, 0x4904,
               0x4878, 0x4900, 0xa87c});
    emit({0x4878, 0x4800, pen ? 0xa8a1u : 0xa8a3u, 0x2f0c, 0xaa02, 0xa9f4});
    PatternQuickDraw qd;
    if (run(zero, code, {}, 1000, {{0x70706174, 128, pixpat}},
            nullptr, {}, nullptr, {}, &qd) != 0 ||
        qd.installed.size() < 2 || qd.installed.front()[pen ? 0 : 1].size() != pixpat.size() ||
        qd.installed.front()[pen ? 0 : 1][78] != 0x0f ||
        !qd.installed.back()[0].empty() || !qd.installed.back()[1].empty()) {
      std::fprintf(stderr, "68k port pixel pattern ownership/reset failed: pen=%d callable=%d\n",
                   pen, callable);
      return 1;
    }
  }
  for (bool rectangle : {false, true}) for (bool callable : {false, true}) {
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
          0x598f, 0x3f3c, 128, 0xaa0c, 0x245f, 0x2b4f, 0xfff8});
    if (rectangle) emit({0x21fc, 20, 10, 0x4800, 0x21fc, 40, 30, 0x4804,
                         0x4878, 0x4800});
    else emit({0x2f0b});
    emit({0x2f0a});
    const unsigned operation = rectangle ? 0xaa0e : 0xaa12;
    if (callable) emit({0x303c, operation, 0xa746, 0x4e90});
    else emit({operation});
    emit({0xbfed, 0xfff8, 0x660e, 0x2f0a, 0xaa08, 0x2f0b, 0xa8d9,
          0x2f0c, 0xaa02, 0xa9f4, 0xafff});
    PatternQuickDraw qd;
    if (run(zero, code, {}, 1000, {{0x70706174, 128, pixpat}},
            nullptr, {}, nullptr, {}, &qd) != 0 ||
        qd.region != (rectangle ? ClassicClip{{20, 10, 40, 30}} :
            ClassicClip{{20, 10, 30, 30}, {30, 10, 40, 40}, {40, 20, 50, 40}}) ||
        qd.pattern.size() != pixpat.size() || r32(qd.pattern, 2) != 28 ||
        r32(qd.pattern, 6) != 78 || r32(qd.pattern, 70) != 79 ||
        qd.pattern[78] != 0x0f) {
      std::fprintf(stderr, "68k pixel pattern fill failed: rectangle=%d callable=%d\n",
                   rectangle, callable);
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
  auto unsupported_type = pixpat; w16(unsupported_type, 0, 3);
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
  for (unsigned trap : {0xaa07u, 0xaa0eu}) {
    const Bytes code = words({0, 1, 0x303c, 0xa89f, 0xa746, 0x2248,
        0x303c, trap, 0xa746, 0xb1c9, 0x6602, 0xa9f4, 0xafff});
    if (run(zero, code, {}, 100) != 0) {
      std::fprintf(stderr, "68k advertised a pixel-pattern trap without its QuickDraw backend\n");
      return 1;
    }
  }
  std::puts("68k GetPixPat resource and disposal tests passed");
  return 0;
}
