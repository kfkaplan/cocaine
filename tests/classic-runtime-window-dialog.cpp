#include "classic-runtime-support.h"

int new_dialog_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  Bytes items(34);
  w16(items, 0, 1);
  w16(items, 6, 10); w16(items, 8, 10);
  w16(items, 10, 30); w16(items, 12, 100);
  items[14] = 8; items[15] = 3;
  items[16] = 'a'; items[17] = 'b'; items[18] = 'c';
  w32(items, 20, 0x4820);
  w16(items, 24, 40); w16(items, 26, 10);
  w16(items, 28, 60); w16(items, 30, 100);
  for (bool callable : {false, true}) for (bool resource : {false, true}) {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail = [&](unsigned branch = 0x6600) {
      emit({branch}); failures.push_back(code.size()); emit({0});
    };
    emit({0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa9cc, 0x42a7, 0xa97b,
          0x598f, 0x2f3c, 0x4449, 0x544c, 0x3f3c, 1, 0xa9a0, 0x245f});
    if (!resource) emit({0x2f0a, 0xa992});
    emit({0x23fc, 30, 40, 0, 0x4800, 0x23fc, 130, 240, 0, 0x4804,
          0x23fc, 0x0354, 0x6573, 0, 0x4810, 0x31fc, 0x4e75, 0x4820,
          0x2e0f, 0x598f, 0x42a7, 0x4878, 0x4800, 0x4878, 0x4810,
          0x4267, 0x3f3c, 1, 0x2f3c, 0xffff, 0xffff, 0x3f3c, 0x0100,
          0x2f3c, 0x1234, 0x5678, 0x2f0a});
    if (callable) emit({0x303c, 0xa97d, 0xa746, 0x4e90});
    else emit({0xa97d});
    emit({0x285f, 0x200c}); fail(0x6700);
    emit({0xbfc7}); fail();
    emit({0x206c, 156, 0xb1ca}); fail();
    emit({0x0c6c, 2, 108}); fail();
    emit({0x0cac, 0x1234, 0x5678, 152}); fail();
    emit({0x2052, 0x0ca8, 0, 0x4820, 20}); fail();
    emit({0x2052, 0x2068, 2, 0x2008}); fail(0x6700);
    emit({0x2050, 0x0c10, 0x0061}); fail();
    emit({0x2f0c, 0xa983,
          0x598f, 0x2f3c, 0x4449, 0x544c, 0x3f3c, 1, 0xa9a0, 0x205f,
          0x2050, 0x4aa8, 2}); fail();
    emit({0x4e75});
    const unsigned failure = code.size();
    emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    TextQuickDraw qd;
    if (run(zero, code, words({8, 1, 0x4e75}), 1000,
            {{0x4449544c, 1, items}}, nullptr, {}, nullptr, {}, &qd) != 0) {
      std::fprintf(stderr, "68k NewDialog failed: callable=%d resource=%d\n", callable, resource);
      return 1;
    }
    if (!resource) {
      Bytes invalid = items;
      w32(invalid, 20, 0x4821);
      if (run(zero, code, words({8, 1, 0x4e75}), 1000,
              {{0x4449544c, 1, invalid}}, nullptr, {}, nullptr, {}, &qd) != 126) return 1;
    }
  }
  std::puts("68k NewDialog item-list ownership and Pascal ABI checks passed");
  return 0;
}

