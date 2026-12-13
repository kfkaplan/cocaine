#include "classic-runtime-support.h"

int alert_trace_test() {
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 512); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  const Bytes guest = words({
    0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0xa9cc,
    0x42a7, 0xa97b,                           // initialize the Dialog Manager
    0x2b7c, 0x0341, 0x220d, 0xff00,           // Pascal parameter: A, quote, CR
    0x486d, 0xff00, 0x42a7, 0x42a7, 0x42a7, 0xa98b,
    0x558f, 0x3f3c, 42, 0x42a7, 0xa985       // Alert without a presenter
  });
  Bytes items(18);
  w16(items, 6, 20); w16(items, 8, 30); w16(items, 10, 40); w16(items, 12, 100);
  items[14] = 8; items[15] = 2; items[16] = '^'; items[17] = '0';
  for (bool trace : {false, true}) {
    int descriptors[2];
    if (pipe(descriptors) != 0) return 1;
    const int saved = dup(STDERR_FILENO);
    if (saved < 0 || dup2(descriptors[1], STDERR_FILENO) < 0) {
      if (saved >= 0) close(saved);
      close(descriptors[0]);
      close(descriptors[1]);
      return 1;
    }
    close(descriptors[1]);
    const int result = run(zero, guest, {}, 100,
        {{0x414c5254, 42, words({20, 30, 100, 200, 43, 0x4444})},
         {0x4449544c, 43, items}}, nullptr, {}, nullptr, {}, nullptr, {},
        classic_sound::make_input_capture, classic_sound::record_input_dialog, trace);
    std::fflush(stderr);
    const bool restored = dup2(saved, STDERR_FILENO) >= 0;
    close(saved);
    if (!restored) {
      close(descriptors[0]);
      return 1;
    }
    std::string log;
    char buffer[1024];
    ssize_t count;
    while ((count = read(descriptors[0], buffer, sizeof(buffer))) > 0) log.append(buffer, count);
    close(descriptors[0]);
    if (result != 126 ||
        log.find("requires integrated QuickDraw presentation") == std::string::npos ||
        (log.find("item 1 text=\"A\\\"\\x0d\"") != std::string::npos) != trace) return 1;
  }
  struct FilterPresentation : CloseIntegratedPresentation {
    unsigned selections = 0;
    bool take_close_request(bool& requested) override {
      requested = false;
      return true;
    }
    bool draw_dialog(uint32_t, std::span<ClassicIntegratedAlertItem>) override {
      return true;
    }
    bool run_dialog(uint32_t, std::span<ClassicIntegratedAlertItem>, int16_t,
                    int16_t& selected, ClassicInputEvent& event) override {
      ++selections;
      selected = 2;
      event = {};
      event.what = 1;
      event.modifiers = 0x0080;
      return true;
    }
  };
  Bytes buttons(34);
  w16(buttons, 0, 1);
  for (unsigned i = 0; i < 2; ++i) {
    const unsigned start = 2 + i * 16;
    w16(buttons, start + 4, 20); w16(buttons, start + 6, 10 + i * 50);
    w16(buttons, start + 8, 40); w16(buttons, start + 10, 50 + i * 50);
    buttons[start + 12] = 4; buttons[start + 13] = 1;
    buttons[start + 14] = i ? 'B' : 'A';
  }
  for (bool callable : {false, true}) {
    Bytes code = words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
                       0xa930, 0xa9cc, 0x42a7, 0xa97b, 0x2b4f, 0xfff8});
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list); code.insert(code.end(), bytes.begin(), bytes.end());
    };
    const Bytes filter = words({0x5278, 0x4900, 0x1f7c, 0, 16,
        0x206f, 8, 0x0c50, 6, 0x670e, 0x206f, 4, 0x30bc, 2,
        0x1f7c, 1, 16, 0x225f, 0x4fef, 12, 0x4ed1});
    for (unsigned i = 0; i < filter.size(); i += 2)
      emit({0x31fc, r16(filter, i), 0x4800 + i});
    emit({0x558f, 0x3f3c, 42, 0x4878, 0x4800});
    if (callable) emit({0x303c, 0xa985, 0xa746, 0x4e90});
    else emit({0xa985});
    std::vector<unsigned> failures;
    auto equal = [&] {
      emit({0x6600, 0});
      failures.push_back(code.size() - 2);
    };
    emit({0x301f, 0x0c40, 2}); equal();
    emit({0xbfed, 0xfff8}); equal();
    emit({0x0c78, 2, 0x4900}); equal();
    emit({0x598f, 0xa924, 0x201f, 0x4a80}); equal();
    emit({0xa9f4});
    const unsigned failure = code.size(); emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    FilterPresentation presentation;
    TextQuickDraw qd;
    if (run(zero, code, {}, 1500,
        {{0x414c5254, 42, words({20, 30, 100, 200, 43, 0x4444})},
         {0x4449544c, 43, buttons}}, nullptr, {}, &presentation, {}, &qd) != 0 ||
        presentation.selections != 1) {
      std::fprintf(stderr, "68k Alert filter selection/lifetime failed: callable=%d\n", callable);
      return 1;
    }
  }
  std::puts("68k headless substituted alert trace checks passed");
  return 0;
}
int grow_zone_test() {
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 512); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  for (unsigned scenario : {0u, 1u, 2u, 3u, 4u, 5u}) {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto equal = [&] {
      emit({0x6600, 0});
      failures.push_back(code.size() - 2);
    };
    const bool resize = scenario == 3, incremental = scenario == 5;
    const bool succeeds = scenario == 0 || resize || incremental;
    if (incremental) {
      for (unsigned i = 0; i < 80; ++i)
        emit({0x7010, 0xa122, 0x2b48, 0xfe00 + 4 * i}); // 80 small emergency handles
    } else emit({0x203c, 0, 1024, 0xa122, 0x2b48, 0xfff8});
    if (resize) {
      emit({0x7040, 0xa122, 0x2648, 0x2053, 0x20bc, 0x1234, 0x5678});
    }
    emit({0xa061, 0xa11e, 0x2448,             // fill the largest remaining block
          0x41fa, 0});
    const unsigned procedure_offset = code.size() - 2;
    if (scenario & 1) {
      emit({0x2848, 0x303c, 0xa04b, 0xa346, 0x2c48, 0x204c, 0x4e96});
    } else emit({0xa04b});
    emit({0x4a80}); equal();
    emit({0x4a78, 0x0220}); equal();
    emit({0x4aad, 0xfffc}); equal();           // installing does not invoke it
    if (scenario == 2) emit({0x91c8, 0xa04b}); // NIL removes it
    emit({0x21fc, 0x1122, 0x3344, 0x0328, 0x2e0f});
    if (resize) emit({0x204b, 0x203c, 0, 512, 0xa024});
    else emit({0x203c, 0, incremental ? 1280u : 64u, 0xa11e});
    emit({0x0c80, succeeds ? 0u : 0xffffu, succeeds ? 0u : 0xff94u}); equal();
    emit({0x0c78, succeeds ? 0u : 0xff94u, 0x0220}); equal();
    emit({0xbfc7}); equal();
    emit({0x0cb8, 0x1122, 0x3344, 0x0328}); equal();
    if (scenario == 4) {
      emit({0x4aad, 0xfffc, 0x6700, 0});
      failures.push_back(code.size() - 2);
      emit({0x0cad, 0, 128, 0xfffc, 0x6400, 0});
      failures.push_back(code.size() - 2);
    } else {
      emit({0x0cad, 0, incremental ? 80u : scenario == 0 ? 2u : scenario == 2 ? 0u : 1u,
            0xfffc}); equal();
    }
    if (scenario != 2) {
      emit({0x0cad, 0, resize ? 512u : incremental ? 1280u : 64u, 0xfff0}); equal();
      if (resize) {
        emit({0xb7ed, 0xffec}); equal();       // GZSaveHnd identifies resized handle
        emit({0x2053, 0x0c90, 0x1234, 0x5678}); equal();
        emit({0x204b, 0xa025, 0x0c80, 0, 512}); equal();
        emit({0x0c6d, 0xff90, 0xffea}); equal(); // protected EmptyHandle: memPurErr
      } else {
        emit({0x4aad, 0xffec}); equal();
      }
    }
    emit({0x4e75});
    const unsigned failure = code.size();
    emit({0xafff});
    w16(code, procedure_offset, code.size() - procedure_offset);
    emit({0x52ad, 0xfffc, 0x202f, 4, 0x2b40, 0xfff0,
          0x2b78, 0x0328, 0xffec});
    if (resize) {
      emit({0x2078, 0x0328, 0xa02b, 0x3b40, 0xffea});
    }
    if (scenario == 0) {
      emit({0x0cad, 0, 1, 0xfffc, 0x6700, 0});
      const unsigned first_call = code.size() - 2;
      emit({0x206d, 0xfff8, 0xa023});
      w16(code, first_call, code.size() - first_call);
    } else if (resize) emit({0x206d, 0xfff8, 0xa023});
    else if (incremental) {
      emit({0x202d, 0xfffc, 0x5380, 0xd080, 0xd080,
            0x41ed, 0xfe00, 0x2070, 0x0800, 0xa023});
    }
    if (scenario == 4) {
      // Self-terminate at 128 calls even without the host guard, so this regression cannot hang.
      emit({0x7001, 0x0cad, 0, 128, 0xfffc, 0x6502, 0x7000, 0x2f40, 8});
    } else emit({0x2f7c, 0, incremental ? 16u : succeeds ? 1024u : 0u, 8});
    emit({0x205f, 0x588f, 0x4ed0});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    if (scenario == 4) {
      int descriptors[2];
      if (pipe(descriptors) != 0) return 1;
      const int saved = dup(STDERR_FILENO);
      if (saved < 0 || dup2(descriptors[1], STDERR_FILENO) < 0) {
        if (saved >= 0) close(saved);
        close(descriptors[0]); close(descriptors[1]);
        return 1;
      }
      close(descriptors[1]);
      const int result = run(zero, code, {}, 1000);
      std::fflush(stderr);
      const bool restored = dup2(saved, STDERR_FILENO) >= 0;
      close(saved);
      if (!restored) { close(descriptors[0]); return 1; }
      std::string log;
      char buffer[1024];
      ssize_t count;
      while ((count = read(descriptors[0], buffer, sizeof(buffer))) > 0) log.append(buffer, count);
      close(descriptors[0]);
      if (result != 0 || log.find("grow-zone callback made no heap progress") == std::string::npos)
        return 1;
    } else if (run(zero, code, {}, 1000) != 0) return 1;
  }
  std::puts("68k grow-zone registration, retry, refusal, removal, progress guard and protected-resize checks passed");
  return 0;
}
int memory_reservation_test() {
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 64); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  for (const Bytes& startup : {
           words({0, 1, 0x7010, 0xa040, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0x4e75}),
           words({0, 1, 0x486d, 0xffc0, 0xa86e, 0x7010, 0xa040, 0xa8fe, 0xa912, 0x4e75}),
           words({0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0x7010, 0xa040, 0xa912, 0x4e75})}) {
    if (run(zero, startup, {}, 1000) != 0) return 1;
  }
  for (bool system : {false, true}) {
    for (bool callable : {false, true}) {
      Bytes code = words({0, 1});
      std::vector<unsigned> failures;
      auto emit = [&](std::initializer_list<unsigned> list) {
        const Bytes bytes = words(list);
        code.insert(code.end(), bytes.begin(), bytes.end());
      };
      auto equal = [&] {
        emit({0x6600, 0});
        failures.push_back(code.size() - 2);
      };
      const unsigned handle = system ? 0xa522 : 0xa122;
      const unsigned pointer = system ? 0xa51e : 0xa11e;
      const unsigned free = system ? 0xa41c : 0xa01c;
      const unsigned reserve = system ? 0xa440 : 0xa040;
      auto reserve_call = [&](unsigned size, bool from_d5 = false) {
        if (callable) emit({0x303c, reserve, 0xa346, 0x2248});
        if (from_d5) emit({0x2005});
        else emit({0x203c, size >> 16, size & 0xffff});
        emit({callable ? 0x4e91u : reserve});
      };
      emit({0x7020, handle, 0x2448, 0x2812, 0x2052, 0x20bc, 0x1122, 0x3344,
            0x7020, handle, 0x2648, 0x2613, 0xa029,
            0x7020, pointer, 0x2848, 0x20bc, 0x8877, 0x6655,
            0x7020, handle, 0x2c48, 0x2c16, 0x2056, 0x20bc, 0x5566, 0x7788,
            free, 0x2400});
      reserve_call(16);
      emit({0x4a80}); equal();
      emit({0x4a78, 0x0220}); equal();
      emit({free, 0xb082}); equal();           // reservation allocates nothing
      emit({0xb693}); equal();                 // locked handle remains fixed
      emit({0xbc96, 0x6400, 0});                // upper handle moved upward
      failures.push_back(code.size() - 2);
      emit({0x2052, 0x0c90, 0x1122, 0x3344}); equal();
      emit({0x2056, 0x0c90, 0x5566, 0x7788}); equal();
      emit({0x0c94, 0x8877, 0x6655}); equal();
      emit({0x7010, handle, 0x2050, 0xb1c4}); equal(); // gap below locked/pointer storage
      reserve_call(0xffffffff);
      emit({0x0c80, 0xffff, 0xff94}); equal();
      emit({0x0c78, 0xff94, 0x0220}); equal();
      reserve_call(0);
      emit({0x4a80}); equal();
      emit({0x204e, 0xa049, free, 0x0680, 0, 16, 0x2a00});
      reserve_call(0, true);                   // must purge to satisfy this request
      emit({0x4a80}); equal();
      emit({0x4a96}); equal();
      emit({0xb693}); equal();
      emit({0x21fc, 0, 0x1000, 0x0118});
      reserve_call(0);
      emit({0x0c80, system ? 0u : 0xffffu, system ? 0u : 0xff94u}); equal();
      emit({0x4e75});
      const unsigned failure = code.size();
      emit({0xafff});
      for (unsigned branch : failures) w16(code, branch, failure - branch);
      if (run(zero, code, {}, 1000) != 0) return 1;
    }
  }
  std::puts("68k ReserveMem low-gap relocation, locked/pointer barriers, purge and failure checks passed");
  return 0;
}
int application_limit_test() {
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 64); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  for (bool callable : {false, true}) {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto equal = [&] {
      emit({0x6600, 0});
      failures.push_back(code.size() - 2);
    };
    auto set_limit = [&](uint32_t limit, bool success) {
      if (callable) emit({0x303c, 0xa02d, 0xa346, 0x2248});
      emit({0x207c, limit >> 16, limit & 0xffff, callable ? 0x4e91u : 0xa02du});
      emit({0x0c80, success ? 0u : 0xffffu, success ? 0u : 0xff94u}); equal();
      emit({0x0c78, success ? 0u : 0xff94u, 0x0220}); equal();
    };
    emit({0x0cb8, 0x00d0, 0, 0x0130}); equal();
    emit({0x7020, 0xa122, 0x2448, 0x2052, 0x20bc, 0x1234, 0x5678,
          0xa01c, 0x2400, 0x21fc, 0, 0x1000, 0x0118});
    set_limit(0x00c00000, true);
    emit({0x0cb8, 0x00c0, 0, 0x0130}); equal();
    emit({0x42b8, 0x0118, 0xa063, 0x4a80}); equal();
    emit({0xa01c, 0xb082}); equal();           // lowering the ceiling cannot shrink the heap
    emit({0x2002, 0xa11e, 0x4a80}); equal();
    emit({0xd1c2, 0xb1fc, 0x00d0, 0}); equal(); // preexisting heap extends above new ceiling
    emit({0x2052, 0x0c90, 0x1234, 0x5678}); equal();
    set_limit(0x00d00000, true);
    set_limit(0x00d00001, false);
    emit({0x0cb8, 0x00d0, 0, 0x0130}); equal();
    set_limit(0x00c00001, true);               // limit denotes a byte, not an aligned allocation
    emit({0x0cb8, 0x00c0, 1, 0x0130}); equal();
    set_limit(0x00d00000, true);
    emit({0x21fc, 0, 0x1000, 0x02aa});
    set_limit(0x00c00000, false);
    emit({0x0cb8, 0x00d0, 0, 0x0130}); equal();
    emit({0x4e75});
    const unsigned failure = code.size();
    emit({0xafff});
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    if (run(zero, code, {}, 1000) != 0) return 1;
  }
  std::puts("68k SetApplLimit ceiling, nonshrinking heap, MaxApplZone and failure checks passed");
  return 0;
}
int os_trap_patching_test() {
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 128); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  struct Program {
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    void emit(std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    }
    void equal() {
      emit({0x6600, 0});
      failures.push_back(code.size() - 2);
    }
    unsigned lea(unsigned reg) {
      emit({0x41fa | (reg << 9), 0});
      return code.size() - 2;
    }
    void bind(unsigned operand) { w16(code, operand, code.size() - operand); }
    void get(unsigned op, unsigned number) { emit({0x203c, number >> 16, number & 0xffff, op}); }
    void set(unsigned op, unsigned number, unsigned reg, bool callable = false) {
      if (callable) emit({0x303c, op, 0xa346, 0x2248});
      emit({0x2048 | reg, 0x203c, number >> 16, number & 0xffff, callable ? 0x4e91u : op});
      emit({0x4a80}); equal();
    }
    void finish(bool expecting_error = false) {
      emit({0x4e75});
      const unsigned failure = code.size();
      // Assertions in error fixtures must not look like the expected error.
      emit({expecting_error ? 0xa9f4u : 0xafffu});
      for (unsigned branch : failures) w16(code, branch, failure - branch);
    }
  };
  for (unsigned setter : {0xa047u, 0xa247u}) {
    for (bool callable : {false, true}) {
      for (bool return_a0 : {false, true}) {
        Program p;
        p.emit({0xa11a, 0xb1fc, 0, 0}); p.equal(); // each runtime starts unpatched
        p.get(0xa346, 0xa11a); p.emit({0x2648});
        const unsigned patch = p.lea(4);
        p.set(setter, 0x1a, 4, callable);
        p.get(0xa346, 0xa11a); p.emit({0xb1cc}); p.equal();
        p.get(0xa046, 0xa01a); p.emit({0xb1cc}); p.equal();
        p.emit({0x2b4f, 0xfff0});
        for (unsigned result : {0x12340000u, 0x12348000u, 0x12340001u}) {
          p.emit({0x2b7c, result >> 16, result & 0xffff, 0xfffc,
                  0x223c, 0x1122, 0x3344, 0x243c, 0x2345, 0x6789,
                  0x207c, 0x1234, 0x5678, 0x227c, 0x3456, 0x7890,
                  0x247c, 0x4567, 0x89a0, return_a0 ? 0xa11au : 0xa01au,
                  0x40c3, 0x0243, 0x001f});
          p.emit({0x0c80, result >> 16, result & 0xffff}); p.equal();
          p.emit({0x0c81, 0x1122, 0x3344}); p.equal();
          p.emit({0x0c82, 0x2345, 0x6789}); p.equal();
          p.emit({0xb1fc, return_a0 ? 0x5566u : 0x1234u,
                  return_a0 ? 0x7788u : 0x5678u}); p.equal();
          p.emit({0xb3fc, 0x3456, 0x7890}); p.equal();
          p.emit({0xb5fc, 0x4567, 0x89a0}); p.equal();
          p.emit({0x0cad, 0x1122, return_a0 ? 0xa11au : 0xa01au, 0xfff8}); p.equal();
          const unsigned ccr = !(result & 0xffff) ? 0x14 : (result & 0x8000) ? 0x18 : 0x10;
          p.emit({0x0c43, ccr}); p.equal();
          p.emit({0xbfed, 0xfff0}); p.equal();
        }
        if (callable) {
          for (unsigned getter : {0xa046u, 0xa146u, 0xa346u}) {
            p.get(0xa346, getter);
            p.emit({0x2248, 0x303c, 0x1a, 0x4e91, 0xb1cc}); p.equal();
          }
          // A raw JSR to the address is not an A-line call: no dispatcher saves.
          p.get(0xa346, 0xa11a); p.emit({0x2248, 0x4e91, 0x40c3, 0x0243, 0x001f});
          p.emit({0x0c81, 0xdead, 0xbeef}); p.equal();
          p.emit({0x0c82, 0xdead, 0xbeef}); p.equal();
          p.emit({0x0c43, 0x001f}); p.equal();
          p.emit({0xbfed, 0xfff0}); p.equal();
        }
        p.set(setter, 0x1a, 3, callable);
        p.get(0xa346, 0xa11a); p.emit({0xb1cb}); p.equal();
        p.emit({0xa11a, 0xb1fc, 0, 0}); p.equal();
        p.finish();
        p.bind(patch);
        p.emit({0x2b41, 0xfff8, 0x223c, 0xdead, 0xbeef, 0x243c, 0xdead, 0xbeef,
                0x207c, 0x5566, 0x7788, 0x227c, 0x6677, 0x8899,
                0x247c, 0x7788, 0x99aa, 0x202d, 0xfffc, 0x003c, 0x001f, 0x4e75});
        if (run(zero, p.code, {}, 2000) != 0) return 1;
      }
    }
  }
  for (bool callable : {false, true}) {
    Program p;
    p.emit({0xa01c, 0x2e00, 0xa41c, 0x2c00, 0x42ad, 0xfffc, 0x42ad, 0xfff8});
    p.get(0xa346, 0xa01c); p.emit({0x2648});
    const unsigned head = p.lea(4), tail = p.lea(6);
    p.set(0xa047, 0x1c, 4, callable);
    p.get(0xa346, 0xa41c); p.emit({0xb1cc}); p.equal();
    p.set(0xa247, 0xa41c, 6, callable);
    p.get(0xa346, 0xa01c); p.emit({0xb1ce}); p.equal();
    p.emit({0xa01c, 0xb087}); p.equal();
    p.emit({0x223c, 0xcafe, 0xbabe, 0xa41c, 0xb086}); p.equal();
    p.emit({0x0cad, 0xcafe, 0xa41c, 0xfff4}); p.equal();
    p.emit({0x0cad, 0, 2, 0xfffc}); p.equal();
    p.emit({0x0cad, 0, 2, 0xfff8}); p.equal();
    p.emit({0x323c, 0xa41c, 0x4e94, 0xb086}); p.equal(); // raw JSR supplies flags in D1
    p.set(0xa247, 0x1c, 4, callable);
    p.emit({0xa01c, 0xb087}); p.equal();
    p.emit({0x0cad, 0, 4, 0xfffc}); p.equal();
    p.emit({0x0cad, 0, 2, 0xfff8}); p.equal();
    p.set(0xa047, 0x1c, 3, callable);
    p.get(0xa346, 0xa01c); p.emit({0xb1cb}); p.equal();
    p.emit({0xa41c, 0xb086}); p.equal();
    p.finish();
    p.bind(head);
    p.emit({0x52ad, 0xfffc, 0x2b41, 0xfff4, 0x4ed3}); // head chains with JMP
    p.bind(tail);
    p.emit({0x4e94, 0x52ad, 0xfff8, 0x223c, 0xdead, 0xbeef, 0x4e75}); // tail uses JSR
    if (run(zero, p.code, {}, 1000) != 0) return 1;
  }
  {
    Program p;
    p.get(0xa346, 0xa11a); p.emit({0x2648});
    const unsigned patch = p.lea(4);
    p.set(0xa247, 0x1a, 4);
    p.emit({0x207c, 0x1234, 0x5678, 0xa01a, 0xb1fc, 0x1234, 0x5678}); p.equal();
    p.emit({0xa11a, 0xb1fc, 0, 0}); p.equal();
    p.set(0xa247, 0x1a, 3);
    p.finish(); p.bind(patch); p.emit({0x4ed3});
    if (run(zero, p.code, {}, 200) != 0) return 1;
  }
  for (const auto& test : std::initializer_list<std::pair<unsigned, bool>>{
           {0x4f, false}, {0x50, true}, {0x53, true}, {0x54, false},
           {0x55, true}, {0x56, true}, {0x57, false}, {0x58, true},
           {0xa254, false}, {0xaba0, true}}) {
    for (unsigned setter : {0xa047u, 0xa147u}) {
      Program p;
      const auto [number, toolbox] = test;
      const unsigned index = number & 0x1ff;
      p.get(toolbox ? 0xa746 : 0xa346, index); p.emit({0x2648});
      p.get(toolbox ? 0xa346 : 0xa746, index); p.emit({0x2848});
      const unsigned patch = p.lea(6);
      p.set(setter, number, 6, setter == 0xa147);
      p.get(toolbox ? 0xa746 : 0xa346, index); p.emit({0xb1ce}); p.equal();
      p.get(toolbox ? 0xa346 : 0xa746, index); p.emit({0xb1cc}); p.equal();
      p.set(setter, number, 3);
      p.get(toolbox ? 0xa746 : 0xa346, index); p.emit({0xb1cb}); p.equal();
      p.finish(); p.bind(patch); p.emit({0x4e75});
      if (run(zero, p.code, {}, 500) != 0) return 1;
    }
  }
  {
    Program p;
    p.emit({0x42ad, 0xfffc});
    p.get(0xa746, 0xa86a); p.emit({0x2648});
    p.get(0xa346, 0xa06a); p.emit({0x2c48});
    const unsigned patch = p.lea(4);
    for (unsigned step = 0; step < 4; ++step) {
      p.set(step == 0 || step == 3 ? 0xa647 : 0xa047, 0xa86a, step % 2 ? 3 : 4);
      p.emit({0x558f, 0x2f3c, 0x1234, 0x5678, 0xa86a, 0x301f, 0x0c40, 0x1234});
      p.equal();
      p.emit({0x0cad, 0, step < 2 ? 1u : 2u, 0xfffc}); p.equal();
      p.get(0xa346, 0xa06a); p.emit({0xb1ce}); p.equal();
    }
    p.finish(); p.bind(patch); p.emit({0x52ad, 0xfffc, 0x4ed3});
    if (run(zero, p.code, {}, 500) != 0) return 1;
  }
  {
    Program p;
    const unsigned outer = p.lea(4), inner = p.lea(6);
    p.set(0xa247, 0xae, 4);
    p.set(0xa247, 0x1a, 6);
    p.emit({0x207c, 0x3456, 0x7890, 0xa0ae, 0x4a80}); p.equal();
    p.emit({0xb1fc, 0x3456, 0x7890}); p.equal();
    p.emit({0x0cad, 0x1234, 0x5678, 0xfff4}); p.equal();
    p.emit({0x0c6d, 0xa0ae, 0xfffa}); p.equal();
    p.finish();
    p.bind(outer); p.emit({0xa11a, 0x2b48, 0xfff4, 0x2b41, 0xfff8, 0x4e75});
    p.bind(inner); p.emit({0x207c, 0x1234, 0x5678, 0x7000, 0x4e75});
    if (run(zero, p.code, {}, 500) != 0) return 1;
  }
  for (unsigned target : {0u, 1u, 0x01000000u, 0x01000001u}) {
    Program p;
    p.get(0xa346, 0xa11a); p.emit({0x2648});
    p.emit({0x287c, target >> 16, target & 0xffff});
    p.set(0xa047, 0x1a, 4);
    p.get(0xa346, 0x1a); p.emit({0xb1cc}); p.equal();
    p.set(0xa247, 0x1a, 3);
    p.emit({0xa11a, 0xb1fc, 0, 0}); p.equal();
    p.set(0xa047, 0x1a, 4);
    p.emit({0xa11a}); p.finish(true);
    if (run(zero, p.code, {}, 100) != 126) return 1;
  }
  for (unsigned stack : {1u, 34u, 0x01000004u}) {
    Program p;
    const unsigned patch = p.lea(4);
    p.set(0xa247, 0x1a, 4);
    p.emit({0x2e7c, stack >> 16, stack & 0xffff, 0xa11a});
    p.finish(true); p.bind(patch); p.emit({0x7000, 0x4e75});
    if (run(zero, p.code, {}, 100) != 126) return 1;
  }
  {
    Program p;
    const unsigned patch = p.lea(4);
    p.set(0xa247, 0x1a, 4);
    p.emit({0xa11a}); p.finish(true);
    p.bind(patch); p.emit({0x508f, 0x4ef9, 0, 0x2250});
    if (run(zero, p.code, {}, 100) != 126) return 1;
  }
  {
    Program p;
    p.emit({0xa11a, 0xb1fc, 0, 0}); p.equal();
    p.get(0xa346, 0xae); p.emit({0x2648});
    p.get(0xa746, 0xa89f); p.emit({0xb1cb}); p.equal();
    p.finish();
    if (run(zero, p.code, {}, 100) != 0) return 1;
  }
  std::puts("68k legacy/OS trap patch selection, ABI, chains, nesting, restoration and invalid entries passed");
  return 0;
}
