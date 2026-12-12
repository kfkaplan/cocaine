#pragma once
#include "kernel/classic68k.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using Bytes = std::vector<unsigned char>;
struct Extra {
  uint32_t type;
  uint16_t id;
  Bytes data;
  uint8_t attributes = 0;
  Bytes name{};
};
void w16(Bytes& b, unsigned p, unsigned n) { b[p] = n >> 8; b[p + 1] = n; }
void w32(Bytes& b, unsigned p, unsigned n) { w16(b, p, n >> 16); w16(b, p + 2, n); }
uint16_t r16(const Bytes& b, unsigned p) { return (uint16_t(b[p]) << 8) | b[p + 1]; }
uint32_t r32(const Bytes& b, unsigned p) {
  return (uint32_t(b[p]) << 24) | (uint32_t(b[p + 1]) << 16) |
         (uint32_t(b[p + 2]) << 8) | b[p + 3];
}

int run(Bytes zero, Bytes first, Bytes second, uint64_t limit = 100,
        const std::vector<Extra>& extra = {}, ClassicFileSystem* filesystem = nullptr,
        const ClassicSoundBaseOutput& sound_output = {},
        ClassicIntegratedPresentation* integrated = nullptr,
        const ClassicSoundManagerOutput& manager_output = {},
        ClassicQuickDraw* quickdraw = nullptr,
        const ClassicDoubleBufferOutput& double_output = {},
        const classic_sound::InputFactory& input_factory = classic_sound::make_input_capture,
        const classic_sound::InputDialog& recording_dialog = classic_sound::record_input_dialog,
        bool trace = false) {
  char path[64];
  std::snprintf(path, sizeof(path), ".classic-runtime-%d", getpid());
  const int fd = open(path, O_CREAT | O_EXCL | O_RDWR, 0600);
  if (fd < 0) return -1;
  unlink(path);
  std::vector<ClassicResource> resources;
  unsigned offset = 0;
  for (const Bytes* bytes : {&zero, &first, &second}) {
    resources.push_back({(uint16_t)resources.size(), offset, (uint32_t)bytes->size()});
    if (write(fd, bytes->data(), bytes->size()) != (ssize_t)bytes->size()) {
      close(fd);
      return -1;
    }
    offset += bytes->size();
  }
  for (const Extra& entry : extra) {
    resources.push_back({entry.id, offset, (uint32_t)entry.data.size(), entry.attributes,
                         entry.type, entry.name});
    if (write(fd, entry.data.data(), entry.data.size()) != (ssize_t)entry.data.size()) {
      close(fd);
      return -1;
    }
    offset += entry.data.size();
  }
  const int result = run_classic68k(fd, resources, limit, trace, quickdraw, filesystem,
                                    sound_output, integrated, manager_output, double_output,
                                    input_factory, recording_dialog);
  close(fd);
  return result;
}