int dialog_residency_hints_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 32); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 16, 0); w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 24, 0); w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  for (unsigned trap : {0xa979u, 0xa97au, 0xa989u, 0xa98au}) {
    const unsigned type = trap < 0xa980 ? 0x444c4f47 : 0x414c5254;
    for (unsigned mode : {0u, 1u, 2u}) {
      Bytes code = words({0, 1});
      std::vector<unsigned> failures, glue_calls;
      auto emit = [&](std::initializer_list<unsigned> list) {
        const Bytes bytes = words(list);
        code.insert(code.end(), bytes.begin(), bytes.end());
      };
      auto require_equal = [&] {
        emit({0x6600, 0});
        failures.push_back(code.size() - 2);
      };
      emit({0x2e0f,                              // move.l sp,d7
            0x598f, 0x2f3c, type >> 16, type & 0xffff, 0x3f3c, 42,
            0xa9a0, 0x245f, 0x204a, 0xa029,     // load resource into a2 and HLock
            0x11fc, 0, 0x0a5e,                  // ResLoad = false
            0x31fc, 0x1357, 0x0a60,             // ResErr
            0x31fc, 0x2468, 0x0220,             // MemErr
            0x21fc, 0x1234, 0x0002, 0x0a98});   // ANumber and ACount
      for (unsigned id : {42u, 43u, 0xffffu}) {
        if (mode == 1) emit({0x303c, trap, 0xa746});
        emit({0x3f3c, id});
        if (mode == 0) emit({trap});
        else if (mode == 1) emit({0x4e90});
        else {
          emit({0x4eba, 0});
          glue_calls.push_back(code.size() - 2);
        }
        emit({0xbfc7});                          // cmpa.l d7,sp
        require_equal();
        emit({0x0c78, 0x1357, 0x0a60});
        require_equal();
        emit({0x0c78, 0x2468, 0x0220});
        require_equal();
        emit({0x0cb8, 0x1234, 0x0002, 0x0a98});
        require_equal();
        emit({0x0c38, 0, 0x0a5e});
        require_equal();
      }
      emit({0x204a, 0xa069, 0x0c00, 0x00e0});   // locked, purgeable resource unchanged
      require_equal();
      emit({0x2252, 0x0c11, 0x00ff});             // malformed template not parsed/mutated
      require_equal();
      emit({0x598f, 0x2f3c, type >> 16, type & 0xffff, 0x3f3c, 43,
            0xa9a0, 0x205f, 0x4a90});           // no preloading of the compressed template
      require_equal();
      emit({0x4e75});
      const unsigned failure = code.size();
      emit({0xafff});
      for (unsigned branch : failures) w16(code, branch, failure - branch);
      for (unsigned call : glue_calls) w16(code, call, code.size() - call);
      emit({trap | 0x0400, 0xafff});
      if (run(zero, code, words({8, 1, 0x4e75}), 1000,
              {{type, 42, {0xff}, 0x20}, {type, 43, {0xff}, 1}}) != 0) return 1;
    }
    for (unsigned stack : {0x00101001u, 0x01000000u}) {
      if (run(zero, words({0, 1, 0x2e7c, stack >> 16, stack & 0xffff, trap}),
              words({8, 1, 0x4e75})) != 126) return 1;
    }
  }
  std::puts("68k obsolete dialog/alert residency hint checks passed");
  return 0;
}
int new_control_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  for (bool callable : {false, true}) {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail = [&](unsigned branch = 0x6600) {
      emit({branch}); failures.push_back(code.size()); emit({0});
    };
    auto create = [&](unsigned procedure, unsigned visible) {
      emit({0x598f, 0x2f0c, 0x4878, 0x4820, 0x4878, 0x4830,
            0x3f3c, visible, 0x3f3c, 5, 0x3f3c, 2,
            0x3f3c, 10, 0x3f3c, procedure, 0x2f3c, 0x1234, 0x5678});
      if (callable) emit({0x303c, 0xa954, 0xa746, 0x4e90});
      else emit({0xa954});
    };
    emit({0x2b4f, 0xfff8, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
          0x23fc, 30, 40, 0, 0x4800, 0x23fc, 130, 240, 0, 0x4804,
          0x11fc, 0, 0x4810,
          0x598f, 0x42a7, 0x4878, 0x4800, 0x4878, 0x4810,
          0x4267, 0x4267, 0x2f3c, 0xffff, 0xffff, 0x4267, 0x42a7, 0xa913,
          0x285f, 0x200c}); fail(0x6700);
    emit({0x23fc, 1, 2, 0, 0x4820, 0x23fc, 20, 80, 0, 0x4824,
          0x23fc, 0x0341, 0x6263, 0, 0x4830});
    create(16, 0x0100);
    emit({0x245f, 0x200a}); fail(0x6700);
    emit({0xbfed, 0xfff8}); fail();
    emit({0x206c, 140, 0xb1ca}); fail();
    emit({0x2052, 0x4a90}); fail();                  // nextControl is nil
    emit({0x2068, 4, 0xb1cc}); fail();              // owner
    emit({0x2052, 0x0c68, 1, 8}); fail();
    emit({0x0c68, 80, 14}); fail();
    emit({0x0c28, 255, 16}); fail();
    emit({0x0c68, 5, 18}); fail();
    emit({0x0c68, 2, 20}); fail();
    emit({0x0c68, 10, 22}); fail();
    emit({0x0ca8, 0x1234, 0x5678, 36}); fail();
    emit({0x0ca8, 0x0341, 0x6263, 40}); fail();
    emit({0x204a, 0xa023, 0x0c80, 0xffff, 0xff90}); fail();
    emit({0x204a, 0x203c, 0, 8, 0xa024, 0x0c80, 0xffff, 0xff90}); fail();
    emit({0x204a, 0xa02b, 0x0c80, 0xffff, 0xff90}); fail();
    emit({0x2f0a, 0x3f3c, 12, 0xa963,
          0x558f, 0x2f0a, 0xa960, 0x301f, 0x0c40, 10}); fail();
    emit({0x2f0a, 0x4878, 0x4830, 0xa95f,
          0x2f0a, 0x4878, 0x4900, 0xa95e,
          0x0cb8, 0x0341, 0x6263, 0x4900}); fail();
    create(1, 0x00ff);
    emit({0x265f, 0x200b}); fail(0x6700);
    emit({0x206c, 140, 0xb1cb}); fail();
    emit({0x2053, 0x0c28, 0, 16}); fail();
    emit({0x2050, 0xb1ca}); fail();
    emit({0x2f0a, 0xa955, 0x2053, 0x4a90}); fail();
    emit({0x204a, 0xa025, 0x0c80, 0xffff, 0xff91}); fail();
    emit({0x2f0c, 0xa956, 0x4aac, 140}); fail();
    emit({0x204b, 0xa025, 0x0c80, 0xffff, 0xff91}); fail();
    create(0, 0x0100);
    emit({0x245f, 0x200a}); fail(0x6700);
    emit({0x2f0c, 0xa914, 0x204a, 0xa025, 0x0c80, 0xffff, 0xff91}); fail();
    emit({0xbfed, 0xfff8}); fail();
    emit({0xa9f4});
    const unsigned failure = code.size();
    emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    TextQuickDraw quickdraw;
    if (run(zero, code, {}, 1500, {}, nullptr, {}, nullptr, {}, &quickdraw) != 0) {
      std::fprintf(stderr, "68k NewControl test failed: callable=%d\n", callable);
      return 1;
    }
  }
  for (unsigned scenario = 0; scenario < 7; ++scenario) {
    Bytes code = words({0, 1});
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    emit({0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
          0x23fc, 30, 40, 0, 0x4800, 0x23fc, 130, 240, 0, 0x4804,
          0x11fc, 0, 0x4810,
          0x598f, 0x42a7, 0x4878, 0x4800, 0x4878, 0x4810,
          0x4267, 0x4267, 0x2f3c, 0xffff, 0xffff, 0x4267, 0x42a7, 0xa913,
          0x285f, 0x23fc, 1, 2, 0, 0x4820, 0x23fc, 20, 80, 0, 0x4824,
          0x11fc, 0, 0x4830});
    if (scenario == 5) emit({0x297c, 0, 0x4900, 140}); // corrupt control list
    if (scenario == 6) emit({0x21fc, 0, 0x1000, 0x0118}); // unavailable custom zone
    emit({0x598f, scenario == 0 ? 0x42a7u : 0x2f0cu,
          0x2f3c, 0, scenario == 1 ? 1u : 0x4820u,
          0x2f3c, 0, scenario == 2 ? 0u : 0x4830u,
          0x4267, 0x3f3c, 5, 0x3f3c, scenario == 4 ? 11u : 2u,
          0x3f3c, 10, 0x3f3c, scenario == 3 ? 0x42u : 0u,
          0x42a7, 0xa954});
    if (scenario == 6) {
      emit({0x201f, 0x4a80, 0x660a, 0x0c78, 0xff94, 0x0220, 0x6602,
            0xa9f4, 0xafff});
    }
    TextQuickDraw quickdraw;
    const int result = run(zero, code, {}, 300, {}, nullptr, {}, nullptr, {}, &quickdraw);
    if (result != (scenario == 6 ? 0 : 126)) {
      std::fprintf(stderr, "68k NewControl error case %u failed: %d\n", scenario, result);
      return 1;
    }
  }
  if (run(zero, words({0, 1, 0x2e7c, 0, 1, 0xa954}), {}, 100) != 126) return 1;
  std::puts("68k NewControl record, manager operations and lifecycle passed");
  return 0;
}
int new_window_storage_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  for (unsigned trap : {0xa913u, 0xaa45u}) for (unsigned visible : {0u, 0x0100u}) {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail = [&](unsigned branch = 0x6600) {
      emit({branch}); failures.push_back(code.size()); emit({0});
    };
    auto create = [&](unsigned storage, unsigned behind, unsigned show = 0xffffffff) {
      emit({0x598f, storage, 0x4878, 0x4800, 0x4878, 0x4810,
            0x3f3c, show == 0xffffffff ? visible : show, 0x4267});
      if (behind == 0xffffffff) emit({0x2f3c, 0xffff, 0xffff});
      else emit({behind});
      emit({0x4267, 0x42a7, trap});
    };
    emit({0x2b4f, 0xfff8, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
          0x23fc, 30, 40, 0, 0x4800, 0x23fc, 130, 240, 0, 0x4804,
          0x11fc, 0, 0x4810, 0x3b7c, 0x1234, 0xfdfe,
          0x3b7c, 0x5678, 0xfe9c, 0x45ed, 0xfe00}); // 156-byte A5 record
    create(0x2f0a, 0x42a7);
    emit({0x205f, 0xb1ca}); fail();
    emit({0x0c6d, 0x1234, 0xfdfe}); fail();
    emit({0x0c6d, 0x5678, 0xfe9c}); fail();
    create(0x42a7, 0xffffffff);
    emit({0x285f, 0x200c}); fail(0x6700);
    create(0x42a7, 0x2f0c);                   // behind current front
    emit({0x265f, 0x200b}); fail(0x6700);
    create(0x42a7, 0x42a7);                   // behind all windows
    emit({0x241f, 0x4a82}); fail(0x6700);
    create(0x42a7, 0x2f0b);                   // behind an older middle window
    emit({0x261f, 0x4a83}); fail(0x6700);
    emit({0x2078, 0x09d6, 0xb1cc}); fail();   // front -> middle -> inserted -> caller -> back
    emit({0x206c, 144, 0xb1cb}); fail();
    emit({0x206b, 144, 0xb1c3}); fail();
    emit({0x2043, 0x2068, 144, 0xb1ca}); fail();
    emit({0x206a, 144, 0xb1c2}); fail();
    emit({0x2042, 0x4aa8, 144}); fail();
    emit({0x598f, 0xa924, 0x205f});
    if (visible) emit({0xb1cc});
    else emit({0x2008, 0x4a80});
    fail();
    emit({0x0c2c, visible ? 1u : 0u, 111}); fail();
    emit({0x0c2b, 0, 111}); fail();
    emit({0x0c2a, 0, 111}); fail();
    for (unsigned reg : {4u, 3u, 2u}) {
      emit({0x2268u | reg, 24, 0x2251});
      if (reg == 4 && visible) emit({0x0c69, 100, 6});
      else emit({0x3029, 2, 0xb069, 6});
      fail();
    }
    emit({0x2f0a, 0xa92d, 0x0c6d, 0x5678, 0xfe9c}); fail();
    emit({0x2043, 0x2068, 144, 0xb1c2}); fail();
    emit({0x2f03, 0xa914});
    emit({0x2f0b, 0xa914, 0x2f02, 0xa914, 0x2f0c, 0xa914});
    emit({0xbfed, 0xfff8}); fail();
    // A caller-owned heap block remains allocated after CloseWindow.
    emit({0x203c, 0, 156, 0xa11e, 0x2448, 0x200a}); fail(0x6700);
    create(0x2f0a, 0x42a7);
    emit({0x205f, 0xb1ca}); fail();
    emit({0x303c, 0xa92d, 0xa746, 0x2f0a, 0x4e90,
          0x204a, 0xa021, 0x0c80, 0, 156}); fail();
    emit({0x204a, 0xa01f, 0x4a80}); fail();
    // Embedded records must not free their containing pointer or touch its sentinels.
    emit({0x203c, 0, 160, 0xa11e, 0x2648, 0x200b}); fail(0x6700);
    emit({0x36bc, 0x1234, 0x377c, 0x5678, 158, 0x45eb, 2});
    create(0x2f0a, 0x42a7);
    emit({0x205f, 0xb1ca}); fail();
    emit({0x2f0a, 0xa92d, 0x0c53, 0x1234}); fail();
    emit({0x0c6b, 0x5678, 158}); fail();
    emit({0x204b, 0xa021, 0x0c80, 0, 160}); fail();
    emit({0x204b, 0xa01f, 0x4a80}); fail();
    // Stack records are above the live Pascal argument frame.
    emit({0x4fef, 0xff60, 0x244f});
    create(0x2f0a, 0x42a7);
    emit({0x205f, 0xb1ca}); fail();
    emit({0x2f0a, 0xa92d, 0x4fef, 160, 0xbfed, 0xfff8}); fail();
    emit({0x45ed, 0xfe00});
    create(0x2f0a, 0xffffffff, 0);
    emit({0x205f, 0xb1ca}); fail();
    emit({0x2f0a, 0xa91f});                   // select the hidden front window
    create(0x42a7, 0x42a7, 0x0100);
    emit({0x285f, 0x200c}); fail(0x6700);
    emit({0x598f, 0xa924, 0x205f, 0xb1ca}); fail();
    emit({0x0c2c, 0, 111}); fail();
    emit({0x2f0c, 0xa914, 0x2f0a, 0xa92d});
    emit({0xa9f4});
    const unsigned failure = code.size();
    emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    TextQuickDraw quickdraw;
    if (run(zero, code, {}, 1500, {}, nullptr, {}, nullptr, {}, &quickdraw) != 0) {
      std::fprintf(stderr, "68k caller window storage/insertion failed for trap %04x visible=%u\n",
                   trap, visible != 0);
      return 1;
    }
  }
  std::puts("68k caller window storage, insertion and CloseWindow passed");
  return 0;
}
int new_window_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  for (unsigned trap : {0xa913u, 0xaa45u}) for (bool callable : {false, true}) {
    for (unsigned flags : {0x0100u, 0x00ffu}) {
      Bytes code = words({0, 1});
      std::vector<unsigned> failures;
      auto emit = [&](std::initializer_list<unsigned> list) {
        const Bytes bytes = words(list);
        code.insert(code.end(), bytes.begin(), bytes.end());
      };
      auto fail = [&](unsigned branch = 0x6600) {
        emit({branch}); failures.push_back(code.size()); emit({0});
      };
      emit({0x2b4f, 0xfff8,                    // save initial stack
            0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
            0x23fc, 30, 40, 0, 0x4800,         // bounds and Pascal title
            0x23fc, 130, 240, 0, 0x4804,
            0x23fc, 0x0354, 0x6573, 0, 0x4810,
            0x598f, 0x42a7,                    // result, nil storage
            0x4878, 0x4800, 0x4878, 0x4810,
            0x3f3c, flags, 0x3f3c, 2,
            0x2f3c, 0xffff, 0xffff, 0x3f3c, flags,
            0x2f3c, 0x1122, 0x3344});
      if (callable) emit({0x303c, trap, 0xa746, 0x4e90});
      else emit({trap});
      emit({0x285f, 0x200c}); fail(0x6700);    // result must be non-nil
      emit({0xbfed, 0xfff8}); fail();           // Pascal stack cleanup
      emit({0x0c2c, flags >> 8, 110}); fail();  // visible
      emit({0x0c2c, flags >> 8, 112}); fail();  // goAway
      emit({0x0cac, 0x1122, 0x3344, 152}); fail();
      emit({0x226c, 118, 0x2251});             // content region bounds
      for (auto [offset, value] : {std::pair{2u, 30u}, {4u, 40u}, {6u, 130u}, {8u, 240u}}) {
        emit({0x0c69, value, offset}); fail();
      }
      emit({0x226c, 134, 0x2251, 0x0c91, 0x0354, 0x6573}); fail();
      emit({0x598f, 0xa924, 0x205f});
      if (flags >> 8) emit({0xb1cc});           // FrontWindow
      else emit({0x2008, 0x4a80});
      fail();
      emit({0x2f0c, 0xa914, 0xbfed, 0xfff8}); fail();
      emit({0xa9f4});
      const unsigned failure = code.size();
      emit({0xafff});
      for (unsigned branch : failures) w16(code, branch, failure - branch);
      TextQuickDraw quickdraw;
      if (run(zero, code, {}, 500, {}, nullptr, {}, nullptr, {}, &quickdraw) != 0) {
        std::fprintf(stderr, "68k window trap %04x failed: callable=%d flags=%04x\n",
                     trap, callable, flags);
        return 1;
      }
    }
  }
  for (unsigned trap : {0xa9bdu, 0xaa46u}) for (bool supplied : {false, true}) {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto fail = [&](unsigned branch = 0x6600) {
      emit({branch}); failures.push_back(code.size()); emit({0});
    };
    emit({0x2b4f, 0xfff8, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
          0x45ed, 0xfe00, 0x598f, 0x3f3c, 129, supplied ? 0x2f0au : 0x42a7u,
          0x42a7, trap, 0x285f, 0x200c}); fail(0x6700);
    if (supplied) { emit({0x204c, 0xb1ca}); fail(); }
    emit({0xbfed, 0xfff8}); fail();
    emit({0x0c2c, 1, 110}); fail();
    emit({0x0c2c, 1, 112}); fail();
    emit({0x0cac, 0x1122, 0x3344, 152}); fail();
    emit({0x226c, 118, 0x2251});
    for (auto [offset, value] : {std::pair{2u, 30u}, {4u, 40u}, {6u, 130u}, {8u, 240u}}) {
      emit({0x0c69, value, offset}); fail();
    }
    emit({0x226c, 134, 0x2251, 0x0c91, 0x0354, 0x6573}); fail();
    emit({0x2f0c, supplied ? 0xa92du : 0xa914u, 0xbfed, 0xfff8}); fail();
    emit({0xa9f4});
    const unsigned failure = code.size();
    emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    const Bytes wind = words({30, 40, 130, 240, 2, 0x0100, 0x0100,
                              0x1122, 0x3344, 0x0354, 0x6573});
    TextQuickDraw quickdraw;
    if (run(zero, code, {}, 500, {{0x57494e44, 129, wind}}, nullptr, {},
            nullptr, {}, &quickdraw) != 0) {
      std::fprintf(stderr, "68k resource window trap %04x supplied=%d failed\n", trap, supplied);
      return 1;
    }
  }
  const Bytes invalid_bounds = words({0, 1, 0x598f, 0x42a7,
      0x4878, 1, 0x4878, 0x4810, 0x4267, 0x4267,
      0x2f3c, 0xffff, 0xffff, 0x4267, 0x42a7, 0xa913});
  const Bytes invalid_stack = words({0, 1, 0x2e7c, 0, 1, 0xa913});
  const Bytes non_nil_storage = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x23fc, 30, 40, 0, 0x4800, 0x23fc, 130, 240, 0, 0x4804,
      0x11fc, 0, 0x4810, 0x598f, 0x4878, 0x4900, 0x4878, 0x4800,
      0x4878, 0x4810, 0x4267, 0x4267, 0x2f3c, 0xffff, 0xffff,
      0x4267, 0x42a7, 0xa913});
  const Bytes short_storage = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x23fc, 30, 40, 0, 0x4800, 0x23fc, 130, 240, 0, 0x4804,
      0x11fc, 0, 0x4810, 0x203c, 0, 154, 0xa11e,
      0x598f, 0x2f08, 0x4878, 0x4800, 0x4878, 0x4810,
      0x4267, 0x4267, 0x42a7, 0x4267, 0x42a7, 0xa913});
  const Bytes invalid_behind = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x23fc, 30, 40, 0, 0x4800, 0x23fc, 130, 240, 0, 0x4804,
      0x11fc, 0, 0x4810, 0x598f, 0x42a7, 0x4878, 0x4800,
      0x4878, 0x4810, 0x4267, 0x4267, 0x4878, 0x4900,
      0x4267, 0x42a7, 0xa913});
  TextQuickDraw quickdraw;
  if (run(zero, invalid_bounds, {}, 100) != 126 ||
      run(zero, invalid_stack, {}, 100) != 126 ||
      run(zero, non_nil_storage, {}, 100, {}, nullptr, {}, nullptr, {}, &quickdraw) != 126 ||
      run(zero, short_storage, {}, 100, {}, nullptr, {}, nullptr, {}, &quickdraw) != 126 ||
      run(zero, invalid_behind, {}, 100, {}, nullptr, {}, nullptr, {}, &quickdraw) != 126)
    return 1;
  std::puts("68k NewWindow and NewCWindow direct and callable traps passed");
  return new_window_storage_test();
}
int dialog_backend_test() {
  Bytes zero(32);
  w32(zero, 0, 128); w32(zero, 4, 1024); w32(zero, 8, 16); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  w16(zero, 26, 0x3f3c); w16(zero, 28, 2); w16(zero, 30, 0xa9f0);
  for (unsigned trap : {0xa981u, 0xa978u, 0xa991u}) for (bool callable : {false, true}) {
    Bytes code = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x42a7, 0x42a7});
    const Bytes invoke = callable
        ? words({0x303c, trap, 0xa746, 0x4e90, 0xa9f4})
        : words({trap, 0xa9f4});
    code.insert(code.end(), invoke.begin(), invoke.end());
    int descriptors[2];
    if (pipe(descriptors) != 0) return 1;
    const int saved = dup(STDERR_FILENO);
    if (saved < 0 || dup2(descriptors[1], STDERR_FILENO) < 0) {
      if (saved >= 0) close(saved);
      close(descriptors[0]); close(descriptors[1]);
      return 1;
    }
    close(descriptors[1]);
    TextQuickDraw qd;
    const int status = run(zero, code, {}, 200, {}, nullptr, {}, nullptr, {}, &qd);
    std::fflush(stderr);
    const int restored = dup2(saved, STDERR_FILENO);
    close(saved);
    std::string diagnostic;
    char buffer[1024];
    ssize_t count;
    while ((count = read(descriptors[0], buffer, sizeof(buffer))) > 0)
      diagnostic.append(buffer, count);
    close(descriptors[0]);
    const char* name = trap == 0xa981 ? "DrawDialog" : trap == 0xa978 ? "UpdateDialog" : "ModalDialog";
    if (restored < 0 || status != 126 ||
        diagnostic.find(std::string(name) + " requires integrated dialog presentation") == std::string::npos ||
        diagnostic.find("COCAINE_CLASSIC_INTEGRATED=1") == std::string::npos) {
      std::fprintf(stderr, "68k dialog backend diagnostic failed: %s callable=%d status=%d\n%s",
                   name, callable, status, diagnostic.c_str());
      return 1;
    }
  }
  std::puts("68k dialog backend failures explain the required presentation mode");
  return 0;
}
