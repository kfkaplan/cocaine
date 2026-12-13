#include "classic-runtime-support.h"

namespace {
int eject_test() {
  struct EjectFileSystem : FakeFileSystem {
    int16_t volume = 0, lookup_error = 0;
    bool named = false, bad = false, bridge_failure = false;
    unsigned lookups = 0;
    bool call_file_manager(const char* routine, std::span<ClassicFileArgument> args,
                           uint32_t& result) override {
      ++lookups;
      if (std::string(routine) != "PBHGetVInfoSync" || args.size() != (named ? 2u : 1u) ||
          args[0].bytes.size() != 122 || (int16_t)r16(args[0].bytes, 22) != volume ||
          (int16_t)r16(args[0].bytes, 28) != (named ? -1 : 0)) {
        bad = true;
        return false;
      }
      if (named) {
        if (args[0].links.size() != 1 || args[0].links[0].first != 18 ||
            args[0].links[0].second != 1 ||
            args[1].bytes.size() < 32 ||
            !std::equal(args[1].bytes.begin(), args[1].bytes.begin() + 5, "\4Test")) {
          bad = true;
          return false;
        }
        args[1].bytes[1] = 'X'; // Lookup output must not overwrite the caller's name.
      }
      if (bridge_failure) return false;
      result = (uint32_t)(int32_t)lookup_error;
      return true;
    }
  };
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 64); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  for (bool named : {false, true})
    for (bool async : {false, true})
      for (bool callable : {false, true})
        for (int16_t lookup_error : {int16_t(0), int16_t(-35), int16_t(-37), int16_t(-50),
                                    int16_t(-36)}) {
    if (async && callable) continue;
    EjectFileSystem fs;
    fs.named = named;
    fs.volume = named ? -100 : 0;
    fs.lookup_error = lookup_error;
    fs.bridge_failure = lookup_error == -36;
    const uint16_t expected = (uint16_t)(lookup_error ? lookup_error : -47);
    Bytes code = words({0, 1});
    std::vector<unsigned> failures;
    auto emit = [&](std::initializer_list<unsigned> list) {
      const Bytes bytes = words(list);
      code.insert(code.end(), bytes.begin(), bytes.end());
    };
    auto check = [&] { emit({0x6600, 0}); failures.push_back(code.size() - 2); };
    emit({0x207c, 0x0010, 0x1000,
          0x217c, 0x1234, 0x5678, 0, 0x317c, 0x3344, 20 + 4,
          0x317c, (uint16_t)fs.volume, 22});
    if (named)
      emit({0x23fc, 0x0454, 0x6573, 0x0010, 0x1100,
            0x13fc, 't', 0x0010, 0x1104, 0x217c, 0x0010, 0x1100, 18});
    unsigned completion_offset = 0;
    if (async) {
      emit({0x43fa, 0});
      completion_offset = code.size() - 2;
      emit({0x2149, 12});
    }
    if (callable)
      emit({0x303c, 0xa017, 0xa346, 0x2248, 0x207c, 0x0010, 0x1000, 0x4e91});
    else emit({async ? 0xa417u : 0xa017u});
    emit({0x0c40, expected}); check();
    emit({0x0c68, expected, 16}); check();
    emit({0x0ca8, 0x1234, 0x5678, 0}); check();
    emit({0x0c68, 0x3344, 24}); check();
    emit({0x0c68, (uint16_t)fs.volume, 22}); check();
    if (named) {
      emit({0x0cb9, 0x0454, 0x6573, 0x0010, 0x1100}); check();
    }
    if (async) {
      emit({0x0c79, 0x55aa, 0x0010, 0x1200}); check();
    }
    emit({0x4e75});
    const unsigned failure = code.size();
    emit({0xafff});
    if (async) {
      w16(code, completion_offset, code.size() - completion_offset);
      emit({0x0c40, expected}); check();
      emit({0x0c68, expected, 16}); check();
      emit({0x33fc, 0x55aa, 0x0010, 0x1200, 0x4e75});
    }
    for (unsigned branch : failures) w16(code, branch, failure - branch);
    const int status = run(zero, code, {}, 400, {}, &fs);
    if (status != 0 || fs.bad || fs.lookups != 1) {
      std::fprintf(stderr, "68k Eject: named=%d async=%d callable=%d lookup_error=%d "
                   "status=%d bad=%d lookups=%u\n",
                   named, async, callable, lookup_error, status, fs.bad, fs.lookups);
      return 1;
    }
  }
  return 0;
}
}