struct TextQuickDraw : ClassicQuickDraw {
  unsigned draws = 0, erases = 0, inversions = 0;
  bool initialize(std::vector<uint8_t>& table, std::vector<uint8_t>& pixels) override {
    table.resize(8 + 256 * 8); w16(table, 6, 255);
    pixels.resize(640 * 480); return true;
  }
  bool color_to_index(const std::array<uint16_t, 3>&, uint32_t& index) override { index = 0; return true; }
  bool index_to_color(uint32_t, std::array<uint16_t, 3>&) override { return true; }
  bool invert_color(std::array<uint16_t, 3>&) override { return true; }
  bool real_color(const std::array<uint16_t, 3>&, bool& result) override { result = true; return true; }
  bool set_entries(int16_t, std::span<const uint8_t>, std::vector<uint8_t>&) override { return true; }
  bool color_table_seed(uint32_t& seed) override { seed = 0; return true; }
  bool quickdraw_error(int16_t& error) override { error = 0; return true; }
  bool rebuild_device_inverse_table(std::span<const uint8_t>) override { return true; }
  bool make_inverse_table(std::span<const uint8_t>, int16_t, std::vector<uint8_t>&) override { return true; }
  bool set_pixel(int16_t, int16_t, const std::array<uint16_t, 3>&, uint8_t&) override { return true; }
  bool get_pixel(int16_t, int16_t, uint8_t, std::array<uint16_t, 3>&) override { return true; }
  bool highlight_color(std::array<uint16_t, 3>&) override { return true; }
  bool system_color_table(int16_t, std::vector<uint8_t>&, bool& found) override { found = false; return true; }
  bool system_cursor(int16_t, std::array<uint8_t, 68>&, bool& found) override { found = false; return true; }
  bool system_color_cursor(int16_t, std::vector<uint8_t>&, bool& found) override { found = false; return true; }
  bool cursor_visible(bool) override { return true; }
  bool set_cursor(std::span<const uint8_t>) override { return true; }
  bool set_color_cursor(std::span<const uint8_t>, int16_t, int16_t) override { return true; }
  bool set_fullscreen(bool) override { return true; }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    event = {}; event.available = true; event.modifiers = 0x0080; found = false; return true;
  }
  bool key_state(std::array<uint8_t, 16>&, bool& available) override { available = false; return true; }
  bool select_surface(uint16_t, uint16_t, uint16_t, std::span<const uint8_t>, bool) override { return true; }
  bool set_origin(int16_t, int16_t) override { return true; }
  bool open_region() override { return true; }
  bool close_region(std::vector<uint8_t>&) override { return true; }
  bool present(std::span<const uint8_t>, std::span<const uint8_t>, bool) override { return true; }
  bool draw_line(const std::array<int16_t, 2>&, const std::array<int16_t, 2>&,
                 const ClassicClip&, int16_t, int16_t, int16_t, bool,
                 const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                 const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                 std::span<uint8_t>) override { return true; }
  bool draw_shape(ClassicShape, ClassicRectOperation op, const std::array<int16_t, 4>&,
                  const std::array<int16_t, 2>&, const ClassicClip&, int16_t, int16_t,
                  int16_t, bool, const std::array<uint16_t, 3>&,
                  const std::array<uint16_t, 3>&, const std::array<uint8_t, 8>&,
                  const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                  std::span<uint8_t>) override {
    if (op == ClassicRectOperation::Erase) ++erases;
    if (op == ClassicRectOperation::Invert) ++inversions;
    return true;
  }
  bool paint_region(const ClassicClip&, const ClassicClip&, int16_t, int16_t, int16_t,
                    bool, const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                    const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                    std::span<uint8_t>) override { return true; }
  bool copy_bitmap(std::span<const uint8_t>, uint16_t, ClassicBitmapFormat, uint16_t,
                   int16_t, std::span<const uint8_t>, const std::array<int16_t, 4>&,
                   const std::array<int16_t, 4>&, const std::array<int16_t, 4>&,
                   const ClassicClip&, const std::array<uint16_t, 3>&,
                   const std::array<uint16_t, 3>&, std::span<uint8_t>) override { return true; }
  bool draw_picture(std::span<const uint8_t>, const std::array<int16_t, 4>&,
                    const ClassicClip&, std::span<uint8_t>) override { return true; }
  bool font_number(std::span<const uint8_t>, int16_t& number) override { number = 0; return true; }
  bool real_font(int16_t, int16_t, bool& available) override { available = true; return true; }
  bool font_info(const ClassicTextStyle&, std::array<int16_t, 4>& info) override {
    info = {8, 2, 8, 2}; return true;
  }
  bool string_width(const ClassicTextStyle&, std::span<const uint8_t> text, int16_t& width) override {
    width = text[0] * 8; return true;
  }
  bool draw_string(const ClassicTextStyle&, std::span<const uint8_t> text,
                   std::array<int16_t, 2>& point, const ClassicClip&,
                   const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                   std::span<uint8_t>) override {
    ++draws; point[1] += text[0] * 8; return true;
  }
};

