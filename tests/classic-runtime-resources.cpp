#include "classic-runtime-support.h"

int resource_disk_size_test() {
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 64); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  for (unsigned mode : {0u, 1u, 2u}) {
    for (unsigned scenario = 0; scenario < 8; ++scenario) {
      Bytes code = words({0, 1, 0x2e0f});
      std::vector<unsigned> failures;
      auto emit = [&](std::initializer_list<unsigned> list) {
        const Bytes bytes = words(list);
        code.insert(code.end(), bytes.begin(), bytes.end());
      };
      auto equal = [&] {
        emit({0x6600, 0});
        failures.push_back(code.size() - 2);
      };
      if (scenario < 6) {
        if (scenario == 2) emit({0x11fc, 0, 0x0a5e});
        emit({0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 7, 0xa9a0, 0x245f});
        if (scenario == 0) emit({0x204a, 0x7020, 0xa024}); // resize memory only
        if (scenario == 1) emit({0x204a, 0xa02b});        // emptied resource handle
        if (scenario == 4) emit({0x2f0a, 0xa992});        // DetachResource
        if (scenario == 5) emit({0x2f0a, 0xa9a3});        // ReleaseResource
      } else if (scenario == 6) emit({0x7020, 0xa122, 0x2448});
      else emit({0x95ca});                               // nil handle
      emit({0x31fc, 0x1357, 0x0220, 0x11fc, 0, 0x0a5e});
      if (mode == 1) emit({0x303c, 0xa9a5, 0xa746});
      emit({0x598f, 0x2f0a});
      unsigned glue = 0;
      if (mode == 0) emit({0xa9a5});
      else if (mode == 1) emit({0x4e90});
      else {
        emit({0x4eba, 0});
        glue = code.size() - 2;
      }
      const bool valid = scenario < 4;
      emit({0x201f, 0x0c80, valid ? 0u : 0xffffu,
            valid ? (scenario == 3 ? 0u : 6u) : 0xffffu}); equal();
      emit({0x0c78, valid ? 0u : 0xff40u, 0x0a60}); equal();
      emit({0x0c78, 0x1357, 0x0220}); equal();
      emit({0x0c38, 0, 0x0a5e}); equal();
      if (scenario == 1 || scenario == 2) { emit({0x4a92}); equal(); }
      emit({0xbfc7}); equal();
      emit({0x4e75});
      const unsigned failure = code.size();
      emit({0xafff});
      for (unsigned branch : failures) w16(code, branch, failure - branch);
      if (glue) w16(code, glue, code.size() - glue);
      emit({0xada5, 0xafff});
      if (run(zero, code, {}, 300,
          {{0x54455354, 7, scenario == 3 ? Bytes{} : words({0x1234, 0x5678, 0x9abc}),
            (uint8_t)(scenario == 2 ? 1 : 0)}}) != 0) return 1;
    }
  }
  for (unsigned stack : {0x00101001u, 0x00fffffcu})
    if (run(zero, words({0, 1, 0x2e7c, stack >> 16, stack & 0xffff, 0xa9a5}),
            {}, 20) != 126) return 1;
  std::puts("68k resource disk size, unloaded/compressed, detached and invalid handle checks passed");
  return 0;
}
int resource_attributes_test() {
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 64); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  for (unsigned mode : {0u, 1u, 2u}) {
    for (unsigned scenario = 0; scenario < 10; ++scenario) {
      const uint8_t attributes = scenario == 0 ? 0xa8 : scenario == 1 ? 0xe9 :
                                 scenario == 9 ? 0 : 0x28;
      const bool valid = scenario < 3 || scenario == 9;
      Bytes code = words({0, 1, 0x2e0f});
      std::vector<unsigned> failures;
      auto emit = [&](std::initializer_list<unsigned> list) {
        const Bytes bytes = words(list);
        code.insert(code.end(), bytes.begin(), bytes.end());
      };
      auto equal = [&] {
        emit({0x6600, 0});
        failures.push_back(code.size() - 2);
      };
      if (scenario < 5 || scenario > 7) {
        if (scenario == 1) emit({0x11fc, 0, 0x0a5e});
        emit({0x598f, 0x2f3c, 0x5445, 0x5354, 0x3f3c, 7, 0xa9a0, 0x245f});
        if (scenario == 0) emit({0x204a, 0xa029, 0xa04a}); // handle state != map attributes
        if (scenario == 2) emit({0x204a, 0xa02b});
        if (scenario == 3) emit({0x2f0a, 0xa992});
        if (scenario == 4) emit({0x2f0a, 0xa9a3});
        if (scenario == 8) emit({0x24bc, 0x1234, 0x5678}); // corrupted master pointer
      } else if (scenario == 5) emit({0x7004, 0xa122, 0x2448});
      else if (scenario == 6) emit({0x95ca});
      else emit({0x247c, 0xdead, 0xbeef});
      emit({0x31fc, 0x1357, 0x0220, 0x31fc, 0xff40, 0x0a60,
            0x11fc, 0, 0x0a5e});
      if (mode == 1) emit({0x303c, 0xa9a6, 0xa746});
      emit({0x3f3c, 0xbeef, 0x2f0a});
      unsigned glue = 0;
      if (mode == 0) emit({0xa9a6});
      else if (mode == 1) emit({0x4e90});
      else {
        emit({0x4eba, 0});
        glue = code.size() - 2;
      }
      emit({0x7000, 0x301f, 0x0c80, 0, valid ? (unsigned)attributes : 0u}); equal();
      emit({0x0c78, valid ? 0u : 0xff40u, 0x0a60}); equal();
      emit({0x0c78, 0x1357, 0x0220}); equal();
      emit({0x0c38, 0, 0x0a5e}); equal();
      if (scenario == 1 || scenario == 2) { emit({0x4a92}); equal(); }
      emit({0xbfc7}); equal();
      emit({0x4e75});
      const unsigned failure = code.size();
      emit({0xafff});
      for (unsigned branch : failures) w16(code, branch, failure - branch);
      if (glue) w16(code, glue, code.size() - glue);
      emit({0xada6, 0xafff});
      if (run(zero, code, {}, 300, {{0x54455354, 7, words({0x1234}), attributes}}) != 0)
        return 1;
    }
  }
  for (unsigned stack : {0x00101001u, 0x00fffffcu})
    if (run(zero, words({0, 1, 0x2e7c, stack >> 16, stack & 0xffff, 0xa9a6}),
            {}, 20) != 126) return 1;
  std::puts("68k resource map attributes, unloaded resources and invalid handle checks passed");
  return 0;
}
int open_df_directory_test() {
  struct DirectoryFileManager : FakeFileSystem {
    uint32_t expected_directory = 0;
    unsigned opens = 0, closes = 0;
    bool bad = false;
    bool call_file_manager(const char* routine, std::span<ClassicFileArgument> arguments,
                           uint32_t& result) override {
      if (arguments.empty() || !arguments[0].pointer) return false;
      Bytes& block = arguments[0].bytes;
      if (std::string(routine) == "PBCloseSync") {
        ++closes;
        if (r16(block, 24) != 8) bad = true;
        result = 0;
        return true;
      }
      if (std::string(routine) != "PBHOpenDFSync") return false;
      ++opens;
      if (block.size() != 80 || r32(block, 48) != expected_directory) bad = true;
      const auto name = std::find_if(arguments[0].links.begin(), arguments[0].links.end(),
          [](const auto& link) { return link.first == 18; });
      const Bytes expected_name{4, 'd', 'a', 't', 'a'};
      if (name == arguments[0].links.end() ||
          arguments[name->second].bytes.size() < 5 ||
          !std::equal(expected_name.begin(), expected_name.end(),
                      arguments[name->second].bytes.begin())) bad = true;
      w32(block, 48, 0x99999999);
      w16(block, 24, 8);
      result = (uint32_t)(int32_t)error;
      return true;
    }
  };
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 64); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  for (bool hierarchical : {false, true}) {
    for (bool callable : {false, true}) {
      for (int16_t error : {int16_t(0), int16_t(-43)}) {
        DirectoryFileManager filesystem;
        filesystem.expected_directory = hierarchical ? 0xdf : 0;
        filesystem.error = error;
        const unsigned trap = hierarchical ? 0xa260 : 0xa060;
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
        emit({0x23fc, 0x0464, 0x6174, 0x0010, 0x1100,
              0x13fc, 'a', 0x0010, 0x1104});
        if (callable) emit({0x303c, trap, 0xa346, 0x2448, 0x323c, trap});
        emit({0x207c, 0x0010, 0x1000,
              0x217c, 0x0010, 0x1100, 18, 0x217c, 0, 0xdf, 48, 0x701a});
        emit({callable ? 0x4e92u : trap});
        emit({0x0c80, error ? 0xffffu : 0u, (unsigned)(uint16_t)error}); equal();
        emit({0x0c68, (unsigned)(uint16_t)error, 16}); equal();
        emit({0x0ca8, hierarchical ? 0x9999u : 0u,
              hierarchical ? 0x9999u : 0xdfu, 48}); equal();
        emit({0x4e75});
        const unsigned failure = code.size();
        emit({0xafff});
        for (unsigned branch : failures) w16(code, branch, failure - branch);
        if (run(zero, code, {}, 200, {}, &filesystem) != 0 || filesystem.bad ||
            filesystem.opens != 1 || filesystem.closes != (error ? 0u : 1u)) return 1;
      }
    }
  }
  std::puts("68k OpenDF current-directory normalization and hierarchical preservation checks passed");
  return 0;
}