int standard_file_test() {
  if (eject_test() != 0) return 1;
  struct FileManager : FakeFileSystem {
    bool cancel = false, replace = false, navigate = false, filtering = false, root = false;
    bool native = false, reject = false, reported = false;
    unsigned dialogs = 0;
    bool native_standard_file_dialog() const override { return native; }
    bool get_volume(bool hierarchical, bool want_name, ClassicVolumeInfo& info) override {
      if (!FakeFileSystem::get_volume(hierarchical, want_name, info)) return false;
      if (root) info.directory_id = 2;
      return true;
    }
    bool standard_file_dialog(ClassicFileDialog& dialog) override {
      ++dialogs;
      if (dialog.confirm_replace) {
        dialog.selection = 1;
      } else if (root) {
        if (dialog.entries != std::vector<std::string>{" data"}) return false;
        dialog.selection = dialogs == 1 ? -1 : 0;
      } else if (cancel) {
        dialog.selection = 0;
      } else if (native) {
        if (reject && dialogs > 1) {
          reported = !dialog.error.empty();
          dialog.selection = 0;
        } else {
          dialog.volume = -100;
          dialog.directory = 567;
          dialog.name = "data";
          dialog.selection = 1;
        }
      } else if (navigate) {
        const auto expected = dialogs % 2 == 0 ? std::vector<std::string>{" data"} :
                                                 std::vector<std::string>{"+Child"};
        if (dialog.entries != expected) return false;
        if (dialogs == 2) dialog.selection = -1;
        else if (dialogs == 4) dialog.selection = -3;
        else if (dialog.save && dialogs == 6) {
          dialog.name = "data";
          dialog.selection = 1;
        } else dialog.selection = dialog.save ? 2 : 1;
      } else if (dialog.save) {
        dialog.name = "data";
        dialog.selection = 1;
      } else {
        if (dialog.entries != std::vector<std::string>{" data"}) return false;
        dialog.selection = 1;
      }
      return true;
    }
    bool call_file_manager(const char* routine, std::span<ClassicFileArgument> args,
                           uint32_t& result) override {
      result = 0;
      if (std::string(routine) == "PBHGetVInfoSync") {
        result = (uint32_t)(int32_t)-35;
        return true;
      }
      if (std::string(routine) != "PBGetCatInfoSync" || args.size() != 2) return false;
      Bytes& pb = args[0].bytes;
      Bytes& name = args[1].bytes;
      const int16_t index = (int16_t)r16(pb, 28);
      const uint32_t directory = r32(pb, 48);
      if (root && directory != 2) return false;
      if (index == -1) {
        pb[30] = 0x10;
        w16(pb, 98, 0xface);
        w32(pb, 100, 0x11223344);
        name[0] = 6;
        std::copy_n("Folder", 6, name.begin() + 1);
        return true;
      }
      if (index > (filtering ? 2 : 1) || (index == 0 && !replace)) {
        result = (uint32_t)(int32_t)-43;
        return true;
      }
      if (filtering && index == 2) {
        name[0] = 5;
        std::copy_n("other", 5, name.begin() + 1);
        w32(pb, 32, 0x4f544852);
        w32(pb, 48, 124);
        return true;
      }
      const bool folder = navigate && directory == 0x11223344;
      const char* filename = folder ? "Child" : "data";
      const size_t length = folder ? 5 : 4;
      if (index == 0 && (name[0] != length ||
                          !std::equal(name.begin() + 1, name.begin() + 1 + length, filename)))
        return false;
      name[0] = (uint8_t)length;
      std::copy_n(filename, length, name.begin() + 1);
      if (folder) pb[30] = 0x10;
      w32(pb, 32, 0x54455354);
      w32(pb, 48, folder ? 567 : 123);
      return true;
    }
  };
  Bytes zero(24);
  w32(zero, 0, 128); w32(zero, 4, 64); w32(zero, 8, 8); w32(zero, 12, 32);
  w16(zero, 18, 0x3f3c); w16(zero, 20, 1); w16(zero, 22, 0xa9f0);
  for (unsigned selector : {1u, 2u, 5u, 6u})
    for (bool cancel : {false, true})
      for (bool callable : {false, true})
        for (bool navigate : {false, true})
          for (bool filtering : {false, true})
            for (bool callback : {false, true})
              for (bool native : {false, true})
                for (bool existing : {false, true}) {
        const bool save = selector == 1 || selector == 5;
        const bool modern = selector >= 5;
        if ((navigate && (cancel || filtering || callback || native)) ||
            (filtering && save) || (callback && (save || cancel || filtering)) ||
            (!existing && (!native || !save || cancel))) continue;
        FileManager fs;
        fs.cancel = cancel;
        fs.replace = existing;
        fs.navigate = navigate;
        fs.filtering = filtering || callback;
        fs.native = native;
        Bytes code = words({0, 1});
        std::vector<unsigned> failures;
        auto emit = [&](std::initializer_list<unsigned> list) {
          const Bytes bytes = words(list);
          code.insert(code.end(), bytes.begin(), bytes.end());
        };
        auto check = [&] { emit({0x6600, 0}); failures.push_back(code.size() - 2); };
        emit({0x2e0f}); // save SP in d7
        if (filtering) emit({0x23fc, 0x5445, 0x5354, 0x0010, 0x1200});
        if (!modern) emit({0x42a7, 0x42a7}); // point and prompt
        else if (save) emit({0x42a7}); // prompt
        unsigned callback_offset = 0;
        if (save) emit({0x42a7}); // default name
        else {
          if (callback) {
            emit({0x41fa, 0});
            callback_offset = code.size() - 2;
            emit({0x2f08});
          } else emit({0x42a7});
          emit({0x3f3c, filtering ? 1u : 0xffffu});
          if (filtering) emit({0x4879, 0x0010, 0x1200});
          else emit({0x42a7});
        }
        if (!modern) emit({0x42a7}); // dialog hook
        emit({0x4879, 0x0010, 0x1100, 0x3f3c, selector});
        if (callable) emit({0x303c, 0xa9ea, 0xa746, 0x4e90});
        else emit({0xa9ea});
        emit({0xbfc7}); check();
        emit({0x0c39, cancel ? 0u : 1u, 0x0010, 0x1100}); check();
        if (!cancel) {
          emit({0x0c79, modern ? 0xff9cu : 0x8ad0u, 0x0010, 0x1106}); check();
          if (modern) {
            emit({0x0cb9, navigate || native ? 0u : 0x1122u,
                  navigate || native ? 567u : 0x3344u, 0x0010, 0x1108}); check();
          }
          const unsigned name_offset = modern ? 12 : 10;
          emit({0x0cb9, 0x0464, 0x6174, 0x0010, 0x1100 + name_offset}); check();
          emit({0x0c39, 'a', 0x0010, 0x1104 + name_offset}); check();
          if (!save) {
            emit({0x0cb9, 0x5445, 0x5354, 0x0010, 0x1102}); check();
          } else if (modern) {
            emit({0x0c39, existing ? 1u : 0u, 0x0010, 0x1101}); check();
          }
        }
        emit({0x4e75});
        const unsigned failure = code.size();
        emit({0xafff});
        for (unsigned branch : failures) w16(code, branch, failure - branch);
        if (callback) {
          w16(code, callback_offset, code.size() - callback_offset);
          emit({0x206f, 4, 0x0ca8, 0x5445, 0x5354, 32, 0x670a,
                0x1f7c, 1, 8, 0x4e74, 4,
                0x1f7c, 0, 8, 0x4e74, 4});
        }
        if (run(zero, code, {}, 400, {}, &fs) != 0 ||
            fs.dialogs != (navigate ? (save ? 7u : 6u) : cancel || !save || native ? 1u : 2u))
          return 1;
            }
  for (unsigned selector : {5u, 6u}) {
    FileManager fs;
    fs.root = true;
    Bytes code = words({0, 1});
    const Bytes arguments = selector == 5
        ? words({0x42a7, 0x42a7})
        : words({0x42a7, 0x3f3c, 0xffff, 0x42a7});
    code.insert(code.end(), arguments.begin(), arguments.end());
    const Bytes invoke = words({0x4879, 0x0010, 0x1100, 0x3f3c, selector, 0xa9ea, 0x4e75});
    code.insert(code.end(), invoke.begin(), invoke.end());
    if (run(zero, code, {}, 400, {}, &fs) != 0 || fs.dialogs != 2) return 1;
  }
  {
    struct BackgroundPresentation : CloseIntegratedPresentation {
      bool active = false;
      unsigned starts = 0, stops = 0, idle = 0;
      bool take_close_request(bool& requested) override { requested = false; return true; }
      bool finish_window_transition() override { ++idle; return true; }
      bool set_standard_file_background(bool show) override {
        if (active == show) return false;
        active = show;
        show ? ++starts : ++stops;
        return true;
      }
    };
    struct BackgroundFileManager : FileManager {
      BackgroundPresentation& presentation;
      bool fail;
      BackgroundFileManager(BackgroundPresentation& host, bool should_fail)
          : presentation(host), fail(should_fail) { cancel = true; }
      bool standard_file_dialog(ClassicFileDialog& dialog) override {
        if (!presentation.active || fail) return false;
        return FileManager::standard_file_dialog(dialog);
      }
    };
    const Bytes code = words({0, 1, 0x42a7, 0x3f3c, 0xffff, 0x42a7,
                              0x4879, 0x0010, 0x1100, 0x3f3c, 6, 0xa9ea, 0x4e75});
    for (bool fail : {false, true}) {
      BackgroundPresentation presenter;
      BackgroundFileManager fs(presenter, fail);
      const int status = run(zero, code, {}, 400, {}, &fs, {}, &presenter);
      if ((!fail && status != 0) || (fail && status == 0) || presenter.active ||
          presenter.starts != 1 || presenter.stops != 1) return 1;
    }
    BackgroundPresentation presenter;
    const Bytes idle_code = words({0, 1, 0x558f, 0x3f3c, 0xffff, 0x4879, 0x0010,
                                   0x1100, 0xa970, 0x548f, 0x4e75});
    if (run(zero, idle_code, {}, 400, {}, nullptr, {}, &presenter) != 0 ||
        presenter.idle != 1) return 1;
  }
  {
    FileManager fs;
    fs.native = fs.reject = fs.replace = true;
    const Bytes code = words({0, 1, 0x42a7, 0x3f3c, 0, 0x42a7,
                              0x4879, 0x0010, 0x1100, 0x3f3c, 6, 0xa9ea, 0x4e75});
    if (run(zero, code, {}, 400, {}, &fs) != 0 || fs.dialogs != 2 || !fs.reported)
      return 1;
  }
  std::puts("68k Standard File open, save, replacement and cancellation passed");
  return 0;
}