struct TextTrackingQuickDraw : TextQuickDraw {
  std::vector<ClassicInputEvent> samples;
  size_t next_sample = 0;
  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event, bool& found) override {
    if (mask || consume || next_sample >= samples.size()) return false;
    event = samples[next_sample++];
    found = false;
    return true;
  }
};

struct RegionTrackingQuickDraw : TextTrackingQuickDraw {
  bool drew_outline = false;
  Bytes last_pixels;
  bool paint_region(const ClassicClip& region, const ClassicClip& clip,
                    int16_t, int16_t, int16_t mode, bool,
                    const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                    const std::array<uint8_t, 8>& pattern, const std::array<uint8_t, 8>&,
                    std::span<uint8_t> pixels) override {
    if (mode != 10) return false;
    for (const auto& rect : region) {
      for (const auto& limit : clip) {
        for (int v = std::max<int>({0, rect[0], limit[0]});
             v < std::min<int>({480, rect[2], limit[2]}); ++v) {
          for (int h = std::max<int>({0, rect[1], limit[1]});
               h < std::min<int>({640, rect[3], limit[3]}); ++h) {
            if (pattern[v & 7] & (0x80 >> (h & 7))) {
              pixels[v * 640 + h] ^= 0xff;
              drew_outline = true;
            }
          }
        }
      }
    }
    last_pixels.assign(pixels.begin(), pixels.end());
    return true;
  }
};

struct HierarchicalMenuQuickDraw : TextQuickDraw {
  std::vector<ClassicInputEvent> events;
  std::vector<Bytes> frames;
  size_t next_event = 0;
  bool initialize(std::vector<uint8_t>& table, std::vector<uint8_t>& pixels) override {
    if (!TextQuickDraw::initialize(table, pixels)) return false;
    for (unsigned offset : {18u, 20u, 22u}) w16(table, offset, 0xffff);
    return true;
  }
  bool present(std::span<const uint8_t> screen, std::span<const uint8_t>, bool) override {
    frames.emplace_back(screen.begin(), screen.end());
    return true;
  }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    if (next_event >= events.size()) return false;
    event = events[next_event++];
    found = event.what == 2;
    return true;
  }
};

Bytes words(std::initializer_list<unsigned> list) {
  Bytes result(list.size() * 2);
  unsigned pos = 0;
  for (unsigned word : list) { w16(result, pos, word); pos += 2; }
  return result;
}

int resource_fork_file(const std::vector<Extra>& entries) {
  std::vector<uint32_t> types;
  for (const auto& entry : entries)
    if (std::find(types.begin(), types.end(), entry.type) == types.end())
      types.push_back(entry.type);
  Bytes bytes(16), map(30 + types.size() * 8 + entries.size() * 12);
  w16(map, 24, 28); w16(map, 26, map.size());
  w16(map, 28, types.empty() ? 0xffff : types.size() - 1);
  unsigned reference = 30 + types.size() * 8;
  for (unsigned index = 0; index < types.size(); ++index) {
    const unsigned type = 30 + index * 8;
    w32(map, type, types[index]);
    w16(map, type + 6, reference - 28);
    unsigned count = 0;
    for (const auto& entry : entries) {
      if (entry.type != types[index]) continue;
      w16(map, reference, entry.id);
      if (entry.name.empty()) {
        w16(map, reference + 2, 0xffff);
      } else {
        if (entry.name.size() > 255) return -1;
        w16(map, reference + 2, map.size() - r16(map, 26));
        map.push_back((uint8_t)entry.name.size());
        map.insert(map.end(), entry.name.begin(), entry.name.end());
      }
      w32(map, reference + 4, (uint32_t(entry.attributes) << 24) | (bytes.size() - 16));
      const unsigned length = bytes.size();
      bytes.resize(length + 4);
      w32(bytes, length, entry.data.size());
      bytes.insert(bytes.end(), entry.data.begin(), entry.data.end());
      reference += 12;
      ++count;
    }
    w16(map, type + 4, count - 1);
  }
  w32(bytes, 0, 16); w32(bytes, 4, bytes.size());
  w32(bytes, 8, bytes.size() - 16); w32(bytes, 12, map.size());
  std::copy_n(bytes.begin(), 16, map.begin());
  bytes.insert(bytes.end(), map.begin(), map.end());
  char path[] = "/tmp/cocaine-classic-resource-XXXXXX";
  const int fd = mkstemp(path);
  if (fd < 0) return -1;
  unlink(path);
  if (write(fd, bytes.data(), bytes.size()) != (ssize_t)bytes.size()) {
    close(fd);
    return -1;
  }
  return fd;
}

