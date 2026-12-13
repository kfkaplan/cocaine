#include "classic-runtime-support.h"
#include "kernel/classic_region.h"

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
  for (uint16_t opcode : {0xa122, 0xa322, 0xa522, 0xa722}) {
    for (bool failure : {false, true}) {
      for (bool stub : {false, true}) {
        Bytes handle_code = words({0x203c, 0, 17});
        const Bytes trap = stub ? words({0x4eb9, 0xff00, opcode}) : words({opcode});
        handle_code.insert(handle_code.end(), trap.begin(), trap.end());
        const Bytes tail = words({0x40c1, 0x23c8, 0, 0x2000,
                                  0x33c1, 0, 0x2004, 0x4e75});
        handle_code.insert(handle_code.end(), tail.begin(), tail.end());
        std::copy(handle_code.begin(), handle_code.end(), memory.begin() + 0x3200);
        bool called = false;
        bridge.new_handle = [&](uint32_t size, bool clear, bool system, uint32_t& handle) {
          called = size == 17 && clear == bool(opcode & 0x0200) &&
                   system == bool(opcode & 0x0400);
          handle = failure ? 0 : 0x5000;
          return failure ? -108 : 0;
        };
        if (!run_classic68k_callback(0x3200, 0x8000, {}, bridge, result, error) ||
            !called || result != (failure ? uint32_t(-108) : 0u) ||
            r32(memory, 0x2000) != (failure ? 0u : 0x5000u) ||
            r16(memory, 0x220) != (failure ? uint16_t(-108) : 0u) ||
            (r16(memory, 0x2004) & 0x0f) != (failure ? 8u : 4u)) {
          std::fprintf(stderr, "68k callback NewHandle trap %04x failed: %s\n",
                       opcode, error.c_str());
          return 1;
        }
      }
    }
  }
  bridge.new_handle = {};
  if (run_classic68k_callback(0x3200, 0x8000, {}, bridge, result, error) ||
      error.find("no handle-allocation bridge") == std::string::npos) {
    std::fprintf(stderr, "68k callback accepted a missing NewHandle bridge\n");
    return 1;
  }
  const Bytes manager_port_code = words({
      0x4879, 0, 0x2000, 0xa910, // GetWMgrPort(&port)
      0x2f39, 0, 0x2000, 0xa873, // SetPort(port)
      0x4879, 0, 0x2004, 0xa874, // GetPort(&observed)
      0x4e74, 12});
  std::copy(manager_port_code.begin(), manager_port_code.end(), memory.begin() + 0x3300);
  bridge.window_manager_port = [] { return 0x5700u; };
  bridge.color_window_manager_port = [] { return 0x5800u; };
  const Bytes manager_draw_code = words({
      0x4879, 0, 0x2000, 0xa910,
      0x2f39, 0, 0x2000, 0xa873,
      0x4879, 0, 0x2010, 0xa8a2, // PaintRect into the isolated frame
      0x4e74, 12});
  std::copy(manager_draw_code.begin(), manager_draw_code.end(), memory.begin() + 0x3380);
  w16(memory, 0x2014, 2);
  w16(memory, 0x2016, 2);
  std::array<uint32_t, 4> pixels{};
  const Classic68kWDefCanvas canvas{0, 0, 2, 2, 2, pixels, 0x5700};
  for (uint32_t port : {0x5500u, 0x5700u, 0x5800u}) {
    w16(memory, port + 52, 1);
    w16(memory, port + 54, 1);
  }
  std::array<uint32_t, 30> sizedPixels{};
  const Classic68kWDefCanvas sizedCanvas{0, 0, 6, 5, 6, sizedPixels, 0x5700};
  w16(memory, 0x20a4, 5);
  w16(memory, 0x20a6, 6);
  for (bool stub : {false, true}) {
    for (uint32_t port : {0x5500u, 0x5700u, 0x5800u}) {
      for (unsigned mode = 0; mode < 3; ++mode) {
        Bytes sizeCode = words({
            0x23cf, 0, 0x2090, 0x4879, 0, uint16_t(port), 0xa873,
            0x3f3c, 2, 0x3f3c, 1});
        const Bytes trap = stub ? words({0x4eb9, 0xff00, 0xa89b}) : words({0xa89b});
        sizeCode.insert(sizeCode.end(), trap.begin(), trap.end());
        if (mode == 1) {
          const Bytes frame = words({0x4879, 0, 0x20a0, 0xa8a1});
          sizeCode.insert(sizeCode.end(), frame.begin(), frame.end());
        }
        const Bytes tail = words({0x23cf, 0, 0x2094, 0x4e74, 12});
        sizeCode.insert(sizeCode.end(), tail.begin(), tail.end());
        std::copy(sizeCode.begin(), sizeCode.end(), memory.begin() + 0x3800);
        sizedPixels.fill(0xffffffff);
        const auto other = port == 0x5700 ? 0x5800u : 0x5700u;
        const uint32_t otherSize = r32(memory, other + 52);
        const bool ok = mode == 0
            ? run_classic68k_wdef_shape(0x3800, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error)
            : mode == 1
                ? run_classic68k_wdef_draw(0x3800, 0x8000, bridge, 0, 0x5500, sizedCanvas, error)
                : run_classic68k_wdef_hit(0x3800, 0x8000, bridge, 0, 0x5500,
                                         0, 0, 0, result, error);
        if (mode == 1 && port == 0x5500) {
          if (ok || error.find("outside the frame port") == std::string::npos) return 1;
        } else if (!ok || r32(memory, port + 52) != 0x00010002 ||
                   r32(memory, other + 52) != otherSize ||
                   r32(memory, 0x2090) != r32(memory, 0x2094)) {
          std::fprintf(stderr, "68k WDEF PenSize state/stack failed: %s\n", error.c_str());
          return 1;
        }
        if (mode == 1 && port != 0x5500) {
          for (unsigned y = 0; y < 5; ++y)
            for (unsigned x = 0; x < 6; ++x) {
              const uint32_t expected = y == 0 || y == 4 || x < 2 || x >= 4
                  ? 0xff000000 : 0xffffffff;
              if (sizedPixels[y * 6 + x] != expected) return 1;
            }
        }
        w16(memory, port + 52, 1);
        w16(memory, port + 54, 1);
      }
    }
    for (uint16_t height : {uint16_t(0), uint16_t(0xffff)}) {
      Bytes sizeCode = words({0x3f3c, 0, 0x3f3c, height});
      const Bytes trap = stub ? words({0x4eb9, 0xff00, 0xa89b}) : words({0xa89b});
      sizeCode.insert(sizeCode.end(), trap.begin(), trap.end());
      const Bytes tail = words({0x4e74, 12});
      sizeCode.insert(sizeCode.end(), tail.begin(), tail.end());
      std::copy(sizeCode.begin(), sizeCode.end(), memory.begin() + 0x3800);
      const bool ok = run_classic68k_wdef_shape(0x3800, 0x8000, bridge, 0, 0x5500,
                                              0, 0, {}, error);
      if (height == 0 ? !ok || r32(memory, 0x5534) != 0
                      : ok || error.find("negative size") == std::string::npos ||
                            r32(memory, 0x5534) != 0) return 1;
    }
    w32(memory, 0x5534, 0x00010001);
  }
  classic_region::Region queryRegion;
  const std::array<classic_region::Band, 1> queryBands = {
      classic_region::Band{0, 2, {{0, 2}, {4, 6}}}};
  Bytes queryWire;
  if (!classic_region::make_region(queryBands, queryRegion, &error) ||
      !classic_region::encode(queryRegion, queryWire, &error))
    return 1;
  std::copy(queryWire.begin(), queryWire.end(), memory.begin() + 0x2200);
  w32(memory, 0x2060, 0x2200);
  for (bool stub : {false, true}) {
    Bytes queryCode = words({
        0x23cf, 0, 0x2078, 0x554f,
        0x4879, 0, 0x2050, 0x4879, 0, 0x2060});
    const Bytes trap = stub ? words({0x4eb9, 0xff00, 0xa8e9}) : words({0xa8e9});
    queryCode.insert(queryCode.end(), trap.begin(), trap.end());
    const Bytes tail = words({
        0x7000, 0x1017, 0x321f, 0x33c1, 0, 0x2074,
        0x23c0, 0, 0x2070, 0x23cf, 0, 0x207c, 0x4e74, 12});
    queryCode.insert(queryCode.end(), tail.begin(), tail.end());
    std::copy(queryCode.begin(), queryCode.end(), memory.begin() + 0x3700);
    const std::array<std::array<int16_t, 5>, 4> rectangles = {{
        {0, 1, 1, 3, 1}, {0, 2, 2, 4, 0},
        {0, 6, 2, 7, 0}, {1, 0, 1, 2, 0}}};
    for (const auto& rect : rectangles) {
      for (unsigned i = 0; i < 4; ++i) w16(memory, 0x2050 + i * 2, rect[i]);
      for (unsigned mode = 0; mode < 3; ++mode) {
        w32(memory, 0x2070, 0xffffffff);
        const bool ok = mode == 0
            ? run_classic68k_wdef_shape(0x3700, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error)
            : mode == 1
                ? run_classic68k_wdef_draw(0x3700, 0x8000, bridge, 0, 0x5500, canvas, error)
                : run_classic68k_wdef_hit(0x3700, 0x8000, bridge, 0, 0x5500,
                                         0, 0, 0, result, error);
        if (!ok || r32(memory, 0x2070) != unsigned(rect[4]) ||
            r16(memory, 0x2074) != (rect[4] ? 0x0100 : 0) ||
            r32(memory, 0x2078) != r32(memory, 0x207c)) {
          std::fprintf(stderr, "68k WDEF RectInRgn result/stack failed: %s\n", error.c_str());
          return 1;
        }
      }
    }
    for (uint32_t invalid : {0u, 0x2051u, 0xfffcu}) {
      w32(memory, 0x370a, invalid);
      if (run_classic68k_wdef_shape(0x3700, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
          error.find("invalid rectangle") == std::string::npos)
        return 1;
    }
    w32(memory, 0x370a, 0x2050);
    w16(memory, 0x2200, 8);
    if (run_classic68k_wdef_shape(0x3700, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
        error.find("invalid region") == std::string::npos)
      return 1;
    std::copy(queryWire.begin(), queryWire.end(), memory.begin() + 0x2200);
    w32(memory, 0x2060, 0);
    if (run_classic68k_wdef_shape(0x3700, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
        error.find("invalid region") == std::string::npos)
      return 1;
    w32(memory, 0x2060, 0x2200);
  }
  for (uint16_t trap : {0xa910, 0xaa48}) {
    const uint32_t expected = trap == 0xaa48 ? 0x5800 : 0x5700;
    w16(memory, 0x3306, trap);
    w16(memory, 0x3386, trap);
    pixels.fill(0);
    if (!run_classic68k_wdef_shape(0x3300, 0x8000, bridge, 0, 0x5500,
                                 0, 0, {}, error) ||
      r32(memory, 0x2000) != expected || r32(memory, 0x2004) != expected ||
      !run_classic68k_wdef_hit(0x3300, 0x8000, bridge, 0, 0x5500,
                               0, 0, 0, result, error) ||
      !run_classic68k_wdef_draw(0x3380, 0x8000, bridge, 0, 0x5500, canvas, error) ||
      r32(memory, 0x2000) != expected ||
      pixels != std::array<uint32_t, 4>{0xff000000, 0xff000000, 0xff000000, 0xff000000}) {
      std::fprintf(stderr, "68k WDEF Window Manager port bridge failed: %s\n", error.c_str());
      return 1;
    }
  }
  for (bool stub : {false, true}) {
    Bytes code = words({0x598f});
    const Bytes trap = stub ? words({0x4eb9, 0xff00, 0xaa2a}) : words({0xaa2a});
    code.insert(code.end(), trap.begin(), trap.end());
    const Bytes tail = words({0x205f, 0x23c8, 0, 0x2020, 0x2250,
                              0x23c9, 0, 0x2024, 0x4e74, 12});
    code.insert(code.end(), tail.begin(), tail.end());
    std::copy(code.begin(), code.end(), memory.begin() + 0x3500);
    for (int kind = 0; kind < 3; ++kind) {
      const auto run = [&] {
        return kind == 0
            ? run_classic68k_wdef_draw(0x3500, 0x8000, bridge, 0, 0x5500, canvas, error)
            : kind == 1
                ? run_classic68k_wdef_shape(0x3500, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error)
                : run_classic68k_wdef_hit(0x3500, 0x8000, bridge, 0, 0x5500, 0, 0, 0,
                                          result, error);
      };
      bridge.main_graphics_device = {};
      w32(memory, 0x2020, 0x12345678);
      if (run() || r32(memory, 0x2020) != 0x12345678 ||
          error.find("valid shared device handle") == std::string::npos) {
        std::fprintf(stderr, "68k WDEF GetMainDevice accepted a missing bridge: %s\n", error.c_str());
        return 1;
      }
      unsigned calls = 0;
      bridge.main_graphics_device = [&] { ++calls; return 0x6000u; };
      w32(memory, 0x6000, 0x6100);
      if (!run() || calls != 1 || r32(memory, 0x2020) != 0x6000 ||
          r32(memory, 0x2024) != 0x6100) {
        std::fprintf(stderr, "68k WDEF GetMainDevice did not share its device: %s\n", error.c_str());
        return 1;
      }
      w32(memory, 0x6000, 0xffe0);
      if (run() || error.find("valid shared device record") == std::string::npos) {
        std::fprintf(stderr, "68k WDEF GetMainDevice accepted a truncated record\n");
        return 1;
      }
    }
  }
  bridge.main_graphics_device = {};
  for (bool stub : {false, true}) {
    for (uint32_t window : {0u, 0x5500u}) {
      Bytes auxCode = words({0x554f, 0x2f3c, uint16_t(window >> 16), uint16_t(window),
                             0x4879, 0, 0x2008});
      const Bytes operation = stub ? words({0x4eb9, 0xff00, 0xaa42}) : words({0xaa42});
      auxCode.insert(auxCode.end(), operation.begin(), operation.end());
      const Bytes finish = words({0x33df, 0, 0x200c, 0x4e74, 12});
      auxCode.insert(auxCode.end(), finish.begin(), finish.end());
      std::copy(auxCode.begin(), auxCode.end(), memory.begin() + 0x3600);
      for (int kind = 0; kind < 3; ++kind) {
        w32(memory, 0x2008, 0x12345678);
        const bool ok = kind == 0
            ? run_classic68k_wdef_draw(0x3600, 0x8000, bridge, 0, 0x5500, canvas, error)
            : kind == 1
                ? run_classic68k_wdef_shape(0x3600, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error)
                : run_classic68k_wdef_hit(0x3600, 0x8000, bridge, 0, 0x5500, 0, 0, 0,
                                          result, error);
        if (ok || r32(memory, 0x2008) != 0x12345678 ||
            error.find("GetAuxWin requires shared auxiliary window records") == std::string::npos) {
          std::fprintf(stderr, "68k WDEF GetAuxWin fabricated a result: %s\n", error.c_str());
          return 1;
        }
        bool called = false;
        w32(memory, 0x6000, 0x6100);
        w32(memory, 0x6108, 0x6200);
        w32(memory, 0x6200, 0x6300);
        w16(memory, 0x6306, 0);
        bridge.get_aux_window = [&](uint32_t requested, uint32_t& handle, bool& found) {
          called = requested == window;
          handle = 0x6000;
          found = window != 0;
          return true;
        };
        const bool bridged = kind == 0
            ? run_classic68k_wdef_draw(0x3600, 0x8000, bridge, 0, 0x5500, canvas, error)
            : kind == 1
                ? run_classic68k_wdef_shape(0x3600, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error)
                : run_classic68k_wdef_hit(0x3600, 0x8000, bridge, 0, 0x5500, 0, 0, 0,
                                          result, error);
        if (!bridged || !called || r32(memory, 0x2008) != 0x6000 ||
            r16(memory, 0x200c) != (window ? 0x0100 : 0)) {
          std::fprintf(stderr, "68k WDEF GetAuxWin bridge failed: %s\n", error.c_str());
          return 1;
        }
        w32(memory, 0x6200, 0xfffc);
        if (run_classic68k_wdef_shape(0x3600, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
            error.find("invalid color table") == std::string::npos) {
          std::fprintf(stderr, "68k WDEF GetAuxWin accepted an invalid color table\n");
          return 1;
        }
        bridge.get_aux_window = {};
      }
    }
  }
  std::array<uint8_t, 8> grayPattern{}, colorPattern{};
  grayPattern.fill(0xff);
  colorPattern.fill(0xff);
  bridge.pen_pattern = [&](uint32_t port, std::array<uint8_t, 8>& pattern, bool write) {
    auto* current = port == 0x5700 ? &grayPattern : port == 0x5800 ? &colorPattern : nullptr;
    if (!current) return false;
    if (write) *current = pattern;
    else pattern = *current;
    return true;
  };
  for (uint16_t trap : {0xa910, 0xaa48}) {
    for (bool stub : {false, true}) {
      Bytes patternCode = words({
          0x4879, 0, 0x2000, trap, 0x2f39, 0, 0x2000, 0xa873,
          0x4879, 0, 0x2100});
      const Bytes operation = stub ? words({0x4eb9, 0xff00, 0xa89d}) : words({0xa89d});
      patternCode.insert(patternCode.end(), operation.begin(), operation.end());
      const Bytes finish = words({0x4e74, 12});
      patternCode.insert(patternCode.end(), finish.begin(), finish.end());
      std::copy(patternCode.begin(), patternCode.end(), memory.begin() + 0x3400);
      for (unsigned row = 0; row < 8; ++row) memory[0x2100 + row] = row & 1 ? 0x55 : 0xaa;
      w16(memory, 0x3386, trap);
      pixels.fill(0);
      if (!run_classic68k_wdef_shape(0x3400, 0x8000, bridge, 0, 0x5500,
                                     0, 0, {}, error) ||
          !run_classic68k_wdef_draw(0x3380, 0x8000, bridge, 0, 0x5500, canvas, error) ||
          pixels != std::array<uint32_t, 4>{0xff000000, 0xffffffff,
                                            0xffffffff, 0xff000000}) {
        std::fprintf(stderr, "68k WDEF PenPat did not persist for port %04x: %s\n",
                     trap, error.c_str());
        return 1;
      }
    }
  }
  const Bytes switchPatterns = words({
      0x4879, 0, 0x2000, 0xa910, 0x2f39, 0, 0x2000, 0xa873,
      0x4879, 0, 0x2100, 0xa89d,
      0x4879, 0, 0x2000, 0xaa48, 0x2f39, 0, 0x2000, 0xa873,
      0x4879, 0, 0x2110, 0xa89d, 0x4e74, 12});
  std::copy(switchPatterns.begin(), switchPatterns.end(), memory.begin() + 0x3400);
  std::fill_n(memory.begin() + 0x2100, 8, 0xaa);
  std::fill_n(memory.begin() + 0x2110, 8, 0x55);
  if (!run_classic68k_wdef_shape(0x3400, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
      grayPattern != std::array<uint8_t, 8>{0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa} ||
      colorPattern != std::array<uint8_t, 8>{0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55})
    return 1;
  for (uint16_t trap : {0xa910, 0xaa48}) {
    w16(memory, 0x3386, trap);
    pixels.fill(0);
    const auto expected = trap == 0xa910
        ? std::array<uint32_t, 4>{0xff000000, 0xffffffff, 0xff000000, 0xffffffff}
        : std::array<uint32_t, 4>{0xffffffff, 0xff000000, 0xffffffff, 0xff000000};
    if (!run_classic68k_wdef_draw(0x3380, 0x8000, bridge, 0, 0x5500, canvas, error) ||
        pixels != expected) {
      std::fprintf(stderr, "68k WDEF PenPat lost state when switching ports: %s\n", error.c_str());
      return 1;
    }
  }
  const Bytes invalidPattern = words({
      0x4879, 0, 0x2000, 0xa910, 0x2f39, 0, 0x2000, 0xa873,
      0x4879, 0, 0xffff, 0xa89d, 0x4e74, 12});
  std::copy(invalidPattern.begin(), invalidPattern.end(), memory.begin() + 0x3400);
  const auto savedPattern = grayPattern;
  if (run_classic68k_wdef_shape(0x3400, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
      grayPattern != savedPattern || error.find("invalid pattern") == std::string::npos) {
    std::fprintf(stderr, "68k WDEF PenPat accepted an invalid pattern\n");
    return 1;
  }
  std::array<uint8_t, 8> grayBackground{}, colorBackground{};
  bridge.background_pattern = [&](uint32_t port, std::array<uint8_t, 8>& pattern, bool write) {
    auto* current = port == 0x5700 ? &grayBackground : port == 0x5800 ? &colorBackground : nullptr;
    if (!current) return false;
    if (write) *current = pattern;
    else pattern = *current;
    return true;
  };
  for (uint16_t trap : {0xa910, 0xaa48}) {
    for (bool stub : {false, true}) {
      Bytes patternCode = words({
          0x4879, 0, 0x2000, trap, 0x2f39, 0, 0x2000, 0xa873,
          0x4879, 0, 0x2100});
      const Bytes operation = stub ? words({0x4eb9, 0xff00, 0xa87c}) : words({0xa87c});
      patternCode.insert(patternCode.end(), operation.begin(), operation.end());
      const Bytes finish = words({0x4e74, 12});
      patternCode.insert(patternCode.end(), finish.begin(), finish.end());
      std::copy(patternCode.begin(), patternCode.end(), memory.begin() + 0x3400);
      for (unsigned row = 0; row < 8; ++row) memory[0x2100 + row] = row & 1 ? 0x55 : 0xaa;
      const Bytes eraseCode = words({
          0x4879, 0, 0x2000, trap, 0x2f39, 0, 0x2000, 0xa873,
          0x4879, 0, 0x2120, 0xaa15, // RGBBackColor(red)
          0x4879, 0, 0x2010, 0xa8a3, // EraseRect with the background pattern
          0x4e74, 12});
      std::copy(eraseCode.begin(), eraseCode.end(), memory.begin() + 0x3380);
      w16(memory, 0x2120, 0xffff); w16(memory, 0x2122, 0); w16(memory, 0x2124, 0);
      pixels.fill(0);
      if (!run_classic68k_wdef_shape(0x3400, 0x8000, bridge, 0, 0x5500,
                                     0, 0, {}, error) ||
          !run_classic68k_wdef_draw(0x3380, 0x8000, bridge, 0, 0x5500, canvas, error) ||
          pixels != std::array<uint32_t, 4>{0xff000000, 0xffff0000,
                                            0xffff0000, 0xff000000}) {
        std::fprintf(stderr, "68k WDEF BackPat did not erase using its colors: %s\n", error.c_str());
        return 1;
      }
    }
  }
  const Bytes switchBackgrounds = words({
      0x4879, 0, 0x2000, 0xa910, 0x2f39, 0, 0x2000, 0xa873,
      0x4879, 0, 0x2100, 0xa87c,
      0x4879, 0, 0x2000, 0xaa48, 0x2f39, 0, 0x2000, 0xa873,
      0x4879, 0, 0x2110, 0xa87c, 0x4e74, 12});
  std::copy(switchBackgrounds.begin(), switchBackgrounds.end(), memory.begin() + 0x3400);
  std::fill_n(memory.begin() + 0x2100, 8, 0xaa);
  std::fill_n(memory.begin() + 0x2110, 8, 0x55);
  if (!run_classic68k_wdef_shape(0x3400, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
      grayBackground != std::array<uint8_t, 8>{0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa} ||
      colorBackground != std::array<uint8_t, 8>{0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55})
    return 1;
  const Bytes invalidBackground = words({
      0x4879, 0, 0x2000, 0xa910, 0x2f39, 0, 0x2000, 0xa873,
      0x4879, 0, 0xffff, 0xa87c, 0x4e74, 12});
  std::copy(invalidBackground.begin(), invalidBackground.end(), memory.begin() + 0x3400);
  const auto savedBackground = grayBackground;
  if (run_classic68k_wdef_shape(0x3400, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
      grayBackground != savedBackground || error.find("invalid pattern") == std::string::npos) {
    std::fprintf(stderr, "68k WDEF BackPat accepted an invalid pattern\n");
    return 1;
  }
  std::array<uint16_t, 3> grayFore{}, grayBack{}, colorFore{}, colorBack{};
  bridge.port_color = [&](uint32_t port, std::array<uint16_t, 3>& color,
                          bool foreground, bool write) {
    auto* value = port == 0x5700 ? (foreground ? &grayFore : &grayBack) :
                  port == 0x5800 ? (foreground ? &colorFore : &colorBack) : nullptr;
    if (!value) return false;
    if (write) *value = color;
    else color = *value;
    return true;
  };
  grayPattern.fill(0xaa);
  colorPattern.fill(0xaa);
  w16(memory, 0x2120, 0xffff); w16(memory, 0x2122, 0); w16(memory, 0x2124, 0);
  w16(memory, 0x2130, 0); w16(memory, 0x2132, 0); w16(memory, 0x2134, 0xffff);
  for (uint16_t trap : {0xa910, 0xaa48}) {
    for (bool stub : {false, true}) {
      Bytes colorCode = words({0x4879, 0, 0x2000, trap, 0x2f39, 0, 0x2000, 0xa873});
      for (const auto& [address, opcode] : {
               std::pair{0x2120u, 0xaa14u}, std::pair{0x2130u, 0xaa15u},
               std::pair{0x2140u, 0xaa19u}, std::pair{0x2150u, 0xaa1au}}) {
        const Bytes pointer = words({0x4879, 0, address});
        const Bytes operation = stub ? words({0x4eb9, 0xff00, opcode}) : words({opcode});
        colorCode.insert(colorCode.end(), pointer.begin(), pointer.end());
        colorCode.insert(colorCode.end(), operation.begin(), operation.end());
      }
      const Bytes finish = words({0x4e74, 12});
      colorCode.insert(colorCode.end(), finish.begin(), finish.end());
      std::copy(colorCode.begin(), colorCode.end(), memory.begin() + 0x3500);
      if (!run_classic68k_wdef_shape(0x3500, 0x8000, bridge, 0, 0x5500,
                                     0, 0, {}, error) ||
          !std::equal(memory.begin() + 0x2120, memory.begin() + 0x2126, memory.begin() + 0x2140) ||
          !std::equal(memory.begin() + 0x2130, memory.begin() + 0x2136, memory.begin() + 0x2150)) {
        std::fprintf(stderr, "68k WDEF color round trip failed: %s\n", error.c_str());
        return 1;
      }
      const Bytes colorDraw = words({
          0x4879, 0, 0x2000, trap, 0x2f39, 0, 0x2000, 0xa873,
          0x4879, 0, 0x2010, 0xa8a2, 0x4e74, 12});
      std::copy(colorDraw.begin(), colorDraw.end(), memory.begin() + 0x3380);
      pixels.fill(0);
      if (!run_classic68k_wdef_draw(0x3380, 0x8000, bridge, 0, 0x5500, canvas, error) ||
          pixels != std::array<uint32_t, 4>{0xffff0000, 0xff0000ff, 0xffff0000, 0xff0000ff}) {
        std::fprintf(stderr, "68k WDEF drawing did not use persistent port colors: %s\n",
                     error.c_str());
        return 1;
      }
    }
  }
  const Bytes invalidColor = words({
      0x4879, 0, 0x2000, 0xa910, 0x2f39, 0, 0x2000, 0xa873,
      0x4879, 0, 0xffff, 0xaa19, 0x4e74, 12});
  std::copy(invalidColor.begin(), invalidColor.end(), memory.begin() + 0x3500);
  if (run_classic68k_wdef_shape(0x3500, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
      error.find("invalid RGBColor") == std::string::npos)
    return 1;
  w16(memory, 0x5506, 0xc000);
  w16(memory, 0x5524, 0x1234);
  w16(memory, 0x5526, 0x5678);
  w16(memory, 0x5528, 0x9abc);
  const Bytes windowColor = words({
      0x4879, 0, 0x2140, 0xaa19, // GetForeColor from the window port
      0x4879, 0, 0x2130, 0xaa15, // RGBBackColor on the window port
      0x4879, 0, 0x2150, 0xaa1a, 0x4e74, 12});
  std::copy(windowColor.begin(), windowColor.end(), memory.begin() + 0x3500);
  if (!run_classic68k_wdef_shape(0x3500, 0x8000, bridge, 0, 0x5500, 0, 0, {}, error) ||
      r16(memory, 0x2140) != 0x1234 || r16(memory, 0x2142) != 0x5678 ||
      r16(memory, 0x2144) != 0x9abc ||
      !std::equal(memory.begin() + 0x2130, memory.begin() + 0x2136, memory.begin() + 0x552a) ||
      !std::equal(memory.begin() + 0x2130, memory.begin() + 0x2136, memory.begin() + 0x2150)) {
    std::fprintf(stderr, "68k WDEF window port colors failed: %s\n", error.c_str());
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