struct FakeFileSystem : ClassicFileSystem {
  int16_t error = 0;
  unsigned calls = 0;
  unsigned resource_reads = 0;
  std::vector<std::pair<Bytes, int>> resource_forks;
  std::vector<int> opened_forks;
  bool read_resource(int descriptor, uint64_t offset, std::span<uint8_t> bytes) override {
    ++resource_reads;
    return pread(descriptor, bytes.data(), bytes.size(), static_cast<off_t>(offset)) ==
        static_cast<ssize_t>(bytes.size());
  }
  bool open_resource_fork(std::span<const uint8_t> name, ClassicResourceFork& info) override {
    ++calls;
    info = {};
    if (error || name.empty()) {
      info.error = error ? error : -37;
      return true;
    }
    const Bytes requested(name.begin(), name.end());
    const auto file = std::find_if(resource_forks.begin(), resource_forks.end(),
        [&](const auto& entry) { return entry.first == requested; });
    if (file == resource_forks.end()) {
      info.error = -43;
      return true;
    }
    info.descriptor = dup(file->second);
    if (info.descriptor < 0) {
      std::fprintf(stderr, "cannot duplicate test resource fork\n");
      return false;
    }
    opened_forks.push_back(info.descriptor);
    return true;
  }
  bool get_volume(bool hierarchical, bool want_name, ClassicVolumeInfo& info) override {
    ++calls;
    info.error = error;
    info.reference = -100;
    info.process_id = hierarchical ? 0x12345678 : 0;
    info.volume_reference = -100;
    info.directory_id = 0x11223344;
    if (want_name) info.name = {4, 'T', 'e', 's', 't'};
    return true;
  }
  bool get_application_fcb(bool want_name, ClassicFCBInfo& info) override {
    ++calls;
    info.error = error;
    info.fields = {0x12, 0x34, 0x56, 0x78, 0x02, 0, 0, 0,
                   0, 0, 0, 42, 0, 0, 0, 64, 0, 0, 0, 0,
                   0xff, 0x9c, 0, 0, 0, 0, 0x11, 0x22, 0x33, 0x44};
    info.volume_reference = -100;
    info.working_directory_reference = -99;
    if (want_name) info.name = {4, 'T', 'e', 's', 't'};
    return true;
  }
};

// A Leopard File Manager stand-in whose refnums collide with the resource
// maps' own, as Leopard's do.
struct FakeFileManager : FakeFileSystem {
  unsigned opens = 0, reads = 0, closes = 0, spec_opens = 0, folders = 0;
  bool bad = false;
  const Bytes data_name{4, 'd', 'a', 't', 'a'};
  bool call_file_manager(const char* routine, std::span<ClassicFileArgument> arguments,
                         uint32_t& result) override {
    const std::string name = routine;
    result = 0;
    if (name == "FindFolder") {
      ++folders;
      if (arguments.size() != 5 || (int32_t)arguments[0].value != -32768 ||
          arguments[1].value != 0x70726566 || arguments[2].value) bad = true;
      else {
        arguments[3].bytes = {0xff, 0x9c};
        arguments[4].bytes = {0, 0, 0x12, 0x34};
      }
      return true;
    }
    if (name == "FSpOpenDF") {
      ++spec_opens;
      if (arguments.size() != 3 || arguments[0].bytes.size() != 70 ||
          !std::equal(data_name.begin(), data_name.end(), arguments[0].bytes.begin() + 6) ||
          arguments[1].value != 1) bad = true;
      else arguments[2].bytes = {0, 9};
      return true;
    }
    if (arguments.empty() || !arguments[0].pointer) return false;
    Bytes& block = arguments[0].bytes;
    if (r32(block, 12)) bad = true;
    if (name == "PBHOpenSync") {
      ++opens;
      const auto link = std::find_if(arguments[0].links.begin(), arguments[0].links.end(),
                                     [](const auto& entry) { return entry.first == 18; });
      if (link == arguments[0].links.end() || arguments[link->second].bytes.size() < 5 ||
          !std::equal(data_name.begin(), data_name.end(), arguments[link->second].bytes.begin()) ||
          r32(block, 48) || block[27] != 1) bad = true;
      w16(block, 24, 8);
      w32(block, 48, 0x99999999);
      return true;
    }
    if (r16(block, 24) != 8 && r16(block, 24) != 9) bad = true;
    if (name == "PBReadSync") {
      ++reads;
      const auto link = std::find_if(arguments[0].links.begin(), arguments[0].links.end(),
                                     [](const auto& entry) { return entry.first == 32; });
      if (link == arguments[0].links.end() || !arguments[link->second].output ||
          arguments[link->second].bytes.size() != r32(block, 36)) {
        bad = true;
        return true;
      }
      std::copy_n("LEOPxxxx", 8, arguments[link->second].bytes.begin());
      w32(block, 40, 4);
      return true;
    }
    if (name == "PBCloseSync") {
      ++closes;
      return true;
    }
    return false;
  }
};

struct CloseIntegratedPresentation : ClassicIntegratedPresentation {
  unsigned synchronizations = 0;
  unsigned close_checks = 0;
  bool idle_callback_installed = false;

  bool synchronize(uint16_t, uint16_t, std::span<const ClassicIntegratedWindow>,
                   std::span<const ClassicIntegratedMenu>, std::span<const uint8_t>,
                   std::span<const uint8_t>) override {
    ++synchronizations;
    return true;
  }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    event = {};
    found = false;
    return true;
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    result = 0;
    found = false;
    return true;
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest&,
                             bool& found) override {
    found = false;
    return true;
  }
  bool key_state(std::array<uint8_t, 16>& keys) override {
    keys = {};
    return true;
  }
  bool take_close_request(bool& requested) override {
    requested = close_checks++ == 0;
    return true;
  }
  void set_idle_callback(std::function<void()> callback) override {
    idle_callback_installed = (bool)callback;
  }
};

struct MenuCapturePresentation : CloseIntegratedPresentation {
  std::vector<ClassicIntegratedMenu> menus;
  bool synchronize(uint16_t, uint16_t, std::span<const ClassicIntegratedWindow>,
                   std::span<const ClassicIntegratedMenu> current,
                   std::span<const uint8_t>, std::span<const uint8_t>) override {
    menus.assign(current.begin(), current.end());
    return true;
  }
  bool take_close_request(bool& requested) override {
    requested = false;
    return true;
  }
};

struct CursorIntegratedPresentation : CloseIntegratedPresentation {
  std::vector<bool> visibility;
  std::vector<std::vector<uint8_t>> shapes;
  std::vector<std::vector<uint8_t>> color_shapes;
  int16_t hot_h = 0, hot_v = 0;
  bool set_cursor(std::span<const uint8_t> cursor) override {
    shapes.emplace_back(cursor.begin(), cursor.end());
    return true;
  }
  bool set_color_cursor(std::span<const uint8_t> rgba, int16_t h, int16_t v) override {
    color_shapes.emplace_back(rgba.begin(), rgba.end());
    hot_h = h; hot_v = v;
    return true;
  }
  bool take_close_request(bool& requested) override {
    requested = false;
    return true;
  }
  bool cursor_visible(bool visible) override {
    visibility.push_back(visible);
    return true;
  }
};

struct CursorQuickDraw : TextQuickDraw {
  Bytes cursor;
  unsigned lookups = 0;
  std::vector<std::vector<uint8_t>> shapes, color_shapes;
  int16_t hot_h = 0, hot_v = 0;
  bool set_cursor(std::span<const uint8_t> shape) override {
    shapes.emplace_back(shape.begin(), shape.end());
    return true;
  }
  bool set_color_cursor(std::span<const uint8_t> rgba, int16_t h, int16_t v) override {
    color_shapes.emplace_back(rgba.begin(), rgba.end());
    hot_h = h; hot_v = v;
    return true;
  }
  bool system_color_cursor(int16_t id, std::vector<uint8_t>& result, bool& found) override {
    ++lookups;
    found = id == 128;
    if (found) result = cursor;
    return true;
  }
};

struct TestSoundPlayback : ClassicSoundPlayback {
  mutable unsigned remaining = 60;
  bool stopped = false;
  bool busy() const override {
    if (stopped || !remaining) return false;
    --remaining;
    return true;
  }
  void stop() override { stopped = true; }
  void set_gain(float, float) override {}
  uint32_t current_time() const override { return 0x1000; }
  uint32_t end_time() const override { return 0x2000; }
};

struct TestDoublePlayback : ClassicDoubleBufferPlayback {
  unsigned submitted = 0, completed = 0;
  bool started = false, stopped = false;
  float left = 1, right = 1;
  bool gain_updated = false;
  bool drain_early = false;
  bool callback_in_progress = false;
  bool delay_completion = false;
  bool submit(unsigned index, std::span<const uint8_t> bytes, uint32_t channels,
              uint32_t bits, bool last) override {
    if (bytes.size() != 2 || channels != 1 || bits != 8 || index != submitted % 2 ||
        last != (submitted != 0)) return false;
    ++submitted;
    if (completed) callback_in_progress = false;
    return true;
  }
  bool start() override { started = true; return true; }
  bool take_completed(unsigned& index, bool& last) override {
    if (!started || stopped || !gain_updated || completed == 2) return false;
    index = completed++;
    last = index == 1;
    callback_in_progress = true;
    if (delay_completion) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    return true;
  }
  bool busy() const override { return !stopped && !(drain_early && completed > 0); }
  void stop() override { stopped = true; callback_in_progress = false; }
  void set_gain(float l, float r) override { left = l; right = r; gain_updated = true; }
};

struct IdleVBLPresentation : ClassicIntegratedPresentation {
  std::function<void()> idle_callback;
  unsigned synchronizations = 0;
  unsigned close_checks = 0;
  bool idle_serviced = false;
  bool close_reported = false;

  bool synchronize(uint16_t, uint16_t, std::span<const ClassicIntegratedWindow>,
                   std::span<const ClassicIntegratedMenu>, std::span<const uint8_t>,
                   std::span<const uint8_t>) override {
    ++synchronizations;
    return true;
  }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    event = {};
    found = false;
    return true;
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    result = 0;
    found = false;
    return true;
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest&,
                             bool& found) override {
    found = false;
    return true;
  }
  bool key_state(std::array<uint8_t, 16>& keys) override {
    keys = {};
    return true;
  }
  bool take_close_request(bool& requested) override {
    ++close_checks;
    if (!idle_serviced && close_checks >= 20) {
      std::this_thread::sleep_for(std::chrono::milliseconds(25));
      if (idle_callback) idle_callback();
      idle_serviced = true;
    }
    requested = idle_serviced && !close_reported;
    close_reported |= requested;
    return true;
  }
  void set_idle_callback(std::function<void()> callback) override {
    idle_callback = std::move(callback);
  }
};
}

