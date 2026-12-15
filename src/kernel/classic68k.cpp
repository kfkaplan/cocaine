#include "kernel/classic68k.h"

#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <optional>
#include <span>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common.h"
#include "kernel/classic_cicon.h"
#include "kernel/classic68k_traps.h"
#include "kernel/classic68k_vbl.h"
#include "kernel/classic68k_sane.h"
#include "kernel/classic_pixpat.h"
#include "kernel/classic_region.h"
#include "kernel/classic_sound_input.h"
#include "kernel/classix_quickdraw_random.h"
#include "m68k.h"
#include "m68kcpu.h"

namespace {
constexpr u32 kMemorySize = 16 * 1024 * 1024;
constexpr u32 kA5 = 0x100000;
constexpr u32 kCodeStart = 0x300000;
constexpr u32 kCodeLimit = 0xa00000;
constexpr u32 kResourceLimit = 0xd00000;
constexpr u32 kHandleStart = 0x3000;
constexpr u32 kHandleLimit = 0x10000;
constexpr u32 kMasterBlockSize = 64 * 4;
constexpr u32 kStackTop = 0xe00000;
constexpr u32 kScreenBase = 0xf00000;
constexpr u32 kSoundBuffer = 0xf70000;
constexpr u32 kSoundBufferSize = 370 * 2;
constexpr u32 kSoundBufferAllocationSize = 2 * kSoundBufferSize;
constexpr u32 kSystemHeapStart = 0xf80000;
constexpr u32 kSystemHeapLimit = kMemorySize;
constexpr u32 kReturn = 0x2000;
constexpr u32 kTrapStubs = 0x2300;
constexpr u32 kUnsupportedCallback = 0x2200;
constexpr u32 kVBLReturn = 0x2204;
constexpr u32 kFileCompletionReturn = 0x2208;
constexpr u32 kSoundCallbackReturn = 0x220c;
constexpr u32 kVBLSystemTask = 0x2210;
constexpr u32 kVBLSystemProcedure = 0x2220;
constexpr u32 kAlertSoundReturn = 0x2224;
constexpr u32 kDragCallbackReturn = 0x2228;
constexpr u32 kDialogReturn = 0x222c;
constexpr u32 kGrowZoneCall = 0x2240;
constexpr u32 kOSTrapReturn = 0x2250;
constexpr u32 kExceptionStub = 0x2258;
constexpr u32 kFileFilterCall = 0x2260;
std::atomic<unsigned> g_vbl_trace_count{0};
std::atomic<unsigned> g_vbl_nonzero_history_count{0};
std::atomic<bool> g_vbl_instruction_trace_started{false};
std::atomic<u32> g_mixed_callback_instruction_trace_mask{0};
std::atomic<u32> g_mdrv_target_address{0};
std::atomic<unsigned> g_mdrv_target_read_trace_count{0};
std::atomic<unsigned> g_mdrv_target_write_trace_count{0};
constexpr u32 kCodeType = 0x434f4445;
constexpr u16 kApplicationResourceFile = 2;
using classic68k_traps::TrapStub;
constexpr TrapStub kTrapEntries[] = {
  {0xa89f, true}, {0xa9a0, true}, {0xa81f, true}, {0xa9a1, true}, {0xa820, true},
  {0xa9a2, true}, {0xa9a3, true}, {0xa9af, true},
  {0xa994, true}, {0xa997, true}, {0xa998, true}, {0xa99b, true}, {0xa99c, true}, {0xa99d, true},
  {0xa9a4, true}, {0xa9a8, true}, {0xa9b9, true}, {0xa9ba, true}, {0xa9b8, true}, {0xa9bb, true}, {0xa9f1, true}, {0xa827, true}, {0xa828, true}, {0xa992, true},
  {0xa9f4, true}, {0xa9ea, true}, {0xa9eb, true}, {0xa02e, false}, {0xa9f0, true}, {0xa036, false},
  {0xa063, false}, {0xa861, true}, {0xa862, true}, {0xa863, true}, {0xa985, true},
  {0xa986, true}, {0xa987, true}, {0xa988, true}, {0xa86e, true}, {0xa8fe, true}, {0xa912, true}, {0xa910, true}, {0xaa48, true},
  {0xa930, true}, {0xa9cc, true}, {0xa97b, true}, {0xa8fd, true}, {0xa030, false}, {0xa031, false}, {0xa032, false},
  {0xa033, false}, {0xa034, false}, {0xa03b, false},
  {0xa850, true}, {0xa851, true}, {0xa852, true}, {0xa853, true},
  {0xa800, true}, {0xa801, true}, {0xa803, true}, {0xa804, true}, {0xa807, true}, {0xa858, true}, {0xa85b, true}, {0xa85d, true},
  {0xa9bc, true}, {0xa8f6, true},
  {0xa9bd, true}, {0xaa45, true}, {0xa913, true}, {0xa914, true}, {0xa92d, true}, {0xa92e, true}, {0xa92f, true},
  {0xa954, true}, {0xa955, true}, {0xa956, true},
  {0xa905, true}, {0xa926, true},
  {0xa900, true}, {0xa902, true}, {0xa903, true}, {0xa887, true}, {0xa888, true}, {0xa889, true},
  {0xa9cb, true}, {0xa9cd, true}, {0xa9cf, true}, {0xa9d0, true}, {0xa9d1, true},
  {0xa9d2, true}, {0xa83e, true}, {0xa83d, true},
  {0xa9d3, true}, {0xa9d4, true}, {0xa9d5, true}, {0xa9d6, true},
  {0xa9d7, true}, {0xa9d8, true}, {0xa9d9, true}, {0xa9da, true}, {0xa9db, true},
  {0xa9dc, true}, {0xa9dd, true}, {0xa9de, true}, {0xa9df, true},
  {0xa9f9, true}, {0xa9fa, true}, {0xa9fb, true}, {0xa9fc, true}, {0xa9fd, true}, {0xa9fe, true},
  {0xa88a, true}, {0xa88b, true}, {0xa88c, true}, {0xa884, true}, {0xa885, true},
  {0xa886, true}, {0xa8b5, true},
  {0xa860, true}, {0xa970, true}, {0xa971, true}, {0xa972, true}, {0xa973, true}, {0xa974, true}, {0xa975, true}, {0xa976, true},
  {0xa9bf, true}, {0xa9c0, true}, {0xa931, true}, {0xa932, true}, {0xa933, true},
  {0xa935, true}, {0xa936, true}, {0xa938, true},
  {0xa939, true}, {0xa93a, true}, {0xa93c, true},
  {0xa93d, true}, {0xa93e, true}, {0xa945, true}, {0xa946, true},
  {0xa949, true}, {0xa94d, true}, {0xa950, true},
  {0xa937, true}, {0xa029, false}, {0xa02a, false}, {0xa049, false}, {0xa04a, false},
  {0xa064, false}, {0xa069, false}, {0xa06a, false}, {0xa11d, false}, {0xa51d, false},
  {0xa162, false}, {0xa562, false},
  {0xa04c, false}, {0xa44c, false},
  {0xa061, false}, {0xa461, false},
  {0xa04d, false}, {0xa44d, false},
  {0xa055, false}, {0xa05d, false}, {0xa31e, false}, {0xa01f, false}, {0xa021, false}, {0xa11a, false},
  {0xa01c, false}, {0xa41c, false},
  {0xa122, false}, {0xa023, false}, {0xa024, false}, {0xa025, false}, {0xa128, false},
  {0xa522, false}, {0xa027, false}, {0xa02b, false},
  {0xa1ad, false}, {0xa090, false}, {0xa98b, true}, {0xaa33, true}, {0xaa34, true},
  {0xaa24, true}, {0xaa27, true}, {0xaa28, true}, {0xaa29, true}, {0xaa2a, true}, {0xaa2b, true}, {0xaa2c, true}, {0xaa2d, true}, {0xaa31, true}, {0xaa32, true},
  {0xa86d, true}, {0xa86f, true}, {0xa87d, true},
  {0xa870, true}, {0xa871, true}, {0xa873, true}, {0xa874, true}, {0xa875, true}, {0xa876, true},
  {0xa877, true}, {0xa878, true},
  {0xa879, true}, {0xa87a, true}, {0xa87b, true}, {0xa87c, true},
  {0xaa00, true}, {0xaa01, true}, {0xaa02, true}, {0xaa07, true}, {0xaa08, true},
  {0xaa09, true}, {0xaa0a, true}, {0xaa0b, true}, {0xaa0c, true},
  {0xaa0d, true}, {0xaa0e, true},
  {0xaa12, true}, {0xab1d, true},
  {0xa891, true}, {0xa892, true}, {0xa893, true}, {0xa894, true}, {0xa896, true}, {0xa897, true},
  {0xa89a, true}, {0xa89b, true}, {0xa89c, true}, {0xa89d, true}, {0xa89e, true},
  {0xa8a1, true}, {0xa8a2, true}, {0xa8a3, true}, {0xa8a4, true}, {0xa8a5, true},
  {0xa8b0, true}, {0xa8b1, true}, {0xa8b2, true}, {0xa8b3, true}, {0xa8b4, true},
  {0xa8b7, true}, {0xa8b8, true}, {0xa8b9, true}, {0xa8ba, true}, {0xa8bb, true},
  {0xa8be, true}, {0xa8bf, true}, {0xa8c0, true}, {0xa8c1, true}, {0xa8c2, true},
  {0xa9e1, true}, {0xa8d3, true}, {0xa8d8, true}, {0xa8d9, true}, {0xa8dc, true}, {0xa8dd, true}, {0xa8de, true},
  {0xa8df, true}, {0xa8e0, true}, {0xa8e2, true}, {0xa8e3, true}, {0xa8e4, true},
  {0xa8e5, true}, {0xa8e6, true}, {0xa8e7, true}, {0xa8e8, true}, {0xa8e9, true},
  {0xa90a, true}, {0xa90c, true}, {0xa90d, true}, {0xa924, true}, {0xa8a7, true},
  {0xa8a8, true}, {0xa8a9, true}, {0xa8aa, true}, {0xa8ae, true}, {0xa869, true}, {0xa83f, true}, {0xa868, true}, {0xa840, true},
  {0xa86a, true}, {0xa86b, true},
  {0xa908, true},
  {0xa915, true}, {0xa916, true}, {0xa917, true}, {0xa918, true}, {0xa919, true}, {0xa91a, true},
  {0xa91b, true}, {0xa91c, true}, {0xa91d, true},
  {0xa91e, true},
  {0xa91f, true}, {0xa920, true},
  {0xa922, true}, {0xa923, true}, {0xa927, true}, {0xa928, true}, {0xa929, true}, {0xa92a, true},
  {0xa92c, true},
  {0xaa14, true}, {0xaa15, true}, {0xaa16, true}, {0xaa17, true}, {0xaa18, true}, {0xaa19, true},
  {0xaa1e, true}, {0xaa1f, true}, {0xaa25, true},
  {0xaa1a, true}, {0xaa1b, true}, {0xaa1c, true}, {0xaa26, true},
  {0xaa35, true}, {0xaa36, true}, {0xaa39, true}, {0xaa3d, true}, {0xaa3e, true}, {0xaa3f, true}, {0xaa40, true},
  {0xaa90, true}, {0xaa91, true}, {0xaa92, true}, {0xaa93, true}, {0xaa94, true},
  {0xaa95, true}, {0xaa96, true}, {0xaa97, true}, {0xaa98, true}, {0xaa99, true},
  {0xaa9a, true}, {0xaa9b, true}, {0xaa9c, true}, {0xaa9d, true}, {0xaa9e, true},
  {0xaa9f, true}, {0xaaa0, true}, {0xaaa1, true}, {0xaaa2, true},
  {0xa8ec, true}, {0xa014, false}, {0xa204, false}, {0xa260, false},
  {0xa000, false}, {0xa001, false}, {0xa002, false}, {0xa003, false}, {0xa007, false},
  {0xa008, false}, {0xa009, false}, {0xa00a, false}, {0xa00b, false}, {0xa00c, false},
  {0xa00d, false}, {0xa010, false}, {0xa011, false}, {0xa012, false}, {0xa013, false},
  {0xa015, false}, {0xa017, false}, {0xa018, false}, {0xa041, false}, {0xa042, false}, {0xa044, false},
  {0xa045, false}, {0xaa52, true}, {0xa823, true}, {0xa9c8, true}, {0xa98c, true},
  {0xa97c, true}, {0xa97d, true}, {0xa983, true}, {0xa981, true}, {0xa978, true}, {0xa97e, true},
  {0xa98d, true}, {0xa98e, true}, {0xa98f, true}, {0xa990, true},
  {0xa991, true}, {0xa95d, true}, {0xa95e, true}, {0xa95f, true},
  {0xa960, true}, {0xa963, true}, {0xa898, true}, {0xa899, true},
  {0xa979, true}, {0xa97a, true}, {0xa989, true}, {0xa98a, true}, {0xa04b, false},
  {0xa9a5, true}, {0xa9a6, true}, {0xa040, false}, {0xa440, false}, {0xa02d, false},
  {0xa046, false}, {0xa146, false}, {0xa346, false}, {0xa746, false},
  {0xa047, false}, {0xa147, false}, {0xa247, false}, {0xa647, false}
};
static_assert(kGrowZoneCall + 14 <= kTrapStubs && kFileFilterCall + 18 <= kTrapStubs &&
              kDragCallbackReturn + 2 <= kTrapStubs &&
              kOSTrapReturn + 2 <= kTrapStubs &&
              kTrapStubs + sizeof(kTrapEntries) / sizeof(kTrapEntries[0]) * 4 <= kHandleStart);

bool classic_file_trap(u32 number) {
  return classic68k_traps::file_trap(number);
}

bool legacy_toolbox_trap(u32 number) {
  return classic68k_traps::legacy_toolbox_trap(number);
}

u32 trap_address(u32 number, bool toolbox, bool color_bridge = true,
                 bool filesystem_bridge = true) {
  return classic68k_traps::address(
      number, toolbox, std::span<const TrapStub>{kTrapEntries},
      kTrapStubs, color_bridge, filesystem_bridge);
}

struct LoadedResource {
  const ClassicResource* resource;
  u32 handle;
  u32 address;
  u32 size;
  bool system = false;
  std::vector<u8> backing;
};

struct ManagedHandle {
  u32 handle;
  u32 address;
  u32 size;
  bool code;
  bool system = false;
};

struct FreeBlock {
  u32 address;
  u32 size;
};

struct MenuList {
  u32 handle;
  u32 address;
  u32 size;
};

struct PointerBlock {
  u32 address;
  u32 logical_size;
  u32 allocated_size;
  bool system;
};

struct HandleState {
  u32 address = 0;
  u32 logical_size = 0;
  u8 flags = 0;
};

struct ColorPort {
  u32 address = 0;
  std::array<u32, 7> handles{};
  std::array<u32, 7> addresses{};
  int16_t origin_h = 0, origin_v = 0;
  bool offscreen = false;
  bool no_new_device = false;
  bool pixels_locked = false;
  u32 pixels_handle = 0, table_handle = 0, device_handle = 0;
  u32 pixels = 0, table = 0, device = 0;
  u32 table_size = 0;
  u32 palette = 0;
  u16 width = 0, height = 0, row_bytes = 0;
};

struct MonoPort {
  u32 address;
  std::array<u32, 2> handles;
};

struct CustomColorSurface {
  u32 pixels = 0, table = 0, table_size = 0;
  u16 width = 0, height = 0, row_bytes = 0;
};

struct PaletteState {
  u32 handle;
  u16 entries;
  std::vector<int16_t> indexes{};
  u16 updates = 0x8000;
};

struct OwnedRegion {
  u32 handle;
  u32 address;
  u32 allocation;
  bool disposable;
};

struct OpenResourceFile {
  int descriptor;
  u16 reference;
  std::vector<ClassicResource> resources;
};

struct SoundCommand {
  u16 code, param1;
  u32 param2;
};

struct SoundBuffer {
  u32 address, size, channels, bits, rate;
};

struct SoundChannel {
  u32 address, callback, attributes;
  bool owned;
  u16 capacity;
  float left = 1, right = 1;
  std::deque<SoundCommand> commands;
  std::shared_ptr<ClassicSoundPlayback> playback;
  std::shared_ptr<ClassicDoubleBufferPlayback> double_playback;
  std::array<u32, 2> double_buffers{};
  u32 double_callback = 0, double_channels = 0, double_bits = 0;
  std::chrono::steady_clock::time_point wait_until{};
};

struct Runtime {
  int fork;
  const std::vector<ClassicResource>& resources;
  std::deque<OpenResourceFile> resource_files;
  Runtime(int fd, const std::vector<ClassicResource>& entries, ClassicQuickDraw* qd,
          ClassicFileSystem* fs,
          ClassicIntegratedPresentation* native_presentation = nullptr)
      : fork(fd), resources(entries), quickdraw(qd), filesystem(fs),
        integrated(native_presentation) {
    vbl = classic68k_vbl::Manager({
        [this](u32 address, u32 size) { return valid(address, size); },
        [this](u32 address) { return r16(address); },
        [this](u32 address) { return r32(address); },
        [this](u32 address, u16 value) { w16(address, value); },
        [this](u32 address, u32 value) { w32(address, value); },
        [this] { return static_cast<bool>(external_valid); },
        kVBLSystemTask,
        kVBLSystemProcedure,
    });
    sane_manager = classic68k_sane::Manager({
        [this](u32 address, u32 size) { return valid(address, size); },
        [this](u32 address) { return r16(address); },
        [this](u32 address) { return r32(address); },
        [this](u32 address, u16 value) { w16(address, value); },
        [this](u32 address, u32 value) { w32(address, value); },
        [this](u32 address) { return r8(address); },
    });
    if (qd) {
      const auto size = qd->screen_size();
      screen_width = (int16_t)size[0];
      screen_height = (int16_t)size[1];
      screen_row_bytes = screen_width / 8;
    }
  }
  ~Runtime() {
    for (auto& channel : sound_channels) {
      if (channel.playback) channel.playback->stop();
      if (channel.double_playback) channel.double_playback->stop();
    }
    for (const auto& file : resource_files)
      if (::close(file.descriptor) != 0)
        std::fprintf(stderr, "cocaine: cannot close Classic resource fork: %s\n", std::strerror(errno));
  }
  ClassicQuickDraw* quickdraw;
  ClassicFileSystem* filesystem;
  ClassicIntegratedPresentation* integrated;
  const ClassicSoundManagerOutput* sound_manager_output = nullptr;
  const ClassicDoubleBufferOutput* double_buffer_output = nullptr;
  std::vector<SoundChannel> sound_channels;
  u32 default_output_volume = 0x01000100;
  classic68k_sane::Manager sane_manager;
  static constexpr u32 kFileReferenceStart = 0x2000, kFileReferenceLimit = 0x7fff;
  std::vector<std::pair<int16_t, int16_t>> open_files;
  u32 next_file_reference = kFileReferenceStart;
  struct WorkingDirectory {
    int16_t reference, volume;
    u32 directory, process;
  };
  std::vector<WorkingDirectory> working_directories;
  int16_t default_working_directory = 0;
  bool default_was_setvol = false;
  int16_t standard_file_volume = 0;
  u32 standard_file_directory = 0;
  std::function<bool(u32, u32, const std::vector<u8>&, const std::vector<u8>&, bool&)>
      standard_file_filter;
  int16_t screen_width = 640, screen_height = 480;
  u16 screen_row_bytes = 80;
  u32 screen_base = kScreenBase;
  bool color_initialized = false;
  u32 color_device = 0, color_pixmap = 0, color_table = 0, color_pixels = 0;
  u16 color_device_flags = 0xe801;
  u32 current_device = 0;
  std::vector<u8> color_table_snapshot;
  std::vector<u8> memory;
  std::function<bool(u32, u32)> external_valid;
  std::function<u8(u32)> external_read;
  std::function<void(u32, u8)> external_write;
  std::function<void(u32, u32)> external_write_observer;
  std::vector<std::pair<u16, u32>> loaded;
  std::vector<LoadedResource> resource_handles;
  std::vector<ManagedHandle> managed_handles;
  std::deque<ClassicResource> system_cursors;
  struct SystemDialogResource {
    ClassicResource resource;
    std::vector<u8> bytes;
  };
  std::deque<SystemDialogResource> system_dialog_resources;
  std::vector<FreeBlock> free_code, free_resources, free_system;
  std::vector<u32> free_handles;
  std::vector<MenuList> menu_lists;
  std::vector<PointerBlock> pointers;
  u32 application_limit = kResourceLimit;
  u32 grow_zone_proc = 0, grow_zone_protected_handle = 0;
  bool grow_zone_running = false;
  std::function<bool(u32, u32, u32&)> grow_zone_callback;
  std::vector<ColorPort> color_ports;
  std::vector<MonoPort> mono_ports;
  std::vector<std::array<u32, 3>> color_icons;
  std::vector<std::array<u32, 4>> pixel_patterns;
  std::vector<std::array<u32, 4>> color_cursors;
  std::vector<PaletteState> palettes;
  u32 window_palette = 0, default_palette = 0, nil_window_palette = 0;
  u32 active_palette = 0;
  std::vector<u8> default_color_table;
  std::array<bool, 256> palette_reserved{};
  std::array<std::array<u8, 6>, 256> palette_saved_colors{};
  std::vector<OwnedRegion> regions;
  std::vector<OwnedRegion> disposed_paint_regions;
  classic68k_vbl::Manager vbl;
  std::unordered_set<u32> menu_records;
  std::array<HandleState, (kHandleLimit - kHandleStart) / 4> handle_states{};
  std::array<u32, 1024> toolbox_traps{};
  std::array<std::optional<u32>, 256> os_traps{};
  struct OSPatchFrame { u32 stack; u16 instruction; };
  std::vector<OSPatchFrame> os_patch_frames;
  u32 next_code = kCodeStart;
  u32 next_resource = kCodeLimit;
  u32 next_system = kSystemHeapStart;
  u32 next_handle = kHandleStart;
  u32 reserved_handles_end = kHandleStart + kMasterBlockSize;
  u32 jump_start = 0, jump_size = 0, a5_start = 0, a5_end = 0;
  u32 graf_global = 0, window_port = 0, window_color_port = 0, default_port = 0;
  u32 app_window = 0, front_window = 0, activation_window = 0, delivered_active_window = 0;
  u32 selected_hidden_window = 0;
  struct PendingActivation {
    u32 window = 0, ticks = 0, where = 0;
    u16 modifiers = 0;
    bool activating = false;
  };
  std::optional<PendingActivation> pending_activation;
  u32 window_structure_region = 0, window_content_region = 0;
  u32 window_update_region = 0, saved_visible_region = 0, updating_window = 0;
  std::array<int16_t, 4> app_window_bounds{};
  struct RetainedWindow {
    u32 address, structure, content, update, saved_visible, palette, automatic_palette;
    std::array<int16_t, 4> bounds;
    std::vector<u8> title;
  };
  std::vector<RetainedWindow> retained_windows;
  std::vector<std::pair<u32, classic_region::Region>> integrated_preserved_content;
  std::vector<u8> integrated_drag_background, integrated_drag_coverage;
  std::vector<u8> integrated_drag_table;
  bool integrated_drag_visible = false;
  bool integrated_drag_dirty = false;
  bool viewer_fullscreen = false;
  bool integrated_mouse_down = false;
  std::vector<std::pair<u32, int16_t>> window_procedures;
  std::vector<u8> app_window_title;
  std::vector<std::pair<u32, u32>> window_titles;
  struct StandaloneControl { u32 handle, owner; u16 procedure; };
  std::vector<StandaloneControl> standalone_controls;
  bool standalone_control_warning = false;
  u32 window_automatic_palette = 0;
  u32 menu_handle = 0, menu_address = 0, text_scrap = 0, text_address = 0;
  u32 scrap_handle = 0;
  uint64_t scrap_generation = 0;
  bool scrap_generation_valid = false;
  std::unordered_set<u32> text_edits;
  std::unordered_map<u32, std::vector<u8>> text_edit_styles;
  struct TEClickTracking {
    u32 handle, stack, anchor_start, anchor_end, click_offset;
    int16_t last_v, last_h;
    bool words, moved;
  };
  std::optional<TEClickTracking> te_click_tracking;
  struct RegionDrag {
    u32 stack, action;
    int16_t start_v, start_h, origin_v, origin_h, axis;
    std::array<int16_t, 4> limit, slop;
    std::array<u8, 8> pattern;
    classic_region::Region outline, clip, drawn;
    int dh = 0, dv = 0;
    unsigned callback_phase = 0;
  };
  std::optional<RegionDrag> region_drag;
  u32 menu_proc = 0;
  std::array<u32, 4> dialog_strings{};
  std::array<u32, 4> dialog_addresses{};
  bool graf_initialized = false, fonts_initialized = false;
  bool event_warning = false;
  u32 close_event_window = 0;
  int16_t close_event_h = 0, close_event_v = 0;
  std::chrono::steady_clock::time_point next_integrated_sync{};
  bool menu_color_warning = false;
  bool gestalt_warning = false;
  bool quickdraw_warning = false;
  bool sound_warning = false;
  bool window_hilite_warning = false;
  bool soundbase_capturing = false;
  u32 soundbase_capture_base = 0;
  std::optional<u32> soundbase_first_write;
  bool null_move_warning = false;
  const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point next_vbl = started + std::chrono::nanoseconds(16666667);
  bool fault = false;
  u32 fault_address = 0;

  bool valid(u32 addr, u64 size) const {
    if (external_valid) return size <= UINT32_MAX && external_valid(addr, (u32)size);
    return (u64)addr + size <= memory.size();
  }
  u8 r8(u32 addr) const { return external_read ? external_read(addr) : memory[addr]; }
  u16 r16(u32 addr) const { return (u16)((u16)r8(addr) << 8 | r8(addr + 1)); }
  u32 r32(u32 addr) const { return (u32)r16(addr) << 16 | r16(addr + 2); }
  void w8(u32 addr, u8 value) {
    if (external_write) external_write(addr, value);
    else memory[addr] = value;
  }
  void w16(u32 addr, u16 value) {
    w8(addr, (u8)(value >> 8));
    w8(addr + 1, (u8)value);
  }
  void w32(u32 addr, u32 value) { w16(addr, (u16)(value >> 16)); w16(addr + 2, (u16)value); }
  // Pascal Boolean results occupy the first byte of a word-aligned stack slot.
  void write_boolean(u32 addr, bool value) { w16(addr, value ? 0x0100 : 0); }

  bool sane(u32 sp) { return sane_manager.execute(sp); }


  void register_handle(u32 handle, u32 address, u32 logical_size, u8 flags = 0) {
    std::erase_if(disposed_paint_regions,
                  [handle](const OwnedRegion& region) { return region.handle == handle; });
    handle_states[(handle - kHandleStart) / 4] = {address, logical_size, flags};
    w32(handle, address);
  }

  void forget_handle(u32 handle) {
    handle_states[(handle - kHandleStart) / 4] = {};
    w32(handle, 0);
    free_handles.push_back(handle);
  }

  int handle_state(u32 handle, u16 op, u8 value, u8& result) {
    if (handle < kHandleStart || handle >= kHandleLimit || (handle & 3)) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k handle 0x%08x\n", handle);
      return handle ? -111 : -109;
    }
    HandleState& state = handle_states[(handle - kHandleStart) / 4];
    if (!r32(handle)) return -109;
    if (!state.address || r32(handle) != state.address) {
      std::fprintf(stderr, "cocaine: invalid or relocated 68k handle 0x%08x\n", handle);
      return -111;
    }
    if (op == 0xa029) state.flags |= 0x80;
    else if (op == 0xa02a) state.flags &= ~0x80;
    else if (op == 0xa049) state.flags |= 0x40;
    else if (op == 0xa04a) state.flags &= ~0x40;
    else if (op == 0xa06a) state.flags = value;
    result = state.flags;
    return 0;
  }

  void free_block(std::vector<FreeBlock>& blocks, FreeBlock released) const {
    if (!released.size) return;
    for (size_t i = 0; i < blocks.size();) {
      if (blocks[i].address + blocks[i].size == released.address) {
        released.address = blocks[i].address;
        released.size += blocks[i].size;
      } else if (released.address + released.size == blocks[i].address) {
        released.size += blocks[i].size;
      } else {
        ++i;
        continue;
      }
      blocks.erase(blocks.begin() + i);
      i = 0;
    }
    blocks.push_back(released);
  }

  bool pointer_allocation_overlaps(u32 start, u32 size, u32 sp) const {
    const u64 end = (u64)start + size;
    return (graf_initialized && start < graf_global + 4 && end > graf_global - 202) ||
           ((u64)start < (u64)sp + 4 && end + 4 > sp);
  }

  u32 max_pointer_size(bool system, u32 sp) const {
    const auto& blocks = system ? free_system : free_resources;
    const u32 next = system ? next_system : next_resource;
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    return max_pointer_size(blocks, next, limit, sp);
  }

  u32 max_pointer_size(const std::vector<FreeBlock>& blocks, u32 next, u32 limit, u32 sp) const {
    u32 best = 0;
    auto consider = [&](u32 start, u32 size) {
      u64 end = (u64)start + size;
      if (graf_initialized && start < graf_global + 4 && end > graf_global - 202)
        end = std::max<u64>(start, graf_global - 202);
      if ((u64)start < (u64)sp + 4 && end + 4 > sp)
        end = std::max<u64>(start, sp >= 4 ? sp - 4 : 0);
      const u32 candidate = (u32)(end - start) & ~3u;
      if (candidate < 4 || candidate <= best) return;
      best = candidate;
    };
    for (const FreeBlock& block : blocks) consider(block.address, block.size);
    consider(next, limit - next);
    return best;
  }

  u32 free_pointer_memory(bool system) const {
    const auto& blocks = system ? free_system : free_resources;
    u32 total = system ? kSystemHeapLimit - next_system : kResourceLimit - next_resource;
    for (const FreeBlock& block : blocks) total += block.size;
    return total;
  }

  struct HeapBlock {
    u32 handle, address, size;
    bool movable, purgeable;
  };

  bool heap_blocks(bool system, u32 protected_handle, std::vector<HeapBlock>& blocks) const {
    auto append = [&](u32 handle, u32 address, u32 size, bool pinned) {
      if (!address && !size) return true;
      const auto& state = handle_states[(handle - kHandleStart) / 4];
      const u32 start = system ? kSystemHeapStart : kCodeLimit;
      const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
      if (state.address != address || r32(handle) != address || address < start ||
          !size || (u64)address + size > limit) {
        std::fprintf(stderr, "cocaine: invalid 68k heap handle 0x%08x\n", handle);
        return false;
      }
      const bool movable = !pinned && handle != protected_handle &&
                           handle != grow_zone_protected_handle && !(state.flags & 0x80);
      blocks.push_back({handle, address, size, movable, movable && (state.flags & 0x40)});
      return true;
    };
    for (const auto& entry : managed_handles)
      if (!entry.code && entry.system == system &&
          !append(entry.handle, entry.address, entry.size,
                  menu_records.count(entry.handle) != 0 ||
                  std::any_of(standalone_controls.begin(), standalone_controls.end(),
                      [&](const StandaloneControl& item) { return item.handle == entry.handle; }) ||
                  pixel_pattern_part(entry.handle) ||
                  std::any_of(palettes.begin(), palettes.end(),
                      [&](const PaletteState& palette) { return palette.handle == entry.handle; })))
        return false;
    if (!system) {
      for (const auto& entry : resource_handles)
        if (entry.resource->type != kCodeType &&
            !append(entry.handle, entry.address, entry.size,
                    menu_records.count(entry.handle) != 0 || (entry.resource->attributes & 2)))
          return false;
      for (const auto& entry : regions)
        if (!append(entry.handle, entry.address, entry.allocation, !entry.disposable)) return false;
    }
    std::sort(blocks.begin(), blocks.end(),
              [](const HeapBlock& a, const HeapBlock& b) { return a.address < b.address; });
    return true;
  }

  void relocate_heap_handle(u32 handle, u32 address, bool empty = false) {
    auto& state = handle_states[(handle - kHandleStart) / 4];
    state.address = address;
    if (empty) state.logical_size = 0;
    w32(handle, address);
    for (auto& entry : managed_handles)
      if (entry.handle == handle) {
        entry.address = address;
        if (empty) entry.size = 0;
      }
    for (auto& entry : resource_handles)
      if (entry.handle == handle) {
        entry.address = address;
        if (empty) entry.size = 0;
      }
    for (auto& entry : regions)
      if (entry.handle == handle) {
        entry.address = address;
        if (empty) entry.allocation = 0;
      }
    if (handle == menu_handle) menu_address = address;
    for (auto& port : color_ports)
      for (size_t i : {2u, 3u})
        if (port.handles[i] == handle) port.addresses[i] = address;
  }

  void take_free_range(std::vector<FreeBlock>& blocks, u32 address, u32 size) const {
    const u32 end = address + size;
    std::vector<FreeBlock> result;
    for (const auto& block : blocks) {
      const u32 block_end = block.address + block.size;
      if (block_end <= address || block.address >= end) result.push_back(block);
      else {
        if (block.address < address) result.push_back({block.address, address - block.address});
        if (block_end > end) result.push_back({end, block_end - end});
      }
    }
    blocks = std::move(result);
  }

  bool plan_heap_compaction(bool system, u32 sp, u32 protected_handle,
                            std::vector<HeapBlock>& plan) const {
    std::vector<HeapBlock> blocks;
    if (!heap_blocks(system, protected_handle, blocks)) return false;
    const auto& free = system ? free_system : free_resources;
    const u32 next = system ? next_system : next_resource;
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    std::vector<HeapBlock> layout = blocks;
    for (const auto& block : free)
      layout.push_back({0, block.address, block.size, false, false});
    if (next < limit) layout.push_back({0, next, limit - next, false, false});
    std::sort(layout.begin(), layout.end(),
              [](const HeapBlock& a, const HeapBlock& b) { return a.address < b.address; });
    u32 scan = system ? kSystemHeapStart : kCodeLimit;
    for (const auto& block : layout) {
      if (block.address < scan) {
        std::fprintf(stderr, "cocaine: overlapping 68k heap allocations\n");
        return false;
      }
      scan = block.address + block.size;
    }
    scan = system ? kSystemHeapStart : kCodeLimit;
    u32 destination = scan;
    // Unlisted occupied ranges are nonrelocatable manager and pointer storage.
    for (const auto& block : layout) {
      if (scan < block.address) destination = block.address;
      scan = block.address + block.size;
      if (!block.handle) continue;
      if (!block.movable || pointer_allocation_overlaps(block.address, block.size, sp)) {
        destination = scan;
        continue;
      }
      if (graf_initialized && destination < graf_global + 4 &&
          (u64)destination + block.size > graf_global - 202)
        destination = (graf_global + 7) & ~3u;
      if ((u64)destination < (u64)sp + 4 && (u64)destination + block.size + 4 > sp)
        destination = sp <= UINT32_MAX - 7 ? (sp + 7) & ~3u : block.address;
      if (destination > block.address) destination = block.address;
      plan.push_back({block.handle, destination, block.size, block.movable, block.purgeable});
      destination += block.size;
    }
    return true;
  }

  bool compact_heap(bool system, u32 requested, u32 sp, u32 protected_handle = 0) {
    disposed_paint_regions.clear();
    if (max_pointer_size(system, sp) >= requested) return true;
    std::vector<HeapBlock> plan;
    if (!plan_heap_compaction(system, sp, protected_handle, plan)) return false;
    auto& free = system ? free_system : free_resources;
    u32& next = system ? next_system : next_resource;
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    free_block(free, {next, limit - next});
    next = limit;
    for (const auto& block : plan) {
      const u32 address = r32(block.handle);
      if (address != block.address) {
        std::memmove(memory.data() + block.address, memory.data() + address, block.size);
        free_block(free, {address, block.size});
        take_free_range(free, block.address, block.size);
        relocate_heap_handle(block.handle, block.address);
      }
    }
    std::sort(free.begin(), free.end(),
              [](const FreeBlock& a, const FreeBlock& b) { return a.address < b.address; });
    return true;
  }

  bool max_compacted_block(bool system, u32 sp, u32& size) const {
    std::vector<HeapBlock> plan;
    if (!plan_heap_compaction(system, sp, 0, plan)) return false;
    auto free = system ? free_system : free_resources;
    const u32 next = system ? next_system : next_resource;
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    free_block(free, {next, limit - next});
    for (const auto& block : plan) {
      const u32 address = r32(block.handle);
      if (address != block.address) {
        free_block(free, {address, block.size});
        take_free_range(free, block.address, block.size);
      }
    }
    size = max_pointer_size(free, limit, limit, sp);
    return true;
  }
  int purge_heap(bool system, u32 requested, u32 sp, u32 protected_handle = 0) {
    if (max_pointer_size(system, sp) >= requested) return 0;
    std::vector<HeapBlock> blocks;
    if (!heap_blocks(system, protected_handle, blocks)) return -111;
    auto& free = system ? free_system : free_resources;
    u32& next = system ? next_system : next_resource;
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    for (const auto& block : blocks) {
      if (!block.purgeable || pointer_allocation_overlaps(block.address, block.size, sp)) continue;
      free_block(free, {next, limit - next});
      next = limit;
      free_block(free, {block.address, block.size});
      relocate_heap_handle(block.handle, 0, true);
      menu_records.erase(block.handle);
      if (max_pointer_size(system, sp) >= requested) return 0;
    }
    return -108;
  }

  bool recover_heap(bool system, u32 size, u32 sp, u32 protected_handle = 0) {
    constexpr unsigned kMaxStalledGrowZoneCalls = 64;
    unsigned stalled_calls = 0;
    u32 previous_free = 0, previous_largest = 0;
    bool called_grow_zone = false;
    for (;;) {
      if (!compact_heap(system, size, sp, protected_handle)) return false;
      if (max_pointer_size(system, sp) >= size) return true;
      const int error = purge_heap(system, size, sp, protected_handle);
      if (error != 0 && error != -108) return false;
      if (!compact_heap(system, size, sp, protected_handle)) return false;
      if (max_pointer_size(system, sp) >= size) return true;
      if (system || !grow_zone_proc || grow_zone_running || !grow_zone_callback) return false;
      const u32 available = free_pointer_memory(system);
      const u32 largest = max_pointer_size(system, sp);
      // Measure after purging too: marking blocks purgeable can be real progress.
      // Allow transient bookkeeping-only callbacks, but not an unbounded host loop.
      if (called_grow_zone && available <= previous_free && largest <= previous_largest) {
        if (++stalled_calls == kMaxStalledGrowZoneCalls) {
          std::fprintf(stderr, "cocaine: 68k grow-zone callback made no heap progress "
                               "after %u consecutive calls (need %u bytes)\n",
                       stalled_calls, size);
          return false;
        }
      } else {
        stalled_calls = 0;
      }
      previous_free = available;
      previous_largest = largest;
      called_grow_zone = true;
      const u32 previous_root = r32(0x328);
      grow_zone_protected_handle = protected_handle;
      w32(0x328, protected_handle);
      grow_zone_running = true;
      u32 freed = 0;
      const bool ok = grow_zone_callback(size, sp, freed);
      grow_zone_running = false;
      grow_zone_protected_handle = 0;
      w32(0x328, previous_root);
      if (!ok || !freed) return false;
    }
  }

  bool set_grow_zone(u32 procedure) {
    const u32 zone = r32(0x118);
    if (zone) {
      if ((zone & 1) || zone < 0x1000 || !valid(zone, 20)) {
        std::fprintf(stderr, "cocaine: invalid 68k SetGrowZone heap zone\n");
        return false;
      }
      w32(zone + 16, procedure);
    } else {
      grow_zone_proc = procedure;
    }
    w16(0x220, 0);
    return true;
  }

  int set_application_limit(u32 limit) {
    if (r32(0x2aa) != 0 || limit > kResourceLimit) {
      std::fprintf(stderr, "cocaine: 68k SetApplLimit exceeds the fixed application arena "
                           "or uses a custom application zone\n");
      return -108;
    }
    // Both arenas already extend to their physical limits. Lowering ApplLimit
    // prevents future growth, but must not cut back an existing heap.
    application_limit = limit;
    w32(0x130, limit);
    return 0;
  }

  bool compact_heap_upward(bool system, u32 requested, u32 sp) {
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    std::vector<HeapBlock> blocks;
    if (!heap_blocks(system, 0, blocks)) return false;
    auto& free = system ? free_system : free_resources;
    u32& next = system ? next_system : next_resource;
    auto available = free;
    free_block(available, {next, limit - next});
    for (auto& block : blocks) {
      if (pointer_allocation_overlaps(block.address, block.size, sp)) block.movable = false;
      if (block.movable) free_block(available, {block.address, block.size});
    }
    if (graf_initialized) take_free_range(available, graf_global - 202, 206);
    take_free_range(available, sp >= 4 ? sp - 4 : 0,
                    sp >= 4 && sp <= UINT32_MAX - 4 ? 8 : 4);
    std::vector<u32> candidates;
    for (const auto& range : available) candidates.push_back((range.address + 3) & ~3u);
    for (const auto& block : blocks) candidates.push_back((block.address + block.size + 3) & ~3u);
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    std::vector<HeapBlock> moves;
    // A movable handle can cross a locked block or pointer, but cannot occupy
    // its storage. Plan from high addresses so execution cannot overwrite a
    // handle that has not moved yet.
    bool fits = false;
    for (u32 candidate : candidates) {
      for (const auto& range : available)
        if (candidate >= range.address && (u64)candidate + requested <=
            (u64)range.address + range.size) fits = true;
      if (!fits) continue;
      auto targets = available;
      take_free_range(targets, candidate, requested);
      moves.clear();
      for (auto block = blocks.rbegin(); block != blocks.rend(); ++block) {
        if (!block->movable) continue;
        bool found = false;
        u32 destination = block->address;
        for (const auto& range : targets) {
          if (range.size < block->size) continue;
          const u32 address = (range.address + range.size - block->size) & ~3u;
          if (address >= range.address && address >= destination) {
            destination = address;
            found = true;
          }
        }
        if (!found) { fits = false; break; }
        take_free_range(targets, destination, block->size);
        moves.push_back({block->handle, destination, block->size, true, block->purgeable});
      }
      if (fits) break;
    }
    if (!fits) return false;
    disposed_paint_regions.clear();
    free_block(free, {next, limit - next});
    next = limit;
    for (const auto& move : moves) {
      const u32 address = r32(move.handle);
      if (address == move.address) continue;
      std::memmove(memory.data() + move.address, memory.data() + address, move.size);
      free_block(free, {address, move.size});
      take_free_range(free, move.address, move.size);
      relocate_heap_handle(move.handle, move.address);
    }
    std::sort(free.begin(), free.end(),
        [](const FreeBlock& a, const FreeBlock& b) { return a.address < b.address; });
    return true;
  }

  int reserve_memory(u32 requested, u32 sp, bool system) {
    if (!system && r32(0x118) != 0) {
      std::fprintf(stderr, "cocaine: 68k ReserveMem with a custom heap zone is not supported\n");
      return -108;
    }
    const u32 start = system ? kSystemHeapStart : kCodeLimit;
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    const u64 allocation = ((u64)requested + 3) & ~3ull;
    if ((int32_t)requested < 0 || allocation > limit - start) return -108;
    if (!allocation) return 0;
    if (compact_heap_upward(system, (u32)allocation, sp) ||
        max_pointer_size(system, sp) >= allocation) return 0;
    if (!recover_heap(system, (u32)allocation, sp)) return -108;
    compact_heap_upward(system, (u32)allocation, sp);
    return max_pointer_size(system, sp) >= allocation ? 0 : -108;
  }

  bool purge_space(bool system, u32 sp, std::pair<u32, u32>& result) {
    auto blocks = system ? free_system : free_resources;
    const u32 next = system ? next_system : next_resource;
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    u32 total = free_pointer_memory(system);
    std::vector<HeapBlock> handles;
    if (!heap_blocks(system, 0, handles)) return false;
    for (const auto& block : handles)
      if (block.purgeable && !pointer_allocation_overlaps(block.address, block.size, sp)) {
        total += block.size;
        free_block(blocks, {block.address, block.size});
      }
    free_block(blocks, {next, limit - next});
    result = {total, max_pointer_size(blocks, limit, limit, sp)};
    return true;
  }

  int new_pointer(u32 requested, u32 sp, bool clear, bool system, u32& address,
                  u32 protected_handle = 0) {
    address = 0;
    if (!system && r32(0x118) != 0) {
      std::fprintf(stderr, "cocaine: 68k NewPtr with a custom heap zone is not supported\n");
      return -108;
    }
    auto& free_blocks = system ? free_system : free_resources;
    u32& next = system ? next_system : next_resource;
    const u32 start_address = system ? kSystemHeapStart : kCodeLimit;
    const u32 limit = system ? kSystemHeapLimit : kResourceLimit;
    const u64 allocation = std::max<u64>(4, ((u64)requested + 3) & ~3ull);
    if ((int32_t)requested < 0 || allocation > limit - start_address) {
      std::fprintf(stderr, "cocaine: invalid or oversized 68k NewPtr request\n");
      return -108;
    }
    if (!recover_heap(system, (u32)allocation, sp, protected_handle)) {
      std::fprintf(stderr, "cocaine: 68k NewPtr memory exhausted\n");
      return -108;
    }
    size_t index = 0;
    while (index < free_blocks.size() &&
           (free_blocks[index].size < allocation ||
            pointer_allocation_overlaps(free_blocks[index].address, (u32)allocation, sp))) ++index;
    if (index == free_blocks.size() && allocation > limit - next) {
      std::fprintf(stderr, "cocaine: 68k NewPtr memory exhausted\n");
      return -108;
    }
    const u32 start = index == free_blocks.size() ? next : free_blocks[index].address;
    const u32 end = start + (u32)allocation;
    if (pointer_allocation_overlaps(start, (u32)allocation, sp)) {
      std::fprintf(stderr, "cocaine: overlapping 68k NewPtr memory\n");
      return -108;
    }
    if (index == free_blocks.size()) {
      next = end;
    } else {
      free_blocks[index].address += (u32)allocation;
      free_blocks[index].size -= (u32)allocation;
      if (!free_blocks[index].size) free_blocks.erase(free_blocks.begin() + index);
    }
    if (clear) std::fill_n(memory.begin() + start, (u32)allocation, 0);
    pointers.push_back({start, requested, (u32)allocation, system});
    address = start;
    return 0;
  }

  int pointer_operation(u32 address, bool dispose) {
    const auto block = std::find_if(pointers.begin(), pointers.end(),
        [address](const PointerBlock& item) { return item.address == address; });
    if (block == pointers.end()) {
      std::fprintf(stderr, "cocaine: invalid 68k pointer 0x%08x\n", address);
      return -111;
    }
    const int size = (int)block->logical_size;
    if (dispose) {
      for (const SoundChannel& channel : sound_channels) {
        if (channel.address >= block->address &&
            (u64)channel.address < (u64)block->address + block->allocated_size) {
          std::fprintf(stderr, "cocaine: cannot dispose a 68k pointer containing an open sound channel\n");
          return -111;
        }
      }
      for (const MonoPort& port : mono_ports) {
        if (port.address >= block->address &&
            (u64)port.address < (u64)block->address + block->allocated_size) {
          std::fprintf(stderr, "cocaine: cannot dispose a 68k pointer containing an open port\n");
          return -111;
        }
      }
      for (const ColorPort& port : color_ports) {
        if (port.address >= block->address &&
            (u64)port.address < (u64)block->address + block->allocated_size) {
          std::fprintf(stderr, "cocaine: cannot dispose a 68k pointer containing an open color port\n");
          return -111;
        }
      }
      free_block(block->system ? free_system : free_resources, {block->address, block->allocated_size});
      pointers.erase(block);
      return 0;
    }
    return size;
  }

  SoundChannel* sound_channel(u32 address) {
    auto it = std::find_if(sound_channels.begin(), sound_channels.end(),
                           [address](const SoundChannel& channel) {
                             return channel.address == address;
                           });
    return it == sound_channels.end() ? nullptr : &*it;
  }

  bool sound_busy(const SoundChannel& channel) const {
    return (channel.playback && channel.playback->busy()) || channel.double_playback ||
           !channel.commands.empty() ||
           std::chrono::steady_clock::now() < channel.wait_until;
  }

  float sound_gain(const SoundChannel& channel, bool right) const {
    if ((channel.attributes & 3) == (right ? 2u : 3u)) return 0;
    const u32 level = right ? default_output_volume & 0xffff : default_output_volume >> 16;
    return (right ? channel.right : channel.left) * level / 256.0f;
  }

  void update_sound_gain(SoundChannel& channel) {
    const float left = sound_gain(channel, false), right = sound_gain(channel, true);
    if (channel.playback) channel.playback->set_gain(left, right);
    if (channel.double_playback) channel.double_playback->set_gain(left, right);
  }

  bool submit_double_buffer(SoundChannel& channel, unsigned index) {
    const u32 buffer = channel.double_buffers[index];
    if ((buffer & 1) || buffer < 0x1000 || !valid(buffer, 16)) return false;
    const u32 frames = r32(buffer), flags = r32(buffer + 4);
    const u64 size = (u64)frames * channel.double_channels * (channel.double_bits / 8);
    if (!(flags & 1) || !size || size > kMemorySize ||
        !valid(buffer + 16, size)) return false;
    return channel.double_playback->submit(index,
        std::span<const u8>(memory.data() + buffer + 16, (size_t)size),
        channel.double_channels, channel.double_bits, (flags & 4) != 0);
  }

  int read_sound_buffer(u32 header, SoundBuffer& buffer) const {
    if ((header & 1) || header < 0x1000 || !valid(header, 22)) return -50;
    const u32 pointer = r32(header);
    const u32 rate = r32(header + 8);
    const u8 encoding = r8(header + 20);
    u32 channels = 1, bits = 8, offset = 22;
    u64 length = r32(header + 4);
    if (encoding == 0xff) {
      if (!valid(header, 64)) return -50;
      channels = r32(header + 4);
      bits = r16(header + 48);
      if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16)) return -4;
      length = (u64)r32(header + 22) * channels * (bits / 8);
      offset = 64;
    } else if (encoding != 0) {
      return -4;
    }
    const u64 data = pointer ? pointer : (u64)header + offset;
    if (!length || length > kMemorySize || data < 0x1000 || data > UINT32_MAX ||
        !valid((u32)data, length) || rate < 1000u * 65536u ||
        length % (channels * (bits / 8))) return -50;
    // bufferCmd plays once; header loop points apply to frequency commands.
    buffer = {(u32)data, (u32)length, channels, bits, rate};
    return 0;
  }

  int start_sound_buffer(SoundChannel& channel, u32 header) {
    SoundBuffer buffer;
    const int error = read_sound_buffer(header, buffer);
    if (error) return error;
    if (!sound_manager_output || !*sound_manager_output) return -4;
    channel.playback = (*sound_manager_output)(
        std::span<const u8>(memory.data() + buffer.address, buffer.size), buffer.channels, buffer.bits,
        buffer.rate / 65536.0, sound_gain(channel, false), sound_gain(channel, true),
        !(channel.attributes & 4));
    return channel.playback ? 0 : -4;
  }

  int sound_command(SoundChannel& channel, const SoundCommand& command, bool immediate) {
    if (command.code == 4) {
      channel.commands.clear();
      channel.wait_until = {};
      w16(channel.address + 32, r16(channel.address + 34));
      return 0;
    }
    if (command.code == 3) {
      if (channel.playback) channel.playback->stop();
      channel.playback.reset();
      if (channel.double_playback) channel.double_playback->stop();
      channel.double_playback.reset();
      return 0;
    }
    if (command.code == 46) {
      channel.left = ((command.param2 >> 16) & 0xffff) / 256.0f;
      channel.right = (command.param2 & 0xffff) / 256.0f;
      update_sound_gain(channel);
      return 0;
    }
    if (command.code == 0) return 0;
    if (command.code == 81) {
      SoundBuffer buffer;
      const int error = read_sound_buffer(command.param2, buffer);
      if (error) return error;
      if (channel.playback) channel.playback->stop();
      return start_sound_buffer(channel, command.param2);
    }
    if (command.code == 10 && !immediate) {
      channel.wait_until = std::chrono::steady_clock::now() +
          std::chrono::nanoseconds((u64)command.param1 * 1000000000 / 60);
      return 0;
    }
    return -4;
  }

  int queue_sound_command(SoundChannel& channel, const SoundCommand& command) {
    if (command.code != 0 && command.code != 3 && command.code != 4 &&
        command.code != 10 && command.code != 13 && command.code != 46 &&
        command.code != 81) return -4;
    if (command.code == 81) {
      SoundBuffer buffer;
      const int error = read_sound_buffer(command.param2, buffer);
      if (error) return error;
    }
    if (channel.commands.size() >= channel.capacity) return -203;
    const u16 tail = r16(channel.address + 34);
    if (tail >= channel.capacity) return -50;
    const u32 entry = channel.address + 36 + 8 * tail;
    w16(entry, command.code); w16(entry + 2, command.param1); w32(entry + 4, command.param2);
    w16(channel.address + 34, (tail + 1) % channel.capacity);
    channel.commands.push_back(command);
    return 0;
  }

  int new_handle(u32 requested, u32 sp, bool clear, u32& handle,
                 bool system = false, u32 protected_handle = 0) {
    handle = 0;
    if (free_handles.empty() && next_handle == reserved_handles_end && !more_masters()) {
      std::fprintf(stderr, "cocaine: 68k NewHandle master pointers exhausted\n");
      return -108;
    }
    u32 address;
    const int error = new_pointer(requested, sp, clear, system, address, protected_handle);
    if (error) return error;
    const u32 allocation = pointers.back().allocated_size;
    pointers.pop_back();
    if (free_handles.empty()) {
      handle = next_handle;
      next_handle += 4;
    } else {
      handle = free_handles.back();
      free_handles.pop_back();
    }
    register_handle(handle, address, requested);
    managed_handles.push_back({handle, address, allocation, false, system});
    return 0;
  }

  bool new_palette(u32 sp) {
    if ((sp & 1) || !valid(sp, 14)) {
      std::fprintf(stderr, "cocaine: invalid 68k NewPalette stack\n");
      return false;
    }
    const int16_t entries = (int16_t)r16(sp + 8);
    const u32 source_handle = r32(sp + 4);
    const int16_t usage = (int16_t)r16(sp + 2);
    const int16_t tolerance = (int16_t)r16(sp);
    if (entries < 0) {
      std::fprintf(stderr, "cocaine: unsupported 68k NewPalette entry count %d\n", entries);
      return false;
    }
    if (!quickdraw || !init_color(sp) || !valid_color_device()) return false;
    u32 source_table = 0;
    u32 source_entries = 0;
    if (source_handle) {
      if ((source_handle & 1) || source_handle < 0x1000 || !valid(source_handle, 4)) {
        std::fprintf(stderr, "cocaine: invalid 68k NewPalette color-table handle\n");
        return false;
      }
      source_table = r32(source_handle);
      if ((source_table & 1) || source_table < 0x1000 || !valid(source_table, 8)) {
        std::fprintf(stderr, "cocaine: invalid 68k NewPalette color table\n");
        return false;
      }
      source_entries = (u32)r16(source_table + 6) + 1;
      if (source_entries > 32767 || !valid(source_table, 8 + (u64)source_entries * 8) ||
          (source_handle >= kHandleStart && source_handle < kHandleLimit && !(source_handle & 3) &&
           (handle_states[(source_handle - kHandleStart) / 4].address != source_table ||
            handle_states[(source_handle - kHandleStart) / 4].logical_size <
                8 + source_entries * 8))) {
        std::fprintf(stderr, "cocaine: invalid 68k NewPalette color-table entries\n");
        return false;
      }
    }

    constexpr u32 palette_header_size = 16;
    constexpr u32 color_info_size = 16;
    const u32 size = palette_header_size + (u32)entries * color_info_size;
    u32 handle;
    if (new_handle(size, sp, true, handle, false, source_handle)) {
      std::fprintf(stderr, "cocaine: cannot allocate 68k Palette Manager handle\n");
      return false;
    }
    const u32 address = r32(handle);
    w16(address, (u16)entries);
    for (u32 i = 0; i < (u32)entries; ++i) {
      const u32 color_info = address + palette_header_size + i * color_info_size;
      if (i < source_entries) {
        const u32 color_entry = source_table + 8 + i * 8;
        std::copy_n(memory.begin() + color_entry + 2, 6, memory.begin() + color_info);
      }
      w16(color_info + 6, (u16)usage);
      w16(color_info + 8, (u16)tolerance);
    }
    palettes.push_back({handle, (u16)entries});
    w32(sp + 10, handle);
    m68k_set_reg(M68K_REG_A0, handle);
    m68k_set_reg(M68K_REG_SP, sp + 10);
    return true;
  }

  bool copy_palette(u32 source, u32 sp, u32& result) {
    const auto item = std::find_if(palettes.begin(), palettes.end(),
                                    [source](const PaletteState& p) { return p.handle == source; });
    if (item == palettes.end() || source < kHandleStart || source >= kHandleLimit ||
        (source & 3)) {
      std::fprintf(stderr, "cocaine: invalid 68k source palette\n");
      return false;
    }
    const HandleState& state = handle_states[(source - kHandleStart) / 4];
    const u32 address = r32(source);
    if (!address || state.address != address || state.logical_size < 16 || !valid(address, 16)) {
      std::fprintf(stderr, "cocaine: invalid 68k source palette data\n");
      return false;
    }
    const u32 count = r16(address);
    const u32 size = 16 + count * 16;
    if (count > 32767 || size > state.logical_size || !valid(address, size)) {
      std::fprintf(stderr, "cocaine: invalid 68k source palette entries\n");
      return false;
    }
    if (new_handle(size, sp, true, result, false, source)) {
      std::fprintf(stderr, "cocaine: cannot allocate 68k palette copy\n");
      return false;
    }
    const u32 dest = r32(result);
    w16(dest, (u16)count);
    for (u32 i = 0; i < count; ++i)
      std::copy_n(memory.begin() + address + 16 + i * 16, 10,
                  memory.begin() + dest + 16 + i * 16);
    palettes.push_back({result, (u16)count});
    return true;
  }

  bool palette_from_resource(const ClassicResource& resource, u32 sp, u32& result) {
    u32 handle;
    if (!get_resource(resource, handle)) return false;
    const HandleState& state = handle_states[(handle - kHandleStart) / 4];
    const u32 address = r32(handle);
    if (state.address != address || state.logical_size < 16 || !valid(address, 16)) {
      std::fprintf(stderr, "cocaine: invalid 68k palette resource header\n");
      return false;
    }
    const u32 count = r16(address);
    const u32 size = 16 + count * 16;
    if (count > 32767 || size > state.logical_size || !valid(address, size)) {
      std::fprintf(stderr, "cocaine: invalid 68k palette resource entries\n");
      return false;
    }
    if (new_handle(size, sp, true, result, false, handle)) {
      std::fprintf(stderr, "cocaine: cannot allocate 68k resource palette\n");
      return false;
    }
    const u32 dest = r32(result);
    w16(dest, (u16)count);
    for (u32 i = 0; i < count; ++i)
      std::copy_n(memory.begin() + address + 16 + i * 16, 10,
                  memory.begin() + dest + 16 + i * 16);
    palettes.push_back({result, (u16)count});
    return true;
  }

  bool init_palettes(u32 sp) {
    if (default_palette) return true;
    if (!quickdraw) {
      std::fprintf(stderr, "cocaine: 68k Palette Manager requires Color QuickDraw\n");
      return false;
    }
    const ClassicResource* resource = find(0x706c7474, 0); // 'pltt'
    if (resource) return palette_from_resource(*resource, sp, default_palette);
    if (new_handle(48, sp, true, default_palette)) {
      std::fprintf(stderr, "cocaine: cannot allocate 68k default palette\n");
      return false;
    }
    const u32 address = r32(default_palette);
    w16(address, 2);
    for (u32 i = 0; i < 3; ++i) w16(address + 16 + i * 2, 0xffff);
    palettes.push_back({default_palette, 2});
    return true;
  }

  PaletteState* palette_data(u32 handle, u32& address, u32& count) {
    auto item = std::find_if(palettes.begin(), palettes.end(),
                             [handle](const PaletteState& p) { return p.handle == handle; });
    if (item == palettes.end() || handle < kHandleStart || handle >= kHandleLimit || (handle & 3)) {
      std::fprintf(stderr, "cocaine: invalid 68k palette handle 0x%08x\n", handle);
      return nullptr;
    }
    const HandleState& state = handle_states[(handle - kHandleStart) / 4];
    address = r32(handle);
    if (!address || state.address != address || state.logical_size < 16 || !valid(address, 16)) {
      std::fprintf(stderr, "cocaine: invalid 68k palette data\n");
      return nullptr;
    }
    count = r16(address);
    if (count > 32767 || state.logical_size < 16 + count * 16 || !valid(address, 16 + count * 16)) {
      std::fprintf(stderr, "cocaine: invalid 68k palette entries\n");
      return nullptr;
    }
    return &*item;
  }

  bool palette_color_table(u32 handle, u32& address, u32& count) const {
    if ((handle & 1) || handle < 0x1000 || !valid(handle, 4)) {
      std::fprintf(stderr, "cocaine: invalid 68k color table handle\n");
      return false;
    }
    address = r32(handle);
    if ((address & 1) || address < 0x1000 || !valid(address, 8)) {
      std::fprintf(stderr, "cocaine: invalid 68k color table data\n");
      return false;
    }
    count = (u32)r16(address + 6) + 1;
    const u32 size = 8 + count * 8;
    if (count > 32767 || !valid(address, size) ||
        (handle >= kHandleStart && handle < kHandleLimit && !(handle & 3) &&
         (handle_states[(handle - kHandleStart) / 4].address != address ||
          handle_states[(handle - kHandleStart) / 4].logical_size < size))) {
      std::fprintf(stderr, "cocaine: invalid 68k color table entries\n");
      return false;
    }
    return true;
  }

  bool install_palette_table(const std::vector<u8>& desired) {
    if (desired.size() != color_table_snapshot.size() || desired.size() != 8 + 256 * 8 ||
        !valid_color_device()) return false;
    std::vector<u8> entries;
    for (u32 index = 0; index < 256; ++index) {
      const u32 offset = 8 + index * 8;
      if (!std::equal(desired.begin() + offset + 2, desired.begin() + offset + 8,
                      color_table_snapshot.begin() + offset + 2)) {
        entries.push_back((u8)(index >> 8));
        entries.push_back((u8)index);
        entries.insert(entries.end(), desired.begin() + offset + 2, desired.begin() + offset + 8);
      }
    }
    if (entries.empty()) return true;
    std::vector<u8> updated;
    if (!quickdraw->set_entries(-1, entries, updated) ||
        updated.size() != color_table_snapshot.size()) {
      std::fprintf(stderr, "cocaine: cannot update 68k palette device colors\n");
      return false;
    }
    std::copy(updated.begin(), updated.end(), memory.begin() + r32(color_table));
    color_table_snapshot = std::move(updated);
    return true;
  }

  bool activate_palette(u32 window, u32 sp) {
    if (!quickdraw || !init_palettes(sp) || !init_color(sp) || !valid_color_device()) return false;
    const auto retained = std::find_if(retained_windows.begin(), retained_windows.end(),
        [window](const RetainedWindow& item) { return item.address == window; });
    if (window && window != app_window && retained == retained_windows.end()) {
      std::fprintf(stderr, "cocaine: invalid 68k ActivatePalette window 0x%08x\n", window);
      return false;
    }
    if (window && front_window != window) return true;
    const u32 selected_palette = window == app_window ? window_palette :
        retained != retained_windows.end() ? retained->palette : 0;
    const u32 handle = window ? (selected_palette ? selected_palette : default_palette)
                              : (nil_window_palette ? nil_window_palette : default_palette);
    u32 address, count;
    PaletteState* palette = palette_data(handle, address, count);
    if (!palette) return false;
    std::vector<u8> desired = color_table_snapshot;
    if (active_palette) {
      u32 old_address, old_count;
      PaletteState* old = palette_data(active_palette, old_address, old_count);
      if (!old) return false;
      for (u32 index = 0; index < 256; ++index)
        if (palette_reserved[index])
          std::copy(palette_saved_colors[index].begin(), palette_saved_colors[index].end(),
                    desired.begin() + 10 + index * 8);
      if (active_palette != handle) old->indexes.clear();
    }
    std::array<bool, 256> used{};
    std::array<bool, 256> reserved{};
    std::array<std::array<u8, 6>, 256> saved_colors{};
    used[0] = used[255] = true;
    std::vector<int16_t> indexes(count, -1);
    auto write_color = [&](u32 entry, u32 index) {
      std::copy_n(memory.begin() + address + 16 + entry * 16, 6,
                  desired.begin() + 10 + index * 8);
    };
    auto distance = [&](u32 entry, u32 index) {
      int result = 0;
      for (u32 n = 0; n < 3; ++n) {
        const int wanted = r16(address + 16 + entry * 16 + n * 2);
        const u32 offset = 10 + index * 8 + n * 2;
        const int actual = ((int)desired[offset] << 8) | desired[offset + 1];
        result = std::max(result, std::abs(wanted - actual));
      }
      return result;
    };
    for (int pass = 0; pass < 4; ++pass) {
      for (u32 i = 0; i < count; ++i) {
        const u16 usage = r16(address + 16 + i * 16 + 6);
        if (usage & 0x2000) continue;
        const bool animated = (usage & 4) != 0, explicit_index = (usage & 8) != 0;
        const bool tolerant = (usage & 2) != 0;
        if ((pass == 0 && !(explicit_index && animated)) ||
            (pass == 1 && !(explicit_index && tolerant && !animated)) ||
            (pass == 2 && (!animated || explicit_index)) ||
            (pass == 3 && (!tolerant || animated || explicit_index))) continue;
        int index = -1;
        if (explicit_index) {
          index = (int)(i & 255);
        } else if (animated && active_palette == handle && i < palette->indexes.size() &&
                   palette->indexes[i] > 0 && palette->indexes[i] < 255 &&
                   !used[palette->indexes[i]]) {
          index = palette->indexes[i];
        } else if (tolerant && !animated) {
          int best_distance = 65536;
          for (int j = 0; j < 256; ++j) {
            if (used[j] && j != 0 && j != 255) continue;
            const int d = distance(i, (u32)j);
            if (d < best_distance) { best_distance = d; index = j; }
          }
          const u16 tolerance = r16(address + 16 + i * 16 + 8);
          if (best_distance <= tolerance) {
            indexes[i] = (int16_t)index;
            continue;
          }
          index = -1;
        }
        if (index < 0) {
          for (int j = 1; j < 255; ++j)
            if (!used[j]) { index = j; break; }
        }
        if (index < 0) continue;
        used[index] = true;
        indexes[i] = (int16_t)index;
        if (animated && !reserved[index]) {
          std::copy_n(desired.begin() + 10 + index * 8, 6, saved_colors[index].begin());
          reserved[index] = true;
        }
        write_color(i, (u32)index);
      }
    }
    const bool color_environment_changed = desired != color_table_snapshot;
    if (!install_palette_table(desired)) return false;
    palette->indexes = std::move(indexes);
    palette_reserved = reserved;
    palette_saved_colors = saved_colors;
    active_palette = handle;
    if (color_environment_changed) {
      std::vector<RetainedWindow> windows = retained_windows;
      if (app_window) windows.push_back(current_window_state());
      for (const auto& affected : windows) {
        if (!memory[affected.address + 110]) continue;
        const u32 affected_palette = affected.palette ? affected.palette : default_palette;
        u32 affected_address, affected_count;
        const PaletteState* state = palette_data(affected_palette, affected_address, affected_count);
        if (!state) return false;
        const u16 update_bit = affected.address == front_window ? 0x4000 : 0x2000;
        if (!(state->updates & update_bit)) continue;
        classic_region::Region content, update;
        std::string error;
        if (!read_region(affected.content, content) || !read_region(affected.update, update) ||
            !classic_region::unite(update, content, update, &error) ||
            !write_region(affected.update, update, sp)) {
          std::fprintf(stderr, "cocaine: cannot invalidate 68k palette color changes: %s\n",
                       error.c_str());
          return false;
        }
      }
    }
    return true;
  }

  bool resize_palette(u32 handle, u32 count, u32 sp) {
    u32 address, previous;
    PaletteState* palette = palette_data(handle, address, previous);
    if (!palette || count > 32767) {
      std::fprintf(stderr, "cocaine: invalid 68k ResizePalette size\n");
      return false;
    }
    const int error = set_handle_size(handle, 16 + count * 16, sp);
    w16(0x220, (u16)error);
    if (error) {
      std::fprintf(stderr, "cocaine: cannot resize 68k palette (%d)\n", error);
      return false;
    }
    address = r32(handle);
    for (u32 i = previous; i < count; ++i) {
      const u32 entry = address + 16 + i * 16;
      std::fill_n(memory.begin() + entry, 16, 0);
      for (u32 n = 0; n < 3; ++n) w16(entry + n * 2, 0xffff);
    }
    w16(address, (u16)count);
    palette->entries = (u16)count;
    palette->indexes.resize(count, -1);
    return true;
  }

  bool palette_entry(u16 op, u32 sp) {
    const u32 size = op == 0xaa9d ? 14 : 10;
    if ((sp & 1) || !valid(sp, size)) {
      std::fprintf(stderr, "cocaine: invalid 68k palette entry stack\n");
      return false;
    }
    const bool usage = op == 0xaa9d || op == 0xaa9e;
    const bool get = op == 0xaa9b || op == 0xaa9d;
    const u32 handle = r32(sp + (op == 0xaa9d ? 10 : 6));
    const int16_t index = (int16_t)r16(sp + (op == 0xaa9d ? 8 : 4));
    u32 address, count;
    PaletteState* palette = palette_data(handle, address, count);
    if (!palette || index < 0 || (u32)index >= count) {
      std::fprintf(stderr, "cocaine: invalid 68k palette entry %d\n", (int)index);
      return false;
    }
    const u32 entry = address + 16 + (u32)index * 16;
    if (op == 0xaa9e) {
      w16(entry + 6, r16(sp + 2));
      w16(entry + 8, r16(sp));
    } else {
      const u32 value = r32(sp + (op == 0xaa9d ? 4 : 0));
      const u32 tolerance = op == 0xaa9d ? r32(sp) : 0;
      const u32 length = usage ? 2 : 6;
      if ((value & 1) || value < 0x1000 || !valid(value, length) ||
          (usage && ((tolerance & 1) || tolerance < 0x1000 || !valid(tolerance, 2)))) {
        std::fprintf(stderr, "cocaine: invalid 68k palette entry pointer\n");
        return false;
      }
      if (get && usage) {
        w16(value, r16(entry + 6));
        w16(tolerance, r16(entry + 8));
      } else if (get) {
        std::copy_n(memory.begin() + entry, 6, memory.begin() + value);
      } else {
        std::array<u8, 6> color;
        std::copy_n(memory.begin() + value, 6, color.begin());
        std::copy(color.begin(), color.end(), memory.begin() + entry);
      }
    }
    m68k_set_reg(M68K_REG_SP, sp + size);
    return true;
  }

  bool palette_to_ctab(u32 sp) {
    if ((sp & 1) || !valid(sp, 8)) {
      std::fprintf(stderr, "cocaine: invalid 68k Palette2CTab stack\n");
      return false;
    }
    const u32 dest = r32(sp), source = r32(sp + 4);
    if (!source || !dest) {
      m68k_set_reg(M68K_REG_SP, sp + 8);
      return true;
    }
    u32 address, count;
    if (!palette_data(source, address, count) || dest < kHandleStart ||
        dest >= kHandleLimit || (dest & 3) || !r32(dest)) {
      std::fprintf(stderr, "cocaine: invalid 68k Palette2CTab destination\n");
      return false;
    }
    std::vector<u8> colors;
    colors.reserve(count * 6);
    for (u32 i = 0; i < count; ++i)
      colors.insert(colors.end(), memory.begin() + address + 16 + i * 16,
                    memory.begin() + address + 22 + i * 16);
    const int error = set_handle_size(dest, 8 + count * 8, sp);
    w16(0x220, (u16)error);
    if (error) {
      std::fprintf(stderr, "cocaine: cannot resize 68k Palette2CTab destination (%d)\n", error);
      return false;
    }
    const u32 table = r32(dest);
    w32(table, 0); w16(table + 4, 0); w16(table + 6, (u16)(count - 1));
    for (u32 i = 0; i < count; ++i) {
      w16(table + 8 + i * 8, (u16)i);
      std::copy_n(colors.begin() + i * 6, 6, memory.begin() + table + 10 + i * 8);
    }
    m68k_set_reg(M68K_REG_SP, sp + 8);
    return true;
  }

  bool copy_palette_entries(u32 sp) {
    if ((sp & 1) || !valid(sp, 14)) {
      std::fprintf(stderr, "cocaine: invalid 68k CopyPalette stack\n");
      return false;
    }
    const int16_t length = (int16_t)r16(sp), dest_index = (int16_t)r16(sp + 2);
    const int16_t source_index = (int16_t)r16(sp + 4);
    const u32 dest = r32(sp + 6), source = r32(sp + 10);
    u32 src_address, src_count, dst_address, dst_count;
    if (length < 0 || source_index < 0 || dest_index < 0 ||
        !palette_data(source, src_address, src_count) ||
        !palette_data(dest, dst_address, dst_count) ||
        (u32)source_index + (u32)length > src_count ||
        (u32)dest_index + (u32)length > 32767) {
      std::fprintf(stderr, "cocaine: invalid 68k CopyPalette range\n");
      return false;
    }
    std::vector<u8> entries;
    entries.reserve((u32)length * 10);
    for (int i = 0; i < length; ++i)
      entries.insert(entries.end(), memory.begin() + src_address + 16 + (source_index + i) * 16,
                     memory.begin() + src_address + 26 + (source_index + i) * 16);
    if ((u32)dest_index + (u32)length > dst_count &&
        !resize_palette(dest, (u32)dest_index + (u32)length, sp)) return false;
    dst_address = r32(dest);
    for (int i = 0; i < length; ++i) {
      const u32 entry = dst_address + 16 + (dest_index + i) * 16;
      std::copy_n(entries.begin() + i * 10, 10, memory.begin() + entry);
      std::fill_n(memory.begin() + entry + 10, 6, 0);
    }
    m68k_set_reg(M68K_REG_SP, sp + 14);
    return true;
  }

  bool animate_palette(u16 op, u32 sp) {
    const u32 stack_size = op == 0xaa99 ? 10 : 14;
    if ((sp & 1) || !valid(sp, stack_size) || !init_palettes(sp)) {
      std::fprintf(stderr, "cocaine: invalid 68k palette animation stack\n");
      return false;
    }
    const u32 window = r32(sp + (op == 0xaa99 ? 6 : 10));
    if (window && window != app_window) {
      std::fprintf(stderr, "cocaine: invalid 68k palette animation window\n");
      return false;
    }
    const u32 handle = window ? (window_palette ? window_palette : default_palette)
                              : (nil_window_palette ? nil_window_palette : default_palette);
    u32 address, count;
    PaletteState* palette = palette_data(handle, address, count);
    if (!palette) return false;
    const int16_t dest = (int16_t)r16(sp + (op == 0xaa99 ? 4 : 2));
    const int16_t length = op == 0xaa99 ? 1 : (int16_t)r16(sp);
    if (dest < 0 || length < 0 || (u32)dest + (u32)length > count) {
      std::fprintf(stderr, "cocaine: invalid 68k palette animation range\n");
      return false;
    }
    std::vector<u8> colors;
    colors.reserve((u32)length * 6);
    if (op == 0xaa99) {
      const u32 color = r32(sp);
      if ((color & 1) || color < 0x1000 || !valid(color, 6)) {
        std::fprintf(stderr, "cocaine: invalid 68k AnimateEntry color\n");
        return false;
      }
      colors.insert(colors.end(), memory.begin() + color, memory.begin() + color + 6);
    } else {
      const int16_t first = (int16_t)r16(sp + 4);
      u32 table, table_count;
      if (first < 0 || !palette_color_table(r32(sp + 6), table, table_count) ||
          (u32)first + (u32)length > table_count) {
        std::fprintf(stderr, "cocaine: invalid 68k AnimatePalette color table range\n");
        return false;
      }
      for (int i = 0; i < length; ++i)
        colors.insert(colors.end(), memory.begin() + table + 10 + (first + i) * 8,
                      memory.begin() + table + 16 + (first + i) * 8);
    }
    std::vector<u8> desired = color_table_snapshot;
    for (int i = 0; i < length; ++i) {
      const u32 index = (u32)dest + i;
      const u32 entry = address + 16 + index * 16;
      if (!(r16(entry + 6) & 4)) continue;
      if (active_palette == handle && index < palette->indexes.size() &&
          palette->indexes[index] >= 0) {
        const u32 offset = 10 + (u32)palette->indexes[index] * 8;
        std::copy_n(colors.begin() + i * 6, 6, desired.begin() + offset);
      }
    }
    if (active_palette == handle && !install_palette_table(desired)) return false;
    for (int i = 0; i < length; ++i) {
      const u32 entry = address + 16 + ((u32)dest + i) * 16;
      if (r16(entry + 6) & 4)
        std::copy_n(colors.begin() + i * 6, 6, memory.begin() + entry);
    }
    m68k_set_reg(M68K_REG_SP, sp + stack_size);
    return true;
  }

  bool palette_color(int16_t entry, u32 sp, bool set_port, bool foreground, u32& index) {
    if (!init_palettes(sp) || !init_color(sp) || !valid_color_device()) return false;
    classic_region::Region clip;
    if (!valid_color_port(clip)) return false;
    const u32 port_address = r32(graf_global);
    auto port = std::find_if(color_ports.begin(), color_ports.end(),
                             [port_address](const ColorPort& p) { return p.address == port_address; });
    if (port == color_ports.end()) {
      std::fprintf(stderr, "cocaine: palette color requires a managed 68k color port\n");
      return false;
    }
    const u32 handle = port_address == app_window ? window_palette :
                       port->palette ? port->palette : default_palette;
    u32 address, count;
    PaletteState* palette = palette_data(handle ? handle : default_palette, address, count);
    if (!palette || entry < 0 || (u32)entry >= count) {
      std::fprintf(stderr, "cocaine: invalid 68k palette color entry %d\n", (int)entry);
      return false;
    }
    const u32 color_address = address + 16 + (u32)entry * 16;
    const u16 usage = r16(color_address + 6);
    std::array<uint16_t, 3> color{};
    for (u32 n = 0; n < 3; ++n) color[n] = r16(color_address + n * 2);
    bool indexed = false;
    if (!port->offscreen && (usage & 8)) {
      index = (u16)entry & 255;
      indexed = true;
    } else if (!port->offscreen && (usage & 4) && active_palette == handle &&
               (u32)entry < palette->indexes.size() && palette->indexes[entry] >= 0) {
      index = (u32)palette->indexes[entry];
      indexed = true;
    } else if (!quickdraw->color_to_index(color, index) || index > 255) {
      std::fprintf(stderr, "cocaine: cannot resolve 68k palette color\n");
      return false;
    }
    if (set_port) {
      if (indexed) {
        std::fprintf(stderr, "cocaine: 68k indexed palette foreground and background drawing is not supported\n");
        return false;
      }
      for (u32 n = 0; n < 3; ++n) w16(port_address + (foreground ? 36 : 42) + n * 2, color[n]);
      w32(port_address + (foreground ? 80 : 84), index);
    }
    return true;
  }

  bool ctab_to_palette(u32 sp) {
    if (!quickdraw || (sp & 1) || !valid(sp, 12)) {
      std::fprintf(stderr, "cocaine: invalid 68k CTab2Palette stack or QuickDraw state\n");
      return false;
    }
    const u32 source = r32(sp + 8), dest = r32(sp + 4);
    if (!source || !dest) {
      m68k_set_reg(M68K_REG_SP, sp + 12);
      return true;
    }
    const auto palette = std::find_if(palettes.begin(), palettes.end(),
                                      [dest](const PaletteState& p) { return p.handle == dest; });
    if (palette == palettes.end() || dest < kHandleStart || dest >= kHandleLimit || (dest & 3) ||
        (source & 1) || source < 0x1000 || !valid(source, 4)) {
      std::fprintf(stderr, "cocaine: invalid 68k CTab2Palette handle\n");
      return false;
    }
    const HandleState& palette_state = handle_states[(dest - kHandleStart) / 4];
    const u32 dest_address = r32(dest), table = r32(source);
    if (!dest_address || palette_state.address != dest_address || palette_state.logical_size < 16 ||
        !valid(dest_address, 16) || (table & 1) || table < 0x1000 || !valid(table, 8)) {
      std::fprintf(stderr, "cocaine: invalid 68k CTab2Palette data\n");
      return false;
    }
    const u32 count = (u32)r16(table + 6) + 1;
    const u32 table_size = 8 + count * 8;
    if (count > 32767 || !valid(table, table_size) ||
        (source >= kHandleStart && source < kHandleLimit && !(source & 3) &&
         (handle_states[(source - kHandleStart) / 4].address != table ||
          handle_states[(source - kHandleStart) / 4].logical_size < table_size))) {
      std::fprintf(stderr, "cocaine: invalid 68k CTab2Palette color table\n");
      return false;
    }
    std::vector<u8> colors;
    colors.reserve(count * 6);
    for (u32 i = 0; i < count; ++i)
      colors.insert(colors.end(), memory.begin() + table + 10 + i * 8,
                    memory.begin() + table + 16 + i * 8);
    const int error = set_handle_size(dest, 16 + count * 16, sp);
    w16(0x220, (u16)error);
    if (error) {
      std::fprintf(stderr, "cocaine: cannot resize 68k CTab2Palette destination (%d)\n", error);
      return false;
    }
    const u32 address = r32(dest);
    w16(address, (u16)count);
    for (u32 i = 0; i < count; ++i) {
      const u32 entry = address + 16 + i * 16;
      std::copy_n(colors.begin() + i * 6, 6, memory.begin() + entry);
      w16(entry + 6, r16(sp + 2));
      w16(entry + 8, r16(sp));
      std::fill_n(memory.begin() + entry + 10, 6, 0);
    }
    palette->entries = (u16)count;
    m68k_set_reg(M68K_REG_SP, sp + 12);
    return true;
  }

  bool set_palette(u32 sp) {
    if ((sp & 1) || !valid(sp, 10)) {
      std::fprintf(stderr, "cocaine: invalid 68k SetPalette stack\n");
      return false;
    }
    const u16 argument = r16(sp);
    const u16 updates = (argument & 0x8000) ? argument :
                        r8(sp) ? 0xe000 : 0xc000;
    const u32 palette = r32(sp + 2);
    const u32 window = r32(sp + 6);
    auto port = std::find_if(color_ports.begin(), color_ports.end(),
                             [window](const ColorPort& item) { return item.address == window; });
    u32 address, count;
    PaletteState* state = palette_data(palette, address, count);
    if ((updates != 0x8000 && updates != 0xa000 &&
         updates != 0xc000 && updates != 0xe000) ||
        (window && window != 0xffffffff && window != app_window && port == color_ports.end()) ||
        !state) {
      std::fprintf(stderr, "cocaine: unsupported 68k SetPalette arguments "
                           "window=0x%08x palette=0x%08x updates=0x%04x\n",
                   window, palette, updates);
      return false;
    }
    state->updates = updates;
    if (window == 0xffffffff) default_palette = palette;
    else if (window == 0) nil_window_palette = palette;
    else {
      if (port != color_ports.end()) port->palette = palette;
      if (window == app_window) window_palette = palette;
      else {
        const auto retained = std::find_if(retained_windows.begin(), retained_windows.end(),
            [window](const RetainedWindow& item) { return item.address == window; });
        if (retained != retained_windows.end()) retained->palette = palette;
      }
    }
    if (window && window == front_window && !activate_palette(window, sp)) return false;
    m68k_set_reg(M68K_REG_SP, sp + 10);
    return true;
  }

  bool get_palette(u32 sp) {
    if (!quickdraw || (sp & 1) || !valid(sp, 8)) {
      std::fprintf(stderr, "cocaine: invalid 68k GetPalette stack or QuickDraw state\n");
      return false;
    }
    const u32 window = r32(sp);
    const auto port = std::find_if(color_ports.begin(), color_ports.end(),
                                   [window](const ColorPort& item) { return item.address == window; });
    if (window && window != 0xffffffff && window != app_window && port == color_ports.end()) {
      std::fprintf(stderr, "cocaine: invalid 68k GetPalette window 0x%08x\n", window);
      return false;
    }
    if (window == 0xffffffff && !init_palettes(sp)) return false;
    if (window == app_window && window && !window_palette) {
      if (!init_palettes(sp) || !copy_palette(default_palette, sp, window_palette)) return false;
    }
    const u32 palette = window == 0xffffffff ? default_palette :
                        window == 0 ? nil_window_palette :
                        window == app_window ? window_palette : port->palette;
    w32(sp + 4, palette);
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  bool flush_events(u16 which_mask, u16 stop_mask, u16& stopped) {
    struct Entry { u32 address; u16 what; };
    std::vector<Entry> entries;
    std::unordered_set<u32> seen;
    u32 node = r32(0x14c), last = 0;
    const u32 tail = r32(0x150);
    while (node) {
      if (entries.size() == 4096) {
        std::fprintf(stderr, "cocaine: 68k FlushEvents event queue exceeds supported limit\n");
        return false;
      }
      if ((node & 1) || node < 0x1000 || !valid(node, 22) || !seen.insert(node).second) {
        std::fprintf(stderr, "cocaine: invalid 68k FlushEvents event queue\n");
        return false;
      }
      entries.push_back({node, r16(node + 6)});
      last = node;
      node = r32(node);
    }
    if (last != tail) {
      std::fprintf(stderr, "cocaine: invalid 68k FlushEvents event queue tail\n");
      return false;
    }
    std::vector<u32> addresses;
    addresses.reserve(entries.size());
    for (const auto& entry : entries) addresses.push_back(entry.address);
    std::sort(addresses.begin(), addresses.end());
    for (size_t i = 1; i < addresses.size(); ++i) {
      if ((u64)addresses[i - 1] + 22 > addresses[i]) {
        std::fprintf(stderr, "cocaine: overlapping 68k FlushEvents queue entries\n");
        return false;
      }
    }
    stopped = 0;
    bool stop = false;
    u32 first = 0, previous = 0;
    for (const auto& entry : entries) {
      const bool os_event = (entry.what >= 1 && entry.what <= 5) || entry.what == 7;
      const u16 bit = os_event ? (u16)(1u << entry.what) : 0;
      if (!stop && (stop_mask & bit)) {
        stopped = entry.what;
        stop = true;
      }
      if (!stop && (which_mask & bit)) continue;
      if (!first) first = entry.address;
      if (previous) w32(previous, entry.address);
      previous = entry.address;
    }
    if (previous) w32(previous, 0);
    w32(0x14c, first);
    w32(0x150, previous);

    // The guest queue precedes the presenter queue, as in event_avail().
    // Peeking at the union preserves stop events without consuming them.
    constexpr u16 os_event_mask = 0x00be;
    const u16 mask = (which_mask | stop_mask) & os_event_mask;
    if (stop || !mask || (!integrated && !quickdraw)) return true;
    auto input_event = [&](u16 requested, bool consume, ClassicInputEvent& input, bool& found) {
      return integrated ? integrated->input_event(requested, consume, input, found)
                        : quickdraw->input_event(requested, consume, input, found);
    };
    size_t count = 0;
    for (;;) {
      ClassicInputEvent input;
      bool found = false;
      if (!input_event(mask, false, input, found)) return false;
      if (!found) return true;
      if (input.what >= 16 || !(mask & (1u << input.what))) {
        std::fprintf(stderr, "cocaine: invalid 68k FlushEvents presenter event\n");
        return false;
      }
      const u16 bit = (u16)(1u << input.what);
      if (stop_mask & bit) {
        stopped = input.what;
        return true;
      }
      if (count == 4096) {
        std::fprintf(stderr, "cocaine: 68k FlushEvents presenter queue exceeds supported limit\n");
        return false;
      }
      ClassicInputEvent removed;
      bool consumed = false;
      if (!input_event(bit, true, removed, consumed)) return false;
      if (!consumed || removed.what != input.what) {
        std::fprintf(stderr, "cocaine: 68k FlushEvents presenter queue changed during removal\n");
        return false;
      }
      if (removed.what == 1 && removed.close_window &&
          removed.close_window == close_event_window && removed.h == close_event_h &&
          removed.v == close_event_v) close_event_window = 0;
      ++count;
    }
  }

  bool event_avail(u32 sp, u32 stack_size, u16 mask, u32 dest, bool consume, bool& found,
                   bool window_updates = true) {
    if ((sp & 1) || !valid(sp, stack_size)) {
      std::fprintf(stderr, "cocaine: invalid 68k EventAvail stack\n");
      return false;
    }
    if ((dest & 1) || dest < 0x1000 || !valid(dest, 16) ||
        (dest < sp + stack_size && (u64)dest + 16 > sp)) {
      std::fprintf(stderr, "cocaine: invalid 68k EventAvail destination\n");
      return false;
    }
    const u32 head = r32(0x14c), tail = r32(0x150);
    u32 node = head, last = 0, match = 0, match_previous = 0;
    std::unordered_set<u32> seen;
    while (node) {
      if (seen.size() == 4096) {
        std::fprintf(stderr, "cocaine: 68k EventAvail event queue exceeds supported limit\n");
        return false;
      }
      if ((node & 1) || node < 0x1000 || !valid(node, 22) ||
          !seen.insert(node).second ||
          (dest < (u64)node + 22 && (u64)dest + 16 > node) ||
          (sp < (u64)node + 22 && (u64)sp + stack_size > node)) {
        std::fprintf(stderr, "cocaine: invalid 68k EventAvail event queue\n");
        return false;
      }
      const u16 what = r16(node + 6);
      if (what < 1 || what > 8) {
        std::fprintf(stderr, "cocaine: unsupported 68k EventAvail queued event %u\n", what);
        return false;
      }
      if (!match && (mask & (1u << what))) {
        match = node;
        match_previous = last;
      }
      last = node;
      node = r32(node);
    }
    if (last != tail) {
      std::fprintf(stderr, "cocaine: invalid 68k EventAvail event queue tail\n");
      return false;
    }
    if (!event_warning) {
      std::fprintf(stderr, "cocaine: 68k event processing is incomplete; "
                   "some window events and high-level events are not supported\n");
      event_warning = true;
    }
    // Coalesce unobserved transitions to the last delivered and selected windows.
    if (window_updates && (mask & (1u << 8)) &&
        delivered_active_window != activation_window) {
      const bool activating = delivered_active_window == 0;
      const u32 window = activating ? activation_window : delivered_active_window;
      if (!pending_activation) {
        ClassicInputEvent input;
        bool ignored = false;
        if (integrated) {
          if (!integrated->input_event(0, false, input, ignored)) return false;
        } else if (quickdraw && !quickdraw->input_event(0, false, input, ignored)) return false;
        if (input.available) {
          if (!remember_integrated_mouse(input.modifiers)) return false;
          w16(0x830, (u16)input.v);
          w16(0x832, (u16)input.h);
        }
        const auto elapsed = std::chrono::steady_clock::now() - started;
        const u32 ticks = (u32)(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() * 60 / 1000);
        pending_activation = PendingActivation{
            window, ticks, r32(0x830),
            (u16)(((input.available ? input.modifiers : 0x0080) & ~1u) |
                  (activating ? 1u : 0u)), activating};
      }
      const auto event = *pending_activation;
      const auto elapsed = std::chrono::steady_clock::now() - started;
      w32(0x16a, (u32)(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() * 60 / 1000));
      w16(dest, 8);
      w32(dest + 2, event.window);
      w32(dest + 6, event.ticks);
      w32(dest + 10, event.where);
      w16(dest + 14, event.modifiers);
      if (consume) {
        delivered_active_window = event.activating ? event.window : 0;
        pending_activation.reset();
      }
      found = true;
      return true;
    }
    if (match) {
      if (r16(match + 6) == 1) close_event_window = 0;
      std::memcpy(memory.data() + dest, memory.data() + match + 6, 16);
      if (!remember_integrated_mouse(r16(dest + 14))) return false;
      if (consume) {
        const u32 next = r32(match);
        if (match_previous) w32(match_previous, next);
        else w32(0x14c, next);
        if (tail == match) w32(0x150, match_previous);
      }
    } else {
      const auto elapsed = std::chrono::steady_clock::now() - started;
      const auto ticks = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() * 60 / 1000;
      w32(0x16a, (u32)ticks);
      ClassicInputEvent input;
      bool input_found = false;
      if (integrated) {
        if (!integrated->input_event(mask, consume, input, input_found)) return false;
      } else if (quickdraw &&
                 !quickdraw->input_event(mask, consume, input, input_found)) return false;
      if (input.available) {
        if (!remember_integrated_mouse(input.modifiers)) return false;
        w16(0x830, (u16)input.v);
        w16(0x832, (u16)input.h);
      }
      if (input_found) {
        if (input.what == 1) {
          close_event_window = input.close_window;
          close_event_h = input.h;
          close_event_v = input.v;
        }
        w16(dest, input.what);
        w32(dest + 2, input.message);
        w32(dest + 6, (u32)ticks - (input.current_ticks - input.when));
        w16(dest + 10, (u16)input.v);
        w16(dest + 12, (u16)input.h);
        w16(dest + 14, input.modifiers);
        match = 1;
      } else {
        u16 what = 0;
        u32 update_window = 0;
        if (window_updates && (mask & (1u << 6)) && !draw_window_pictures(sp)) return false;
        if (window_updates && (mask & (1u << 6)) && app_window) {
          if (!window_list_intact()) {
            std::fprintf(stderr, "cocaine: invalid 68k window list during event processing\n");
            return false;
          }
          auto pending_update = [&](u32 window, u32 handle) {
            if (!memory[window + 110]) return true;
            classic_region::Region update;
            if (r32(window + 122) != handle || !read_region(handle, update)) {
              std::fprintf(stderr, "cocaine: invalid 68k window update region\n");
              return false;
            }
            if (!update.bands().empty()) update_window = window;
            return true;
          };
          if (!pending_update(app_window, window_update_region)) return false;
          for (auto it = retained_windows.rbegin();
               !update_window && it != retained_windows.rend(); ++it)
            if (!pending_update(it->address, it->update)) return false;
          if (update_window) {
            what = 6;
            match = 1;
          }
        }
        w16(dest, what);
        w32(dest + 2, update_window);
        w32(dest + 6, (u32)ticks);
        w32(dest + 10, r32(0x830));
        w16(dest + 14, input.available ? input.modifiers : 0x0080);
      }
    }
    found = match != 0;
    return true;
  }

  bool mouse_state(ClassicInputEvent& input) {
    bool found = false;
    if (integrated) {
      if (!integrated->input_event(0, false, input, found)) return false;
    } else if (quickdraw && !quickdraw->input_event(0, false, input, found)) return false;
    if (!input.available) {
      std::fprintf(stderr, "cocaine: 68k mouse state requires Classic display presentation\n");
      return false;
    }
    w16(0x830, (u16)input.v);
    w16(0x832, (u16)input.h);
    if (!remember_integrated_mouse(input.modifiers)) return false;
    return true;
  }

  bool remember_integrated_mouse(u16 modifiers) {
    integrated_mouse_down = integrated && !(modifiers & 0x0080);
    return integrated_mouse_down || clear_screen_drag();
  }

  bool clear_screen_drag() {
    integrated_drag_background.clear();
    integrated_drag_coverage.clear();
    integrated_drag_table.clear();
    integrated_drag_dirty = false;
    if (!integrated_drag_visible) return true;
    integrated_drag_visible = false;
    return integrated->set_drag_image({}, {}, {});
  }

  bool prepare_screen_drag(u32 port, const ClassicClip& clip,
                           const std::array<int16_t, 4>& bounds,
                           ClassicClip& damage) {
    if (!integrated || !integrated_mouse_down || region_drag || known_window(port)) return true;
    const auto surface = color_port_pixels(port);
    if (surface.data() != memory.data() + color_pixels ||
        surface.size() != (size_t)screen_width * screen_height) return true;
    const auto origin = color_bitmap_origin(port);
    for (const auto& rect : clip) {
      const int top = std::max({0, (int)rect[0], bounds[0] - origin[1]});
      const int left = std::max({0, (int)rect[1], bounds[1] - origin[0]});
      const int bottom = std::min({(int)screen_height, (int)rect[2], bounds[2] - origin[1]});
      const int right = std::min({(int)screen_width, (int)rect[3], bounds[3] - origin[0]});
      if (top >= bottom || left >= right) continue;
      damage.push_back({(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right});
    }
    if (damage.empty()) return true;
    if (integrated_drag_coverage.empty()) {
      integrated_drag_background.assign(memory.begin() + color_pixels,
          memory.begin() + color_pixels + (size_t)screen_width * screen_height);
      integrated_drag_coverage.assign(integrated_drag_background.size(), 0);
    }
    for (const auto& rect : damage)
      for (int y = rect[0]; y < rect[2]; ++y)
        for (int x = rect[1]; x < rect[3]; ++x) {
          const size_t index = (size_t)y * screen_width + x;
          if (!integrated_drag_coverage[index])
            integrated_drag_background[index] = memory[color_pixels + index];
        }
    return true;
  }

  void finish_screen_drag(const ClassicClip& damage) {
    if (damage.empty()) return;
    integrated_drag_dirty = true;
    // A single composite blit can restore the old image and draw the new one.
    bool changed = false;
    for (const auto& rect : damage)
      for (int y = rect[0]; y < rect[2]; ++y)
        for (int x = rect[1]; x < rect[3]; ++x) {
          const size_t index = (size_t)y * screen_width + x;
          const bool foreground =
              memory[color_pixels + index] != integrated_drag_background[index];
          integrated_drag_coverage[index] = foreground ? 255 : 0;
          changed |= foreground;
        }
    if (!changed &&
        std::none_of(integrated_drag_coverage.begin(), integrated_drag_coverage.end(),
                     [](u8 value) { return value != 0; })) {
      // Do not hide the last published image between a restore and the next blit.
      integrated_drag_background.clear();
      integrated_drag_coverage.clear();
    }
  }

  bool draw_drag_outline(const RegionDrag& drag, const classic_region::Region& outline) {
    if (outline.bands().empty()) return true;
    if (!quickdraw->select_surface(screen_width, screen_height, screen_width,
                                  color_table_snapshot, true) ||
        !quickdraw->set_origin(0, 0) ||
        !quickdraw->paint_region(clip_rectangles(outline), clip_rectangles(drag.clip),
                                1, 1, 10, true, {0, 0, 0}, {0xffff, 0xffff, 0xffff},
                                drag.pattern, {255, 255, 255, 255, 255, 255, 255, 255},
                                std::span<u8>(memory.data() + color_pixels,
                                              screen_width * screen_height))) {
      std::fprintf(stderr, "cocaine: 68k drag outline drawing failed\n");
      return false;
    }
    return true;
  }

  bool begin_region_drag(u32 sp, bool gray) {
    if (region_drag || !window_port || !quickdraw || (sp & 1) || !valid(sp, 26)) {
      std::fprintf(stderr, "cocaine: invalid 68k DragGrayRgn stack or state\n");
      return false;
    }
    if (!clear_screen_drag()) return false;
    RegionDrag drag{};
    drag.stack = sp;
    drag.action = r32(sp);
    drag.axis = (int16_t)r16(sp + 4);
    drag.start_v = (int16_t)r16(sp + 14);
    drag.start_h = (int16_t)r16(sp + 16);
    if (drag.axis < 0 || drag.axis > 2 ||
        (drag.action && ((drag.action & 1) || drag.action < 0x1000 ||
                         !valid(drag.action, 2)))) {
      std::fprintf(stderr, "cocaine: invalid 68k drag axis or action procedure\n");
      return false;
    }
    for (auto [offset, rect] :
         {std::pair{6u, &drag.slop}, std::pair{10u, &drag.limit}}) {
      const u32 address = r32(sp + offset);
      if ((address & 1) || address < 0x1000 || !valid(address, 8)) {
        std::fprintf(stderr, "cocaine: invalid 68k drag rectangle\n");
        return false;
      }
      for (u32 n = 0; n < 4; ++n) (*rect)[n] = (int16_t)r16(address + n * 2);
      if ((*rect)[0] >= (*rect)[2] || (*rect)[1] >= (*rect)[3]) {
        std::fprintf(stderr, "cocaine: empty or inverted 68k drag rectangle\n");
        return false;
      }
    }
    classic_region::Region region, interior;
    if (!read_region(r32(sp + 18), region) ||
        !screen_port_origin(drag.origin_h, drag.origin_v) ||
        !init_color(sp) || !valid_color_device() || !read_region(r32(0x9ee), drag.clip))
      return false;
    interior = region;
    std::string error;
    for (int dh = -1; dh <= 1; ++dh) {
      for (int dv = -1; dv <= 1; ++dv) {
        classic_region::Region shifted;
        if (!classic_region::offset_pinned(region, dh, dv, shifted, &error) ||
            !classic_region::intersect(interior, shifted, interior, &error)) {
          std::fprintf(stderr, "cocaine: invalid 68k drag outline: %s\n", error.c_str());
          return false;
        }
      }
    }
    if (!classic_region::subtract(region, interior, drag.outline, &error)) {
      std::fprintf(stderr, "cocaine: invalid 68k drag outline: %s\n", error.c_str());
      return false;
    }
    if (gray) drag.pattern = {0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55};
    else std::copy_n(memory.begin() + 0xa34, 8, drag.pattern.begin());
    region_drag = std::move(drag);
    return true;
  }

  bool poll_region_drag(bool& done, u32& callback) {
    auto& drag = *region_drag;
    done = false;
    callback = 0;
    if (drag.callback_phase == 1) {
      drag.callback_phase = 2;
      callback = drag.action;
      if (callback) return true;
    }
    if (drag.callback_phase == 2) {
      drag.callback_phase = 0;
      callback = r32(0x9f6);
      if (callback) return true;
    }
    ClassicInputEvent input;
    if (!mouse_state(input)) {
      std::fprintf(stderr, "cocaine: 68k region drag mouse tracking failed\n");
      return false;
    }
    const int h = (int16_t)(input.h + drag.origin_h);
    const int v = (int16_t)(input.v + drag.origin_v);
    const bool inside = h >= drag.slop[1] && h < drag.slop[3] &&
                        v >= drag.slop[0] && v < drag.slop[2];
    drag.dh = drag.axis == 2 ? 0 :
        std::clamp(h, (int)drag.limit[1], (int)drag.limit[3] - 1) - drag.start_h;
    drag.dv = drag.axis == 1 ? 0 :
        std::clamp(v, (int)drag.limit[0], (int)drag.limit[2] - 1) - drag.start_v;
    classic_region::Region next;
    std::string error;
    done = (input.modifiers & 0x0080) != 0;
    if (!done && inside &&
        (!classic_region::offset_pinned(drag.outline, drag.dh - drag.origin_h,
                                       drag.dv - drag.origin_v, next, &error) ||
         !classic_region::intersect(next, drag.clip, next, &error))) {
      std::fprintf(stderr, "cocaine: invalid 68k moved drag outline: %s\n", error.c_str());
      return false;
    }
    if (next.bands() != drag.drawn.bands()) {
      if (integrated) {
        std::vector<ClassicIntegratedRect> rectangles;
        for (const auto& band : next.bands())
          for (const auto& span : band.spans)
            rectangles.push_back({band.top, span.left, band.bottom, span.right});
        if (!integrated->set_drag_outline(rectangles, drag.pattern)) return false;
      } else if (!draw_drag_outline(drag, drag.drawn) || !draw_drag_outline(drag, next)) {
        return false;
      }
      drag.drawn = std::move(next);
    }
    if (done) {
      w32(drag.stack + 22, inside ? (u32)(u16)drag.dv << 16 | (u16)drag.dh : 0x80008000);
      region_drag.reset();
    } else {
      drag.callback_phase = 1;
    }
    return true;
  }

  bool wait_event(u32 sp, u16 mask, u32 dest, u32 mouse_region,
                  bool& found, bool& mouse_left) {
    classic_region::Region region;
    if (mouse_region && !read_region(mouse_region, region)) return false;
    if (!event_avail(sp, 16, mask, dest, true, found)) return false;
    mouse_left = !found && mouse_region &&
        !classic_region::contains_point(region, (int16_t)r16(dest + 12), (int16_t)r16(dest + 10));
    return true;
  }

  bool more_masters() {
    if (reserved_handles_end > kHandleLimit - kMasterBlockSize) return false;
    reserved_handles_end += kMasterBlockSize;
    return true;
  }

  bool init_graf(u32 global, u32 a5, u32 sp) {
    constexpr u32 kGlobalsBeforePort = 202;
    constexpr u32 kGlobalsSize = kGlobalsBeforePort + 4;
    if ((global & 1) || global < kHandleLimit + kGlobalsBeforePort ||
        !valid(global - kGlobalsBeforePort, kGlobalsSize) ||
        (a5 & 1) || a5 < kHandleLimit || !valid(a5, 4)) {
      std::fprintf(stderr, "cocaine: invalid 68k InitGraf globals or A5\n");
      return false;
    }
    const u32 start = global - kGlobalsBeforePort;
    const u32 end = global + 4;
    const auto overlaps = [start, end](u32 address, u32 size) {
      return address < end && (u64)address + size > start;
    };
    if (overlaps(a5, 4) || overlaps(sp, 4) ||
        overlaps(screen_base, screen_row_bytes * screen_height) ||
        (a5 < screen_base + screen_row_bytes * screen_height && a5 + 4 > screen_base)) {
      std::fprintf(stderr, "cocaine: overlapping 68k InitGraf memory\n");
      return false;
    }
    std::fill(memory.begin() + start, memory.begin() + end, 0);
    w16(global - 144, 10);
    w16(global - 142, (u16)-32767); w16(global - 140, (u16)-32767);
    w16(global - 138, 32767); w16(global - 136, 32767);
    w32(global - 134, global - 144);
    w32(global - 130, global - 134);
    w32(global - 126, 1);
    w32(global - 122, screen_base);
    w16(global - 118, screen_row_bytes);
    w16(global - 112, screen_height);
    w16(global - 110, screen_width);
    for (u32 y = 0; y < 16; ++y) {
      u16 data = 0, mask = 0;
      for (u32 x = 0; x < 16; ++x) {
        const bool triangle = y < 12 && x <= y / 2;
        const bool stem = y >= 9 && x >= 2 && x <= 5 && y < 16;
        if (triangle || stem) mask |= (u16)(0x8000u >> x);
        if ((triangle && y > 1 && x > 0 && x < y / 2) ||
            (stem && x >= 3 && x <= 4 && y < 15)) data |= (u16)(0x8000u >> x);
      }
      w16(global - 108 + y * 2, data);
      w16(global - 76 + y * 2, mask);
    }
    const u32 patterns[] = {0x77dd77dd, 0x88228822, 0xaa55aa55, 0xffffffff, 0};
    for (u32 i = 0; i < 5; ++i) {
      w32(global - 40 + i * 8, patterns[i]);
      w32(global - 36 + i * 8, patterns[i]);
    }
    w32(a5, global);
    w16(0x102, 72); w16(0x104, 72); w16(0x106, screen_row_bytes);
    w32(0x824, screen_base);
    w16(0x834, 0); w16(0x836, 0);
    w16(0x838, screen_height); w16(0x83a, screen_width);
    memory[0x8f3] = 0;
    graf_global = global;
    graf_initialized = true;
    if (quickdraw) {
      if (!default_port) {
        u32 port;
        if (new_pointer(108, sp, true, false, port) || !open_color_port(port, sp)) {
          std::fprintf(stderr, "cocaine: cannot initialize 68k default graphics port\n");
          return false;
        }
        default_port = port;
      } else {
        const auto port = std::find_if(color_ports.begin(), color_ports.end(),
            [this](const ColorPort& item) { return item.address == default_port; });
        if (port == color_ports.end() || !color_port_handles_intact(*port) ||
            !valid_color_device() || !reset_color_port(*port)) {
          std::fprintf(stderr, "cocaine: cannot reinitialize 68k default graphics port\n");
          return false;
        }
      }
    }
    return true;
  }

  bool init_fonts(u32 sp) {
    if (!graf_initialized) {
      std::fprintf(stderr, "cocaine: 68k InitFonts requires InitGraf first\n");
      return false;
    }
    if (!fonts_initialized) {
      constexpr u32 kWidthListSize = 12 * 4;
      std::array<u32, 1> handles{};
      const std::array<u32, 1> sizes = {kWidthListSize};
      if (!allocate_manager_handles("InitFonts width cache", sp, sizes, handles)) return false;
      w32(0x8e4, handles[0]);
      w32(0x980, 0);
      fonts_initialized = true;
      if (!quickdraw)
        std::fprintf(stderr, "cocaine: 68k InitFonts: no system font is available; "
                     "font rendering is not supported\n");
    }
    w16(0x984, r16(0x204) + 1);
    w16(0xba6, 0);
    w16(0xba8, 12);
    memory[0xa63] = 0;
    return true;
  }

  bool init_windows(u32 sp) {
    if (!graf_initialized || !fonts_initialized) {
      std::fprintf(stderr, "cocaine: 68k InitWindows requires InitGraf and InitFonts first\n");
      return false;
    }
    if (window_port) return true;
    if (r32(graf_global - 122) != screen_base ||
        r16(graf_global - 118) != screen_row_bytes ||
        r32(graf_global - 116) != 0 ||
        r16(graf_global - 112) != screen_height ||
        r16(graf_global - 110) != screen_width) {
      std::fprintf(stderr, "cocaine: 68k InitWindows with modified screenBits is not supported\n");
      return false;
    }
    constexpr u32 kPortSize = 108, kRegionSize = 12, kRegionCount = 3;
    constexpr u32 kAllocation = kPortSize + kRegionSize * kRegionCount;
    u32 port;
    if (new_pointer(kAllocation, sp, true, false, port)) {
      std::fprintf(stderr, "cocaine: 68k InitWindows memory exhausted\n");
      return false;
    }
    const u32 needed = kRegionCount > free_handles.size()
        ? kRegionCount - (u32)free_handles.size() : 0;
    if (needed > (kHandleLimit - next_handle) / 4) {
      std::fprintf(stderr, "cocaine: 68k InitWindows master pointers exhausted\n");
      pointer_operation(port, true);
      return false;
    }
    while (next_handle + needed * 4 > reserved_handles_end) {
      if (!more_masters()) {
        std::fprintf(stderr, "cocaine: 68k InitWindows master pointers exhausted\n");
        pointer_operation(port, true);
        return false;
      }
    }
    std::array<u32, kRegionCount> handles{};
    for (u32 i = 0; i < kRegionCount; ++i) {
      if (free_handles.empty()) {
        handles[i] = next_handle;
        next_handle += 4;
      } else {
        handles[i] = free_handles.back();
        free_handles.pop_back();
      }
      const u32 region = port + kPortSize + i * kRegionSize;
      register_handle(handles[i], region, 10);
      w16(region, 10);
      w16(region + 2, i == 1 ? 0 : 20);
      w16(region + 6, screen_height);
      w16(region + 8, screen_width);
      regions.push_back({handles[i], region, kRegionSize, false});
    }
    std::copy_n(memory.begin() + graf_global - 122, 14, memory.begin() + port + 2);
    std::copy_n(memory.begin() + graf_global - 116, 8, memory.begin() + port + 16);
    w32(port + 24, handles[1]);
    w32(port + 28, handles[2]);
    w32(port + 40, 0xffffffff); w32(port + 44, 0xffffffff);
    w16(port + 52, 1); w16(port + 54, 1);
    w16(port + 56, 8);
    w32(port + 58, 0xffffffff); w32(port + 62, 0xffffffff);
    w16(port + 72, 1);
    w32(port + 80, 33); w32(port + 84, 30);
    w32(0x9d6, 0);
    w16(0x9da, 0xffff); w16(0x9dc, 0xffff);
    w32(0x9de, port);
    w32(0x9ee, handles[0]); w32(0x9f2, 0);
    w32(0xa3c, 0xaa55aa55); w32(0xa40, 0xaa55aa55);
    w32(0xa64, 0); w32(0xa68, 0); w32(0xa6c, 0); w32(0xa84, 0);
    w16(0xbaa, 20);
    memory[0x8f2] = 0;
    for (u32 y = 0; y < screen_height; ++y) {
      const u8 pixel = y < 19 ? 0 : y == 19 ? 0xff : (y & 1 ? 0x55 : 0xaa);
      std::fill_n(memory.begin() + screen_base + y * screen_row_bytes, screen_row_bytes, pixel);
    }
    window_port = port;
    if (quickdraw && !init_palettes(sp)) return false;
    std::fprintf(stderr, "cocaine: 68k InitWindows: window management is incomplete\n");
    return true;
  }

  bool paint_window_backgrounds(u32 sp, const classic_region::Region& desktop,
                                const classic_region::Region& window) {
    classic_region::Region draw;
    std::string error;
    if (!classic_region::unite(desktop, window, draw, &error)) {
      std::fprintf(stderr, "cocaine: cannot combine 68k window background damage: %s\n",
                   error.c_str());
      return false;
    }
    if (draw.bands().empty()) return true;
    std::array<u8, 8> pattern{};
    std::copy_n(memory.begin() + 0xa3c, pattern.size(), pattern.begin());
    std::vector<u8> bitmap(memory.begin() + screen_base,
                           memory.begin() + screen_base + screen_row_bytes * screen_height);
    for (const auto& band : window.bands())
      for (int y = band.top; y < band.bottom; ++y)
        for (const auto& span : band.spans)
          for (int x = span.left; x < span.right; ++x)
            bitmap[y * screen_row_bytes + x / 8] &= (u8)~(0x80 >> (x & 7));
    for (const auto& band : desktop.bands())
      for (int y = band.top; y < band.bottom; ++y)
        for (const auto& span : band.spans)
          for (int x = span.left; x < span.right; ++x) {
            u8& pixel = bitmap[y * screen_row_bytes + x / 8];
            const u8 mask = (u8)(0x80 >> (x & 7));
            pixel = (pattern[y & 7] & mask) ? pixel | mask : pixel & ~mask;
          }
    const u32 saved_port = r32(graf_global);
    const u32 saved_device = current_device;
    if (quickdraw) {
      w32(graf_global, window_port);
      current_device = color_device;
    }
    bool painted = true;
    if (quickdraw && !init_color(sp)) painted = false;
    const std::array<int16_t, 4> screen_rect = {0, 0, screen_height, screen_width};
    if (painted && color_initialized &&
        (!valid_color_device() ||
         !quickdraw->select_surface(screen_width, screen_height, screen_width,
                                    color_table_snapshot, true) ||
         !quickdraw->set_origin(0, 0) ||
         !quickdraw->copy_bitmap(bitmap, screen_row_bytes, ClassicBitmapFormat::Monochrome,
             1, 0, {}, screen_rect, screen_rect, screen_rect, clip_rectangles(draw),
             {0, 0, 0}, {0xffff, 0xffff, 0xffff},
             std::span<u8>(memory.data() + color_pixels, screen_width * screen_height))))
      painted = false;
    if (painted) std::copy(bitmap.begin(), bitmap.end(), memory.begin() + screen_base);
    if (quickdraw) {
      w32(graf_global, saved_port);
      current_device = saved_device;
      classic_region::Region clipping;
      if (!valid_color_device() || (saved_port && !valid_color_port(clipping))) painted = false;
    }
    return painted;
  }

  bool paint_windows(u32 sp, u32 window, u32 clobbered, bool behind) {
    const char* name = behind ? "PaintBehind" : "PaintOne";
    if (!behind && std::any_of(retained_windows.begin(), retained_windows.end(),
                    [this](const RetainedWindow& item) { return memory[item.address + 110] != 0; })) {
      std::fprintf(stderr, "cocaine: 68k %s with multiple visible windows is unsupported\n", name);
      return false;
    }
    if (!window_port || r32(0x9de) != window_port ||
        (window && !known_window(window)) || !window_list_intact() ||
        (app_window && (!valid(app_window, 156) || !window_list_intact() ||
                        r32(app_window + 114) != window_structure_region ||
                        r32(app_window + 118) != window_content_region)) ||
        r32(0xa6c) || r32(0xcd8) || r32(window_port + 104) ||
        r32(window_port + 2) != screen_base || r16(window_port + 6) != screen_row_bytes ||
        r32(window_port + 8) != 0 || r16(window_port + 12) != screen_height ||
        r16(window_port + 14) != screen_width || r32(window_port + 16) != 0 ||
        r16(window_port + 20) != screen_height || r16(window_port + 22) != screen_width ||
        r32(window_port + 80) != 33 || r32(window_port + 84) != 30) {
      std::fprintf(stderr, "cocaine: unsupported 68k %s window or desktop state "
                   "window=0x%08x list=0x%08x app=0x%08x front=0x%08x "
                   "wmgr=0x%08x expected=0x%08x hooks=0x%08x/0x%08x\n",
                   name, window, r32(0x9d6), app_window, front_window, r32(0x9de),
                   window_port, r32(0xa6c), r32(0xcd8));
      return false;
    }
    const u32 clip_handle = r32(window_port + 28);
    classic_region::Region region, gray, clip, visible;
    if (!read_paint_region(clobbered, region, name) || !read_region(r32(0x9ee), gray) ||
        !read_region(clip_handle, clip) || !read_region(r32(window_port + 24), visible)) {
      std::fprintf(stderr, "cocaine: invalid 68k %s region "
                   "(window=0x%08x clobbered=0x%08x gray=0x%08x clip=0x%08x visible=0x%08x)\n",
                   name, window, clobbered, r32(0x9ee), clip_handle, r32(window_port + 24));
      return false;
    }
    if (!region.bands().empty() || !behind) {
      const std::array<classic_region::Band, 1> screen = {
        classic_region::Band{0, (int16_t)screen_height, {{0, (int16_t)screen_width}}}};
      classic_region::Region bounds, window_clip, desktop, draw, window_draw, covered;
      std::string error;
      if (!classic_region::make_region(screen, bounds, &error) ||
          !classic_region::intersect(region, gray, desktop, &error) ||
          !classic_region::intersect(desktop, bounds, desktop, &error)) {
        std::fprintf(stderr, "cocaine: cannot calculate 68k %s regions: %s\n", name, error.c_str());
        return false;
      }
      std::vector<RetainedWindow> windows;
      if (app_window) windows.push_back(current_window_state());
      for (auto it = retained_windows.rbegin(); it != retained_windows.rend(); ++it)
        windows.push_back(*it);
      bool painting = false;
      for (const auto& item : windows) {
        if (item.address == window) painting = true;
        if (!memory[item.address + 110]) continue;
        classic_region::Region window_region, content, shown, damage;
        if (r32(item.address + 114) != item.structure ||
            r32(item.address + 118) != item.content ||
            !read_region(item.structure, window_region) || !read_region(item.content, content) ||
            !classic_region::subtract(window_region, covered, shown, &error) ||
            !classic_region::unite(covered, window_region, covered, &error) ||
            !classic_region::subtract(desktop, window_region, desktop, &error)) {
          std::fprintf(stderr, "cocaine: cannot calculate 68k %s window damage: %s\n",
                       name, error.c_str());
          return false;
        }
        if (!window || !painting || (!behind && item.address != window)) continue;
        if (!classic_region::intersect(shown, content, damage, &error) ||
            !classic_region::intersect(damage, region, damage, &error) ||
            !classic_region::intersect(damage, gray, damage, &error) ||
            !classic_region::intersect(damage, bounds, damage, &error) ||
            !classic_region::intersect(damage, visible, damage, &error) ||
            !classic_region::unite(window_clip, damage, window_clip, &error)) {
          std::fprintf(stderr, "cocaine: cannot clip 68k %s window damage: %s\n",
                       name, error.c_str());
          return false;
        }
        if (!damage.bands().empty() && (behind || memory[0x9da])) {
          classic_region::Region update;
          if (r32(item.address + 122) != item.update ||
              !read_region(item.update, update) ||
              !classic_region::unite(update, damage, update, &error) ||
              !write_region(item.update, update, sp) ||
              (behind && !retain_integrated_content(item.address, damage))) {
            std::fprintf(stderr, "cocaine: cannot update 68k %s window damage: %s\n",
                         name, error.c_str());
            return false;
          }
        }
        if (!behind && window) {
          classic_region::Region frame;
          if (!classic_region::subtract(window_region, content, frame, &error) ||
              !classic_region::intersect(frame, region, frame, &error)) {
            std::fprintf(stderr, "cocaine: cannot calculate 68k PaintOne frame damage: %s\n",
                         error.c_str());
            return false;
          }
          if (!frame.bands().empty()) {
            std::fprintf(stderr, "cocaine: 68k PaintOne window frames are not modeled\n");
            return false;
          }
        }
      }
      if (!behind && window) desktop = {};
      clip = desktop.bands().empty() ? window_clip : desktop;
      if (!classic_region::intersect(window_clip, visible, window_draw, &error) ||
          !classic_region::intersect(desktop, visible, draw, &error) ||
          !classic_region::unite(draw, window_draw, draw, &error)) {
        std::fprintf(stderr, "cocaine: cannot clip 68k %s damage: %s\n", name, error.c_str());
        return false;
      }
      if (!write_region(clip_handle, clip, sp)) return false;
      if (!draw.bands().empty()) {
        classic_region::Region desktop_draw;
        if (!classic_region::intersect(desktop, visible, desktop_draw, &error)) {
          std::fprintf(stderr, "cocaine: cannot clip 68k %s desktop: %s\n", name, error.c_str());
          return false;
        }
        if (!paint_window_backgrounds(sp, desktop_draw,
              !behind && r16(0x9dc) ? window_draw : classic_region::Region{})) return false;
      }
    }
    if (behind) {
      w16(0x9da, 0xffff);
      w16(0x9dc, 0xffff);
    } else {
      w32(graf_global, window_port);
    }
    return true;
  }

  bool allocate_manager_handles(const char* name, u32 sp, std::span<const u32> sizes,
                                std::span<u32> handles) {
    u32 total = 0;
    for (u32 size : sizes) total += std::max(4u, (size + 3) & ~3u);
    if (!recover_heap(false, total, sp)) {
      std::fprintf(stderr, "cocaine: 68k %s memory exhausted\n", name);
      return false;
    }
    size_t free_index = free_resources.size();
    for (size_t i = 0; i < free_resources.size(); ++i)
      if (free_resources[i].size >= total) { free_index = i; break; }
    const u32 start = free_index == free_resources.size()
        ? next_resource : free_resources[free_index].address;
    if (free_index == free_resources.size() && total > kResourceLimit - next_resource) {
      std::fprintf(stderr, "cocaine: 68k %s memory exhausted\n", name);
      return false;
    }
    const u32 end = start + total;
    if ((graf_initialized && start < graf_global + 4 && end > graf_global - 202) ||
        ((u64)start < (u64)sp + 8 && (u64)end + 4 > sp)) {
      std::fprintf(stderr, "cocaine: overlapping 68k %s memory\n", name);
      return false;
    }
    const u32 needed = sizes.size() > free_handles.size()
        ? (u32)(sizes.size() - free_handles.size()) : 0;
    if (needed > (kHandleLimit - next_handle) / 4) {
      std::fprintf(stderr, "cocaine: 68k %s master pointers exhausted\n", name);
      return false;
    }
    while (next_handle + needed * 4 > reserved_handles_end) {
      if (!more_masters()) {
        std::fprintf(stderr, "cocaine: 68k %s master pointers exhausted\n", name);
        return false;
      }
    }
    u32 address = start;
    for (size_t i = 0; i < sizes.size(); ++i) {
      u32 handle;
      if (free_handles.empty()) {
        handle = next_handle;
        next_handle += 4;
      } else {
        handle = free_handles.back();
        free_handles.pop_back();
      }
      handles[i] = handle;
      register_handle(handle, address, sizes[i]);
      const u32 size = std::max(4u, (sizes[i] + 3) & ~3u);
      std::fill_n(memory.begin() + address, size, 0);
      address += size;
    }
    if (free_index == free_resources.size()) {
      next_resource = end;
    } else {
      free_resources[free_index].address += total;
      free_resources[free_index].size -= total;
      if (!free_resources[free_index].size) free_resources.erase(free_resources.begin() + free_index);
    }
    return true;
  }

  bool read_paint_region(u32 handle, classic_region::Region& result, const char* name) const {
    const auto disposed = std::find_if(disposed_paint_regions.begin(), disposed_paint_regions.end(),
        [handle](const OwnedRegion& region) { return region.handle == handle; });
    if (disposed == disposed_paint_regions.end()) return read_region(handle, result);
    // Legacy applications sometimes paint immediately after DisposeRgn.
    const bool untouched = r32(handle) == 0 &&
        std::any_of(free_resources.begin(), free_resources.end(),
            [&disposed](const FreeBlock& block) {
              return disposed->address >= block.address &&
                     disposed->address - block.address <= block.size &&
                     disposed->allocation <= block.size - (disposed->address - block.address);
            });
    if (!untouched) return read_region(handle, result);
    const u32 size = r16(disposed->address);
    std::string error;
    if (size < 10 || size > disposed->allocation ||
        !classic_region::decode(
            {memory.data() + disposed->address, size}, result, &error)) {
      std::fprintf(stderr, "cocaine: invalid disposed 68k %s region 0x%08x: %s\n",
                   name, handle, error.c_str());
      return false;
    }
    std::fprintf(stderr, "cocaine: 68k %s: using unreclaimed disposed region 0x%08x "
                 "for legacy compatibility\n", name, handle);
    return true;
  }

  bool read_region(u32 handle, classic_region::Region& result) const {
    if ((handle & 1) || handle < 0x1000 || !valid(handle, 4)) {
      const u32 pc = m68k_get_reg(nullptr, M68K_REG_PC);
      std::fprintf(stderr, "cocaine: invalid 68k region handle 0x%08x at 0x%08x (0x%04x)\n",
                   handle, pc, valid(pc, 2) ? r16(pc) : 0);
      return false;
    }
    const u32 address = r32(handle);
    if ((address & 1) || address < 0x1000 || !valid(address, 10)) {
      const bool disposed = std::find(free_handles.begin(), free_handles.end(), handle) !=
                            free_handles.end();
      std::fprintf(stderr, "cocaine: invalid 68k region data 0x%08x for %shandle 0x%08x\n",
                   address, disposed ? "disposed " : "", handle);
      return false;
    }
    const u32 size = r16(address);
    if (size < 10 || size > classic_region::max_wire_bytes || !valid(address, size) ||
        (!external_read && handle >= kHandleStart && handle < kHandleLimit && !(handle & 3) &&
         (handle_states[(handle - kHandleStart) / 4].address != address ||
          size > handle_states[(handle - kHandleStart) / 4].logical_size))) {
      std::fprintf(stderr, "cocaine: invalid 68k region allocation\n");
      return false;
    }
    std::string error;
    std::vector<u8> external_bytes;
    if (external_read) {
      external_bytes.resize(size);
      for (u32 i = 0; i < size; ++i) external_bytes[i] = r8(address + i);
    }
    const auto bytes = external_read ? std::span<const u8>(external_bytes)
                                     : std::span<const u8>(memory.data() + address, size);
    if (!classic_region::decode(bytes, result, &error)) {
      std::fprintf(stderr, "cocaine: invalid 68k region: %s\n", error.c_str());
      return false;
    }
    return true;
  }

  bool write_region(u32 handle, const classic_region::Region& value, u32 sp) {
    if ((handle & 1) || handle < 0x1000 || !valid(handle, 4)) {
      std::fprintf(stderr, "cocaine: invalid 68k destination region handle\n");
      return false;
    }
    std::vector<u8> bytes;
    std::string error;
    if (!classic_region::encode(value, bytes, &error)) {
      std::fprintf(stderr, "cocaine: cannot encode 68k region: %s\n", error.c_str());
      return false;
    }
    auto owned = std::find_if(regions.begin(), regions.end(),
                              [handle](const OwnedRegion& item) { return item.handle == handle; });
    u32 address = r32(handle);
    if (owned == regions.end()) {
      classic_region::Region existing;
      if (!read_region(handle, existing)) return false;
      if (bytes.size() > r16(address)) {
        std::fprintf(stderr, "cocaine: cannot resize an unowned 68k region\n");
        return false;
      }
    } else {
      HandleState& state = handle_states[(handle - kHandleStart) / 4];
      if (address != owned->address || state.address != address) {
        std::fprintf(stderr, "cocaine: invalid or relocated 68k region handle\n");
        return false;
      }
      if (bytes.size() > owned->allocation) {
        if (state.flags & 0x80) {
          std::fprintf(stderr, "cocaine: cannot grow a locked 68k region\n");
          return false;
        }
        u32 replacement;
        if (new_pointer((u32)bytes.size(), sp, false, false, replacement, handle)) return false;
        const u32 allocation = pointers.back().allocated_size;
        pointers.pop_back();
        free_block(free_resources, {owned->address, owned->allocation});
        owned->address = replacement;
        owned->allocation = allocation;
        state.address = replacement;
        w32(handle, replacement);
        for (ColorPort& port : color_ports)
          for (size_t i : {2u, 3u})
            if (port.handles[i] == handle) port.addresses[i] = replacement;
        address = replacement;
      }
      state.logical_size = (u32)bytes.size();
    }
    std::copy(bytes.begin(), bytes.end(), memory.begin() + address);
    return true;
  }

  bool init_color(u32 sp) {
    if (color_initialized) return true;
    if (!quickdraw) {
      std::fprintf(stderr, "cocaine: 68k Color QuickDraw requires the bridge\n");
      return false;
    }
    std::vector<u8> table, pixels;
    if (!quickdraw->initialize(table, pixels)) return false;
    if (table.size() != 8 + 256 * 8 || pixels.size() != screen_width * screen_height) {
      std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw world data\n");
      return false;
    }
    const std::array<u32, 4> sizes = {62, 50, (u32)table.size(), (u32)pixels.size()};
    std::array<u32, 4> handles{};
    const size_t count = color_pixels ? 3 : 4;
    if (!allocate_manager_handles("color device", sp, std::span(sizes).first(count),
                                  std::span(handles).first(count))) return false;
    color_device = handles[0]; color_pixmap = handles[1]; color_table = handles[2];
    current_device = color_device;
    if (!color_pixels) color_pixels = r32(handles[3]);
    const u32 device = r32(color_device), pixmap = r32(color_pixmap), table_addr = r32(color_table);
    std::copy(table.begin(), table.end(), memory.begin() + table_addr);
    w16(table_addr + 4, r16(table_addr + 4) | 0x8000);
    color_table_snapshot.assign(memory.begin() + table_addr, memory.begin() + table_addr + table.size());
    default_color_table = color_table_snapshot;
    std::copy(pixels.begin(), pixels.end(), memory.begin() + color_pixels);
    w16(device + 4, 1);  // fixed palette, with no display driver
    w16(device + 20, color_device_flags);
    w32(device + 22, color_pixmap);
    w16(device + 38, screen_height); w16(device + 40, screen_width);
    w32(pixmap, color_pixels);
    w16(pixmap + 4, 0x8000 | screen_width);
    w16(pixmap + 10, screen_height); w16(pixmap + 12, screen_width);
    w32(pixmap + 22, 72 << 16); w32(pixmap + 26, 72 << 16);
    w16(pixmap + 32, 8); w16(pixmap + 34, 1); w16(pixmap + 36, 8);
    w32(pixmap + 42, color_table);
    color_initialized = true;
    return true;
  }

  bool valid_color_device(bool check_table = true) const {
    const bool handles_valid = color_initialized &&
        r32(color_device) == handle_states[(color_device - kHandleStart) / 4].address &&
        r32(color_pixmap) == handle_states[(color_pixmap - kHandleStart) / 4].address &&
        r32(color_table) == handle_states[(color_table - kHandleStart) / 4].address;
    if (!handles_valid) {
      std::fprintf(stderr, "cocaine: invalid or relocated 68k QuickDraw device handles\n");
      return false;
    }
    const u32 device = r32(color_device), pixmap = r32(color_pixmap), table = r32(color_table);
    const bool device_valid = r16(device + 4) == 1 && r16(device + 20) == color_device_flags &&
        r32(device + 22) == color_pixmap && r32(device + 30) == 0 &&
        r32(device + 34) == 0 && r16(device + 38) == screen_height &&
        r16(device + 40) == screen_width;
    const bool pixmap_valid = r32(pixmap) == color_pixels &&
        r16(pixmap + 4) == (0x8000 | screen_width) &&
        r32(pixmap + 6) == 0 && r16(pixmap + 10) == screen_height &&
        r16(pixmap + 12) == screen_width && r16(pixmap + 30) == 0 &&
        r16(pixmap + 32) == 8 && r16(pixmap + 34) == 1 && r16(pixmap + 36) == 8 &&
        r32(pixmap + 42) == color_table;
    const bool table_valid = !check_table ||
        std::equal(color_table_snapshot.begin(), color_table_snapshot.end(),
                   memory.begin() + table);
    if (!device_valid || !pixmap_valid || !table_valid) {
      std::fprintf(stderr, "cocaine: modified 68k QuickDraw device or color table is not "
                   "supported (device=%d pixmap=%d table=%d active-device=0x%08x)\n",
                   device_valid, pixmap_valid, table_valid, current_device);
      return false;
    }
    return true;
  }

  bool clear_port_pixel_pattern(u32 handle) {
    const auto found = std::find_if(pixel_patterns.begin(), pixel_patterns.end(),
        [handle](const auto& pattern) { return pattern[0] == handle; });
    if (found != pixel_patterns.end()) {
      const auto parts = *found;
      pixel_patterns.erase(found);
      for (size_t i = 1; i < parts.size(); ++i) {
        if (parts[i] && dispose_managed_handle(parts[i])) {
          std::fprintf(stderr, "cocaine: cannot dispose 68k port pixel pattern component\n");
          return false;
        }
      }
    }
    const u32 record = r32(handle);
    std::fill_n(memory.begin() + record, 28, 0);
    w16(record + 14, 0xffff);
    return true;
  }

  bool reset_color_port(ColorPort& color_port) {
    std::array<uint16_t, 3> highlight{};
    if (!quickdraw->highlight_color(highlight)) return false;
    constexpr std::array<u32, 7> sizes = {50, 26, 10, 10, 28, 28, 28};
    for (size_t i = 0; i < sizes.size(); ++i) {
      if (r32(color_port.handles[i]) != color_port.addresses[i]) {
        std::fprintf(stderr, "cocaine: modified 68k color-port handle is not supported\n");
        return false;
      }
    }
    for (size_t i = 4; i < sizes.size(); ++i)
      if (!clear_port_pixel_pattern(color_port.handles[i])) return false;
    for (size_t i = 0; i < sizes.size(); ++i)
      std::fill_n(memory.begin() + color_port.addresses[i], sizes[i], 0);
    for (size_t i : {2u, 3u})
      handle_states[(color_port.handles[i] - kHandleStart) / 4].logical_size = sizes[i];
    std::copy_n(memory.begin() + r32(color_pixmap), 50, memory.begin() + color_port.addresses[0]);
    for (u32 i = 0; i < 3; ++i) w16(color_port.addresses[1] + 6 + 2 * i, highlight[i]);
    for (u32 i = 2; i <= 3; ++i) {
      const u32 region = color_port.addresses[i];
      w16(region, 10);
      w16(region + 2, i == 2 ? 0 : 0x8000);
      w16(region + 4, i == 2 ? 0 : 0x8000);
      w16(region + 6, i == 2 ? screen_height : 0x7fff);
      w16(region + 8, i == 2 ? screen_width : 0x7fff);
    }
    for (u32 i = 4; i < 7; ++i) {
      const u32 pattern = color_port.addresses[i];
      w16(pattern + 14, 0xffff);
      w32(pattern + 20, i == 4 ? 0 : 0xffffffff);
      w32(pattern + 24, i == 4 ? 0 : 0xffffffff);
    }
    const u32 port = color_port.address;
    std::fill_n(memory.begin() + port, 108, 0);
    w32(port + 2, color_port.handles[0]);
    w16(port + 6, 0xc000);
    w32(port + 8, color_port.handles[1]);
    w16(port + 14, 0x8000);
    w16(port + 20, screen_height); w16(port + 22, screen_width);
    w32(port + 24, color_port.handles[2]); w32(port + 28, color_port.handles[3]);
    w32(port + 32, color_port.handles[4]);
    w16(port + 42, 0xffff); w16(port + 44, 0xffff); w16(port + 46, 0xffff);
    w16(port + 52, 1); w16(port + 54, 1); w16(port + 56, 8);
    w32(port + 58, color_port.handles[5]); w32(port + 62, color_port.handles[6]);
    w16(port + 72, 1);
    w32(port + 80, 33); w32(port + 84, 30);
    w32(graf_global, port);
    color_port.origin_h = color_port.origin_v = 0;
    return true;
  }

  bool initialize_mono_port(const MonoPort& port) {
    std::array<u32, 2> addresses{};
    for (size_t i = 0; i < port.handles.size(); ++i) {
      const auto region = std::find_if(regions.begin(), regions.end(),
          [&](const OwnedRegion& item) { return item.handle == port.handles[i]; });
      if (region == regions.end() || region->disposable ||
          r32(port.handles[i]) != region->address || !valid(region->address, 10)) {
        std::fprintf(stderr, "cocaine: invalid 68k port region\n");
        return false;
      }
      addresses[i] = region->address;
    }
    std::fill_n(memory.begin() + port.address, 108, 0);
    std::copy_n(memory.begin() + graf_global - 122, 14, memory.begin() + port.address + 2);
    std::copy_n(memory.begin() + graf_global - 116, 8, memory.begin() + port.address + 16);
    for (size_t i = 0; i < addresses.size(); ++i) {
      const u32 region = addresses[i];
      w16(region, 10);
      if (i == 0) std::copy_n(memory.begin() + port.address + 16, 8, memory.begin() + region + 2);
      else {
        w16(region + 2, 0x8000); w16(region + 4, 0x8000);
        w16(region + 6, 0x7fff); w16(region + 8, 0x7fff);
      }
      handle_states[(port.handles[i] - kHandleStart) / 4].logical_size = 10;
    }
    w32(port.address + 24, port.handles[0]); w32(port.address + 28, port.handles[1]);
    w32(port.address + 40, 0xffffffff); w32(port.address + 44, 0xffffffff);
    w16(port.address + 52, 1); w16(port.address + 54, 1); w16(port.address + 56, 8);
    w32(port.address + 58, 0xffffffff); w32(port.address + 62, 0xffffffff);
    w16(port.address + 72, 1);
    w32(port.address + 80, 33); w32(port.address + 84, 30);
    w32(graf_global, port.address);
    return true;
  }

  bool open_mono_port(u32 port, u32 sp) {
    if (!graf_initialized || (port & 1) || port < 0x10000 || !valid(port, 108) ||
        (u64)port + 108 > kScreenBase ||
        ((u64)port < (u64)graf_global + 4 && (u64)port + 108 > graf_global - 202) ||
        ((u64)port < (u64)sp + 4 && (u64)port + 108 > sp)) {
      std::fprintf(stderr, "cocaine: invalid 68k OpenPort destination\n");
      return false;
    }
    for (const ColorPort& existing : color_ports)
      if ((u64)port < (u64)existing.address + 108 && (u64)port + 108 > existing.address) {
        std::fprintf(stderr, "cocaine: overlapping 68k graphics ports\n");
        return false;
      }
    for (const MonoPort& existing : mono_ports)
      if ((u64)port < (u64)existing.address + 108 && (u64)port + 108 > existing.address) {
        std::fprintf(stderr, "cocaine: overlapping 68k graphics ports\n");
        return false;
      }
    if ((u64)port < kResourceLimit && (u64)port + 108 > kCodeStart) {
      const auto owner = std::find_if(pointers.begin(), pointers.end(), [port](const PointerBlock& p) {
        return port >= p.address && (u64)port + 108 <= (u64)p.address + p.logical_size;
      });
      if (owner == pointers.end()) {
        std::fprintf(stderr, "cocaine: 68k port is not in an allocated pointer block\n");
        return false;
      }
    }
    MonoPort made{port, {}};
    constexpr std::array<u32, 2> sizes = {10, 10};
    if (!allocate_manager_handles("port regions", sp, sizes, made.handles)) return false;
    for (u32 handle : made.handles) regions.push_back({handle, r32(handle), 12, false});
    if (!initialize_mono_port(made)) {
      for (u32 handle : made.handles) {
        const auto region = std::find_if(regions.begin(), regions.end(),
            [handle](const OwnedRegion& item) { return item.handle == handle; });
        free_block(free_resources, {region->address, region->allocation});
        forget_handle(handle);
        regions.erase(region);
      }
      return false;
    }
    mono_ports.push_back(made);
    return true;
  }

  bool mono_port_handles_intact(u32 port) const {
    const auto found = std::find_if(mono_ports.begin(), mono_ports.end(),
        [port](const MonoPort& item) { return item.address == port; });
    if (!port || (port != window_port && found == mono_ports.end()) ||
        !valid(port, 108) ||
        (found != mono_ports.end() &&
         (r32(port + 24) != found->handles[0] || r32(port + 28) != found->handles[1])))
      return false;
    classic_region::Region region;
    return read_region(r32(port + 24), region) && read_region(r32(port + 28), region);
  }

  bool close_mono_port(u32 port) {
    const auto found = std::find_if(mono_ports.begin(), mono_ports.end(),
        [port](const MonoPort& item) { return item.address == port; });
    if (found == mono_ports.end() || r32(port + 24) != found->handles[0] ||
        r32(port + 28) != found->handles[1]) {
      std::fprintf(stderr, "cocaine: invalid or modified 68k ClosePort "
                           "port=0x%08x tracked=%d vis=0x%08x clip=0x%08x "
                           "expected=0x%08x/0x%08x\n",
                   port, found != mono_ports.end(),
                   valid(port, 108) ? r32(port + 24) : 0,
                   valid(port, 108) ? r32(port + 28) : 0,
                   found != mono_ports.end() ? found->handles[0] : 0,
                   found != mono_ports.end() ? found->handles[1] : 0);
      return false;
    }
    for (u32 handle : found->handles) {
      const auto region = std::find_if(regions.begin(), regions.end(),
          [handle](const OwnedRegion& item) { return item.handle == handle; });
      if (region == regions.end() || region->disposable || r32(handle) != region->address) {
        std::fprintf(stderr, "cocaine: invalid 68k port region ownership\n");
        return false;
      }
    }
    for (u32 handle : found->handles) {
      const auto region = std::find_if(regions.begin(), regions.end(),
          [handle](const OwnedRegion& item) { return item.handle == handle; });
      free_block(free_resources, {region->address, region->allocation});
      forget_handle(handle);
      regions.erase(region);
    }
    mono_ports.erase(found);
    return true;
  }

  bool open_color_port(u32 port, u32 sp) {
    if (!graf_initialized || (port & 1) || port < 0x10000 || !valid(port, 108) ||
        (u64)port + 108 > kScreenBase ||
        ((u64)port < (u64)graf_global + 4 && (u64)port + 108 > graf_global - 202) ||
        ((u64)port < (u64)sp + 4 && (u64)port + 108 > sp)) {
      std::fprintf(stderr, "cocaine: invalid 68k OpenCPort destination\n");
      return false;
    }
    for (const ColorPort& existing : color_ports) {
      if ((u64)port < (u64)existing.address + 108 &&
          (u64)port + 108 > existing.address) {
        std::fprintf(stderr, "cocaine: overlapping or already open 68k color port\n");
        return false;
      }
    }
    for (const MonoPort& existing : mono_ports) {
      if ((u64)port < (u64)existing.address + 108 && (u64)port + 108 > existing.address) {
        std::fprintf(stderr, "cocaine: overlapping or already open 68k graphics port\n");
        return false;
      }
    }
    if ((u64)port < kResourceLimit && (u64)port + 108 > kCodeStart) {
      const auto owner = std::find_if(pointers.begin(), pointers.end(), [port](const PointerBlock& p) {
        return port >= p.address && (u64)port + 108 <= (u64)p.address + p.logical_size;
      });
      if (owner == pointers.end()) {
        std::fprintf(stderr, "cocaine: 68k color port is not in an allocated pointer block\n");
        return false;
      }
    }
    if (!init_color(sp) || !valid_color_device()) return false;
    constexpr std::array<u32, 7> sizes = {50, 26, 10, 10, 28, 28, 28};
    ColorPort made;
    made.address = port;
    if (!allocate_manager_handles("color port", sp, sizes, made.handles)) return false;
    for (size_t i = 0; i < sizes.size(); ++i) made.addresses[i] = r32(made.handles[i]);
    if (!reset_color_port(made)) {
      for (size_t i = 0; i < sizes.size(); ++i) {
        free_block(free_resources, {made.addresses[i], (sizes[i] + 3) & ~3u});
        forget_handle(made.handles[i]);
      }
      return false;
    }
    for (size_t i : {2u, 3u})
      regions.push_back({made.handles[i], made.addresses[i], 12, false});
    color_ports.push_back(made);
    return true;
  }

  bool color_port_handles_intact(const ColorPort& color_port) const {
    constexpr std::array<u32, 7> offsets = {2, 8, 24, 28, 32, 58, 62};
    for (size_t i = 0; i < offsets.size(); ++i) {
      if (r32(color_port.address + offsets[i]) != color_port.handles[i] ||
          r32(color_port.handles[i]) != color_port.addresses[i]) {
        std::fprintf(stderr, "cocaine: modified 68k color-port handle is not supported\n");
        return false;
      }
    }
    return true;
  }

  bool reinitialize_color_port(u32 port) {
    if (!graf_initialized || (port & 1) || port < 0x1000 || !valid(port, 108)) {
      std::fprintf(stderr, "cocaine: invalid 68k InitCPort destination\n");
      return false;
    }
    if ((r16(port + 6) & 0xc000) != 0xc000) return true;
    const auto found = std::find_if(color_ports.begin(), color_ports.end(),
                                    [port](const ColorPort& item) { return item.address == port; });
    if (found == color_ports.end() || !color_port_handles_intact(*found)) {
      std::fprintf(stderr, "cocaine: unsupported 68k InitCPort destination\n");
      return false;
    }
    return valid_color_device() && reset_color_port(*found);
  }

  bool close_color_port(u32 port) {
    if (window_color_port && port == window_color_port) {
      std::fprintf(stderr, "cocaine: cannot close the 68k Window Manager color port\n");
      return false;
    }
    if (port == default_port) {
      std::fprintf(stderr, "cocaine: cannot close the 68k default graphics port\n");
      return false;
    }
    const auto found = std::find_if(color_ports.begin(), color_ports.end(),
                                    [port](const ColorPort& item) { return item.address == port; });
    if (found == color_ports.end()) {
      std::fprintf(stderr, "cocaine: invalid or already closed 68k color port\n");
      return false;
    }
    constexpr std::array<u32, 7> sizes = {50, 26, 10, 10, 28, 28, 28};
    if (!color_port_handles_intact(*found)) return false;
    std::array<u32, 2> region_allocations{};
    for (size_t i : {2u, 3u}) {
      const auto region = std::find_if(regions.begin(), regions.end(),
          [found, i](const OwnedRegion& item) { return item.handle == found->handles[i]; });
      if (region == regions.end() || region->address != found->addresses[i] || region->disposable) {
        std::fprintf(stderr, "cocaine: invalid 68k color-port region ownership\n");
        return false;
      }
      region_allocations[i - 2] = region->allocation;
    }
    for (size_t i = 4; i < sizes.size(); ++i)
      if (!clear_port_pixel_pattern(found->handles[i])) return false;
    for (size_t i = 0; i < sizes.size(); ++i) {
      u32 allocation = (sizes[i] + 3) & ~3u;
      if (i == 2 || i == 3) {
        const auto region = std::find_if(regions.begin(), regions.end(),
            [found, i](const OwnedRegion& item) { return item.handle == found->handles[i]; });
        allocation = region_allocations[i - 2];
        regions.erase(region);
      }
      free_block(free_resources, {found->addresses[i], allocation});
      forget_handle(found->handles[i]);
    }
    color_ports.erase(found);
    return true;
  }

  bool is_application_surface(const ColorPort& port) const {
    const u32 map = port.addresses[0];
    return !port.offscreen &&
        (r32(map) != color_pixels || r16(map + 4) != (0x8000 | screen_width) ||
         r32(map + 42) != color_table ||
         (int16_t)r16(map + 10) - (int16_t)r16(map + 6) != screen_height ||
         (int16_t)r16(map + 12) - (int16_t)r16(map + 8) != screen_width);
  }

  bool custom_color_surface(const ColorPort& port, CustomColorSurface& surface) const {
    const u32 map = port.addresses[0];
    if (r32(port.handles[0]) != map || !valid(map, 50)) {
      std::fprintf(stderr, "cocaine: invalid 68k application pixel map handle\n");
      return false;
    }
    const int width = (int16_t)r16(map + 12) - (int16_t)r16(map + 8);
    const int height = (int16_t)r16(map + 10) - (int16_t)r16(map + 6);
    const u16 encoded_row = r16(map + 4), row_bytes = encoded_row & 0x3fff;
    const u32 pixels = r32(map);
    if (!(encoded_row & 0x8000) || width <= 0 || height <= 0 || width > row_bytes ||
        r16(map + 30) != 0 || r16(map + 32) != 8 || r16(map + 34) != 1 ||
        r16(map + 36) != 8 || pixels < 0x1000 ||
        !valid(pixels, (u32)row_bytes * (u32)height)) {
      std::fprintf(stderr, "cocaine: unsupported 68k application color-port pixel map\n");
      return false;
    }
    u32 table, count;
    if (!palette_color_table(r32(map + 42), table, count) || !count || count > 256) {
      std::fprintf(stderr, "cocaine: invalid 68k application pixel-map color table\n");
      return false;
    }
    surface = {pixels, table, 8 + count * 8, (u16)width, (u16)height, row_bytes};
    return true;
  }

  bool application_mono_port(u32 port) const {
    return std::any_of(mono_ports.begin(), mono_ports.end(),
        [port](const MonoPort& item) { return item.address == port; });
  }

  bool mono_bitmap(u32 port, u32& base, u16& row, u16& width, u16& height,
                   bool allow_overlapping_rows = false) const {
    if (!mono_port_handles_intact(port)) return false;
    base = r32(port + 2);
    row = r16(port + 6);
    const int w = (int16_t)r16(port + 14) - (int16_t)r16(port + 10);
    const int h = (int16_t)r16(port + 12) - (int16_t)r16(port + 8);
    const u64 used = w > 0 ? (u64(w) + 7) / 8 : 0;
    const u64 bytes = h > 0 ? std::max<u64>((u64)row * h, (u64)row * (h - 1) + used) : 0;
    const auto contains = [base, bytes](u32 address, u32 size) {
      return base >= address && (u64)base + bytes <= (u64)address + size;
    };
    const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
    const bool owned = contains(a5_start, a5_end - a5_start) ||
        (sp >= kResourceLimit && sp < kStackTop && contains(sp, kStackTop - sp)) ||
        contains(screen_base, screen_row_bytes * screen_height) ||
        std::any_of(pointers.begin(), pointers.end(),
            [&](const PointerBlock& item) { return contains(item.address, item.logical_size); }) ||
        std::any_of(managed_handles.begin(), managed_handles.end(),
            [&](const ManagedHandle& item) {
              const auto& state = handle_states[(item.handle - kHandleStart) / 4];
              return state.address && r32(item.handle) == state.address &&
                     contains(state.address, state.logical_size);
            });
    if ((row & 0xc001) || !row || w <= 0 || h <= 0 || w > 32767 || h > 32767 ||
        (!allow_overlapping_rows && used > row) ||
        base < 0x1000 || !valid(base, bytes) || !owned) {
      std::fprintf(stderr, "cocaine: invalid or unowned 68k monochrome bitmap "
                   "(port=0x%08x base=0x%08x rowBytes=0x%04x size=%dx%d)\n",
                   port, base, row, w, h);
      return false;
    }
    width = (u16)w; height = (u16)h;
    return true;
  }

  bool valid_mono_bitmap_port(u32 port, classic_region::Region& clip,
                              bool allow_overlapping_rows = false) const {
    u32 base;
    u16 row, width, height;
    if (!mono_bitmap(port, base, row, width, height, allow_overlapping_rows)) return false;
    const std::array<classic_region::Band, 1> bands = {
        classic_region::Band{(int16_t)r16(port + 8), (int16_t)r16(port + 12),
                             {{(int16_t)r16(port + 10), (int16_t)r16(port + 14)}}}};
    std::string error;
    if (!classic_region::make_region(bands, clip, &error)) return false;
    classic_region::Region rect;
    if ((int16_t)r16(port + 16) < (int16_t)r16(port + 20) &&
        (int16_t)r16(port + 18) < (int16_t)r16(port + 22)) {
      const std::array<classic_region::Band, 1> bounds = {
          classic_region::Band{(int16_t)r16(port + 16), (int16_t)r16(port + 20),
                               {{(int16_t)r16(port + 18), (int16_t)r16(port + 22)}}}};
      if (!classic_region::make_region(bounds, rect, &error)) return false;
    }
    if (!classic_region::intersect(clip, rect, clip, &error)) return false;
    for (u32 offset : {24u, 28u}) {
      if (!read_region(r32(port + offset), rect) ||
          !classic_region::intersect(clip, rect, clip, &error)) return false;
    }
    const u16 surface_row = (width + 7u) / 8 > row ? (u16)((width + 15u) / 16 * 2) : row;
    return quickdraw->select_monochrome_surface(width, height, surface_row) &&
           quickdraw->set_origin((int16_t)r16(port + 10), (int16_t)r16(port + 8));
  }

  bool valid_color_port(classic_region::Region& clipping) const {
    const u32 port = r32(graf_global);
    if (application_mono_port(port)) return valid_mono_bitmap_port(port, clipping);
    const bool screen_port = port == window_port && port;
    u32 port_pixmap = color_pixmap;
    const ColorPort* selected = nullptr;
    CustomColorSurface custom;
    bool application_surface = false;
    for (const ColorPort& existing : color_ports) {
      if (existing.address == port) {
        selected = &existing;
        port_pixmap = existing.handles[0];
        application_surface = is_application_surface(existing);
        if (application_surface && !custom_color_surface(existing, custom)) return false;
        if (r32(port_pixmap) != existing.addresses[0] ||
            (int16_t)r16(existing.addresses[0] + 6) != existing.origin_v ||
            (int16_t)r16(existing.addresses[0] + 8) != existing.origin_h ||
            (!existing.offscreen && !application_surface &&
            (!std::equal(memory.begin() + existing.addresses[0],
                        memory.begin() + existing.addresses[0] + 6,
                        memory.begin() + r32(color_pixmap)) ||
            !std::equal(memory.begin() + existing.addresses[0] + 14,
                        memory.begin() + existing.addresses[0] + 50,
                        memory.begin() + r32(color_pixmap) + 14)))) {
          const u32 map = existing.addresses[0];
          std::fprintf(stderr, "cocaine: modified 68k color-port pixel map is not supported "
                               "base=%08x row=%04x bounds={%d,%d,%d,%d} "
                               "pixel-type=%u depth=%u components=%u component-size=%u table=%08x\n",
                       r32(map), r16(map + 4), (int16_t)r16(map + 6), (int16_t)r16(map + 8),
                       (int16_t)r16(map + 10), (int16_t)r16(map + 12), r16(map + 30),
                       r16(map + 32), r16(map + 34), r16(map + 36), r32(map + 42));
          return false;
        }
        if (existing.offscreen &&
            (r32(existing.pixels_handle) != existing.pixels ||
             r32(existing.table_handle) != existing.table ||
             r32(existing.device_handle) != existing.device ||
             r32(existing.addresses[0]) != existing.pixels ||
             r16(existing.addresses[0] + 4) != (0x8000 | existing.row_bytes) ||
             r16(existing.addresses[0] + 32) != 8 ||
             r32(existing.addresses[0] + 42) != existing.table_handle ||
             8 + ((u32)r16(existing.table + 6) + 1) * 8 != existing.table_size)) {
          std::fprintf(stderr, "cocaine: modified 68k offscreen pixel map is not supported\n");
          return false;
        }
        break;
      }
    }
    const u16 width = application_surface ? custom.width :
        selected && selected->offscreen ? selected->width : screen_width;
    const u16 height = application_surface ? custom.height :
        selected && selected->offscreen ? selected->height : screen_height;
    const u16 row_bytes = application_surface ? custom.row_bytes :
        selected && selected->offscreen ? selected->row_bytes : screen_width;
    const u32 map = r32(port_pixmap);
    const bool valid_port_range = !(port & 1) && port >= 0x1000 && valid(port, 108);
    const bool valid_map_range = valid(map, 50);
    const bool valid_port = screen_port
        ? valid_port_range && r32(port + 2) == screen_base &&
          r16(port + 6) == screen_row_bytes &&
          (int16_t)r16(port + 12) - (int16_t)r16(port + 8) == screen_height &&
          (int16_t)r16(port + 14) - (int16_t)r16(port + 10) == screen_width
        : valid_port_range && r32(port + 2) == port_pixmap &&
          (r16(port + 6) & 0xc000) == 0xc000;
    const int16_t port_top = valid_port_range ? (int16_t)r16(port + 8) : 0;
    const int16_t port_left = valid_port_range ? (int16_t)r16(port + 10) : 0;
    const int16_t port_bottom = valid_port_range ? (int16_t)r16(port + 12) : 0;
    const int16_t port_right = valid_port_range ? (int16_t)r16(port + 14) : 0;
    const int16_t map_top = valid_map_range ? (int16_t)r16(map + 6) : 0;
    const int16_t map_left = valid_map_range ? (int16_t)r16(map + 8) : 0;
    const int16_t map_bottom = valid_map_range ? (int16_t)r16(map + 10) : 0;
    const int16_t map_right = valid_map_range ? (int16_t)r16(map + 12) : 0;
    const int map_width = (int)map_right - map_left;
    const int map_height = (int)map_bottom - map_top;
    const bool valid_bounds = valid_map_range &&
        map_height == height && map_width == width;
    if (!valid_port_range || !valid_port || !valid_map_range || !valid_bounds) {
      std::fprintf(stderr,
                   "cocaine: invalid 68k color port bounds "
                   "port=0x%08x screen=%d selected=0x%08x offscreen=%d "
                   "pixmap=0x%08x map=0x%08x port-range=%d port-valid=%d "
                   "map-range=%d bounds-valid=%d expected=%dx%d "
                   "port-base=0x%08x row=0x%04x port-rect={%d,%d,%d,%d} "
                   "map-rect={%d,%d,%d,%d} map-size=%dx%d\n",
                   port, screen_port, selected ? selected->address : 0,
                   selected ? selected->offscreen : 0, port_pixmap, map,
                   valid_port_range, valid_port, valid_map_range, valid_bounds,
                   width, height,
                   valid_port_range ? r32(port + 2) : 0,
                   valid_port_range ? r16(port + 6) : 0,
                   port_top, port_left, port_bottom, port_right,
                   map_top, map_left, map_bottom, map_right, map_width, map_height);
      return false;
    }
    const int16_t top = (int16_t)r16(screen_port ? port + 8 : map + 6);
    const int16_t left = (int16_t)r16(screen_port ? port + 10 : map + 8);
    const int16_t bottom = (int16_t)r16(screen_port ? port + 12 : map + 10);
    const int16_t right = (int16_t)r16(screen_port ? port + 14 : map + 12);
    const std::array<classic_region::Band, 1> screen = {
      classic_region::Band{top, bottom, {{left, right}}}};
    std::string error;
    if (!classic_region::make_region(screen, clipping, &error)) {
      std::fprintf(stderr, "cocaine: cannot initialize 68k screen clipping: %s\n", error.c_str());
      return false;
    }
    const int16_t rect_top = (int16_t)r16(port + 16), rect_left = (int16_t)r16(port + 18);
    const int16_t rect_bottom = (int16_t)r16(port + 20), rect_right = (int16_t)r16(port + 22);
    classic_region::Region port_rect;
    if (rect_top < rect_bottom && rect_left < rect_right) {
      const std::array<classic_region::Band, 1> bands = {
          classic_region::Band{rect_top, rect_bottom, {{rect_left, rect_right}}}};
      if (!classic_region::make_region(bands, port_rect, &error)) return false;
    }
    if (!classic_region::intersect(clipping, port_rect, clipping, &error)) {
      std::fprintf(stderr, "cocaine: cannot intersect 68k port rectangle: %s\n", error.c_str());
      return false;
    }
    for (u32 offset : {24u, 28u}) {
      const u32 handle = r32(port + offset);
      classic_region::Region region;
      if (!read_region(handle, region)) return false;
      if (!classic_region::intersect(clipping, region, clipping, &error)) {
        std::fprintf(stderr, "cocaine: cannot intersect 68k color-port regions: %s\n", error.c_str());
        return false;
      }
    }
    const auto table = application_surface
        ? std::span<const u8>(memory.data() + custom.table, custom.table_size)
        : selected && selected->offscreen
        ? std::span<const u8>(memory.data() + selected->table, selected->table_size)
        : std::span<const u8>(color_table_snapshot);
    if (!quickdraw->select_surface(width, height, row_bytes, table,
                                    !application_surface && (!selected || !selected->offscreen)) ||
        !quickdraw->set_origin(
        left, top)) return false;
    return true;
  }

  std::span<u8> color_port_pixels(u32 port) {
    if (application_mono_port(port)) {
      u32 base;
      u16 row, width, height;
      if (!mono_bitmap(port, base, row, width, height)) return {};
      return {memory.data() + base, size_t(row) * height};
    }
    const auto found = std::find_if(color_ports.begin(), color_ports.end(),
                                    [port](const ColorPort& item) { return item.address == port; });
    if (found != color_ports.end() && found->offscreen)
      return {memory.data() + found->pixels, (size_t)found->row_bytes * found->height};
    if (found != color_ports.end() && is_application_surface(*found)) {
      CustomColorSurface surface;
      if (!custom_color_surface(*found, surface)) return {};
      return {memory.data() + surface.pixels, (size_t)surface.row_bytes * surface.height};
    }
    return {memory.data() + color_pixels, (size_t)screen_width * screen_height};
  }

  std::span<const u8> color_port_table(u32 port) const {
    if (application_mono_port(port)) {
      static constexpr std::array<u8, 24> table = {
          0, 0, 0, 0, 0, 0, 0, 1,
          0, 0, 255, 255, 255, 255, 255, 255,
          0, 1, 0, 0, 0, 0, 0, 0};
      return table;
    }
    const auto found = std::find_if(color_ports.begin(), color_ports.end(),
                                    [port](const ColorPort& item) { return item.address == port; });
    if (found != color_ports.end() && found->offscreen)
      return {memory.data() + found->table, found->table_size};
    if (found != color_ports.end() && is_application_surface(*found)) {
      CustomColorSurface surface;
      if (!custom_color_surface(*found, surface)) return {};
      return {memory.data() + surface.table, surface.table_size};
    }
    return color_table_snapshot;
  }

  bool port_size(u32 sp) {
    if (!graf_initialized || (sp & 1) || !valid(sp, 4)) {
      std::fprintf(stderr, "cocaine: invalid 68k PortSize stack or QuickDraw state\n");
      return false;
    }
    const u32 port = r32(graf_global);
    if ((port & 1) || port < 0x1000 || !valid(port, 108)) {
      std::fprintf(stderr, "cocaine: invalid 68k PortSize current port\n");
      return false;
    }
    w16(port + 20, (u16)(r16(port + 16) + r16(sp)));
    w16(port + 22, (u16)(r16(port + 18) + r16(sp + 2)));
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  bool move_port_to(u32 sp, bool trace) {
    if (!graf_initialized || (sp & 1) || !valid(sp, 4)) {
      std::fprintf(stderr, "cocaine: invalid 68k MovePortTo stack or QuickDraw state\n");
      return false;
    }
    const u32 port = r32(graf_global);
    if ((port & 1) || port < 0x1000 || !valid(port, 108)) {
      std::fprintf(stderr, "cocaine: invalid 68k MovePortTo current port\n");
      return false;
    }
    u32 bounds = port + 8;
    if ((r16(port + 6) & 0xc000) == 0xc000) {
      const u32 handle = r32(port + 2);
      if ((handle & 1) || !valid(handle, 4) || (r32(handle) & 1) ||
          !valid(r32(handle), 50)) {
        std::fprintf(stderr, "cocaine: invalid 68k MovePortTo pixel map\n");
        return false;
      }
      bounds = r32(handle) + 6;
    }
    const int top = (int16_t)r16(port + 16) - (int16_t)r16(sp);
    const int left = (int16_t)r16(port + 18) - (int16_t)r16(sp + 2);
    const int bottom = top + (int16_t)r16(bounds + 4) - (int16_t)r16(bounds);
    const int right = left + (int16_t)r16(bounds + 6) - (int16_t)r16(bounds + 2);
    for (int value : {top, left, bottom, right}) {
      if (value < INT16_MIN || value > INT16_MAX) {
        std::fprintf(stderr, "cocaine: unrepresentable 68k MovePortTo bounds\n");
        return false;
      }
    }
    w16(bounds, (u16)top); w16(bounds + 2, (u16)left);
    w16(bounds + 4, (u16)bottom); w16(bounds + 6, (u16)right);
    if (trace)
      std::fprintf(stderr, "68k MovePortTo port=%08x bounds=%08x {%d,%d,%d,%d}\n",
                   port, bounds, top, left, bottom, right);
    for (auto& entry : color_ports) {
      if (entry.address != port) continue;
      entry.origin_h = (int16_t)left; entry.origin_v = (int16_t)top;
      break;
    }
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  bool set_color_origin(u32 sp, int16_t h, int16_t v) {
    if (!graf_initialized || !quickdraw) {
      std::fprintf(stderr, "cocaine: 68k SetOrigin requires an initialized color port\n");
      return false;
    }
    const u32 port = r32(graf_global);
    if (application_mono_port(port)) {
      u32 base;
      u16 row, width, height;
      if (!mono_bitmap(port, base, row, width, height)) return false;
      const int dh = int(h) - (int16_t)r16(port + 18);
      const int dv = int(v) - (int16_t)r16(port + 16);
      for (u32 offset : {8u, 16u})
        for (u32 i = 0; i < 4; ++i) {
          const int value = (int16_t)r16(port + offset + i * 2) + (i % 2 ? dh : dv);
          if (value < INT16_MIN || value > INT16_MAX) {
            std::fprintf(stderr, "cocaine: unsupported 68k monochrome port origin\n");
            return false;
          }
        }
      classic_region::Region visible, shifted;
      std::string error;
      if (dh < INT16_MIN || dh > INT16_MAX || dv < INT16_MIN || dv > INT16_MAX ||
          !read_region(r32(port + 24), visible) ||
          !classic_region::offset(visible, (int16_t)dh, (int16_t)dv, shifted, &error) ||
          !write_region(r32(port + 24), shifted, sp)) return false;
      for (u32 offset : {8u, 16u})
        for (u32 i = 0; i < 4; ++i)
          w16(port + offset + i * 2,
              (u16)((int16_t)r16(port + offset + i * 2) + (i % 2 ? dh : dv)));
      return true;
    }
    if (port == window_port && port &&
        r32(port + 2) == screen_base && r16(port + 6) == screen_row_bytes &&
        (int16_t)r16(port + 12) - (int16_t)r16(port + 8) == screen_height &&
        (int16_t)r16(port + 14) - (int16_t)r16(port + 10) == screen_width) {
      const int16_t old_v = (int16_t)r16(port + 16);
      const int16_t old_h = (int16_t)r16(port + 18);
      const int dh = (int)h - old_h, dv = (int)v - old_v;
      bool representable = true;
      for (u32 offset : {8u, 16u}) {
        for (u32 i = 0; i < 4; ++i) {
          const int value = (int16_t)r16(port + offset + i * 2) + (i % 2 ? dh : dv);
          if (value < INT16_MIN || value > INT16_MAX) representable = false;
        }
      }
      if (!representable) {
        std::fprintf(stderr, "cocaine: unsupported 68k screen-port origin\n");
        return false;
      }
      classic_region::Region visible, shifted;
      std::string error;
      if (dh < INT16_MIN || dh > INT16_MAX || dv < INT16_MIN || dv > INT16_MAX ||
          !mono_port_handles_intact(port) || !read_region(r32(port + 24), visible) ||
          !classic_region::offset(visible, (int16_t)dh, (int16_t)dv, shifted, &error) ||
          !write_region(r32(port + 24), shifted, sp)) {
        std::fprintf(stderr, "cocaine: cannot offset 68k screen-port visibility: %s\n", error.c_str());
        return false;
      }
      if (!quickdraw->set_origin((int16_t)((int16_t)r16(port + 10) + dh),
                                 (int16_t)((int16_t)r16(port + 8) + dv))) return false;
      for (u32 offset : {8u, 16u})
        for (u32 i = 0; i < 4; ++i)
          w16(port + offset + i * 2,
              (u16)((int16_t)r16(port + offset + i * 2) + (i % 2 ? dh : dv)));
      return true;
    }
    const auto found = std::find_if(color_ports.begin(), color_ports.end(),
                                    [port](const ColorPort& item) { return item.address == port; });
    classic_region::Region clipping, visible, shifted;
    if (found == color_ports.end() || !color_port_handles_intact(*found) ||
        !valid_color_device() || !valid_color_port(clipping)) {
      std::fprintf(stderr, "cocaine: 68k SetOrigin requires a managed full-screen color port\n");
      return false;
    }
    const int dh = (int)h - (int16_t)r16(port + 18);
    const int dv = (int)v - (int16_t)r16(port + 16);
    const u32 map = found->addresses[0];
    bool representable = dh >= -32768 && dh <= 32767 && dv >= -32768 && dv <= 32767;
    for (u32 offset : {6u, 16u}) {
      const u32 base = offset == 6 ? map : port;
      for (u32 i = 0; i < 4; ++i) {
        const int value = (int16_t)r16(base + offset + i * 2) + (i % 2 ? dh : dv);
        if (value < -32768 || value > 32767) representable = false;
      }
    }
    if (!representable) {
      std::fprintf(stderr, "cocaine: unsupported 68k color-port origin\n");
      return false;
    }
    std::string error;
    if (!read_region(found->handles[2], visible) ||
        !classic_region::offset(visible, (int16_t)dh, (int16_t)dv, shifted, &error)) {
      std::fprintf(stderr, "cocaine: cannot offset 68k visible region: %s\n", error.c_str());
      return false;
    }
    if (!write_region(found->handles[2], shifted, sp)) return false;
    for (u32 offset : {6u, 16u}) {
      const u32 base = offset == 6 ? map : port;
      for (u32 i = 0; i < 4; ++i)
        w16(base + offset + i * 2,
            (u16)((int16_t)r16(base + offset + i * 2) + (i % 2 ? dh : dv)));
    }
    found->origin_v = (int16_t)r16(map + 6);
    found->origin_h = (int16_t)r16(map + 8);
    return true;
  }

  bool screen_port_origin(int16_t& h, int16_t& v) const {
    if (!graf_initialized) {
      std::fprintf(stderr, "cocaine: 68k coordinate conversion requires InitGraf\n");
      return false;
    }
    const u32 port = r32(graf_global);
    if (application_mono_port(port)) {
      u32 base;
      u16 row, width, height;
      if (!mono_bitmap(port, base, row, width, height)) return false;
      h = (int16_t)r16(port + 10);
      v = (int16_t)r16(port + 8);
      return true;
    }
    if (port == window_port && port &&
        r32(port + 2) == screen_base && r16(port + 6) == screen_row_bytes &&
        (int16_t)r16(port + 12) - (int16_t)r16(port + 8) == screen_height &&
        (int16_t)r16(port + 14) - (int16_t)r16(port + 10) == screen_width) {
      h = (int16_t)r16(port + 10);
      v = (int16_t)r16(port + 8);
      return true;
    }
    const auto color_port = std::find_if(color_ports.begin(), color_ports.end(),
        [port](const ColorPort& item) { return item.address == port; });
    classic_region::Region clip;
    if (color_port == color_ports.end() || !valid_color_device() || !valid_color_port(clip)) {
      std::fprintf(stderr, "cocaine: 68k coordinate conversion requires a full-screen graphics port\n");
      return false;
    }
    const u32 map = r32(r32(port + 2));
    v = (int16_t)r16(map + 6);
    h = (int16_t)r16(map + 8);
    return true;
  }

  std::array<int16_t, 2> color_bitmap_origin(u32 port) const {
    if ((port == window_port && window_port) || application_mono_port(port))
      return {(int16_t)r16(port + 10), (int16_t)r16(port + 8)};
    const u32 map = r32(r32(port + 2));
    return {(int16_t)r16(map + 8), (int16_t)r16(map + 6)};
  }

  ClassicClip clip_rectangles(const classic_region::Region& region,
                              int16_t origin_h = 0, int16_t origin_v = 0) const {
    ClassicClip result;
    for (const auto& band : region.bands())
      for (const auto& span : band.spans)
        result.push_back({(int16_t)(band.top - origin_v), (int16_t)(span.left - origin_h),
                          (int16_t)(band.bottom - origin_v), (int16_t)(span.right - origin_h)});
    return result;
  }

  static std::array<u16, 3> legacy_color(u32 value) {
    switch (value) {
      case 30: return {0xffff, 0xffff, 0xffff};
      case 69: return {0xffff, 0xffff, 0};
      case 137: return {0xffff, 0, 0xffff};
      case 205: return {0xffff, 0, 0};
      case 273: return {0, 0xffff, 0xffff};
      case 341: return {0, 0xffff, 0};
      case 409: return {0, 0, 0xffff};
      default: return {0, 0, 0};
    }
  }

  void port_colors(u32 port, std::array<u16, 3>& foreground,
                   std::array<u16, 3>& background) const {
    if ((r16(port + 6) & 0xc000) != 0xc000) {
      foreground = legacy_color(r32(port + 80));
      background = legacy_color(r32(port + 84));
    } else {
      for (u32 n = 0; n < 3; ++n) {
        foreground[n] = r16(port + 36 + 2 * n);
        background[n] = r16(port + 42 + 2 * n);
      }
    }
  }

  bool color_patterns(u32 port, std::array<u8, 8>& pen, std::array<u8, 8>& background) {
    const auto found = std::find_if(color_ports.begin(), color_ports.end(),
                                    [port](const ColorPort& item) { return item.address == port; });
    const bool monochrome = found == color_ports.end();
    if (monochrome ? !mono_port_handles_intact(port) : !color_port_handles_intact(*found)) {
      std::fprintf(stderr, "cocaine: 68k drawing requires an intact managed port "
                           "(port=0x%08x)\n", port);
      return false;
    }
    if (r16(port + 56) < 8 || r16(port + 56) > 15 || (int16_t)r16(port + 52) < 0 ||
        (int16_t)r16(port + 54) < 0 ||
        r32(port + 92) || r32(port + 96) || r32(port + 100) || r32(port + 104)) {
      std::fprintf(stderr, "cocaine: unsupported 68k rectangle drawing port state\n");
      return false;
    }
    if (monochrome) {
      std::copy_n(memory.begin() + port + 58, pen.size(), pen.begin());
      std::copy_n(memory.begin() + port + 32, background.size(), background.begin());
      return !quickdraw || quickdraw->set_pixel_patterns({}, {});
    }
    std::array<std::vector<u8>, 2> color;
    for (size_t p = 0; p < 2; ++p) {
      const unsigned index = p == 0 ? 5 : 4;
      const u32 pattern = found->addresses[index];
      if (r16(pattern)) {
        if (!flatten_pixel_pattern(found->handles[index], color[p])) return false;
        if (color[p][0] == 0 && color[p][1] == 0) color[p].clear();
      } else for (u32 i = 0; i < 20; ++i) {
        const u8 expected = i == 14 || i == 15 ? 0xff : 0;
        if (memory[pattern + i] != expected) {
          std::fprintf(stderr, "cocaine: unsupported 68k rectangle drawing pattern\n");
          return false;
        }
      }
      auto& target = p == 0 ? pen : background;
      std::copy_n(memory.begin() + pattern + 20, target.size(), target.begin());
    }
    return quickdraw->set_pixel_patterns(color[0], color[1]);
  }

  bool new_menu_list(u32 sp, u32 size, u32& handle) {
    const std::array<u32, 1> sizes = {size};
    std::array<u32, 1> handles{};
    if (!allocate_manager_handles("menu list", sp, sizes, handles)) return false;
    handle = handles[0];
    menu_lists.push_back({handle, r32(handle), size});
    return true;
  }

  bool init_menus(u32 sp) {
    if (!window_port) {
      std::fprintf(stderr, "cocaine: 68k InitMenus requires InitWindows first\n");
      return false;
    }
    if (!menu_handle) {
      if (!new_menu_list(sp, 12, menu_handle)) return false;
      menu_address = r32(menu_handle);
      std::fprintf(stderr, "cocaine: 68k InitMenus: menu drawing and interaction are incomplete\n");
    } else if (r32(0xa1c) != menu_handle || r32(menu_handle) != menu_address) {
      std::fprintf(stderr, "cocaine: 68k InitMenus with a changed menu list is not supported\n");
      return false;
    } else {
      const auto list = std::find_if(menu_lists.begin(), menu_lists.end(),
          [this](const MenuList& item) { return item.handle == menu_handle; });
      if (list == menu_lists.end()) {
        std::fprintf(stderr, "cocaine: invalid 68k InitMenus menu list\n");
        return false;
      }
      const u32 allocated = (list->size + 3) & ~3u;
      if (allocated > 12) free_block(free_resources, {list->address + 12, allocated - 12});
      list->size = 12;
    }
    const u32 list = r32(menu_handle);
    std::fill_n(memory.begin() + list, 12, 0);
    w16(list + 2, 10);
    w16(list + 10, 6);
    w32(0xa1c, menu_handle);
    w16(0xa26, 0);
    w32(0xa2c, 0); w32(0xa30, 0);
    std::fill_n(memory.begin() + screen_base, 19 * screen_row_bytes, 0);
    std::fill_n(memory.begin() + screen_base + 19 * screen_row_bytes, screen_row_bytes, 0xff);
    return true;
  }

  bool init_text_edit(u32 sp) {
    if (!graf_initialized || !fonts_initialized) {
      std::fprintf(stderr, "cocaine: 68k TEInit requires InitGraf and InitFonts first\n");
      return false;
    }
    if (!text_scrap) {
      if (new_handle(0, sp, true, text_scrap)) return false;
      text_address = r32(text_scrap);
      if (!r32(0x2f0)) w32(0x2f0, 30);
      std::fprintf(stderr, "cocaine: 68k TextEdit support is incomplete: general styled editing and hooks are unavailable; double-click word boundaries assume MacRoman; TextEdit scrap requires explicit transfer\n");
    } else if (r32(0xab4) != text_scrap || handle_size(text_scrap) < 0) {
      std::fprintf(stderr, "cocaine: 68k TEInit with a changed scrap handle is not supported\n");
      return false;
    }
    if (set_handle_size(text_scrap, 0, sp)) return false;
    text_address = r32(text_scrap);
    w16(0xab0, 0);
    w32(0xab4, text_scrap);
    w32(0xa70, kUnsupportedCallback);
    return true;
  }

  ClassicScrapBridge* scrap_backend() {
    return !local_scrap_requested() && integrated ? integrated->scrap_bridge() : nullptr;
  }

  bool local_scrap_requested() const {
    const char* value = std::getenv("COCAINE_CLASSIC_LOCAL_SCRAP");
    return value && std::strcmp(value, "1") == 0;
  }

  int init_scrap(u32 sp) {
    if (!scrap_backend() && !local_scrap_requested()) {
      std::fprintf(stderr, "cocaine: 68k shared scrap backend unavailable; set COCAINE_CLASSIC_LOCAL_SCRAP=1 for process-local scrap\n");
      return -36;
    }
    if (!scrap_handle) {
      const int error = new_handle(0, sp, true, scrap_handle);
      if (error) return error;
      w32(0x960, 0);
      w32(0x964, scrap_handle);
      w16(0x96a, 1);
      if (!scrap_backend())
        std::fprintf(stderr, "cocaine: 68k scrap is process-local; cross-application and host clipboard sharing are unavailable\n");
    }
    if (r32(0x964) != scrap_handle || handle_size(scrap_handle) < 0 ||
        r32(0x960) > (u32)handle_size(scrap_handle)) return -50;
    return 0;
  }

  int sync_scrap(u32 sp) {
    int error = init_scrap(sp);
    if (error) return error;
    ClassicScrapBridge* bridge = scrap_backend();
    if (!bridge) return 0;
    std::vector<u8> records;
    uint64_t generation;
    error = bridge->read(records, generation);
    if (error) {
      std::fprintf(stderr, "cocaine: 68k scrap import failed (%d)\n", error);
      return error;
    }
    if (records.size() > kResourceLimit - kCodeLimit) return -108;
    for (size_t at = 0; at < records.size();) {
      if (records.size() - at < 8) return -50;
      const u32 length = (u32(records[at + 4]) << 24) | (u32(records[at + 5]) << 16) |
                         (u32(records[at + 6]) << 8) | records[at + 7];
      const u64 next = (u64)at + 8 + (((u64)length + 1) & ~1ull);
      if (next > records.size()) return -50;
      at = (size_t)next;
    }
    if (!scrap_generation_valid || scrap_generation != generation) {
      error = set_handle_size(scrap_handle, (u32)records.size(), sp);
      if (error) return error;
      std::copy(records.begin(), records.end(), memory.begin() + r32(scrap_handle));
      w32(0x960, (u32)records.size());
      if (scrap_generation_valid) w16(0x968, r16(0x968) + 1);
      scrap_generation = generation;
      scrap_generation_valid = true;
    }
    return 0;
  }

  int zero_scrap(u32 sp) {
    int error = init_scrap(sp);
    if (error) return error;
    if (ClassicScrapBridge* bridge = scrap_backend()) {
      uint64_t generation;
      error = bridge->write({}, 0, true, generation);
      if (error) return error;
      scrap_generation = generation;
      scrap_generation_valid = true;
    }
    error = set_handle_size(scrap_handle, 0, sp);
    if (error) return error;
    w32(0x960, 0);
    w16(0x968, r16(0x968) + 1);
    return 0;
  }

  int put_scrap(u32 sp, u32 length, u32 type, u32 source) {
    if ((int32_t)length < 0 || (length && (source < 0x1000 || !valid(source, length))))
      return -50;
    if (length > kResourceLimit - kCodeLimit - 8) return -108;
    std::vector<u8> bytes;
    if (length) bytes.assign(memory.begin() + source, memory.begin() + source + length);
    const int error = sync_scrap(sp);
    if (error) return error;
    const u32 used = r32(0x960);
    const u64 total = (u64)used + 8 + (((u64)length + 1) & ~1ull);
    if (total > kResourceLimit - kCodeLimit) return -108;
    std::vector<u8> records(memory.begin() + r32(scrap_handle),
                            memory.begin() + r32(scrap_handle) + used);
    records.push_back((u8)(type >> 24)); records.push_back((u8)(type >> 16));
    records.push_back((u8)(type >> 8)); records.push_back((u8)type);
    records.push_back((u8)(length >> 24)); records.push_back((u8)(length >> 16));
    records.push_back((u8)(length >> 8)); records.push_back((u8)length);
    records.insert(records.end(), bytes.begin(), bytes.end());
    if (length & 1) records.push_back(0);
    const int resize_error = set_handle_size(scrap_handle, (u32)total, sp);
    if (resize_error) return resize_error;
    if (ClassicScrapBridge* bridge = scrap_backend()) {
      uint64_t generation;
      const int write_error = bridge->write(records, scrap_generation, false, generation);
      if (write_error) return write_error;
      scrap_generation = generation;
      scrap_generation_valid = true;
    }
    std::copy(records.begin(), records.end(), memory.begin() + r32(scrap_handle));
    w32(0x960, (u32)total);
    return 0;
  }

  int get_scrap(u32 sp, u32 destination, u32 type, u32 offset_ptr) {
    if ((offset_ptr & 1) || offset_ptr < 0x1000 || !valid(offset_ptr, 4)) return -50;
    const int error = sync_scrap(sp);
    if (error) return error;
    const u32 size = r32(0x960), data = r32(scrap_handle);
    for (u32 at = 0; at < size;) {
      if (size - at < 8) return -50;
      const u32 entry_type = r32(data + at), length = r32(data + at + 4);
      const u64 next = (u64)at + 8 + (((u64)length + 1) & ~1ull);
      if (next > size) return -50;
      if (entry_type == type) {
        if (destination == scrap_handle) return -50;
        std::vector<u8> bytes(memory.begin() + data + at + 8,
                              memory.begin() + data + at + 8 + length);
        if (destination) {
          const int resize_error = set_handle_size(destination, length, sp);
          if (resize_error) return resize_error;
          std::copy(bytes.begin(), bytes.end(), memory.begin() + r32(destination));
        }
        w32(offset_ptr, at + 8);
        return (int)length;
      }
      at = (u32)next;
    }
    return -102;
  }

  bool te_record(u32 handle, u32& record) {
    if (!text_edits.count(handle) || handle_size(handle) < 100) {
      std::fprintf(stderr, "cocaine: invalid 68k TextEdit handle\n");
      return false;
    }
    record = r32(handle);
    const u32 text = r32(record + 62);
    const int size = handle_size(text);
    if (text == handle || size < 0 || r16(record + 60) > 32767 || size < r16(record + 60) ||
        (int16_t)r16(record + 80) < 0 ||
        r16(record + 32) > r16(record + 34) || r16(record + 34) > r16(record + 60) ||
        r32(record + 38) || r32(record + 42) || r32(record + 86) || r32(record + 90)) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k TextEdit record, style or hook\n");
      return false;
    }
    return true;
  }

  ClassicTextStyle te_style(u32 record) const {
    return {(int16_t)r16(record + 74), (int16_t)r16(record + 80),
            (int16_t)r16(record + 78), r8(record + 76)};
  }

  bool te_width(u32 record, std::span<const u8> bytes, int& width) {
    width = 0;
    while (!bytes.empty()) {
      const size_t count = std::min<size_t>(255, bytes.size());
      std::array<u8, 256> text{};
      text[0] = (u8)count;
      std::copy_n(bytes.begin(), count, text.begin() + 1);
      int16_t part;
      if (!quickdraw->string_width(te_style(record), {text.data(), count + 1}, part))
        return false;
      width += part;
      bytes = bytes.subspan(count);
    }
    return true;
  }

  bool te_hit(u32 handle, u32 record, int v, int h, u32& offset, u32& glyph) {
    const int lines = r16(record + 94);
    if (!lines || handle_size(handle) < 96 + 2 * (lines + 1) ||
        (int16_t)r16(record + 24) <= 0) {
      std::fprintf(stderr, "cocaine: invalid 68k TextEdit line table or line height\n");
      return false;
    }
    const int line = std::clamp((v - (int16_t)r16(record) - ((v < (int16_t)r16(record)) ?
                                (int16_t)r16(record + 24) - 1 : 0)) /
                                (int16_t)r16(record + 24), 0, lines - 1);
    const u32 begin = r16(record + 96 + 2 * line);
    u32 end = r16(record + 98 + 2 * line);
    const u32 text = r32(r32(record + 62));
    if (begin > end || end > r16(record + 60)) {
      std::fprintf(stderr, "cocaine: invalid 68k TextEdit line offsets\n");
      return false;
    }
    if (end > begin && r8(text + end - 1) == '\r') --end;
    int total;
    if (!te_width(record, {memory.data() + text + begin, end - begin}, total)) {
      std::fprintf(stderr, "cocaine: 68k TEClick text measurement failed\n");
      return false;
    }
    int x = (int16_t)r16(record + 2);
    const int available = (int16_t)r16(record + 6) - x;
    if ((int16_t)r16(record + 58) == 1) x += (available - total) / 2;
    if ((int16_t)r16(record + 58) == -1) x += available - total;
    offset = begin;
    glyph = UINT32_MAX;
    int previous = 0;
    while (offset < end) {
      const u32 segment = offset, count = std::min<u32>(255, end - segment);
      int width;
      if (!te_width(record, {memory.data() + text + segment, count}, width)) {
        std::fprintf(stderr, "cocaine: 68k TEClick text measurement failed\n");
        return false;
      }
      if (h - x >= previous + width) {
        previous += width;
        offset += count;
        continue;
      }
      const int before_segment = previous;
      while (offset < segment + count) {
        int next;
        if (!te_width(record, {memory.data() + text + segment, offset + 1 - segment}, next)) {
          std::fprintf(stderr, "cocaine: 68k TEClick text measurement failed\n");
          return false;
        }
        next += before_segment;
        if (h - x < next) glyph = offset;
        if (h - x < (previous + next) / 2) break;
        previous = next;
        ++offset;
        if (glyph != UINT32_MAX) break;
      }
      break;
    }
    return true;
  }

  bool te_word(u32 record, u32 glyph, u32 offset, u32& first, u32& last) {
    const u32 length = r16(record + 60), text = r32(r32(record + 62));
    if (glyph == UINT32_MAX) {
      first = last = std::min(offset, length);
      return true;
    }
    if (glyph >= length || r8(text + glyph) == '\r') {
      first = last = std::min(glyph, length);
      return true;
    }
    CFStringRef roman = CFStringCreateWithBytes(nullptr, memory.data() + text, length,
                                                kCFStringEncodingMacRoman, false);
    if (!roman || CFStringGetLength(roman) != length) {
      if (roman) CFRelease(roman);
      std::fprintf(stderr, "cocaine: 68k TEClick cannot decode MacRoman text\n");
      return false;
    }
    CFCharacterSetRef alphanumeric = CFCharacterSetGetPredefined(kCFCharacterSetAlphaNumeric);
    const auto kind = [&](u32 index) {
      const UniChar c = CFStringGetCharacterAtIndex(roman, index);
      return c == '_' || c == '\'' || CFCharacterSetIsCharacterMember(alphanumeric, c)
          ? 0x10000 : (int)c;
    };
    const int category = kind(glyph);
    first = glyph;
    last = glyph + 1;
    while (first && kind(first - 1) == category) --first;
    while (last < length && kind(last) == category) ++last;
    CFRelease(roman);
    return true;
  }

  u32 te_ticks() const {
    return (u32)(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count() * 60 / 1000);
  }

  bool te_click_selection(TEClickTracking& tracking, u32 record, u32 offset, u32 glyph) {
    u32 start, end;
    if (tracking.words) {
      u32 first, last;
      if (!te_word(record, glyph, offset, first, last)) return false;
      start = std::min(first, tracking.anchor_start);
      end = std::max(last, tracking.anchor_end);
    } else {
      start = std::min(offset, tracking.anchor_start);
      end = std::max(offset, tracking.anchor_end);
    }
    if (r16(record + 32) == start && r16(record + 34) == end && r16(record + 56))
      return true;
    w16(record + 32, (u16)start); w16(record + 34, (u16)end);
    w16(record + 56, 1);
    return te_update(tracking.handle, 0, tracking.stack);
  }

  bool te_begin_click(u32 handle, u32 sp, int16_t v, int16_t h, bool extend) {
    u32 record, offset, glyph;
    if (!te_record(handle, record) || !te_hit(handle, record, v, h, offset, glyph)) return false;
    ClassicInputEvent input;
    if (!mouse_state(input)) return false;
    const u32 now = te_ticks();
    const bool double_click = r16(record + 50) != 0xffff &&
        r16(record + 50) == offset && now - r32(record + 46) <= r32(0x2f0);
    u32 first = offset, last = offset;
    if (double_click && !te_word(record, glyph, offset, first, last)) return false;
    u32 anchor_start = first, anchor_end = last;
    if (extend) {
      const u32 old_start = r16(record + 32), old_end = r16(record + 34);
      const u32 anchor = offset <= old_start ? old_end : offset >= old_end ? old_start :
          offset - old_start <= old_end - offset ? old_end : old_start;
      anchor_start = anchor_end = anchor;
    }
    TEClickTracking tracking{handle, sp, anchor_start, anchor_end, offset, v, h, double_click, false};
    w16(record + 28, (u16)v); w16(record + 30, (u16)h);
    if (!te_click_selection(tracking, record, offset, glyph)) return false;
    if (input.modifiers & 0x0080) {
      record = r32(handle);
      w32(record + 46, te_ticks()); w16(record + 50, (u16)offset);
    } else {
      te_click_tracking = tracking;
    }
    return true;
  }

  bool te_poll_click(bool& done) {
    TEClickTracking& tracking = *te_click_tracking;
    u32 record;
    if (!te_record(tracking.handle, record)) return false;
    ClassicInputEvent input;
    if (!mouse_state(input)) return false;
    const u32 saved = r32(graf_global);
    w32(graf_global, r32(record + 82));
    int16_t origin_h, origin_v;
    const bool valid_origin = screen_port_origin(origin_h, origin_v);
    w32(graf_global, saved);
    if (!valid_origin) return false;
    const int16_t v = (int16_t)(input.v + origin_v), h = (int16_t)(input.h + origin_h);
    if (v != tracking.last_v || h != tracking.last_h) {
      u32 offset, glyph;
      if (!te_hit(tracking.handle, record, v, h, offset, glyph) ||
          !te_click_selection(tracking, record, offset, glyph)) return false;
      tracking.moved = true;
      tracking.last_v = v; tracking.last_h = h;
    }
    done = (input.modifiers & 0x0080) != 0;
    if (done) {
      record = r32(tracking.handle);
      w32(record + 46, te_ticks());
      w16(record + 50, tracking.moved ? 0xffff : (u16)tracking.click_offset);
      te_click_tracking.reset();
    }
    return true;
  }

  bool te_recalculate(u32 handle, u32 sp) {
    u32 record;
    if (!te_record(handle, record)) return false;
    const u32 length = r16(record + 60), text = r32(r32(record + 62));
    const int width = (int16_t)r16(record + 6) - (int16_t)r16(record + 2);
    const bool wrap = (int16_t)r16(record + 72) >= 0;
    std::vector<u16> starts{0};
    u32 begin = 0, pos = 0, last_space = 0, segment = 0;
    int completed_width = 0;
    while (pos < length) {
      if (r8(text + pos) == '\r') {
        starts.push_back((u16)++pos);
        begin = segment = pos; last_space = 0; completed_width = 0;
      } else {
        if (r8(text + pos) == ' ') last_space = pos + 1;
        int measured = 0;
        if (wrap && !te_width(record, {memory.data() + text + segment, pos + 1 - segment}, measured))
          return false;
        measured += completed_width;
        if (wrap && measured > width && pos > begin) {
          pos = last_space > begin && last_space <= pos ? last_space : pos;
          starts.push_back((u16)pos);
          begin = segment = pos; last_space = 0; completed_width = 0;
        } else {
          ++pos;
          if (wrap && pos - segment == 255) {
            completed_width = measured;
            segment = pos;
          }
        }
      }
      if (starts.size() > 16000) {
        std::fprintf(stderr, "cocaine: 68k TextEdit line count exceeds supported limit\n");
        return false;
      }
    }
    if (set_handle_size(handle, 96 + 2 * (u32)(starts.size() + 1), sp)) return false;
    record = r32(handle);
    w16(record + 94, (u16)starts.size());
    for (size_t i = 0; i < starts.size(); ++i) w16(record + 96 + 2 * i, starts[i]);
    w16(record + 96 + 2 * starts.size(), (u16)length);
    return true;
  }

  static std::vector<u8> single_text_style_scrap(const ClassicTextStyle& style,
      const std::array<int16_t, 4>& info, const std::array<u16, 3>& foreground) {
    std::vector<u8> scrap(22);
    auto put = [&](size_t at, u16 value) {
      scrap[at] = (u8)(value >> 8); scrap[at + 1] = (u8)value;
    };
    put(0, 1);
    put(6, (u16)std::max(1, (int)info[0] + info[1] + info[3]));
    put(8, (u16)info[0]); put(10, (u16)style.font);
    scrap[12] = style.face; put(14, (u16)style.size);
    for (size_t i = 0; i < foreground.size(); ++i) put(16 + i * 2, foreground[i]);
    return scrap;
  }

  bool te_new(u32 sp, bool styled = false) {
    if (!text_scrap || !quickdraw || !graf_initialized || !valid(sp, 12)) {
      std::fprintf(stderr, "cocaine: 68k TENew requires initialized TextEdit and QuickDraw\n");
      return false;
    }
    const u32 view = r32(sp), dest = r32(sp + 4), port = r32(graf_global);
    if ((view & 1) || (dest & 1) || view < 0x1000 || dest < 0x1000 ||
        !valid(view, 8) || !valid(dest, 8) || !port || !valid(port, 108)) {
      std::fprintf(stderr, "cocaine: invalid 68k TENew rectangle or port\n");
      return false;
    }
    std::array<u8, 16> rects{};
    std::copy_n(memory.begin() + dest, 8, rects.begin());
    std::copy_n(memory.begin() + view, 8, rects.begin() + 8);
    const ClassicTextStyle style = {(int16_t)r16(port + 68), (int16_t)r16(port + 74),
                                    (int16_t)r16(port + 72), r8(port + 70)};
    std::array<int16_t, 4> info{};
    if (!quickdraw->font_info(style, info)) return false;
    u32 handle, text;
    if (new_handle(100, sp, true, handle)) { w32(sp + 8, 0); return true; }
    if (new_handle(0, sp, true, text, false, handle)) {
      dispose_managed_handle(handle); w32(sp + 8, 0); return true;
    }
    const u32 record = r32(handle);
    std::copy(rects.begin(), rects.end(), memory.begin() + record);
    w16(record + 24, (u16)std::max(1, (int)info[0] + info[1] + info[3]));
    w16(record + 26, (u16)info[0]);
    w32(record + 62, text);
    w16(record + 74, (u16)style.font); w8(record + 76, style.face);
    w16(record + 78, (u16)style.mode); w16(record + 80, (u16)style.size);
    w32(record + 82, port);
    w16(record + 50, 0xffff);
    w16(record + 94, 1);
    text_edits.insert(handle);
    if (styled) {
      std::array<u16, 3> fg{}, bg{};
      port_colors(port, fg, bg);
      text_edit_styles.emplace(handle, single_text_style_scrap(style, info, fg));
    }
    w32(sp + 8, handle);
    return true;
  }

  bool te_replace(u32 handle, u32 sp, u32 start, u32 end, std::span<const u8> inserted,
                  std::span<const u8> styles = {}) {
    u32 record;
    if (!te_record(handle, record)) return false;
    const u32 length = r16(record + 60), text_handle = r32(record + 62);
    if (start > end || end > length || inserted.size() > 32767 - (length - (end - start))) {
      std::fprintf(stderr, "cocaine: 68k TextEdit text exceeds 32767 bytes\n");
      return false;
    }
    std::vector<u8> edited_styles;
    const auto styled = text_edit_styles.find(handle);
    if (styled != text_edit_styles.end()) {
      const auto& old = styled->second;
      const size_t count = (old.size() - 2) / 20;
      edited_styles.resize(2);
      auto position = [](std::span<const u8> bytes, size_t run) {
        const size_t at = 2 + run * 20;
        return (u32)bytes[at] << 24 | (u32)bytes[at + 1] << 16 |
               (u32)bytes[at + 2] << 8 | bytes[at + 3];
      };
      auto entry = [](std::span<const u8> bytes, size_t run) {
        return bytes.subspan(6 + run * 20, 16);
      };
      auto append = [&](u32 at, std::span<const u8> style) {
        if (edited_styles.size() > 2 &&
            std::equal(style.begin(), style.end(), edited_styles.end() - 16)) return;
        edited_styles.push_back((u8)(at >> 24)); edited_styles.push_back((u8)(at >> 16));
        edited_styles.push_back((u8)(at >> 8)); edited_styles.push_back((u8)at);
        edited_styles.insert(edited_styles.end(), style.begin(), style.end());
      };
      size_t insertion_style = 0, suffix_style = 0;
      for (size_t i = 0; i < count; ++i) {
        const u32 at = position(old, i);
        if (at <= start) insertion_style = i;
        if (at <= end) suffix_style = i;
        if (at < start) append(at, entry(old, i));
      }
      if (!inserted.empty()) {
        if (styles.empty()) append(start, entry(old, insertion_style));
        else for (size_t i = 0; i < (styles.size() - 2) / 20; ++i)
          if (position(styles, i) < inserted.size())
            append(start + position(styles, i), entry(styles, i));
      }
      if (end < length) {
        append(start + (u32)inserted.size(), entry(old, suffix_style));
        for (size_t i = 0; i < count; ++i)
          if (position(old, i) > end && position(old, i) < length)
            append(position(old, i) - end + start + (u32)inserted.size(), entry(old, i));
      }
      if (edited_styles.size() == 2) append(0, entry(old, insertion_style));
      const size_t runs = (edited_styles.size() - 2) / 20;
      if (runs > 1601) {
        std::fprintf(stderr, "cocaine: 68k TextEdit style count exceeds supported limit\n");
        return false;
      }
      edited_styles[0] = (u8)(runs >> 8); edited_styles[1] = (u8)runs;
    }
    std::vector<u8> result;
    const u32 text = r32(text_handle);
    result.insert(result.end(), memory.begin() + text, memory.begin() + text + start);
    result.insert(result.end(), inserted.begin(), inserted.end());
    result.insert(result.end(), memory.begin() + text + end, memory.begin() + text + length);
    if (set_handle_size(text_handle, (u32)result.size(), sp)) return false;
    std::copy(result.begin(), result.end(), memory.begin() + r32(text_handle));
    record = r32(handle);
    w16(record + 60, (u16)result.size());
    w16(record + 32, (u16)(start + inserted.size()));
    w16(record + 34, (u16)(start + inserted.size()));
    if (!te_recalculate(handle, sp)) return false;
    if (styled != text_edit_styles.end()) styled->second = std::move(edited_styles);
    return true;
  }

  bool te_style_insert(u32 sp) {
    if ((sp & 1) || !valid(sp, 18)) {
      std::fprintf(stderr, "cocaine: invalid 68k TEStyleInsert stack\n");
      return false;
    }
    const u32 handle = r32(sp + 2), scrap = r32(sp + 6);
    const u32 length = r32(sp + 10), source = r32(sp + 14);
    u32 record;
    if (!te_record(handle, record)) return false;
    if (!text_edit_styles.count(handle) || length > 32767 ||
        (length && (source < 0x1000 || !valid(source, length)))) {
      std::fprintf(stderr, "cocaine: invalid 68k styled TextEdit input or destination\n");
      return false;
    }
    std::vector<u8> styles, text;
    if (scrap) {
      const int size = handle_size(scrap);
      if (size < 2) {
        std::fprintf(stderr, "cocaine: invalid 68k TextEdit style scrap handle\n");
        return false;
      }
      const u32 address = r32(scrap), count = r16(address);
      if (!count || count > 1601 || 2 + count * 20 > (u32)size) {
        std::fprintf(stderr, "cocaine: invalid 68k TextEdit style scrap size\n");
        return false;
      }
      u32 previous = 0;
      for (u32 i = 0; i < count; ++i) {
        const u32 at = r32(address + 2 + i * 20);
        if ((!i && at != 0) || (i && at <= previous) || at > length) {
          std::fprintf(stderr, "cocaine: invalid 68k TextEdit style run offset\n");
          return false;
        }
        previous = at;
      }
      styles.assign(memory.begin() + address, memory.begin() + address + 2 + count * 20);
    }
    if (length) text.assign(memory.begin() + source, memory.begin() + source + length);
    const u32 first = r16(record + 32), last = r16(record + 34);
    return te_replace(handle, sp, first, last, text, styles) && te_update(handle, 0, sp);
  }

  bool te_update(u32 handle, u32 update, u32 sp) {
    u32 record;
    if (!te_record(handle, record)) return false;
    const u32 port = r32(record + 82);
    if (!quickdraw || (update && ((update & 1) || update < 0x1000 || !valid(update, 8)))) return false;
    const u32 saved = r32(graf_global);
    w32(graf_global, port);
    classic_region::Region region;
    const bool ready = init_color(sp) && valid_color_device() && valid_color_port(region);
    w32(graf_global, saved);
    if (!ready || r32(port + 104)) return false;
    const auto origin = color_bitmap_origin(port);
    auto clip = clip_rectangles(region, origin[0], origin[1]);
    int top = (int16_t)r16(record + 8), left = (int16_t)r16(record + 10);
    int bottom = (int16_t)r16(record + 12), right = (int16_t)r16(record + 14);
    if (update) {
      top = std::max(top, (int)(int16_t)r16(update));
      left = std::max(left, (int)(int16_t)r16(update + 2));
      bottom = std::min(bottom, (int)(int16_t)r16(update + 4));
      right = std::min(right, (int)(int16_t)r16(update + 6));
    }
    for (auto& rect : clip) {
      rect[0] = (int16_t)std::max<int>(rect[0], top - origin[1]);
      rect[1] = (int16_t)std::max<int>(rect[1], left - origin[0]);
      rect[2] = (int16_t)std::min<int>(rect[2], bottom - origin[1]);
      rect[3] = (int16_t)std::min<int>(rect[3], right - origin[0]);
    }
    clip.erase(std::remove_if(clip.begin(), clip.end(), [](const auto& r) {
      return r[0] >= r[2] || r[1] >= r[3];
    }), clip.end());
    if (clip.empty()) return true;
    std::array<u16, 3> fg{}, bg{};
    port_colors(port, fg, bg);
    std::array<u8, 8> pen_pattern{}, background_pattern{};
    if (!color_patterns(port, pen_pattern, background_pattern)) return false;
    auto rectangle = [&](ClassicRectOperation op, std::array<int16_t, 4> rect) {
      return quickdraw->draw_shape(ClassicShape::Rectangle, op, rect, {}, clip,
          1, 1, 0, true, fg, bg, pen_pattern, background_pattern, pen_pattern,
          color_port_pixels(port));
    };
    if (top < bottom && left < right &&
        !rectangle(ClassicRectOperation::Erase, {(int16_t)top, (int16_t)left,
                                                (int16_t)bottom, (int16_t)right})) return false;
    const u32 text = r32(r32(record + 62)), length = r16(record + 60);
    const auto styled = text_edit_styles.find(handle);
    if (styled != text_edit_styles.end()) {
      std::array<int16_t, 4> destination{}, view{};
      for (u32 i = 0; i < 4; ++i) {
        destination[i] = (int16_t)r16(record + i * 2);
        view[i] = (int16_t)r16(record + 8 + i * 2);
      }
      return quickdraw->draw_styled_text(te_style(record), {memory.data() + text, length},
          styled->second, destination, view, (int16_t)r16(record + 58), clip,
          fg, bg, color_port_pixels(port));
    }
    const u32 lines = r16(record + 94);
    if (!lines || handle_size(handle) < (int)(96 + 2 * (lines + 1))) return false;
    const int height = std::max(1, (int)(int16_t)r16(record + 24));
    for (u32 i = 0; i < lines; ++i) {
      const u32 begin = r16(record + 96 + 2 * i);
      u32 end = r16(record + 98 + 2 * i);
      if (begin > end || end > length) return false;
      if (end > begin && r8(text + end - 1) == '\r') --end;
      int line_width;
      if (!te_width(record, {memory.data() + text + begin, end - begin}, line_width)) return false;
      int x = (int16_t)r16(record + 2);
      const int justification = (int16_t)r16(record + 58);
      const int available = (int16_t)r16(record + 6) - x;
      if (justification == 1) x += (available - line_width) / 2;
      else if (justification == -1) x += available - line_width;
      const int y = (int16_t)r16(record) + (int)i * height;
      std::array<int16_t, 2> point = {(int16_t)(y + (int16_t)r16(record + 26)), (int16_t)x};
      for (u32 offset = begin; offset < end;) {
        const u32 count = std::min<u32>(255, end - offset);
        std::array<u8, 256> chunk{}; chunk[0] = (u8)count;
        std::copy_n(memory.begin() + text + offset, count, chunk.begin() + 1);
        if (!quickdraw->draw_string(te_style(record), {chunk.data(), count + 1}, point, clip,
                                    fg, bg, color_port_pixels(port))) return false;
        offset += count;
      }
      if (r16(record + 36)) {
        const u32 sel_start = r16(record + 32), sel_end = r16(record + 34);
        const u32 a = std::clamp(sel_start, begin, end), b = std::clamp(sel_end, begin, end);
        const bool caret = sel_start == sel_end && sel_start >= begin &&
                           (sel_start < r16(record + 98 + 2 * i) || i + 1 == lines);
        if (a < b || (caret && r16(record + 56))) {
          int xa, xb;
          if (!te_width(record, {memory.data() + text + begin, a - begin}, xa) ||
              !te_width(record, {memory.data() + text + begin, b - begin}, xb)) return false;
          if (!rectangle(ClassicRectOperation::Invert, {(int16_t)y, (int16_t)(x + xa),
              (int16_t)(y + height), (int16_t)(x + (caret ? xa + 1 : xb))})) return false;
        }
      }
    }
    return true;
  }

  bool init_dialogs(u32 sp, u32 resume) {
    // Apple documents InitMenus and TEInit as prerequisites, but InitDialogs
    // itself only needs the window manager; applications such as Rebel Assault
    // skip them. Operations that need menus or TextEdit check for them.
    if (!window_port) {
      std::fprintf(stderr, "cocaine: 68k InitDialogs requires InitWindows first\n");
      return false;
    }
    if (resume && ((resume & 1) || resume < 0x1000 || !valid(resume, 2))) {
      std::fprintf(stderr, "cocaine: invalid 68k InitDialogs resume procedure\n");
      return false;
    }
    if (!dialog_strings[0]) {
      constexpr std::array<u32, 4> sizes = {256, 256, 256, 256};
      if (!allocate_manager_handles("InitDialogs", sp, sizes, dialog_strings)) return false;
      for (size_t i = 0; i < dialog_strings.size(); ++i)
        dialog_addresses[i] = r32(dialog_strings[i]);
      w16(0xa98, 0xffff);
      w16(0xa9a, 0);
      std::fprintf(stderr, "cocaine: 68k InitDialogs: Dialog Manager support is incomplete\n");
    } else {
      for (size_t i = 0; i < dialog_strings.size(); ++i) {
        if (r32(0xaa0 + 4 * (u32)i) != dialog_strings[i] ||
            r32(dialog_strings[i]) != dialog_addresses[i]) {
          std::fprintf(stderr, "cocaine: 68k InitDialogs with changed parameter strings is not supported\n");
          return false;
        }
      }
    }
    for (size_t i = 0; i < dialog_strings.size(); ++i) {
      w32(0xaa0 + 4 * (u32)i, dialog_strings[i]);
      memory[r32(dialog_strings[i])] = 0;
    }
    w32(0xa8c, resume);
    w32(0xa9c, kUnsupportedCallback);
    w16(0xafa, 0);
    return true;
  }

  bool param_text(u32 sp) {
    if ((sp & 1) || !valid(sp, 16) || !dialog_strings[0]) {
      std::fprintf(stderr, "cocaine: invalid 68k ParamText stack or uninitialized Dialog Manager\n");
      return false;
    }
    std::array<std::array<u8, 256>, 4> strings{};
    std::array<u32, 4> lengths{};
    for (size_t i = 0; i < strings.size(); ++i) {
      if (r32(0xaa0 + 4 * (u32)i) != dialog_strings[i] ||
          r32(dialog_strings[i]) != dialog_addresses[i]) {
        std::fprintf(stderr, "cocaine: 68k ParamText with changed parameter handles is not supported\n");
        return false;
      }
      const u32 source = r32(sp + 4 * (3 - (u32)i));
      if (!source) continue;
      if (!valid(source, 1) || !valid(source, (u32)memory[source] + 1)) {
        std::fprintf(stderr, "cocaine: invalid 68k ParamText string 0x%08x\n", source);
        return false;
      }
      lengths[i] = (u32)memory[source] + 1;
      std::copy_n(memory.begin() + source, lengths[i], strings[i].begin());
    }
    for (size_t i = 0; i < strings.size(); ++i)
      if (lengths[i])
        std::copy_n(strings[i].begin(), lengths[i], memory.begin() + dialog_addresses[i]);
    return true;
  }

  bool init_cursor() {
    if (!graf_initialized) {
      std::fprintf(stderr, "cocaine: 68k InitCursor requires InitGraf first\n");
      return false;
    }
    if (integrated ? !integrated->set_cursor({}) : quickdraw && !quickdraw->set_cursor({}))
      return false;
    if (integrated ? !integrated->cursor_visible(true)
                   : quickdraw && !quickdraw->cursor_visible(true)) return false;
    std::copy_n(memory.begin() + graf_global - 108, 68, memory.begin() + 0x844);
    w16(0x8d0, 0);
    memory[0x8cc] = 1;
    return true;
  }

  bool set_cursor(u32 sp) {
    if (!graf_initialized || (sp & 1) || !valid(sp, 4)) {
      std::fprintf(stderr, "cocaine: invalid 68k SetCursor stack or graphics state\n");
      return false;
    }
    const u32 address = r32(sp);
    if ((address & 1) || (address < 0x1000 && address != 0x844) || !valid(address, 68)) {
      std::fprintf(stderr, "cocaine: invalid 68k SetCursor pointer 0x%08x\n", address);
      return false;
    }
    const auto cursor = std::span<const u8>(memory.data() + address, 68);
    if (integrated ? !integrated->set_cursor(cursor) : quickdraw && !quickdraw->set_cursor(cursor))
      return false;
    std::memmove(memory.data() + 0x844, memory.data() + address, 68);
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  bool change_cursor_visibility(bool show) {
    if (!graf_initialized) {
      std::fprintf(stderr, "cocaine: 68k cursor visibility requires InitGraf first\n");
      return false;
    }
    const int16_t level = (int16_t)r16(0x8d0);
    if (level > 0 || (!show && level == INT16_MIN)) {
      std::fprintf(stderr, "cocaine: invalid 68k cursor visibility level %d\n", (int)level);
      return false;
    }
    const int16_t next = show ? (level < 0 ? level + 1 : 0) : level - 1;
    if ((level == 0) != (next == 0)) {
      if (integrated ? !integrated->cursor_visible(next == 0)
                     : quickdraw && !quickdraw->cursor_visible(next == 0)) return false;
    }
    w16(0x8d0, (u16)next);
    memory[0x8cc] = next == 0;
    return true;
  }

  template<typename Visitor>
  void visit_resource_maps(bool from_current, Visitor visit) const {
    const u16 current = r16(0xa5a);
    bool searching = !from_current;
    for (auto file = resource_files.rbegin(); file != resource_files.rend(); ++file) {
      if (file->reference == current) searching = true;
      if (searching && !visit(file->descriptor, file->reference, file->resources)) return;
    }
    if (!from_current || searching || current == kApplicationResourceFile)
      visit(fork, kApplicationResourceFile, resources);
  }

  const ClassicResource* find(u32 type, u16 id, bool current_file = false) const {
    if (!current_file) {
      for (const auto& resource : resources)
        if (resource.type == type && resource.id == id) return &resource;
      return nullptr;
    }
    const ClassicResource* found = nullptr;
    visit_resource_maps(true, [&](int, u16, const auto& entries) {
      for (const auto& resource : entries)
        if (resource.type == type && resource.id == id) {
          found = &resource;
          return false;
        }
      return true;
    });
    if (!found) {
      for (const auto& entry : system_dialog_resources)
        if (entry.resource.type == type && entry.resource.id == id) return &entry.resource;
    }
    return found;
  }

  const ClassicResource* find_current_resource(u32 type, u16 id) const {
    const u16 current = r16(0xa5a);
    const ClassicResource* found = nullptr;
    visit_resource_maps(false, [&](int, u16 reference, const auto& entries) {
      if (reference != current) return true;
      for (const auto& resource : entries)
        if (resource.type == type && resource.id == id) {
          found = &resource;
          break;
        }
      return false;
    });
    return found;
  }

  bool find_named_resource(u32 type, std::span<const u8> name, bool current_only,
                           const ClassicResource*& found) const {
    found = nullptr;
    CFStringRef search = CFStringCreateWithBytes(nullptr, name.data(), name.size(),
                                                 kCFStringEncodingMacRoman, false);
    if (!search) {
      std::fprintf(stderr, "cocaine: cannot decode 68k resource name\n");
      return false;
    }
    bool ok = true;
    visit_resource_maps(!current_only, [&](int, u16 reference, const auto& entries) {
      if (current_only && reference != r16(0xa5a)) return true;
      for (const auto& resource : entries) {
        if (resource.type != type || resource.name.empty()) continue;
        CFStringRef candidate = CFStringCreateWithBytes(nullptr, resource.name.data(),
            resource.name.size(), kCFStringEncodingMacRoman, false);
        if (!candidate) {
          std::fprintf(stderr, "cocaine: cannot decode 68k resource map name\n");
          ok = false;
          break;
        }
        const bool equal = CFStringCompare(search, candidate,
            kCFCompareCaseInsensitive | kCFCompareDiacriticInsensitive) == kCFCompareEqualTo;
        CFRelease(candidate);
        if (equal) { found = &resource; break; }
      }
      return !found && ok && !current_only;
    });
    CFRelease(search);
    return ok;
  }

  size_t count_resources(u32 type) const {
    size_t count = 0;
    visit_resource_maps(false, [&](int, u16, const auto& entries) {
      count += std::count_if(entries.begin(), entries.end(),
                            [type](const ClassicResource& resource) { return resource.type == type; });
      return true;
    });
    return count;
  }

  const ClassicResource* indexed_resource(u32 type, int index) const {
    if (index <= 0) return nullptr;
    const ClassicResource* found = nullptr;
    visit_resource_maps(false, [&](int, u16, const auto& entries) {
      for (const auto& resource : entries)
        if (resource.type == type && --index == 0) {
          found = &resource;
          return false;
        }
      return true;
    });
    return found;
  }

  std::pair<int, u16> resource_source(const ClassicResource& resource) const {
    std::pair<int, u16> source{-1, 0};
    visit_resource_maps(false, [&](int descriptor, u16 reference, const auto& entries) {
      for (const auto& candidate : entries)
        if (&candidate == &resource) {
          source = {descriptor, reference};
          return false;
        }
      return true;
    });
    return source;
  }

  bool open_resource_file(std::span<const u8> name, u16& reference) {
    return open_resource_file_with([&](ClassicResourceFork& opened) {
      return filesystem->open_resource_fork(name, opened);
    }, reference);
  }

  bool create_resource_file(u32 name) {
    if (!filesystem) {
      std::fprintf(stderr, "cocaine: 68k CreateResFile requires the Classic filesystem bridge\n");
      return false;
    }
    ClassicFileArgument arguments[3];
    arguments[2].pointer = true;
    if (!read_pascal_string(name, arguments[2].bytes)) {
      std::fprintf(stderr, "cocaine: invalid 68k CreateResFile filename\n");
      return false;
    }
    if (arguments[2].bytes[0] == 0) {
      w16(0xa60, (u16)-37);
      return true;
    }
    u32 result;
    if (!filesystem->call_file_manager("HCreateResFile", arguments, result) ||
        !filesystem->call_file_manager("ResError", {}, result)) return false;
    w16(0xa60, (u16)result);
    return true;
  }

  template<typename Open>
  bool open_resource_file_with(Open open, u16& reference) {
    reference = 0xffff;
    if (!filesystem) {
      std::fprintf(stderr, "cocaine: 68k OpenResFile requires the Classic filesystem bridge\n");
      return false;
    }
    ClassicResourceFork opened;
    if (!open(opened)) return false;
    const auto fail = [&](int16_t error, const char* reason) {
      std::fprintf(stderr, "cocaine: 68k OpenResFile failed (error %d): %s\n", error, reason);
      if (opened.descriptor >= 0 && ::close(opened.descriptor) != 0) {
        std::fprintf(stderr, "cocaine: cannot close rejected Classic resource fork: %s\n",
                     std::strerror(errno));
        return false;
      }
      w16(0xa60, (u16)error);
      return true;
    };
    if (opened.error) return fail(opened.error, "cannot open resource fork");
    if (opened.descriptor < 0) {
      std::fprintf(stderr, "cocaine: Classic filesystem returned no resource-fork descriptor\n");
      return false;
    }
    struct stat identity{};
    if (fstat(opened.descriptor, &identity) != 0) return fail(-36, "cannot inspect resource fork");
    bool identity_failed = false;
    visit_resource_maps(false, [&](int descriptor, u16 existing, const auto&) {
      if (descriptor < 0) return true;
      struct stat other{};
      if (fstat(descriptor, &other) != 0) {
        identity_failed = true;
        return false;
      }
      if (identity.st_dev == other.st_dev && identity.st_ino == other.st_ino) {
        reference = existing;
        return false;
      }
      return true;
    });
    if (identity_failed) return fail(-36, "cannot inspect open resource fork");
    if (reference != 0xffff) {
      if (::close(opened.descriptor) != 0) {
        std::fprintf(stderr, "cocaine: cannot close duplicate Classic resource fork: %s\n",
                     std::strerror(errno));
        return false;
      }
      w16(0xa60, 0);
      return true;
    }
    if (!identity.st_size) return fail(-39, "empty resource fork");
    if (resource_files.size() >= kFileReferenceStart - kApplicationResourceFile - 1)
      return fail(-42, "resource-file references exhausted");
    std::string error;
    std::vector<ClassicResource> entries;
    if (inspect_classic_fork(opened.descriptor, error, &entries) == ClassicForkKind::Invalid)
      return fail(-199, error.c_str());
    reference = (u16)(kApplicationResourceFile + 1 + resource_files.size());
    resource_files.push_back({opened.descriptor, reference, std::move(entries)});
    if (memory[0xa5e])
      for (const auto& resource : resource_files.back().resources)
        if (resource.attributes & 4) {
          u32 handle;
          if (!get_resource(resource, handle)) return false;
        }
    w16(0xa5a, reference);
    w16(0xa60, 0);
    return true;
  }

  enum : unsigned {
    kFileName = 1u << 0,          // ioNamePtr (18): a Pascal string, in and out
    kFileNewName = 1u << 1,       // ioMisc/ioNewName (28): a Pascal string, in
    kFileSpec = 1u << 2,          // ioMisc (28): an FSSpec, out
    kFileWriteBuffer = 1u << 3,   // ioBuffer (32), ioReqCount (36) bytes, in
    kFileReadBuffer = 1u << 4,    // ioBuffer (32), ioActCount (40) bytes, out
    kFileReference = 1u << 5,     // ioRefNum (24) names an open file
    kFileOpens = 1u << 6,         // ioRefNum (24) returns a new open file
    kFileCloses = 1u << 7,        // ioRefNum (24) is closed
    kFileNoDirectory = 1u << 8,   // a non-H call: ioDirID (48) is zero
    kFileNumber = 1u << 9,        // ioDirID (48) returns ioFlNum
    kFileDirectory = 1u << 10,    // ioVRefNum and ioDirID identify a directory
    kFileSetVolume = 1u << 11,    // HSetVol ignores ioDirID for a WD
    kFileShortSetVolume = 1u << 12, // basic SetVol block has only 24 bytes
    kFileShortVolumeInfo = 1u << 13, // basic volume-info block has only 64 bytes
  };

  bool copy_from_guest(u32 address, std::span<u8> bytes) const {
    if (!valid(address, bytes.size())) return false;
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = r8(address + (u32)i);
    return true;
  }

  bool copy_to_guest(u32 address, std::span<const u8> bytes) {
    if (!valid(address, bytes.size())) return false;
    for (size_t i = 0; i < bytes.size(); ++i) w8(address + (u32)i, bytes[i]);
    return true;
  }

  bool read_pascal_string(u32 address, std::vector<u8>& bytes, size_t capacity = 256) const {
    if (address < 0x1000 || !valid(address, 1)) return false;
    bytes.assign(std::max<size_t>(capacity, 1u + r8(address)), 0);
    return copy_from_guest(address, std::span<u8>(bytes.data(), 1u + r8(address)));
  }

  const WorkingDirectory* working_directory(int16_t reference) const {
    for (const auto& entry : working_directories)
      if (entry.reference == reference) return &entry;
    return nullptr;
  }

  static u16 file_word(const std::vector<u8>& bytes, size_t offset) {
    return (u16)((u16)bytes[offset] << 8 | bytes[offset + 1]);
  }
  static u32 file_long(const std::vector<u8>& bytes, size_t offset) {
    return (u32)file_word(bytes, offset) << 16 | file_word(bytes, offset + 2);
  }
  static void file_word(std::vector<u8>& bytes, size_t offset, u16 value) {
    bytes[offset] = value >> 8; bytes[offset + 1] = value;
  }
  static void file_long(std::vector<u8>& bytes, size_t offset, u32 value) {
    file_word(bytes, offset, value >> 16); file_word(bytes, offset + 2, value);
  }

  struct StandardFileEntry {
    std::string name;
    u32 node;
    bool folder;
  };

  bool standard_file_catalog(int16_t volume, u32 directory, int16_t index,
                             const std::string& name, std::vector<u8>& block,
                             std::vector<u8>& result_name, int16_t& error) {
    std::vector<ClassicFileArgument> args(2);
    args[0].pointer = args[0].output = true;
    args[0].bytes.resize(108);
    file_word(args[0].bytes, 22, (u16)volume);
    file_word(args[0].bytes, 28, (u16)index);
    file_long(args[0].bytes, 48, directory);
    args[0].links.emplace_back(18, 1);
    args[1].pointer = args[1].output = true;
    args[1].bytes.resize(256);
    if (!name.empty()) {
      if (name.size() > 63) return false;
      args[1].bytes[0] = (u8)name.size();
      std::copy(name.begin(), name.end(), args[1].bytes.begin() + 1);
    }
    u32 result;
    if (!filesystem->call_file_manager("PBGetCatInfoSync", args, result)) return false;
    error = (int16_t)result;
    block = std::move(args[0].bytes);
    result_name = std::move(args[1].bytes);
    return true;
  }

  bool allocate_working_directory(int16_t volume, u32 directory, u32 process,
                                  int16_t& reference, int16_t& error) {
    error = 0;
    if (directory == 2) {
      reference = volume;
      return true;
    }
    for (const auto& entry : working_directories) {
      if (entry.volume == volume && entry.directory == directory && entry.process == process) {
        reference = entry.reference;
        return true;
      }
    }
    for (int candidate = -30000; candidate < 0; ++candidate) {
      if (working_directory((int16_t)candidate)) continue;
      ClassicFileArgument check;
      check.pointer = check.output = true;
      check.bytes.resize(122);
      file_word(check.bytes, 22, (u16)candidate);
      u32 result;
      if (!filesystem->call_file_manager("PBHGetVInfoSync", std::span(&check, 1), result))
        return false;
      if ((int16_t)result != -35) continue;
      reference = (int16_t)candidate;
      working_directories.push_back({reference, volume, directory, process});
      return true;
    }
    error = -121;
    return true;
  }

  bool standard_file(u32 sp) {
    if (!filesystem || (sp & 1) || !valid(sp, 2)) {
      std::fprintf(stderr, "cocaine: invalid 68k Standard File stack or filesystem\n");
      return false;
    }
    const u16 selector = r16(sp);
    const bool save = selector == 1 || selector == 5;
    const bool modern = selector == 5 || selector == 6;
    const u32 stack_size = selector == 1 ? 22 : selector == 2 ? 28 :
                           selector == 5 ? 14 : selector == 6 ? 16 : 0;
    if (!stack_size || !valid(sp, stack_size)) {
      std::fprintf(stderr, "cocaine: unsupported or invalid 68k Standard File selector %u\n", selector);
      return false;
    }
    const u32 reply = r32(sp + 2);
    const u32 reply_size = modern ? 88 : 74;
    if ((reply & 1) || reply < 0x1000 || !valid(reply, reply_size)) {
      std::fprintf(stderr, "cocaine: invalid 68k Standard File reply\n");
      return false;
    }
    const u32 hook = modern ? 0 : r32(sp + 6);
    const u32 filter = save ? 0 : r32(sp + (modern ? 12 : 16));
    const int16_t count = save ? 0 : (int16_t)r16(sp + (modern ? 10 : 14));
    const u32 type_address = save ? 0 : r32(sp + (modern ? 6 : 10));
    const u32 prompt_address = modern ? (save ? r32(sp + 10) : 0) :
                                      r32(sp + (save ? 14 : 20));
    const u32 name_address = save ? r32(sp + (modern ? 6 : 10)) : 0;
    ClassicFileDialog dialog;
    dialog.save = save;
    dialog.point = modern ? UINT32_MAX : r32(sp + (save ? 18 : 24));
    auto string_argument = [&](u32 address, std::string& out) {
      if (!address) return true;
      std::vector<u8> bytes;
      if (!read_pascal_string(address, bytes)) return false;
      out.assign(bytes.begin() + 1, bytes.begin() + 1 + bytes[0]);
      return true;
    };
    if (!string_argument(prompt_address, dialog.prompt) ||
        !string_argument(name_address, dialog.name) ||
        (!save && (count < -1 || count > 4 ||
                    (count > 0 && (!type_address || (type_address & 1) ||
                                   !valid(type_address, count * 4)))))) {
      std::fprintf(stderr, "cocaine: invalid 68k Standard File arguments\n");
      return false;
    }
    std::vector<u32> types;
    for (int i = 0; i < count; ++i) types.push_back(r32(type_address + i * 4));
    for (u32 i = 0; i < reply_size; ++i) w8(reply + i, 0);
    if (hook) {
      std::fprintf(stderr, "cocaine: 68k Standard File dialog hooks are not supported; cancelled\n");
      m68k_set_reg(M68K_REG_SP, sp + stack_size);
      return true;
    }
    if (filter && ((filter & 1) || !valid(filter, 2) || !standard_file_filter)) {
      std::fprintf(stderr, "cocaine: invalid 68k Standard File filter callback\n");
      return false;
    }
    ClassicVolumeInfo current;
    if (!filesystem->get_volume(true, false, current) || current.error) {
      std::fprintf(stderr, "cocaine: cannot obtain 68k Standard File directory (%d)\n", current.error);
      return false;
    }
    int16_t volume = standard_file_volume ? standard_file_volume : current.volume_reference;
    u32 directory = standard_file_directory ? standard_file_directory : current.directory_id;
    const bool native_dialog = filesystem->native_standard_file_dialog();
    const auto present_dialog = [&]() {
      if (integrated && !integrated->set_standard_file_background(true)) return false;
      const bool presented = filesystem->standard_file_dialog(dialog);
      const bool restored = !integrated || integrated->set_standard_file_background(false);
      return presented && restored;
    };
    for (;;) {
      std::vector<StandardFileEntry> entries;
      dialog.entries.clear();
      if (!native_dialog) {
        std::vector<u8> folder_block, folder_name;
        int16_t folder_error;
        if (!standard_file_catalog(volume, directory, -1, {}, folder_block, folder_name,
                                   folder_error)) return false;
        if (folder_error || folder_name[0] > 63) {
          std::fprintf(stderr, "cocaine: cannot identify 68k Standard File directory (%d)\n",
                       folder_error);
          return false;
        }
        dialog.folder.assign(folder_name.begin() + 1, folder_name.begin() + 1 + folder_name[0]);
        for (int index = 1; index <= 32767; ++index) {
          std::vector<u8> block, name;
          int16_t error;
          if (!standard_file_catalog(volume, directory, (int16_t)index, {}, block, name, error))
            return false;
          if (error == -43) break;
          if (error || name[0] > 63) {
            std::fprintf(stderr, "cocaine: cannot enumerate 68k Standard File directory (%d)\n", error);
            return false;
          }
          if (index == 32767) {
            std::fprintf(stderr, "cocaine: 68k Standard File directory is too large\n");
            return false;
          }
          const bool folder = (block[30] & 0x10) != 0;
          const u32 type = file_long(block, 32);
          if ((file_word(block, 40) & 0x4000) ||
              (!save && !folder && count != -1 &&
               std::find(types.begin(), types.end(), type) == types.end())) continue;
          if (filter && !folder) {
            bool excluded;
            if (!standard_file_filter(filter, sp, block, name, excluded)) return false;
            if (excluded) continue;
          }
          StandardFileEntry entry{std::string(name.begin() + 1, name.begin() + 1 + name[0]),
                                  file_long(block, 48), folder};
          dialog.entries.push_back(std::string(folder ? "+" : " ") + entry.name);
          entries.push_back(std::move(entry));
        }
      }
      if (!present_dialog()) return false;
      const int32_t selection = dialog.selection;
      if (native_dialog && selection) {
        volume = dialog.volume;
        directory = dialog.directory;
      }
      standard_file_volume = volume;
      standard_file_directory = directory;
      if (!selection) break;
      if (native_dialog && !save) {
        std::vector<u8> block, name;
        int16_t error;
        if (!standard_file_catalog(volume, directory, 0, dialog.name, block, name, error))
          return false;
        if (error || (block[30] & 0x10)) {
          dialog.error = "The Classic File Manager cannot open this file.";
          continue;
        }
        entries.push_back({dialog.name, file_long(block, 48), false});
      }
      if (selection == -3) {
        ClassicFCBInfo application;
        if (!filesystem->get_application_fcb(false, application) || application.error) {
          std::fprintf(stderr, "cocaine: cannot find 68k application folder (%d)\n",
                       application.error);
          return false;
        }
        volume = application.volume_reference;
        directory = (u32)application.fields[26] << 24 | (u32)application.fields[27] << 16 |
                    (u32)application.fields[28] << 8 | application.fields[29];
        continue;
      }
      if (selection == -2) {
        std::vector<ClassicFileArgument> args(5);
        args[0].value = (u32)(int32_t)-32768;
        args[1].value = 0x646f6373;
        args[2].value = 0;
        args[3].pointer = args[3].output = true; args[3].bytes.resize(2);
        args[4].pointer = args[4].output = true; args[4].bytes.resize(4);
        u32 result;
        if (!filesystem->call_file_manager("FindFolder", args, result)) return false;
        if ((int16_t)result) {
          std::fprintf(stderr, "cocaine: cannot find Classic documents folder (%d)\n", (int16_t)result);
          continue;
        }
        volume = (int16_t)file_word(args[3].bytes, 0);
        directory = file_long(args[4].bytes, 0);
        continue;
      }
      if (selection == -1) {
        if (directory == 2) continue;
        std::vector<u8> block, name;
        int16_t error;
        if (!standard_file_catalog(volume, directory, -1, {}, block, name, error)) return false;
        if (error || !(block[30] & 0x10)) {
          std::fprintf(stderr, "cocaine: cannot find 68k Standard File parent (%d)\n", error);
          return false;
        }
        directory = file_long(block, 100);
        continue;
      }
      const int32_t row = save ? selection - 2 : selection - 1;
      if ((!save || selection >= 2) && row >= 0 && (size_t)row < entries.size()) {
        const auto& entry = entries[(size_t)row];
        std::vector<u8> block, name;
        int16_t error;
        if (!standard_file_catalog(volume, directory, 0, entry.name, block, name, error)) return false;
        if (error || file_long(block, 48) != entry.node ||
            ((block[30] & 0x10) != 0) != entry.folder) {
          if (native_dialog) dialog.error = "The selected file is no longer available.";
          continue;
        }
        const u32 current_type = file_long(block, 32);
        if ((file_word(block, 40) & 0x4000) ||
            (!entry.folder && count != -1 &&
             std::find(types.begin(), types.end(), current_type) == types.end())) {
          if (native_dialog) dialog.error = "This file is not a supported type for the Classic application.";
          continue;
        }
        if (filter && !entry.folder) {
          bool excluded;
          if (!standard_file_filter(filter, sp, block, name, excluded)) return false;
          if (excluded) {
            if (native_dialog) dialog.error = "The Classic application cannot open this file.";
            continue;
          }
        }
        if (entry.folder) {
          directory = entry.node;
          continue;
        }
        if (save) continue;
        dialog.name = entry.name;
        w32(reply + 2, current_type);
      } else if (save && selection == 1) {
        if (dialog.name.empty() || dialog.name.size() > 31 ||
            dialog.name.find(':') != std::string::npos) continue;
        std::vector<u8> block, name;
        int16_t error;
        if (!standard_file_catalog(volume, directory, 0, dialog.name, block, name, error)) return false;
        if (!error) {
          if (block[30] & 0x10) continue;
          if (!native_dialog) {
            dialog.confirm_replace = true;
            if (!present_dialog()) return false;
            dialog.confirm_replace = false;
            if (!dialog.selection) continue;
          }
          if (modern) w8(reply + 1, 1);
        } else if (error != -43) {
          std::fprintf(stderr, "cocaine: cannot inspect 68k save destination (%d)\n", error);
          return false;
        }
      } else {
        std::fprintf(stderr, "cocaine: invalid 68k Standard File selection %d\n", selection);
        return false;
      }
      if (modern) {
        w16(reply + 6, (u16)volume);
        w32(reply + 8, directory);
        w8(reply + 12, (u8)dialog.name.size());
        for (size_t i = 0; i < dialog.name.size(); ++i) w8(reply + 13 + i, dialog.name[i]);
      } else {
        int16_t wd, error;
        if (!allocate_working_directory(volume, directory, 0, wd, error)) return false;
        if (error) {
          std::fprintf(stderr, "cocaine: cannot allocate 68k Standard File working directory (%d)\n",
                       error);
          return false;
        }
        w16(reply + 6, (u16)wd);
        w8(reply + 10, (u8)dialog.name.size());
        for (size_t i = 0; i < dialog.name.size(); ++i) w8(reply + 11 + i, dialog.name[i]);
      }
      w8(reply, 1);
      break;
    }
    m68k_set_reg(M68K_REG_SP, sp + stack_size);
    return true;
  }

  // Resolve a directory using Leopard's own catalog, never host paths.
  bool resolve_working_directory(int16_t volume, u32 directory, u32 name,
                                 int16_t& resolved_volume, u32& resolved_directory,
                                 int16_t& error) {
    if (const auto* wd = working_directory(volume)) {
      volume = wd->volume;
      if (!directory) directory = wd->directory;
    }
    if (!name && !directory) {
      if (!volume) {
        ClassicVolumeInfo current;
        if (!filesystem->get_volume(true, false, current)) return false;
        error = current.error;
        if (!error) {
          resolved_volume = current.volume_reference;
          resolved_directory = current.directory_id;
        }
        return true;
      }
      directory = 2;
    }
    if (!name && directory == 2) {
      if (!volume) {
        ClassicVolumeInfo current;
        if (!filesystem->get_volume(true, false, current)) return false;
        error = current.error;
        if (error) return true;
        volume = current.volume_reference;
      }
      ClassicFileArgument check;
      check.pointer = check.output = true;
      check.bytes.resize(122);
      file_word(check.bytes, 22, (u16)volume);
      u32 result;
      if (!filesystem->call_file_manager("PBHGetVInfoSync", std::span(&check, 1), result))
        return false;
      error = (int16_t)result;
      if (!error) {
        resolved_volume = (int16_t)file_word(check.bytes, 22);
        resolved_directory = 2;
      }
      return true;
    }
    std::vector<ClassicFileArgument> args(4);
    args[0].value = (u32)(int32_t)volume;
    args[1].value = directory;
    if (name) {
      args[2].pointer = true;
      if (!read_pascal_string(name, args[2].bytes)) {
        std::fprintf(stderr, "cocaine: invalid 68k PBOpenWD name\n");
        return false;
      }
    }
    args[3].pointer = args[3].output = true;
    args[3].bytes.resize(70);
    u32 result;
    if (!filesystem->call_file_manager("FSMakeFSSpec", args, result)) return false;
    error = (int16_t)result;
    if (error) return true;
    const auto& spec = args[3].bytes;
    if (spec.size() != 70 || spec[6] > 63) return false;
    std::vector<ClassicFileArgument> cat(2);
    cat[0].pointer = cat[0].output = true;
    cat[0].bytes.resize(108);
    file_word(cat[0].bytes, 22, file_word(spec, 0));
    file_long(cat[0].bytes, 48, file_long(spec, 2));
    cat[1].pointer = cat[1].output = true;
    cat[1].bytes.assign(256, 0);
    std::copy_n(spec.begin() + 6, 1 + spec[6], cat[1].bytes.begin());
    cat[0].links.emplace_back(18, 1);
    if (!filesystem->call_file_manager("PBGetCatInfoSync", cat, result)) return false;
    error = (int16_t)result;
    if (error == -43 && file_long(spec, 2) == 2) {
      std::vector<ClassicFileArgument> volume_info(2);
      volume_info[0].pointer = volume_info[0].output = true;
      volume_info[0].bytes.resize(122);
      file_word(volume_info[0].bytes, 22, file_word(spec, 0));
      volume_info[0].links.emplace_back(18, 1);
      volume_info[1].pointer = volume_info[1].output = true;
      volume_info[1].bytes.resize(32);
      if (!filesystem->call_file_manager("PBHGetVInfoSync", volume_info, result)) return false;
      const auto& volume_name = volume_info[1].bytes;
      if (!(int16_t)result && volume_name[0] <= 31 && spec[6] == volume_name[0] &&
          std::equal(volume_name.begin(), volume_name.begin() + 1 + volume_name[0],
                     spec.begin() + 6)) {
        resolved_volume = (int16_t)file_word(spec, 0);
        resolved_directory = 2;
        error = 0;
        return true;
      }
    }
    if (!error && !(cat[0].bytes[30] & 0x10)) error = -43;
    if (!error) {
      resolved_volume = (int16_t)file_word(spec, 0);
      resolved_directory = file_long(cat[0].bytes, 48);
    }
    return true;
  }

  bool working_directory_trap(u16 selector, u32 pb, int16_t& error) {
    const u32 size = selector == 2 ? 24 : 52;
    if ((pb & 1) || pb < 0x1000 || !valid(pb, size) || !filesystem) {
      std::fprintf(stderr, "cocaine: invalid 68k working-directory block or missing filesystem\n");
      return false;
    }
    const int16_t reference = (int16_t)r16(pb + 22);
    const auto finish = [&](int16_t value) {
      error = value;
      w16(pb + 16, (u16)value);
      return true;
    };
    if (selector == 1) {
      const u32 name = r32(pb + 18);
      int16_t volume = 0;
      u32 directory = 0;
      if (!resolve_working_directory(reference, r32(pb + 48), name, volume, directory, error))
        return false;
      if (error) return finish(error);
      const u32 process = r32(pb + 28);
      int16_t assigned = 0;
      if (!allocate_working_directory(volume, directory, process, assigned, error)) return false;
      if (!error) w16(pb + 22, (u16)assigned);
      return finish(error);
    }
    if (selector == 2) {
      for (auto it = working_directories.begin(); it != working_directories.end(); ++it)
        if (it->reference == reference) {
          working_directories.erase(it);
          if (default_working_directory == reference) default_working_directory = 0;
          return finish(0);
        }
      ClassicFileArgument check;
      check.pointer = check.output = true;
      check.bytes.resize(122);
      file_word(check.bytes, 22, (u16)reference);
      u32 result;
      if (!filesystem->call_file_manager("PBHGetVInfoSync", std::span(&check, 1), result))
        return false;
      return finish((int16_t)result ? -51 : 0);
    }
    const u32 name = r32(pb + 18);
    if (name && (name < 0x1000 || !valid(name, 32) ||
                 (name < pb + size && (u64)name + 32 > pb))) {
      std::fprintf(stderr, "cocaine: invalid 68k PBGetWDInfo volume-name buffer\n");
      return false;
    }
    const int16_t index = (int16_t)r16(pb + 26);
    WorkingDirectory selected{};
    if (index > 0) {
      int remaining = index;
      const auto* filter = working_directory(reference);
      int16_t volume = filter ? filter->volume : reference;
      if (reference && !filter) {
        ClassicFileArgument check;
        check.pointer = check.output = true;
        check.bytes.resize(122);
        file_word(check.bytes, 22, (u16)reference);
        u32 result;
        if (!filesystem->call_file_manager("PBHGetVInfoSync", std::span(&check, 1), result))
          return false;
        if ((int16_t)result) return finish(-35);
        volume = (int16_t)file_word(check.bytes, 22);
      }
      for (const auto& entry : working_directories)
        if ((!reference || entry.volume == volume) && --remaining == 0) {
          selected = entry;
          break;
        }
      if (!selected.reference) return finish(-51);
    } else if (index < 0) {
      return finish(-50);
    } else if (const auto* entry = working_directory(reference)) {
      selected = *entry;
    } else if (!reference) {
      ClassicVolumeInfo current;
      if (!filesystem->get_volume(true, false, current)) return false;
      if (current.error) return finish(current.error);
      selected = {0, current.volume_reference, current.directory_id, current.process_id};
      if (const auto* current_wd = working_directory(default_working_directory))
        selected.process = current_wd->process;
    } else {
      selected = {reference, reference, 2, 0};
    }
    std::vector<ClassicFileArgument> args(name ? 2 : 1);
    args[0].pointer = args[0].output = true;
    args[0].bytes.resize(122);
    file_word(args[0].bytes, 22, (u16)selected.volume);
    if (name) {
      args[1].pointer = args[1].output = true;
      args[1].bytes.resize(32);
      args[0].links.emplace_back(18, 1);
    }
    u32 result;
    if (!filesystem->call_file_manager("PBHGetVInfoSync", args, result)) return false;
    if ((int16_t)result) return finish(-35);
    if (name) {
      if (args[1].bytes[0] > 31) return false;
      if (!copy_to_guest(name, std::span(args[1].bytes.data(), 1 + args[1].bytes[0]))) return false;
    }
    if (index || !working_directory(reference)) {
      w16(pb + 22, file_word(args[0].bytes, 22));
      selected.volume = (int16_t)file_word(args[0].bytes, 22);
    }
    w32(pb + 28, selected.process);
    w16(pb + 32, (u16)selected.volume);
    w32(pb + 48, selected.directory);
    return finish(0);
  }

  bool default_directory_name(std::array<u8, 32>& name, int16_t& error) {
    ClassicVolumeInfo current;
    if (!filesystem->get_volume(true, false, current)) return false;
    error = current.error;
    if (error) return true;
    std::vector<ClassicFileArgument> args(2);
    args[0].pointer = args[0].output = true;
    args[0].bytes.resize(108);
    file_word(args[0].bytes, 22, (u16)current.volume_reference);
    file_word(args[0].bytes, 28, (u16)-1);
    file_long(args[0].bytes, 48, current.directory_id);
    args[0].links.emplace_back(18, 1);
    args[1].pointer = args[1].output = true;
    args[1].bytes.resize(256);
    u32 result;
    if (!filesystem->call_file_manager("PBGetCatInfoSync", args, result)) return false;
    error = (int16_t)result;
    if (error) return true;
    if (args[1].bytes[0] > 31) return false;
    std::copy_n(args[1].bytes.begin(), 1 + args[1].bytes[0], name.begin());
    return true;
  }

  bool resource_reference_in_use(u16 reference) const {
    if (reference == kApplicationResourceFile) return true;
    for (const auto& file : resource_files)
      if (file.reference == reference) return true;
    return false;
  }

  std::optional<int16_t> leopard_file(int16_t reference) const {
    for (const auto& [classic, leopard] : open_files)
      if (classic == reference) return leopard;
    return std::nullopt;
  }

  // Leopard's refnums are small and overlap the resource maps' own, so each
  // open Leopard file gets a 68k refnum of its own.
  std::optional<int16_t> add_open_file(int16_t leopard) {
    for (u32 i = 0; i < kFileReferenceLimit - kFileReferenceStart; ++i) {
      const int16_t candidate = (int16_t)(kFileReferenceStart +
          (next_file_reference - kFileReferenceStart + i) % (kFileReferenceLimit - kFileReferenceStart));
      if (leopard_file(candidate) || resource_reference_in_use((u16)candidate)) continue;
      open_files.emplace_back(candidate, leopard);
      next_file_reference = (u32)candidate + 1;
      return candidate;
    }
    return std::nullopt;
  }

  void remove_open_file(int16_t reference) {
    open_files.erase(std::remove_if(open_files.begin(), open_files.end(),
                     [&](const auto& file) { return file.first == reference; }), open_files.end());
  }

  bool close_leopard_file(int16_t leopard) {
    ClassicFileArgument block;
    block.pointer = block.output = true;
    block.bytes.assign(50, 0);
    block.bytes[24] = (u8)((u16)leopard >> 8);
    block.bytes[25] = (u8)leopard;
    uint32_t result;
    return filesystem->call_file_manager("PBCloseSync", std::span(&block, 1), result);
  }

  // Runs a parameter-block call on Leopard's File Manager with the block's
  // pointers replaced by copies and its refnums translated. Returns false
  // only when the call can't be made; Leopard's result is in `error`.
  bool forward_file_block(const char* routine, u32 pb, u32 size, unsigned flags, int16_t& error) {
    const u32 guest_size = flags & kFileShortSetVolume ? 24 :
                           flags & kFileShortVolumeInfo ? 64 : size;
    if ((pb & 1) || pb < 0x1000 || !valid(pb, guest_size)) {
      std::fprintf(stderr, "cocaine: invalid 68k %s parameter block\n", routine);
      return false;
    }
    if (!filesystem) {
      std::fprintf(stderr, "cocaine: 68k %s requires the Leopard filesystem bridge\n", routine);
      return false;
    }
    std::vector<u8> original(size);
    copy_from_guest(pb, std::span(original.data(), guest_size));
    std::vector<ClassicFileArgument> arguments(1);
    arguments.reserve(5);  // `block` must stay valid as arguments are linked
    arguments[0].pointer = arguments[0].output = true;
    arguments[0].bytes = original;
    auto& block = arguments[0].bytes;
    std::fill_n(block.begin(), 16, 0);
    const auto link = [&](u32 offset, ClassicFileArgument argument) {
      arguments.push_back(std::move(argument));
      arguments[0].links.emplace_back(offset, arguments.size() - 1);
      return arguments.size() - 1;
    };
    const auto field32 = [&](u32 offset) { return r32(pb + offset); };
    size_t name = 0, new_name = 0, spec = 0, buffer = 0;
    if ((flags & kFileName) && field32(18)) {
      ClassicFileArgument argument;
      argument.pointer = argument.output = true;
      const bool volume_name = !std::strcmp(routine, "PBHGetVInfoSync") ||
                               !std::strcmp(routine, "PBGetFCBInfoSync");
      const bool output_only = volume_name &&
          (std::strcmp(routine, "PBHGetVInfoSync") || (int16_t)r16(pb + 28) >= 0);
      if (volume_name) {
        const u32 address = field32(18);
        if (address < 0x1000 || !valid(address, 32) ||
            (address < pb + guest_size && (u64)address + 32 > pb) ||
            (!output_only && r8(address) > 31)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s name buffer\n", routine);
          return false;
        }
        argument.bytes.resize(32);
        if (!output_only && !copy_from_guest(address, argument.bytes)) return false;
      } else if (!read_pascal_string(field32(18), argument.bytes)) {
        std::fprintf(stderr, "cocaine: invalid 68k %s name\n", routine);
        return false;
      }
      name = link(18, std::move(argument));
    } else {
      std::fill_n(block.begin() + 18, 4, 0);
    }
    bool named_volume = false;
    if ((flags & kFileShortSetVolume) && name) {
      auto& bytes = arguments[name].bytes;
      const size_t length = bytes[0];
      if (!length || length > 31 ||
          std::find(bytes.begin() + 1, bytes.begin() + length + 1, ':') != bytes.begin() + length + 1) {
        error = -37;
        w16(pb + 16, (u16)error);
        return true;
      }
      bytes[0] = (u8)(length + 1);
      bytes[length + 1] = ':';
      arguments[name].output = false;
      named_volume = true;
    }
    if ((flags & kFileNewName) && field32(28)) {
      ClassicFileArgument argument;
      argument.pointer = true;
      if (!read_pascal_string(field32(28), argument.bytes)) {
        std::fprintf(stderr, "cocaine: invalid 68k %s new name\n", routine);
        return false;
      }
      new_name = link(28, std::move(argument));
    }
    if ((flags & kFileSpec) && field32(28)) {
      if (field32(28) < 0x1000 || !valid(field32(28), 70)) {
        std::fprintf(stderr, "cocaine: invalid 68k %s file specification\n", routine);
        return false;
      }
      ClassicFileArgument argument;
      argument.pointer = argument.output = true;
      argument.bytes.resize(70);
      spec = link(28, std::move(argument));
    }
    if (flags & (kFileWriteBuffer | kFileReadBuffer)) {
      const u32 address = field32(32), count = field32(36);
      if (address) {
        if (address < 0x1000 || count > 0x08000000 || !valid(address, count)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s buffer\n", routine);
          return false;
        }
        ClassicFileArgument argument;
        argument.pointer = true;
        argument.output = (flags & kFileReadBuffer) != 0;
        argument.bytes.resize(count);
        if (flags & kFileWriteBuffer) copy_from_guest(address, argument.bytes);
        buffer = link(32, std::move(argument));
      }
    }
    const int16_t classic = (int16_t)r16(pb + 24);
    if (flags & (kFileReference | kFileCloses)) {
      const auto leopard = leopard_file(classic);
      if (!leopard) {
        error = -51;
        w16(pb + 16, (u16)error);
        return true;
      }
      block[24] = (u8)((u16)*leopard >> 8);
      block[25] = (u8)*leopard;
    }
    if (flags & kFileNoDirectory) std::fill_n(block.begin() + 48, 4, 0);
    const int16_t volume_reference = (int16_t)file_word(block, 22);
    const auto* wd = (flags & kFileName) ? working_directory(volume_reference) : nullptr;
    if (wd) {
      file_word(block, 22, (u16)wd->volume);
      if (!named_volume && (flags & kFileDirectory) &&
          ((flags & kFileSetVolume) || !file_long(block, 48)))
        file_long(block, 48, wd->directory);
      if (!std::strcmp(routine, "PBCatMoveSync") && !file_long(block, 36))
        file_long(block, 36, wd->directory);
    }
    if (named_volume || (!wd && (flags & kFileShortSetVolume))) {
      file_long(block, 48, 2);
    }
    uint32_t result;
    if (!filesystem->call_file_manager(routine, arguments, result)) return false;
    error = (int16_t)result;
    const bool volume_info = !std::strcmp(routine, "PBHGetVInfoSync") ||
                             !std::strcmp(routine, "PBGetVInfoSync");
    const int16_t volume_index = volume_info ? (int16_t)file_word(original, 28) : 1;
    u32 volume_directory = 0;
    int16_t directory_volume = 0;
    if (!error && wd && volume_info &&
        (volume_index == 0 || (volume_index < 0 && !file_long(original, 18)))) {
      volume_directory = wd->directory;
      directory_volume = wd->volume;
    } else if (!error && volume_info && !volume_reference &&
               (volume_index == 0 || (volume_index < 0 && !file_long(original, 18)))) {
      ClassicVolumeInfo current;
      if (!filesystem->get_volume(true, false, current)) return false;
      error = current.error;
      if (!error && current.directory_id != 2) {
        volume_directory = current.directory_id;
        directory_volume = current.volume_reference;
      }
    }
    if (!error && volume_directory) {
      ClassicFileArgument catalog;
      catalog.pointer = catalog.output = true;
      catalog.bytes.resize(108);
      file_word(catalog.bytes, 22, (u16)directory_volume);
      file_word(catalog.bytes, 28, (u16)-1);
      file_long(catalog.bytes, 48, volume_directory);
      if (!filesystem->call_file_manager("PBGetCatInfoSync", std::span(&catalog, 1), result))
        return false;
      error = (int16_t)result;
      if (!error) file_word(block, 40, file_word(catalog.bytes, 52));
    }
    if (wd) {
      if (!volume_info || error) file_word(block, 22, (u16)volume_reference);
      if ((flags & kFileDirectory) && !(flags & kFileNumber) &&
          std::strcmp(routine, "PBGetCatInfoSync") != 0 &&
          std::strcmp(routine, "PBDirCreateSync") != 0)
        std::copy_n(original.begin() + 48, 4, block.begin() + 48);
      if (!std::strcmp(routine, "PBCatMoveSync"))
        std::copy_n(original.begin() + 36, 4, block.begin() + 36);
    }
    std::copy_n(original.begin(), 16, block.begin());
    if (!(flags & kFileName) || (!original[18] && !original[19] && !original[20] && !original[21]))
      std::copy_n(original.begin() + 18, 4, block.begin() + 18);
    if ((flags & kFileNoDirectory) && !(flags & kFileNumber))
      std::copy_n(original.begin() + 48, 4, block.begin() + 48);
    if (flags & (kFileReference | kFileCloses)) {
      block[24] = original[24];
      block[25] = original[25];
      if ((flags & kFileCloses) && (!error || error == -51)) remove_open_file(classic);
    }
    if ((flags & kFileOpens) && !error) {
      const int16_t leopard = (int16_t)(block[24] << 8 | block[25]);
      const auto reference = add_open_file(leopard);
      if (!reference) {
        if (!close_leopard_file(leopard)) return false;
        error = -42;
      } else {
        block[24] = (u8)((u16)*reference >> 8);
        block[25] = (u8)*reference;
      }
    }
    block[16] = (u8)((u16)error >> 8);
    block[17] = (u8)error;
    copy_to_guest(pb, std::span(block.data(), guest_size));
    if (name && !named_volume) {
      const auto& bytes = arguments[name].bytes;
      if (bytes.empty() || (size_t)bytes[0] >= bytes.size()) return false;
      if (!copy_to_guest(original[18] << 24 | original[19] << 16 | original[20] << 8 | original[21],
                         std::span(bytes.data(), 1u + bytes[0]))) return false;
    }
    if (spec && !copy_to_guest(field32(28), arguments[spec].bytes)) return false;
    if (buffer && (flags & kFileReadBuffer)) {
      const u32 count = std::min(field32(36), field32(40));
      if (!copy_to_guest(field32(32), std::span(arguments[buffer].bytes.data(), count))) return false;
    }
    (void)new_name;
    return true;
  }

  // The parameter-block traps: `number` is the trap's low byte (0x60 is
  // HFSDispatch, with `selector` from D0).
  bool file_manager_trap(u8 number, bool hfs, u16 selector, u32 pb, int16_t& error) {
    struct Call { const char* routine; u32 size; unsigned flags; };
    const unsigned dir = hfs ? 0 : kFileNoDirectory;
    Call call{};
    switch (number) {
      case 0x17: {
        if ((pb & 1) || pb < 0x1000 || !valid(pb, 24) || !filesystem) {
          std::fprintf(stderr, "cocaine: invalid 68k Eject parameter block or filesystem bridge\n");
          return false;
        }
        std::vector<ClassicFileArgument> args(1);
        args[0].pointer = args[0].output = true;
        args[0].bytes.resize(122);
        const u32 name = r32(pb + 18);
        int16_t volume = (int16_t)r16(pb + 22);
        if (const auto* wd = working_directory(volume)) volume = wd->volume;
        file_word(args[0].bytes, 22, (u16)volume);
        if (name) {
          ClassicFileArgument input;
          input.pointer = input.output = true;
          if (!read_pascal_string(name, input.bytes)) {
            std::fprintf(stderr, "cocaine: invalid 68k Eject volume name\n");
            return false;
          }
          input.bytes.resize(std::max<size_t>(32, input.bytes.size()));
          args[0].links.emplace_back(18, 1);
          args.push_back(std::move(input));
          file_word(args[0].bytes, 28, (u16)-1);
        }
        uint32_t result;
        error = filesystem->call_file_manager("PBHGetVInfoSync", args, result)
            ? (int16_t)result : -36; // ioErr
        // Host-backed volumes remain mounted; never forward a destructive eject.
        if (!error) error = -47; // fBsyErr
        w16(pb + 16, (u16)error);
        return true;
      }
      case 0x00: call = {"PBHOpenSync", 80, kFileName | kFileOpens | kFileDirectory | dir}; break;
      case 0x01: call = {"PBCloseSync", 50, kFileCloses}; break;
      case 0x02: call = {"PBReadSync", 50, kFileReference | kFileReadBuffer}; break;
      case 0x03: call = {"PBWriteSync", 50, kFileReference | kFileWriteBuffer}; break;
      case 0x07: call = {"PBHGetVInfoSync", 122,
                         kFileName | (hfs ? 0u : kFileShortVolumeInfo)}; break;
      case 0x08: call = {"PBHCreateSync", 80, kFileName | kFileDirectory | dir}; break;
      case 0x09: call = {"PBHDeleteSync", 80, kFileName | kFileDirectory | dir}; break;
      case 0x0a: call = {"PBHOpenRFSync", 80, kFileName | kFileOpens | kFileDirectory | dir}; break;
      case 0x0b: call = {"PBHRenameSync", 80, kFileName | kFileNewName | kFileDirectory | dir}; break;
      case 0x0c: call = {"PBHGetFInfoSync", 80, kFileName | kFileDirectory | dir | kFileNumber}; break;
      case 0x0d: call = {"PBHSetFInfoSync", 80, kFileName | kFileDirectory | dir}; break;
      case 0x10: call = {"PBAllocateSync", 50, kFileReference}; break;
      case 0x11: call = {"PBGetEOFSync", 50, kFileReference}; break;
      case 0x12: call = {"PBSetEOFSync", 50, kFileReference}; break;
      case 0x13: call = {"PBFlushVolSync", 50, kFileName}; break;
      case 0x15: call = {"PBHSetVolSync", 52, kFileName | kFileDirectory | kFileSetVolume | dir |
                                         (hfs ? 0u : kFileShortSetVolume)}; break;
      case 0x18: call = {"PBGetFPosSync", 50, kFileReference}; break;
      case 0x41: call = {"PBHSetFLockSync", 80, kFileName | kFileDirectory | dir}; break;
      case 0x42: call = {"PBHRstFLockSync", 80, kFileName | kFileDirectory | dir}; break;
      case 0x44: call = {"PBSetFPosSync", 50, kFileReference}; break;
      case 0x45: call = {"PBFlushFileSync", 50, kFileReference}; break;
      case 0x60:
        switch (selector) {
          case 0x01: case 0x02: case 0x07:
            return working_directory_trap(selector, pb, error);
          case 0x05: call = {"PBCatMoveSync", 52, kFileName | kFileNewName | kFileDirectory}; break;
          case 0x06: call = {"PBDirCreateSync", 80, kFileName | kFileDirectory}; break;
          case 0x09: call = {"PBGetCatInfoSync", 108, kFileName | kFileDirectory}; break;
          case 0x0a: call = {"PBSetCatInfoSync", 108, kFileName | kFileDirectory}; break;
          case 0x1a: call = {"PBHOpenDFSync", 80, kFileName | kFileOpens | kFileDirectory | dir}; break;
          case 0x1b: call = {"PBMakeFSSpecSync", 80, kFileName | kFileSpec | kFileDirectory}; break;
          case 0x30: call = {"PBHGetVolParmsSync", 50, kFileName | kFileReadBuffer}; break;
          case 0x38: call = {"PBHOpenDenySync", 80, kFileName | kFileOpens | kFileDirectory}; break;
          case 0x39: call = {"PBHOpenRFDenySync", 80, kFileName | kFileOpens | kFileDirectory}; break;
          default:
            std::fprintf(stderr, "cocaine: unsupported 68k HFSDispatch selector 0x%04x\n", selector);
            return false;
        }
        break;
      default:
        std::fprintf(stderr, "cocaine: unsupported 68k File Manager trap 0x%02x\n", number);
        return false;
    }
    if (!forward_file_block(call.routine, pb, call.size, call.flags, error)) return false;
    if (number == 0x15 && !error) {
      const bool named_volume = !hfs && r32(pb + 18);
      const auto* wd = named_volume ? nullptr : working_directory((int16_t)r16(pb + 22));
      if (wd && hfs && r32(pb + 18)) {
        ClassicVolumeInfo current;
        if (!filesystem->get_volume(true, false, current)) return false;
        if (current.error) return false;
        if (current.volume_reference != wd->volume) wd = nullptr;
      }
      default_working_directory = wd ? wd->reference : 0;
      default_was_setvol = !hfs;
    }
    return true;
  }

  // HighLevelFSDispatch (FSSpec calls, Pascal arguments on the stack) and
  // FindFolder. `pop` is the bytes of arguments to remove.
  bool high_level_file_trap(bool find_folder, u16 selector, u32 sp, u32& pop) {
    if (!filesystem) {
      std::fprintf(stderr, "cocaine: 68k FSSpec calls require the Leopard filesystem bridge\n");
      return false;
    }
    std::vector<ClassicFileArgument> arguments;
    std::vector<std::pair<size_t, u32>> outputs;
    bool bad = false;
    const auto stack16 = [&](u32 offset) { return r16(sp + offset); };
    const auto stack32 = [&](u32 offset) { return r32(sp + offset); };
    const auto value = [&](u32 bits) {
      arguments.emplace_back();
      arguments.back().value = bits;
    };
    const auto input = [&](u32 address, size_t size) {
      arguments.emplace_back();
      auto& argument = arguments.back();
      argument.pointer = true;
      argument.bytes.resize(size);
      if (address < 0x1000 || !copy_from_guest(address, argument.bytes)) bad = true;
    };
    const auto output = [&](u32 address, size_t size) {
      arguments.emplace_back();
      auto& argument = arguments.back();
      argument.pointer = argument.output = true;
      argument.bytes.resize(size);
      if (address < 0x1000 || !valid(address, size)) bad = true;
      outputs.emplace_back(arguments.size() - 1, address);
    };
    const auto pascal_string = [&](u32 address) {
      if (!address) return value(0);
      arguments.emplace_back();
      arguments.back().pointer = true;
      if (!read_pascal_string(address, arguments.back().bytes)) bad = true;
    };
    const auto byte_value = [&](u32 offset) { return (u32)(int32_t)(int8_t)(stack16(offset) >> 8); };
    const char* routine = nullptr;
    u32 result_offset = 0;
    size_t reference_output = SIZE_MAX;
    if (find_folder) {
      if (selector != 0) {
        std::fprintf(stderr, "cocaine: unsupported 68k AliasDispatch selector 0x%04x\n", selector);
        return false;
      }
      routine = "FindFolder";
      pop = 16;
      if (!valid(sp, 18)) bad = true;
      else {
        value((u32)(int32_t)(int16_t)stack16(14));
        value(stack32(10));
        value(stack16(8) >> 8 ? 1 : 0);
        output(stack32(4), 2);
        output(stack32(0), 4);
      }
    } else {
      static constexpr struct { const char* routine; u32 pop; } kCalls[] = {
        {nullptr, 0}, {"FSMakeFSSpec", 14}, {"FSpOpenDF", 10}, {"FSpOpenRF", 10},
        {"FSpCreate", 14}, {"FSpDirCreate", 10}, {"FSpDelete", 4}, {"FSpGetFInfo", 8},
        {"FSpSetFInfo", 8}, {"FSpSetFLock", 4}, {"FSpRstFLock", 4}, {"FSpRename", 8},
        {"FSpCatMove", 8}, {"FSpOpenResFile", 6}, {"FSpCreateResFile", 14},
        {"FSpExchangeFiles", 8},
      };
      if (!selector || selector >= std::size(kCalls)) {
        std::fprintf(stderr, "cocaine: unsupported 68k HighLevelFSDispatch selector 0x%04x\n",
                     selector);
        return false;
      }
      routine = kCalls[selector].routine;
      pop = kCalls[selector].pop;
      if (!valid(sp, pop + 2)) {
        std::fprintf(stderr, "cocaine: invalid 68k %s stack\n", routine);
        return false;
      }
      result_offset = pop;
      switch (selector) {
        case 1:
          value((u32)(int32_t)(int16_t)stack16(12));
          value(stack32(8));
          pascal_string(stack32(4));
          output(stack32(0), 70);
          break;
        case 2: case 3:
          input(stack32(6), 70);
          value(byte_value(4));
          output(stack32(0), 2);
          reference_output = outputs.size() - 1;
          break;
        case 4: case 14:
          input(stack32(10), 70);
          value(stack32(6));
          value(stack32(2));
          value((u32)(int32_t)(int16_t)stack16(0));
          if (selector == 14) result_offset = 0;
          break;
        case 5:
          input(stack32(6), 70);
          value((u32)(int32_t)(int16_t)stack16(4));
          output(stack32(0), 4);
          break;
        case 6: case 9: case 10:
          input(stack32(0), 70);
          break;
        case 7:
          input(stack32(4), 70);
          output(stack32(0), 16);
          break;
        case 8:
          input(stack32(4), 70);
          input(stack32(0), 16);
          break;
        case 11:
          input(stack32(4), 70);
          pascal_string(stack32(0));
          break;
        case 12: case 15:
          input(stack32(4), 70);
          input(stack32(0), 70);
          break;
        case 13: {
          std::vector<u8> spec(70);
          if (stack32(2) < 0x1000 || !copy_from_guest(stack32(2), spec)) {
            std::fprintf(stderr, "cocaine: invalid 68k FSpOpenResFile specification\n");
            return false;
          }
          if (const auto* wd = working_directory((int16_t)file_word(spec, 0))) {
            file_word(spec, 0, (u16)wd->volume);
            if (!file_long(spec, 2)) file_long(spec, 2, wd->directory);
          }
          u16 reference;
          if (!open_resource_file_with([&](ClassicResourceFork& opened) {
                return filesystem->open_resource_fork_spec(spec, opened);
              }, reference)) return false;
          w16(sp + 6, reference);
          return true;
        }
      }
    }
    if (bad) {
      std::fprintf(stderr, "cocaine: invalid 68k %s argument\n", routine);
      return false;
    }
    if (find_folder) {
      if (const auto* wd = working_directory((int16_t)arguments[0].value))
        arguments[0].value = (u32)(int32_t)wd->volume;
    } else if (selector == 1) {
      if (const auto* wd = working_directory((int16_t)arguments[0].value)) {
        arguments[0].value = (u32)(int32_t)wd->volume;
        if (!arguments[1].value) arguments[1].value = wd->directory;
      }
    } else if (!find_folder && selector >= 2 && selector <= 15) {
      const auto translate_spec = [&](size_t index) {
        auto& spec = arguments[index].bytes;
        if (const auto* wd = working_directory((int16_t)file_word(spec, 0))) {
          file_word(spec, 0, (u16)wd->volume);
          if (!file_long(spec, 2)) file_long(spec, 2, wd->directory);
        }
      };
      translate_spec(0);
      if (selector == 12 || selector == 15) translate_spec(1);
    }
    if (!find_folder && selector == 14 && !arguments[0].bytes[6]) {
      w16(0xa60, (u16)-37);
      return true;
    }
    uint32_t result;
    if (!filesystem->call_file_manager(routine, arguments, result)) return false;
    int16_t error = (int16_t)result;
    if (!find_folder && selector == 14) {
      if (!filesystem->call_file_manager("ResError", {}, result)) return false;
      w16(0xa60, (u16)result);
      return true;
    }
    for (size_t i = 0; i < outputs.size(); ++i) {
      auto& bytes = arguments[outputs[i].first].bytes;
      if (i == reference_output) {
        if (error) {
          bytes.assign(2, 0);
        } else {
          const auto reference = add_open_file((int16_t)(bytes[0] << 8 | bytes[1]));
          if (!reference) {
            if (!close_leopard_file((int16_t)(bytes[0] << 8 | bytes[1]))) return false;
            error = -42;
            bytes.assign(2, 0);
          } else {
            bytes = {(u8)((u16)*reference >> 8), (u8)*reference};
          }
        }
      }
      copy_to_guest(outputs[i].second, bytes);
    }
    w16(sp + (find_folder ? 16 : result_offset), (u16)error);
    return true;
  }

  void close_open_files() {
    for (const auto& file : open_files)
      if (!close_leopard_file(file.second))
        std::fprintf(stderr, "cocaine: cannot close Classic file %d\n", file.first);
    open_files.clear();
  }

  bool read_resource(const ClassicResource& resource, u32 destination) {
    if (!valid(destination, resource.size)) return false;
    const int source = resource_source(resource).first;
    if (source < 0) return false;
    if (filesystem)
      return filesystem->read_resource(source, resource.offset,
                                       std::span<u8>(memory.data() + destination, resource.size));
    u32 done = 0;
    while (done < resource.size) {
      const ssize_t n = pread(source, memory.data() + destination + done, resource.size - done,
                              (off_t)(resource.offset + done));
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return false;
      done += (u32)n;
    }
    return true;
  }

  bool get_resource(const ClassicResource& resource, u32& handle,
                    std::span<const u8> contents = {}, bool system = false, bool load = true) {
    const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
    for (const auto& cached : system_dialog_resources)
      if (&cached.resource == &resource) {
        system = true;
        contents = cached.bytes;
        break;
      }
    auto existing = std::find_if(resource_handles.begin(), resource_handles.end(),
        [&resource](const LoadedResource& entry) { return entry.resource == &resource; });
    if (existing != resource_handles.end()) {
      handle = existing->handle;
      if (!existing->address && r32(handle)) {
        std::fprintf(stderr, "cocaine: invalid or relocated 68k resource handle 0x%08x\n", handle);
        return false;
      }
      if (existing->address || !load) return true;
      system = existing->system;
      if (system) contents = existing->backing;
    }
    if (load && (resource.attributes & 1)) {
      std::fprintf(stderr, "cocaine: compressed 68k resource 0x%08x ID %d is not supported\n",
                   resource.type, (int)(int16_t)resource.id);
      return false;
    }
    u32& next = resource.type == kCodeType ? next_code : next_resource;
    const u32 limit = resource.type == kCodeType ? kCodeLimit : kResourceLimit;
    auto& free_blocks = resource.type == kCodeType ? free_code : free_resources;
    const u64 allocation = ((u64)resource.size + 3) & ~3ull;
    const u64 size = load ? (allocation ? allocation : 4) : 0;
    if (load && resource.type != kCodeType &&
        !recover_heap(false, (u32)size, sp, existing == resource_handles.end() ? 0 : handle)) {
      std::fprintf(stderr, "cocaine: 68k resource memory exhausted\n");
      return false;
    }
    existing = std::find_if(resource_handles.begin(), resource_handles.end(),
        [&resource](const LoadedResource& entry) { return entry.resource == &resource; });
    size_t index = 0;
    while (index < free_blocks.size() && free_blocks[index].size < size) ++index;
    if (index == free_blocks.size() && size > limit - next) {
      std::fprintf(stderr, "cocaine: 68k resource memory exhausted\n");
      return false;
    }
    if (existing == resource_handles.end() &&
        free_handles.empty() && next_handle == reserved_handles_end && !more_masters()) {
      std::fprintf(stderr, "cocaine: 68k resource master pointers exhausted\n");
      return false;
    }
    const u32 address = !load ? 0 : index == free_blocks.size() ? next : free_blocks[index].address;
    if (load && resource.type != kCodeType &&
        pointer_allocation_overlaps(address, (u32)size, sp)) {
      std::fprintf(stderr, "cocaine: overlapping 68k resource allocation\n");
      return false;
    }
    if (system ? contents.size() != resource.size : load && !read_resource(resource, address)) {
      std::fprintf(stderr, "cocaine: cannot read 68k resource 0x%08x ID %d\n",
                   resource.type, (int)(int16_t)resource.id);
      return false;
    }
    if (system && load) std::copy(contents.begin(), contents.end(), memory.begin() + address);
    if (existing == resource_handles.end()) {
      if (free_handles.empty()) {
        handle = next_handle;
        next_handle += 4;
      } else {
        handle = free_handles.back();
        free_handles.pop_back();
      }
    }
    if (load) {
      if (index == free_blocks.size()) {
        next += (u32)size;
      } else {
        free_blocks[index].address += (u32)size;
        free_blocks[index].size -= (u32)size;
        if (!free_blocks[index].size) free_blocks.erase(free_blocks.begin() + index);
      }
    }
    if (existing != resource_handles.end()) {
      existing->address = address;
      existing->size = (u32)size;
      auto& state = handle_states[(handle - kHandleStart) / 4];
      state.address = address;
      state.logical_size = resource.size;
      w32(handle, address);
      return true;
    }
    register_handle(handle, address, load ? resource.size : 0,
                    (u8)(0x20 | (resource.attributes & 0x10 ? 0x80 : 0) |
                         (resource.attributes & 0x20 ? 0x40 : 0)));
    resource_handles.push_back({&resource, handle, address, (u32)size, system,
                                system ? std::vector<u8>(contents.begin(), contents.end())
                                       : std::vector<u8>{}});
    return true;
  }

  bool get_dialog_resource(u32 type, u16 id, u32& handle) {
    handle = 0;
    if (const auto* resource = find(type, id, true)) return get_resource(*resource, handle);
    if (!quickdraw) return true;
    std::vector<u8> bytes;
    bool found;
    if (!quickdraw->system_resource(type, (int16_t)id, bytes, found)) return false;
    if (!found) return true;
    system_dialog_resources.push_back({{id, 0, (u32)bytes.size(), 0, type}, std::move(bytes)});
    return get_resource(system_dialog_resources.back().resource, handle);
  }

  bool allocate_pixel_pattern(u32 sp, const ClassicPixelPattern& parts, u32& result) {
    result = 0;
    if (parts.record.size() != 28 || (!parts.map.empty() && parts.map.size() != 50)) {
      std::fprintf(stderr, "cocaine: invalid 68k pixel pattern components\n");
      return false;
    }
    const std::array<std::span<const u8>, 4> bytes{
        parts.record, parts.map, parts.pixels, parts.table};
    std::array<u32, 4> handles{};
    for (size_t i = 0; i < bytes.size(); ++i) {
      if (bytes[i].empty() && (i != 2 || parts.map.empty())) continue;
      const int error = new_handle((u32)bytes[i].size(), sp, false, handles[i]);
      if (error) {
        for (u32 handle : handles) if (handle) dispose_managed_handle(handle);
        w16(0x220, (u16)error);
        return true;
      }
      std::copy(bytes[i].begin(), bytes[i].end(), memory.begin() + r32(handles[i]));
    }
    const u32 pat = r32(handles[0]);
    w32(pat + 2, handles[1]); w32(pat + 6, handles[2]);
    w32(pat + 10, 0); w16(pat + 14, 0xffff); w32(pat + 16, 0);
    if (handles[1]) {
      const u32 map = r32(handles[1]);
      w32(map, 0); w32(map + 42, handles[3]); w32(map + 46, 0);
    }
    pixel_patterns.push_back(handles);
    result = handles[0];
    w16(0x220, 0);
    return true;
  }

  bool get_pixel_pattern(u32 sp, u16 id, u32& result) {
    result = 0;
    u32 source;
    if (!get_dialog_resource(0x70706174, id, source)) return false;
    if (!source) {
      w16(0xa60, (u16)-192);
      return true;
    }
    const auto& state = handle_states[(source - kHandleStart) / 4];
    if (r32(source) != state.address || !valid(state.address, state.logical_size)) {
      std::fprintf(stderr, "cocaine: invalid 68k pixel pattern resource handle\n");
      return false;
    }
    const std::vector<u8> contents(memory.begin() + state.address,
                                   memory.begin() + state.address + state.logical_size);
    classic_pixpat::Layout layout;
    if (!classic_pixpat::layout(contents, layout)) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k ppat resource ID %d\n",
                   (int)(int16_t)id);
      return false;
    }
    ClassicPixelPattern parts;
    parts.record.assign(contents.begin(), contents.begin() + 28);
    if (layout.map) {
      parts.map.assign(contents.begin() + layout.map, contents.begin() + layout.map + 50);
      parts.pixels.assign(contents.begin() + layout.data,
                          contents.begin() + layout.data + layout.pixels);
      if (layout.table_size)
        parts.table.assign(contents.begin() + layout.table,
                           contents.begin() + layout.table + layout.table_size);
    }
    if (!allocate_pixel_pattern(sp, parts, result)) return false;
    w16(0xa60, 0);
    return true;
  }

  bool replace_pixel_pattern(u32 sp, u32 target, const ClassicPixelPattern& parts) {
    auto old = std::find_if(pixel_patterns.begin(), pixel_patterns.end(),
        [target](const auto& pattern) { return pattern[0] == target; });
    const bool port_pattern = std::any_of(color_ports.begin(), color_ports.end(),
        [target](const ColorPort& port) {
          return std::find(port.handles.begin() + 4, port.handles.end(), target) !=
                 port.handles.end();
        });
    if ((old == pixel_patterns.end() && !port_pattern) || handle_size(target) != 28) {
      std::fprintf(stderr, "cocaine: invalid 68k destination pixel pattern\n");
      return false;
    }
    const auto previous = old == pixel_patterns.end()
        ? std::array<u32, 4>{target, 0, 0, 0} : *old;
    for (u32 part : previous) {
      if (part && handle_size(part) < 0) {
        std::fprintf(stderr, "cocaine: invalid 68k pixel pattern component handle\n");
        return false;
      }
    }
    const u32 record = r32(target);
    if (r32(record + 2) != previous[1] || r32(record + 6) != previous[2] ||
        r32(record + 10) || r32(record + 16) ||
        (previous[1] && r32(r32(previous[1]) + 42) != previous[3])) {
      std::fprintf(stderr, "cocaine: modified 68k destination pixel pattern handles\n");
      return false;
    }
    u32 replacement = 0;
    if (!allocate_pixel_pattern(sp, parts, replacement)) return false;
    if (!replacement) return true;
    const auto allocated = pixel_patterns.back();
    pixel_patterns.pop_back();
    std::copy_n(memory.begin() + r32(replacement), 28, memory.begin() + r32(target));
    old = std::find_if(pixel_patterns.begin(), pixel_patterns.end(),
        [target](const auto& pattern) { return pattern[0] == target; });
    if (old == pixel_patterns.end()) {
      pixel_patterns.push_back(allocated);
      old = pixel_patterns.end() - 1;
    }
    *old = allocated;
    (*old)[0] = target;
    for (size_t i = 1; i < previous.size(); ++i) {
      if (previous[i] && dispose_managed_handle(previous[i])) {
        std::fprintf(stderr, "cocaine: cannot dispose replaced 68k pixel pattern component\n");
        return false;
      }
    }
    if (dispose_managed_handle(replacement)) {
      std::fprintf(stderr, "cocaine: cannot dispose temporary 68k pixel pattern handle\n");
      return false;
    }
    return true;
  }

  bool copy_pixel_pattern(u32 sp, u32 source, u32 target) {
    std::vector<u8> bytes;
    if (!flatten_pixel_pattern(source, bytes)) return false;
    if (source == target) return true;
    ClassicPixelPattern parts;
    auto read = [&](u32 handle, std::vector<u8>& out, u32 minimum) {
      const int length = handle_size(handle);
      if (length < 0 || (u32)length < minimum || !valid(r32(handle), (u32)length)) {
        std::fprintf(stderr, "cocaine: invalid 68k source pixel pattern component\n");
        return false;
      }
      out.assign(memory.begin() + r32(handle), memory.begin() + r32(handle) + length);
      return true;
    };
    if (!read(source, parts.record, 28)) return false;
    parts.record.resize(28);
    const u32 record = r32(source);
    if (r16(record)) {
      const u32 map = r32(record + 2), pixels = r32(record + 6);
      if (!read(map, parts.map, 50) || !read(pixels, parts.pixels, 0)) return false;
      parts.map.resize(50);
      const u32 table = r32(r32(map) + 42);
      if (table && !read(table, parts.table, 8)) return false;
    }
    return replace_pixel_pattern(sp, target, parts);
  }

  bool pixel_pattern_part(u32 handle) const {
    return handle && std::any_of(pixel_patterns.begin(), pixel_patterns.end(),
        [handle](const auto& pattern) {
          return std::find(pattern.begin(), pattern.end(), handle) != pattern.end();
        });
  }

  bool flatten_pixel_pattern(u32 handle, std::vector<u8>& bytes) {
    auto append_handle = [&](u32 part, u32 minimum) {
      const int size = handle_size(part);
      if (size < 0 || (u32)size < minimum || !valid(r32(part), (u32)size)) return false;
      bytes.insert(bytes.end(), memory.begin() + r32(part), memory.begin() + r32(part) + size);
      return true;
    };
    if (!append_handle(handle, 28)) return false;
    bytes.resize(28);
    auto put32 = [&](size_t offset, u32 value) {
      bytes[offset] = value >> 24; bytes[offset + 1] = value >> 16;
      bytes[offset + 2] = value >> 8; bytes[offset + 3] = value;
    };
    const u32 pat = r32(handle);
    if (r16(pat) == 1 || r16(pat) == 2) {
      const u32 map_handle = r32(pat + 2), data_handle = r32(pat + 6);
      if (r16(pat) == 1 && handle_size(data_handle) == 0) {
        bytes[0] = bytes[1] = 0;
        return true;
      }
      if (!append_handle(map_handle, 50)) return false;
      bytes.resize(78);
      const u32 map = r32(map_handle), table_handle = r32(map + 42);
      put32(2, 28); put32(6, 78);
      if (!append_handle(data_handle, 1)) return false;
      const u32 table_offset = (u32)bytes.size();
      if (table_handle && !append_handle(table_handle, 8)) return false;
      put32(28 + 42, table_handle ? table_offset : 0);
    }
    classic_pixpat::Layout layout;
    if (!classic_pixpat::layout(bytes, layout)) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k pixel pattern 0x%08x (type %u, %zu bytes)\n",
                   handle, r16(pat), bytes.size());
      if ((r16(pat) == 1 || r16(pat) == 2) && bytes.size() >= 78) {
        const u32 map = r32(r32(pat + 2));
        std::fprintf(stderr, "cocaine: pixel pattern bounds %d,%d,%d,%d stride %u depth %u format %u/%u/%u/%u\n",
                     (int16_t)r16(map + 6), (int16_t)r16(map + 8),
                     (int16_t)r16(map + 10), (int16_t)r16(map + 12),
                     r16(map + 4) & 0x3fff, r16(map + 32), r16(map + 16),
                     r16(map + 30), r16(map + 34), r16(map + 36));
      }
      return false;
    }
    return true;
  }

  bool dispose_pixel_pattern(u32 handle) {
    if (!handle) return true;
    const auto pattern = std::find_if(pixel_patterns.begin(), pixel_patterns.end(),
        [handle](const auto& item) { return item[0] == handle; });
    if (pattern == pixel_patterns.end()) {
      std::fprintf(stderr, "cocaine: invalid 68k DisposePixPat handle 0x%08x\n", handle);
      return false;
    }
    for (u32 part : *pattern) {
      if (!part) continue;
      const auto item = std::find_if(managed_handles.begin(), managed_handles.end(),
          [part](const ManagedHandle& entry) { return entry.handle == part; });
      if (item == managed_handles.end() || r32(part) != item->address) {
        std::fprintf(stderr, "cocaine: invalid 68k pixel pattern ownership\n");
        return false;
      }
    }
    if (handle_size(handle) < 28 || (pattern->at(1) && handle_size(pattern->at(1)) < 50)) {
      std::fprintf(stderr, "cocaine: incomplete 68k pixel pattern\n");
      return false;
    }
    const u32 pat = r32(handle);
    if (r32(pat + 2) != (*pattern)[1] || r32(pat + 6) != (*pattern)[2] ||
        r32(pat + 10) || r32(pat + 16) ||
        ((*pattern)[1] && r32(r32((*pattern)[1]) + 42) != (*pattern)[3])) {
      std::fprintf(stderr, "cocaine: modified 68k pixel pattern handles\n");
      return false;
    }
    const auto handles = *pattern;
    pixel_patterns.erase(pattern);
    for (u32 part : handles) if (part && dispose_managed_handle(part)) return false;
    return true;
  }

  bool get_color_icon(u32 sp, u16 id, u32& result, bool dialog_resource = false) {
    result = 0;
    u32 resource_handle = 0;
    if (dialog_resource) {
      if (!get_dialog_resource(0x6369636e, id, resource_handle)) return false;
    } else if (const auto* resource = find(0x6369636e, id, true)) {
      if (!get_resource(*resource, resource_handle)) return false;
    }
    if (!resource_handle) {
      w16(0xa60, (u16)-192);
      return true;
    }
    const HandleState& state = handle_states[(resource_handle - kHandleStart) / 4];
    if (r32(resource_handle) != state.address || !valid(state.address, state.logical_size)) {
      std::fprintf(stderr, "cocaine: invalid 68k color icon resource handle\n");
      return false;
    }
    const std::vector<u8> contents(memory.begin() + state.address,
                                   memory.begin() + state.address + state.logical_size);
    classic_cicon::Layout layout;
    if (!classic_cicon::layout(contents, layout)) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k cicn resource ID %d\n",
                   (int)(int16_t)id);
      return false;
    }
    const u32 parent_size = (u32)(82 + layout.mask + layout.mono);
    const std::array<u32, 3> sizes = {parent_size, (u32)layout.table, (u32)layout.pixels};
    std::array<u32, 3> handles{};
    for (size_t i = 0; i < sizes.size(); ++i) {
      const int error = new_handle(sizes[i], sp, false, handles[i]);
      if (error) {
        for (size_t j = 0; j < i; ++j) dispose_managed_handle(handles[j]);
        std::fprintf(stderr, "cocaine: cannot allocate 68k color icon: %d\n", error);
        return false;
      }
    }
    size_t offset = 0;
    for (size_t i = 0; i < sizes.size(); ++i) {
      std::copy_n(contents.begin() + offset, sizes[i], memory.begin() + r32(handles[i]));
      offset += sizes[i];
    }
    const u32 parent = r32(handles[0]);
    w32(parent, 0); w32(parent + 42, handles[1]); w32(parent + 46, 0);
    w32(parent + 50, 0); w32(parent + 64, 0); w32(parent + 78, handles[2]);
    color_icons.push_back(handles);
    result = handles[0];
    w16(0xa60, 0);
    return true;
  }

  bool dispose_color_icon(u32 handle) {
    if (!handle) return true;
    const auto icon = std::find_if(color_icons.begin(), color_icons.end(),
        [handle](const auto& item) { return item[0] == handle; });
    if (icon == color_icons.end()) {
      std::fprintf(stderr, "cocaine: invalid 68k DisposeCIcon handle 0x%08x\n", handle);
      return false;
    }
    for (u32 part : *icon) {
      const auto item = std::find_if(managed_handles.begin(), managed_handles.end(),
          [part](const ManagedHandle& entry) { return entry.handle == part; });
      if (item == managed_handles.end() || r32(part) != item->address) {
        std::fprintf(stderr, "cocaine: invalid 68k color icon ownership\n");
        return false;
      }
    }
    if (handle_size(handle) < 82) {
      std::fprintf(stderr, "cocaine: incomplete 68k color icon record\n");
      return false;
    }
    const u32 parent = r32(handle);
    if (r32(parent + 42) != (*icon)[1] || r32(parent + 78) != (*icon)[2]) {
      std::fprintf(stderr, "cocaine: modified 68k color icon handles\n");
      return false;
    }
    const auto handles = *icon;
    color_icons.erase(icon);
    for (u32 part : handles)
      if (dispose_managed_handle(part)) return false;
    return true;
  }

  bool plot_color_icon(u32 sp, u32 handle, u32 rect_address) {
    if (!handle) return true;
    if ((rect_address & 1) || rect_address < 0x1000 || !valid(rect_address, 8)) {
      std::fprintf(stderr, "cocaine: invalid 68k PlotCIcon rectangle\n");
      return false;
    }
    std::array<int16_t, 4> dest{};
    for (u32 i = 0; i < 4; ++i) dest[i] = (int16_t)r16(rect_address + 2 * i);
    return plot_color_icon(sp, handle, dest);
  }

  bool plot_color_icon(u32 sp, u32 handle, const std::array<int16_t, 4>& dest) {
    if (!handle) return true;
    const int width = int(dest[3]) - dest[1], height = int(dest[2]) - dest[0];
    if (width <= 0 || height <= 0) return true;
    auto data = [&](u32 h) -> std::span<const u8> {
      if (h < kHandleStart || h >= kHandleLimit || (h & 3)) return {};
      const auto& state = handle_states[(h - kHandleStart) / 4];
      if (!state.address || r32(h) != state.address || !valid(state.address, state.logical_size))
        return {};
      return {memory.data() + state.address, state.logical_size};
    };
    const auto parent = data(handle);
    if (parent.size() < 82) {
      std::fprintf(stderr, "cocaine: invalid 68k PlotCIcon handle\n");
      return false;
    }
    const u32 address = r32(handle);
    const auto table = data(r32(address + 42));
    const auto pixels = data(r32(address + 78));
    const auto bitmap_bytes = [&](u32 offset) -> size_t {
      const int h = (int16_t)r16(address + offset + 10) - (int16_t)r16(address + offset + 6);
      return h > 0 ? size_t(r16(address + offset + 4) & 0x3fff) * h : 0;
    };
    const size_t parent_size = 82 + bitmap_bytes(50) + bitmap_bytes(64);
    if (parent_size > parent.size() || table.empty() || pixels.empty()) {
      std::fprintf(stderr, "cocaine: incomplete 68k PlotCIcon data\n");
      return false;
    }
    std::vector<u8> contents(parent.begin(), parent.begin() + parent_size);
    contents.insert(contents.end(), table.begin(), table.end());
    contents.insert(contents.end(), pixels.begin(), pixels.end());
    classic_cicon::Layout layout;
    if (!classic_cicon::layout(contents, layout) ||
        layout.table > table.size() || layout.pixels > pixels.size() ||
        (r16(address + 4) & 0x4000) || r16(address + 14) != 0 ||
        r16(address + 16) != 0 || r32(address + 38) != 0) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k PlotCIcon data "
                           "row=0x%04x version=%u pack=%u plane=%u\n",
                   r16(address + 4), r16(address + 14), r16(address + 16), r32(address + 38));
      return false;
    }
    classic_region::Region clip;
    if (!quickdraw) {
      std::fprintf(stderr, "cocaine: 68k PlotCIcon requires the QuickDraw bridge\n");
      return false;
    }
    if (!init_color(sp) || !valid_color_device() || !valid_color_port(clip))
      return false;
    const int mask_width = (int16_t)r16(address + 62) - (int16_t)r16(address + 58);
    const int mask_height = (int16_t)r16(address + 60) - (int16_t)r16(address + 56);
    const unsigned stride = r16(address + 54) & 0x3fff;
    std::vector<classic_region::Band> bands;
    size_t span_count = 0;
    for (const auto& band : clip.bands()) {
      for (int y = std::max<int>(dest[0], band.top);
           y < std::min<int>(dest[2], band.bottom); ++y) {
        std::vector<classic_region::Span> spans;
        const u8* row = parent.data() + 82 + size_t((y - dest[0]) * int64_t(mask_height) / height) * stride;
        for (const auto& span : band.spans) {
          const int left = std::max<int>(dest[1], span.left);
          const int right = std::min<int>(dest[3], span.right);
          int start = 0;
          bool active = false;
          for (int x = left; x <= right; ++x) {
            const int mx = int((x - dest[1]) * int64_t(mask_width) / width);
            const bool opaque = x < right && (row[mx / 8] & (0x80 >> (mx % 8)));
            if (opaque && !active) { start = x; active = true; }
            if (!opaque && active) {
              spans.push_back({(int16_t)start, (int16_t)x});
              active = false;
            }
          }
        }
        if (!spans.empty()) {
          span_count += spans.size();
          if (bands.size() >= classic_region::max_bands || span_count > classic_region::max_spans) {
            std::fprintf(stderr, "cocaine: 68k PlotCIcon mask too complex\n");
            return false;
          }
          bands.push_back({(int16_t)y, (int16_t)(y + 1), std::move(spans)});
        }
      }
    }
    if (bands.empty()) return true;
    classic_region::Region masked;
    std::string error;
    if (!classic_region::make_region(bands, masked, &error)) {
      std::fprintf(stderr, "cocaine: invalid 68k PlotCIcon mask: %s\n", error.c_str());
      return false;
    }
    std::array<int16_t, 4> bounds{};
    for (u32 i = 0; i < 4; ++i) bounds[i] = (int16_t)r16(address + 6 + 2 * i);
    const u32 port = r32(graf_global);
    std::array<uint16_t, 3> foreground{}, background{};
    port_colors(port, foreground, background);
    const auto origin = color_bitmap_origin(port);
    const u16 depth = r16(address + 32);
    const bool direct = r16(address + 30) == 16;
    auto source_table = table.first(layout.table);
    const auto destination_table = color_port_table(port);
    if (direct || (source_table.size() == destination_table.size() &&
        std::equal(source_table.begin(), source_table.end(), destination_table.begin())))
      source_table = {};
    return quickdraw->copy_bitmap(pixels.first(layout.pixels), r16(address + 4) & 0x3fff,
        direct ? ClassicBitmapFormat::Direct : ClassicBitmapFormat::Indexed,
        depth, 0, source_table, bounds, bounds, dest,
        clip_rectangles(masked, origin[0], origin[1]), foreground, background,
        color_port_pixels(port));
  }

  bool get_new_color_window(u32 sp) {
    if ((sp & 1) || !valid(sp, 14) || !memory[0xa5e]) {
      std::fprintf(stderr, "cocaine: invalid 68k GetNewCWindow stack or resource state\n");
      return false;
    }
    const u16 id = r16(sp + 8);
    const ClassicResource* resource = find(0x57494e44, id, true); // 'WIND'
    if (!resource) {
      std::fprintf(stderr, "cocaine: 68k WIND ID %d not in application fork "
                   "(system resources unavailable)\n", (int)(int16_t)id);
      w32(sp + 10, 0);
      w16(0xa60, 0);
      return true;
    }
    u32 handle;
    if (!get_resource(*resource, handle)) return false;
    const HandleState& state = handle_states[(handle - kHandleStart) / 4];
    if (r32(handle) != state.address || !valid(state.address, state.logical_size)) {
      std::fprintf(stderr, "cocaine: invalid 68k WIND resource handle\n");
      return false;
    }
    ClassicWindowResource window;
    std::string error;
    if (!parse_classic_window_resource(
            std::span<const u8>(memory.data() + state.address, state.logical_size), window, error)) {
      std::fprintf(stderr, "cocaine: invalid 68k WIND ID %d: %s\n",
                   (int)(int16_t)id, error.c_str());
      return false;
    }
    if (!quickdraw) {
      std::fprintf(stderr, "cocaine: 68k GetNewCWindow: window creation is not supported\n");
      return false;
    }
    classic_auto_position(window.position, window.bounds,
                          {0, 0, screen_height, screen_width}, (int16_t)r16(0xbaa),
                          classic_window_titled(window.procedure) ? 19 : 0,
                          app_window ? &app_window_bounds : nullptr);
    const ClassicResource* palette_resource = find(0x706c7474, id, true); // 'pltt'
    u32 address;
    if (!create_color_window(sp, window, r32(sp + 4), r32(sp), palette_resource, address))
      return false;
    w32(sp + 10, address);
    return true;
  }

  bool new_color_window(u32 sp, bool monochrome_trap) {
    const char* name = monochrome_trap ? "NewWindow" : "NewCWindow";
    if ((sp & 1) || !valid(sp, 30)) {
      std::fprintf(stderr, "cocaine: invalid 68k %s stack\n", name);
      return false;
    }
    const u32 title = r32(sp + 14), rect = r32(sp + 18);
    if ((rect & 1) || rect < 0x1000 || !valid(rect, 8) ||
        title < 0x1000 || !valid(title, 1) || !valid(title, (u32)r8(title) + 1)) {
      std::fprintf(stderr, "cocaine: invalid 68k %s bounds or title\n", name);
      return false;
    }
    ClassicWindowResource window;
    for (u32 i = 0; i < 4; ++i) window.bounds[i] = (int16_t)r16(rect + i * 2);
    window.title.assign(memory.begin() + title + 1, memory.begin() + title + 1 + r8(title));
    window.visible = memory[sp + 12] != 0;
    window.procedure = (int16_t)r16(sp + 10);
    window.go_away = memory[sp + 4] != 0;
    window.refcon = (int32_t)r32(sp);
    u32 address;
    if (!create_color_window(sp, window, r32(sp + 22), r32(sp + 6), nullptr, address, 156, 30))
      return false;
    w32(sp + 26, address);
    return true;
  }

  bool create_color_window(u32 sp, const ClassicWindowResource& window, u32 storage,
                           u32 behind, const ClassicResource* palette_resource, u32& address,
                           u32 record_size = 156, u32 argument_bytes = 14) {
    if (!quickdraw || !window_port) {
      std::fprintf(stderr, "cocaine: 68k color window creation requires InitWindows and QuickDraw\n");
      return false;
    }
    if (updating_window || !window_list_intact() ||
        (behind != 0xffffffff && behind != 0 && !known_window(behind))) {
      std::fprintf(stderr, "cocaine: 68k color window creation requires a valid insertion point "
                   "and no window update in progress "
                   "(storage=0x%08x behind=0x%08x app_window=%d updating=%d)\n",
                   storage, behind, (int)app_window, (int)updating_window);
      return false;
    }
    if (storage) {
      const auto overlaps = [storage, record_size](u32 start, u32 size) {
        return (u64)storage < (u64)start + size && (u64)start < (u64)storage + record_size;
      };
      const bool in_a5_world = storage >= a5_start &&
          (u64)storage + record_size <= a5_end &&
          !overlaps(kA5, 4) && !overlaps(jump_start, jump_size);
      const bool in_stack = sp >= kResourceLimit && sp < kStackTop &&
          (u64)storage >= (u64)sp + argument_bytes &&
          (u64)storage + record_size <= kStackTop - 4;
      const bool in_pointer = std::any_of(pointers.begin(), pointers.end(),
          [storage, record_size](const PointerBlock& p) {
            return storage >= p.address && (u64)storage + record_size <= (u64)p.address + p.logical_size;
          });
      if (record_size != 156 || (storage & 1) || !valid(storage, record_size) ||
          !(in_a5_world || in_stack || in_pointer) || overlaps(sp, argument_bytes) ||
          overlaps(graf_global - 202, 206) ||
          std::any_of(color_ports.begin(), color_ports.end(), [&](const ColorPort& p) {
            return overlaps(p.address, known_window(p.address) ? 156 : 108);
          }) ||
          std::any_of(mono_ports.begin(), mono_ports.end(), [&](const MonoPort& p) {
            return overlaps(p.address, 108);
          })) {
        std::fprintf(stderr, "cocaine: invalid or unsupported 68k caller window storage 0x%08x\n", storage);
        return false;
      }
    }
    const auto& bounds = window.bounds;
    if (bounds[0] >= bounds[2] || bounds[1] >= bounds[3] ||
        bounds[0] == INT16_MIN || bounds[1] == INT16_MIN ||
        (int)screen_height - bounds[0] > INT16_MAX || (int)screen_width - bounds[1] > INT16_MAX) {
      std::fprintf(stderr, "cocaine: invalid 68k color window bounds\n");
      return false;
    }
    if (!init_palettes(sp)) return false;
    u32 automatic_palette;
    if (palette_resource ? !palette_from_resource(*palette_resource, sp, automatic_palette)
                         : !copy_palette(default_palette, sp, automatic_palette)) return false;
    if (storage) address = storage;
    else if (new_pointer(record_size, sp, true, false, address)) {
      dispose_managed_handle(automatic_palette);
      return false;
    }
    if (!open_color_port(address, sp)) {
      if (!storage) pointer_operation(address, true);
      dispose_managed_handle(automatic_palette);
      return false;
    }
    std::fill(memory.begin() + address + 108, memory.begin() + address + record_size, 0);
    const std::array<u32, 3> region_sizes = {10, 10, 10};
    std::array<u32, 3> region_handles{};
    if (!allocate_manager_handles("window regions", sp, region_sizes, region_handles)) {
      w32(graf_global, window_port);
      close_color_port(address);
      if (!storage) pointer_operation(address, true);
      dispose_managed_handle(automatic_palette);
      return false;
    }
    const u32 structure_handle = region_handles[0], content_handle = region_handles[1];
    const u32 update_handle = region_handles[2];
    for (u32 region_handle : region_handles)
      regions.push_back({region_handle, r32(region_handle), 12, false});
    const auto color_port = std::find_if(color_ports.begin(), color_ports.end(),
        [address](const ColorPort& item) { return item.address == address; });
    classic_region::Region bounds_region, visible_region;
    std::array<classic_region::Band, 1> bands = {
        classic_region::Band{bounds[0], bounds[2], {{bounds[1], bounds[3]}}}};
    std::string region_error;
    u32 title_handle = 0;
    // A new window's local coordinates start at its content's top-left corner.
    if (color_port != color_ports.end()) {
      color_port->origin_h = (int16_t)-bounds[1];
      color_port->origin_v = (int16_t)-bounds[0];
    }
    if (color_port == color_ports.end() ||
        !classic_region::make_region(bands, bounds_region, &region_error) ||
        !window_visible_region(bounds_region, window.visible, color_port->origin_h,
                               color_port->origin_v, visible_region) ||
        !write_region(color_port->handles[2], visible_region, sp) ||
        !write_region(structure_handle, bounds_region, sp) ||
        !write_region(content_handle, bounds_region, sp) ||
        !write_region(update_handle, bounds_region, sp) ||
        new_handle((u32)window.title.size() + 1, sp, false, title_handle)) {
      std::fprintf(stderr, "cocaine: cannot initialize 68k window%s%s\n",
                   region_error.empty() ? "" : ": ", region_error.c_str());
      w32(graf_global, window_port);
      close_color_port(address);
      if (!storage) pointer_operation(address, true);
      for (u32 region_handle : region_handles) {
        const auto region = std::find_if(regions.begin(), regions.end(),
            [region_handle](const OwnedRegion& item) { return item.handle == region_handle; });
        if (region != regions.end()) {
          free_block(free_resources, {region->address, region->allocation});
          regions.erase(region);
        }
        forget_handle(region_handle);
      }
      dispose_managed_handle(automatic_palette);
      return false;
    }
    w16(address + 16, 0); w16(address + 18, 0);
    w16(address + 20, (u16)(bounds[2] - bounds[0]));
    w16(address + 22, (u16)(bounds[3] - bounds[1]));
    const u32 map = color_port->addresses[0];
    for (u32 i = 0; i < 4; ++i)
      w16(map + 6 + i * 2,
          (u16)((int16_t)r16(map + 6 + i * 2) - (i % 2 ? bounds[1] : bounds[0])));
    w16(address + 108, 8); // userKind
    memory[address + 110] = window.visible;
    memory[address + 111] = window.visible;
    memory[address + 112] = window.go_away;
    w32(address + 114, structure_handle);
    w32(address + 118, content_handle);
    w32(address + 122, update_handle);
    w32(address + 134, title_handle);
    w8(r32(title_handle), (u8)window.title.size());
    std::copy(window.title.begin(), window.title.end(), memory.begin() + r32(title_handle) + 1);
    window_titles.emplace_back(address, title_handle);
    w32(address + 144, r32(0x9d6));
    w32(address + 152, (u32)window.refcon);
    if (app_window)
      retained_windows.push_back({app_window, window_structure_region, window_content_region,
          window_update_region, saved_visible_region, window_palette, window_automatic_palette,
          app_window_bounds, app_window_title});
    app_window = address;
    window_palette = automatic_palette;
    window_automatic_palette = automatic_palette;
    color_port->palette = automatic_palette;
    window_structure_region = structure_handle;
    window_content_region = content_handle;
    window_update_region = update_handle;
    saved_visible_region = 0;
    app_window_title = window.title;
    window_procedures.push_back({address, window.procedure});
    w32(0x9f2, 0);
    app_window_bounds = bounds;
    w32(0x9d6, app_window);
    if (behind != 0xffffffff && !retained_windows.empty()) {
      const u32 previous_front = retained_windows.back().address;
      bring_window_to_front(previous_front);
      const auto added = std::find_if(retained_windows.begin(), retained_windows.end(),
          [address](const RetainedWindow& item) { return item.address == address; });
      RetainedWindow new_window = *added;
      retained_windows.erase(added);
      const auto position = behind == 0 ? retained_windows.begin() :
          std::find_if(retained_windows.begin(), retained_windows.end(),
              [behind](const RetainedWindow& item) { return item.address == behind; });
      retained_windows.insert(position, std::move(new_window));
      u32 next = 0;
      for (const auto& item : retained_windows) {
        w32(item.address + 144, next);
        next = item.address;
      }
      w32(app_window + 144, next);
    }
    if (window.visible && app_window == address) selected_hidden_window = 0;
    if (!recalculate_window_visibility(sp)) return false;
    memory[address + 111] = window.visible && front_window == address;
    if (front_window && !activate_palette(front_window, sp)) return false;
    return true;
  }

  bool window_list_intact() const {
    u32 link = r32(0x9d6);
    if (link != app_window) return false;
    if (link) {
      if (!valid(link, 156)) return false;
      link = r32(link + 144);
    }
    for (auto it = retained_windows.rbegin(); it != retained_windows.rend(); ++it) {
      if (link != it->address || !valid(link, 156)) return false;
      link = r32(link + 144);
    }
    return link == 0;
  }

  RetainedWindow current_window_state() const {
    return {app_window, window_structure_region, window_content_region, window_update_region,
            saved_visible_region, window_palette, window_automatic_palette, app_window_bounds,
            app_window_title};
  }

  std::array<int16_t, 4>* managed_window_bounds(u32 window) {
    if (window == app_window && app_window) return &app_window_bounds;
    const auto retained = std::find_if(retained_windows.begin(), retained_windows.end(),
        [window](const RetainedWindow& item) { return item.address == window; });
    return retained == retained_windows.end() ? nullptr : &retained->bounds;
  }

  bool synchronize_viewer_fullscreen() {
    if (integrated || !quickdraw) return true;
    const auto covers = [&](u32 address, const std::array<int16_t, 4>& bounds) {
      return address && classic_window_covers_display(
          bounds, memory[address + 110] != 0, (int16_t)r16(address + 108) == 2,
          (uint16_t)screen_width, (uint16_t)screen_height);
    };
    bool fullscreen = covers(app_window, app_window_bounds);
    for (const auto& window : retained_windows)
      fullscreen |= covers(window.address, window.bounds);
    if (fullscreen == viewer_fullscreen) return true;
    if (!quickdraw->set_fullscreen(fullscreen)) return false;
    viewer_fullscreen = fullscreen;
    return true;
  }

  bool synchronize_integrated() {
    if (!integrated) return true;
    std::vector<ClassicIntegratedWindow> windows;
    if (app_window) windows.push_back({app_window, app_window_title, app_window_bounds,
                                       memory[app_window + 110] != 0, {}, {}});
    for (auto it = retained_windows.rbegin(); it != retained_windows.rend(); ++it)
      windows.push_back({it->address, it->title, it->bounds,
                         memory[it->address + 110] != 0, {}, {}});
    for (auto& window : windows) {
      window.closable = memory[window.guest_id + 112] != 0;
      window.dialog = (int16_t)r16(window.guest_id + 108) == 2;
      // The standard WDEF's dBoxProc, plainDBox and altDBoxProc variants have no title bar.
      const auto procedure = std::find_if(window_procedures.begin(), window_procedures.end(),
          [&window](const auto& item) { return item.first == window.guest_id; });
      window.titled = procedure == window_procedures.end() ||
                      procedure->second < 1 || procedure->second > 3;
      window.resizable = window.titled &&
          (procedure == window_procedures.end() || procedure->second > 16 ||
           procedure->second == 0 || procedure->second == 8);
    }
    for (auto& window : windows) {
      const int menu_bar = std::clamp<int>((int16_t)r16(0xbaa), 0, screen_height);
      window.hidden_top = (int16_t)std::clamp<int>(menu_bar - window.bounds[0], 0,
          std::max(0, window.bounds[2] - window.bounds[0] - 1));
      const auto port = std::find_if(color_ports.begin(), color_ports.end(),
          [&window](const ColorPort& item) { return item.address == window.guest_id; });
      if (port == color_ports.end()) {
        std::fprintf(stderr, "cocaine: integrated 68k window has no QuickDraw port\n");
        return false;
      }
      if (!window.visible) continue;
      classic_region::Region visible, global;
      if (!read_region(port->handles[2], visible) ||
          !offset_window_region(visible, -port->origin_h, -port->origin_v, global)) {
        std::fprintf(stderr, "cocaine: cannot read integrated 68k window visibility\n");
        return false;
      }
      for (const auto& band : global.bands())
        for (const auto& span : band.spans)
          window.visible_content.push_back({band.top, span.left, band.bottom, span.right});
      const auto retained = std::find_if(integrated_preserved_content.begin(),
          integrated_preserved_content.end(),
          [&window](const auto& item) { return item.first == window.guest_id; });
      if (retained != integrated_preserved_content.end()) {
        u32 update_handle = window_update_region;
        if (window.guest_id != app_window) {
          const auto retained_window = std::find_if(retained_windows.begin(),
              retained_windows.end(), [&window](const RetainedWindow& item) {
                return item.address == window.guest_id;
              });
          if (retained_window == retained_windows.end()) return false;
          update_handle = retained_window->update;
        }
        classic_region::Region update, invalid;
        std::string error;
        if (!read_region(update_handle, update) ||
            !classic_region::intersect(update, retained->second, invalid, &error)) {
          std::fprintf(stderr, "cocaine: cannot preserve invalidated integrated window content: %s\n",
                       error.c_str());
          return false;
        }
        for (const auto& band : invalid.bands())
          for (const auto& span : band.spans)
            window.invalid_content.push_back(
                {band.top, span.left, band.bottom, span.right});
      }
    }

    std::vector<ClassicIntegratedMenu> menus;
    if (menu_handle) {
      u32 list, list_size;
      if (!menu_list_contents(menu_handle, list, list_size)) return false;
      for (u32 offset = 0; offset < r16(list); offset += 6) {
        const u32 handle = r32(list + 6 + offset);
        u32 address;
        if (!menu_record_address(handle, address)) return false;
        const u32 size = handle_states[(handle - kHandleStart) / 4].logical_size;
        const u32 title_length = memory[address + 14];
        if (size < 16 || title_length > size - 16) {
          std::fprintf(stderr, "cocaine: invalid integrated 68k menu title\n");
          return false;
        }
        ClassicIntegratedMenu menu;
        menu.id = (int16_t)r16(address);
        menu.enabled = (r32(address + 10) & 1) != 0;
        menu.title.assign(memory.begin() + address + 15,
                          memory.begin() + address + 15 + title_length);
        std::unordered_set<u16> path;
        if (!integrated_menu_items(list, list_size, handle, path, menu.items)) return false;
        menus.push_back(std::move(menu));
      }
    }
    const std::span<const u8> pixels = color_initialized
        ? std::span<const u8>(memory.data() + color_pixels,
                              (size_t)screen_width * screen_height)
        : std::span<const u8>{};
    const std::span<const u8> table =
        color_initialized ? std::span<const u8>(color_table_snapshot) : std::span<const u8>{};
    std::vector<u8> window_pixels;
    if (!integrated_drag_coverage.empty()) {
      window_pixels.assign(pixels.begin(), pixels.end());
      for (size_t i = 0; i < window_pixels.size(); ++i)
        if (integrated_drag_coverage[i]) window_pixels[i] = integrated_drag_background[i];
    }
    if (!integrated->synchronize((u16)screen_width, (u16)screen_height, windows, menus,
            window_pixels.empty() ? pixels : std::span<const u8>(window_pixels), table))
      return false;
    if (integrated_drag_coverage.empty()) {
      integrated_drag_dirty = false;
      return !integrated_drag_visible || clear_screen_drag();
    }
    if (!integrated_drag_dirty &&
        std::equal(table.begin(), table.end(),
                   integrated_drag_table.begin(), integrated_drag_table.end())) return true;
    if (!integrated->set_drag_image(pixels, integrated_drag_coverage, table)) return false;
    integrated_drag_visible = true;
    integrated_drag_dirty = false;
    integrated_drag_table.assign(table.begin(), table.end());
    return true;
  }

  bool process_integrated_geometry_requests() {
    if (!integrated || updating_window || (quickdraw && quickdraw->region_recording()))
      return true;
    for (;;) {
      ClassicIntegratedGeometryRequest request;
      bool found = false;
      if (!integrated->take_geometry_request(request, found)) return false;
      if (!found) return true;
      if (!apply_integrated_geometry(request)) return false;
    }
  }

  bool known_window(u32 window) const {
    return window && valid(window, 156) &&
        (window == app_window ||
         std::any_of(retained_windows.begin(), retained_windows.end(),
             [window](const RetainedWindow& item) { return item.address == window; }));
  }

  bool recalculate_window_visibility(u32 sp, bool select_front = true) {
    if (updating_window || !window_list_intact()) {
      std::fprintf(stderr, "cocaine: invalid 68k window list or active update during visibility changes\n");
      return false;
    }
    std::vector<RetainedWindow> windows;
    if (app_window) windows.push_back(current_window_state());
    for (auto it = retained_windows.rbegin(); it != retained_windows.rend(); ++it)
      windows.push_back(*it);
    classic_region::Region covered;
    const u32 previous_front = front_window;
    front_window = selected_hidden_window;
    if (!front_window) {
      const auto front = std::find_if(windows.begin(), windows.end(),
          [&](const RetainedWindow& window) { return memory[window.address + 110] != 0; });
      if (front != windows.end()) front_window = front->address;
    }
    for (const auto& window : windows) {
      const auto port = std::find_if(color_ports.begin(), color_ports.end(),
          [&window](const ColorPort& item) { return item.address == window.address; });
      classic_region::Region content, structure, visible;
      std::string error;
      const bool shown = memory[window.address + 110] != 0;
      if (port == color_ports.end() || !color_port_handles_intact(*port) ||
          r32(window.address + 114) != window.structure ||
          r32(window.address + 118) != window.content ||
          !read_region(window.content, content) || !read_region(window.structure, structure) ||
          !classic_region::subtract(content, covered, visible, &error) ||
          !window_visible_region(visible, shown, port->origin_h, port->origin_v, visible) ||
          !write_region(port->handles[2], visible, sp) ||
          (shown && !classic_region::unite(covered, structure, covered, &error))) {
        std::fprintf(stderr, "cocaine: cannot recalculate 68k window visibility: %s\n", error.c_str());
        return false;
      }
      if (select_front && front_window != previous_front)
        memory[window.address + 111] = front_window == window.address;
    }
    if (select_front &&
        (front_window != previous_front || !known_window(activation_window) ||
         (!memory[activation_window + 110] && activation_window != selected_hidden_window))) {
      if (activation_window != front_window) pending_activation.reset();
      activation_window = front_window;
    }
    return true;
  }

  bool retain_integrated_content(u32 window, const classic_region::Region& content) {
    if (!integrated || content.bands().empty()) return true;
    const auto found = std::find_if(integrated_preserved_content.begin(),
        integrated_preserved_content.end(),
        [window](const auto& item) { return item.first == window; });
    if (found == integrated_preserved_content.end()) {
      integrated_preserved_content.emplace_back(window, content);
      return true;
    }
    classic_region::Region combined;
    std::string error;
    if (!classic_region::unite(found->second, content, combined, &error)) {
      std::fprintf(stderr, "cocaine: cannot retain integrated 68k window content: %s\n",
                   error.c_str());
      return false;
    }
    found->second = std::move(combined);
    return true;
  }

  // Only the part of a window the screen actually showed can uncover anything: where windows in
  // front covered it, their own pixels stay and they get no update.
  bool limit_to_shown(u32 window, classic_region::Region& removed) {
    const auto port = std::find_if(color_ports.begin(), color_ports.end(),
        [window](const ColorPort& item) { return item.address == window; });
    classic_region::Region local, shown, limited;
    std::string error;
    if (port == color_ports.end() || !read_region(port->handles[2], local) ||
        !offset_window_region(local, -port->origin_h, -port->origin_v, shown) ||
        !classic_region::intersect(removed, shown, limited, &error)) {
      std::fprintf(stderr, "cocaine: cannot determine uncovered 68k window area: %s\n",
                   error.c_str());
      return false;
    }
    removed = std::move(limited);
    return true;
  }

  bool repaint_window_exposure(u32 sp, const classic_region::Region& removed) {
    classic_region::Region gray, desktop;
    std::string error;
    if (!read_region(r32(0x9ee), gray) ||
        !classic_region::intersect(removed, gray, desktop, &error) ||
        !window_visible_region(desktop, true, 0, 0, desktop)) {
      std::fprintf(stderr, "cocaine: cannot calculate exposed 68k desktop: %s\n", error.c_str());
      return false;
    }
    std::vector<RetainedWindow> windows = retained_windows;
    if (app_window) windows.push_back(current_window_state());
    for (const auto& window : windows) {
      if (!memory[window.address + 110]) continue;
      classic_region::Region content, structure, exposed, update;
      if (!read_region(window.content, content) || !read_region(window.structure, structure) ||
          !read_region(window.update, update) ||
          !classic_region::intersect(content, removed, exposed, &error) ||
          !classic_region::unite(update, exposed, update, &error) ||
          !write_region(window.update, update, sp) ||
          !retain_integrated_content(window.address, exposed) ||
          !classic_region::subtract(desktop, structure, desktop, &error)) {
        std::fprintf(stderr, "cocaine: cannot invalidate exposed 68k window: %s\n", error.c_str());
        return false;
      }
    }
    return paint_window_backgrounds(sp, desktop, {});
  }

  bool dispose_window(u32 sp, bool dispose_storage = true) {
    if ((sp & 1) || !valid(sp, 4) || updating_window || !window_list_intact()) {
      std::fprintf(stderr, "cocaine: invalid 68k DisposeWindow window or update state\n");
      return false;
    }
    const u32 address = r32(sp);
    auto retained = std::find_if(retained_windows.begin(), retained_windows.end(),
        [address](const RetainedWindow& item) { return item.address == address; });
    if (!known_window(address)) {
      std::fprintf(stderr, "cocaine: invalid 68k DisposeWindow window\n");
      return false;
    }
    if (dispose_storage) {
      const auto block = std::find_if(pointers.begin(), pointers.end(),
          [address](const PointerBlock& item) { return item.address == address; });
      if (block == pointers.end() ||
          std::any_of(color_ports.begin(), color_ports.end(), [&](const ColorPort& port) {
            return port.address != address && port.address >= block->address &&
                   (u64)port.address < (u64)block->address + block->allocated_size;
          }) ||
          std::any_of(mono_ports.begin(), mono_ports.end(), [&](const MonoPort& port) {
            return port.address >= block->address &&
                   (u64)port.address < (u64)block->address + block->allocated_size;
          }) ||
          std::any_of(sound_channels.begin(), sound_channels.end(), [&](const SoundChannel& channel) {
            return channel.address >= block->address &&
                   (u64)channel.address < (u64)block->address + block->allocated_size;
          })) {
        std::fprintf(stderr, "cocaine: 68k DisposeWindow requires separately allocated window storage; "
                             "use CloseWindow for caller storage\n");
        return false;
      }
    }
    const RetainedWindow disposing = address == app_window ? current_window_state() : *retained;
    u32 title_handle;
    if (!window_title_handle(address, title_handle)) return false;
    classic_region::Region removed;
    if (!read_region(disposing.structure, removed)) return false;
    // An invisible window never covered anything, so its removal exposes nothing.
    if (!memory[address + 110]) removed = classic_region::Region{};
    else if (!limit_to_shown(address, removed)) return false;
    const std::array<u32, 4> handles = {
        disposing.structure, disposing.content, disposing.update, disposing.saved_visible};
    for (u32 handle : handles) {
      if (!handle) continue;
      classic_region::Region region;
      if (!read_region(handle, region) ||
          std::none_of(regions.begin(), regions.end(), [handle, this](const OwnedRegion& item) {
            return item.handle == handle && item.address == r32(handle) && !item.disposable;
          })) {
        std::fprintf(stderr, "cocaine: invalid 68k DisposeWindow region ownership\n");
        return false;
      }
    }
    if (!kill_standalone_controls(address, false)) return false;
    if (disposing.automatic_palette && r32(disposing.automatic_palette) &&
        dispose_managed_handle(disposing.automatic_palette)) return false;
    if (dispose_managed_handle(title_handle)) return false;
    std::erase_if(window_titles, [address](const auto& item) { return item.first == address; });
    if (!close_color_port(address)) return false;
    for (u32 handle : handles) {
      if (!handle) continue;
      const auto region = std::find_if(regions.begin(), regions.end(),
          [handle](const OwnedRegion& item) { return item.handle == handle; });
      free_block(free_resources, {region->address, region->allocation});
      regions.erase(region);
      forget_handle(handle);
    }
    std::erase_if(integrated_preserved_content,
        [address](const auto& item) { return item.first == address; });
    std::erase_if(window_procedures,
        [address](const auto& item) { return item.first == address; });
    if (address != app_window) {
      u32 previous = app_window;
      while (r32(previous + 144) != address) previous = r32(previous + 144);
      w32(previous + 144, r32(address + 144));
      retained_windows.erase(retained);
    } else if (retained_windows.empty()) {
      app_window = window_structure_region = window_content_region = window_update_region = 0;
      saved_visible_region = window_palette = window_automatic_palette = 0;
      app_window_bounds = {};
      app_window_title.clear();
    } else {
      const auto window = retained_windows.back();
      retained_windows.pop_back();
      app_window = window.address;
      window_structure_region = window.structure;
      window_content_region = window.content;
      window_update_region = window.update;
      saved_visible_region = window.saved_visible;
      window_palette = window.palette;
      window_automatic_palette = window.automatic_palette;
      app_window_bounds = window.bounds;
      app_window_title = window.title;
    }
    if (close_event_window == address) close_event_window = 0;
    if (selected_hidden_window == address) selected_hidden_window = 0;
    w32(0x9d6, app_window);
    w32(0x9f2, saved_visible_region);
    if (r32(graf_global) == address) w32(graf_global, app_window ? app_window : window_port);
    if (delivered_active_window == address) delivered_active_window = 0;
    if (pending_activation && pending_activation->window == address) pending_activation.reset();
    if (dispose_storage && pointer_operation(address, true)) return false;
    if (!recalculate_window_visibility(sp) ||
        (front_window && !activate_palette(front_window, sp)) ||
        !repaint_window_exposure(sp, removed)) return false;
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  bool draw_picture_in_port(u32 sp, u32 handle, const std::array<int16_t, 4>& rect) {
    const int size = handle_size(handle);
    if (size < 10 || !valid(r32(handle), (u32)size)) {
      std::fprintf(stderr, "cocaine: invalid 68k DrawPicture picture or rectangle\n");
      return false;
    }
    classic_region::Region clip;
    if (!init_color(sp) || !valid_color_device() || !valid_color_port(clip)) return false;
    const u32 port = r32(graf_global);
    if (r32(port + 104)) {
      std::fprintf(stderr, "cocaine: 68k DrawPicture custom drawing procedures are unsupported\n");
      return false;
    }
    const auto origin = color_bitmap_origin(port);
    return quickdraw->draw_picture({memory.data() + r32(handle), (size_t)size}, rect,
                                   clip_rectangles(clip, origin[0], origin[1]),
                                   color_port_pixels(port));
  }

  bool draw_dialog_icon(u32 sp, u32 handle, const std::array<int16_t, 4>& rect) {
    if (!handle) return true;
    if (std::any_of(color_icons.begin(), color_icons.end(),
                   [handle](const auto& icon) { return icon[0] == handle; }))
      return plot_color_icon(sp, handle, rect);
    const int size = handle_size(handle);
    if (size < 128 || !valid(r32(handle), (u32)size)) {
      std::fprintf(stderr, "cocaine: invalid 68k dialog ICON handle\n");
      return false;
    }
    classic_region::Region clip;
    if (!init_color(sp) || !valid_color_device() || !valid_color_port(clip)) return false;
    const u32 port = r32(graf_global);
    if (r32(port + 104)) {
      std::fprintf(stderr, "cocaine: 68k dialog ICON custom drawing procedures are unsupported\n");
      return false;
    }
    std::array<uint16_t, 3> foreground{}, background{};
    port_colors(port, foreground, background);
    const auto origin = color_bitmap_origin(port);
    const std::array<int16_t, 4> bounds{0, 0, 32, 32};
    return quickdraw->copy_bitmap({memory.data() + r32(handle), 128}, 4,
        ClassicBitmapFormat::Monochrome, 1, 0, {}, bounds, bounds, rect,
        clip_rectangles(clip, origin[0], origin[1]), foreground, background,
        color_port_pixels(port));
  }

  struct DialogTextStyle {
    u16 flags = 0;
    ClassicTextStyle text{0, 12, 1, 0};
    std::array<u16, 3> foreground{}, background{0xffff, 0xffff, 0xffff};
  };
  struct Dialog {
    struct ResourceControl {
      u32 handle, menu;
      u16 procedure;
      int16_t title_width;
    };
    u32 window = 0, items = 0, text_edit = 0;
    std::vector<u32> offsets, owned, owned_color_icons;
    std::vector<DialogTextStyle> styles;
    std::vector<ResourceControl> resource_controls;
    bool background_painted = false;
    int16_t selection_start = 0, selection_end = 0;
  };
  std::vector<Dialog> dialogs;

  Dialog* dialog_state(u32 window) {
    const auto found = std::find_if(dialogs.begin(), dialogs.end(),
        [window](const Dialog& dialog) { return dialog.window == window; });
    return found == dialogs.end() ? nullptr : &*found;
  }

  bool dialog_colors(Dialog& dialog, u16 id, u16 items_id) {
    const auto* colors = find(0x64637462, id, true); // 'dctb'
    if (!colors) return true;
    u32 handle;
    if (!get_resource(*colors, handle)) return false;
    const int size = handle_size(handle);
    const u32 data = r32(handle), port = dialog.window;
    auto invalid = [](const char* type) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k %s resource\n", type);
      return false;
    };
    if (size < 8 || !valid(data, size)) return invalid("dctb");
    const int count = (int16_t)r16(data + 6) + 1;
    if (count < 0 || count > (size - 8) / 8) return invalid("dctb");
    for (int i = 0; i < count; ++i) {
      const u32 entry = data + 8 + i * 8;
      const u16 part = r16(entry);
      if (part != 0 && part != 2) continue;
      std::array<u16, 3> rgb{};
      for (u32 n = 0; n < 3; ++n) rgb[n] = r16(entry + 2 + n * 2);
      u32 index;
      if (!quickdraw->color_to_index(rgb, index) || index > 255) {
        std::fprintf(stderr, "cocaine: cannot resolve 68k dialog color\n");
        return false;
      }
      for (u32 n = 0; n < 3; ++n) w16(port + (part == 0 ? 42 : 36) + n * 2, rgb[n]);
      w32(port + (part == 0 ? 84 : 80), index);
    }
    const auto* styles = find(0x69637462, items_id, true); // 'ictb'
    if (!styles) return true;
    if (!get_resource(*styles, handle)) return false;
    const int style_size = handle_size(handle);
    const u32 base = r32(handle);
    const size_t header_size = dialog.offsets.size() * 4;
    if (style_size < 0 || (size_t)style_size < header_size ||
        !valid(base, style_size)) return invalid("ictb");
    dialog.styles.resize(dialog.offsets.size());
    for (size_t i = 0; i < dialog.styles.size(); ++i) {
      const u8 type = r8(r32(dialog.items) + dialog.offsets[i] + 12) & 127;
      if (type != 8) continue;
      auto& style = dialog.styles[i];
      style.flags = r16(base + i * 4);
      const u32 offset = r16(base + i * 4 + 2);
      if (!style.flags && !offset) continue;
      if ((style.flags & ~0xe01fu) || (offset & 1) || offset < header_size ||
          offset > (u32)style_size || (u32)style_size - offset < 20)
        return invalid("ictb text style");
      const u32 record = base + offset;
      style.text = {(int16_t)r16(port + 68), (int16_t)r16(port + 74),
                    (int16_t)r16(port + 72), r8(port + 70)};
      port_colors(port, style.foreground, style.background);
      if (style.flags & 1) {
        if (style.flags & 0x8000) {
          const u32 name = r16(record);
          if (name < header_size || name >= (u32)style_size ||
              r8(base + name) > (u32)style_size - name - 1)
            return invalid("ictb font name");
          if (!quickdraw->font_number(
                  {memory.data() + base + name, (size_t)r8(base + name) + 1},
                  style.text.font)) return false;
        } else style.text.font = (int16_t)r16(record);
      }
      if (style.flags & 2) {
        if (r16(record + 2) > 127) return invalid("ictb font face");
        style.text.face = (u8)r16(record + 2);
      }
      int point_size = style.text.size ? style.text.size : 12;
      if (style.flags & 16) point_size += (int16_t)r16(record + 4);
      else if (style.flags & 4) point_size = (int16_t)r16(record + 4);
      if (point_size < 0 || point_size > 32767) return invalid("ictb font size");
      style.text.size = (int16_t)point_size;
      if (style.flags & 0x4000) style.text.mode = (int16_t)r16(record + 18);
      for (u32 n = 0; n < 3; ++n) {
        if (style.flags & 8) style.foreground[n] = r16(record + 6 + n * 2);
        if (style.flags & 0x2000) style.background[n] = r16(record + 12 + n * 2);
      }
    }
    return true;
  }

  bool paint_dialog_background(Dialog& dialog, u32 sp) {
    const u32 port = dialog.window;
    if (dialog.background_painted || !memory[port + 110]) return true;
    const u32 saved = r32(graf_global);
    w32(graf_global, port);
    classic_region::Region region;
    const bool ready = init_color(sp) && valid_color_device() && valid_color_port(region);
    w32(graf_global, saved);
    if (!ready) return false;
    std::array<u16, 3> foreground{}, background{};
    port_colors(port, foreground, background);
    std::array<u8, 8> pen{}, back{};
    if (!color_patterns(port, pen, back)) return false;
    std::array<int16_t, 4> rect{};
    for (u32 n = 0; n < 4; ++n) rect[n] = (int16_t)r16(port + 16 + n * 2);
    const auto origin = color_bitmap_origin(port);
    if (!quickdraw->draw_shape(ClassicShape::Rectangle, ClassicRectOperation::Erase, rect, {},
          clip_rectangles(region, origin[0], origin[1]), 1, 1, 0, true,
          foreground, background, pen, back, pen, color_port_pixels(port))) return false;
    dialog.background_painted = true;
    return true;
  }

  bool draw_dialog_text(u32 port, ClassicIntegratedAlertItem& item,
                        const DialogTextStyle& style, u32 sp) {
    const u32 saved = r32(graf_global);
    w32(graf_global, port);
    classic_region::Region region;
    const bool ready = init_color(sp) && valid_color_device() && valid_color_port(region);
    w32(graf_global, saved);
    if (!ready) return false;
    const auto origin = color_bitmap_origin(port);
    auto clip = clip_rectangles(region, origin[0], origin[1]);
    std::array<u8, 8> pen{}, back{};
    pen.fill(0xff);
    // TextEdit inherits these native patterns; erase must select the background color.
    if (!quickdraw->draw_shape(ClassicShape::Rectangle, ClassicRectOperation::Erase,
          item.bounds, {}, clip, 1, 1, 0, true, style.foreground, style.background,
          pen, back, pen, color_port_pixels(port))) return false;
    std::array<int16_t, 4> info{};
    if (!quickdraw->font_info(style.text, info)) return false;
    const auto scrap = single_text_style_scrap(style.text, info, style.foreground);
    if (!quickdraw->draw_styled_text(style.text, item.text, scrap, item.bounds, item.bounds,
          0, clip, style.foreground, style.background, color_port_pixels(port))) return false;
    item.guest_drawn = true;
    return true;
  }

  bool dialog_item(u32 window, int number, u32& item) {
    Dialog* dialog = dialog_state(window);
    if (!dialog || !known_window(window) || r32(window + 156) != dialog->items ||
        number <= 0 || (size_t)number > dialog->offsets.size() ||
        handle_size(dialog->items) < (int)(dialog->offsets[number - 1] + 14)) {
      std::fprintf(stderr, "cocaine: invalid 68k dialog or item number %d\n", number);
      return false;
    }
    item = r32(dialog->items) + dialog->offsets[number - 1];
    return valid(item, 14);
  }

  bool get_new_dialog(u32 sp) {
    if ((sp & 1) || sp < 20 || !valid(sp - 20, 34) || !dialog_strings[0]) return false;
    w32(sp + 10, 0);
    const u16 dialog_id = r16(sp + 8);
    const ClassicResource* resource = find(0x444c4f47, dialog_id, true);
    if (!resource) { w16(0xa60, (u16)-192); return true; }
    u32 handle;
    if (!get_resource(*resource, handle)) return false;
    const int size = handle_size(handle);
    const u32 data = r32(handle);
    if (size < 21 || !valid(data, size) || r8(data + 20) > size - 21) {
      std::fprintf(stderr, "cocaine: truncated 68k DLOG resource\n");
      return false;
    }
    ClassicWindowResource window;
    for (u32 j = 0; j < 4; ++j) window.bounds[j] = (int16_t)r16(data + 2 * j);
    window.procedure = (int16_t)r16(data + 8);
    window.visible = r8(data + 10) != 0;
    window.go_away = r8(data + 12) != 0;
    window.refcon = (int32_t)r32(data + 14);
    window.title.assign(memory.begin() + data + 21,
                        memory.begin() + data + 21 + r8(data + 20));
    const u32 position_offset = (21 + r8(data + 20) + 1) & ~1u;
    if ((u32)size >= position_offset + 2)
      classic_auto_position(r16(data + position_offset), window.bounds,
          {0, 0, screen_height, screen_width}, (int16_t)r16(0xbaa),
          classic_window_titled(window.procedure) ? 19 : 0,
          app_window ? &app_window_bounds : nullptr);
    const u16 items_id = r16(data + 18);
    const ClassicResource* list = find(0x4449544c, items_id, true);
    if (!list) { w16(0xa60, (u16)-192); return true; }
    if (!get_resource(*list, handle)) return false;
    return create_dialog(sp, window, r32(sp + 4), r32(sp), handle, true,
                         sp + 10, 14, dialog_id, items_id);
  }

  bool new_dialog(u32 sp) {
    if ((sp & 1) || sp < 20 || !valid(sp - 20, 54) || !dialog_strings[0]) {
      std::fprintf(stderr, "cocaine: invalid 68k NewDialog stack or uninitialized Dialog Manager\n");
      return false;
    }
    w32(sp + 30, 0);
    const u32 title = r32(sp + 18), rect = r32(sp + 22);
    if ((rect & 1) || rect < 0x1000 || !valid(rect, 8) ||
        title < 0x1000 || !valid(title, 1) || !valid(title, (u32)r8(title) + 1)) {
      std::fprintf(stderr, "cocaine: invalid 68k NewDialog bounds or title\n");
      return false;
    }
    ClassicWindowResource window;
    for (u32 i = 0; i < 4; ++i) window.bounds[i] = (int16_t)r16(rect + i * 2);
    window.title.assign(memory.begin() + title + 1, memory.begin() + title + 1 + r8(title));
    window.visible = r8(sp + 16) != 0;
    window.procedure = (int16_t)r16(sp + 14);
    window.go_away = r8(sp + 8) != 0;
    window.refcon = (int32_t)r32(sp + 4);
    return create_dialog(sp, window, r32(sp + 26), r32(sp + 10), r32(sp), false,
                         sp + 30, 34);
  }

  bool create_dialog(u32 sp, const ClassicWindowResource& window, u32 storage,
                     u32 behind, u32 handle, bool resource_template,
                     u32 output, u32 argument_bytes, u16 dialog_id = 0, u16 items_id = 0) {
    const int list_size = handle_size(handle);
    const u32 list_data = list_size >= 2 ? r32(handle) : 0;
    if (list_size < 2 || !valid(list_data, list_size) ||
        std::any_of(dialogs.begin(), dialogs.end(),
                    [handle](const Dialog& dialog) { return dialog.items == handle; })) {
      std::fprintf(stderr, "cocaine: invalid 68k dialog item-list handle 0x%08x\n", handle);
      return false;
    }
    const int count = (int16_t)r16(list_data) + 1;
    if (count < 0 || count > (list_size - 2) / 14) {
      std::fprintf(stderr, "cocaine: invalid 68k dialog item-list count\n");
      return false;
    }
    Dialog dialog;
    size_t offset = 2;
    for (int i = 0; i < count; ++i) {
      if (offset > (size_t)list_size || (size_t)list_size - offset < 14) {
        std::fprintf(stderr, "cocaine: truncated 68k dialog item list\n");
        return false;
      }
      const u32 item = list_data + (u32)offset;
      const u8 type = r8(item + 12) & 127, length = r8(item + 13);
      const size_t extent = 14 + length + (length & 1);
      if (extent > (size_t)list_size - offset ||
          (type != 0 && type != 4 && type != 5 && type != 6 && type != 7 &&
           type != 8 && type != 16 && type != 32 && type != 64) ||
          ((type == 7 || type == 32 || type == 64) && length != 2)) {
        std::fprintf(stderr, "cocaine: invalid or unsupported 68k DITL item type %u\n", type);
        return false;
      }
      if ((int16_t)r16(item + 4) >= (int16_t)r16(item + 8) ||
          (int16_t)r16(item + 6) >= (int16_t)r16(item + 10)) {
        std::fprintf(stderr, "cocaine: invalid 68k dialog item bounds\n");
        return false;
      }
      if (!resource_template && type == 0 && r32(item) &&
          ((r32(item) & 1) || r32(item) < 0x1000 || !valid(r32(item), 2))) {
        std::fprintf(stderr, "cocaine: invalid 68k NewDialog user-item procedure\n");
        return false;
      }
      dialog.offsets.push_back((u32)offset);
      offset += extent;
    }
    const std::vector<u8> contents(memory.begin() + list_data, memory.begin() + list_data + list_size);
    auto release = [&]() {
      for (u32 icon : dialog.owned_color_icons) dispose_color_icon(icon);
      for (u32 owned : dialog.owned) dispose_managed_handle(owned);
    };
    if (resource_template) {
      // GetNewDialog must not mutate the DITL resource template.
      if (new_handle(list_size, sp, false, dialog.items)) return true;
    } else {
      const auto resource = std::find_if(resource_handles.begin(), resource_handles.end(),
          [handle](const LoadedResource& entry) { return entry.handle == handle; });
      if (resource != resource_handles.end() && !detach_resource(handle)) return false;
      dialog.items = handle;
    }
    dialog.owned.push_back(dialog.items);
    std::copy(contents.begin(), contents.end(), memory.begin() + r32(dialog.items));
    for (u32 item_offset : dialog.offsets) {
      const u8 type = contents[item_offset + 12] & 127;
      const u8 length = contents[item_offset + 13];
      u32 item_handle = !resource_template && type == 0
                            ? r32(r32(dialog.items) + item_offset) : 0;
      if (type >= 4 && type <= 7) {
        u32 template_data = 0, popup_menu = 0;
        u16 procedure = type - 4;
        int16_t title_width = 0;
        if (type == 7) {
          const u16 id = (u16(contents[item_offset + 14]) << 8) | contents[item_offset + 15];
          const auto* resource = find(0x434e544c, id, true); // 'CNTL'
          u32 resource_handle;
          if (!resource || !get_resource(*resource, resource_handle)) {
            std::fprintf(stderr, "cocaine: cannot load 68k CNTL resource %d\n", (int16_t)id);
            release();
            return false;
          }
          const int size = handle_size(resource_handle);
          template_data = r32(resource_handle);
          if (size < 23 || !valid(template_data, size) ||
              r8(template_data + 22) > size - 23) {
            std::fprintf(stderr, "cocaine: invalid 68k CNTL resource\n");
            release();
            return false;
          }
          procedure = r16(template_data + 16);
          if (procedure > 2 && procedure != 16 && (procedure & ~15u) != 0x0800) {
            std::fprintf(stderr, "cocaine: unsupported 68k resource control procedure %u\n", procedure);
            release();
            return false;
          }
          if ((procedure & ~15u) == 0x0800) {
            if (!get_new_menu(sp, r16(template_data + 14), popup_menu) || !popup_menu) {
              std::fprintf(stderr, "cocaine: cannot load 68k popup control menu\n");
              release();
              return false;
            }
            title_width = (int16_t)r16(template_data + 8);
            if (title_width < 0) {
              std::fprintf(stderr, "cocaine: invalid 68k popup control title width\n");
              release();
              return false;
            }
          }
        }
        if (new_handle(296, sp, true, item_handle)) { release(); return true; }
        dialog.owned.push_back(item_handle);
        const u32 control = r32(item_handle);
        std::copy_n(contents.begin() + item_offset + 4, 8, memory.begin() + control + 8);
        w16(control + 20, 0); w16(control + 22, 1);
        memory[control + 16] = 255;
        memory[control + 17] = (contents[item_offset + 12] & 128) ? 255 : 0;
        memory[control + 40] = length;
        std::copy_n(contents.begin() + item_offset + 14, length, memory.begin() + control + 41);
        if (type == 7) {
          w16(control + 18, r16(template_data + 8));
          w16(control + 20, r16(template_data + 14));
          w16(control + 22, r16(template_data + 12));
          memory[control + 16] = r8(template_data + 10) ? 255 : 0;
          w32(control + 36, r32(template_data + 18));
          const u8 title_length = r8(template_data + 22);
          memory[control + 40] = title_length;
          std::copy_n(memory.begin() + template_data + 23, title_length,
                      memory.begin() + control + 41);
          if (popup_menu) {
            u32 address;
            std::vector<u32> entries;
            if (!menu_items(popup_menu, address, entries) || entries.size() > 32767) {
              std::fprintf(stderr, "cocaine: invalid 68k popup control menu size\n");
              release();
              return false;
            }
            const u16 first = entries.empty() ? 0 : 1;
            w16(control + 18, first);
            w16(control + 20, first);
            w16(control + 22, (u16)entries.size());
            u32 data_handle;
            if (new_handle(6, sp, true, data_handle)) { release(); return true; }
            dialog.owned.push_back(data_handle);
            w32(r32(data_handle), popup_menu);
            w16(r32(data_handle) + 4, r16(address));
            w32(control + 28, data_handle);
          }
          dialog.resource_controls.push_back({item_handle, popup_menu, procedure, title_width});
        }
      } else if (type == 8 || type == 16) {
        std::vector<u8> text;
        for (u32 j = 0; j < length; ++j) {
          const u8 c = contents[item_offset + 14 + j];
          if (c == '^' && j + 1 < length && contents[item_offset + 15 + j] >= '0' &&
              contents[item_offset + 15 + j] <= '3') {
            const u32 string = r32(dialog_strings[contents[item_offset + 15 + j++] - '0']);
            if (!valid(string, 1) || !valid(string + 1, r8(string))) { release(); return false; }
            text.insert(text.end(), memory.begin() + string + 1, memory.begin() + string + 1 + r8(string));
          } else text.push_back(c);
        }
        if (new_handle((u32)text.size(), sp, false, item_handle)) { release(); return true; }
        dialog.owned.push_back(item_handle);
        std::copy(text.begin(), text.end(), memory.begin() + r32(item_handle));
      } else if (type == 32 || type == 64) {
        const u16 id = (u16(contents[item_offset + 14]) << 8) | contents[item_offset + 15];
        bool color_icon = false;
        if (type == 32) {
          if (!get_color_icon(sp, id, item_handle, true)) { release(); return false; }
          if (item_handle) {
            color_icon = true;
            dialog.owned_color_icons.push_back(item_handle);
          }
        }
        if (!item_handle &&
            (!get_dialog_resource(type == 32 ? 0x49434f4e : 0x50494354, id, item_handle) ||
             !item_handle)) {
          std::fprintf(stderr, "cocaine: cannot load 68k dialog %s resource %d\n",
                       type == 32 ? "ICON" : "PICT", (int16_t)id);
          release();
          return false;
        }
        if (type == 32 && !color_icon &&
            (handle_size(item_handle) < 128 || !valid(r32(item_handle), 128))) {
          std::fprintf(stderr, "cocaine: invalid 68k dialog ICON resource %d\n", (int16_t)id);
          release();
          return false;
        }
      }
      w32(r32(dialog.items) + item_offset, item_handle);
    }
    if (!create_color_window(sp, window, storage, behind, nullptr, dialog.window,
                             170, argument_bytes)) {
      release();
      return false;
    }
    w16(dialog.window + 108, 2);
    w32(dialog.window + 156, dialog.items);
    w16(dialog.window + 164, 0xffff);
    w16(dialog.window + 168, 1);
    u32 last_control = 0;
    for (u32 item_offset : dialog.offsets) {
      const u32 item = r32(dialog.items) + item_offset;
      const u8 type = r8(item + 12) & 127;
      if (type >= 4 && type <= 7) {
        const u32 control = r32(item);
        w32(r32(control), last_control);
        w32(r32(control) + 4, dialog.window);
        last_control = control;
      }
    }
    w32(dialog.window + 140, last_control);
    const u32 saved_port = r32(graf_global);
    w32(graf_global, dialog.window);
    w32(sp - 20, dialog.window + 16);
    w32(sp - 16, dialog.window + 16);
    const bool text_ready = te_new(sp - 20);
    w32(graf_global, saved_port);
    if (!text_ready || !(dialog.text_edit = r32(sp - 12))) {
      const u32 saved_argument = r32(sp);
      w32(sp, dialog.window);
      const bool disposed = dispose_window(sp);
      m68k_set_reg(M68K_REG_SP, sp);
      w32(sp, saved_argument);
      release();
      return text_ready && disposed;
    }
    dialog.owned.push_back(dialog.text_edit);
    dialog.owned.push_back(r32(r32(dialog.text_edit) + 62));
    w32(dialog.window + 160, dialog.text_edit);
    const u32 address = dialog.window;
    if (resource_template && !dialog_colors(dialog, dialog_id, items_id)) return false;
    dialogs.push_back(std::move(dialog));
    if (!paint_dialog_background(dialogs.back(), sp)) return false;
    for (size_t i = 0; i < dialogs.back().offsets.size(); ++i) {
      const u32 item = r32(dialogs.back().items) + dialogs.back().offsets[i];
      if (r8(item + 12) == 16) {
        if (!select_dialog_text(address, (int)i + 1, 0, 32767, sp)) return false;
        break;
      }
    }
    w32(output, address);
    w16(0xa60, 0);
    return true;
  }

  bool dispose_dialog(u32 sp) {
    if ((sp & 1) || !valid(sp, 4)) return false;
    Dialog* dialog = dialog_state(r32(sp));
    if (!dialog) return false;
    const u32 window = dialog->window;
    const u32 text_edit = dialog->text_edit;
    const auto owned = dialog->owned;
    const auto owned_color_icons = dialog->owned_color_icons;
    if (!dispose_window(sp)) return false;
    for (u32 icon : owned_color_icons)
      if (!dispose_color_icon(icon)) return false;
    for (u32 handle : owned)
      if (dispose_managed_handle(handle)) return false;
    text_edits.erase(text_edit);
    std::erase_if(dialogs, [window](const Dialog& item) { return item.window == window; });
    return synchronize_integrated();
  }

  bool get_set_dialog_item(u32 sp, bool set) {
    if ((sp & 1) || !valid(sp, set ? 16 : 18)) return false;
    u32 item;
    const u32 window = r32(sp + (set ? 12 : 14));
    if (!dialog_item(window, (int16_t)r16(sp + (set ? 10 : 12)), item)) return false;
    const u32 rect = r32(sp);
    if ((rect & 1) || !valid(rect, 8)) return false;
    if (set) {
      const u16 type = r16(sp + 8);
      if ((type & ~255u) || ((type & 127) != 0 && (type & 127) != 4 &&
          (type & 127) != 5 && (type & 127) != 6 && (type & 127) != 8 &&
          (type & 127) != 7 && (type & 127) != 16 && (type & 127) != 32 &&
          (type & 127) != 64)) return false;
      w32(item, r32(sp + 4));
      memory[item + 12] = (u8)type;
      std::copy_n(memory.begin() + rect, 8, memory.begin() + item + 4);
    } else {
      const u32 item_out = r32(sp + 4), type_out = r32(sp + 8);
      if ((item_out & 1) || (type_out & 1) || !valid(item_out, 4) || !valid(type_out, 2))
        return false;
      w32(item_out, r32(item)); w16(type_out, r8(item + 12));
      std::copy_n(memory.begin() + item + 4, 8, memory.begin() + rect);
    }
    return true;
  }

  bool dialog_text(u32 sp, bool set) {
    if ((sp & 1) || !valid(sp, 8)) return false;
    const u32 text = r32(sp), handle = r32(sp + 4);
    const int size = handle_size(handle);
    if (size < 0 || !valid(text, set ? 1 : 256)) return false;
    if (set) {
      const u32 length = r8(text);
      if (!valid(text + 1, length)) return false;
      const std::vector<u8> contents(memory.begin() + text + 1, memory.begin() + text + 1 + length);
      if (set_handle_size(handle, length, sp)) return false;
      std::copy(contents.begin(), contents.end(), memory.begin() + r32(handle));
    } else {
      const u32 length = std::min(size, 255);
      if (!valid(r32(handle), length)) return false;
      memory[text] = length;
      std::copy_n(memory.begin() + r32(handle), length, memory.begin() + text + 1);
    }
    return true;
  }

  bool dialog_items(u32 window, std::vector<ClassicIntegratedAlertItem>& items,
                    std::vector<std::pair<u32, int16_t>>& callbacks, bool redraw = true) {
    Dialog* dialog = dialog_state(window);
    if (!dialog) return false;
    for (size_t i = 0; i < dialog->offsets.size(); ++i) {
      u32 item;
      if (!dialog_item(window, (int)i + 1, item)) return false;
      const u8 type = r8(item + 12) & 127;
      ClassicIntegratedAlertItem entry{(int16_t)(i + 1), type, !(r8(item + 12) & 128), {}, {}};
      for (u32 j = 0; j < 4; ++j) entry.bounds[j] = (int16_t)r16(item + 4 + 2 * j);
      const u32 handle = r32(item);
      if (type == 0) {
        if (handle) {
          if ((handle & 1) || handle < 0x1000 || !valid(handle, 2)) return false;
          callbacks.emplace_back(handle, entry.number);
        }
      } else if (type >= 4 && type <= 7) {
        if (handle_size(handle) < 296) return false;
        const u32 control = r32(handle);
        if (!valid(control, 296)) return false;
        entry.text.assign(memory.begin() + control + 41,
                          memory.begin() + control + 41 + r8(control + 40));
        entry.value = (int16_t)r16(control + 18);
        entry.visible = r8(control + 16) != 0;
        entry.enabled = entry.enabled && r8(control + 17) != 255;
        if (type == 7) {
          const auto resource = std::find_if(
              dialog->resource_controls.begin(), dialog->resource_controls.end(),
              [handle](const auto& item) { return item.handle == handle; });
          if (resource == dialog->resource_controls.end()) {
            std::fprintf(stderr, "cocaine: invalid 68k resource control handle\n");
            return false;
          }
          if (resource->menu) {
            u32 list, size;
            std::unordered_set<u16> path;
            if (!menu_list_contents(menu_handle, list, size) ||
                !integrated_menu_items(list, size, resource->menu, path, entry.menu_items))
              return false;
            entry.popup_title_width = resource->title_width;
          } else if (resource->procedure == 16) {
            entry.type = 0; // scroll bar: inert user-item surface for the presenter
          } else entry.type = (u8)(4 + resource->procedure);
        }
      } else if (type == 8 || type == 16) {
        const int size = handle_size(handle);
        if (size < 0 || !valid(r32(handle), size)) return false;
        entry.text.assign(memory.begin() + r32(handle), memory.begin() + r32(handle) + size);
        if (type == 8 && i < dialog->styles.size() && dialog->styles[i].flags) {
          if (redraw && !draw_dialog_text(window, entry, dialog->styles[i],
                                         m68k_get_reg(nullptr, M68K_REG_SP))) return false;
          entry.guest_drawn = true;
        }
        if (type == 16 && r16(window + 164) == i) {
          entry.selection_start = dialog->selection_start;
          entry.selection_end = dialog->selection_end;
        }
      } else if (type == 32) {
        if (redraw && !draw_dialog_icon(m68k_get_reg(nullptr, M68K_REG_SP), handle, entry.bounds))
          return false;
        // Reuse the presenter's transparent user-item hit surface for enabled icons.
        if (entry.enabled) entry.type = 0;
      } else if (type == 64) {
        if (redraw && !draw_picture_in_port(m68k_get_reg(nullptr, M68K_REG_SP), handle, entry.bounds))
          return false;
        if (entry.enabled) entry.type = 0;
      }
      items.push_back(std::move(entry));
    }
    return true;
  }

  // ShowDialogItem/HideDialogItem(theDialog, itemNo): hidden items sit 16384 pixels to the right.
  bool show_hide_dialog_item(u32 sp, bool show) {
    if ((sp & 1) || !valid(sp, 6)) {
      std::fprintf(stderr, "cocaine: invalid 68k Show/HideDialogItem stack\n");
      return false;
    }
    const int item_number = (int16_t)r16(sp);
    const u32 window = r32(sp + 2);
    for (const auto& dialog : dialogs) {
      if (dialog.window != window) continue;
      if (item_number < 1 || (size_t)item_number > dialog.offsets.size()) return true;
      const u32 item = r32(dialog.items) + dialog.offsets[item_number - 1];
      const bool hidden = (int16_t)r16(item + 6) >= 16384;
      if (hidden == !show) return true;
      const int delta = show ? -16384 : 16384;
      w16(item + 6, (u16)((int16_t)r16(item + 6) + delta));
      w16(item + 10, (u16)((int16_t)r16(item + 10) + delta));
      const u8 type = r8(item + 12) & 127;
      if (type >= 4 && type <= 7) {
        const u32 handle = r32(item);
        if (handle_size(handle) >= 296 && valid(r32(handle), 296)) memory[r32(handle) + 16] = show ? 255 : 0;
      }
      return true;
    }
    std::fprintf(stderr, "cocaine: 68k Show/HideDialogItem on an unknown dialog 0x%08x\n", window);
    return false;
  }

  bool dialog_control(u32 handle, u32& control) {
    const auto standalone = std::find_if(standalone_controls.begin(), standalone_controls.end(),
        [handle](const StandaloneControl& item) { return item.handle == handle; });
    if (standalone != standalone_controls.end()) {
      if (handle_size(handle) >= 296) {
        control = r32(handle);
        if (valid(control, 296) && r32(control + 4) == standalone->owner &&
            known_window(standalone->owner)) return true;
      }
      std::fprintf(stderr, "cocaine: invalid 68k standalone control record\n");
      return false;
    }
    for (const auto& dialog : dialogs) {
      for (u32 offset : dialog.offsets) {
        const u32 item = r32(dialog.items) + offset;
        const u8 type = r8(item + 12) & 127;
        if (type >= 4 && type <= 7 && r32(item) == handle && handle_size(handle) >= 296) {
          control = r32(handle);
          return valid(control, 296) && r32(control + 4) == dialog.window;
        }
      }
    }
    std::fprintf(stderr, "cocaine: unsupported or invalid 68k dialog control\n");
    return false;
  }

  bool control_list(u32 window, std::vector<u32>& list) {
    if (!known_window(window) || !window_list_intact()) return false;
    u32 handle = r32(window + 140);
    while (handle) {
      if (std::find(list.begin(), list.end(), handle) != list.end()) {
        std::fprintf(stderr, "cocaine: cyclic 68k control list\n");
        return false;
      }
      u32 control;
      if (!dialog_control(handle, control) || r32(control + 4) != window) {
        std::fprintf(stderr, "cocaine: invalid 68k window control list\n");
        return false;
      }
      list.push_back(handle);
      handle = r32(control);
    }
    for (const auto& item : standalone_controls)
      if (item.owner == window && std::find(list.begin(), list.end(), item.handle) == list.end()) {
        std::fprintf(stderr, "cocaine: missing 68k control in window list\n");
        return false;
      }
    return true;
  }

  bool new_control(u32 sp) {
    if ((sp & 1) || !valid(sp, 30)) {
      std::fprintf(stderr, "cocaine: invalid 68k NewControl stack\n");
      return false;
    }
    const u32 window = r32(sp + 22), rect = r32(sp + 18), title = r32(sp + 14);
    const u16 procedure = r16(sp + 4);
    if (!known_window(window) || (rect & 1) || rect < 0x1000 || !valid(rect, 8) ||
        title < 0x1000 || !valid(title, 1) || !valid(title, u32(r8(title)) + 1)) {
      std::fprintf(stderr, "cocaine: invalid 68k NewControl window, bounds or title\n");
      return false;
    }
    if (!(procedure == 0 || procedure == 1 || procedure == 2 ||
          procedure == 8 || procedure == 9 || procedure == 10 || procedure == 16)) {
      std::fprintf(stderr, "cocaine: unsupported 68k NewControl procedure %u\n", procedure);
      return false;
    }
    const int16_t minimum = (int16_t)r16(sp + 8), maximum = (int16_t)r16(sp + 6);
    if (minimum > maximum) {
      std::fprintf(stderr, "cocaine: unsupported 68k NewControl value range\n");
      return false;
    }
    std::vector<u32> list;
    if (!control_list(window, list)) return false;
    std::array<u8, 8> bounds;
    std::copy_n(memory.begin() + rect, bounds.size(), bounds.begin());
    const std::vector<u8> text(memory.begin() + title, memory.begin() + title + r8(title) + 1);
    const u16 value = r16(sp + 10);
    const bool visible = r8(sp + 12) != 0;
    const u32 reference = r32(sp);
    w32(sp + 26, 0);
    u32 handle;
    const int error = new_handle(296, sp, true, handle);
    w16(0x220, (u16)error);
    if (error) return true;
    list.clear();
    if (!control_list(window, list)) {
      dispose_managed_handle(handle);
      return false;
    }
    const u32 control = r32(handle);
    w32(control, r32(window + 140));
    w32(control + 4, window);
    std::copy(bounds.begin(), bounds.end(), memory.begin() + control + 8);
    w8(control + 16, visible ? 255 : 0);
    w16(control + 18, value);
    w16(control + 20, (u16)minimum);
    w16(control + 22, (u16)maximum);
    w32(control + 36, reference);
    std::copy(text.begin(), text.end(), memory.begin() + control + 40);
    standalone_controls.push_back({handle, window, procedure});
    w32(window + 140, handle);
    w32(sp + 26, handle);
    if (!standalone_control_warning) {
      std::fprintf(stderr, "cocaine: 68k NewControl records control state; "
                           "standalone control drawing and tracking are unsupported\n");
      standalone_control_warning = true;
    }
    return true;
  }

  bool dispose_control(u32 handle) {
    const auto found = std::find_if(standalone_controls.begin(), standalone_controls.end(),
        [handle](const StandaloneControl& item) { return item.handle == handle; });
    if (found == standalone_controls.end()) {
      std::fprintf(stderr, "cocaine: unsupported or invalid 68k DisposeControl handle\n");
      return false;
    }
    if (handle == grow_zone_protected_handle) return false;
    const u32 window = found->owner;
    std::vector<u32> list;
    if (!control_list(window, list)) return false;
    const auto position = std::find(list.begin(), list.end(), handle);
    if (position == list.end()) return false;
    const u32 link = position == list.begin() ? window + 140 : r32(*(position - 1));
    const u32 next = r32(r32(handle));
    standalone_controls.erase(found);
    if (dispose_managed_handle(handle)) return false;
    w32(link, next);
    return true;
  }

  bool kill_standalone_controls(u32 window, bool all) {
    if (std::none_of(standalone_controls.begin(), standalone_controls.end(),
                     [window](const StandaloneControl& item) { return item.owner == window; }))
      return !all || (known_window(window) && r32(window + 140) == 0);
    std::vector<u32> list;
    if (!control_list(window, list)) return false;
    if (all && std::any_of(list.begin(), list.end(), [&](u32 handle) {
          return std::none_of(standalone_controls.begin(), standalone_controls.end(),
              [handle](const StandaloneControl& item) { return item.handle == handle; });
        })) {
      std::fprintf(stderr, "cocaine: KillControls on 68k dialog items is unsupported\n");
      return false;
    }
    for (u32 handle : list)
      if (std::any_of(standalone_controls.begin(), standalone_controls.end(),
                      [handle](const StandaloneControl& item) { return item.handle == handle; }) &&
          !dispose_control(handle)) return false;
    return true;
  }

  bool dialog_control_operation(u32 sp, u16 op, u32& pop) {
    pop = op == 0xa960 ? 4 : op == 0xa95e || op == 0xa95f ? 8 : 6;
    if ((sp & 1) || !valid(sp, pop + (op == 0xa960 ? 2 : 0))) return false;
    const u32 handle = r32(sp + (op == 0xa960 ? 0 : pop - 4));
    u32 control;
    if (!dialog_control(handle, control)) return false;
    if (op == 0xa960) w16(sp + 4, r16(control + 18));
    else if (op == 0xa963) {
      if ((int16_t)r16(control + 20) > (int16_t)r16(control + 22)) {
        std::fprintf(stderr, "cocaine: invalid 68k control value range\n");
        return false;
      }
      w16(control + 18, (u16)std::clamp<int>((int16_t)r16(sp),
          (int16_t)r16(control + 20), (int16_t)r16(control + 22)));
    } else if (op == 0xa95d) memory[control + 17] = (u8)r16(sp);
    else {
      const u32 text = r32(sp);
      if (!valid(text, op == 0xa95e ? 256 : 1)) return false;
      const u32 from = op == 0xa95e ? control + 40 : text;
      const u32 to = op == 0xa95e ? text : control + 40;
      const u32 length = r8(from) + 1u;
      if (!valid(from, length)) return false;
      std::memmove(memory.data() + to, memory.data() + from, length);
    }
    return true;
  }

  bool modal_dialog(u32 window, u32 sp, int16_t& selected, ClassicInputEvent& event) {
    std::vector<ClassicIntegratedAlertItem> items;
    std::vector<std::pair<u32, int16_t>> callbacks;
    if (!integrated || !dialog_items(window, items, callbacks, false) ||
        !synchronize_integrated() ||
        !integrated->run_dialog(window, items, (int16_t)r16(window + 168), selected, event))
      return false;
    const auto hit = std::find_if(items.begin(), items.end(), [selected](const auto& item) {
      return item.number == selected && item.visible && item.enabled &&
          item.type != 8 && item.type != 64;
    });
    if (hit == items.end()) return false;
    for (const auto& entry : items) {
      if (entry.type == 7) {
        u32 item;
        if (!dialog_item(window, entry.number, item)) return false;
        const u32 control = r32(r32(item));
        if (entry.value < (int16_t)r16(control + 20) ||
            entry.value > (int16_t)r16(control + 22)) {
          std::fprintf(stderr, "cocaine: invalid 68k popup control selection\n");
          return false;
        }
        w16(control + 18, (u16)entry.value);
        continue;
      }
      if (entry.type != 16) continue;
      u32 item;
      if (!dialog_item(window, entry.number, item)) return false;
      const u32 handle = r32(item);
      if (set_handle_size(handle, (u32)entry.text.size(), sp)) return false;
      std::copy(entry.text.begin(), entry.text.end(), memory.begin() + r32(handle));
    }
    if ((int16_t)r16(window + 164) >= 0) {
      const auto* dialog = dialog_state(window);
      if (!select_dialog_text(window, r16(window + 164) + 1, dialog->selection_start,
                              dialog->selection_end, sp)) return false;
    }
    return true;
  }

  bool select_dialog_text(u32 window, int number, int start, int end, u32 sp) {
    u32 item;
    if (!dialog_item(window, number, item) || (r8(item + 12) & 127) != 16 ||
        start < 0 || end < start) return false;
    Dialog* dialog = dialog_state(window);
    const int size = handle_size(r32(item));
    if (size < 0 || size > 32767) return false;
    const u32 text = r32(r32(item));
    if (!valid(text, size)) return false;
    const std::vector<u8> contents(memory.begin() + text, memory.begin() + text + size);
    u32 record;
    if (!te_record(dialog->text_edit, record)) return false;
    std::copy_n(memory.begin() + item + 4, 8, memory.begin() + record);
    std::copy_n(memory.begin() + item + 4, 8, memory.begin() + record + 8);
    if (!te_replace(dialog->text_edit, sp, 0, r16(record + 60), contents) ||
        !te_record(dialog->text_edit, record)) return false;
    w16(window + 164, (u16)(number - 1));
    w16(window + 166, 1);
    w16(record + 32, (u16)std::min(start, size));
    w16(record + 34, (u16)std::min(end, size));
    dialog->selection_start = (int16_t)start;
    dialog->selection_end = (int16_t)end;
    return true;
  }

  struct AlertPlan {
    ClassicWindowResource window;
    u32 filter = 0, sound_proc = 0;
    u16 ditl_id = 0, position = 0, stage = 0;
    int16_t standard_icon = -1;
    bool ready = false;
  };

  bool prepare_alert(u32 sp, AlertPlan& plan) {
    if ((sp & 1) || !valid(sp, 8) || !dialog_strings[0]) {
      std::fprintf(stderr, "cocaine: invalid 68k Alert stack or uninitialized Dialog Manager\n");
      return false;
    }
    const u32 filter = r32(sp);
    const u16 id = r16(sp + 4);
    if (filter && ((filter & 1) || filter < 0x1000 || !valid(filter, 2) ||
                   sp < 128 || !valid(sp - 128, 136))) {
      std::fprintf(stderr, "cocaine: invalid 68k Alert modal filter or callback stack\n");
      return false;
    }
    const ClassicResource* resource = find(0x414c5254, id, true); // 'ALRT'
    if (!resource) {
      w16(0xa60, (u16)-192);
      w16(sp + 6, (u16)-1);
      return true;
    }
    u32 handle;
    if (!get_resource(*resource, handle)) return false;
    const int size = handle_size(handle);
    const u32 data = r32(handle);
    if (size < 12 || !valid(data, size)) {
      std::fprintf(stderr, "cocaine: truncated 68k ALRT resource\n");
      return false;
    }
    for (u32 i = 0; i < 4; ++i) plan.window.bounds[i] = (int16_t)r16(data + 2 * i);
    plan.filter = filter;
    plan.ditl_id = r16(data + 8);
    plan.position = size >= 14 ? r16(data + 12) : 0;
    const u16 stages = r16(data + 10);
    const u16 count = r16(0xa98) == id ? r16(0xa9a) : 0;
    if (count > 3) {
      std::fprintf(stderr, "cocaine: invalid 68k alert stage %u\n", count);
      return false;
    }
    plan.stage = (stages >> (4 * count)) & 15;
    w16(0xa98, id);
    // ACount is also the inline GetAlertStage/ResetAlertStage storage.
    w16(0xa9a, std::min<unsigned>(count + 1, 3));
    plan.sound_proc = r32(0xa9c);
    plan.ready = true;
    return true;
  }

  bool finish_alert(u32 sp, AlertPlan& plan, bool trace, u32& filtered_dialog) {
    filtered_dialog = 0;
    const u16 stage = plan.stage, ditl_id = plan.ditl_id, position = plan.position;
    const u32 filter = plan.filter;
    ClassicWindowResource& window = plan.window;
    // The host beep API does not guarantee that rapid requests play as distinct sounds.
    if (plan.sound_proc == kUnsupportedCallback) {
      for (unsigned i = 0; i < (stage & 3); ++i) {
        if (!quickdraw || !quickdraw->alert_sound()) {
          std::fprintf(stderr, "cocaine: 68k system alert sound is unavailable\n");
          return false;
        }
      }
    }
    if (!(stage & 4)) {
      w16(sp + 6, (u16)-1);
      w16(0xa60, 0);
      return true;
    }
    const ClassicResource* list = find(0x4449544c, ditl_id, true); // 'DITL'
    if (!list) {
      std::fprintf(stderr, "cocaine: missing 68k alert DITL ID %d\n", (int)(int16_t)ditl_id);
      return false;
    }
    u32 handle;
    if (!get_resource(*list, handle)) return false;
    const int list_size = handle_size(handle);
    const u32 list_data = r32(handle);
    if (list_size < 2 || !valid(list_data, list_size)) {
      std::fprintf(stderr, "cocaine: truncated 68k alert DITL resource\n");
      return false;
    }
    const int count = (int16_t)r16(list_data) + 1;
    if (count < 0 || count > (list_size - 2) / 14) {
      std::fprintf(stderr, "cocaine: invalid 68k alert DITL item count\n");
      return false;
    }
    std::vector<ClassicIntegratedAlertItem> items;
    size_t offset = 2;
    for (int i = 0; i < count; ++i) {
      if (offset > (size_t)list_size || (size_t)list_size - offset < 14) {
        std::fprintf(stderr, "cocaine: truncated 68k alert item\n");
        return false;
      }
      const u32 item = list_data + (u32)offset;
      const u8 type = r8(item + 12) & 0x7f, length = r8(item + 13);
      const size_t item_size = 14 + length + (length & 1);
      if (item_size > (size_t)list_size - offset ||
          (type != 4 && type != 8 && type != 32 && type != 64) ||
          ((type == 32 || type == 64) && length != 2)) {
        std::fprintf(stderr, "cocaine: invalid or unsupported 68k alert item type %u\n", type);
        return false;
      }
      ClassicIntegratedAlertItem entry{(int16_t)(i + 1), type, !(r8(item + 12) & 0x80), {}, {}};
      for (u32 j = 0; j < 4; ++j) entry.bounds[j] = (int16_t)r16(item + 4 + 2 * j);
      if (entry.bounds[0] >= entry.bounds[2] || entry.bounds[1] >= entry.bounds[3]) {
        std::fprintf(stderr, "cocaine: invalid 68k alert item bounds\n");
        return false;
      }
      for (u32 j = 0; j < length; ++j) {
        const u8 c = r8(item + 14 + j);
        if (type == 8 && c == '^' && j + 1 < length &&
            r8(item + 15 + j) >= '0' && r8(item + 15 + j) <= '3') {
          const u32 index = r8(item + 15 + j++) - '0';
          if (r32(dialog_strings[index]) != dialog_addresses[index]) {
            std::fprintf(stderr, "cocaine: invalid 68k alert parameter string\n");
            return false;
          }
          const u32 string = dialog_addresses[index];
          entry.text.insert(entry.text.end(), memory.begin() + string + 1,
                            memory.begin() + string + 1 + r8(string));
        } else entry.text.push_back(c);
      }
      items.push_back(std::move(entry));
      offset += item_size;
    }
    if (trace) {
      for (const auto& item : items) {
        if (item.type != 4 && item.type != 8) continue;
        std::fprintf(stderr, "cocaine: 68k Alert DITL %d item %d text=\"",
                     (int)(int16_t)ditl_id, (int)item.number);
        for (u8 c : item.text) {
          if (c == '"' || c == '\\') std::fprintf(stderr, "\\%c", c);
          else if (c >= 32 && c < 127) std::fputc(c, stderr);
          else std::fprintf(stderr, "\\x%02x", c);
        }
        std::fprintf(stderr, "\"\n");
      }
    }
    if (!integrated || !quickdraw) {
      std::fprintf(stderr, "cocaine: 68k Alert requires integrated QuickDraw presentation\n");
      return false;
    }
    window.visible = true;
    window.procedure = 1;
    classic_auto_position(position, window.bounds, {0, 0, screen_height, screen_width},
                          (int16_t)r16(0xbaa), 0,
                          app_window ? &app_window_bounds : nullptr);
    if (int(window.bounds[2]) - window.bounds[0] <= 0 ||
        int(window.bounds[2]) - window.bounds[0] > INT16_MAX ||
        int(window.bounds[3]) - window.bounds[1] <= 0 ||
        int(window.bounds[3]) - window.bounds[1] > INT16_MAX) {
      std::fprintf(stderr, "cocaine: invalid 68k alert bounds\n");
      return false;
    }
    const u32 saved_port = r32(graf_global), saved_device = current_device;
    u32 dialog = 0;
    if (filter) {
      if (!create_dialog(sp, window, 0, 0xffffffff, handle, true, sp - 24, 6, 0, ditl_id))
        return false;
      dialog = r32(sp - 24);
      if (!dialog) {
        std::fprintf(stderr, "cocaine: cannot allocate filtered 68k alert dialog\n");
        return false;
      }
      w16(dialog + 168, (stage & 8) ? 2 : 1);
    } else if (!create_color_window(sp, window, 0, 0xffffffff, nullptr, dialog)) return false;
    w16(dialog + 108, 2);
    w32(graf_global, dialog);
    current_device = color_device;
    int16_t selected = 0;
    const bool presented = [&]() {
      classic_region::Region clip;
      if (!valid_color_device() || !valid_color_port(clip)) return false;
      std::array<u8, 8> pen_pattern{}, background_pattern{}, pattern{};
      if (!color_patterns(dialog, pen_pattern, background_pattern)) return false;
      std::array<uint16_t, 3> foreground{}, background{};
      for (u32 i = 0; i < 3; ++i) {
        foreground[i] = r16(dialog + 36 + i * 2);
        background[i] = r16(dialog + 42 + i * 2);
      }
      const auto origin = color_bitmap_origin(dialog);
      const std::array<int16_t, 4> rect{0, 0,
          (int16_t)(window.bounds[2] - window.bounds[0]),
          (int16_t)(window.bounds[3] - window.bounds[1])};
      if (!quickdraw->draw_shape(ClassicShape::Rectangle, ClassicRectOperation::Erase, rect, {},
            clip_rectangles(clip, origin[0], origin[1]), 1, 1, 0, true,
            foreground, background, pen_pattern, background_pattern, pattern,
            color_port_pixels(dialog))) return false;
      if (plan.standard_icon >= 0) {
        u32 icon;
        if (!get_dialog_resource(0x49434f4e, (u16)plan.standard_icon, icon)) return false;
        if (!icon) {
          std::fprintf(stderr, "cocaine: missing 68k standard alert ICON ID %d\n",
                       plan.standard_icon);
          return false;
        }
        if (!draw_dialog_icon(sp, icon, {10, 20, 42, 52})) return false;
      }
      for (const auto& item : items) {
        if (item.type != 32 && item.type != 64) continue;
        const u16 id = (u16(item.text[0]) << 8) | item.text[1];
        u32 icon = 0;
        if (item.type == 32 && !get_color_icon(sp, id, icon, true)) return false;
        if (icon) {
          const bool drawn = plot_color_icon(sp, icon, item.bounds);
          const bool disposed = dispose_color_icon(icon);
          if (!drawn || !disposed) return false;
        } else {
          const u32 type = item.type == 32 ? 0x49434f4e : 0x50494354;
          if (!get_dialog_resource(type, id, handle)) return false;
          if (!handle) {
            std::fprintf(stderr, "cocaine: missing 68k alert %s ID %d\n",
                         item.type == 32 ? "ICON" : "PICT", (int)(int16_t)id);
            return false;
          }
          if (item.type == 64) {
            if (!draw_picture_in_port(sp, handle, item.bounds)) return false;
          } else {
            const int size = handle_size(handle);
            if (size < 128 || !valid(r32(handle), (u32)size)) {
              std::fprintf(stderr, "cocaine: invalid 68k alert ICON ID %d\n", (int)(int16_t)id);
              return false;
            }
            const std::array<int16_t, 4> bounds{0, 0, 32, 32};
            if (!quickdraw->copy_bitmap({memory.data() + r32(handle), 128}, 4,
                  ClassicBitmapFormat::Monochrome, 1, 0, {}, bounds, bounds, item.bounds,
                  clip_rectangles(clip, origin[0], origin[1]), foreground, background,
                  color_port_pixels(dialog))) return false;
          }
        }
      }
      if (!synchronize_integrated()) return false;
      if (filter) return integrated->draw_dialog(dialog, items);
      if (!integrated->run_alert(dialog, items, (stage & 8) ? 2 : 1, selected)) return false;
      const auto selection = std::find_if(items.begin(), items.end(), [selected](const auto& item) {
        return item.number == selected && (item.type == 4 || item.type == 32) && item.enabled;
      });
      if (selection == items.end()) {
        std::fprintf(stderr, "cocaine: invalid 68k alert selection\n");
        return false;
      }
      return true;
    }();
    bool disposed = true;
    if (!filter || !presented) {
      w32(sp, dialog);
      disposed = filter ? dispose_dialog(sp) : dispose_window(sp);
      w32(sp, filter);
    }
    w32(graf_global, saved_port);
    current_device = saved_device;
    const bool synchronized = synchronize_integrated();
    if (!presented || !disposed || !synchronized) return false;
    if (filter) {
      filtered_dialog = dialog;
      return true;
    }
    w16(sp + 6, (u16)selected);
    w16(0xa60, 0);
    return true;
  }

  // CheckUpdate draws a window's picture instead of reporting its update event.
  bool draw_window_pictures(u32 sp) {
    if (!quickdraw || updating_window || !window_list_intact()) return true;
    std::vector<u32> windows;
    if (app_window) windows.push_back(app_window);
    for (auto it = retained_windows.rbegin(); it != retained_windows.rend(); ++it)
      windows.push_back(it->address);
    for (const u32 window : windows) {
      const u32 picture = r32(window + 148);
      const u32 update_handle = r32(window + 122);
      if (!memory[window + 110] || !picture) continue;
      const auto port = std::find_if(color_ports.begin(), color_ports.end(),
          [window](const ColorPort& item) { return item.address == window; });
      classic_region::Region update, visible, local, restricted;
      std::string error;
      if (port == color_ports.end() || !color_port_handles_intact(*port) ||
          update_handle < 0x1000 || !read_region(update_handle, update) ||
          !read_region(port->handles[2], visible)) {
        std::fprintf(stderr, "cocaine: invalid 68k window picture update state\n");
        return false;
      }
      if (update.bands().empty()) continue;
      if (!offset_window_region(update, port->origin_h, port->origin_v, local) ||
          !classic_region::intersect(visible, local, restricted, &error) ||
          !write_region(port->handles[2], restricted, sp)) {
        std::fprintf(stderr, "cocaine: cannot restrict 68k window picture update: %s\n",
                     error.c_str());
        return false;
      }
      std::array<int16_t, 4> rect{};
      for (u32 n = 0; n < 4; ++n) rect[n] = (int16_t)r16(window + 16 + 2 * n);
      const u32 saved_port = r32(graf_global);
      const u32 saved_device = current_device;
      w32(graf_global, window);
      current_device = color_device;
      const bool drawn = !r32(picture) || draw_picture_in_port(sp, picture, rect);
      w32(graf_global, saved_port);
      current_device = saved_device;
      classic_region::Region clipping;
      if (!write_region(port->handles[2], visible, sp) || !drawn ||
          !valid_color_device() || (saved_port && !valid_color_port(clipping)) ||
          !write_region(update_handle, classic_region::Region{}, sp)) {
        std::fprintf(stderr, "cocaine: cannot draw 68k window picture\n");
        return false;
      }
    }
    return true;
  }

  bool window_picture(u32 sp, bool set) {
    if ((sp & 1) || !valid(sp, 8)) {
      std::fprintf(stderr, "cocaine: invalid 68k window picture stack\n");
      return false;
    }
    const u32 window = r32(sp + (set ? 4 : 0));
    if (!known_window(window)) {
      std::fprintf(stderr, "cocaine: invalid 68k window picture window\n");
      return false;
    }
    if (set) {
      const u32 picture = r32(sp);
      if (picture && handle_size(picture) < 10) {
        std::fprintf(stderr, "cocaine: invalid 68k window picture handle\n");
        return false;
      }
      w32(window + 148, picture);
    } else w32(sp + 4, r32(window + 148));
    m68k_set_reg(M68K_REG_SP, sp + (set ? 8 : 4));
    return true;
  }

  bool offset_window_region(const classic_region::Region& input, int dh, int dv,
                            classic_region::Region& output) const {
    std::string error;
    classic_region::Region intermediate = input;
    do {
      const int step_h = std::clamp(dh, -32768, 32767);
      const int step_v = std::clamp(dv, -32768, 32767);
      if (!classic_region::offset(intermediate, (int16_t)step_h, (int16_t)step_v,
                                  intermediate, &error)) {
        std::fprintf(stderr, "cocaine: cannot convert 68k window region coordinates: %s\n", error.c_str());
        return false;
      }
      dh -= step_h;
      dv -= step_v;
    } while (dh || dv);
    output = std::move(intermediate);
    return true;
  }

  bool window_visible_region(const classic_region::Region& bounds, bool visible,
                             int origin_h, int origin_v, classic_region::Region& result) const {
    if (!visible) {
      result = classic_region::Region{};
      return true;
    }
    // Windows show only on the desktop (GrayRgn): an application hiding the menu bar adds its
    // strip to GrayRgn, and its windows' visible regions then include it.
    classic_region::Region screen_region, clipped;
    std::string error;
    if (!read_region(r32(0x9ee), screen_region) ||
        !classic_region::intersect(bounds, screen_region, clipped, &error) ||
        !offset_window_region(clipped, origin_h, origin_v, result)) {
      std::fprintf(stderr, "cocaine: cannot determine 68k window visibility: %s\n", error.c_str());
      return false;
    }
    return true;
  }

  bool calc_vis_behind(u32 sp, u32 window, u32 clobbered) {
    if (!window_port) {
      std::fprintf(stderr, "cocaine: 68k CalcVisBehind requires InitWindows\n");
      return false;
    }
    if (!window) return true;
    if (window != app_window || r32(0x9d6) != app_window ||
        !valid(app_window, 156) || !window_list_intact()) {
      std::fprintf(stderr, "cocaine: invalid 68k CalcVisBehind window\n");
      return false;
    }
    if (updating_window) {
      std::fprintf(stderr, "cocaine: cannot recalculate 68k window visibility during BeginUpdate\n");
      return false;
    }
    const auto port = std::find_if(color_ports.begin(), color_ports.end(),
        [window](const ColorPort& item) { return item.address == window; });
    classic_region::Region damage;
    if (port == color_ports.end() || !color_port_handles_intact(*port) ||
        !read_region(clobbered, damage)) {
      std::fprintf(stderr, "cocaine: invalid 68k CalcVisBehind port or damage region\n");
      return false;
    }
    if (!memory[window + 110]) return true;
    const std::array<classic_region::Band, 1> screen = {
        classic_region::Band{0, screen_height, {{0, screen_width}}}};
    classic_region::Region content, gray, bounds, visible;
    std::string error;
    if (r32(window + 118) != window_content_region ||
        !read_region(window_content_region, content) || !read_region(r32(0x9ee), gray) ||
        !classic_region::make_region(screen, bounds, &error) ||
        !classic_region::intersect(content, gray, visible, &error) ||
        !classic_region::intersect(visible, bounds, visible, &error) ||
        !offset_window_region(visible, port->origin_h, port->origin_v, visible) ||
        !write_region(port->handles[2], visible, sp)) {
      std::fprintf(stderr, "cocaine: cannot calculate 68k window visibility: %s\n", error.c_str());
      return false;
    }
    return true;
  }

  bool window_update(u32 sp, bool begin) {
    if ((sp & 1) || !valid(sp, 4) || !window_list_intact()) {
      std::fprintf(stderr, "cocaine: invalid or unbalanced 68k %sUpdate\n", begin ? "Begin" : "End");
      return false;
    }
    const u32 window = r32(sp);
    auto retained = std::find_if(retained_windows.begin(), retained_windows.end(),
        [window](const RetainedWindow& item) { return item.address == window; });
    if (!known_window(window) ||
        (begin ? updating_window != 0 : updating_window != window)) {
      std::fprintf(stderr, "cocaine: invalid or unbalanced 68k %sUpdate\n", begin ? "Begin" : "End");
      return false;
    }
    const u32 update_handle = window == app_window ? window_update_region : retained->update;
    u32& saved_handle = window == app_window ? saved_visible_region : retained->saved_visible;
    if (r32(window + 122) != update_handle) {
      std::fprintf(stderr, "cocaine: invalid 68k window update region\n");
      return false;
    }
    const auto port = std::find_if(color_ports.begin(), color_ports.end(),
        [window](const ColorPort& item) { return item.address == window; });
    if (port == color_ports.end() || !color_port_handles_intact(*port)) return false;
    classic_region::Region visible, update, saved, local, result;
    if (begin) {
      if (!read_region(port->handles[2], visible) ||
          !read_region(update_handle, update) ||
          !offset_window_region(visible, -port->origin_h, -port->origin_v, saved) ||
          !offset_window_region(update, port->origin_h, port->origin_v, local)) return false;
      std::string error;
      if (!classic_region::intersect(visible, local, result, &error)) {
        std::fprintf(stderr, "cocaine: cannot intersect 68k update region: %s\n", error.c_str());
        return false;
      }
      if (!saved_handle) {
        const std::array<u32, 1> sizes = {10};
        std::array<u32, 1> handles{};
        if (!allocate_manager_handles("saved window visibility", sp, sizes, handles)) return false;
        saved_handle = handles[0];
        regions.push_back({saved_handle, r32(saved_handle), 12, false});
      }
      w32(0x9f2, saved_handle);
      if (!write_region(saved_handle, saved, sp) ||
          !write_region(port->handles[2], result, sp) ||
          !write_region(update_handle, classic_region::Region{}, sp)) return false;
      updating_window = window;
    } else {
      if (r32(0x9f2) != saved_handle) {
        std::fprintf(stderr, "cocaine: invalid 68k saved visible region\n");
        return false;
      }
      if (!read_region(saved_handle, saved) ||
          !offset_window_region(saved, port->origin_h, port->origin_v, local) ||
          !write_region(port->handles[2], local, sp)) return false;
      updating_window = 0;
    }
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  bool change_window_update(u32 sp, bool rectangle, bool invalidate) {
    if ((sp & 1) || !valid(sp, 4) || !graf_initialized || !window_list_intact()) {
      std::fprintf(stderr, "cocaine: 68k window invalidation requires the current window port\n");
      return false;
    }
    const u32 window = r32(graf_global);
    const auto retained = std::find_if(retained_windows.begin(), retained_windows.end(),
        [window](const RetainedWindow& item) { return item.address == window; });
    if (!known_window(window)) {
      std::fprintf(stderr, "cocaine: 68k window invalidation requires the current window port\n");
      return false;
    }
    const u32 update_handle = window == app_window ? window_update_region : retained->update;
    if (r32(window + 122) != update_handle) {
      std::fprintf(stderr, "cocaine: invalid 68k window update region\n");
      return false;
    }
    const auto port = std::find_if(color_ports.begin(), color_ports.end(),
        [window](const ColorPort& item) { return item.address == window; });
    if (port == color_ports.end() || !color_port_handles_intact(*port)) return false;
    const u32 address = r32(sp);
    classic_region::Region input, global, content, clipped, update, result;
    std::string error;
    if (rectangle) {
      if ((address & 1) || address < 0x1000 || !valid(address, 8)) {
        std::fprintf(stderr, "cocaine: invalid 68k window update rectangle\n");
        return false;
      }
      const int16_t top = (int16_t)r16(address), left = (int16_t)r16(address + 2);
      const int16_t bottom = (int16_t)r16(address + 4), right = (int16_t)r16(address + 6);
      if (top < bottom && left < right) {
        const std::array<classic_region::Band, 1> bands = {
            classic_region::Band{top, bottom, {{left, right}}}};
        if (!classic_region::make_region(bands, input, &error)) return false;
      }
    } else if (!read_region(address, input)) return false;
    const auto& bounds = window == app_window ? app_window_bounds : retained->bounds;
    const std::array<classic_region::Band, 1> bands = {
        classic_region::Band{bounds[0], bounds[2], {{bounds[1], bounds[3]}}}};
    if (!offset_window_region(input, -port->origin_h, -port->origin_v, global) ||
        !classic_region::make_region(bands, content, &error) ||
        !classic_region::intersect(global, content, clipped, &error) ||
        !read_region(update_handle, update) ||
        !(invalidate ? classic_region::unite(update, clipped, result, &error)
                     : classic_region::subtract(update, clipped, result, &error))) {
      std::fprintf(stderr, "cocaine: cannot modify 68k update region: %s\n", error.c_str());
      return false;
    }
    if (!write_region(update_handle, result, sp)) return false;
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  void bring_window_to_front(u32 address) {
    if (address == app_window) return;
    const auto found = std::find_if(retained_windows.begin(), retained_windows.end(),
        [address](const RetainedWindow& window) { return window.address == address; });
    const RetainedWindow selected = *found;
    retained_windows.erase(found);
    retained_windows.push_back(current_window_state());
    app_window = selected.address;
    window_structure_region = selected.structure;
    window_content_region = selected.content;
    window_update_region = selected.update;
    saved_visible_region = selected.saved_visible;
    window_palette = selected.palette;
    window_automatic_palette = selected.automatic_palette;
    app_window_bounds = selected.bounds;
    app_window_title = selected.title;
    u32 next = 0;
    for (const auto& window : retained_windows) {
      w32(window.address + 144, next);
      next = window.address;
    }
    w32(app_window + 144, next);
    w32(0x9d6, app_window);
    w32(0x9f2, saved_visible_region);
  }

  bool set_window_visible(u32 sp, bool visible) {
    if ((sp & 1) || !valid(sp, 4) || !window_list_intact()) {
      std::fprintf(stderr, "cocaine: unsupported 68k window visibility request\n");
      return false;
    }
    const u32 address = r32(sp);
    const auto retained = std::find_if(retained_windows.begin(), retained_windows.end(),
        [address](const RetainedWindow& item) { return item.address == address; });
    if (!address || (address != app_window && retained == retained_windows.end())) {
      std::fprintf(stderr, "cocaine: invalid 68k window visibility window\n");
      return false;
    }
    const auto window = address == app_window ? current_window_state() : *retained;
    const bool hiding = !visible && memory[address + 110];
    classic_region::Region removed;
    if (hiding && (!read_region(window.structure, removed) || !limit_to_shown(address, removed)))
      return false;
    if (updating_window) {
      std::fprintf(stderr, "cocaine: cannot change 68k window visibility during BeginUpdate\n");
      return false;
    }
    const auto color_port = std::find_if(color_ports.begin(), color_ports.end(),
        [address](const ColorPort& item) { return item.address == address; });
    if (color_port == color_ports.end()) {
      std::fprintf(stderr, "cocaine: invalid 68k window color port\n");
      return false;
    }
    classic_region::Region visible_region;
    if (visible) {
      const auto& bounds = window.bounds;
      const std::array<classic_region::Band, 1> bands = {
          classic_region::Band{bounds[0], bounds[2], {{bounds[1], bounds[3]}}}};
      std::string error;
      if (!classic_region::make_region(bands, visible_region, &error)) {
        std::fprintf(stderr, "cocaine: cannot show 68k window: %s\n", error.c_str());
        return false;
      }
    }
    if (!window_visible_region(visible_region, visible, color_port->origin_h,
                               color_port->origin_v, visible_region) ||
        !write_region(color_port->handles[2], visible_region, sp)) return false;
    if (visible && !memory[address + 110]) {
      const auto& bounds = window.bounds;
      const std::array<classic_region::Band, 1> bands = {
          classic_region::Band{bounds[0], bounds[2], {{bounds[1], bounds[3]}}}};
      classic_region::Region content;
      std::string error;
      if (!classic_region::make_region(bands, content, &error) ||
          !write_region(window.update, content, sp)) return false;
    }
    memory[address + 110] = visible;
    if ((visible || hiding) && selected_hidden_window == address) selected_hidden_window = 0;
    if (!recalculate_window_visibility(sp) ||
        (front_window && !activate_palette(front_window, sp)) ||
        (hiding && !repaint_window_exposure(sp, removed))) return false;
    if (visible) {
      if (auto* dialog = dialog_state(address); dialog && !paint_dialog_background(*dialog, sp))
        return false;
    }
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  bool init_color_window_port(u32 sp) {
    if (window_color_port) return true;
    if (!window_port || !quickdraw) {
      std::fprintf(stderr, "cocaine: 68k GetCWMgrPort requires InitWindows and Color QuickDraw\n");
      return false;
    }
    const u32 previous_port = r32(graf_global);
    u32 port;
    if (new_pointer(108, sp, true, false, port)) return false;
    const bool opened = open_color_port(port, sp);
    w32(graf_global, previous_port);
    if (!opened) {
      pointer_operation(port, true);
      return false;
    }
    const auto& color = color_ports.back();
    classic_region::Region visible, clip;
    if (!read_region(r32(window_port + 24), visible) ||
        !read_region(r32(window_port + 28), clip) ||
        !write_region(color.handles[2], visible, sp) ||
        !write_region(color.handles[3], clip, sp)) {
      if (!close_color_port(port)) return false;
      pointer_operation(port, true);
      return false;
    }
    window_color_port = port;
    return true;
  }

  bool window_title_handle(u32 window, u32& handle) {
    const auto found = std::find_if(window_titles.begin(), window_titles.end(),
        [window](const auto& item) { return item.first == window; });
    if (found == window_titles.end() || r32(window + 134) != found->second) {
      std::fprintf(stderr, "cocaine: invalid 68k window title ownership\n");
      return false;
    }
    handle = found->second;
    const int size = handle_size(handle);
    if (size < 1 || size > 256 || !valid(r32(handle), size) || r8(r32(handle)) + 1 > size) {
      std::fprintf(stderr, "cocaine: invalid 68k window title handle\n");
      return false;
    }
    return true;
  }

  bool window_title(u32 sp, bool set) {
    if ((sp & 1) || !valid(sp, 8) || !window_list_intact() || !known_window(r32(sp + 4))) {
      std::fprintf(stderr, "cocaine: invalid 68k window title stack or window\n");
      return false;
    }
    const u32 string = r32(sp), window = r32(sp + 4);
    u32 handle;
    if (!window_title_handle(window, handle)) return false;
    if (string < 0x1000 || !valid(string, 1)) {
      std::fprintf(stderr, "cocaine: invalid 68k window title string\n");
      return false;
    }
    const u32 size = 1 + r8(set ? string : r32(handle));
    if (!valid(string, size) || (string < (u64)sp + 8 && (u64)string + size > sp)) {
      std::fprintf(stderr, "cocaine: invalid 68k window title string range\n");
      return false;
    }
    if (set) {
      const std::vector<u8> contents(memory.begin() + string, memory.begin() + string + size);
      auto& state = handle_states[(handle - kHandleStart) / 4];
      const u8 flags = state.flags;
      state.flags &= ~0x80u;
      const int error = set_handle_size(handle, size, sp);
      state.flags = flags;
      w16(0x220, (u16)error);
      if (error) {
        std::fprintf(stderr, "cocaine: 68k SetWTitle allocation failed (%d)\n", error);
        return false;
      }
      std::copy(contents.begin(), contents.end(), memory.begin() + r32(handle));
      if (window == app_window) app_window_title.assign(contents.begin() + 1, contents.end());
      else {
        const auto retained = std::find_if(retained_windows.begin(), retained_windows.end(),
            [window](const RetainedWindow& item) { return item.address == window; });
        retained->title.assign(contents.begin() + 1, contents.end());
      }
    } else {
      std::memmove(memory.data() + string, memory.data() + r32(handle), size);
    }
    m68k_set_reg(M68K_REG_SP, sp + 8);
    return true;
  }

  bool hilite_window(u32 sp) {
    if ((sp & 1) || !valid(sp, 6) || !window_list_intact() || !known_window(r32(sp + 2))) {
      std::fprintf(stderr, "cocaine: invalid 68k HiliteWindow stack or window\n");
      return false;
    }
    memory[r32(sp + 2) + 111] = memory[sp] != 0;
    if (!window_hilite_warning) {
      std::fprintf(stderr, "cocaine: 68k HiliteWindow records highlight state; "
                           "native frame highlighting follows host focus\n");
      window_hilite_warning = true;
    }
    m68k_set_reg(M68K_REG_SP, sp + 6);
    return true;
  }

  bool order_window(u32 sp, bool select) {
    const char* name = select ? "SelectWindow" : "BringToFront";
    if ((sp & 1) || !valid(sp, 4) || !window_list_intact() || updating_window) {
      std::fprintf(stderr, "cocaine: invalid 68k %s stack or window state\n", name);
      return false;
    }
    const u32 address = r32(sp);
    if (!known_window(address)) {
      std::fprintf(stderr, "cocaine: invalid 68k %s window 0x%08x\n", name, address);
      return false;
    }
    const auto port = std::find_if(color_ports.begin(), color_ports.end(),
        [address](const ColorPort& item) { return item.address == address; });
    classic_region::Region before;
    if (port == color_ports.end() || !read_region(port->handles[2], before)) return false;
    bring_window_to_front(address);
    if (select) {
      memory[app_window + 111] = 1;
      for (const auto& window : retained_windows) memory[window.address + 111] = 0;
      selected_hidden_window = memory[address + 110] ? 0 : address;
      if (activation_window != address) pending_activation.reset();
      activation_window = address;
    }
    if (!recalculate_window_visibility(sp, select) ||
        (select && !activate_palette(address, sp))) return false;
    classic_region::Region after, exposed, global, update;
    std::string error;
    if (!read_region(port->handles[2], after) ||
        !classic_region::subtract(after, before, exposed, &error) ||
        !offset_window_region(exposed, -port->origin_h, -port->origin_v, global) ||
        !read_region(window_update_region, update) ||
        !classic_region::unite(update, global, update, &error) ||
        !write_region(window_update_region, update, sp) ||
        !retain_integrated_content(address, global)) {
      std::fprintf(stderr, "cocaine: cannot update selected 68k window: %s\n", error.c_str());
      return false;
    }
    m68k_set_reg(M68K_REG_SP, sp + 4);
    return true;
  }

  bool set_window_size(u32 sp) {
    if ((sp & 1) || !valid(sp, 10)) {
      std::fprintf(stderr, "cocaine: invalid 68k SizeWindow stack\n");
      return false;
    }
    if (updating_window) {
      std::fprintf(stderr, "cocaine: cannot resize 68k window during BeginUpdate\n");
      return false;
    }
    const u8 update = memory[sp];
    const int16_t height = (int16_t)r16(sp + 2);
    const int16_t width = (int16_t)r16(sp + 4);
    const u32 window = r32(sp + 6);
    std::array<int16_t, 4>* bounds = managed_window_bounds(window);
    if (!bounds) {
      std::fprintf(stderr, "cocaine: unsupported 68k SizeWindow window 0x%08x\n", window);
      return false;
    }
    const int16_t top = (*bounds)[0], left = (*bounds)[1];
    const int32_t bottom = (int32_t)top + height;
    const int32_t right = (int32_t)left + width;
    const int32_t local_bottom = (int16_t)r16(window + 16) + (int32_t)height;
    const int32_t local_right = (int16_t)r16(window + 18) + (int32_t)width;
    if (height <= 0 || width <= 0 || height > screen_height || width > screen_width ||
        bottom > INT16_MAX || right > INT16_MAX ||
        local_bottom > INT16_MAX || local_right > INT16_MAX) {
      std::fprintf(stderr, "cocaine: unsupported 68k SizeWindow arguments "
                           "window=0x%08x width=%d height=%d update=%u\n",
                   window, width, height, update);
      return false;
    }
    const std::array<classic_region::Band, 1> bands = {
        classic_region::Band{top, (int16_t)bottom, {{left, (int16_t)right}}}};
    classic_region::Region bounds_region, visible_region;
    std::string error;
    if (!classic_region::make_region(bands, bounds_region, &error) ||
        (front_window == window &&
         !classic_region::make_region(bands, visible_region, &error))) {
      std::fprintf(stderr, "cocaine: cannot resize 68k window: %s\n", error.c_str());
      return false;
    }
    const auto port = std::find_if(color_ports.begin(), color_ports.end(),
        [window](const ColorPort& item) { return item.address == window; });
    const u32 structure_region = r32(window + 114);
    const u32 content_region = r32(window + 118);
    const u32 update_region = r32(window + 122);
    classic_region::Region old_structure, old_update, adjusted_update, exposed;
    const auto& old = *bounds;
    const std::array<classic_region::Band, 1> old_bands = {
        classic_region::Band{old[0], old[2], {{old[1], old[3]}}}};
    classic_region::Region old_bounds, old_local_visible, old_shown;
    if (port != color_ports.end() &&
        (!read_region(port->handles[2], old_local_visible) ||
         !offset_window_region(old_local_visible, -port->origin_h, -port->origin_v, old_shown)))
      return false;
    if (port == color_ports.end() || !read_region(structure_region, old_structure) ||
        !read_region(update_region, old_update) ||
        structure_region < 0x1000 || content_region < 0x1000 ||
        update_region < 0x1000 ||
        !classic_region::make_region(old_bands, old_bounds, &error) ||
        !classic_region::intersect(old_update, bounds_region, adjusted_update, &error) ||
        (update && (!classic_region::subtract(bounds_region, old_bounds, exposed, &error) ||
                    !classic_region::unite(adjusted_update, exposed, adjusted_update, &error))) ||
        !window_visible_region(visible_region, front_window == window, port->origin_h,
                               port->origin_v, visible_region) ||
        !write_region(port->handles[2], visible_region, sp) ||
        !write_region(structure_region, bounds_region, sp) ||
        !write_region(content_region, bounds_region, sp) ||
        !write_region(update_region, adjusted_update, sp)) {
      std::fprintf(stderr, "cocaine: cannot update resized 68k window regions: %s\n", error.c_str());
      return false;
    }
    *bounds = {top, left, (int16_t)bottom, (int16_t)right};
    w16(window + 20, (u16)local_bottom);
    w16(window + 22, (u16)local_right);
    classic_region::Region removed;
    if (!recalculate_window_visibility(sp) ||
        !classic_region::subtract(old_structure, bounds_region, removed, &error) ||
        !classic_region::intersect(removed, old_shown, removed, &error)) return false;
    if (!memory[window + 110]) removed = classic_region::Region{};
    const auto preserved = std::find_if(integrated_preserved_content.begin(),
        integrated_preserved_content.end(),
        [window](const auto& item) { return item.first == window; });
    if (preserved != integrated_preserved_content.end()) {
      classic_region::Region clipped;
      if (!classic_region::intersect(preserved->second, bounds_region, clipped, &error))
        return false;
      if (clipped.bands().empty())
        integrated_preserved_content.erase(preserved);
      else
        preserved->second = std::move(clipped);
    }
    if (!repaint_window_exposure(sp, removed)) return false;
    m68k_set_reg(M68K_REG_SP, sp + 10);
    return true;
  }

  bool move_window(u32 sp) {
    if ((sp & 1) || !valid(sp, 10)) {
      std::fprintf(stderr, "cocaine: invalid 68k MoveWindow stack\n");
      return false;
    }
    if (updating_window) {
      std::fprintf(stderr, "cocaine: cannot move 68k window during BeginUpdate\n");
      return false;
    }
    const u8 front = memory[sp];
    int16_t top = (int16_t)r16(sp + 2);
    int16_t left = (int16_t)r16(sp + 4);
    const u32 window = r32(sp + 6);
    if (!window) {
      if (!null_move_warning) {
        std::fprintf(stderr, "cocaine: 68k MoveWindow on nil window ignored\n");
        null_move_warning = true;
      }
      m68k_set_reg(M68K_REG_SP, sp + 10);
      return true;
    }
    std::array<int16_t, 4>* bounds = managed_window_bounds(window);
    if (!bounds) {
      std::fprintf(stderr, "cocaine: unsupported 68k MoveWindow window 0x%08x\n", window);
      return false;
    }
    const int16_t height = (*bounds)[2] - (*bounds)[0];
    const int16_t width = (*bounds)[3] - (*bounds)[1];
    const int32_t bottom = (int32_t)top + height;
    const int32_t right = (int32_t)left + width;
    if (height <= 0 || width <= 0 ||
        height > screen_height || width > screen_width ||
        bottom > INT16_MAX || right > INT16_MAX) {
      std::fprintf(stderr, "cocaine: unsupported 68k MoveWindow arguments "
                           "window=0x%08x left=%d top=%d front=%u\n",
                   window, left, top, front);
      return false;
    }
    const std::array<classic_region::Band, 1> bands = {
        classic_region::Band{top, (int16_t)bottom, {{left, (int16_t)right}}}};
    classic_region::Region bounds_region, visible_region;
    std::string error;
    if (!classic_region::make_region(bands, bounds_region, &error) ||
        ((front || front_window == window) &&
         !classic_region::make_region(bands, visible_region, &error))) {
      std::fprintf(stderr, "cocaine: cannot move 68k window: %s\n", error.c_str());
      return false;
    }
    const auto port = std::find_if(color_ports.begin(), color_ports.end(),
        [window](const ColorPort& item) { return item.address == window; });
    const u32 structure_region = r32(window + 114);
    const u32 content_region = r32(window + 118);
    const u32 update_region_address = r32(window + 122);
    classic_region::Region old_structure, old_visible, update_region, moved_update;
    if (port == color_ports.end() || structure_region < 0x1000 ||
        content_region < 0x1000 || update_region_address < 0x1000 ||
        !color_pixels || !valid(color_pixels, (u64)screen_width * screen_height) ||
        !read_region(structure_region, old_structure) ||
        !read_region(port->handles[2], old_visible)) {
      std::fprintf(stderr, "cocaine: invalid 68k moved window regions\n");
      return false;
    }
    classic_region::Region old_shown;
    if (!offset_window_region(old_visible, -port->origin_h, -port->origin_v, old_shown) ||
        !classic_region::intersect(old_structure, old_shown, old_structure, &error)) {
      std::fprintf(stderr, "cocaine: cannot determine uncovered 68k window area: %s\n",
                   error.c_str());
      return false;
    }
    const auto old_bounds = *bounds;
    const int old_origin_h = port->origin_h;
    const int old_origin_v = port->origin_v;
    const int dh = (int)left - (*bounds)[1];
    const int dv = (int)top - (*bounds)[0];
    const int origin_h = (int)port->origin_h - dh;
    const int origin_v = (int)port->origin_v - dv;
    const auto preserved_entry = std::find_if(integrated_preserved_content.begin(),
        integrated_preserved_content.end(),
        [window](const auto& item) { return item.first == window; });
    classic_region::Region shifted_preserved;
    if (preserved_entry != integrated_preserved_content.end() &&
        !offset_window_region(preserved_entry->second, dh, dv, shifted_preserved)) return false;
    const int local_left = old_bounds[1] + old_origin_h;
    const int local_top = old_bounds[0] + old_origin_v;
    std::vector<u8> moved_pixels((size_t)width * height);
    std::vector<u8> preserved_valid((size_t)width * height);
    for (const auto& band : old_visible.bands()) {
      for (int local_v = band.top; local_v < band.bottom; ++local_v) {
        const int screen_v = local_v - old_origin_v;
        if (screen_v < 0 || screen_v >= screen_height) continue;
        for (const auto& span : band.spans) {
          for (int local_h = span.left; local_h < span.right; ++local_h) {
            const int screen_h = local_h - old_origin_h;
            const int x = local_h - local_left;
            const int y = local_v - local_top;
            if (screen_h < 0 || screen_h >= screen_width ||
                x < 0 || x >= width || y < 0 || y >= height) continue;
            const size_t local = (size_t)y * width + x;
            moved_pixels[local] = memory[color_pixels + (size_t)screen_v * screen_width + screen_h];
            preserved_valid[local] = 1;
          }
        }
      }
    }
    const u32 map = port->addresses[0];
    for (u32 i = 0; i < 4; ++i) {
      const int value = (int16_t)r16(map + 6 + i * 2) - (i % 2 ? dh : dv);
      if (value < INT16_MIN || value > INT16_MAX) {
        std::fprintf(stderr, "cocaine: unsupported 68k moved window bitmap bounds\n");
        return false;
      }
    }
    if (!read_region(update_region_address, update_region) ||
        !offset_window_region(update_region, dh, dv, moved_update) ||
        !window_visible_region(visible_region, front || front_window == window,
                               (int16_t)origin_h, (int16_t)origin_v, visible_region) ||
        !write_region(port->handles[2], visible_region, sp) ||
        !write_region(structure_region, bounds_region, sp) ||
        !write_region(content_region, bounds_region, sp) ||
        !write_region(update_region_address, moved_update, sp)) return false;
    *bounds = {top, left, (int16_t)bottom, (int16_t)right};
    for (u32 i = 0; i < 4; ++i)
      w16(map + 6 + i * 2,
          (u16)((int16_t)r16(map + 6 + i * 2) - (i % 2 ? dh : dv)));
    port->origin_h = (int16_t)origin_h;
    port->origin_v = (int16_t)origin_v;
    if (!recalculate_window_visibility(sp)) return false;
    classic_region::Region new_visible, newly_visible, newly_visible_global, all_preserved;
    if (!read_region(port->handles[2], new_visible) ||
        !classic_region::subtract(new_visible, old_visible, newly_visible, &error) ||
        !offset_window_region(newly_visible, -origin_h, -origin_v,
                              newly_visible_global) ||
        !classic_region::unite(moved_update, newly_visible_global, moved_update, &error) ||
        !classic_region::unite(shifted_preserved, newly_visible_global, all_preserved, &error)) {
      std::fprintf(stderr, "cocaine: cannot retain moved 68k window content: %s\n", error.c_str());
      return false;
    }
    for (const auto& band : new_visible.bands()) {
      for (int local_v = band.top; local_v < band.bottom; ++local_v) {
        const int screen_v = local_v - origin_v;
        if (screen_v < 0 || screen_v >= screen_height) continue;
        for (const auto& span : band.spans) {
          for (int local_h = span.left; local_h < span.right; ++local_h) {
            const int screen_h = local_h - origin_h;
            const int x = local_h - local_left;
            const int y = local_v - local_top;
            if (screen_h < 0 || screen_h >= screen_width ||
                x < 0 || x >= width || y < 0 || y >= height) continue;
            const size_t local = (size_t)y * width + x;
            if (preserved_valid[local])
              memory[color_pixels + (size_t)screen_v * screen_width + screen_h] =
                  moved_pixels[local];
          }
        }
      }
    }
    classic_region::Region removed;
    if (!classic_region::subtract(old_structure, bounds_region, removed, &error) ||
        !write_region(update_region_address, moved_update, sp) ||
        (memory[window + 110] && !repaint_window_exposure(sp, removed))) {
      std::fprintf(stderr, "cocaine: cannot repaint moved 68k window exposure: %s\n", error.c_str());
      return false;
    }
    // Exposure repainting can append other windows' entries and reallocate the list.
    const auto current_entry = std::find_if(integrated_preserved_content.begin(),
        integrated_preserved_content.end(),
        [window](const auto& item) { return item.first == window; });
    if (all_preserved.bands().empty()) {
      if (current_entry != integrated_preserved_content.end())
        integrated_preserved_content.erase(current_entry);
    } else if (current_entry != integrated_preserved_content.end()) {
      current_entry->second = std::move(all_preserved);
    } else {
      integrated_preserved_content.emplace_back(window, std::move(all_preserved));
    }
    m68k_set_reg(M68K_REG_SP, sp + 10);
    return true;
  }

  bool apply_integrated_geometry(const ClassicIntegratedGeometryRequest& request) {
    std::array<int16_t, 4>* bounds = managed_window_bounds(request.guest_id);
    if (!bounds) return true;
    const int32_t top = request.bounds[0], left = request.bounds[1];
    const int32_t bottom = request.bounds[2], right = request.bounds[3];
    const int32_t width = right - left, height = bottom - top;
    if (top < 0 || left < 0 || width <= 0 || height <= 0 ||
        bottom > screen_height || right > screen_width ||
        width > screen_width || height > screen_height) {
      std::fprintf(stderr, "cocaine: rejected integrated guest window geometry "
                           "window=0x%08x bounds=%d,%d,%d,%d\n",
                   request.guest_id, top, left, bottom, right);
      return true;
    }
    const bool moved = (*bounds)[0] != top || (*bounds)[1] != left;
    const bool resized = (*bounds)[2] - (*bounds)[0] != height ||
                         (*bounds)[3] - (*bounds)[1] != width;
    if (!moved && !resized) return true;
    const u32 original_sp = m68k_get_reg(nullptr, M68K_REG_SP);
    if (original_sp < 16 || !valid(original_sp - 16, 10)) {
      std::fprintf(stderr, "cocaine: cannot apply integrated guest window geometry\n");
      return false;
    }
    const u32 sp = original_sp - 16;
    std::array<u32, 16> saved_registers{};
    for (size_t reg = 0; reg < saved_registers.size(); ++reg)
      saved_registers[reg] = m68k_get_reg(
          nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
    const u32 saved_pc = m68k_get_reg(nullptr, M68K_REG_PC);
    const u32 saved_sr = m68k_get_reg(nullptr, M68K_REG_SR);
    bool ok = true;
    if (moved) {
      memory[sp] = 0;
      w16(sp + 2, (u16)top);
      w16(sp + 4, (u16)left);
      w32(sp + 6, request.guest_id);
      m68k_set_reg(M68K_REG_SP, sp);
      ok = move_window(sp);
    }
    if (ok && resized) {
      memory[sp] = 1;
      w16(sp + 2, (u16)height);
      w16(sp + 4, (u16)width);
      w32(sp + 6, request.guest_id);
      m68k_set_reg(M68K_REG_SP, sp);
      ok = set_window_size(sp);
    }
    for (size_t reg = 0; reg < saved_registers.size(); ++reg)
      m68k_set_reg((m68k_register_t)(M68K_REG_D0 + reg), saved_registers[reg]);
    m68k_set_reg(M68K_REG_PC, saved_pc);
    m68k_set_reg(M68K_REG_SR, saved_sr);
    return ok;
  }

  bool window_refcon(u32 sp, bool set) {
    if ((sp & 1) || !valid(sp, 8)) {
      std::fprintf(stderr, "cocaine: invalid 68k %sWRefCon stack\n", set ? "Set" : "Get");
      return false;
    }
    const u32 window = r32(sp + (set ? 4 : 0));
    if (!known_window(window)) {
      std::fprintf(stderr, "cocaine: unsupported 68k %sWRefCon window\n", set ? "Set" : "Get");
      return false;
    }
    if (set) w32(window + 152, r32(sp));
    else w32(sp + 4, r32(window + 152));
    m68k_set_reg(M68K_REG_SP, sp + (set ? 8 : 4));
    return true;
  }

  bool set_gworld(u32 sp) {
    if ((sp & 1) || !valid(sp, 8) || !graf_initialized) {
      std::fprintf(stderr, "cocaine: invalid 68k SetGWorld stack or QuickDraw state\n");
      return false;
    }
    const u32 device = r32(sp);
    const u32 port = r32(sp + 4);
    const auto found = std::find_if(color_ports.begin(), color_ports.end(),
                                    [port](const ColorPort& item) { return item.address == port; });
    const bool known_device = !device || device == color_device ||
        std::any_of(color_ports.begin(), color_ports.end(), [device](const ColorPort& item) {
          return item.offscreen && item.device_handle == device;
        });
    if ((port && port != window_port && found == color_ports.end()) || !known_device) {
      std::fprintf(stderr, "cocaine: unsupported 68k SetGWorld target "
                           "device=0x%08x port=0x%08x\n", device, port);
      return false;
    }
    w32(graf_global, port ? port : window_port);
    current_device = device ? device :
        found != color_ports.end() && found->offscreen
            ? found->device_handle : color_device;
    m68k_set_reg(M68K_REG_SP, sp + 8);
    return true;
  }

  bool new_gworld(u32 sp, u32 bounds, u32 result, u32 flags, u32 table,
                  u32 device, bool default_depth) {
    const int top = (int16_t)r16(bounds), left = (int16_t)r16(bounds + 2);
    const int bottom = (int16_t)r16(bounds + 4), right = (int16_t)r16(bounds + 6);
    const int width = right - left, height = bottom - top;
    const u32 row_bytes = (u32)(width + 1) & ~1u;
    if (width <= 0 || height <= 0 || height > INT16_MAX || row_bytes > 0x3ffe ||
        (u64)row_bytes * height > kResourceLimit - kCodeLimit) {
      w32(result, 0); w16(sp + 22, (u16)-50);
      return true;
    }

    if (!quickdraw || !graf_initialized) {
      w32(result, 0); w16(sp + 22, (u16)-108);
      return true;
    }
    if (!init_color(sp) || !valid_color_device()) return false;
    const bool shared_device = default_depth || (flags & 2);
    if (shared_device) {
      if (default_depth || !device) device = color_device;
      const auto existing = std::find_if(color_ports.begin(), color_ports.end(),
          [device](const ColorPort& item) {
            return item.offscreen && item.device_handle == device;
          });
      if (device != color_device &&
          (existing == color_ports.end() || r32(device) != existing->device)) {
        std::fprintf(stderr, "cocaine: invalid 68k NewGWorld graphics device 0x%08x\n", device);
        w32(result, 0); w16(sp + 22, (u16)-50);
        return true;
      }
      const u32 map_handle = r32(r32(device) + 22);
      if ((map_handle & 1) || map_handle < 0x1000 || !valid(map_handle, 4)) {
        std::fprintf(stderr, "cocaine: invalid 68k NewGWorld device pixel map\n");
        w32(result, 0); w16(sp + 22, (u16)-50);
        return true;
      }
      const u32 map = r32(map_handle);
      if ((map & 1) || map < 0x1000 || !valid(map, 50) || r16(map + 32) != 8) {
        std::fprintf(stderr, "cocaine: unsupported 68k NewGWorld device pixel depth\n");
        w32(result, 0); w16(sp + 22, (u16)-157);
        return true;
      }
      table = r32(map + 42);
    }
    std::vector<u8> contents;
    if (table) {
      u32 address, count;
      if (!palette_color_table(table, address, count)) return false;
      if (count > 256) {
        std::fprintf(stderr, "cocaine: 68k NewGWorld color table exceeds 8-bit depth\n");
        return false;
      }
      contents.assign(memory.begin() + address, memory.begin() + address + 8 + count * 8);
    }
    if (!table) contents = color_table_snapshot;
    const u32 previous_port = r32(graf_global);
    u32 port;
    if (new_pointer(108, sp, true, false, port)) {
      w32(result, 0); w16(sp + 22, (u16)-108);
      return true;
    }
    if (!open_color_port(port, sp)) {
      pointer_operation(port, true);
      w32(result, 0); w16(sp + 22, (u16)-108);
      return true;
    }
    w32(graf_global, previous_port);
    const std::array<u32, 3> sizes = {
        (u32)contents.size(), row_bytes * (u32)height, 62};
    std::array<u32, 3> handles{};
    const size_t count = shared_device ? 2 : 3;
    if (!allocate_manager_handles("offscreen world", sp, std::span(sizes).first(count),
                                  std::span(handles).first(count))) {
      close_color_port(port);
      pointer_operation(port, true);
      w32(result, 0); w16(sp + 22, (u16)-108);
      return true;
    }
    auto& world = color_ports.back();
    world.offscreen = true;
    world.no_new_device = shared_device;
    if (shared_device) handles[2] = device;
    world.table_handle = handles[0]; world.pixels_handle = handles[1]; world.device_handle = handles[2];
    world.table = r32(handles[0]); world.pixels = r32(handles[1]); world.device = r32(handles[2]);
    world.table_size = sizes[0];
    world.width = (u16)width; world.height = (u16)height; world.row_bytes = (u16)row_bytes;
    world.origin_h = (int16_t)left; world.origin_v = (int16_t)top;
    std::copy(contents.begin(), contents.end(), memory.begin() + world.table);
    if (!shared_device) {
      std::copy_n(memory.begin() + r32(color_device), 62, memory.begin() + world.device);
      w32(world.device + 22, world.handles[0]);
    }
    for (u32 i = 0; i < 4; ++i) {
      const u16 coordinate = r16(bounds + i * 2);
      w16(world.addresses[0] + 6 + 2 * i, coordinate);
      w16(port + 16 + 2 * i, coordinate);
      if (!shared_device) w16(world.device + 34 + 2 * i, coordinate);
    }
    w32(world.addresses[0], world.pixels);
    w16(world.addresses[0] + 4, (u16)(0x8000 | row_bytes));
    w32(world.addresses[0] + 42, world.table_handle);
    classic_region::Region visible;
    const std::array<classic_region::Band, 1> bands = {
        classic_region::Band{(int16_t)top, (int16_t)bottom, {{(int16_t)left, (int16_t)right}}}};
    std::string error;
    if (!classic_region::make_region(bands, visible, &error) ||
        !write_region(world.handles[2], visible, sp)) {
      std::fprintf(stderr, "cocaine: cannot initialize 68k offscreen region: %s\n", error.c_str());
      return false;
    }
    w32(result, port);
    w16(sp + 22, 0);
    return true;
  }

  bool dispose_gworld(u32 port) {
    const auto found = std::find_if(color_ports.begin(), color_ports.end(),
        [port](const ColorPort& item) { return item.address == port && item.offscreen; });
    if (found == color_ports.end() || r32(graf_global) == port ||
        (!found->no_new_device && current_device == found->device_handle) ||
        (!found->no_new_device &&
         std::any_of(color_ports.begin(), color_ports.end(), [&](const ColorPort& item) {
           return item.no_new_device && item.device_handle == found->device_handle;
         })) ||
        !color_port_handles_intact(*found)) {
      std::fprintf(stderr, "cocaine: invalid or current 68k offscreen world disposal\n");
      return false;
    }
    const ColorPort world = *found;
    if (r32(world.table_handle) != world.table || r32(world.pixels_handle) != world.pixels ||
        r32(world.device_handle) != world.device) {
      std::fprintf(stderr, "cocaine: modified 68k offscreen world handles\n");
      return false;
    }
    if (!close_color_port(port)) return false;
    const std::array<u32, 3> sizes = {
        world.table_size, (u32)world.row_bytes * world.height, 62};
    const std::array<u32, 3> handles = {world.table_handle, world.pixels_handle, world.device_handle};
    const std::array<u32, 3> addresses = {world.table, world.pixels, world.device};
    for (size_t i = 0; i < (world.no_new_device ? 2u : sizes.size()); ++i) {
      free_block(free_resources, {addresses[i], (sizes[i] + 3) & ~3u});
      forget_handle(handles[i]);
    }
    return pointer_operation(port, true) == 0;
  }

  bool set_rect(u32 sp) {
    if ((sp & 1) || !valid(sp, 12)) {
      std::fprintf(stderr, "cocaine: invalid 68k SetRect stack\n");
      return false;
    }
    const u32 rect = r32(sp + 8);
    if ((rect & 1) || rect < 0x1000 || !valid(rect, 8) ||
        (rect < sp + 12 && (u64)rect + 8 > sp)) {
      std::fprintf(stderr, "cocaine: invalid 68k SetRect destination 0x%08x\n", rect);
      return false;
    }
    w16(rect, r16(sp + 4));
    w16(rect + 2, r16(sp + 6));
    w16(rect + 4, r16(sp));
    w16(rect + 6, r16(sp + 2));
    m68k_set_reg(M68K_REG_SP, sp + 12);
    return true;
  }

  bool offset_rect(u32 sp, bool inset = false) {
    const char* name = inset ? "InsetRect" : "OffsetRect";
    if ((sp & 1) || !valid(sp, 8)) {
      std::fprintf(stderr, "cocaine: invalid 68k %s stack\n", name);
      return false;
    }
    const u32 rect = r32(sp + 4);
    const int16_t dh = (int16_t)r16(sp + 2);
    const int16_t dv = (int16_t)r16(sp);
    if ((rect & 1) || rect < 0x1000 || !valid(rect, 8) ||
        (rect < sp + 8 && (u64)rect + 8 > sp)) {
      std::fprintf(stderr, "cocaine: invalid 68k %s destination\n", name);
      return false;
    }
    std::array<int32_t, 4> moved = {
        (int16_t)r16(rect) + dv, (int16_t)r16(rect + 2) + dh,
        (int16_t)r16(rect + 4) + (inset ? -dv : dv),
        (int16_t)r16(rect + 6) + (inset ? -dh : dh)};
    if (std::any_of(moved.begin(), moved.end(),
                    [](int32_t value) { return value < INT16_MIN || value > INT16_MAX; })) {
      std::fprintf(stderr, "cocaine: 68k %s coordinate overflow\n", name);
      return false;
    }
    for (u32 i = 0; i < moved.size(); ++i) w16(rect + 2 * i, (u16)moved[i]);
    m68k_set_reg(M68K_REG_SP, sp + 8);
    return true;
  }

  bool sect_rect(u32 sp) {
    if ((sp & 1) || !valid(sp, 14)) {
      std::fprintf(stderr, "cocaine: invalid 68k SectRect stack\n");
      return false;
    }
    const u32 dst = r32(sp), second = r32(sp + 4), first = r32(sp + 8);
    for (u32 rect : {first, second, dst}) {
      if ((rect & 1) || rect < 0x1000 || !valid(rect, 8)) {
        std::fprintf(stderr, "cocaine: invalid 68k SectRect rectangle 0x%08x\n", rect);
        return false;
      }
    }
    if (dst < (u64)sp + 14 && (u64)dst + 8 > sp) {
      std::fprintf(stderr, "cocaine: 68k SectRect destination overlaps its stack\n");
      return false;
    }
    std::array<int16_t, 4> intersection{};
    for (u32 i = 0; i < 4; ++i) {
      const int16_t a = (int16_t)r16(first + i * 2);
      const int16_t b = (int16_t)r16(second + i * 2);
      intersection[i] = i < 2 ? std::max(a, b) : std::min(a, b);
    }
    const bool nonempty = intersection[0] < intersection[2] &&
                          intersection[1] < intersection[3];
    if (!nonempty) intersection = {};
    for (u32 i = 0; i < 4; ++i) w16(dst + i * 2, (u16)intersection[i]);
    write_boolean(sp + 12, nonempty);
    m68k_set_reg(M68K_REG_SP, sp + 12);
    return true;
  }

  bool get_color_cursor(u32 sp, u16 id, u32& result) {
    result = 0;
    std::vector<u8> contents;
    const ClassicResource* resource = find(0x63727372, id, true);
    if (resource) {
      u32 h;
      if (!get_resource(*resource, h)) return false;
      const auto& state = handle_states[(h - kHandleStart) / 4];
      if (!state.address || r32(h) != state.address || !valid(state.address, state.logical_size))
        return false;
      contents.assign(memory.begin() + state.address, memory.begin() + state.address + state.logical_size);
    } else {
      bool found = false;
      if (quickdraw && !quickdraw->system_color_cursor((int16_t)id, contents, found)) return false;
      if (!found) { w16(0xa60, (u16)-192); return true; }
    }
    auto word = [&](size_t p) -> u16 { return u16(contents[p] << 8 | contents[p + 1]); };
    auto longword = [&](size_t p) -> u32 { return u32(word(p)) << 16 | word(p + 2); };
    if (contents.size() < 96) {
      std::fprintf(stderr, "cocaine: truncated 68k color cursor resource\n");
      return false;
    }
    const u32 map = longword(2), pixels = longword(6);
    if (map < 96 || map > contents.size() || contents.size() - map < 50) return false;
    const u32 table = longword(map + 42);
    if (pixels < 96 || pixels > table || table > contents.size() ||
        contents.size() - table < 8) return false;
    const int count = (int16_t)word(table + 6);
    if (count < -1 || count > 255 || size_t(8 + (count + 1) * 8) > contents.size() - table ||
        (map < table + u32(8 + (count + 1) * 8) && map + 50 > pixels))
      return false;
    const std::array<u32, 4> sizes = {96, 50, table - pixels, u32(8 + (count + 1) * 8)};
    std::array<u32, 4> handles{};
    for (size_t i = 0; i < sizes.size(); ++i) {
      const int error = new_handle(sizes[i], sp, false, handles[i]);
      if (error) {
        for (size_t j = 0; j < i; ++j) dispose_managed_handle(handles[j]);
        w16(0x220, (u16)error);
        return true;
      }
    }
    const std::array<u32, 4> offsets = {0, map, pixels, table};
    for (size_t i = 0; i < sizes.size(); ++i)
      std::copy_n(contents.begin() + offsets[i], sizes[i], memory.begin() + r32(handles[i]));
    const u32 parent = r32(handles[0]), pixmap = r32(handles[1]);
    w32(parent + 2, handles[1]); w32(parent + 6, handles[2]);
    w32(parent + 10, 0); w16(parent + 14, 0); w32(parent + 16, 0);
    w32(pixmap, 0); w32(pixmap + 42, handles[3]); w32(pixmap + 46, 0);
    color_cursors.push_back(handles);
    result = handles[0];
    w16(0xa60, 0);
    return true;
  }

  bool dispose_color_cursor(u32 handle) {
    if (!handle) return true;
    auto found = std::find_if(color_cursors.begin(), color_cursors.end(),
                              [handle](const auto& item) { return item[0] == handle; });
    if (found == color_cursors.end()) return false;
    const auto parts = *found;
    for (u32 part : parts)
      if (handle_size(part) < 0) return false;
    const u32 parent = r32(parts[0]), map = r32(parts[1]);
    if (handle_size(parts[0]) < 96 || handle_size(parts[1]) < 50 ||
        r32(parent + 2) != parts[1] || r32(parent + 6) != parts[2] ||
        r32(map + 42) != parts[3]) return false;
    color_cursors.erase(found);
    for (u32 part : parts) if (dispose_managed_handle(part)) return false;
    return true;
  }

  bool set_color_cursor(u32 handle) {
    if (!graf_initialized || handle_size(handle) < 96) return false;
    const u32 parent = r32(handle), map_handle = r32(parent + 2), pixels_handle = r32(parent + 6);
    if (handle_size(map_handle) < 50) return false;
    const u32 map = r32(map_handle), table_handle = r32(map + 42);
    const int pixel_size = handle_size(pixels_handle), table_size = handle_size(table_handle);
    if (pixel_size < 0 || table_size < 8) return false;
    const u32 pixels = r32(pixels_handle), table = r32(table_handle);
    const int depth = r16(map + 32), row = r16(map + 4) & 0x3fff;
    const int width = (int16_t)r16(map + 12) - (int16_t)r16(map + 8);
    const int height = (int16_t)r16(map + 10) - (int16_t)r16(map + 6);
    const int count = (int16_t)r16(table + 6);
    if (width != 16 || height != 16 || (depth != 1 && depth != 2 && depth != 4 &&
        depth != 8 && depth != 16 && depth != 32) || row < (16 * depth + 7) / 8 ||
        pixel_size < row * 16 || count < -1 || count > 255 || table_size < 8 + (count + 1) * 8 ||
        r16(map + 16) != 0 || r32(map + 38) != 0 ||
        r16(map + 30) != (depth <= 8 ? 0 : 16) ||
        r16(map + 34) != (depth <= 8 ? 1 : 3) ||
        r16(map + 36) != (depth <= 8 ? depth : depth == 16 ? 5 : 8)) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k color cursor pixmap\n");
      return false;
    }
    std::array<std::array<u8, 3>, 256> colors{};
    std::array<bool, 256> present{};
    for (int i = 0; i <= count; ++i) {
      const u32 entry = table + 8 + i * 8;
      const unsigned index = r16(table + 4) & 0x8000 ? unsigned(i) : r16(entry);
      if (index >= 256) return false;
      colors[index] = {u8(r16(entry + 2) >> 8), u8(r16(entry + 4) >> 8), u8(r16(entry + 6) >> 8)};
      present[index] = true;
    }
    std::array<u8, 16 * 16 * 4> rgba{};
    for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
      u8* out = rgba.data() + (y * 16 + x) * 4;
      if (!(r8(parent + 52 + y * 2 + x / 8) & (0x80 >> (x & 7)))) continue;
      const u32 src = pixels + y * row;
      if (depth <= 8) {
        const unsigned bit = x * depth;
        const unsigned index = (r8(src + bit / 8) >> (8 - depth - bit % 8)) & ((1 << depth) - 1);
        if (!present[index]) return false;
        std::copy(colors[index].begin(), colors[index].end(), out);
      } else if (depth == 16) {
        const u16 value = r16(src + x * 2);
        for (int c = 0; c < 3; ++c) {
          const unsigned component = (value >> (10 - c * 5)) & 31;
          out[c] = u8((component << 3) | (component >> 2));
        }
      } else {
        for (int c = 0; c < 3; ++c) out[c] = r8(src + x * 4 + 1 + c);
      }
      out[3] = 255;
    }
    const int16_t h = (int16_t)r16(parent + 86), v = (int16_t)r16(parent + 84);
    if (integrated ? !integrated->set_color_cursor(rgba, h, v)
                   : quickdraw && !quickdraw->set_color_cursor(rgba, h, v)) return false;
    std::memmove(memory.data() + 0x844, memory.data() + parent + 20, 68);
    return true;
  }

  bool get_system_cursor(u16 id, u32& handle, bool load = true) {
    handle = 0;
    if (!quickdraw) return true;
    auto resource = std::find_if(system_cursors.begin(), system_cursors.end(),
                                 [id](const ClassicResource& cursor) { return cursor.id == id; });
    if (resource != system_cursors.end()) {
      for (const auto& entry : resource_handles) {
        if (entry.resource == &*resource) {
          return get_resource(*resource, handle, {}, true, load);
        }
      }
    }
    std::array<u8, 68> cursor{};
    bool found;
    if (!quickdraw->system_cursor((int16_t)id, cursor, found)) return false;
    if (!found) return true;
    if (resource == system_cursors.end()) {
      system_cursors.push_back({id, 0, (u32)cursor.size(), 0, 0x43555253});
      resource = std::prev(system_cursors.end());
    }
    return get_resource(*resource, handle, cursor, true, load);
  }

  bool ensure_menu_proc(u32 sp) {
    if (menu_proc) return true;
    const std::array<u32, 1> sizes = {4};
    std::array<u32, 1> handles{};
    if (!allocate_manager_handles("menu definition", sp, sizes, handles)) return false;
    menu_proc = handles[0];
    w32(menu_proc, kUnsupportedCallback);
    return true;
  }

  bool new_menu(u32 sp, u16 id, u32 title, u32& handle) {
    handle = 0;
    if (!menu_handle || title < 0x1000 || !valid(title, 1) ||
        !valid(title, (u32)r8(title) + 1)) {
      std::fprintf(stderr, "cocaine: invalid 68k NewMenu title or uninitialized menus\n");
      return false;
    }
    const u32 length = r8(title);
    const std::vector<u8> text(memory.begin() + title + 1, memory.begin() + title + 1 + length);
    if (!ensure_menu_proc(sp)) {
      w16(0x220, (u16)-108);
      return true;
    }
    const int error = new_handle(16 + length, sp, true, handle);
    w16(0x220, (u16)error);
    if (error) return true;
    const u32 address = r32(handle);
    w16(address, id);
    w32(address + 6, menu_proc);
    w32(address + 10, 0xffffffff);
    w8(address + 14, (u8)length);
    std::copy(text.begin(), text.end(), memory.begin() + address + 15);
    menu_records.insert(handle);
    return true;
  }

  bool get_new_menu(u32 sp, u16 id, u32& handle) {
    handle = 0;
    if (!menu_handle || !memory[0xa5e]) {
      std::fprintf(stderr, "cocaine: 68k GetMenu requires initialized menus and resource loading\n");
      return false;
    }
    const ClassicResource* resource = find(0x4d454e55, id, true);
    if (!resource) {
      std::fprintf(stderr, "cocaine: 68k MENU ID %d not in application fork\n", (int)(int16_t)id);
      return true;
    }
    if (!menu_color_warning && find(0x6d637462, id, true)) {
      std::fprintf(stderr, "cocaine: 68k menu color resources are not supported\n");
      menu_color_warning = true;
    }
    if (!get_resource(*resource, handle)) return false;
    const auto entry = std::find_if(resource_handles.begin(), resource_handles.end(),
        [handle](const LoadedResource& item) { return item.handle == handle; });
    const u32 address = entry->address;
    const u32 size = handle_states[(handle - kHandleStart) / 4].logical_size;
    if (r32(handle) != address || size < 16) {
      std::fprintf(stderr, "cocaine: invalid 68k MENU resource\n");
      return false;
    }
    const bool initialized = menu_records.count(handle);
    if ((!initialized && r32(address + 6) != 0) ||
        (initialized && r32(address + 6) != menu_proc)) {
      std::fprintf(stderr, "cocaine: 68k custom or modified menu definition is not supported\n");
      return false;
    }
    u32 offset = 15u + memory[address + 14];
    if (offset >= size) {
      std::fprintf(stderr, "cocaine: invalid 68k MENU title\n");
      return false;
    }
    while (offset < size && memory[address + offset]) {
      const u32 length = memory[address + offset++];
      if (length + 4 > size - offset) {
        std::fprintf(stderr, "cocaine: invalid 68k MENU item\n");
        return false;
      }
      offset += length + 4;
    }
    if (offset >= size) {
      std::fprintf(stderr, "cocaine: unterminated 68k MENU resource\n");
      return false;
    }
    if (!initialized) {
      if (!ensure_menu_proc(sp)) return false;
      w32(address + 6, menu_proc);
      menu_records.insert(handle);
    }
    return true;
  }

  bool get_new_mbar(u32 sp, u16 id, u32& result) {
    result = 0;
    if (!menu_handle || !memory[0xa5e]) {
      std::fprintf(stderr, "cocaine: 68k GetNewMBar requires initialized menus and resource loading\n");
      return false;
    }
    const ClassicResource* bar = find(0x4d424152, id, true);
    if (!bar) {
      std::fprintf(stderr, "cocaine: 68k MBAR ID %d not in application fork\n", (int)(int16_t)id);
      return true;
    }
    u32 bar_handle;
    if (!get_resource(*bar, bar_handle)) return false;
    const auto bar_entry = std::find_if(resource_handles.begin(), resource_handles.end(),
        [bar_handle](const LoadedResource& entry) { return entry.handle == bar_handle; });
    const u32 bar_address = bar_entry->address;
    const u32 bar_size = handle_states[(bar_handle - kHandleStart) / 4].logical_size;
    if (r32(bar_handle) != bar_address || bar_size < 2) {
      std::fprintf(stderr, "cocaine: invalid 68k MBAR resource\n");
      return false;
    }
    const u32 count = r16(bar_address);
    if (count > (bar_size - 2) / 2 || count > (0xffff - 6) / 6) {
      std::fprintf(stderr, "cocaine: invalid 68k MBAR menu count\n");
      return false;
    }
    std::vector<u32> menus;
    std::unordered_set<u16> ids;
    for (u32 i = 0; i < count; ++i) {
      const u16 resource_id = r16(bar_address + 2 + i * 2);
      u32 handle;
      if (!get_new_menu(sp, resource_id, handle)) return false;
      if (handle && ids.insert(r16(r32(handle))).second) menus.push_back(handle);
    }
    const u32 size = 12 + (u32)menus.size() * 6;
    if (!new_menu_list(sp, size, result)) return false;
    const u32 list = r32(result);
    w16(list, (u16)(menus.size() * 6));
    w16(list + 2, 10);
    for (size_t i = 0; i < menus.size(); ++i) {
      w32(list + 6 + (u32)i * 6, menus[i]);
      w16(list + 10 + (u32)i * 6, 10);
    }
    w16(list + 10 + (u32)menus.size() * 6, (u16)(6 + menus.size() * 6));
    return true;
  }

  bool menu_record_address(u32 handle, u32& address) const {
    if (handle < kHandleStart || handle >= kHandleLimit || (handle & 3) ||
        !menu_records.count(handle)) return false;
    const HandleState& state = handle_states[(handle - kHandleStart) / 4];
    if (!state.address || r32(handle) != state.address || state.logical_size < 16 ||
        !valid(state.address, state.logical_size)) return false;
    const bool managed = std::any_of(managed_handles.begin(), managed_handles.end(),
        [handle, &state](const ManagedHandle& item) {
          return item.handle == handle && item.address == state.address;
        });
    const bool resource = std::any_of(resource_handles.begin(), resource_handles.end(),
        [handle, &state](const LoadedResource& item) {
          return item.handle == handle && item.address == state.address;
        });
    if (!managed && !resource) return false;
    address = state.address;
    return true;
  }

  bool menu_list_contents(u32 handle, u32& address, u32& size) const {
    const auto source = std::find_if(menu_lists.begin(), menu_lists.end(),
        [handle](const MenuList& list) { return list.handle == handle; });
    if (source == menu_lists.end() || r32(handle) != source->address) {
      std::fprintf(stderr, "cocaine: invalid 68k menu list handle\n");
      return false;
    }
    address = source->address;
    size = source->size;
    // The following word is the drawn bar's right edge, not a fixed header value.
    const u32 bar_bytes = r16(address);
    if (bar_bytes % 6 || size < 12 || (size - 12) % 6 ||
        bar_bytes > size - 12) {
      std::fprintf(stderr, "cocaine: invalid 68k menu list contents\n");
      return false;
    }
    const u32 menu_bytes = size - 12;
    if (r16(address + 10 + menu_bytes) != menu_bytes + 6) {
      std::fprintf(stderr, "cocaine: invalid 68k menu list contents\n");
      return false;
    }
    for (u32 i = 0; i < menu_bytes; i += 6) {
      const u32 menu = r32(address + 6 + i);
      u32 menu_address;
      if (!menu_record_address(menu, menu_address)) {
        std::fprintf(stderr, "cocaine: invalid 68k menu record handle\n");
        return false;
      }
    }
    return true;
  }

  bool get_menu_handle(u16 id, u32& result) const {
    u32 address, size;
    if (!menu_handle || !menu_list_contents(menu_handle, address, size)) return false;
    result = 0;
    for (u32 i = 0; i < size - 12; i += 6) {
      const u32 handle = r32(address + 6 + i);
      if (r16(r32(handle)) == id) { result = handle; break; }
    }
    return true;
  }

  bool change_menu_list(u32 sp, u32 new_menu, int16_t before_id, bool insert) {
    u32 list, size;
    if (!menu_handle || !menu_list_contents(menu_handle, list, size)) return false;
    if (insert && before_id < 0 && before_id != -1) {
      std::fprintf(stderr, "cocaine: invalid 68k InsertMenu position %d\n", before_id);
      return false;
    }
    u32 menu_address = 0;
    std::vector<u32> items;
    if (insert && !menu_items(new_menu, menu_address, items)) return false;
    if (insert && before_id == -1 &&
        (r16(menu_address) == 0 || r16(menu_address) > 235)) {
      std::fprintf(stderr, "cocaine: invalid 68k application submenu ID %u\n",
                   r16(menu_address));
      return false;
    }
    const u32 bar_count = r16(list) / 6;
    const u32 menu_count = (size - 12) / 6;
    std::vector<u32> menus;
    menus.reserve(menu_count + (insert ? 1 : 0));
    size_t new_bar_count = bar_count;
    bool inserted = false, removed = false;
    for (u32 i = 0; i < menu_count; ++i) {
      const u32 existing = r32(list + 6 + i * 6);
      const u16 id = r16(r32(existing));
      if (insert && id == r16(menu_address)) {
        return true;
      }
      if (!insert && id == (u16)before_id) {
        removed = true;
        if (i < bar_count) --new_bar_count;
        continue;
      }
      if (insert && before_id >= 0 && i < bar_count &&
          id == (u16)before_id) {
        menus.push_back(new_menu);
        inserted = true;
        ++new_bar_count;
      }
      menus.push_back(existing);
    }
    if (insert && before_id >= 0 && !inserted) {
      menus.insert(menus.begin() + new_bar_count, new_menu);
      ++new_bar_count;
    } else if (insert && before_id == -1) {
      menus.push_back(new_menu);
    }
    if (!insert && !removed) return true;
    const u32 new_size = 12 + (u32)menus.size() * 6;
    if (new_size > 65535) {
      std::fprintf(stderr, "cocaine: 68k menu list is too large\n");
      return false;
    }
    u32 handle;
    if (!new_menu_list(sp, new_size, handle)) return false;
    const u32 address = r32(handle);
    w16(address, (u16)(new_bar_count * 6));
    w16(address + 2, 10);
    for (size_t i = 0; i < menus.size(); ++i) {
      w32(address + 6 + (u32)i * 6, menus[i]);
      w16(address + 10 + (u32)i * 6, 10);
    }
    w16(address + 10 + (u32)menus.size() * 6, (u16)(6 + menus.size() * 6));
    const auto old = std::find_if(menu_lists.begin(), menu_lists.end(),
        [this](const MenuList& entry) { return entry.handle == menu_handle; });
    free_block(free_resources, {old->address, (old->size + 3) & ~3u});
    forget_handle(menu_handle);
    menu_lists.erase(old);
    menu_handle = handle;
    menu_address = address;
    w32(0xa1c, handle);
    return true;
  }

  bool menu_items(u32 handle, u32& address, std::vector<u32>& items) const {
    if (!menu_record_address(handle, address)) {
      std::fprintf(stderr, "cocaine: invalid 68k menu handle\n");
      return false;
    }
    const u32 size = handle_states[(handle - kHandleStart) / 4].logical_size;
    u32 offset = 15u + memory[address + 14];
    if (offset >= size) {
      std::fprintf(stderr, "cocaine: invalid 68k menu title\n");
      return false;
    }
    items.clear();
    while (offset < size && memory[address + offset]) {
      const u32 length = memory[address + offset];
      if (length + 5 > size - offset) {
        std::fprintf(stderr, "cocaine: invalid 68k menu item\n");
        return false;
      }
      items.push_back(offset);
      offset += length + 5;
    }
    if (offset >= size) {
      std::fprintf(stderr, "cocaine: unterminated 68k menu items\n");
      return false;
    }
    return true;
  }

  bool submenu_handle(u32 list, u32 list_size, u16 id, u32& handle) const {
    handle = 0;
    const u32 bar_bytes = r16(list);
    for (u32 offset = bar_bytes; offset < list_size - 12; offset += 6) {
      const u32 candidate = r32(list + 6 + offset);
      if (r16(r32(candidate)) == id) {
        handle = candidate;
        return true;
      }
    }
    return true;
  }

  bool integrated_menu_items(u32 list, u32 list_size, u32 handle,
                            std::unordered_set<u16>& path,
                            std::vector<ClassicIntegratedMenuItem>& output) const {
    u32 address;
    std::vector<u32> items;
    if (!menu_items(handle, address, items)) return false;
    const u16 id = r16(address);
    if (!path.insert(id).second) {
      std::fprintf(stderr, "cocaine: cyclic 68k hierarchical menu linkage\n");
      return false;
    }
    const u32 flags = r32(address + 10);
    const bool menu_enabled = flags & 1;
    output.clear();
    for (size_t index = 0; index < items.size(); ++index) {
      const u32 item = address + items[index];
      const u32 length = memory[item];
      ClassicIntegratedMenuItem entry;
      entry.title.assign(memory.begin() + item + 1,
                         memory.begin() + item + 1 + length);
      entry.enabled = menu_enabled &&
          (index >= 31 || (flags & (1u << (index + 1))));
      entry.separator = length == 1 && memory[item + 1] == '-';
      const u8 command = memory[item + length + 2];
      if (command == 0x1b) {
        const u16 submenu_id = memory[item + length + 3];
        entry.hierarchical = true;
        entry.submenu_id = (int16_t)submenu_id;
        u32 child;
        if (!submenu_handle(list, list_size, submenu_id, child)) {
          path.erase(id);
          return false;
        }
        if (child) {
          entry.submenu_available = true;
          if (!(r32(r32(child) + 10) & 1)) entry.enabled = false;
          if (!integrated_menu_items(list, list_size, child, path,
                                     entry.submenu_items)) {
            path.erase(id);
            return false;
          }
        } else {
          entry.enabled = false;
        }
      } else {
        entry.checked = memory[item + length + 3] != 0;
        entry.shortcut = command;
      }
      output.push_back(std::move(entry));
    }
    path.erase(id);
    return true;
  }

  bool dispose_menu(u32 handle) {
    u32 address, list, size;
    if (!menu_record_address(handle, address) || !menu_handle ||
        !menu_list_contents(menu_handle, list, size)) {
      std::fprintf(stderr, "cocaine: invalid 68k DisposeMenu handle\n");
      return false;
    }
    for (u32 offset = 0; offset < size - 12; offset += 6) {
      if (r32(list + 6 + offset) == handle) {
        std::fprintf(stderr, "cocaine: cannot dispose an inserted 68k menu\n");
        return false;
      }
    }
    const auto managed = std::find_if(managed_handles.begin(), managed_handles.end(),
        [handle](const ManagedHandle& item) { return item.handle == handle; });
    if (managed == managed_handles.end()) return release_resource(handle);
    const int error = dispose_managed_handle(handle);
    w16(0x220, (u16)error);
    return error == 0;
  }

  bool append_menu(u32 sp, u32 handle, u32 text_address) {
    u32 address;
    std::vector<u32> items;
    if (!menu_items(handle, address, items)) return false;
    if (text_address < 0x1000 || !valid(text_address, 1) ||
        !valid(text_address, (u32)r8(text_address) + 1)) {
      std::fprintf(stderr, "cocaine: invalid 68k AppendMenu string\n");
      return false;
    }
    const u32 length = r8(text_address);
    const std::vector<u8> text(memory.begin() + text_address + 1,
                               memory.begin() + text_address + 1 + length);
    if (text.empty()) {
      std::fprintf(stderr, "cocaine: empty 68k AppendMenu string\n");
      return false;
    }
    std::vector<u8> added;
    u32 flags = r32(address + 10);
    size_t index = 0, count = items.size();
    while (index < text.size()) {
      std::vector<u8> label;
      u8 icon = 0, command = 0, mark = 0, style = 0;
      bool enabled = true;
      while (index < text.size() && text[index] != ';' && text[index] != '\r') {
        const u8 ch = text[index++];
        if (ch == '(') {
          enabled = false;
        } else if (ch == '^' || ch == '!' || ch == '/') {
          if (index == text.size() || text[index] == ';' || text[index] == '\r') {
            std::fprintf(stderr, "cocaine: incomplete 68k AppendMenu metacharacter\n");
            return false;
          }
          const u8 value = text[index++];
          if (ch == '^') icon = value;
          else if (ch == '!') mark = value;
          else command = value;
        } else if (ch == '<') {
          while (index < text.size()) {
            u8 bit = 0;
            switch (text[index]) {
              case 'B': bit = 1; break;
              case 'I': bit = 2; break;
              case 'U': bit = 4; break;
              case 'O': bit = 8; break;
              case 'S': bit = 16; break;
              default: break;
            }
            if (!bit) break;
            style |= bit;
            ++index;
          }
        } else {
          label.push_back(ch);
        }
      }
      if (label.empty() || (!enabled && count >= 31)) {
        std::fprintf(stderr, "cocaine: unsupported 68k AppendMenu item\n");
        return false;
      }
      if (count < 31) {
        const u32 bit = 1u << (count + 1);
        flags = enabled ? flags | bit : flags & ~bit;
      }
      ++count;
      added.push_back((u8)label.size());
      added.insert(added.end(), label.begin(), label.end());
      added.insert(added.end(), {icon, command, mark, style});
      if (index < text.size()) ++index;
    }
    const u32 size = handle_states[(handle - kHandleStart) / 4].logical_size;
    const u32 end = items.empty() ? 15u + memory[address + 14]
                                 : items.back() + 5u + memory[address + items.back()];
    std::vector<u8> contents(memory.begin() + address, memory.begin() + address + size);
    contents.insert(contents.begin() + end, added.begin(), added.end());
    const int error = set_handle_size(handle, (u32)contents.size(), sp);
    w16(0x220, (u16)error);
    if (error) return true;
    address = r32(handle);
    std::copy(contents.begin(), contents.end(), memory.begin() + address);
    w32(address + 10, flags);
    return true;
  }

  bool set_menu_item_enabled(u32 handle, int16_t item, bool enabled) {
    u32 address;
    std::vector<u32> items;
    if (!menu_items(handle, address, items)) return false;
    if (item < 0 || (item && (size_t)item > items.size()) || item > 31) {
      std::fprintf(stderr, "cocaine: unsupported 68k menu item number %d\n", item);
      return false;
    }
    const u32 bit = 1u << item;
    const u32 flags = r32(address + 10);
    w32(address + 10, enabled ? flags | bit : flags & ~bit);
    return true;
  }

  bool menu_key(u8 key, u32& result) const {
    u32 list, size;
    if (!menu_handle || !menu_list_contents(menu_handle, list, size)) return false;
    result = 0;
    const auto uppercase = [](u8 value) -> u8 {
      return value >= 'a' && value <= 'z' ? value - ('a' - 'A') : value;
    };
    for (u32 i = 0; i < size - 12; i += 6) {
      u32 address;
      std::vector<u32> items;
      if (!menu_items(r32(list + 6 + i), address, items)) return false;
      const u32 flags = r32(address + 10);
      if (!(flags & 1)) continue;
      for (size_t n = 0; n < items.size(); ++n) {
        const u32 offset = address + items[n];
        const u8 length = memory[offset];
        const u8 command = memory[offset + length + 2];
        if (command && command != 0x1b && uppercase(command) == uppercase(key) &&
            (n >= 31 || (flags & (1u << (n + 1)))) &&
            !(length == 1 && memory[offset + 1] == '-')) {
          result = (u32)r16(address) << 16 | (u32)(n + 1);
          return true;
        }
      }
    }
    return true;
  }

  bool append_res_menu(u32 sp, u32 menu, u32 type) {
    u32 address;
    std::vector<u32> items;
    if (!menu_items(menu, address, items)) {
      std::fprintf(stderr, "cocaine: invalid 68k AppendResMenu menu handle\n");
      return false;
    }
    if (type == 0x44525652) {
      if (count_resources(type)) {
        std::fprintf(stderr, "cocaine: 68k desk accessory drivers are not supported\n");
        return false;
      }
      memory[0xa5e] = 1;
      std::fprintf(stderr, "cocaine: 68k AppendResMenu: no system desk accessories or "
                   "Apple Menu Items are available\n");
      return true;
    }
    if (type == 0x464f4e54 || type == 0x464f4e44) {
      std::fprintf(stderr, "cocaine: 68k AppendResMenu font enumeration is not supported\n");
      return false;
    }
    memory[0xa5e] = 1;
    struct NamedResource {
      std::vector<u8> name;
      CFStringRef sort_name;
    };
    std::vector<NamedResource> names;
    bool ok = true;
    visit_resource_maps(false, [&](int, u16, const auto& entries) {
      for (const auto& resource : entries) {
        if (resource.type != type) continue;
        u32 handle;
        if (!get_resource(resource, handle)) {
          ok = false;
          return false;
        }
        if (resource.name.empty() || resource.name[0] == '.' || resource.name[0] == '%') continue;
        if (resource.name.size() > 255) {
          std::fprintf(stderr, "cocaine: invalid 68k resource menu name\n");
          ok = false;
          return false;
        }
        CFStringRef name = CFStringCreateWithBytes(nullptr, resource.name.data(),
            resource.name.size(), kCFStringEncodingMacRoman, false);
        if (!name) {
          std::fprintf(stderr, "cocaine: cannot decode 68k resource menu name\n");
          ok = false;
          return false;
        }
        names.push_back({resource.name, name});
      }
      return true;
    });
    if (ok && !menu_items(menu, address, items)) ok = false;
    if (ok)
      std::stable_sort(names.begin(), names.end(), [](const auto& a, const auto& b) {
        return CFStringCompare(a.sort_name, b.sort_name,
            kCFCompareCaseInsensitive | kCFCompareDiacriticInsensitive) == kCFCompareLessThan;
      });
    std::vector<u8> added;
    u32 flags = r32(address + 10);
    size_t count = items.size();
    for (const auto& item : names) {
      CFRelease(item.sort_name);
      added.push_back((u8)item.name.size());
      added.insert(added.end(), item.name.begin(), item.name.end());
      added.insert(added.end(), {0, 0, 0, 0});
      if (count < 31) flags |= 1u << (count + 1);
      ++count;
    }
    if (!ok) return false;
    if (!added.empty()) {
      const u32 size = handle_states[(menu - kHandleStart) / 4].logical_size;
      const u32 end = items.empty() ? 15u + memory[address + 14]
                                   : items.back() + 5u + memory[address + items.back()];
      std::vector<u8> contents(memory.begin() + address, memory.begin() + address + size);
      contents.insert(contents.begin() + end, added.begin(), added.end());
      const int error = set_handle_size(menu, (u32)contents.size(), sp);
      w16(0x220, (u16)error);
      if (error) return true;
      address = r32(menu);
      std::copy(contents.begin(), contents.end(), memory.begin() + address);
      w32(address + 10, flags);
    }
    return true;
  }

  bool menu_colors(u32& white, u32& black) const {
    if (color_table_snapshot.size() != 8 + 256 * 8) {
      std::fprintf(stderr, "cocaine: invalid 68k menu color table\n");
      return false;
    }
    u32 minimum = UINT32_MAX, maximum = 0;
    black = white = 0;
    for (u32 i = 0; i < 256; ++i) {
      const u32 offset = 8 + i * 8;
      const u32 brightness = (u32)color_table_snapshot[offset + 2] * 256 +
          color_table_snapshot[offset + 3] +
          (u32)color_table_snapshot[offset + 4] * 256 + color_table_snapshot[offset + 5] +
          (u32)color_table_snapshot[offset + 6] * 256 + color_table_snapshot[offset + 7];
      if (brightness < minimum) { minimum = brightness; black = i; }
      if (brightness > maximum) { maximum = brightness; white = i; }
    }
    return true;
  }

  bool draw_menu_bar(u32 sp) {
    u32 list, size;
    if (!menu_handle || !menu_list_contents(menu_handle, list, size)) return false;
    const u32 offset = r16(list);
    std::vector<u8> pixels(screen_width * 19, 255);
    CGColorSpaceRef colors = CGColorSpaceCreateDeviceGray();
    if (!colors) {
      std::fprintf(stderr, "cocaine: cannot create 68k menu color space\n");
      return false;
    }
    CGContextRef context = CGBitmapContextCreate(pixels.data(), screen_width, 19, 8,
                                                  screen_width, colors, kCGImageAlphaNone);
    CGColorSpaceRelease(colors);
    CTFontRef font = CTFontCreateWithName(CFSTR("Helvetica"), 12, nullptr);
    if (!context || !font) {
      if (context) CGContextRelease(context);
      if (font) CFRelease(font);
      std::fprintf(stderr, "cocaine: cannot create 68k menu drawing context or font\n");
      return false;
    }
    CGContextSetGrayFillColor(context, 0, 1);
    CGContextSetShouldAntialias(context, false);
    const void* key = kCTFontAttributeName;
    const void* value = font;
    CFDictionaryRef attributes = CFDictionaryCreate(nullptr, &key, &value, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    bool ok = attributes != nullptr;
    u32 left = 10, highlight_left = 0, highlight_right = 0;
    std::vector<u16> positions;
    for (u32 i = 0; ok && i < offset; i += 6) {
      const u32 handle = r32(list + 6 + i);
      u32 menu;
      if (!menu_record_address(handle, menu)) {
        std::fprintf(stderr, "cocaine: invalid 68k menu record while drawing\n");
        ok = false;
        break;
      }
      const u32 size = handle_states[(handle - kHandleStart) / 4].logical_size;
      if (size < 16) {
        std::fprintf(stderr, "cocaine: invalid 68k menu title while drawing\n");
        ok = false;
        break;
      }
      const u32 length = memory[menu + 14];
      if (15 + length >= size) {
        std::fprintf(stderr, "cocaine: invalid 68k menu title while drawing\n");
        ok = false;
        break;
      }
      const UniChar apple_symbol = 0x25cf;
      CFStringRef title = length == 1 && memory[menu + 15] == 0x14
          ? CFStringCreateWithCharacters(nullptr, &apple_symbol, 1)
          : CFStringCreateWithBytes(nullptr, memory.data() + menu + 15, length,
                                    kCFStringEncodingMacRoman, false);
      CFAttributedStringRef text = title ? CFAttributedStringCreate(nullptr, title, attributes) : nullptr;
      CTLineRef line = text ? CTLineCreateWithAttributedString(text) : nullptr;
      if (title) CFRelease(title);
      if (text) CFRelease(text);
      if (!line) { ok = false; break; }
      const double width = CTLineGetTypographicBounds(line, nullptr, nullptr, nullptr);
      if (!std::isfinite(width) || width < 0 || width > 32755 || left + (u32)std::ceil(width) + 12 > 32767) {
        CFRelease(line);
        std::fprintf(stderr, "cocaine: 68k menu bar is too wide\n");
        ok = false;
        break;
      }
      positions.push_back((u16)left);
      CGContextSetGrayFillColor(context, (r32(menu + 10) & 1) ? 0 : 0.6, 1);
      CGContextSetTextPosition(context, left + 6, 4);
      CTLineDraw(line, context);
      CFRelease(line);
      left += (u32)std::ceil(width) + 12;
      if (r16(menu) == r16(0xa26) && r16(0xa26)) {
        highlight_left = positions.back();
        highlight_right = left;
      }
    }
    if (attributes) CFRelease(attributes);
    CFRelease(font);
    CGContextRelease(context);
    if (!ok) {
      std::fprintf(stderr, "cocaine: cannot draw 68k menu bar\n");
      return false;
    }
    if (highlight_right) {
      for (u32 y = 0; y < 19; ++y)
        for (u32 x = highlight_left; x < std::min<u32>(highlight_right, screen_width); ++x)
          pixels[y * screen_width + x] = 255 - pixels[y * screen_width + x];
    }
    u32 white_index = 0, black_index = 0;
    if (quickdraw && (!init_color(sp) || !menu_colors(white_index, black_index))) {
      std::fprintf(stderr, "cocaine: cannot determine 68k menu colors\n");
      return false;
    }
    for (size_t i = 0; i < positions.size(); ++i)
      w16(list + 10 + (u32)i * 6, positions[i]);
    w16(list + 2, (u16)left);
    // With MBarHeight 0 the application has hidden the menu bar and owns those screen rows.
    if (!r16(0xbaa)) return true;
    for (u32 y = 0; y < 19; ++y) {
      for (u32 x = 0; x < screen_width; x += 8) {
        u8 bits = 0;
        for (u32 bit = 0; bit < 8; ++bit) {
          const u8 shade = pixels[y * screen_width + x + bit];
          const bool black = shade < 128 || (shade < 220 && ((x + bit + y) & 1) == 0);
          if (black) bits |= (u8)(0x80 >> bit);
          if (color_initialized)
            memory[color_pixels + y * screen_width + x + bit] =
                (u8)(black ? black_index : white_index);
        }
        memory[screen_base + y * screen_row_bytes + x / 8] = bits;
      }
    }
    std::fill_n(memory.begin() + screen_base + 19 * screen_row_bytes, screen_row_bytes, 0xff);
    if (color_initialized)
      std::fill_n(memory.begin() + color_pixels + 19 * screen_width, screen_width, (u8)black_index);
    return !color_initialized ||
        quickdraw->present(std::span<const u8>(memory.data() + color_pixels,
                                               screen_width * screen_height),
                           color_table_snapshot, true);
  }

  bool track_nested_menu(u32 sp, u32 list, u32 list_size, u32 root,
                         u32 root_left, int16_t& h, int16_t& v,
                         u32& result, bool& switched) {
    constexpr int row_height = 18, bar_bottom = 20;
    struct Popup {
      u32 handle, address, flags;
      std::vector<u32> items;
      std::vector<u32> children;
      std::vector<u8> pixels;
      int left, top, width, height, highlight = -1;
    };
    const auto enabled = [](u32 flags, size_t item) {
      return (flags & 1) && (item >= 31 || (flags & (1u << (item + 1))));
    };
    auto make_popup = [&](u32 handle, int left, int top, Popup& popup) -> bool {
      popup = {};
      popup.handle = handle;
      if (!menu_items(handle, popup.address, popup.items)) return false;
      popup.flags = r32(popup.address + 10);
      if (popup.items.size() > 25) {
        std::fprintf(stderr, "cocaine: scrolling 68k hierarchical menus are not supported\n");
        return false;
      }
      popup.height = (int)popup.items.size() * row_height + 2;
      popup.width = 90;
      popup.children.resize(popup.items.size());
      popup.highlight = -1;
      CGColorSpaceRef colors = CGColorSpaceCreateDeviceGray();
      CTFontRef font = CTFontCreateWithName(CFSTR("Helvetica"), 12, nullptr);
      if (!colors || !font) {
        if (colors) CGColorSpaceRelease(colors);
        if (font) CFRelease(font);
        std::fprintf(stderr, "cocaine: cannot create 68k menu font or color space\n");
        return false;
      }
      const void* key = kCTFontAttributeName;
      const void* value = font;
      CFDictionaryRef attributes = CFDictionaryCreate(nullptr, &key, &value, 1,
          &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
      std::vector<CTLineRef> lines;
      bool ok = attributes != nullptr;
      for (size_t i = 0; ok && i < popup.items.size(); ++i) {
        const u32 item = popup.address + popup.items[i], length = memory[item];
        if (memory[item + length + 2] == 0x1b &&
            !submenu_handle(list, list_size, memory[item + length + 3], popup.children[i])) {
          ok = false;
          break;
        }
        CFStringRef title = CFStringCreateWithBytes(nullptr, memory.data() + item + 1,
            length, kCFStringEncodingMacRoman, false);
        CFAttributedStringRef text = title
            ? CFAttributedStringCreate(nullptr, title, attributes) : nullptr;
        CTLineRef line = text ? CTLineCreateWithAttributedString(text) : nullptr;
        if (title) CFRelease(title);
        if (text) CFRelease(text);
        if (!line) { ok = false; break; }
        lines.push_back(line);
        const double measured = CTLineGetTypographicBounds(line, nullptr, nullptr, nullptr);
        const int margin = popup.children[i] ? 64 : 48;
        if (!std::isfinite(measured) || measured < 0 ||
            measured > (int)screen_width - margin) {
          ok = false;
          break;
        }
        popup.width = std::max(popup.width, (int)std::ceil(measured) + margin);
      }
      popup.left = std::clamp(left, 0, std::max(0, (int)screen_width - popup.width));
      popup.top = std::clamp(top, bar_bottom,
          std::max(bar_bottom, (int)screen_height - popup.height));
      popup.pixels.assign((size_t)popup.width * popup.height, 255);
      CGContextRef context = ok ? CGBitmapContextCreate(popup.pixels.data(),
          popup.width, popup.height, 8, popup.width, colors, kCGImageAlphaNone) : nullptr;
      if (!context) ok = false;
      if (ok) {
        CGContextSetShouldAntialias(context, false);
        for (size_t i = 0; i < popup.items.size(); ++i) {
          const u32 item = popup.address + popup.items[i], length = memory[item];
          const u8 command = memory[item + length + 2];
          const bool hierarchy = command == 0x1b;
          const bool active = enabled(popup.flags, i) &&
              (!hierarchy || (popup.children[i] && (r32(r32(popup.children[i]) + 10) & 1)));
          CGContextSetGrayFillColor(context, active ? 0 : 0.6, 1);
          if (length == 1 && memory[item + 1] == '-') {
            CGContextFillRect(context, CGRectMake(4, popup.height - 1 - i * row_height - 9,
                                                   popup.width - 8, 1));
            continue;
          }
          const CGFloat baseline = popup.height - 1 - (i + 1) * row_height + 4;
          CGContextSetTextPosition(context, 18, baseline);
          CTLineDraw(lines[i], context);
          const auto label = [&](CFStringRef string, CGFloat x) {
            CFAttributedStringRef text = string
                ? CFAttributedStringCreate(nullptr, string, attributes) : nullptr;
            CTLineRef line = text ? CTLineCreateWithAttributedString(text) : nullptr;
            if (text) CFRelease(text);
            if (!line) return false;
            CGContextSetTextPosition(context, x, baseline);
            CTLineDraw(line, context);
            CFRelease(line);
            return true;
          };
          if (hierarchy && popup.children[i]) {
            const UniChar arrow = 0x25b8;
            CFStringRef string = CFStringCreateWithCharacters(nullptr, &arrow, 1);
            if (!label(string, popup.width - 18)) ok = false;
            if (string) CFRelease(string);
          } else if (!hierarchy) {
            if (memory[item + length + 3]) {
              const UniChar check = 0x2713;
              CFStringRef string = CFStringCreateWithCharacters(nullptr, &check, 1);
              if (!label(string, 4)) ok = false;
              if (string) CFRelease(string);
            }
            if (command) {
              const UniChar symbol = 0x2318;
              CFMutableStringRef shortcut = CFStringCreateMutable(nullptr, 0);
              CFStringRef letter = CFStringCreateWithBytes(nullptr, &command, 1,
                  kCFStringEncodingMacRoman, false);
              if (shortcut && letter) {
                CFStringAppendCharacters(shortcut, &symbol, 1);
                CFStringAppend(shortcut, letter);
              }
              if (!shortcut || !letter || !label(shortcut, popup.width - 27)) ok = false;
              if (shortcut) CFRelease(shortcut);
              if (letter) CFRelease(letter);
            }
          }
        }
      }
      if (context) CGContextRelease(context);
      for (CTLineRef line : lines) CFRelease(line);
      if (attributes) CFRelease(attributes);
      CFRelease(font);
      CGColorSpaceRelease(colors);
      if (!ok) {
        std::fprintf(stderr, "cocaine: cannot draw 68k hierarchical menu items\n");
        return false;
      }
      for (int x = 0; x < popup.width; ++x)
        popup.pixels[x] = popup.pixels[(popup.height - 1) * popup.width + x] = 0;
      for (int y = 0; y < popup.height; ++y)
        popup.pixels[y * popup.width] = popup.pixels[y * popup.width + popup.width - 1] = 0;
      return true;
    };

    Popup first;
    if (!make_popup(root, (int)root_left, bar_bottom, first)) return false;
    u32 white, black;
    if (!menu_colors(white, black)) return false;
    w16(0xa26, r16(first.address));
    if (!draw_menu_bar(sp)) return false;
    const std::vector<u8> saved(memory.begin() + color_pixels,
                                memory.begin() + color_pixels + screen_width * screen_height);
    std::vector<Popup> path;
    path.push_back(std::move(first));
    auto restore = [&]() {
      std::copy(saved.begin(), saved.end(), memory.begin() + color_pixels);
      return quickdraw->present(
          std::span<const u8>(memory.data() + color_pixels, screen_width * screen_height),
          color_table_snapshot, true);
    };
    auto fail = [&]() {
      restore();
      w16(0xa26, 0);
      draw_menu_bar(sp);
      return false;
    };
    auto paint = [&]() {
      std::copy(saved.begin(), saved.end(), memory.begin() + color_pixels);
      for (const auto& popup : path) {
        for (int py = 0; py < popup.height && popup.top + py < (int)screen_height; ++py) {
          for (int px = 0; px < popup.width && popup.left + px < (int)screen_width; ++px) {
            const u8 shade = popup.pixels[py * popup.width + px];
            bool dark = shade < 128 || (shade < 220 && ((px + py) & 1) == 0);
            if (popup.highlight >= 0 && py > 0 &&
                (py - 1) / row_height == popup.highlight &&
                px > 0 && px + 1 < popup.width) dark = !dark;
            memory[color_pixels + (popup.top + py) * screen_width + popup.left + px] =
                (u8)(dark ? black : white);
          }
        }
      }
      return quickdraw->present(
          std::span<const u8>(memory.data() + color_pixels, screen_width * screen_height),
          color_table_snapshot, true);
    };

    for (;;) {
      ClassicInputEvent input;
      bool found = false;
      if (!quickdraw->input_event(1u << 2, true, input, found) || !input.available) {
        std::fprintf(stderr, "cocaine: 68k MenuSelect requires mouse input\n");
        return fail();
      }
      const int x = input.h, y = input.v;
      if (!found && y >= 0 && y < bar_bottom && x >= 0 && x < screen_width) {
        for (u32 i = 0; i < r16(list); i += 6) {
          const u32 start = r16(list + 10 + i);
          const u32 end = i + 6 < r16(list) ? r16(list + 16 + i) : r16(list + 2);
          const u32 candidate = r32(list + 6 + i);
          if ((u32)x < start || (u32)x >= end || candidate == root) continue;
          u32 candidate_address;
          std::vector<u32> candidate_items;
          if (!menu_items(candidate, candidate_address, candidate_items)) {
            return fail();
          }
          if ((r32(candidate_address + 10) & 1) && !candidate_items.empty()) {
            h = input.h;
            v = input.v;
            switched = true;
          }
          break;
        }
        if (switched) break;
      }
      int hit = -1;
      for (int depth = (int)path.size() - 1; depth >= 0; --depth) {
        const auto& popup = path[depth];
        if (x > popup.left && x < popup.left + popup.width - 1 &&
            y > popup.top && y < popup.top + popup.height - 1) {
          hit = depth;
          break;
        }
      }
      int selection = -1;
      bool hierarchy = false;
      if (hit >= 0) {
        Popup& popup = path[hit];
        const int index = (y - popup.top - 1) / row_height;
        if (index >= 0 && (size_t)index < popup.items.size()) {
          const u32 item = popup.address + popup.items[index], length = memory[item];
          hierarchy = memory[item + length + 2] == 0x1b;
          const u32 child = popup.children[index];
          if (enabled(popup.flags, index) && !(length == 1 && memory[item + 1] == '-') &&
              (!hierarchy || (child && (r32(r32(child) + 10) & 1)))) selection = index;
        }
        const bool same_child = selection >= 0 && hierarchy &&
            popup.highlight == selection && (size_t)hit + 1 < path.size();
        popup.highlight = selection;
        if (!same_child) {
          path.resize(hit + 1);
          if (selection >= 0 && hierarchy && !(found && input.what == 2)) {
            const u32 child = path[hit].children[selection];
            if (std::any_of(path.begin(), path.end(),
                            [child](const Popup& p) { return p.handle == child; })) {
              std::fprintf(stderr, "cocaine: cyclic 68k hierarchical menu linkage\n");
              return fail();
            }
            Popup next;
            if (!make_popup(child, 0, path[hit].top + 1 + selection * row_height, next)) {
              return fail();
            }
            const Popup& parent = path[hit];
            next.left = parent.left + parent.width + next.width <= (int)screen_width
                ? parent.left + parent.width - 1
                : std::max(0, parent.left - next.width + 1);
            path.push_back(std::move(next));
          }
        }
      } else {
        path.resize(1);
        path[0].highlight = -1;
      }
      if (!paint()) {
        return fail();
      }
      if (found && input.what == 2) {
        if (hit >= 0 && selection >= 0 && !hierarchy)
          result = (u32)r16(path[hit].address) << 16 | (u32)(selection + 1);
        break;
      }
      usleep(10000);
    }
    if (!restore()) return false;
    if (!result && !switched) {
      w16(0xa26, 0);
      return draw_menu_bar(sp);
    }
    return true;
  }

  bool track_menu(u32 sp, int16_t& h, int16_t& v, u32& result, bool& switched) {
    result = 0;
    switched = false;
    if (!quickdraw || !init_color(sp)) {
      std::fprintf(stderr, "cocaine: 68k MenuSelect requires Classic display presentation\n");
      return false;
    }
    u32 list, size;
    if (!menu_handle || !menu_list_contents(menu_handle, list, size)) return false;
    if (v < 0 || v >= 20 || h < 0 || h >= screen_width) return true;
    if (!draw_menu_bar(sp)) return false;
    u32 selected_handle = 0, left = 0;
    for (u32 i = 0; i < r16(list); i += 6) {
      const u32 start = r16(list + 10 + i);
      const u32 end = i + 6 < r16(list) ? r16(list + 16 + i) : r16(list + 2);
      if ((u32)h >= start && (u32)h < end) {
        selected_handle = r32(list + 6 + i);
        left = start;
        break;
      }
    }
    if (!selected_handle) return true;
    u32 address;
    std::vector<u32> items;
    if (!menu_items(selected_handle, address, items)) return false;
    const u32 flags = r32(address + 10);
    if (!(flags & 1) || items.empty()) return true;
    if (items.size() > 25) {
      std::fprintf(stderr, "cocaine: scrolling 68k menus are not supported\n");
      return false;
    }
    struct DesktopSubmenu {
      u32 handle = 0;
      u32 address = 0;
      u32 flags = 0;
      bool enabled = false;
      std::vector<u32> items;
      u32 width = 0;
      u32 height = 0;
      std::vector<u8> pixels;
    };
    std::vector<DesktopSubmenu> submenus(items.size());
    const auto item_enabled = [](u32 menu_flags, size_t index) {
      return (menu_flags & 1) &&
          (index >= 31 || (menu_flags & (1u << (index + 1))));
    };
    for (size_t index = 0; index < items.size(); ++index) {
      const u32 item = address + items[index];
      const u32 length = memory[item];
      if (memory[item + length + 2] != 0x1b) continue;
      const u16 id = memory[item + length + 3];
      auto& submenu = submenus[index];
      if (!submenu_handle(list, size, id, submenu.handle)) return false;
      if (!submenu.handle) continue;
      if (!menu_items(submenu.handle, submenu.address, submenu.items)) return false;
      submenu.flags = r32(submenu.address + 10);
      if (submenu.items.size() > 25) {
        std::fprintf(stderr, "cocaine: scrolling 68k hierarchical menus are not supported\n");
        return false;
      }
      for (u32 child_item : submenu.items) {
        const u32 child = submenu.address + child_item;
        if (memory[child + memory[child] + 2] == 0x1b) {
          return track_nested_menu(sp, list, size, selected_handle, left, h, v,
                                   result, switched);
        }
      }
      submenu.enabled = item_enabled(flags, index) && (submenu.flags & 1);
    }
    constexpr u32 row_height = 18, top = 20;
    const u32 height = (u32)items.size() * row_height + 2;
    CGColorSpaceRef colors = CGColorSpaceCreateDeviceGray();
    CTFontRef font = CTFontCreateWithName(CFSTR("Helvetica"), 12, nullptr);
    if (!colors || !font) {
      if (colors) CGColorSpaceRelease(colors);
      if (font) CFRelease(font);
      std::fprintf(stderr, "cocaine: cannot create 68k menu font or color space\n");
      return false;
    }
    const void* key = kCTFontAttributeName;
    const void* value = font;
    CFDictionaryRef attributes = CFDictionaryCreate(nullptr, &key, &value, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    std::vector<CTLineRef> lines;
    u32 width = 90;
    bool ok = attributes != nullptr;
    for (size_t item_index = 0; item_index < items.size(); ++item_index) {
      const u32 item = items[item_index];
      const u32 offset = address + item;
      CFStringRef title = CFStringCreateWithBytes(nullptr, memory.data() + offset + 1,
          memory[offset], kCFStringEncodingMacRoman, false);
      CFAttributedStringRef text = title && attributes
          ? CFAttributedStringCreate(nullptr, title, attributes) : nullptr;
      CTLineRef line = text ? CTLineCreateWithAttributedString(text) : nullptr;
      if (title) CFRelease(title);
      if (text) CFRelease(text);
      if (!line) { ok = false; break; }
      lines.push_back(line);
      const double text_width = CTLineGetTypographicBounds(line, nullptr, nullptr, nullptr);
      const u32 margin = submenus[item_index].handle ? 64 : 48;
      if (!std::isfinite(text_width) || text_width < 0 ||
          text_width > screen_width - margin) {
        ok = false;
        break;
      }
      width = std::max(width, (u32)std::ceil(text_width) + margin);
    }
    CFRelease(font);
    if (left + width > screen_width) left = screen_width - width;
    std::vector<u8> pixels((size_t)width * height, 255);
    CGContextRef context = ok ? CGBitmapContextCreate(pixels.data(), width, height, 8, width,
                                                      colors, kCGImageAlphaNone) : nullptr;
    CGColorSpaceRelease(colors);
    if (!context) ok = false;
    if (ok) {
      CGContextSetShouldAntialias(context, false);
      for (size_t i = 0; i < items.size(); ++i) {
        const u32 offset = address + items[i];
        const u32 length = memory[offset];
        const bool hierarchical = memory[offset + length + 2] == 0x1b;
        const bool enabled = item_enabled(flags, i) &&
            (!hierarchical || submenus[i].enabled);
        CGContextSetGrayFillColor(context, enabled ? 0 : 0.6, 1);
        if (length == 1 && memory[offset + 1] == '-') {
          CGContextFillRect(context, CGRectMake(4, height - 1 - i * row_height - 9, width - 8, 1));
        } else {
          CGContextSetTextPosition(context, 18, height - 1 - (i + 1) * row_height + 4);
          CTLineDraw(lines[i], context);
          const auto draw_label = [&](CFStringRef label, CGFloat x) {
            CFAttributedStringRef text = label
                ? CFAttributedStringCreate(nullptr, label, attributes) : nullptr;
            CTLineRef line = text ? CTLineCreateWithAttributedString(text) : nullptr;
            if (text) CFRelease(text);
            if (!line) return false;
            CGContextSetTextPosition(context, x, height - 1 - (i + 1) * row_height + 4);
            CTLineDraw(line, context);
            CFRelease(line);
            return true;
          };
          if (memory[offset + length + 2] != 0x1b && memory[offset + length + 3]) {
            const UniChar check = 0x2713;
            CFStringRef mark = CFStringCreateWithCharacters(nullptr, &check, 1);
            const bool drawn = draw_label(mark, 4);
            if (mark) CFRelease(mark);
            if (!drawn) ok = false;
          }
          const u8 command = memory[offset + length + 2];
          if (command && command != 0x1b) {
            const UniChar command_symbol = 0x2318;
            CFMutableStringRef shortcut = CFStringCreateMutable(nullptr, 0);
            CFStringRef letter = CFStringCreateWithBytes(nullptr, &command, 1,
                                                         kCFStringEncodingMacRoman, false);
            if (shortcut && letter) {
              CFStringAppendCharacters(shortcut, &command_symbol, 1);
              CFStringAppend(shortcut, letter);
            }
            const bool drawn = shortcut && letter && draw_label(shortcut, width - 27);
            if (shortcut) CFRelease(shortcut);
            if (letter) CFRelease(letter);
            if (!drawn) ok = false;
          }
          if (submenus[i].handle) {
            const UniChar arrow = 0x25b8;
            CFStringRef glyph = CFStringCreateWithCharacters(nullptr, &arrow, 1);
            const bool drawn = draw_label(glyph, width - 18);
            if (glyph) CFRelease(glyph);
            if (!drawn) ok = false;
          }
        }
      }
    }
    for (auto& submenu : submenus) {
      if (!submenu.handle) continue;
      submenu.height = (u32)submenu.items.size() * row_height + 2;
      submenu.width = 90;
      std::vector<CTLineRef> child_lines;
      for (u32 item : submenu.items) {
        const u32 offset = submenu.address + item;
        CFStringRef title = CFStringCreateWithBytes(nullptr, memory.data() + offset + 1,
            memory[offset], kCFStringEncodingMacRoman, false);
        CFAttributedStringRef text = title && attributes
            ? CFAttributedStringCreate(nullptr, title, attributes) : nullptr;
        CTLineRef line = text ? CTLineCreateWithAttributedString(text) : nullptr;
        if (title) CFRelease(title);
        if (text) CFRelease(text);
        if (!line) { ok = false; break; }
        child_lines.push_back(line);
        const double text_width = CTLineGetTypographicBounds(line, nullptr, nullptr, nullptr);
        if (!std::isfinite(text_width) || text_width < 0 ||
            text_width > screen_width - 48) {
          ok = false;
          break;
        }
        submenu.width = std::max(submenu.width, (u32)std::ceil(text_width) + 48);
      }
      if (!ok) {
        for (CTLineRef line : child_lines) CFRelease(line);
        break;
      }
      submenu.pixels.assign((size_t)submenu.width * submenu.height, 255);
      CGColorSpaceRef child_colors = CGColorSpaceCreateDeviceGray();
      CGContextRef child_context = child_colors
          ? CGBitmapContextCreate(submenu.pixels.data(), submenu.width, submenu.height,
                                  8, submenu.width, child_colors, kCGImageAlphaNone)
          : nullptr;
      if (child_colors) CGColorSpaceRelease(child_colors);
      if (!child_context) ok = false;
      if (ok) {
        CGContextSetShouldAntialias(child_context, false);
        for (size_t i = 0; i < submenu.items.size(); ++i) {
          const u32 offset = submenu.address + submenu.items[i];
          const u32 length = memory[offset];
          const bool enabled = item_enabled(submenu.flags, i);
          CGContextSetGrayFillColor(child_context, enabled ? 0 : 0.6, 1);
          if (length == 1 && memory[offset + 1] == '-') {
            CGContextFillRect(child_context,
                CGRectMake(4, submenu.height - 1 - i * row_height - 9,
                           submenu.width - 8, 1));
            continue;
          }
          CGContextSetTextPosition(child_context, 18,
              submenu.height - 1 - (i + 1) * row_height + 4);
          CTLineDraw(child_lines[i], child_context);
          const auto draw_child_label = [&](CFStringRef label, CGFloat x) {
            CFAttributedStringRef text = label
                ? CFAttributedStringCreate(nullptr, label, attributes) : nullptr;
            CTLineRef line = text ? CTLineCreateWithAttributedString(text) : nullptr;
            if (text) CFRelease(text);
            if (!line) return false;
            CGContextSetTextPosition(child_context, x,
                submenu.height - 1 - (i + 1) * row_height + 4);
            CTLineDraw(line, child_context);
            CFRelease(line);
            return true;
          };
          if (memory[offset + length + 3]) {
            const UniChar check = 0x2713;
            CFStringRef mark = CFStringCreateWithCharacters(nullptr, &check, 1);
            const bool drawn = draw_child_label(mark, 4);
            if (mark) CFRelease(mark);
            if (!drawn) ok = false;
          }
          const u8 command = memory[offset + length + 2];
          if (command) {
            const UniChar command_symbol = 0x2318;
            CFMutableStringRef shortcut = CFStringCreateMutable(nullptr, 0);
            CFStringRef letter = CFStringCreateWithBytes(nullptr, &command, 1,
                                                         kCFStringEncodingMacRoman, false);
            if (shortcut && letter) {
              CFStringAppendCharacters(shortcut, &command_symbol, 1);
              CFStringAppend(shortcut, letter);
            }
            const bool drawn = shortcut && letter &&
                draw_child_label(shortcut, submenu.width - 27);
            if (shortcut) CFRelease(shortcut);
            if (letter) CFRelease(letter);
            if (!drawn) ok = false;
          }
        }
      }
      if (child_context) CGContextRelease(child_context);
      for (CTLineRef line : child_lines) CFRelease(line);
      if (!ok) break;
      for (u32 x = 0; x < submenu.width; ++x)
        submenu.pixels[x] = submenu.pixels[(submenu.height - 1) * submenu.width + x] = 0;
      for (u32 y = 0; y < submenu.height; ++y)
        submenu.pixels[y * submenu.width] =
            submenu.pixels[y * submenu.width + submenu.width - 1] = 0;
    }
    if (context) CGContextRelease(context);
    if (attributes) CFRelease(attributes);
    for (CTLineRef line : lines) CFRelease(line);
    if (!ok) {
      std::fprintf(stderr, "cocaine: cannot draw 68k menu items\n");
      return false;
    }
    for (u32 x = 0; x < width; ++x) pixels[x] = pixels[(height - 1) * width + x] = 0;
    for (u32 y = 0; y < height; ++y) pixels[y * width] = pixels[y * width + width - 1] = 0;
    u32 white, black;
    if (!menu_colors(white, black)) {
      std::fprintf(stderr, "cocaine: cannot determine 68k menu colors\n");
      return false;
    }
    w16(0xa26, r16(address));
    if (!draw_menu_bar(sp)) return false;
    std::vector<u8> saved(memory.begin() + color_pixels,
                          memory.begin() + color_pixels + screen_width * screen_height);
    int highlighted_root = -2, highlighted_child = -2, shown_child = -1;
    int last_highlighted_root = -3, last_highlighted_child = -3, last_shown_child = -2;
    bool released = false;
    while (!released) {
      ClassicInputEvent input;
      bool found = false;
      if (!quickdraw->input_event(1u << 2, true, input, found) || !input.available) {
        std::copy(saved.begin(), saved.end(), memory.begin() + color_pixels);
        std::fprintf(stderr, "cocaine: 68k MenuSelect requires mouse input\n");
        return false;
      }
      const int x = input.h, y = input.v;
      if (!found && y >= 0 && y < 20 && x >= 0 && x < screen_width) {
        for (u32 i = 0; i < r16(list); i += 6) {
          const u32 start = r16(list + 10 + i);
          const u32 end = i + 6 < r16(list) ? r16(list + 16 + i) : r16(list + 2);
          const u32 candidate = r32(list + 6 + i);
          if ((u32)x >= start && (u32)x < end && candidate != selected_handle) {
            u32 candidate_address;
            std::vector<u32> candidate_items;
            if (!menu_items(candidate, candidate_address, candidate_items)) {
              std::copy(saved.begin(), saved.end(), memory.begin() + color_pixels);
              return false;
            }
            if ((r32(candidate_address + 10) & 1) && !candidate_items.empty()) {
              h = input.h;
              v = input.v;
              switched = true;
            }
            break;
          }
        }
        if (switched) break;
      }
      const auto child_bounds = [&](int parent, int& child_left, int& child_top) {
        const auto& child = submenus[parent];
        child_left = left + width + child.width <= screen_width
            ? (int)left + (int)width - 1
            : std::max(0, (int)left - (int)child.width + 1);
        const int maximum_top = std::max<int>((int)top,
                                              (int)screen_height - (int)child.height);
        child_top = std::clamp<int>((int)top + 1 + parent * row_height,
                                    (int)top, maximum_top);
      };
      int root_selection = -1, child_selection = -1;
      const bool pointer_in_root =
          x > (int)left && x < (int)(left + width - 1) &&
          y > (int)top && y < (int)(top + height - 1);
      bool pointer_in_child = false;
      if (shown_child >= 0 && submenus[shown_child].handle) {
        int child_left, child_top;
        child_bounds(shown_child, child_left, child_top);
        const auto& child = submenus[shown_child];
        pointer_in_child = x > child_left && x < child_left + (int)child.width - 1 &&
            y > child_top && y < child_top + (int)child.height - 1;
        if (pointer_in_child) {
          const int index = (y - child_top - 1) / (int)row_height;
          if (index >= 0 && (size_t)index < child.items.size()) {
            const u32 item = child.address + child.items[index];
            const u32 length = memory[item];
            if (item_enabled(child.flags, index) &&
                !(length == 1 && memory[item + 1] == '-')) child_selection = index;
          }
        }
      }
      if (!pointer_in_child && pointer_in_root) {
        const int index = (y - (int)top - 1) / (int)row_height;
        if (index >= 0 && (size_t)index < items.size()) {
          const u32 item = address + items[index];
          const u32 length = memory[item];
          if (item_enabled(flags, index) && !(length == 1 && memory[item + 1] == '-')) {
            if (submenus[index].handle) {
              if (submenus[index].enabled) shown_child = index;
              else shown_child = -1;
            } else {
              shown_child = -1;
              if (memory[item + length + 2] != 0x1b) root_selection = index;
            }
          } else {
            shown_child = -1;
          }
        } else {
          shown_child = -1;
        }
      } else if (!pointer_in_child && !pointer_in_root) {
        shown_child = -1;
      }
      if (pointer_in_child) {
        highlighted_root = shown_child;
        highlighted_child = child_selection;
      } else {
        highlighted_child = -1;
        highlighted_root = root_selection >= 0 ? root_selection
            : (pointer_in_root && shown_child >= 0 ? shown_child : -1);
      }
      const bool repaint = highlighted_root != last_highlighted_root ||
                           highlighted_child != last_highlighted_child ||
                           shown_child != last_shown_child;
      if (repaint) {
        std::copy(saved.begin(), saved.end(), memory.begin() + color_pixels);
        const auto paint_popup = [&](const std::vector<u8>& image, u32 image_width,
                                     u32 image_height, int px, int py, int highlighted) {
          for (u32 y0 = 0; y0 < image_height; ++y0) {
            if (py + (int)y0 < 0 || py + (int)y0 >= screen_height) continue;
            for (u32 x0 = 0; x0 < image_width; ++x0) {
              if (px + (int)x0 < 0 || px + (int)x0 >= screen_width) continue;
              const u8 shade = image[y0 * image_width + x0];
              bool dark = shade < 128 || (shade < 220 && ((x0 + y0) & 1) == 0);
              if (highlighted >= 0 && y0 > 0 &&
                  (y0 - 1) / row_height == (u32)highlighted &&
                  x0 > 0 && x0 + 1 < image_width) dark = !dark;
              memory[color_pixels + (py + (int)y0) * screen_width + px + x0] =
                  (u8)(dark ? black : white);
            }
          }
        };
        paint_popup(pixels, width, height, left, top, highlighted_root);
        if (shown_child >= 0 && submenus[shown_child].handle) {
          int child_left, child_top;
          child_bounds(shown_child, child_left, child_top);
          const auto& child = submenus[shown_child];
          paint_popup(child.pixels, child.width, child.height,
                      child_left, child_top, highlighted_child);
        }
        if (!quickdraw->present(
                std::span<const u8>(memory.data() + color_pixels, screen_width * screen_height),
                color_table_snapshot, true)) {
          std::copy(saved.begin(), saved.end(), memory.begin() + color_pixels);
          return false;
        }
      }
      released = found && input.what == 2;
      if (released && child_selection >= 0 && shown_child >= 0)
        result = (u32)r16(submenus[shown_child].address) << 16 |
                 (u32)(child_selection + 1);
      else if (released && root_selection >= 0)
        result = (u32)r16(address) << 16 | (u32)(root_selection + 1);
      last_highlighted_root = highlighted_root;
      last_highlighted_child = highlighted_child;
      last_shown_child = shown_child;
      if (!released) usleep(10000);
    }
    std::copy(saved.begin(), saved.end(), memory.begin() + color_pixels);
    if (!result && !switched) {
      w16(0xa26, 0);
      if (!draw_menu_bar(sp)) return false;
    }
    return quickdraw->present(
        std::span<const u8>(memory.data() + color_pixels, screen_width * screen_height),
        color_table_snapshot, true);
  }

  bool menu_select(u32 sp, int16_t h, int16_t v, u32& result) {
    if (integrated) {
      bool found = false;
      if (!integrated->take_menu_selection(result, found)) return false;
      if (!found) result = 0;
      w16(0xa26, found ? (u16)(result >> 16) : 0);
      return true;
    }
    bool switched;
    do {
      if (!track_menu(sp, h, v, result, switched)) return false;
    } while (switched);
    return true;
  }

  bool set_menu_bar(u32 sp, u32 handle) {
    u32 address, size, old_address, old_size;
    if (!menu_handle || !menu_list_contents(handle, address, size) ||
        !menu_list_contents(menu_handle, old_address, old_size)) {
      std::fprintf(stderr, "cocaine: invalid 68k SetMenuBar menu list\n");
      return false;
    }
    u32 new_handle;
    if (!new_menu_list(sp, size, new_handle)) return false;
    const u32 new_address = r32(new_handle);
    std::memcpy(memory.data() + new_address, memory.data() + address, size);
    const auto old = std::find_if(menu_lists.begin(), menu_lists.end(),
        [this](const MenuList& list) { return list.handle == menu_handle; });
    free_block(free_resources, {old->address, (old->size + 3) & ~3u});
    forget_handle(menu_handle);
    menu_lists.erase(old);
    menu_handle = new_handle;
    menu_address = new_address;
    w32(0xa1c, new_handle);
    return true;
  }

  bool release_resource(u32 handle) {
    for (size_t i = 0; i < resource_handles.size(); ++i) {
      const auto entry = resource_handles[i];
      if (entry.handle != handle) continue;
      if (entry.resource->attributes & 2) {
        std::fprintf(stderr, "cocaine: releasing a changed 68k resource is not supported\n");
        return false;
      }
      if (r32(handle) != entry.address) {
        std::fprintf(stderr, "cocaine: releasing a relocated 68k resource is not supported\n");
        return false;
      }
      if (entry.resource->type == kCodeType) {
        for (const auto& segment : loaded) {
          if (segment.first == entry.resource->id) {
            std::fprintf(stderr, "cocaine: releasing a loaded 68k CODE segment is not supported\n");
            return false;
          }
        }
      }
      auto& blocks = entry.resource->type == kCodeType ? free_code : free_resources;
      free_block(blocks, {entry.address, entry.size});
      menu_records.erase(handle);
      forget_handle(handle);
      resource_handles.erase(resource_handles.begin() + i);
      w16(0xa60, 0);
      return true;
    }
    w16(0xa60, (u16)-192);
    return true;
  }

  bool detach_resource(u32 handle) {
    const auto entry = std::find_if(resource_handles.begin(), resource_handles.end(),
                                    [handle](const LoadedResource& item) { return item.handle == handle; });
    if (entry == resource_handles.end()) {
      w16(0xa60, (u16)-192);
      return true;
    }
    if (r32(handle) != entry->address) {
      std::fprintf(stderr, "cocaine: detaching a relocated 68k resource is not supported\n");
      return false;
    }
    if (entry->resource->type == kCodeType &&
        std::any_of(loaded.begin(), loaded.end(),
                    [entry](const auto& segment) { return segment.first == entry->resource->id; })) {
      std::fprintf(stderr, "cocaine: detaching a loaded 68k CODE segment is not supported\n");
      return false;
    }
    managed_handles.push_back({handle, entry->address, entry->size,
                               entry->resource->type == kCodeType});
    handle_states[(handle - kHandleStart) / 4].flags &= ~0x20;
    resource_handles.erase(entry);
    w16(0xa60, 0);
    return true;
  }

  int dispose_managed_handle(u32 handle) {
    if (handle && handle == grow_zone_protected_handle) return -112;
    if (pixel_pattern_part(handle)) return -112;
    if (std::any_of(standalone_controls.begin(), standalone_controls.end(),
                    [handle](const StandaloneControl& item) { return item.handle == handle; }))
      return -112;
    const auto entry = std::find_if(managed_handles.begin(), managed_handles.end(),
                                    [handle](const ManagedHandle& item) { return item.handle == handle; });
    if (entry == managed_handles.end() || r32(handle) != entry->address) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k DisposeHandle 0x%08x\n", handle);
      return handle ? -111 : -109;
    }
    if (active_palette == handle) {
      std::vector<u8> desired = color_table_snapshot;
      for (u32 index = 0; index < 256; ++index)
        if (palette_reserved[index])
          std::copy(palette_saved_colors[index].begin(), palette_saved_colors[index].end(),
                    desired.begin() + 10 + index * 8);
      if (!install_palette_table(desired)) return -108;
      palette_reserved.fill(false);
    }
    free_block(entry->code ? free_code : entry->system ? free_system : free_resources,
               {entry->address, entry->size});
    menu_records.erase(handle);
    text_edits.erase(handle);
    text_edit_styles.erase(handle);
    palettes.erase(std::remove_if(palettes.begin(), palettes.end(),
                                  [handle](const PaletteState& item) { return item.handle == handle; }),
                   palettes.end());
    if (window_palette == handle) window_palette = 0;
    if (default_palette == handle) default_palette = 0;
    if (nil_window_palette == handle) nil_window_palette = 0;
    if (active_palette == handle) active_palette = 0;
    if (window_automatic_palette == handle) window_automatic_palette = 0;
    for (auto& window : retained_windows) {
      if (window.palette == handle) window.palette = 0;
      if (window.automatic_palette == handle) window.automatic_palette = 0;
    }
    for (ColorPort& port : color_ports)
      if (port.palette == handle) port.palette = 0;
    forget_handle(handle);
    managed_handles.erase(entry);
    return 0;
  }

  int empty_handle(u32 handle) {
    if (handle && handle == grow_zone_protected_handle) return -112;
    if (pixel_pattern_part(handle)) return -112;
    if (std::any_of(standalone_controls.begin(), standalone_controls.end(),
                    [handle](const StandaloneControl& item) { return item.handle == handle; }))
      return -112;
    if (handle < kHandleStart || handle >= kHandleLimit || (handle & 3)) {
      std::fprintf(stderr, "cocaine: invalid 68k EmptyHandle 0x%08x\n", handle);
      return -111;
    }
    auto& state = handle_states[(handle - kHandleStart) / 4];
    if (state.flags & 0x80) return -112;
    for (bool system : {false, true}) {
      std::vector<HeapBlock> blocks;
      if (!heap_blocks(system, 0, blocks)) return -111;
      for (const auto& block : blocks)
        if (block.handle == handle) {
          if (!block.movable) {
            std::fprintf(stderr, "cocaine: cannot empty a manager-owned 68k handle\n");
            return -111;
          }
          free_block(system ? free_system : free_resources, {block.address, block.size});
          relocate_heap_handle(handle, 0, true);
          menu_records.erase(handle);
          return 0;
        }
    }
    const bool live = std::any_of(managed_handles.begin(), managed_handles.end(),
                                 [handle](const ManagedHandle& item) { return item.handle == handle; }) ||
                      std::any_of(resource_handles.begin(), resource_handles.end(),
                                 [handle](const LoadedResource& item) { return item.handle == handle; }) ||
                      std::any_of(regions.begin(), regions.end(),
                                 [handle](const OwnedRegion& item) { return item.handle == handle; });
    if (live && !state.address && !r32(handle)) return 0;
    std::fprintf(stderr, "cocaine: invalid or unsupported 68k EmptyHandle 0x%08x\n", handle);
    return -111;
  }

  int reallocate_handle(u32 handle, u32 requested, u32 sp) {
    if (handle < kHandleStart || handle >= kHandleLimit || (handle & 3)) {
      std::fprintf(stderr, "cocaine: invalid 68k ReallocateHandle 0x%08x\n", handle);
      return -111;
    }
    const auto entry = std::find_if(managed_handles.begin(), managed_handles.end(),
                                    [handle](const ManagedHandle& item) { return item.handle == handle; });
    const auto region = std::find_if(regions.begin(), regions.end(),
                                    [handle](const OwnedRegion& item) {
                                      return item.handle == handle && item.disposable;
                                    });
    if ((entry == managed_handles.end() && region == regions.end()) ||
        (entry != managed_handles.end() && entry->code) ||
        handle_states[(handle - kHandleStart) / 4].address != r32(handle)) {
      std::fprintf(stderr, "cocaine: invalid or unsupported 68k ReallocateHandle 0x%08x\n", handle);
      return -111;
    }
    auto& state = handle_states[(handle - kHandleStart) / 4];
    if (state.flags & 0x80) return -112;
    if (state.address) {
      const int error = set_handle_size(handle, requested, sp);
      if (error) return error;
    } else {
      u32 address;
      const bool system = entry != managed_handles.end() && entry->system;
      const int error = new_pointer(requested, sp, false, system, address, handle);
      if (error) return error;
      if (entry != managed_handles.end()) {
        entry->address = address;
        entry->size = pointers.back().allocated_size;
      } else {
        region->address = address;
        region->allocation = pointers.back().allocated_size;
      }
      pointers.pop_back();
      state.address = address;
      state.logical_size = requested;
      w32(handle, address);
    }
    state.flags = 0;
    return 0;
  }

  u32 recover_handle(u32 address) {
    for (size_t index = 0; address && index < handle_states.size(); ++index) {
      const u32 handle = kHandleStart + (u32)index * 4;
      if (handle_states[index].address == address && r32(handle) == address)
        return handle;
    }
    std::fprintf(stderr, "cocaine: invalid 68k RecoverHandle pointer 0x%08x\n", address);
    return 0;
  }

  int handle_size(u32 handle) {
    if (handle >= kHandleStart && handle < kHandleLimit && !(handle & 3)) {
      const HandleState& state = handle_states[(handle - kHandleStart) / 4];
      if (state.address && r32(handle) == state.address) return (int)state.logical_size;
    }
    std::fprintf(stderr, "cocaine: invalid or unsupported 68k GetHandleSize 0x%08x\n", handle);
    return handle ? -111 : -109;
  }

  int set_handle_size(u32 handle, u32 requested, u32 sp) {
    if (handle && handle == grow_zone_protected_handle) return -112;
    if (pixel_pattern_part(handle)) return -112;
    if (std::any_of(standalone_controls.begin(), standalone_controls.end(),
                    [handle](const StandaloneControl& item) { return item.handle == handle; }))
      return -112;
    if (handle < kHandleStart || handle >= kHandleLimit || (handle & 3)) {
      std::fprintf(stderr, "cocaine: invalid 68k SetHandleSize handle 0x%08x\n", handle);
      return handle ? -111 : -109;
    }
    HandleState& state = handle_states[(handle - kHandleStart) / 4];
    if (!r32(handle)) return -109;
    if (!state.address || r32(handle) != state.address) {
      std::fprintf(stderr, "cocaine: invalid or relocated 68k SetHandleSize handle 0x%08x\n", handle);
      return -111;
    }
    auto managed = std::find_if(managed_handles.begin(), managed_handles.end(),
                                [handle](const ManagedHandle& item) { return item.handle == handle; });
    auto resource = std::find_if(resource_handles.begin(), resource_handles.end(),
                                 [handle](const LoadedResource& item) { return item.handle == handle; });
    auto region = std::find_if(regions.begin(), regions.end(),
                                [handle](const OwnedRegion& item) { return item.handle == handle; });
    if (resource != resource_handles.end() && resource->resource->type == kCodeType) {
      std::fprintf(stderr, "cocaine: resizing a 68k CODE resource is not supported\n");
      return -111;
    }
    if (managed == managed_handles.end() && resource == resource_handles.end() && region == regions.end()) {
      std::fprintf(stderr, "cocaine: resizing this 68k manager-owned handle is not supported\n");
      return -111;
    }
    const u64 allocation64 = std::max<u64>(4, ((u64)requested + 3) & ~3ull);
    if ((int32_t)requested < 0 || allocation64 > kResourceLimit - kCodeLimit) {
      std::fprintf(stderr, "cocaine: invalid or oversized 68k SetHandleSize request\n");
      return -108;
    }
    const u32 allocation = (u32)allocation64;
    const u32 old_address = state.address;
    const u32 old_size = managed != managed_handles.end() ? managed->size
                       : resource != resource_handles.end() ? resource->size : region->allocation;
    const bool code = managed != managed_handles.end() && managed->code;
    const bool system = managed != managed_handles.end() && managed->system;
    auto& blocks = code ? free_code : system ? free_system : free_resources;
    u32& next = code ? next_code : system ? next_system : next_resource;
    const u32 limit = code ? kCodeLimit : system ? kSystemHeapLimit : kResourceLimit;
    u32 address = old_address;
    bool moved = false;
    if (allocation > old_size) {
      const u32 extra = allocation - old_size;
      const u32 end = old_address + old_size;
      const bool stack_overlap = (u64)end < (u64)sp + 4 &&
                                 (u64)end + extra + 4 > sp;
      const bool graf_overlap = graf_initialized && end < graf_global + 4 &&
                                (u64)end + extra > graf_global - 202;
      auto adjacent = std::find_if(blocks.begin(), blocks.end(), [end, extra](const FreeBlock& block) {
        return block.address == end && block.size >= extra;
      });
      if (!stack_overlap && !graf_overlap && adjacent != blocks.end()) {
        adjacent->address += extra;
        adjacent->size -= extra;
        if (!adjacent->size) blocks.erase(adjacent);
      } else if (!stack_overlap && !graf_overlap && end == next && extra <= limit - next) {
        next += extra;
      } else {
        if (state.flags & 0x80) return -108;
        u32 replacement;
        const int error = new_pointer(requested, sp, false, system, replacement, handle);
        if (error) return error;
        // A grow-zone callback may have disposed other entries in these vectors.
        managed = std::find_if(managed_handles.begin(), managed_handles.end(),
            [handle](const ManagedHandle& item) { return item.handle == handle; });
        resource = std::find_if(resource_handles.begin(), resource_handles.end(),
            [handle](const LoadedResource& item) { return item.handle == handle; });
        region = std::find_if(regions.begin(), regions.end(),
            [handle](const OwnedRegion& item) { return item.handle == handle; });
        pointers.pop_back();
        std::memcpy(memory.data() + replacement, memory.data() + old_address, state.logical_size);
        free_block(blocks, {old_address, old_size});
        address = replacement;
        moved = true;
      }
    } else if (allocation < old_size) {
      free_block(blocks, {old_address + allocation, old_size - allocation});
    }
    if (managed != managed_handles.end()) {
      managed->address = address;
      managed->size = allocation;
      if (moved) managed->code = false;
    } else if (resource != resource_handles.end()) {
      resource->address = address;
      resource->size = allocation;
    } else {
      region->address = address;
      region->allocation = allocation;
      for (ColorPort& port : color_ports)
        for (size_t i : {2u, 3u})
          if (port.handles[i] == handle) port.addresses[i] = address;
    }
    state.address = address;
    state.logical_size = requested;
    w32(handle, address);
    return 0;
  }

  bool load_segment(u16 id, u32 pc) {
    if (pc < jump_start + 6 || pc >= jump_start + jump_size ||
        (pc - jump_start - 6) % 8 != 0) {
      std::fprintf(stderr, "cocaine: 68k LoadSeg outside a jump-table entry at 0x%08x\n", pc);
      return false;
    }
    const u32 slot = pc - 6;
    if (r16(slot + 2) != 0x3f3c || r16(slot + 4) != id) {
      std::fprintf(stderr, "cocaine: 68k LoadSeg has an invalid jump-table entry\n");
      return false;
    }
    const ClassicResource* resource = find(kCodeType, id);
    if (!resource || resource->size < 4) {
      std::fprintf(stderr, "cocaine: missing or oversized 68k CODE %u\n", id);
      return false;
    }
    u32 handle;
    if (!get_resource(*resource, handle)) return false;
    u32 address = 0;
    for (const auto& entry : resource_handles)
      if (entry.handle == handle) address = entry.address;
    if (r32(handle) != address) {
      std::fprintf(stderr, "cocaine: relocated 68k CODE %u handle is not supported\n", id);
      return false;
    }
    bool already_loaded = false;
    for (const auto& entry : loaded) if (entry.first == id) already_loaded = true;
    const u32 first = r16(address), count = r16(address + 2);
    if (first % 8 || first > jump_size || (u64)count * 8 > jump_size - first ||
        slot < jump_start + first || slot >= jump_start + first + count * 8) {
      std::fprintf(stderr, "cocaine: invalid 68k CODE %u jump-table range\n", id);
      return false;
    }
    for (u32 i = 0; i < count; ++i) {
      const u32 at = jump_start + first + 8 * i;
      if (r16(at + 2) == 0x4ef9) {
        const u32 target = r32(at + 4);
        if (already_loaded && r16(at) == id && target >= address + 4 &&
            target < address + resource->size) continue;
        std::fprintf(stderr, "cocaine: invalid patched 68k CODE %u jump-table target\n", id);
        return false;
      }
      if (r16(at + 2) != 0x3f3c || r16(at + 4) != id || r16(at + 6) != 0xa9f0 ||
          r16(at) >= resource->size - 4) {
        std::fprintf(stderr, "cocaine: invalid 68k CODE %u jump-table target\n", id);
        return false;
      }
    }
    for (u32 i = 0; i < count; ++i) {
      const u32 at = jump_start + first + 8 * i;
      if (r16(at + 2) == 0x4ef9) continue;
      const u32 target = address + 4 + r16(at);
      w16(at, id);
      w16(at + 2, 0x4ef9);
      w32(at + 4, target);
    }
    if (!already_loaded) {
      loaded.emplace_back(id, address);
    }
    m68k_set_reg(M68K_REG_PC, slot + 2);
    return true;
  }
};

Runtime* active = nullptr;

// Musashi reads and writes through these for every access, instruction
// fetches included. The runtime's own memory, when nothing reads or writes it
// on the runtime's behalf and nothing watches writes, is loaded and stored
// whole; the byte-by-byte paths below keep every other case.
inline u32 load_be(const u8* p, u32 size) {
  return size == 1 ? p[0] : size == 2 ? (u32)p[0] << 8 | p[1]
                                      : (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}
inline void store_be(u8* p, u32 value, u32 size) {
  if (size == 4) {
    p[0] = (u8)(value >> 24);
    p[1] = (u8)(value >> 16);
    p[2] = (u8)(value >> 8);
    p[3] = (u8)value;
  } else if (size == 2) {
    p[0] = (u8)(value >> 8);
    p[1] = (u8)value;
  } else {
    p[0] = (u8)value;
  }
}
// The address as the runtime's own memory sees it, or UINT32_MAX when the
// quick path does not apply.
inline u32 own_address(const Runtime& r, u32 address, u32 size) {
  if (r.external_valid || r.external_read) return UINT32_MAX;
  const u8* m = r.memory.data();
  if (!m[0xcb2]) address &= 0x00ffffff;  // 24-bit addressing (MMU32Bit clear)
  return (u64)address + size <= r.memory.size() ? address : UINT32_MAX;
}

}  // namespace

// During a batch (see the run loop), whether the quick paths apply is
// decided once: only traps change it, and a trap ends a batch. Musashi's
// patched loop and access functions (cmake/ClassixPPCMath.cmake) read these
// too, and make the same tests as batch_stop, read_memory and write_memory.
extern "C" {
struct cocaine_m68k_quick {
  u8* memory;  // null: no batch, or the quick paths do not apply
  unsigned int size;
  int write;
};
extern struct cocaine_m68k_quick cocaine_m68k_quick;
struct cocaine_m68k_batch {
  const unsigned char* fault;
  unsigned long long left, ran;  // left is 0 outside a batch
  unsigned int lowest;
};
extern struct cocaine_m68k_batch cocaine_m68k_batch;
extern int (*cocaine_m68k_before)(unsigned int pc);
}

namespace {
auto& g_quick = cocaine_m68k_quick;
inline u32 quick_address(u32 address, u32 size) {
  if (!g_quick.memory[0xcb2]) address &= 0x00ffffff;
  return (u64)address + size <= g_quick.size ? address : UINT32_MAX;
}

u32 read_memory(u32 address, u32 size) {
  if (g_quick.memory) {
    if (const u32 at = quick_address(address, size); at != UINT32_MAX) return load_be(g_quick.memory + at, size);
  } else if (const u32 at = own_address(*active, address, size); at != UINT32_MAX) {
    return load_be(active->memory.data() + at, size);
  }
  if (!active->external_valid && !active->r8(0xcb2)) {
    u32 value = 0;
    for (u32 i = 0; i < size; ++i)
      value = value << 8 | active->r8((address + i) & 0x00ffffff);
    return value;
  }
  if (!active->valid(address, size)) {
    active->fault = true;
    active->fault_address = address;
    m68k_end_timeslice();
    return 0;
  }
  u32 value = 0;
  for (u32 i = 0; i < size; ++i) value = value << 8 | active->r8(address + i);
  return value;
}

void write_memory(u32 address, u32 value, u32 size) {
  if (g_quick.write) {
    if (const u32 at = quick_address(address, size); at != UINT32_MAX) {
      store_be(g_quick.memory + at, value, size);
      return;
    }
  } else if (!active->external_write && !active->external_write_observer && !active->soundbase_capturing) {
    if (const u32 at = own_address(*active, address, size); at != UINT32_MAX) {
      store_be(active->memory.data() + at, value, size);
      return;
    }
  }
  if (!active->external_valid && !active->r8(0xcb2)) {
    for (u32 i = 0; i < size; ++i) {
      const u32 target = (address + i) & 0x00ffffff;
      if (active->soundbase_capturing && !active->soundbase_first_write &&
          target >= active->soundbase_capture_base) {
        const u32 offset = target - active->soundbase_capture_base;
        if (offset < kSoundBufferAllocationSize && !(offset & 1))
          active->soundbase_first_write = offset;
      }
      active->w8(target, (u8)(value >> (8 * (size - i - 1))));
    }
    return;
  }
  if (!active->valid(address, size)) {
    active->fault = true;
    active->fault_address = address;
    m68k_end_timeslice();
    return;
  }
  if (active->external_write_observer)
    active->external_write_observer(address, size);
  for (u32 i = 0; i < size; ++i) {
    if (active->soundbase_capturing && !active->soundbase_first_write &&
        address + i >= active->soundbase_capture_base) {
      const u32 offset = address + i - active->soundbase_capture_base;
      if (offset < kSoundBufferAllocationSize && !(offset & 1))
        active->soundbase_first_write = offset;
    }
    active->w8(address + i, (u8)(value >> (8 * (size - i - 1))));
  }
}

// A batch of instructions for one m68k_execute call (see the run loop).
// Before each instruction after the first, Musashi's loop stops the batch
// if the runtime faulted, the batch is done, or the PC is odd or below the
// handles; then if it is not in the runtime's memory or is an A-line trap
// (asking batch_stop when the quick paths do not apply).
Runtime* g_batch_runtime = nullptr;
int batch_stop(unsigned int pc) {
  const Runtime& r = *g_batch_runtime;
  return !r.valid(pc, 2) || (r.r16(pc) & 0xf000) == 0xa000;
}
}

extern "C" unsigned int m68k_read_memory_8(unsigned int address) { return read_memory(address, 1); }
extern "C" unsigned int m68k_read_memory_16(unsigned int address) { return read_memory(address, 2); }
extern "C" unsigned int m68k_read_memory_32(unsigned int address) { return read_memory(address, 4); }
extern "C" void m68k_write_memory_8(unsigned int address, unsigned int value) { write_memory(address, value, 1); }
extern "C" void m68k_write_memory_16(unsigned int address, unsigned int value) { write_memory(address, value, 2); }
extern "C" void m68k_write_memory_32(unsigned int address, unsigned int value) { write_memory(address, value, 4); }

uint16_t classic68k_toolbox_trap_opcode(uint32_t number) {
  const u32 address = trap_address(number, true);
  return kTrapEntries[(address - kTrapStubs) / 4].opcode;
}

bool classic68k_execution_active() {
  return active != nullptr;
}

namespace {
struct WDefCall {
  u32 window, point;
  u16 variant, message;
  int16_t origin_h, origin_v;
  std::span<const Classic68kWDefRegion> regions;
  const Classic68kWDefCanvas* canvas = nullptr;
};

struct WDefPen {
  int16_t h = 0, v = 0, width = 1, height = 1;
  uint16_t mode = 8;
  std::array<u8, 8> pattern = {255,255,255,255,255,255,255,255};
  std::array<u8, 8> background_pattern{};
  bool background_loaded = false;
  std::array<u16, 3> fore = {0,0,0}, back = {65535,65535,65535};
  bool fore_loaded = false, back_loaded = false;
};

void wdef_paint(const Classic68kWDefCanvas& canvas, const WDefPen& pen,
                int left, int top, int right, int bottom, u16 mode,
                const std::array<u8, 8>& pattern) {
  const auto rgb = [](const std::array<u16, 3>& color) {
    return 0xff000000u | (u32(color[0] >> 8) << 16) |
           (u32(color[1] >> 8) << 8) | (color[2] >> 8);
  };
  const auto fore = rgb(pen.fore), back = rgb(pen.back);
  for (int v = std::max<int>(top, canvas.top); v < std::min<int>(bottom, canvas.bottom); ++v) {
    for (int h = std::max<int>(left, canvas.left); h < std::min<int>(right, canvas.right); ++h) {
      auto& dst = canvas.pixels[
          size_t(v - canvas.top) * canvas.stride + (h - canvas.left)];
      const bool ink = pattern[v & 7] & (0x80 >> (h & 7));
      if (mode == 8) dst = ink ? fore : back;
      if (mode == 10 && ink) dst = (dst ? dst : back) ^ 0x00ffffffu;
    }
  }
}

bool wdef_draw_trap(Runtime& vm, const Classic68kWDefCanvas& canvas,
                    WDefPen& pen, u32 current_port, u32 color_manager_port, u16 op, u32 sp,
                    std::string& error) {
  const bool frame_port = current_port == canvas.manager_port ||
      (color_manager_port && current_port == color_manager_port);
  const u32 size = op == 0xa89e ? 0 : op == 0xa8a5 ? 8 : 4;
  const auto fail = [&](const char* reason) {
    char message[128];
    std::snprintf(message, sizeof(message), "68k WDEF drawing trap 0x%04x: %s", op, reason);
    error = message;
    return false;
  };
  if ((sp & 1) || !vm.valid(sp, size))
    return fail("invalid stack");
  if (op == 0xa893 || op == 0xa891) {
    const int16_t h = vm.r16(sp + 2), v = vm.r16(sp);
    if (op == 0xa891) {
      if (!frame_port) return fail("drawing outside the frame port");
      if (pen.mode != 8 && pen.mode != 10) return fail("unsupported pen mode");
      int x = pen.h, y = pen.v;
      const int dx = std::abs(h - x), dy = -std::abs(v - y);
      const int sx = x < h ? 1 : -1, sy = y < v ? 1 : -1;
      int err = dx + dy;
      for (;;) {
        wdef_paint(canvas, pen, x, y, x + pen.width, y + pen.height, pen.mode, pen.pattern);
        if (x == h && y == v) break;
        const int e = 2 * err;
        if (e >= dy) { err += dy; x += sx; }
        if (e <= dx) { err += dx; y += sy; }
      }
    }
    pen.h = h;
    pen.v = v;
  } else if (op == 0xa89e) {
    pen.width = pen.height = 1;
    pen.mode = 8;
    pen.pattern.fill(255);
  } else {
    const u32 ptr = vm.r32(sp + (op == 0xa8a5 ? 4 : 0));
    const u32 bytes = op == 0xa898 || op == 0xa899 ? 18 : 8;
    if (!ptr || (ptr & 1) || !vm.valid(ptr, bytes)) return fail("invalid QuickDraw pointer");
    if (op == 0xa898 || op == 0xa899) {
      if (op == 0xa898) {
        vm.w16(ptr, pen.v); vm.w16(ptr + 2, pen.h);
        vm.w16(ptr + 4, pen.height); vm.w16(ptr + 6, pen.width);
        vm.w16(ptr + 8, pen.mode);
        for (u32 i = 0; i < 8; ++i) vm.w8(ptr + 10 + i, pen.pattern[i]);
      } else {
        pen.v = vm.r16(ptr); pen.h = vm.r16(ptr + 2);
        pen.height = vm.r16(ptr + 4); pen.width = vm.r16(ptr + 6);
        if (pen.width < 0 || pen.height < 0 || pen.width > 64 || pen.height > 64)
          return fail("unsupported pen size");
        pen.mode = vm.r16(ptr + 8);
        for (u32 i = 0; i < 8; ++i) pen.pattern[i] = vm.r8(ptr + 10 + i);
      }
    } else {
      if (!frame_port) return fail("drawing outside the frame port");
      const int top = (int16_t)vm.r16(ptr), left = (int16_t)vm.r16(ptr + 2);
      const int bottom = (int16_t)vm.r16(ptr + 4), right = (int16_t)vm.r16(ptr + 6);
      auto pattern = pen.pattern;
      u16 mode = pen.mode;
      if (op == 0xa8a5) {
        const u32 source = vm.r32(sp);
        if (!source || !vm.valid(source, 8)) return fail("invalid fill pattern");
        for (u32 i = 0; i < 8; ++i) pattern[i] = vm.r8(source + i);
        mode = 8;
      } else if (op == 0xa8a3) {
        pattern = pen.background_pattern;
        mode = 8;
      } else if (op == 0xa8a4) {
        pattern.fill(255);
        mode = 10;
      }
      if (mode != 8 && mode != 10) return fail("unsupported rectangle pen mode");
      if (op == 0xa8a1 && right > left && bottom > top) {
        const int t = std::min(top + pen.height, bottom);
        const int b = std::max(bottom - pen.height, t);
        const int l = std::min(left + pen.width, right);
        const int r = std::max(right - pen.width, l);
        wdef_paint(canvas, pen, left, top, right, t, mode, pattern);
        wdef_paint(canvas, pen, left, b, right, bottom, mode, pattern);
        wdef_paint(canvas, pen, left, t, l, b, mode, pattern);
        wdef_paint(canvas, pen, r, t, right, b, mode, pattern);
      } else {
        wdef_paint(canvas, pen, left, top, right, bottom, mode, pattern);
      }
    }
  }
  m68k_set_reg(M68K_REG_SP, sp + size);
  return true;
}

bool wdef_region_trap(Runtime& runtime, u16 opcode, u32 sp,
                      std::span<const Classic68kWDefRegion> regions, bool& has_scratch,
                      std::string& error) {
  const u32 size = opcode == 0xa8d8 ? 2 : opcode == 0xa8d9 ? 4 :
                   opcode == 0xa8df ? 8 : 12;
  if ((sp & 1) || !runtime.valid(sp, opcode == 0xa8d8 ? 4 : size)) {
    error = "68k WDEF region trap has an invalid stack";
    return false;
  }
  if (opcode == 0xa8d8 || opcode == 0xa8d9) {
    const auto& scratch = regions.back();
    if (opcode == 0xa8d8 && !has_scratch && scratch.capacity >= 10 &&
        runtime.valid(scratch.data, 10) && runtime.valid(scratch.handle, 4)) {
      runtime.w32(scratch.handle, scratch.data);
      runtime.w16(scratch.data, 10);
      runtime.w32(scratch.data + 2, 0);
      runtime.w32(scratch.data + 6, 0);
      runtime.w32(sp, scratch.handle);
      has_scratch = true;
      return true;
    }
    if (opcode == 0xa8d9 && has_scratch && runtime.r32(sp) == scratch.handle) {
      runtime.w32(scratch.handle, 0);
      has_scratch = false;
      m68k_set_reg(M68K_REG_SP, sp + 4);
      return true;
    }
    error = "68k WDEF exceeded its temporary region workspace or disposed an unknown region";
    return false;
  }
  const uint32_t handle = runtime.r32(sp + (opcode == 0xa8df ? 4 : 0));
  const auto dst = std::find_if(regions.begin(), regions.end(),
                                [handle](const auto& region) { return region.handle == handle; });
  if (dst == regions.end() || (!has_scratch && handle == regions.back().handle) ||
      !runtime.valid(handle, 4) || runtime.r32(handle) != dst->data) {
    error = "68k WDEF region trap targeted an unknown region";
    return false;
  }
  classic_region::Region value;
  if (opcode == 0xa8df) {
    const u32 rect = runtime.r32(sp);
    if (!rect || (rect & 1) || !runtime.valid(rect, 8)) {
      error = "68k WDEF RectRgn received an invalid rectangle";
      return false;
    }
    const int16_t top = runtime.r16(rect), left = runtime.r16(rect + 2);
    const int16_t bottom = runtime.r16(rect + 4), right = runtime.r16(rect + 6);
    if (top < bottom && left < right) {
      const std::array bands{classic_region::Band{top, bottom, {{left, right}}}};
      if (!classic_region::make_region(bands, value, &error)) return false;
    }
  } else {
    classic_region::Region a, b;
    if (!runtime.read_region(runtime.r32(sp + 8), a) ||
        !runtime.read_region(runtime.r32(sp + 4), b)) {
      error = "68k WDEF UnionRgn received an invalid source region";
      return false;
    }
    if (!classic_region::unite(a, b, value, &error)) return false;
  }
  std::vector<uint8_t> bytes;
  if (!classic_region::encode(value, bytes, &error)) return false;
  if (bytes.size() > dst->capacity || !runtime.valid(dst->data, bytes.size())) {
    error = "68k WDEF region exceeded its workspace";
    return false;
  }
  for (size_t i = 0; i < bytes.size(); ++i) runtime.w8(dst->data + i, bytes[i]);
  m68k_set_reg(M68K_REG_SP, sp + size);
  return true;
}

bool run_callback(uint32_t procedure, uint32_t stack_top,
                             std::span<const uint32_t> arguments,
                             const Classic68kMemory& memory, uint32_t& result,
                             std::string& error, uint32_t initial_a0,
                             uint32_t initial_a4, uint32_t initial_a5,
                             const WDefCall* wdef,
                             std::function<void(uint32_t, uint32_t)> write_observer = {},
                             const Classic68kListDefCall* listdef = nullptr) {
  constexpr u32 kReturnAddress = 0xfffffffc;
  constexpr u64 instruction_limit = 20000000;
  error.clear();
  if (!memory.valid || !memory.read || !memory.write) {
    error = "68k callback has no guest-memory bridge";
    return false;
  }
  if (active) {
    error = "68k callback cannot run inside another 68k execution";
    return false;
  }
  if ((procedure & 1) || !memory.valid(procedure, 2)) {
    error = "68k callback has an invalid procedure address";
    return false;
  }
  if (arguments.size() > (UINT32_MAX - 4) / 4) {
    error = "68k callback has too many arguments";
    return false;
  }

  static const std::vector<ClassicResource> no_resources;
  Runtime runtime{-1, no_resources, nullptr, nullptr};
  runtime.external_valid = memory.valid;
  runtime.external_read = memory.read;
  runtime.external_write = memory.write;
  runtime.external_write_observer = std::move(write_observer);
  struct ActiveGuard {
    Runtime* previous;
    ~ActiveGuard() { active = previous; }
  } guard{active};
  active = &runtime;

  u32 sp = stack_top;
  auto push = [&](u32 value) {
    if (sp < 4 || !runtime.valid(sp - 4, 4)) return false;
    sp -= 4;
    runtime.w32(sp, value);
    return true;
  };
  if (wdef) {
    // Pascal pushes arguments left-to-right after reserving the long result.
    if ((sp & 1) || sp < 16 || !runtime.valid(sp - 16, 16)) {
      error = "68k WDEF stack is not mapped";
      return false;
    }
    sp -= 16;
    runtime.w32(sp, wdef->point);
    runtime.w16(sp + 4, wdef->message);
    runtime.w32(sp + 6, wdef->window);
    runtime.w16(sp + 10, wdef->variant);
    runtime.w32(sp + 12, 0);
  }
  if (listdef) {
    if ((sp & 1) || sp < 20 || !runtime.valid(sp - 20, 20)) {
      error = "68k list definition stack is not mapped";
      return false;
    }
    sp -= 20;
    runtime.w32(sp, listdef->list);
    runtime.w16(sp + 4, listdef->length);
    runtime.w16(sp + 6, listdef->offset);
    runtime.w32(sp + 8, listdef->cell);
    runtime.w32(sp + 12, listdef->rect);
    runtime.w16(sp + 16, listdef->selected ? 0x0100 : 0);
    runtime.w16(sp + 18, listdef->message);
  }
  for (auto argument = arguments.rbegin(); argument != arguments.rend(); ++argument) {
    if (!push(*argument)) {
      error = "68k callback stack is not mapped";
      return false;
    }
  }
  if (!push(kReturnAddress)) {
    error = "68k callback stack is not mapped";
    return false;
  }

  m68k_init();
  m68k_set_cpu_type(M68K_CPU_TYPE_68020);
  m68k_set_reg(M68K_REG_SR, 0x2000);
  m68k_set_reg(M68K_REG_SP, sp);
  m68k_set_reg(M68K_REG_PC, procedure);
  m68k_set_reg(M68K_REG_A0, initial_a0);
  m68k_set_reg(M68K_REG_A4, initial_a4);
  m68k_set_reg(M68K_REG_A5, initial_a5);

  auto set_memory_error = [&](int error) {
    if (!runtime.valid(0x220, 2)) return;
    runtime.w16(0x220, (u16)error);
  };
  const char* trace_sound = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
  const bool trace_enabled = !trace_sound || std::strcmp(trace_sound, "0") != 0;
  const bool trace_limited_callback =
      trace_enabled && arguments.size() == 2 && arguments[0] == 0x08;
  const bool trace_vbl_callback =
      arguments.size() == 2 && arguments[0] == 21 && trace_enabled;
  const bool trace_vbl_history =
      initial_a0 != 0 && arguments.empty() && trace_enabled;
  const bool trace_vbl_task_instructions =
      trace_vbl_history && !g_vbl_instruction_trace_started.exchange(true);
  const u32 callback_trace_bit =
      arguments.size() == 2 &&
              (arguments[0] == 0x00 || arguments[0] == 0x07 ||
               arguments[0] == 0x0d || arguments[0] == 0x0f)
          ? 1u << arguments[0]
          : 0u;
  const bool trace_mixed_callback_instructions =
      trace_enabled && callback_trace_bit != 0 &&
      (g_mixed_callback_instruction_trace_mask.fetch_or(callback_trace_bit) &
       callback_trace_bit) == 0;
  constexpr u32 kMdrvPointerOffset = 0x3970;
  constexpr u32 kMdrvTargetWatchSize = 0x0c04;
  u32 mdrv_data_target = g_mdrv_target_address.load();
  if (trace_vbl_history &&
      initial_a4 <= UINT32_MAX - kMdrvPointerOffset &&
      runtime.valid(initial_a4 + kMdrvPointerOffset, 4)) {
    const u32 current_target = runtime.r32(initial_a4 + kMdrvPointerOffset);
    if (current_target != 0 &&
        current_target <= UINT32_MAX - kMdrvTargetWatchSize &&
        runtime.valid(current_target, kMdrvTargetWatchSize)) {
      mdrv_data_target = current_target;
      g_mdrv_target_address.store(current_target);
    }
  }
  if (trace_enabled && mdrv_data_target != 0 &&
      mdrv_data_target <= UINT32_MAX - kMdrvTargetWatchSize &&
      runtime.valid(mdrv_data_target, kMdrvTargetWatchSize)) {
    const auto original_read = runtime.external_read;
    runtime.external_read =
        [original_read, mdrv_data_target, procedure](u32 address) {
      const u8 value = original_read(address);
      if (address >= mdrv_data_target &&
          address - mdrv_data_target < kMdrvTargetWatchSize &&
          g_mdrv_target_read_trace_count.fetch_add(1) < 128)
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k MDRV data read "
                     "callback=0x%08x offset=0x%03x address=0x%08x "
                     "value=0x%02x\n",
                     procedure, address - mdrv_data_target, address, value);
      return value;
    };
    const auto original_write = runtime.external_write;
    runtime.external_write =
        [original_write, mdrv_data_target, procedure](u32 address, u8 value) {
      original_write(address, value);
      if (address >= mdrv_data_target &&
          address - mdrv_data_target < kMdrvTargetWatchSize &&
          g_mdrv_target_write_trace_count.fetch_add(1) < 128)
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k MDRV data write "
                     "callback=0x%08x offset=0x%03x address=0x%08x "
                     "value=0x%02x\n",
                     procedure, address - mdrv_data_target, address, value);
    };
  }
  std::array<u32, 256> traced_vbl_pcs{};
  size_t traced_vbl_pc_count = 0;
  struct CallbackTrace {
    u32 pc;
    u16 opcode;
    u16 extension1;
    u16 extension2;
    u32 d0;
    u32 d1;
    u32 a0;
    u32 a1;
    u32 a2;
    u32 a4;
    u32 a5;
    u32 sp;
  };
  std::array<CallbackTrace, 12> callback_history{};
  size_t callback_history_count = 0;
  size_t callback_history_next = 0;
  auto dump_callback_history = [&] {
    if (!trace_vbl_history && !trace_limited_callback) return;
    const size_t first =
        (callback_history_next + callback_history.size() - callback_history_count) %
        callback_history.size();
    for (size_t i = 0; i < callback_history_count; ++i) {
      const CallbackTrace& entry =
          callback_history[(first + i) % callback_history.size()];
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k %s history "
                   "pc=0x%08x op=%04x ext=%04x/%04x "
                   "d0=0x%08x d1=0x%08x "
                   "a0=0x%08x a1=0x%08x a2=0x%08x a4=0x%08x a5=0x%08x "
                   "sp=0x%08x\n",
                   trace_limited_callback ? "callback selector=0x00000008" : "VBL",
                   entry.pc, entry.opcode, entry.extension1, entry.extension2,
                   entry.d0, entry.d1, entry.a0, entry.a1, entry.a2, entry.a4,
                   entry.a5, entry.sp);
    }
  };
  u32 trace_vbl_steps = 0;
  bool wdef_has_scratch = false;
  std::unordered_map<u32, WDefPen> drawing_pens;
  u32 wdef_port = wdef ? wdef->window : 0;
  const auto set_wdef_pen_size = [&](u32 port, int16_t width, int16_t height) {
    if (!port || port > UINT32_MAX - 56 || !runtime.valid(port, 56) ||
        width < 0 || height < 0)
      return false;
    if (memory.set_pen_size && port != wdef->window)
      return memory.set_pen_size(port, width, height);
    runtime.w16(port + 52, height);
    runtime.w16(port + 54, width);
    return true;
  };
  const auto wdef_window_color = [&](u32 port, std::array<u16, 3>& color,
                                     bool foreground, bool write) {
    if (port > UINT32_MAX - 88 || !runtime.valid(port, 88)) return false;
    if (runtime.r16(port + 6) & 0x8000) {
      const u32 offset = foreground ? 36 : 42;
      for (u32 i = 0; i < color.size(); ++i) {
        if (write) runtime.w16(port + offset + 2 * i, color[i]);
        else color[i] = runtime.r16(port + offset + 2 * i);
      }
    } else {
      const u32 offset = foreground ? 80 : 84;
      if (write)
        runtime.w32(port + offset, (u32(color[0] >> 8) << 16) |
                                   (u32(color[1] >> 8) << 8) | (color[2] >> 8));
      const u32 packed = runtime.r32(port + offset);
      color = {u16(((packed >> 16) & 255) * 257), u16(((packed >> 8) & 255) * 257),
               u16((packed & 255) * 257)};
    }
    return true;
  };
  const auto load_wdef_color = [&](u32 port, WDefPen& pen, bool foreground) {
    auto& loaded = foreground ? pen.fore_loaded : pen.back_loaded;
    auto& color = foreground ? pen.fore : pen.back;
    if (!loaded) {
      if (port == wdef->window) {
        if (!wdef_window_color(port, color, foreground, false)) return false;
      } else if (memory.port_color &&
                 !memory.port_color(port, color, foreground, false)) return false;
      loaded = true;
    }
    return true;
  };
  u32 wdef_manager_port = 0;
  u32 wdef_color_manager_port = 0;
  const auto manager_port = [&]() {
    if (!wdef_manager_port) {
      wdef_manager_port = memory.window_manager_port ? memory.window_manager_port() :
          wdef && wdef->canvas ? wdef->canvas->manager_port : 0;
    }
    return wdef_manager_port;
  };
  const auto color_manager_port = [&]() {
    if (!wdef_color_manager_port && memory.color_window_manager_port)
      wdef_color_manager_port = memory.color_window_manager_port();
    return wdef_color_manager_port;
  };
  constexpr u32 kDeviceLoopReturn = 0xfffffff8;
  u32 device_return_pc = 0, device_return_sp = 0;
  for (u64 instruction_count = 0; instruction_count < instruction_limit;
       ++instruction_count) {
    const u32 pc = m68k_get_reg(nullptr, M68K_REG_PC);
    if (pc == kDeviceLoopReturn && device_return_pc) {
      if (m68k_get_reg(nullptr, M68K_REG_SP) != device_return_sp) {
        error = "68k WDEF DeviceLoop callback did not return with a Pascal stack";
        return false;
      }
      m68k_set_reg(M68K_REG_PC, device_return_pc);
      device_return_pc = 0;
      continue;
    }
    if (pc == kReturnAddress) {
      if (listdef && m68k_get_reg(nullptr, M68K_REG_SP) != stack_top) {
        error = "68k list definition did not return with a Pascal stack";
        return false;
      }
      if (wdef && m68k_get_reg(nullptr, M68K_REG_SP) != stack_top - 4) {
        error = "68k WDEF did not return with a Pascal stack";
        return false;
      }
      result = wdef ? runtime.r32(stack_top - 4) :
          listdef ? 0 : m68k_get_reg(nullptr, M68K_REG_D0);
      if (result != 0 &&
          (!trace_vbl_history || g_vbl_nonzero_history_count.fetch_add(1) < 8))
        dump_callback_history();
      if (trace_vbl_callback)
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k VBL callback exit result=0x%08x "
                     "d1=0x%08x a0=0x%08x\n",
                     result, m68k_get_reg(nullptr, M68K_REG_D1),
                     m68k_get_reg(nullptr, M68K_REG_A0));
      return true;
    }
    const bool trap_stub = (pc & 0xff000000u) == 0xff000000u;
    if (!trap_stub && ((pc & 1) || !runtime.valid(pc, 2))) {
      error = "68k callback reached an invalid PC";
      return false;
    }
    const u16 opcode = trap_stub ? (u16)pc : runtime.r16(pc);
    if ((trace_vbl_task_instructions || trace_mixed_callback_instructions) &&
        traced_vbl_pc_count < traced_vbl_pcs.size() &&
        std::find(traced_vbl_pcs.begin(),
                  traced_vbl_pcs.begin() + traced_vbl_pc_count, pc) ==
            traced_vbl_pcs.begin() + traced_vbl_pc_count) {
      traced_vbl_pcs[traced_vbl_pc_count++] = pc;
      const u16 extension1 = runtime.valid(pc + 2, 2) ? runtime.r16(pc + 2) : 0;
      const u16 extension2 = runtime.valid(pc + 4, 2) ? runtime.r16(pc + 4) : 0;
      if (trace_mixed_callback_instructions) {
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k callback step "
                     "selector=0x%08x pc=0x%08x op=%04x ext=%04x/%04x "
                     "d0=0x%08x d1=0x%08x a0=0x%08x a1=0x%08x "
                     "a2=0x%08x a4=0x%08x a5=0x%08x\n",
                     arguments[0], pc, opcode, extension1, extension2,
                     m68k_get_reg(nullptr, M68K_REG_D0),
                     m68k_get_reg(nullptr, M68K_REG_D1),
                     m68k_get_reg(nullptr, M68K_REG_A0),
                     m68k_get_reg(nullptr, M68K_REG_A1),
                     m68k_get_reg(nullptr, M68K_REG_A2),
                     m68k_get_reg(nullptr, M68K_REG_A4),
                     m68k_get_reg(nullptr, M68K_REG_A5));
      } else {
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k VBL task step "
                     "pc=0x%08x op=%04x ext=%04x/%04x d0=0x%08x d1=0x%08x "
                     "a0=0x%08x a1=0x%08x a2=0x%08x a4=0x%08x a5=0x%08x\n",
                     pc, opcode, extension1, extension2,
                     m68k_get_reg(nullptr, M68K_REG_D0),
                     m68k_get_reg(nullptr, M68K_REG_D1),
                     m68k_get_reg(nullptr, M68K_REG_A0),
                     m68k_get_reg(nullptr, M68K_REG_A1),
                     m68k_get_reg(nullptr, M68K_REG_A2),
                     m68k_get_reg(nullptr, M68K_REG_A4),
                     m68k_get_reg(nullptr, M68K_REG_A5));
      }
    }
    if (trace_vbl_history || trace_limited_callback) {
      callback_history[callback_history_next] = {
          pc, opcode,
          static_cast<u16>(runtime.valid(pc + 2, 2) ? runtime.r16(pc + 2) : 0),
          static_cast<u16>(runtime.valid(pc + 4, 2) ? runtime.r16(pc + 4) : 0),
          m68k_get_reg(nullptr, M68K_REG_D0),
          m68k_get_reg(nullptr, M68K_REG_D1),
          m68k_get_reg(nullptr, M68K_REG_A0),
          m68k_get_reg(nullptr, M68K_REG_A1),
          m68k_get_reg(nullptr, M68K_REG_A2),
          m68k_get_reg(nullptr, M68K_REG_A4),
          m68k_get_reg(nullptr, M68K_REG_A5),
          m68k_get_reg(nullptr, M68K_REG_SP)};
      callback_history_next = (callback_history_next + 1) % callback_history.size();
      callback_history_count = std::min(callback_history_count + 1,
                                        callback_history.size());
    }
    if (trace_vbl_callback && trace_vbl_steps != 0) {
      u16 words[4] = {opcode, 0, 0, 0};
      if (!trap_stub && runtime.valid(pc, sizeof(words)))
        for (size_t i = 1; i < std::size(words); ++i)
          words[i] = runtime.r16(pc + static_cast<u32>(i * 2));
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k VBL step pc=0x%08x "
                   "words=%04x %04x %04x %04x d0=0x%08x d1=0x%08x "
                   "a0=0x%08x a1=0x%08x\n",
                   pc, words[0], words[1], words[2], words[3],
                   m68k_get_reg(nullptr, M68K_REG_D0),
                   m68k_get_reg(nullptr, M68K_REG_D1),
                   m68k_get_reg(nullptr, M68K_REG_A0),
                   m68k_get_reg(nullptr, M68K_REG_A1));
      --trace_vbl_steps;
    }
    if (trace_vbl_callback && !trap_stub &&
        (opcode == 0xa033 || opcode == 0xa034))
      trace_vbl_steps = 64;
    if (trap_stub || (opcode & 0xf000) == 0xa000) {
      auto advance_trap = [&] {
        if (!trap_stub) {
          m68k_set_reg(M68K_REG_PC, pc + 2);
          return true;
        }
        const u32 trap_sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((trap_sp & 1) || !runtime.valid(trap_sp, 4)) return false;
        const u32 return_pc = runtime.r32(trap_sp);
        m68k_set_reg(M68K_REG_SP, trap_sp + 4);
        m68k_set_reg(M68K_REG_PC, return_pc);
        return true;
      };
      if (wdef && (opcode == 0xa910 || opcode == 0xaa48)) {
        if (!advance_trap()) {
          error = "68k WDEF Window Manager port stub has an invalid return address";
          return false;
        }
        const u32 args = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((args & 1) || !runtime.valid(args, 4)) {
          error = "68k WDEF Window Manager port has an invalid stack";
          return false;
        }
        const u32 output = runtime.r32(args);
        const u32 port = opcode == 0xaa48 ? color_manager_port() : manager_port();
        if (!output || (output & 1) || !runtime.valid(output, 4) || !port) {
          error = "68k WDEF requires a valid output and Window Manager port";
          return false;
        }
        runtime.w32(output, port);
        m68k_set_reg(M68K_REG_SP, args + 4);
        continue;
      }
      if (opcode == 0xaa2a) {  // GetMainDevice
        if (!advance_trap()) {
          error = "68k GetMainDevice stub has an invalid return address";
          return false;
        }
        const u32 result_address = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((result_address & 1) || !runtime.valid(result_address, 4)) {
          error = "68k GetMainDevice has an invalid result stack";
          return false;
        }
        const u32 device = memory.main_graphics_device ? memory.main_graphics_device() : 0;
        if (!device || (device & 1) || !runtime.valid(device, 4)) {
          error = "68k GetMainDevice requires a valid shared device handle";
          return false;
        }
        const u32 record = runtime.r32(device);
        if (!record || (record & 1) || !runtime.valid(record, 62)) {
          error = "68k GetMainDevice requires a valid shared device record";
          return false;
        }
        runtime.w32(result_address, device);
        continue;
      }
      if (memory.toolbox_trap) {
        u32 trap_sp = m68k_get_reg(nullptr, M68K_REG_SP) + (trap_stub ? 4 : 0);
        u32 d0 = m68k_get_reg(nullptr, M68K_REG_D0);
        const u32 a0 = m68k_get_reg(nullptr, M68K_REG_A0);
        if (memory.toolbox_trap(opcode, trap_sp, d0, a0, error)) {
          if (!error.empty()) return false;
          if (!advance_trap()) {
            error = "68k callback trap has an invalid return address";
            return false;
          }
          m68k_set_reg(M68K_REG_SP, trap_sp);
          m68k_set_reg(M68K_REG_D0, d0);
          if (opcode == 0xa029 || opcode == 0xa02a ||
              opcode == 0xa049 || opcode == 0xa04a ||
              opcode == 0xa067 || opcode == 0xa068 ||
              opcode == 0xa069 || opcode == 0xa06a) {
            const bool failure = d0 == u32(-109) || d0 == u32(-111);
            set_memory_error(failure ? static_cast<int32_t>(d0) : 0);
            const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
            m68k_set_reg(M68K_REG_SR,
                         (sr & ~0x0fu) | (static_cast<int32_t>(d0) < 0 ? 8u : d0 == 0 ? 4u : 0u));
          }
          continue;
        }
        if (!error.empty()) return false;
      }
      if (opcode == 0xa800 &&
          m68k_get_reg(nullptr, M68K_REG_D0) == 0x000c0008) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP) + (trap_stub ? 4 : 0);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          error = "68k callback SndSoundManagerVersion has an invalid stack";
          return false;
        }
        runtime.w32(sp, 0x03008000);
        if (!advance_trap()) {
          error = "68k callback SndSoundManagerVersion has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa807) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP) + (trap_stub ? 4 : 0);
        if ((sp & 1) || !runtime.valid(sp, 16)) {
          error = "68k callback SndNewChannel has an invalid stack";
          return false;
        }
        const u32 output = runtime.r32(sp + 10);
        const int sound_error = !(output & 1) && output >= 0x1000 &&
                                runtime.valid(output, 4) ? -4 : -50;
        runtime.w16(sp + 14, static_cast<u16>(sound_error));
        if (!advance_trap()) {
          error = "68k callback SndNewChannel has an invalid return address";
          return false;
        }
        m68k_set_reg(M68K_REG_SP, sp + 14);
        continue;
      }
      if (wdef && wdef->canvas && opcode == 0xabca) {  // DeviceLoop
        if (device_return_pc || !advance_trap()) {
          error = "68k WDEF cannot nest DeviceLoop or return from its trap stub";
          return false;
        }
        const u32 args = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((args & 1) || args < 16 || !runtime.valid(args - 16, 32)) {
          error = "68k WDEF DeviceLoop has an invalid stack";
          return false;
        }
        const u32 target = runtime.r32(args + 8);
        const u32 refcon = runtime.r32(args + 4);
        if (!target || (target & 1) || !runtime.valid(target, 2)) {
          error = "68k WDEF DeviceLoop has an invalid drawing callback";
          return false;
        }
        device_return_pc = m68k_get_reg(nullptr, M68K_REG_PC);
        device_return_sp = args + 16;
        runtime.w32(args, kDeviceLoopReturn);
        runtime.w32(args + 4, refcon);
        runtime.w32(args + 8, 0);  // single virtual device, no GDevice handle
        runtime.w16(args + 12, 0);
        runtime.w16(args + 14, 1);  // monochrome device
        m68k_set_reg(M68K_REG_PC, target);
        continue;
      }
      if (wdef && (opcode == 0xaa14 || opcode == 0xaa15 ||
                   opcode == 0xaa19 || opcode == 0xaa1a)) {
        if (!advance_trap()) {
          error = "68k WDEF color stub has an invalid return address";
          return false;
        }
        const u32 args = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((args & 1) || !runtime.valid(args, 4)) {
          error = "68k WDEF color trap has an invalid stack";
          return false;
        }
        const u32 address = runtime.r32(args);
        if (!address || (address & 1) || !runtime.valid(address, 6)) {
          error = "68k WDEF color trap has an invalid RGBColor";
          return false;
        }
        const bool foreground = opcode == 0xaa14 || opcode == 0xaa19;
        const bool write = opcode == 0xaa14 || opcode == 0xaa15;
        auto& pen = drawing_pens[wdef_port];
        auto& color = foreground ? pen.fore : pen.back;
        auto& loaded = foreground ? pen.fore_loaded : pen.back_loaded;
        if (write) {
          for (u32 i = 0; i < color.size(); ++i) color[i] = runtime.r16(address + 2 * i);
          if ((wdef_port == wdef->window &&
               !wdef_window_color(wdef_port, color, foreground, true)) ||
              (memory.port_color && wdef_port != wdef->window &&
               !memory.port_color(wdef_port, color, foreground, true))) {
            error = "68k WDEF could not set the selected port color";
            return false;
          }
          loaded = true;
        } else {
          if (!load_wdef_color(wdef_port, pen, foreground)) {
            error = "68k WDEF could not read the selected port color";
            return false;
          }
          for (u32 i = 0; i < color.size(); ++i) runtime.w16(address + 2 * i, color[i]);
        }
        m68k_set_reg(M68K_REG_SP, args + 4);
        continue;
      }
      if (wdef && opcode == 0xa89b) {
        if (!advance_trap()) {
          error = "68k WDEF PenSize stub has an invalid return address";
          return false;
        }
        const u32 args = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((args & 1) || !runtime.valid(args, 4)) {
          error = "68k WDEF PenSize has an invalid stack";
          return false;
        }
        const int16_t height = runtime.r16(args), width = runtime.r16(args + 2);
        if (height < 0 || width < 0) {
          error = "68k WDEF PenSize received a negative size";
          return false;
        }
        if (!set_wdef_pen_size(wdef_port, width, height)) {
          error = "68k WDEF PenSize could not update the selected port";
          return false;
        }
        auto& pen = drawing_pens[wdef_port];
        pen.width = width;
        pen.height = height;
        m68k_set_reg(M68K_REG_SP, args + 4);
        continue;
      }
      if (wdef && (opcode == 0xa89d || opcode == 0xa87c)) {
        const bool background = opcode == 0xa87c;
        const char* operation = background ? "BackPat" : "PenPat";
        if (!advance_trap()) {
          error = std::string("68k WDEF ") + operation + " stub has an invalid return address";
          return false;
        }
        const u32 args = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((args & 1) || !runtime.valid(args, 4)) {
          error = std::string("68k WDEF ") + operation + " has an invalid stack";
          return false;
        }
        const u32 pattern = runtime.r32(args);
        if (!pattern || (pattern & 1) || !runtime.valid(pattern, 8)) {
          error = std::string("68k WDEF ") + operation + " has an invalid pattern";
          return false;
        }
        auto& drawing_pen = drawing_pens[wdef_port];
        auto& target = background ? drawing_pen.background_pattern : drawing_pen.pattern;
        for (u32 i = 0; i < target.size(); ++i)
          target[i] = runtime.r8(pattern + i);
        const auto& bridge = background ? memory.background_pattern : memory.pen_pattern;
        if (bridge && wdef_port != wdef->window &&
            !bridge(wdef_port, target, true)) {
          error = std::string("68k WDEF ") + operation + " could not update the selected port";
          return false;
        }
        if (background) drawing_pen.background_loaded = true;
        m68k_set_reg(M68K_REG_SP, args + 4);
        continue;
      }
      if (wdef && opcode == 0xaa42) {
        if (!advance_trap()) {
          error = "68k WDEF GetAuxWin stub has an invalid return address";
          return false;
        }
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 10)) {
          error = "68k WDEF GetAuxWin has an invalid stack";
          return false;
        }
        const u32 output = runtime.r32(sp);
        if (!output || (output & 1) || !runtime.valid(output, 4)) {
          error = "68k WDEF GetAuxWin has an invalid output";
          return false;
        }
        u32 handle = 0;
        bool found = false;
        if (!memory.get_aux_window ||
            !memory.get_aux_window(runtime.r32(sp + 4), handle, found)) {
          error = "68k WDEF GetAuxWin requires shared auxiliary window records and a default color table";
          return false;
        }
        if (!handle || (handle & 1) || !runtime.valid(handle, 4)) {
          error = "68k WDEF GetAuxWin returned an invalid auxiliary handle";
          return false;
        }
        const u32 record = runtime.r32(handle);
        if (!record || (record & 1) || !runtime.valid(record, 28)) {
          error = "68k WDEF GetAuxWin returned an invalid auxiliary record";
          return false;
        }
        const u32 table = runtime.r32(record + 8);
        if (!table || (table & 1) || !runtime.valid(table, 4)) {
          error = "68k WDEF GetAuxWin returned an invalid color table handle";
          return false;
        }
        const u32 data = runtime.r32(table);
        if (!data || (data & 1) || !runtime.valid(data, 8)) {
          error = "68k WDEF GetAuxWin returned an invalid color table";
          return false;
        }
        const int16_t last = (int16_t)runtime.r16(data + 6);
        if (last < -1 || !runtime.valid(data, 8 + u32(last + 1) * 8)) {
          error = "68k WDEF GetAuxWin returned a truncated color table";
          return false;
        }
        runtime.w32(output, handle);
        runtime.write_boolean(sp + 8, found);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        continue;
      }
      if (wdef && wdef->canvas &&
          (opcode == 0xa891 || opcode == 0xa893 || opcode == 0xa898 ||
           opcode == 0xa899 || opcode == 0xa89e || (opcode >= 0xa8a1 && opcode <= 0xa8a5))) {
        if (!advance_trap()) {
          error = "68k WDEF drawing stub has an invalid return address";
          return false;
        }
        auto& drawing_pen = drawing_pens[wdef_port];
        if (!wdef_port || wdef_port > UINT32_MAX - 56 || !runtime.valid(wdef_port, 56)) {
          error = "68k WDEF drawing received an invalid pen-size port";
          return false;
        }
        drawing_pen.height = (int16_t)runtime.r16(wdef_port + 52);
        drawing_pen.width = (int16_t)runtime.r16(wdef_port + 54);
        if (drawing_pen.height < 0 || drawing_pen.width < 0) {
          error = "68k WDEF drawing received a negative pen size";
          return false;
        }
        if ((opcode == 0xa891 || (opcode >= 0xa8a1 && opcode <= 0xa8a5)) &&
            (!load_wdef_color(wdef_port, drawing_pen, true) ||
             !load_wdef_color(wdef_port, drawing_pen, false))) {
          error = "68k WDEF could not read the selected port colors";
          return false;
        }
        if (opcode == 0xa8a3 && !drawing_pen.background_loaded) {
          if (memory.background_pattern && wdef_port != wdef->window &&
              !memory.background_pattern(wdef_port, drawing_pen.background_pattern, false)) {
            error = "68k WDEF could not read the selected port's background pattern";
            return false;
          }
          drawing_pen.background_loaded = true;
        }
        if (!wdef_draw_trap(runtime, *wdef->canvas, drawing_pen, wdef_port,
                            wdef_color_manager_port, opcode,
                            m68k_get_reg(nullptr, M68K_REG_SP), error)) return false;
        if ((opcode == 0xa89e || opcode == 0xa899) &&
            !set_wdef_pen_size(wdef_port, drawing_pen.width, drawing_pen.height)) {
          error = "68k WDEF could not restore the selected port's pen size";
          return false;
        }
        if ((opcode == 0xa899 || opcode == 0xa89e) && memory.pen_pattern &&
            wdef_port != wdef->window &&
            !memory.pen_pattern(wdef_port, drawing_pen.pattern, true)) {
          error = "68k WDEF could not restore the selected port's pen pattern";
          return false;
        }
        continue;
      }
      if (wdef && !wdef->regions.empty() &&
          (opcode == 0xa8d8 || opcode == 0xa8d9 || opcode == 0xa8df || opcode == 0xa8e5)) {
        if (!advance_trap()) {
          error = "68k WDEF region stub has an invalid return address";
          return false;
        }
        if (!wdef_region_trap(runtime, opcode, m68k_get_reg(nullptr, M68K_REG_SP),
                              wdef->regions, wdef_has_scratch, error)) return false;
        continue;
      }
      if (opcode == 0xa8a7 || opcode == 0xa8a8 || opcode == 0xa8aa ||
          (wdef && opcode == 0xa8a9)) {
        if (!advance_trap()) {
          error = "68k callback QuickDraw trap stub has an invalid return address";
          return false;
        }
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const bool ok = opcode == 0xa8a7 ? runtime.set_rect(sp) :
                        opcode == 0xa8aa ? runtime.sect_rect(sp) :
                                           runtime.offset_rect(sp, opcode == 0xa8a9);
        if (!ok) {
          error = opcode == 0xa8a7 ? "68k callback SetRect failed"
                                   : opcode == 0xa8aa ? "68k callback SectRect failed"
                                   : opcode == 0xa8a8 ? "68k callback OffsetRect failed"
                                                      : "68k callback InsetRect failed";
          return false;
        }
        continue;
      }
      if (wdef && (opcode == 0xa870 || opcode == 0xa873 || opcode == 0xa874 ||
                  opcode == 0xa8ad || opcode == 0xa8e8 || opcode == 0xa8e9)) {
        if (!advance_trap()) {
          error = "68k WDEF QuickDraw stub has an invalid return address";
          return false;
        }
        const u32 args = m68k_get_reg(nullptr, M68K_REG_SP);
        const bool query = opcode == 0xa8ad || opcode == 0xa8e8 || opcode == 0xa8e9;
        if ((args & 1) || !runtime.valid(args, query ? 10 : 4)) {
          error = "68k WDEF QuickDraw trap has an invalid stack";
          return false;
        }
        if (query) {
          const u32 address = runtime.r32(args);
          const int16_t h = (int16_t)runtime.r16(args + 6);
          const int16_t v = (int16_t)runtime.r16(args + 4);
          bool inside;
          if (opcode == 0xa8e8 || opcode == 0xa8e9) {
            classic_region::Region region;
            if (!runtime.read_region(address, region)) {
              error = opcode == 0xa8e9 ? "68k WDEF RectInRgn received an invalid region"
                                       : "68k WDEF PtInRgn received an invalid region";
              return false;
            }
            if (opcode == 0xa8e9) {
              const u32 rect = runtime.r32(args + 4);
              if (!rect || (rect & 1) || !runtime.valid(rect, 8)) {
                error = "68k WDEF RectInRgn received an invalid rectangle";
                return false;
              }
              inside = classic_region::intersects_rect(region, (int16_t)runtime.r16(rect),
                  (int16_t)runtime.r16(rect + 2), (int16_t)runtime.r16(rect + 4),
                  (int16_t)runtime.r16(rect + 6));
            } else {
              inside = classic_region::contains_point(region, h, v);
            }
          } else {
            if (!address || (address & 1) || !runtime.valid(address, 8)) {
              error = "68k WDEF PtInRect received an invalid rectangle";
              return false;
            }
            inside = v >= (int16_t)runtime.r16(address) && v < (int16_t)runtime.r16(address + 4) &&
                     h >= (int16_t)runtime.r16(address + 2) && h < (int16_t)runtime.r16(address + 6);
          }
          runtime.write_boolean(args + 8, inside);
        } else {
          const u32 address = runtime.r32(args);
          const u32 size = opcode == 0xa873 ? 0 : 4;
          if (size ? (!address || (address & 1) || !runtime.valid(address, size))
                   : address != wdef->window && address != manager_port() &&
                         address != color_manager_port()) {
            error = "68k WDEF QuickDraw trap received an unsupported port or pointer";
            return false;
          }
          if (opcode == 0xa873) {
            const auto [pen, inserted] = drawing_pens.try_emplace(address);
            if (inserted && memory.pen_pattern && address != wdef->window &&
                !memory.pen_pattern(address, pen->second.pattern, false)) {
              error = "68k WDEF SetPort could not read the selected port's pen pattern";
              return false;
            }
            wdef_port = address;
          }
          if (opcode == 0xa874) runtime.w32(address, wdef_port);
          if (opcode == 0xa870 && wdef_port == wdef->window) {
            runtime.w16(address, runtime.r16(address) + wdef->origin_v);
            runtime.w16(address + 2, runtime.r16(address + 2) + wdef->origin_h);
          }
        }
        m68k_set_reg(M68K_REG_SP, args + (query ? 8 : 4));
        continue;
      }
      if (opcode == 0xaafe) {
        constexpr u32 kRoutineDescriptorHeaderSize = 12;
        constexpr u32 kStandardRoutineRecordSize = 20;
        constexpr u32 kClassixRoutineRecordSize = 22;
        if (!runtime.valid(pc, kRoutineDescriptorHeaderSize)) {
          error = "68k callback reached a truncated Mixed Mode routine descriptor";
          return false;
        }
        const u32 routine_count = static_cast<u32>(runtime.r16(pc + 10)) + 1;
        const auto has_resolvable_ppc_routine = [&](u32 record_size,
                                                     u32 routine_offset) {
          const u64 records_size = static_cast<u64>(routine_count) * record_size;
          if (records_size > UINT32_MAX ||
              !runtime.valid(pc + kRoutineDescriptorHeaderSize,
                             static_cast<u32>(records_size)))
            return false;
          for (u32 index = 0; index < routine_count; ++index) {
            const u32 record = pc + kRoutineDescriptorHeaderSize +
                               index * record_size;
            if (runtime.r8(record + 5) != 1) continue;
            const u32 candidate_address = runtime.r32(record + routine_offset);
            if (candidate_address && memory.mixed_mode_ppc_target_valid &&
                memory.mixed_mode_ppc_target_valid(candidate_address))
              return true;
          }
          return false;
        };
        const bool use_classix_record_layout =
            memory.mixed_mode_ppc_target_valid &&
            !has_resolvable_ppc_routine(kStandardRoutineRecordSize, 8) &&
            has_resolvable_ppc_routine(kClassixRoutineRecordSize, 10);
        const u32 routine_record_size = use_classix_record_layout
                                            ? kClassixRoutineRecordSize
                                            : kStandardRoutineRecordSize;
        const u64 records_size =
            static_cast<u64>(routine_count) * routine_record_size;
        if (records_size > UINT32_MAX ||
            !runtime.valid(pc + kRoutineDescriptorHeaderSize,
                           static_cast<u32>(records_size))) {
          error = "68k callback reached a truncated Mixed Mode routine descriptor";
          return false;
        }
        bool found_68k_routine = false;
        bool found_ppc_routine = false;
        u32 routine_address = 0;
        u16 routine_flags = 0;
        u32 ppc_routine_address = 0;
        u32 ppc_proc_info = 0;
        u32 ppc_routine_flags = 0;
        bool found_resolvable_ppc_routine = false;
        u8 first_isa = 0;
        u32 first_proc_info = 0;
        u32 first_routine_flags = 0;
        u32 first_routine_address = 0;
        for (u32 index = 0; index < routine_count; ++index) {
          const u32 record = pc + kRoutineDescriptorHeaderSize +
                             index * routine_record_size;
          const u8 isa = runtime.r8(record + 5);
          const u32 record_flags = use_classix_record_layout
                                       ? runtime.r32(record + 6)
                                       : runtime.r16(record + 6);
          const u32 candidate_address =
              runtime.r32(record + (use_classix_record_layout ? 10 : 8));
          if (index == 0) {
            first_isa = isa;
            first_proc_info = runtime.r32(record);
            first_routine_flags = record_flags;
            first_routine_address = candidate_address;
          }
          if (isa == 0) {
            routine_address = candidate_address;
            routine_flags = record_flags;
            found_68k_routine = true;
            break;
          }
          if (isa == 1 && !found_ppc_routine) {
            ppc_routine_address = candidate_address;
            ppc_proc_info = runtime.r32(record);
            ppc_routine_flags = record_flags;
            found_ppc_routine = true;
          }
          if (isa == 1 && !found_resolvable_ppc_routine &&
              memory.mixed_mode_ppc_target_valid &&
              memory.mixed_mode_ppc_target_valid(candidate_address)) {
            ppc_routine_address = candidate_address;
            ppc_proc_info = runtime.r32(record);
            ppc_routine_flags = record_flags;
            found_resolvable_ppc_routine = true;
          }
        }
        if (!found_68k_routine) {
          const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
          const u32 stack_return = runtime.valid(sp, 4) ? runtime.r32(sp) : 0;
          const auto report_ppc_failure = [&](const char* reason) {
            const u32 stack_argument =
                runtime.valid(sp, 8) ? runtime.r32(sp + 4) : 0;
            char message[448];
            std::snprintf(message, sizeof(message),
                          "68k callback cannot dispatch Mixed Mode ISA 1 "
                          "(%s; descriptor=0x%08x procInfo=0x%08x "
                          "flags=0x%08x routine=0x%08x SP=0x%08x "
                          "return=0x%08x D0=0x%08x D1=0x%08x "
                          "A0=0x%08x A1=0x%08x stackArg0=0x%08x)",
                          reason, pc, ppc_proc_info, ppc_routine_flags,
                          ppc_routine_address, sp, stack_return,
                          m68k_get_reg(nullptr, M68K_REG_D0),
                          m68k_get_reg(nullptr, M68K_REG_D1),
                          m68k_get_reg(nullptr, M68K_REG_A0),
                          m68k_get_reg(nullptr, M68K_REG_A1), stack_argument);
            error = message;
            dump_callback_history();
          };
          if (!found_ppc_routine) {
            const u32 stack_argument =
                runtime.valid(sp, 8) ? runtime.r32(sp + 4) : 0;
            char message[448];
            std::snprintf(message, sizeof(message),
                          "68k callback cannot dispatch Mixed Mode ISA %u "
                          "(descriptor=0x%08x procInfo=0x%08x flags=0x%08x "
                          "routine=0x%08x SP=0x%08x return=0x%08x "
                          "D0=0x%08x D1=0x%08x A0=0x%08x A1=0x%08x "
                          "stackArg0=0x%08x)",
                          first_isa, pc, first_proc_info, first_routine_flags,
                          first_routine_address, sp, stack_return,
                          m68k_get_reg(nullptr, M68K_REG_D0),
                          m68k_get_reg(nullptr, M68K_REG_D1),
                          m68k_get_reg(nullptr, M68K_REG_A0),
                          m68k_get_reg(nullptr, M68K_REG_A1), stack_argument);
            error = message;
            dump_callback_history();
            return false;
          }
          if (ppc_proc_info != 0x000000c1) {
            report_ppc_failure("unsupported PPC callback procInfo");
            return false;
          }
          if (ppc_routine_flags & 1) {
            report_ppc_failure("relative routine descriptors are unsupported");
            return false;
          }
          if ((sp & 1) || !runtime.valid(sp, 8)) {
            report_ppc_failure("invalid C-stack callback argument");
            return false;
          }
          if (!memory.call_mixed_mode_ppc) {
            report_ppc_failure("no PPC callback bridge is available");
            return false;
          }
          const std::array<u32, 1> ppc_arguments{runtime.r32(sp + 4)};
          u32 ppc_result = 0;
          std::string ppc_error;
          if (!memory.call_mixed_mode_ppc(ppc_proc_info, ppc_routine_flags,
                                          ppc_routine_address, ppc_arguments,
                                          ppc_result, ppc_error)) {
            report_ppc_failure(ppc_error.empty() ? "PPC callback bridge failed"
                                                 : ppc_error.c_str());
            return false;
          }
          m68k_set_reg(M68K_REG_SP, sp + 4);
          m68k_set_reg(M68K_REG_PC, stack_return);
          continue;
        }
        if (routine_flags & 1) {
          error = "68k callback does not support relative Mixed Mode routine descriptors";
          return false;
        }
        if (routine_address == 0 || (routine_address & 1) ||
            !runtime.valid(routine_address, 2)) {
          error = "68k callback Mixed Mode descriptor has an invalid routine address";
          return false;
        }
        m68k_set_reg(M68K_REG_PC, routine_address);
        continue;
      }
      if (opcode == 0xa1ad) {
        if (!memory.gestalt) {
          error = "68k callback Gestalt has no environment bridge";
          return false;
        }
        u32 response = 0;
        const int gestalt_error = memory.gestalt(m68k_get_reg(nullptr, M68K_REG_D0), response);
        m68k_set_reg(M68K_REG_A0, response);
        m68k_set_reg(M68K_REG_D0, (u32)gestalt_error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        const u16 word = (u16)gestalt_error;
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (word == 0 ? 4u : (word & 0x8000 ? 8u : 0u)));
        if (!advance_trap()) {
          error = "68k callback Gestalt stub has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa746) {
        const u32 number = m68k_get_reg(nullptr, M68K_REG_D0);
        const u32 address = memory.get_trap_address
            ? memory.get_trap_address(number)
            : (0xff000000u | classic68k_toolbox_trap_opcode(number));
        m68k_set_reg(M68K_REG_A0, address);
        m68k_set_reg(M68K_REG_D0, 0);
        if (!advance_trap()) {
          error = "68k callback GetTrapAddress stub has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa11e || opcode == 0xa31e ||
          opcode == 0xa51e || opcode == 0xa71e) {
        u32 address = 0;
        const int trap_error = memory.new_pointer
            ? memory.new_pointer(m68k_get_reg(nullptr, M68K_REG_D0),
                                (opcode & 0x0200) != 0, (opcode & 0x0400) != 0, address)
            : -108;
        set_memory_error(trap_error);
        m68k_set_reg(M68K_REG_A0, address);
        m68k_set_reg(M68K_REG_D0, (u32)trap_error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (trap_error < 0 ? 8u : 4u));
        if (!advance_trap()) {
          error = "68k callback NewPtr stub has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa122 || opcode == 0xa322 ||
          opcode == 0xa522 || opcode == 0xa722) {
        if (!memory.new_handle) {
          error = "68k callback NewHandle has no handle-allocation bridge";
          return false;
        }
        u32 handle = 0;
        const int trap_error =
            memory.new_handle(m68k_get_reg(nullptr, M68K_REG_D0),
                              (opcode & 0x0200) != 0, (opcode & 0x0400) != 0, handle);
        set_memory_error(trap_error);
        m68k_set_reg(M68K_REG_A0, handle);
        m68k_set_reg(M68K_REG_D0, (u32)trap_error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (trap_error < 0 ? 8u : 4u));
        if (!advance_trap()) {
          error = "68k callback NewHandle stub has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa01f || opcode == 0xa021) {
        const int value = memory.pointer_operation
            ? memory.pointer_operation(m68k_get_reg(nullptr, M68K_REG_A0), opcode == 0xa01f)
            : -111;
        set_memory_error(value < 0 ? value : 0);
        m68k_set_reg(M68K_REG_D0, (u32)value);
        const u16 word = (u16)value;
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR,
                     (sr & ~0x0fu) | (word == 0 ? 4u : (word & 0x8000 ? 8u : 0u)));
        if (!advance_trap()) {
          error = "68k callback pointer-operation stub has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa033 || opcode == 0xa034) {
        const u32 task = m68k_get_reg(nullptr, M68K_REG_A0);
        const int task_error = runtime.vbl.operation(
            task, opcode == 0xa033);
        if (task_error == 0) {
          if (opcode == 0xa033 && memory.vbl_task_installed)
            memory.vbl_task_installed(task, m68k_get_reg(nullptr, M68K_REG_A4),
                                      m68k_get_reg(nullptr, M68K_REG_A5));
          else if (opcode == 0xa034 && memory.vbl_task_removed)
            memory.vbl_task_removed(task);
        }
        if (trace_vbl_callback)
          std::fprintf(stderr,
                       "Classix Sound: MixedMode 68k VBL trap=%04x task=0x%08x "
                       "result=%d\n",
                       opcode, m68k_get_reg(nullptr, M68K_REG_A0), task_error);
        m68k_set_reg(M68K_REG_D0, (u32)task_error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (task_error < 0 ? 8u : 4u));
        if (!advance_trap()) {
          error = "68k callback VBL stub has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa9a0) {
        if (!memory.get_resource) {
          error = "68k callback GetResource has no resource-manager bridge";
          return false;
        }
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 argument_size = 6;
        const u32 stack_prefix = trap_stub ? 4 : 0;
        if ((sp & 1) || !runtime.valid(sp, stack_prefix + argument_size + 4)) {
          error = "68k callback GetResource has an invalid stack";
          return false;
        }
        const u32 arguments_sp = sp + stack_prefix;
        const u16 id = runtime.r16(arguments_sp);
        const u32 type = runtime.r32(arguments_sp + 2);
        const u32 handle = memory.get_resource(type, id);
        const u32 result_sp = arguments_sp + argument_size;
        runtime.w32(result_sp, handle);
        if (runtime.valid(0xa60, 2))
          runtime.w16(0xa60, handle == 0 ? static_cast<u16>(-192) : 0);
        m68k_set_reg(M68K_REG_A0, handle);
        m68k_set_reg(M68K_REG_D0, handle);
        if (trap_stub) {
          const u32 return_pc = runtime.r32(sp);
          m68k_set_reg(M68K_REG_SP, result_sp);
          m68k_set_reg(M68K_REG_PC, return_pc);
        } else {
          m68k_set_reg(M68K_REG_SP, result_sp);
          m68k_set_reg(M68K_REG_PC, pc + 2);
        }
        continue;
      }
      if (opcode == 0xa992 || opcode == 0xa9a3) {
        const auto& operation = opcode == 0xa992 ? memory.detach_resource : memory.release_resource;
        const char* name = opcode == 0xa992 ? "DetachResource" : "ReleaseResource";
        if (!operation) {
          error = std::string("68k callback ") + name + " has no resource-manager bridge";
          return false;
        }
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 stack_prefix = trap_stub ? 4 : 0;
        if ((sp & 1) || !runtime.valid(sp, stack_prefix + 4)) {
          error = std::string("68k callback ") + name + " has an invalid stack";
          return false;
        }
        const int resource_error = operation(runtime.r32(sp + stack_prefix));
        if (runtime.valid(0xa60, 2)) runtime.w16(0xa60, (u16)resource_error);
        if (!advance_trap()) {
          error = std::string("68k callback ") + name + " stub has an invalid return address";
          return false;
        }
        m68k_set_reg(M68K_REG_SP, sp + stack_prefix + 4);
        continue;
      }
      if (opcode == 0xa029 || opcode == 0xa02a ||
          opcode == 0xa04a || opcode == 0xa064 || opcode == 0xa025) {
        // Classix allocations are neither purged nor relocated.
        const u32 handle = m68k_get_reg(nullptr, M68K_REG_A0);
        const u32 data = handle && !(handle & 1) && runtime.valid(handle, 4)
            ? runtime.r32(handle) : 0;
        int value = !handle ? -109 : (data && runtime.valid(data, 1) ? 0 : -111);
        if (opcode == 0xa025 && handle && !(handle & 1) && runtime.valid(handle, 4))
          value = 0;
        if (opcode == 0xa025 && value == 0) {
          if (!memory.handle_size) {
            error = "68k callback GetHandleSize has no handle-size bridge";
            return false;
          }
          value = memory.handle_size(data);
        }
        set_memory_error(value < 0 ? value : 0);
        m68k_set_reg(M68K_REG_D0, (u32)value);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (value < 0 ? 8u : value == 0 ? 4u : 0u));
        if (!advance_trap()) {
          error = "68k callback handle-state stub has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa055) {
        // Mixed Mode shares the PowerPC guest's full 32-bit address space.
        if (!advance_trap()) {
          error = "68k callback StripAddress stub has an invalid return address";
          return false;
        }
        continue;
      }
      if (opcode == 0xa128 || opcode == 0xa023) {
        const u32 address = m68k_get_reg(nullptr, M68K_REG_A0);
        int handle_error;
        if (opcode == 0xa128) {
          if (!memory.recover_handle) {
            error = "68k callback RecoverHandle has no handle bridge";
            return false;
          }
          const u32 handle = memory.recover_handle(address);
          m68k_set_reg(M68K_REG_A0, handle);
          handle_error = handle ? 0 : -111;
        } else {
          if (!memory.dispose_handle) {
            error = "68k callback DisposeHandle has no handle bridge";
            return false;
          }
          handle_error = memory.dispose_handle(address);
        }
        set_memory_error(handle_error);
        m68k_set_reg(M68K_REG_D0, (u32)handle_error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (handle_error < 0 ? 8u : 4u));
        if (!advance_trap()) {
          error = "68k callback handle-operation stub has an invalid return address";
          return false;
        }
        continue;
      }
      char message[448];
      const u32 d0 = m68k_get_reg(nullptr, M68K_REG_D0);
      const u32 d1 = m68k_get_reg(nullptr, M68K_REG_D1);
      const u32 d2 = m68k_get_reg(nullptr, M68K_REG_D2);
      const u32 a0 = m68k_get_reg(nullptr, M68K_REG_A0);
      const u32 a1 = m68k_get_reg(nullptr, M68K_REG_A1);
      const u32 a4 = m68k_get_reg(nullptr, M68K_REG_A4);
      const u32 a5 = m68k_get_reg(nullptr, M68K_REG_A5);
      const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
      const u32 trap_vector_address = 0x0a00 + (opcode & 0x03ff) * 4;
      const u32 trap_vector = runtime.valid(trap_vector_address, 4)
          ? runtime.r32(trap_vector_address) : 0;
      const u16 previous2 = pc >= 4 && runtime.valid(pc - 4, 2)
          ? runtime.r16(pc - 4) : 0;
      const u16 previous = pc >= 2 && runtime.valid(pc - 2, 2)
          ? runtime.r16(pc - 2) : 0;
      const u16 next = pc <= UINT32_MAX - 4 && runtime.valid(pc + 2, 2)
          ? runtime.r16(pc + 2) : 0;
      std::snprintf(message, sizeof(message),
                    "68k callback requires unsupported Classic trap 0x%04x at "
                    "PC 0x%08x (code=%04x %04x %04x %04x; "
                    "vector[0x%08x]=0x%08x D0=%08x D1=%08x D2=%08x "
                    "A0=%08x A1=%08x A4=%08x A5=%08x SP=%08x)",
                    opcode, pc, previous2, previous, opcode, next,
                    trap_vector_address, trap_vector, d0, d1, d2, a0, a1, a4, a5, sp);
      error = message;
      dump_callback_history();
      return false;
    }
    m68k_execute(1);
    if (runtime.fault) {
      char message[256];
      const u32 queue_head = runtime.valid(0x162, 4) ? runtime.r32(0x162) : 0;
      const u32 queue_tail = runtime.valid(0x166, 4) ? runtime.r32(0x166) : 0;
      std::snprintf(message, sizeof(message),
                    "68k callback accessed unmapped guest memory at 0x%08x "
                    "(PC 0x%08x, A2=0x%08x, VBL queue=0x%08x/0x%08x)",
                    runtime.fault_address, m68k_get_reg(nullptr, M68K_REG_PC),
                    m68k_get_reg(nullptr, M68K_REG_A2),
                    queue_head, queue_tail);
      error = message;
      dump_callback_history();
      return false;
    }
  }
  error = "68k callback instruction limit reached";
  dump_callback_history();
  return false;
}
}  // namespace

bool run_classic68k_callback(uint32_t procedure, uint32_t stack_top,
                             std::span<const uint32_t> arguments,
                             const Classic68kMemory& memory, uint32_t& result,
                             std::string& error, uint32_t initial_a0,
                             uint32_t initial_a4, uint32_t initial_a5) {
  return run_callback(procedure, stack_top, arguments, memory, result, error,
                      initial_a0, initial_a4, initial_a5, nullptr);
}

bool run_classic68k_listdef(uint32_t procedure, uint32_t stack_top,
                            const Classic68kListDefCall& call,
                            const Classic68kMemory& memory, std::string& error) {
  uint32_t ignored = 0;
  return run_callback(procedure, stack_top, {}, memory, ignored, error,
                      0, 0, 0, nullptr, {}, &call);
}

bool run_classic68k_wdef_hit(uint32_t procedure, uint32_t stack_top,
                            const Classic68kMemory& memory, uint16_t variant,
                            uint32_t window, uint32_t point, int16_t origin_h,
                            int16_t origin_v, uint32_t& result, std::string& error) {
  const WDefCall hit{window, point, variant, 1, origin_h, origin_v, {}};
  return run_callback(procedure, stack_top, {}, memory, result, error, 0, 0, 0, &hit);
}

bool run_classic68k_wdef_shape(uint32_t procedure, uint32_t stack_top,
                              const Classic68kMemory& memory, uint16_t variant,
                              uint32_t window, int16_t origin_h, int16_t origin_v,
                              std::span<const Classic68kWDefRegion> regions,
                              std::string& error) {
  const WDefCall shape{window, 0, variant, 2, origin_h, origin_v, regions};
  uint32_t ignored;
  return run_callback(procedure, stack_top, {}, memory, ignored, error, 0, 0, 0, &shape);
}

bool run_classic68k_wdef_draw(uint32_t procedure, uint32_t stack_top,
                             const Classic68kMemory& memory, uint16_t variant,
                             uint32_t window, const Classic68kWDefCanvas& canvas,
                             std::string& error) {
  const int width = canvas.right - canvas.left, height = canvas.bottom - canvas.top;
  if (width <= 0 || height <= 0 || uint32_t(width) > canvas.stride ||
      uint64_t(canvas.stride) * height > canvas.pixels.size()) {
    error = "invalid WDEF drawing canvas";
    return false;
  }
  const WDefCall draw{window, 0, variant, 0, 0, 0, {}, &canvas};
  uint32_t ignored;
  return run_callback(procedure, stack_top, {}, memory, ignored, error, 0, 0, 0, &draw);
}

bool run_classic68k_vbl_tick(const Classic68kMemory& memory, std::string& error) {
  static const std::vector<ClassicResource> no_resources;
  Runtime runtime{-1, no_resources, nullptr, nullptr};
  runtime.external_valid = memory.valid;
  runtime.external_read = memory.read;
  runtime.external_write = memory.write;
  if (!runtime.vbl.sync_queue()) {
    error = "invalid 68k VBL queue";
    return false;
  }
  runtime.w32(0x16a, runtime.r32(0x16a) + 1);

  for (u32 task : runtime.vbl.tasks()) {
    if (task == kVBLSystemTask) continue;
    const int16_t count = (int16_t)runtime.r16(task + 10);
    if (count > 0) {
      runtime.w16(task + 10, (u16)(count - 1));
      if (count == 1) runtime.vbl.pending().push_back(task);
    }
  }

  while (!runtime.vbl.pending().empty()) {
    const u32 task = runtime.vbl.pending().front();
    runtime.vbl.pending().erase(runtime.vbl.pending().begin());
    if (!memory.new_pointer || !memory.pointer_operation) {
      error = "68k VBL callback has no guest stack allocator";
      return false;
    }
    u32 stack = 0;
    const int allocation_error = memory.new_pointer(256, true, false, stack);
    if (allocation_error < 0 || stack > UINT32_MAX - 256) {
      error = "cannot allocate 68k VBL callback stack";
      return false;
    }

    u32 a4 = 0, a5 = 0;
    if (memory.vbl_task_context) memory.vbl_task_context(task, a4, a5);
    const u32 procedure = runtime.r32(task + 6);
    const unsigned trace_index = g_vbl_trace_count.fetch_add(1);
    const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
    const bool trace_enabled = !trace || std::strcmp(trace, "0") != 0;
    const bool trace_callback = trace_enabled && trace_index < 8;
    const bool trace_mdrv_buffer =
        trace_enabled && (trace_index < 8 || trace_index % 60 == 59);
    if (trace_callback)
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k scheduled VBL task=0x%08x "
                   "proc=0x%08x count=0 a4=0x%08x a5=0x%08x\n",
                   task, procedure, a4, a5);
    const std::span<const u32> no_arguments;
    u32 result = 0;
    const bool callback_succeeded =
        run_classic68k_callback(procedure, stack + 256, no_arguments, memory,
                                result, error, task, a4, a5);
    const int dispose_error = memory.pointer_operation(stack, true);
    if (!callback_succeeded) return false;
    if (dispose_error < 0) {
      error = "cannot dispose 68k VBL callback stack";
      return false;
    }
    if (!runtime.vbl.sync_queue()) {
      error = "68k VBL callback left an invalid queue";
      return false;
    }
    if (std::find(runtime.vbl.tasks().begin(), runtime.vbl.tasks().end(), task) ==
        runtime.vbl.tasks().end()) continue;
    const int16_t count = (int16_t)runtime.r16(task + 10);
    if (count == 0 && runtime.vbl.operation(task, false) != 0) {
      error = "cannot remove completed 68k VBL task";
      return false;
    }
    if (trace_callback)
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k scheduled VBL return "
                   "task=0x%08x count=%d linked=%d\n",
                   task, count, count != 0);
    constexpr u32 kMdrvWorkAreaOffset = 0x1710;
    constexpr u32 kMdrvWorkAreaSize = 750;
    if (trace_mdrv_buffer && a4 <= UINT32_MAX - kMdrvWorkAreaOffset &&
        memory.valid(a4 + kMdrvWorkAreaOffset, kMdrvWorkAreaSize)) {
      const u32 buffer = a4 + kMdrvWorkAreaOffset;
      u16 minimum = UINT16_MAX;
      u16 maximum = 0;
      u16 first[8]{};
      for (u32 word = 0; word < kMdrvWorkAreaSize / 2; ++word) {
        const u32 address = buffer + word * 2;
        const u16 value = (u16(memory.read(address)) << 8) | memory.read(address + 1);
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
        if (word < std::size(first)) first[word] = value;
      }
      std::fprintf(stderr,
                   "Classix Sound: MixedMode 68k MDRV work area "
                   "address=0x%08x bytes=%u words=%u range=0x%04x..0x%04x "
                   "first=%04x,%04x,%04x,%04x,%04x,%04x,%04x,%04x\n",
                   buffer, kMdrvWorkAreaSize, kMdrvWorkAreaSize / 2, minimum,
                   maximum, first[0], first[1], first[2], first[3], first[4],
                   first[5], first[6], first[7]);
      constexpr u32 kMdrvStateOffset = 0x13d4;
      constexpr u32 kMdrvStateSize = 12;
      constexpr u32 kMdrvConstantOffset = 0x006a;
      constexpr u32 kMdrvPointerOffset = 0x3970;
      if (a4 <= UINT32_MAX - kMdrvStateOffset - kMdrvStateSize &&
          a4 <= UINT32_MAX - kMdrvConstantOffset &&
          a4 <= UINT32_MAX - kMdrvPointerOffset &&
          memory.valid(a4 + kMdrvStateOffset, kMdrvStateSize) &&
          memory.valid(a4 + kMdrvConstantOffset, 2) &&
          memory.valid(a4 + kMdrvPointerOffset, 4)) {
        const auto read_word = [&memory](u32 address) {
          return (u16(memory.read(address)) << 8) | memory.read(address + 1);
        };
        const u32 data_pointer =
            (u32(memory.read(a4 + kMdrvPointerOffset)) << 24) |
            (u32(memory.read(a4 + kMdrvPointerOffset + 1)) << 16) |
            (u32(memory.read(a4 + kMdrvPointerOffset + 2)) << 8) |
            memory.read(a4 + kMdrvPointerOffset + 3);
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k MDRV state "
                     "address=0x%08x +006a=%04x +13d4=%04x +13d6=%04x "
                     "+13d8=%04x +13da=%04x +13dc=%04x +13de=%04x "
                     "+3970=%08x\n",
                     a4, read_word(a4 + kMdrvConstantOffset),
                     read_word(a4 + kMdrvStateOffset),
                     read_word(a4 + kMdrvStateOffset + 2),
                     read_word(a4 + kMdrvStateOffset + 4),
                     read_word(a4 + kMdrvStateOffset + 6),
                     read_word(a4 + kMdrvStateOffset + 8),
                     read_word(a4 + kMdrvStateOffset + 10), data_pointer);
        if (memory.valid(data_pointer, 16)) {
          std::fprintf(stderr,
                       "Classix Sound: MixedMode 68k MDRV data target "
                       "address=0x%08x bytes=",
                       data_pointer);
          for (u32 byte = 0; byte < 16; ++byte)
            std::fprintf(stderr, "%s%02x", byte == 0 ? "" : ",",
                         memory.read(data_pointer + byte));
          std::fprintf(stderr, "\n");
        } else {
          std::fprintf(stderr,
                       "Classix Sound: MixedMode 68k MDRV data target "
                       "address=0x%08x unavailable\n",
                       data_pointer);
        }
      } else {
        std::fprintf(stderr,
                     "Classix Sound: MixedMode 68k MDRV state "
                     "address=0x%08x unavailable\n",
                     a4);
      }
    }

  }
  error.clear();
  return true;
}

int run_classic68k(int fork, const std::vector<ClassicResource>& resources,
                   uint64_t max_instructions, bool trace, ClassicQuickDraw* quickdraw,
                   ClassicFileSystem* filesystem, const ClassicSoundBaseOutput& sound_output,
                   ClassicIntegratedPresentation* integrated,
                   const ClassicSoundManagerOutput& sound_manager_output,
                   const ClassicDoubleBufferOutput& double_buffer_output,
                   const classic_sound::InputFactory& sound_input_factory,
                   const classic_sound::InputDialog& sound_recording_dialog) {
  Runtime runtime{fork, resources, quickdraw, filesystem, integrated};
  runtime.sound_manager_output = &sound_manager_output;
  runtime.double_buffer_output = &double_buffer_output;
  runtime.memory.resize(kMemorySize);
  ClassicSoundInput sound_input(runtime.memory, sound_input_factory);
  if (runtime.screen_width < 640 || runtime.screen_height < 480 ||
      runtime.screen_width > 4096 || runtime.screen_height > 4096 ||
      runtime.screen_width % 8) {
    std::fprintf(stderr, "cocaine: unsupported Classic display dimensions %ux%u\n",
                 runtime.screen_width, runtime.screen_height);
    return 126;
  }
  const ClassicResource* zero = runtime.find(kCodeType, 0);
  if (!zero || (zero->attributes & 1) || zero->size < 24 || zero->size > kCodeLimit - kCodeStart ||
      !runtime.read_resource(*zero, kCodeStart)) {
    std::fprintf(stderr, "cocaine: cannot load 68k CODE 0\n");
    return 126;
  }
  const u32 above = runtime.r32(kCodeStart), below = runtime.r32(kCodeStart + 4);
  const u32 jump_size = runtime.r32(kCodeStart + 8), jump_offset = runtime.r32(kCodeStart + 12);
  if (below > kA5 - 0x10000 || above > kCodeStart - kA5 || jump_offset > 0x7fff || jump_offset > above ||
      jump_size < 8 || jump_size % 8 || jump_size > above - jump_offset ||
      jump_size > zero->size - 16) {
    std::fprintf(stderr, "cocaine: invalid 68k CODE 0 A5 world or jump table\n");
    return 126;
  }
  runtime.jump_start = kA5 + jump_offset;
  runtime.jump_size = jump_size;
  runtime.a5_start = kA5 - below;
  runtime.a5_end = kA5 + above;
  memcpy(runtime.memory.data() + runtime.jump_start, runtime.memory.data() + kCodeStart + 16, jump_size);
  if (runtime.screen_width != 640 || runtime.screen_height != 480) {
    const u32 mono_size = (runtime.screen_row_bytes * runtime.screen_height + 3u) & ~3u;
    const u32 color_size = runtime.screen_width * runtime.screen_height;
    if (mono_size + color_size > kCodeLimit - runtime.next_code) {
      std::fprintf(stderr, "cocaine: Classic display framebuffers exceed the 24-bit address space\n");
      return 126;
    }
    // Larger framebuffers must not consume the application heap or overlap SoundBase.
    runtime.screen_base = runtime.next_code;
    runtime.color_pixels = runtime.screen_base + mono_size;
    runtime.next_code += mono_size + color_size;
    std::fill_n(runtime.memory.begin() + runtime.screen_base, mono_size + color_size, 0);
  }
  runtime.w32(0, kStackTop);
  runtime.w32(4, runtime.jump_start + 2);
  runtime.w32(0x904, kA5);
  runtime.w32(0x908, kA5 - below);
  runtime.w32(0x130, runtime.application_limit);
  runtime.w16(0x900, kApplicationResourceFile);
  runtime.w16(0xa5a, kApplicationResourceFile);
  runtime.w16(0x934, (u16)jump_offset);
  runtime.w32(0xa34, 0xaa55aa55);
  runtime.w32(0xa38, 0xaa55aa55);
  runtime.memory[0xa5e] = 1;
  runtime.memory[0x8f2] = 0xff;
  runtime.memory[0x8f3] = 0xff;
  runtime.memory[0xcb2] = 1;
  runtime.memory[0x172] = 0x80;
  runtime.memory[0x260] = 7;
  runtime.w32(0x266, kSoundBuffer);
  for (u32 i = 0; i < kSoundBufferAllocationSize; i += 2)
    runtime.memory[kSoundBuffer + i] = 0x80;
  for (size_t i = 0; i < runtime.toolbox_traps.size(); ++i)
    runtime.toolbox_traps[i] = trap_address((u32)i, true, quickdraw != nullptr);
  for (size_t i = 0; i < sizeof(kTrapEntries) / sizeof(kTrapEntries[0]); ++i) {
    runtime.w16(kTrapStubs + 4 * (u32)i, kTrapEntries[i].opcode);
    runtime.w16(kTrapStubs + 4 * (u32)i + 2, 0x4e75);
  }
  runtime.w16(kUnsupportedCallback, 0xafff);
  runtime.w16(kVBLReturn, 0xafff);
  runtime.w16(kFileCompletionReturn, 0xafff);
  runtime.w16(kSoundCallbackReturn, 0xafff);
  runtime.w16(kAlertSoundReturn, 0xafff);
  runtime.w16(kDragCallbackReturn, 0xafff);
  runtime.w16(kDialogReturn, 0xafff);
  const u16 grow_zone_thunk[] = {
    0x202f, 4, 0x598f, 0x2f00, 0x4e90, 0x201f, 0x4e75
  };
  for (size_t i = 0; i < std::size(grow_zone_thunk); ++i)
    runtime.w16(kGrowZoneCall + 2 * (u32)i, grow_zone_thunk[i]);
  const u16 file_filter_thunk[] = {
    0x206f, 4, 0x554f, 0x2f2f, 10, 0x4e90, 0x7000, 0x101f, 0x4e75
  };
  for (size_t i = 0; i < std::size(file_filter_thunk); ++i)
    runtime.w16(kFileFilterCall + 2 * (u32)i, file_filter_thunk[i]);
  runtime.vbl.initialize_system_task();
  // Real Mac OS fills its exception vector table (0x08-0xFF) with handler
  // addresses, never zero. Some programs depend on that by accident: Widget
  // Workshop calls its "sound enabled" check on a nil object, which reads the
  // byte at address 0x27 (the low byte of the trace vector), and nonzero
  // means sound is on. Point every vector at a stub whose address has a
  // nonzero low byte. Running the stub (a real CPU exception that nothing
  // handles) reports an unsupported trap and stops, as a jump to address 0
  // would have, so failures stay visible.
  runtime.w16(kExceptionStub, 0xafff);
  for (u32 vector = 0x08; vector < 0x100; vector += 4)
    if (!runtime.r32(vector)) runtime.w32(vector, kExceptionStub);
  active = &runtime;
  m68k_init();
  m68k_set_cpu_type(M68K_CPU_TYPE_68020);
  m68k_pulse_reset();
  m68k_execute(1);  // Consume reset cycles without executing the first guest instruction.
  m68k_set_reg(M68K_REG_SR, 0x2000);
  m68k_set_reg(M68K_REG_A5, kA5);
  m68k_set_reg(M68K_REG_SP, kStackTop - 4);
  runtime.w32(kStackTop - 4, kReturn);
  runtime.grow_zone_callback = [&runtime](u32 needed, u32 sp, u32& freed) {
    const u32 procedure = runtime.grow_zone_proc;
    if ((procedure & 1) || procedure < 0x1000 || !runtime.valid(procedure, 2) ||
        (sp & 1) || sp < 20 || !runtime.valid(sp - 20, 20)) {
      std::fprintf(stderr, "cocaine: invalid 68k grow-zone callback or stack\n");
      return false;
    }
    Classic68kMemory bridge;
    bridge.valid = [&runtime](u32 address, u32 size) { return runtime.valid(address, size); };
    bridge.read = [&runtime](u32 address) { return runtime.r8(address); };
    bridge.write = [&runtime](u32 address, u8 value) { runtime.w8(address, value); };
    bridge.pointer_operation = [&runtime](u32 address, bool dispose) {
      return runtime.pointer_operation(address, dispose);
    };
    bridge.dispose_handle = [&runtime](u32 handle) {
      return runtime.dispose_managed_handle(handle);
    };
    bridge.recover_handle = [&runtime](u32 address) { return runtime.recover_handle(address); };
    bridge.handle_size = [&runtime](u32 data) {
      return runtime.handle_size(runtime.recover_handle(data));
    };
    bridge.get_trap_address = [](u32 number) {
      const u32 address = trap_address(number, (number & 0x0800) != 0);
      return 0xff000000u | kTrapEntries[(address - kTrapStubs) / 4].opcode;
    };
    bridge.toolbox_trap = [&runtime](u16 op, u32&, u32& d0, u32 a0, std::string&) {
      int error;
      if (op == 0xa029 || op == 0xa02a || op == 0xa049 || op == 0xa04a ||
          op == 0xa069 || op == 0xa06a) {
        u8 flags = 0;
        error = runtime.handle_state(a0, op, (u8)d0, flags);
        d0 = op == 0xa069 && !error ? (u32)(int32_t)(int8_t)flags : (u32)error;
      } else if (op == 0xa02b) {
        error = runtime.empty_handle(a0);
        d0 = (u32)error;
      } else if (op == 0xa04b) {
        if (!runtime.set_grow_zone(a0)) return false;
        error = 0;
        d0 = 0;
      } else return false;
      runtime.w16(0x220, (u16)error);
      return true;
    };
    std::vector<u64> context((m68k_context_size() + sizeof(u64) - 1) / sizeof(u64));
    m68k_get_context(context.data());
    const u32 a4 = m68k_get_reg(nullptr, M68K_REG_A4);
    const u32 a5 = m68k_get_reg(nullptr, M68K_REG_A5);
    Runtime* previous = active;
    active = nullptr;
    std::string error;
    const std::array<u32, 1> arguments{needed};
    const bool ok = run_callback(kGrowZoneCall, sp, arguments, bridge, freed, error,
                                 procedure, a4, a5, nullptr);
    active = previous;
    m68k_set_context(context.data());
    if (!ok) std::fprintf(stderr, "cocaine: 68k grow-zone callback failed: %s\n", error.c_str());
    return ok;
  };
  runtime.standard_file_filter = [&runtime](u32 procedure, u32 sp,
      const std::vector<u8>& block, const std::vector<u8>& name, bool& excluded) {
    if (sp < 1024 || !runtime.valid(sp - 1024, 1024) ||
        block.size() != 108 || name.empty() || name[0] > 63 ||
        name.size() < 1u + name[0]) {
      std::fprintf(stderr, "cocaine: invalid 68k Standard File filter workspace\n");
      return false;
    }
    const u32 pb = sp - 384;
    for (size_t i = 0; i < block.size(); ++i) runtime.w8(pb + i, block[i]);
    for (size_t i = 0; i <= name[0]; ++i) runtime.w8(pb + 108 + i, name[i]);
    runtime.w32(pb + 18, pb + 108);
    Classic68kMemory bridge;
    bridge.valid = [&runtime](u32 address, u32 size) { return runtime.valid(address, size); };
    bridge.read = [&runtime](u32 address) { return runtime.r8(address); };
    bridge.write = [&runtime](u32 address, u8 value) { runtime.w8(address, value); };
    bridge.pointer_operation = [&runtime](u32 address, bool dispose) {
      return runtime.pointer_operation(address, dispose);
    };
    bridge.dispose_handle = [&runtime](u32 handle) { return runtime.dispose_managed_handle(handle); };
    bridge.recover_handle = [&runtime](u32 address) { return runtime.recover_handle(address); };
    bridge.handle_size = [&runtime](u32 data) {
      return runtime.handle_size(runtime.recover_handle(data));
    };
    std::vector<u64> context((m68k_context_size() + sizeof(u64) - 1) / sizeof(u64));
    m68k_get_context(context.data());
    const u32 a4 = m68k_get_reg(nullptr, M68K_REG_A4);
    const u32 a5 = m68k_get_reg(nullptr, M68K_REG_A5);
    Runtime* previous = active;
    active = nullptr;
    const std::array<u32, 2> arguments{procedure, pb};
    u32 result = 0;
    std::string error;
    const bool ok = run_callback(kFileFilterCall, pb, arguments, bridge, result, error,
                                 0, a4, a5, nullptr);
    active = previous;
    m68k_set_context(context.data());
    if (!ok) {
      std::fprintf(stderr, "cocaine: 68k Standard File filter failed: %s\n", error.c_str());
      return false;
    }
    excluded = (u8)result != 0;
    return true;
  };
  const u64 limit = max_instructions;
  int result = 126;
  bool presentation_failed = false;
  bool vbl_running = false;
  bool waiting_for_event = false;
  bool delaying = false;
  bool polling_ticks = false;
  u32 tick_poll_sp = 0;
  std::chrono::steady_clock::time_point tick_poll_deadline;
  std::unordered_map<u32, std::pair<u32, std::chrono::steady_clock::time_point>> tick_polls;
  std::chrono::steady_clock::time_point delay_deadline;
  u32 wait_sp = 0, wait_dest = 0, wait_mouse_region = 0;
  u16 wait_mask = 0;
  std::chrono::steady_clock::time_point wait_deadline;
  u32 vbl_current = 0, vbl_saved_pc = 0, vbl_saved_sr = 0;
  std::array<u32, 16> vbl_saved_registers{};
  // Asynchronous File Manager calls run synchronously; their completion
  // routines run afterwards, like a VBL task, with the caller's registers kept.
  std::deque<u32> file_completions;
  bool file_completion_running = false;
  std::array<u32, 16> file_saved_registers{};
  u32 file_saved_pc = 0;
  bool sound_callback_running = false;
  bool input_callback_running = false;
  std::array<u32, 16> sound_saved_registers{};
  std::array<u32, 16> drag_saved_registers{};
  u32 drag_saved_pc = 0, drag_saved_sr = 0;
  bool drag_callback_running = false;
  u32 sound_saved_pc = 0, sound_saved_sr = 0;
  u32 double_callback_channel = 0;
  unsigned double_callback_index = 0;
  bool double_callback_last = false;
  std::shared_ptr<ClassicDoubleBufferPlayback> double_callback_playback;
  struct AlertSoundFrame {
    Runtime::AlertPlan plan;
    std::array<u32, 16> registers;
    u32 sr, sp, return_pc;
  };
  std::vector<AlertSoundFrame> alert_sound_frames;
  struct DialogFrame {
    std::array<u32, 16> registers{};
    u32 sr = 0, sp = 0, return_pc = 0, window = 0, port = 0, device = 0, pop = 0;
    u32 filter = 0, output = 0;
    std::vector<std::pair<u32, int16_t>> callbacks;
    size_t next = 0;
    int16_t selected = 0;
    bool modal = false, filtering = false, redraw = false, updating = false, alert = false;
  };
  std::vector<DialogFrame> dialog_frames;
  auto continue_dialog = [&]() {
    DialogFrame& frame = dialog_frames.back();
    const u32 sp = frame.sp;
    for (;;) {
      if (frame.redraw) {
        frame.redraw = false;
        runtime.w32(sp - 64, frame.window);
        if (!runtime.window_update(sp - 64, true)) return false;
        m68k_set_reg(M68K_REG_SP, sp);
        frame.updating = true;
        frame.callbacks.clear();
        frame.next = 0;
        std::vector<ClassicIntegratedAlertItem> items;
        if (!runtime.dialog_items(frame.window, items, frame.callbacks) ||
            !runtime.integrated->draw_dialog(frame.window, items)) return false;
      }
      if (frame.next < frame.callbacks.size()) {
        const auto [procedure, item] = frame.callbacks[frame.next++];
        runtime.w32(sp - 4, frame.window);
        runtime.w16(sp - 6, (u16)item);
        runtime.w32(sp - 10, kDialogReturn);
        m68k_set_reg(M68K_REG_SP, sp - 10);
        m68k_set_reg(M68K_REG_PC, procedure);
        return true;
      }
      if (frame.updating) {
        runtime.w32(sp - 64, frame.window);
        if (!runtime.window_update(sp - 64, false)) return false;
        m68k_set_reg(M68K_REG_SP, sp);
        frame.updating = false;
      }
      if (!runtime.synchronize_integrated()) return false;
      if (frame.modal) {
        ClassicInputEvent event;
        classic_region::Region update;
        if (!runtime.read_region(runtime.r32(frame.window + 122), update)) return false;
        if (!update.bands().empty()) {
          event.what = 6;
          event.message = frame.window;
          event.modifiers = 0x0080;
          if (!frame.filter) {
            frame.redraw = true;
            continue;
          }
        } else if (!runtime.modal_dialog(frame.window, sp, frame.selected, event)) return false;
        if (frame.filter) {
          runtime.w16(sp - 56, event.what);
          runtime.w32(sp - 54, event.message);
          runtime.w32(sp - 50, event.when ? event.when : runtime.r32(0x16a));
          runtime.w16(sp - 46, (u16)event.v);
          runtime.w16(sp - 44, (u16)event.h);
          runtime.w16(sp - 42, event.modifiers);
          runtime.w16(sp - 36, 0);
          // Keep the EventRecord and item hit above the filter's growing stack.
          runtime.w16(sp - 66, 0);
          runtime.w32(sp - 70, frame.window);
          runtime.w32(sp - 74, sp - 56);
          runtime.w32(sp - 78, sp - 36);
          runtime.w32(sp - 82, kDialogReturn);
          frame.filtering = true;
          m68k_set_reg(M68K_REG_SP, sp - 82);
          m68k_set_reg(M68K_REG_PC, frame.filter);
          return true;
        }
        runtime.w16(frame.output, (u16)frame.selected);
      }
      if (frame.alert) {
        runtime.w32(sp - 64, frame.window);
        if (!runtime.dispose_dialog(sp - 64)) {
          std::fprintf(stderr, "cocaine: cannot dispose filtered 68k alert dialog\n");
          return false;
        }
        runtime.w16(0xa60, 0);
      }
      runtime.w32(runtime.graf_global, frame.port);
      runtime.current_device = frame.device;
      m68k_set_reg(M68K_REG_SP, sp + frame.pop);
      m68k_set_reg(M68K_REG_PC, frame.return_pc);
      dialog_frames.pop_back();
      return true;
    }
  };
  auto complete_alert = [&](u32 sp, Runtime::AlertPlan& plan, u32 return_pc) {
    DialogFrame frame;
    frame.sp = sp; frame.pop = 6; frame.return_pc = return_pc;
    frame.port = runtime.r32(runtime.graf_global); frame.device = runtime.current_device;
    frame.filter = plan.filter; frame.output = sp + 6;
    frame.modal = frame.alert = true;
    frame.sr = m68k_get_reg(nullptr, M68K_REG_SR);
    for (size_t reg = 0; reg < frame.registers.size(); ++reg)
      frame.registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
    if (!runtime.finish_alert(sp, plan, trace, frame.window)) return false;
    if (!frame.window) {
      m68k_set_reg(M68K_REG_SP, sp + 6);
      m68k_set_reg(M68K_REG_PC, return_pc);
      return true;
    }
    runtime.w32(runtime.graf_global, frame.window);
    runtime.current_device = runtime.color_device;
    dialog_frames.push_back(std::move(frame));
    return continue_dialog();
  };
  if (integrated && !runtime.synchronize_integrated()) return 126;
  runtime.next_integrated_sync = std::chrono::steady_clock::now() +
                                 std::chrono::milliseconds(16);
  bool idle_service_failed = false;
  if (integrated) {
    Classic68kMemory callback_memory;
    callback_memory.valid = [&runtime](u32 address, u32 size) {
      return runtime.valid(address, size);
    };
    callback_memory.read = [&runtime](u32 address) { return runtime.r8(address); };
    callback_memory.write = [&runtime](u32 address, u8 value) {
      runtime.w8(address, value);
    };
    callback_memory.new_pointer =
        [&runtime](u32 size, bool clear, bool system, u32& address) {
          return runtime.new_pointer(size, m68k_get_reg(nullptr, M68K_REG_SP),
                                     clear, system, address);
        };
    callback_memory.new_handle =
        [&runtime](u32 size, bool clear, bool system, u32& handle) {
          return runtime.new_handle(size, m68k_get_reg(nullptr, M68K_REG_SP),
                                    clear, handle, system);
        };
    callback_memory.pointer_operation = [&runtime](u32 address, bool dispose) {
      return runtime.pointer_operation(address, dispose);
    };
    callback_memory.get_trap_address = [](u32 number) {
      return 0xff000000u | classic68k_toolbox_trap_opcode(number);
    };
    callback_memory.window_manager_port = [&runtime] { return runtime.window_port; };
    callback_memory.color_window_manager_port = [&runtime] {
      return runtime.init_color_window_port(m68k_get_reg(nullptr, M68K_REG_SP))
          ? runtime.window_color_port : 0u;
    };
    callback_memory.main_graphics_device = [&runtime] {
      return runtime.init_color(m68k_get_reg(nullptr, M68K_REG_SP)) &&
                     runtime.valid_color_device()
          ? runtime.color_device : 0u;
    };
    callback_memory.get_resource = [&runtime](u32 type, u16 id) {
      const ClassicResource* resource = runtime.find(type, id, true);
      u32 handle = 0;
      if (resource && runtime.get_resource(*resource, handle)) return handle;
      return 0u;
    };
    callback_memory.detach_resource = [&runtime](u32 handle) {
      return runtime.detach_resource(handle) ? 0 : -194;
    };
    callback_memory.release_resource = [&runtime](u32 handle) {
      return runtime.release_resource(handle) ? (int16_t)runtime.r16(0xa60) : -194;
    };
    callback_memory.handle_size = [&runtime](u32 handle) {
      return runtime.handle_size(handle);
    };
    callback_memory.recover_handle = [&runtime](u32 address) {
      return runtime.recover_handle(address);
    };
    callback_memory.dispose_handle = [&runtime](u32 handle) {
      return runtime.dispose_managed_handle(handle);
    };
    auto service_idle = [&, callback_memory, idle_service_running = false]() mutable {
      if (idle_service_failed || idle_service_running || vbl_running ||
          (m68k_get_reg(nullptr, M68K_REG_SR) & 0x0700) != 0)
        return;
      idle_service_running = true;
      sound_input.poll();
      struct IdleServiceGuard {
        bool& running;
        ~IdleServiceGuard() { running = false; }
      } idle_service_guard{idle_service_running};
      if (!runtime.process_integrated_geometry_requests()) {
        idle_service_failed = true;
        return;
      }
      const auto now = std::chrono::steady_clock::now();
      if (runtime.vbl.pending().empty() && now >= runtime.next_vbl) {
        if (!runtime.vbl.sync_queue()) {
          idle_service_failed = true;
          return;
        }
        runtime.next_vbl += std::chrono::nanoseconds(16666667);
        const auto elapsed = now - runtime.started;
        runtime.w32(0x16a, (u32)(
            std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() * 60 / 1000));
        for (u32 task : runtime.vbl.tasks()) {
          if (task == kVBLSystemTask) continue;
          const int16_t count = (int16_t)runtime.r16(task + 10);
          if (count > 0) {
            runtime.w16(task + 10, (u16)(count - 1));
            if (count == 1) runtime.vbl.pending().push_back(task);
          }
        }
        if (sound_output && !runtime.vbl.pending().empty()) {
          runtime.soundbase_capture_base = runtime.r32(0x266);
          if (runtime.soundbase_capture_base < 0x1000 ||
              !runtime.valid(runtime.soundbase_capture_base, kSoundBufferAllocationSize)) {
            std::fprintf(stderr, "cocaine: invalid 68k SoundBase buffer\n");
            idle_service_failed = true;
            return;
          }
          runtime.soundbase_first_write.reset();
          runtime.soundbase_capturing = true;
        }
      }

      while (!runtime.vbl.pending().empty()) {
        const u32 task = runtime.vbl.pending().front();
        runtime.vbl.pending().erase(runtime.vbl.pending().begin());
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((task & 1) || !runtime.valid(task, 12)) {
          std::fprintf(stderr, "cocaine: invalid integrated 68k VBL task\n");
          idle_service_failed = true;
          return;
        }
        const u32 procedure = runtime.r32(task + 6);
        if ((procedure & 1) ||
            procedure < 0x1000 || !runtime.valid(procedure, 2) ||
            (sp & 1) || sp < 4 || !runtime.valid(sp - 4, 4)) {
          std::fprintf(stderr, "cocaine: invalid integrated 68k VBL callback or stack\n");
          idle_service_failed = true;
          return;
        }
        std::array<u32, 16> saved_registers{};
        for (size_t reg = 0; reg < saved_registers.size(); ++reg)
          saved_registers[reg] = m68k_get_reg(
              nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
        const u32 saved_pc = m68k_get_reg(nullptr, M68K_REG_PC);
        const u32 saved_sr = m68k_get_reg(nullptr, M68K_REG_SR);
        runtime.w16(0x160, runtime.r16(0x160) | 0x40);

        auto observe_write = [&runtime](u32 address, u32 size) {
          if (!runtime.soundbase_capturing || runtime.soundbase_first_write) return;
          for (u32 i = 0; i < size; ++i) {
            if (address + i < runtime.soundbase_capture_base) continue;
            const u32 offset = address + i - runtime.soundbase_capture_base;
            if (offset < kSoundBufferAllocationSize && !(offset & 1)) {
              runtime.soundbase_first_write = offset;
              return;
            }
          }
        };
        uint32_t callback_result = 0;
        std::string callback_error;
        Runtime* previous_active = active;
        active = nullptr;
        const bool callback_ok = run_callback(
            procedure, sp, {}, callback_memory, callback_result, callback_error,
            task, saved_registers[12], saved_registers[13], nullptr, observe_write);
        active = previous_active;
        for (size_t reg = 0; reg < saved_registers.size(); ++reg)
          m68k_set_reg((m68k_register_t)(M68K_REG_D0 + reg), saved_registers[reg]);
        m68k_set_reg(M68K_REG_PC, saved_pc);
        m68k_set_reg(M68K_REG_SR, saved_sr);
        runtime.w16(0x160, runtime.r16(0x160) & ~0x40);
        if (!callback_ok) {
          std::fprintf(stderr, "cocaine: integrated 68k VBL callback failed: %s\n",
                       callback_error.c_str());
          idle_service_failed = true;
          return;
        }
        if (!runtime.vbl.sync_queue()) {
          idle_service_failed = true;
          return;
        }
        if (std::find(runtime.vbl.tasks().begin(), runtime.vbl.tasks().end(), task) !=
                runtime.vbl.tasks().end() && runtime.r16(task + 10) == 0)
          runtime.vbl.operation(task, false);
      }
      if (runtime.soundbase_capturing) {
        runtime.soundbase_capturing = false;
        if (runtime.soundbase_first_write) {
          const u32 first = *runtime.soundbase_first_write;
          const u32 block = first / kSoundBufferSize;
          const std::span<const u8> bytes(
              runtime.memory.data() + runtime.soundbase_capture_base +
                  block * kSoundBufferSize,
              kSoundBufferSize);
          if (!sound_output(bytes, first % kSoundBufferSize, runtime.r8(0x260) & 7)) {
            std::fprintf(stderr, "cocaine: 68k SoundBase output failed\n");
            idle_service_failed = true;
          }
        }
      }
    };
    integrated->set_idle_callback(service_idle);
  }
  if (limit == 0) std::fprintf(stderr, "cocaine: 68k instruction limit reached\n");
  for (u64 i = 0; i < limit; ++i) {
    if ((i & 4095) == 0) sound_input.poll();
    if (integrated) {
      bool close_requested = false;
      if (!integrated->take_close_request(close_requested)) {
        presentation_failed = true;
        break;
      }
      if (close_requested) {
        result = 0;
        break;
      }
    }
    if (idle_service_failed) {
      presentation_failed = true;
      break;
    }
    u32 pc = m68k_get_reg(nullptr, M68K_REG_PC);
    if (vbl_running && pc == kVBLReturn) {
      runtime.w16(0x160, runtime.r16(0x160) & ~0x40);
      m68k_set_reg(M68K_REG_SR, vbl_saved_sr);
      for (size_t reg = 0; reg < vbl_saved_registers.size(); ++reg)
        m68k_set_reg((m68k_register_t)(M68K_REG_D0 + reg), vbl_saved_registers[reg]);
      m68k_set_reg(M68K_REG_PC, vbl_saved_pc);
      if (!runtime.vbl.sync_queue()) break;
      if (std::find(runtime.vbl.tasks().begin(), runtime.vbl.tasks().end(), vbl_current) !=
              runtime.vbl.tasks().end() && runtime.r16(vbl_current + 10) == 0)
        runtime.vbl.operation(vbl_current, false);
      vbl_running = false;
      pc = vbl_saved_pc;
      if (runtime.vbl.pending().empty() && runtime.soundbase_capturing) {
        runtime.soundbase_capturing = false;
        if (runtime.soundbase_first_write) {
          const u32 first = *runtime.soundbase_first_write;
          const u32 block = first / kSoundBufferSize;
          const std::span<const u8> bytes(
              runtime.memory.data() + runtime.soundbase_capture_base + block * kSoundBufferSize,
              kSoundBufferSize);
          if (!sound_output(bytes, first % kSoundBufferSize, runtime.r8(0x260) & 7)) {
            std::fprintf(stderr, "cocaine: 68k SoundBase output failed\n");
            break;
          }
        }
      }
    }
    if (sound_callback_running && !vbl_running && pc == kSoundCallbackReturn) {
      if (input_callback_running) {
        if (m68k_get_reg(nullptr, M68K_REG_SP) != sound_saved_registers[15]) {
          std::fprintf(stderr, "cocaine: invalid 68k sound input completion Pascal stack\n");
          break;
        }
        input_callback_running = false;
      }
      if (double_callback_channel) {
        SoundChannel* channel = runtime.sound_channel(double_callback_channel);
        if (m68k_get_reg(nullptr, M68K_REG_SP) != sound_saved_registers[15]) {
          std::fprintf(stderr, "cocaine: invalid 68k double-buffer callback Pascal stack\n");
          break;
        }
        if (channel && channel->double_playback == double_callback_playback) {
          if (double_callback_last) {
            channel->double_playback->stop();
            channel->double_playback.reset();
          } else if (channel->double_playback->busy() &&
                     !runtime.submit_double_buffer(*channel, double_callback_index)) {
            std::fprintf(stderr, "cocaine: invalid 68k Sound Manager double-buffer refill\n");
            break;
          }
        }
        double_callback_channel = 0;
        double_callback_playback.reset();
      }
      for (size_t reg = 0; reg < sound_saved_registers.size(); ++reg)
        m68k_set_reg((m68k_register_t)(M68K_REG_D0 + reg), sound_saved_registers[reg]);
      m68k_set_reg(M68K_REG_SR, sound_saved_sr);
      m68k_set_reg(M68K_REG_PC, sound_saved_pc);
      pc = sound_saved_pc;
      sound_callback_running = false;
    }
    if (file_completion_running && !vbl_running && pc == kFileCompletionReturn) {
      for (size_t reg = 0; reg < file_saved_registers.size(); ++reg)
        m68k_set_reg((m68k_register_t)(M68K_REG_D0 + reg), file_saved_registers[reg]);
      m68k_set_reg(M68K_REG_PC, file_saved_pc);
      pc = file_saved_pc;
      file_completion_running = false;
    }
    if (!dialog_frames.empty() && pc == kDialogReturn) {
      DialogFrame& frame = dialog_frames.back();
      const u32 expected = frame.sp - (frame.filtering ? 66 : 0);
      if (m68k_get_reg(nullptr, M68K_REG_SP) != expected) {
        std::fprintf(stderr, "cocaine: invalid 68k dialog callback Pascal stack\n");
        break;
      }
      if (frame.filtering) {
        const bool handled = runtime.r8(frame.sp - 66) != 0;
        if (!handled && runtime.r16(frame.sp - 56) == 6) frame.redraw = true;
        const int16_t selected = handled ? (int16_t)runtime.r16(frame.sp - 36) :
            runtime.r16(frame.sp - 56) == 1 ? frame.selected : 0;
        if (selected) {
          u32 item;
          if (!runtime.dialog_item(frame.window, selected, item)) break;
          runtime.w16(frame.output, (u16)selected);
          frame.modal = false;
        }
        frame.filtering = false;
      }
      for (size_t reg = 0; reg < frame.registers.size(); ++reg)
        m68k_set_reg((m68k_register_t)(M68K_REG_D0 + reg), frame.registers[reg]);
      m68k_set_reg(M68K_REG_SR, frame.sr);
      if (!continue_dialog()) {
        std::fprintf(stderr, "cocaine: 68k dialog callback continuation failed\n");
        break;
      }
      pc = m68k_get_reg(nullptr, M68K_REG_PC);
    }
    if (!alert_sound_frames.empty() && pc == kAlertSoundReturn) {
      AlertSoundFrame frame = std::move(alert_sound_frames.back());
      alert_sound_frames.pop_back();
      if (m68k_get_reg(nullptr, M68K_REG_SP) != frame.sp) {
        std::fprintf(stderr, "cocaine: 68k alert sound callback returned with an invalid Pascal stack\n");
        break;
      }
      for (size_t reg = 0; reg < frame.registers.size(); ++reg)
        m68k_set_reg((m68k_register_t)(M68K_REG_D0 + reg), frame.registers[reg]);
      m68k_set_reg(M68K_REG_SR, frame.sr);
      if (!complete_alert(frame.sp, frame.plan, frame.return_pc)) break;
      pc = m68k_get_reg(nullptr, M68K_REG_PC);
    }
    if (drag_callback_running && !vbl_running && !sound_callback_running &&
        !file_completion_running && pc == kDragCallbackReturn) {
      if (m68k_get_reg(nullptr, M68K_REG_SP) != drag_saved_registers[15]) {
        std::fprintf(stderr, "cocaine: invalid 68k drag callback Pascal stack\n");
        break;
      }
      for (size_t reg = 0; reg < drag_saved_registers.size(); ++reg)
        m68k_set_reg((m68k_register_t)(M68K_REG_D0 + reg), drag_saved_registers[reg]);
      m68k_set_reg(M68K_REG_SR, drag_saved_sr);
      m68k_set_reg(M68K_REG_PC, drag_saved_pc);
      pc = drag_saved_pc;
      drag_callback_running = false;
    }
    if (!file_completion_running && !sound_callback_running && !vbl_running && !file_completions.empty()) {
      const u32 pb = file_completions.front();
      file_completions.pop_front();
      const u32 completion = runtime.r32(pb + 12);
      const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
      if ((completion & 1) || completion < 0x1000 || !runtime.valid(completion, 2) ||
          (sp & 1) || sp < 4 || !runtime.valid(sp - 4, 4)) {
        std::fprintf(stderr, "cocaine: invalid 68k File Manager completion routine or stack\n");
        break;
      }
      for (size_t reg = 0; reg < file_saved_registers.size(); ++reg)
        file_saved_registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
      file_saved_pc = pc;
      file_completion_running = true;
      runtime.w32(sp - 4, kFileCompletionReturn);
      m68k_set_reg(M68K_REG_SP, sp - 4);
      m68k_set_reg(M68K_REG_A0, pb);
      m68k_set_reg(M68K_REG_D0, (u32)(int32_t)(int16_t)runtime.r16(pb + 16));
      m68k_set_reg(M68K_REG_PC, completion);
      pc = completion;
    }
    if (!file_completion_running && !sound_callback_running && !vbl_running &&
        (m68k_get_reg(nullptr, M68K_REG_SR) & 0x0700) == 0) {
      u32 procedure = 0, parameter = 0;
      if (sound_input.take_completion(procedure, parameter)) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((procedure & 1) || !runtime.valid(procedure, 2) ||
            (sp & 1) || sp < 8 || !runtime.valid(sp - 8, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k sound input completion or stack\n");
          break;
        }
        for (size_t reg = 0; reg < sound_saved_registers.size(); ++reg)
          sound_saved_registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
        sound_saved_pc = pc;
        sound_saved_sr = m68k_get_reg(nullptr, M68K_REG_SR);
        runtime.w32(sp - 4, parameter);
        runtime.w32(sp - 8, kSoundCallbackReturn);
        m68k_set_reg(M68K_REG_SP, sp - 8);
        m68k_set_reg(M68K_REG_A0, parameter);
        m68k_set_reg(M68K_REG_PC, procedure);
        sound_callback_running = input_callback_running = true;
        pc = procedure;
      }
    }
    if (!file_completion_running && !sound_callback_running && !vbl_running &&
        (m68k_get_reg(nullptr, M68K_REG_SR) & 0x0700) == 0) {
      bool sound_error = false;
      for (auto& channel : runtime.sound_channels) {
        if (channel.double_playback) {
          if ((i & 255) != 0 && !waiting_for_event && !delaying && !polling_ticks &&
              !runtime.te_click_tracking && !runtime.region_drag)
            continue;
          unsigned index;
          bool last;
          if (!channel.double_playback->take_completed(index, last)) continue;
          const u32 buffer = index < 2 ? channel.double_buffers[index] : 0;
          const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
          if (index >= 2 || (buffer & 1) || buffer < 0x1000 || !runtime.valid(buffer, 16) ||
              (sp & 1) || sp < 12 || !runtime.valid(sp - 12, 12) ||
              (channel.double_callback & 1) || channel.double_callback < 0x1000 ||
              !runtime.valid(channel.double_callback, 2)) {
            std::fprintf(stderr, "cocaine: invalid 68k double-buffer callback or stack\n");
            sound_error = true;
            break;
          }
          runtime.w32(buffer + 4, runtime.r32(buffer + 4) & ~1u);
          for (size_t reg = 0; reg < sound_saved_registers.size(); ++reg)
            sound_saved_registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
          sound_saved_pc = pc;
          sound_saved_sr = m68k_get_reg(nullptr, M68K_REG_SR);
          double_callback_channel = channel.address;
          double_callback_index = index;
          double_callback_last = last;
          double_callback_playback = channel.double_playback;
          runtime.w32(sp - 4, channel.address);
          runtime.w32(sp - 8, buffer);
          runtime.w32(sp - 12, kSoundCallbackReturn);
          m68k_set_reg(M68K_REG_SR, (sound_saved_sr & ~0x0700u) | 0x2100u);
          m68k_set_reg(M68K_REG_SP, sp - 12);
          m68k_set_reg(M68K_REG_PC, channel.double_callback);
          sound_callback_running = true;
          pc = channel.double_callback;
          break;
        }
        if (channel.playback && channel.playback->busy()) continue;
        channel.playback.reset();
        if (std::chrono::steady_clock::now() < channel.wait_until || channel.commands.empty())
          continue;
        const SoundCommand command = channel.commands.front();
        channel.commands.pop_front();
        const u16 head = runtime.r16(channel.address + 32);
        if (head >= channel.capacity) {
          std::fprintf(stderr, "cocaine: invalid 68k Sound Manager queue head\n");
          sound_error = true;
          break;
        }
        runtime.w16(channel.address + 32, (head + 1) % channel.capacity);
        if (command.code == 13 && channel.callback) {
          const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
          if ((sp & 1) || sp < 12 || !runtime.valid(sp - 12, 12) ||
              (channel.callback & 1) || !runtime.valid(channel.callback, 2)) {
            std::fprintf(stderr, "cocaine: invalid 68k Sound Manager callback or stack\n");
            sound_error = true;
            break;
          }
          runtime.w16(channel.address + 20, command.code);
          runtime.w16(channel.address + 22, command.param1);
          runtime.w32(channel.address + 24, command.param2);
          for (size_t reg = 0; reg < sound_saved_registers.size(); ++reg)
            sound_saved_registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
          sound_saved_pc = pc;
          sound_saved_sr = m68k_get_reg(nullptr, M68K_REG_SR);
          runtime.w32(sp - 4, channel.address);
          runtime.w32(sp - 8, channel.address + 20);
          runtime.w32(sp - 12, kSoundCallbackReturn);
          m68k_set_reg(M68K_REG_SP, sp - 12);
          m68k_set_reg(M68K_REG_PC, channel.callback);
          sound_callback_running = true;
          pc = channel.callback;
          break;
        }
        if (command.code != 13) {
          const int error = runtime.sound_command(channel, command, false);
          if (error) {
            std::fprintf(stderr, "cocaine: 68k Sound Manager queued command %u failed (%d)\n",
                         command.code, error);
            sound_error = true;
            break;
          }
        }
      }
      if (sound_error) break;
    }
    if (integrated && !(sound_callback_running && double_callback_channel) &&
        !runtime.process_integrated_geometry_requests()) {
      presentation_failed = true;
      break;
    }
    if ((integrated || quickdraw) && !(sound_callback_running && double_callback_channel) &&
        (i == 0 || (i & 1023) == 0 || waiting_for_event || delaying ||
         runtime.te_click_tracking || runtime.region_drag)) {
      const auto now = std::chrono::steady_clock::now();
      if (now >= runtime.next_integrated_sync) {
        if (!(integrated ? runtime.synchronize_integrated()
                         : runtime.synchronize_viewer_fullscreen())) {
          presentation_failed = true;
          break;
        }
        runtime.next_integrated_sync = now + std::chrono::milliseconds(16);
      }
    }
    if (!vbl_running && (m68k_get_reg(nullptr, M68K_REG_SR) & 0x0700) == 0) {
      if (runtime.vbl.pending().empty() && ((i & 2047) == 0 || waiting_for_event ||
                                         delaying || polling_ticks ||
                                         runtime.te_click_tracking || runtime.region_drag) &&
          std::chrono::steady_clock::now() >= runtime.next_vbl) {
        if (!runtime.vbl.sync_queue()) break;
        runtime.next_vbl += std::chrono::nanoseconds(16666667);
        const auto elapsed = std::chrono::steady_clock::now() - runtime.started;
        runtime.w32(0x16a, (u32)(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() * 60 / 1000));
        for (u32 task : runtime.vbl.tasks()) {
          if (task == kVBLSystemTask) continue;
          const int16_t count = (int16_t)runtime.r16(task + 10);
          if (count > 0) {
            runtime.w16(task + 10, (u16)(count - 1));
            if (count == 1) runtime.vbl.pending().push_back(task);
          }
        }
        if (sound_output && !runtime.vbl.pending().empty()) {
          runtime.soundbase_capture_base = runtime.r32(0x266);
          if (runtime.soundbase_capture_base < 0x1000 ||
              !runtime.valid(runtime.soundbase_capture_base, kSoundBufferAllocationSize)) {
            std::fprintf(stderr, "cocaine: invalid 68k SoundBase buffer\n");
            break;
          }
          runtime.soundbase_first_write.reset();
          runtime.soundbase_capturing = true;
        }
      }
      if (!runtime.vbl.pending().empty()) {
        const u32 task = runtime.vbl.pending().front();
        runtime.vbl.pending().erase(runtime.vbl.pending().begin());
        const u32 procedure = runtime.r32(task + 6);
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((procedure & 1) || procedure < 0x1000 || !runtime.valid(procedure, 2) ||
            (sp & 1) || sp < 4 || !runtime.valid(sp - 4, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k vertical retrace callback or stack\n");
          break;
        }
        for (size_t reg = 0; reg < vbl_saved_registers.size(); ++reg)
          vbl_saved_registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
        vbl_saved_pc = pc;
        vbl_saved_sr = m68k_get_reg(nullptr, M68K_REG_SR);
        vbl_current = task;
        vbl_running = true;
        runtime.w16(0x160, runtime.r16(0x160) | 0x40);
        runtime.w32(sp - 4, kVBLReturn);
        m68k_set_reg(M68K_REG_SR, (vbl_saved_sr & ~0x0700u) | 0x2100u);
        m68k_set_reg(M68K_REG_SP, sp - 4);
        m68k_set_reg(M68K_REG_A0, task);
        m68k_set_reg(M68K_REG_PC, procedure);
        pc = procedure;
      }
    }
    if (runtime.region_drag && !drag_callback_running && !vbl_running &&
        !sound_callback_running && !file_completion_running) {
      bool done = false;
      u32 callback = 0;
      if (!runtime.poll_region_drag(done, callback)) break;
      if (callback) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((callback & 1) || callback < 0x1000 || !runtime.valid(callback, 2) ||
            (sp & 1) || sp < 4 || !runtime.valid(sp - 4, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k drag callback or stack\n");
          break;
        }
        for (size_t reg = 0; reg < drag_saved_registers.size(); ++reg)
          drag_saved_registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
        drag_saved_pc = pc;
        drag_saved_sr = m68k_get_reg(nullptr, M68K_REG_SR);
        runtime.w32(sp - 4, kDragCallbackReturn);
        m68k_set_reg(M68K_REG_SP, sp - 4);
        m68k_set_reg(M68K_REG_PC, callback);
        pc = callback;
        drag_callback_running = true;
      } else if (!done) {
        if (!integrated &&
            !quickdraw->present(std::span<const u8>(runtime.memory.data() + runtime.color_pixels,
                                                   runtime.screen_width * runtime.screen_height),
                                runtime.color_table_snapshot)) {
          presentation_failed = true;
          break;
        }
        auto wake = std::chrono::steady_clock::now() + std::chrono::milliseconds(4);
        if ((m68k_get_reg(nullptr, M68K_REG_SR) & 0x0700) == 0)
          wake = std::min(wake, runtime.next_vbl);
        std::this_thread::sleep_until(wake);
        if (i) --i;
        continue;
      }
    }
    if (runtime.te_click_tracking && !vbl_running && !sound_callback_running &&
        !file_completion_running) {
      bool done = false;
      if (!runtime.te_poll_click(done)) break;
      if (!done) {
        if (!integrated && runtime.color_initialized &&
            !quickdraw->present(std::span<const u8>(runtime.memory.data() + runtime.color_pixels,
                                                   runtime.screen_width * runtime.screen_height),
                                runtime.color_table_snapshot)) {
          presentation_failed = true;
          break;
        }
        auto wake = std::chrono::steady_clock::now() + std::chrono::milliseconds(4);
        if ((m68k_get_reg(nullptr, M68K_REG_SR) & 0x0700) == 0)
          wake = std::min(wake, runtime.next_vbl);
        std::this_thread::sleep_until(wake);
        if (i) --i;
        continue;
      }
    }
    if ((waiting_for_event || delaying || polling_ticks) && !vbl_running &&
        !sound_callback_running && !file_completion_running) {
      bool found = false, mouse_left = false;
      if (waiting_for_event &&
          !runtime.wait_event(wait_sp, wait_mask, wait_dest, wait_mouse_region, found, mouse_left))
        break;
      if (waiting_for_event && !found && !mouse_left && integrated &&
          !integrated->finish_window_transition()) {
        presentation_failed = true;
        break;
      }
      const auto now = std::chrono::steady_clock::now();
      const auto deadline = delaying ? delay_deadline :
                            polling_ticks ? tick_poll_deadline : wait_deadline;
      if (found || mouse_left || now >= deadline) {
        if (delaying || polling_ticks) {
          const auto ticks = std::chrono::duration_cast<std::chrono::milliseconds>(
              now - runtime.started).count() * 60 / 1000;
          runtime.w32(0x16a, (u32)ticks);
          if (polling_ticks) {
            runtime.w32(tick_poll_sp, (u32)ticks);
            polling_ticks = false;
          } else {
            m68k_set_reg(M68K_REG_D0, (u32)ticks);
            delaying = false;
          }
        } else {
          runtime.write_boolean(wait_sp + 14, found);
          waiting_for_event = false;
        }
      } else {
        if (runtime.color_initialized &&
            !quickdraw->present(std::span<const u8>(runtime.memory.data() + runtime.color_pixels,
                                                   runtime.screen_width * runtime.screen_height),
                                runtime.color_table_snapshot)) {
          presentation_failed = true;
          break;
        }
        auto wake = std::min(deadline, now + std::chrono::milliseconds(4));
        if ((m68k_get_reg(nullptr, M68K_REG_SR) & 0x0700) == 0)
          wake = std::min(wake, runtime.next_vbl);
        std::this_thread::sleep_until(wake);
        if (i) --i;
        continue;
      }
    }
    if (pc == kOSTrapReturn) {
      const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
      if (runtime.os_patch_frames.empty() || runtime.os_patch_frames.back().stack != sp ||
          (sp & 1) || !runtime.valid(sp, 32)) {
        std::fprintf(stderr, "cocaine: invalid 68k OS trap return stack\n");
        break;
      }
      const u16 instruction = runtime.os_patch_frames.back().instruction;
      runtime.os_patch_frames.pop_back();
      m68k_set_reg(M68K_REG_D1, runtime.r32(sp + 4));
      m68k_set_reg(M68K_REG_D2, runtime.r32(sp + 8));
      // The obsolete getter returns A0 even with its original A046 encoding.
      const bool legacy_get_address = (instruction & 0x2ff) == 0x46;
      if (!(instruction & 0x100) && !legacy_get_address)
        m68k_set_reg(M68K_REG_A0, runtime.r32(sp + 12));
      m68k_set_reg(M68K_REG_A1, runtime.r32(sp + 16));
      m68k_set_reg(M68K_REG_A2, runtime.r32(sp + 20));
      const u16 result_word = (u16)m68k_get_reg(nullptr, M68K_REG_D0);
      const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
      m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) |
          (result_word == 0 ? 4u : (result_word & 0x8000) ? 8u : 0u));
      m68k_set_reg(M68K_REG_PC, runtime.r32(sp + 28));
      m68k_set_reg(M68K_REG_SP, sp + 32);
      continue;
    }
    if (pc == kReturn) {
      if (m68k_get_reg(nullptr, M68K_REG_SP) == kStackTop) result = 0;
      else std::fprintf(stderr, "cocaine: invalid 68k return stack\n");
      break;
    }
    if ((pc & 1) || !runtime.valid(pc, 2) || pc < 0x1000) {
      std::fprintf(stderr, "cocaine: invalid 68k PC 0x%08x\n", pc);
      break;
    }
    u16 instruction = runtime.r16(pc);
    if (trace) std::fprintf(stderr, "68k %08x %04x\n", pc, instruction);
    const bool trap_stub = pc >= kTrapStubs &&
        pc < kTrapStubs + sizeof(kTrapEntries) / sizeof(kTrapEntries[0]) * 4 &&
        (pc - kTrapStubs) % 4 == 0;
    u32 stub_return = 0;
    if (trap_stub) {
      const size_t index = (pc - kTrapStubs) / 4;
      const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
      if (instruction != kTrapEntries[index].opcode || (sp & 1) || !runtime.valid(sp, 4)) {
        std::fprintf(stderr, "cocaine: invalid 68k trap entry\n");
        break;
      }
      stub_return = runtime.r32(sp);
      // The direct trap handlers expect arguments without the JSR return address.
      m68k_set_reg(M68K_REG_SP, sp + 4);
      if (!kTrapEntries[index].toolbox) {
        const u16 dispatched = (u16)m68k_get_reg(nullptr, M68K_REG_D1);
        // A saved OS entry bypasses patches, but still takes its routine flags
        // from D1. Bit 8 controls the dispatcher, not the native operation.
        if ((dispatched & 0xf800) == 0xa000 && (dispatched & 0xff) == (instruction & 0xff))
          instruction = (dispatched & ~0x0100u) | (instruction & 0x0100u);
      }
    }
    const bool toolbox = (instruction & 0xf800) == 0xa800;
    const bool autopop = toolbox && (instruction & 0x0400) && !trap_stub;
    u32 trap_return = pc + 2;
    if (autopop) {
      const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
      if ((sp & 1) || !runtime.valid(sp, 4)) {
        std::fprintf(stderr, "cocaine: invalid 68k auto-pop trap stack\n");
        break;
      }
      trap_return = runtime.r32(sp);
      m68k_set_reg(M68K_REG_SP, sp + 4);
    }
    const u16 op = autopop ? instruction & ~0x0400 : instruction;
    if (!toolbox && !trap_stub && (instruction & 0xf800) == 0xa000 &&
        runtime.os_traps[instruction & 0xff]) {
      const u32 target = *runtime.os_traps[instruction & 0xff];
      const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
      if ((sp & 1) || sp < 36 || !runtime.valid(sp - 36, 36) ||
          (target & 1) || target < 0x1000 || !runtime.valid(target, 2)) {
        std::fprintf(stderr, "cocaine: invalid 68k patched OS trap target or stack\n");
        break;
      }
      const u32 d1 = m68k_get_reg(nullptr, M68K_REG_D1);
      // RTS enters the dispatcher return path above the saved registers,
      // an unspecified longword and the caller's continuation PC.
      runtime.w32(sp - 36, kOSTrapReturn);
      runtime.w32(sp - 32, m68k_get_reg(nullptr, M68K_REG_D0));
      runtime.w32(sp - 28, d1);
      runtime.w32(sp - 24, m68k_get_reg(nullptr, M68K_REG_D2));
      runtime.w32(sp - 20, m68k_get_reg(nullptr, M68K_REG_A0));
      runtime.w32(sp - 16, m68k_get_reg(nullptr, M68K_REG_A1));
      runtime.w32(sp - 12, m68k_get_reg(nullptr, M68K_REG_A2));
      runtime.w32(sp - 8, 0);
      runtime.w32(sp - 4, trap_return);
      runtime.os_patch_frames.push_back({sp - 32, instruction});
      m68k_set_reg(M68K_REG_D1, (d1 & 0xffff0000u) | instruction);
      m68k_set_reg(M68K_REG_SP, sp - 36);
      m68k_set_reg(M68K_REG_PC, target);
      if (i + 1 == limit) std::fprintf(stderr, "cocaine: 68k instruction limit reached\n");
      continue;
    }
    if (toolbox && !trap_stub) {
      const u32 index = instruction & 0x3ff;
      const u32 target = runtime.toolbox_traps[index];
      if (target != trap_address(index, true, quickdraw != nullptr)) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || sp < 4 || !runtime.valid(sp - 4, 4) ||
            (target & 1) || target < 0x1000 || !runtime.valid(target, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k patched toolbox trap target or stack\n");
          break;
        }
        runtime.w32(sp - 4, trap_return);
        m68k_set_reg(M68K_REG_SP, sp - 4);
        m68k_set_reg(M68K_REG_PC, target);
        if (i + 1 == limit) std::fprintf(stderr, "cocaine: 68k instruction limit reached\n");
        continue;
      }
    }
    if ((op & 0xf000) == 0xa000) {
      if (op == 0xa9f0) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k LoadSeg stack\n");
          break;
        }
        const u16 id = runtime.r16(sp);
        const u32 return_address = trap_stub ? stub_return : trap_return;
        if (return_address < 2) {
          std::fprintf(stderr, "cocaine: invalid 68k LoadSeg return address\n");
          break;
        }
        if (!runtime.load_segment(id, return_address - 2)) break;
        m68k_set_reg(M68K_REG_SP, sp + 2);
        if (trap_stub) {
          if (i + 1 == limit) std::fprintf(stderr, "cocaine: 68k instruction limit reached\n");
          continue;
        }
      } else if (op == 0xa9f1) {
        // UnloadSeg(routineAddr): segments stay resident, so only the argument is popped.
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k UnloadSeg stack\n");
          break;
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa827 || op == 0xa828) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.show_hide_dialog_item(sp, op == 0xa828)) break;
        m68k_set_reg(M68K_REG_SP, sp + 6);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9f4) {
        result = 0;
        break;
      } else if (op == 0xa8fd) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k Printing Manager selector stack\n");
          break;
        }
        const u32 selector = runtime.r32(sp);
        const bool open = selector == 0xc8000000;
        const bool close = selector == 0xd0000000;
        const bool get_error = selector == 0xba000000;
        const bool set_error = selector == 0xc0000200;
        const bool print_default = selector == 0x20040480;
        const bool boolean_result = selector == 0x52040498 || selector == 0x2a040484 ||
                                    selector == 0x32040488;
        const bool print_record = print_default || boolean_result;
        if (!open && !close && !get_error && !set_error && !print_record) {
          std::fprintf(stderr, "cocaine: unsupported 68k Printing Manager selector 0x%08x\n",
                       selector);
          break;
        }
        const u32 arguments = set_error ? 2 : print_record ? 4 : 0;
        const u32 result_size = get_error || boolean_result ? 2 : 0;
        if (!runtime.valid(sp, 4 + arguments + result_size)) {
          std::fprintf(stderr, "cocaine: invalid 68k Printing Manager argument or result stack\n");
          break;
        }
        if (open || print_record) {
          std::fprintf(stderr, "cocaine: Classic printing is unavailable; no printer driver is modeled\n");
          runtime.w16(0x944, 128); // iPrAbort
          if (boolean_result) runtime.write_boolean(sp + 4 + arguments, false);
        } else if (get_error) {
          runtime.w16(sp + 4, runtime.r16(0x944));
        } else if (set_error) {
          runtime.w16(0x944, runtime.r16(sp + 4));
        }
        m68k_set_reg(M68K_REG_SP, sp + 4 + arguments);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa90a) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k CalcVisBehind stack\n");
          break;
        }
        if (!runtime.calc_vis_behind(sp, runtime.r32(sp + 4), runtime.r32(sp))) break;
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa90c || op == 0xa90d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s stack\n",
                       op == 0xa90c ? "PaintOne" : "PaintBehind");
          break;
        }
        if (!runtime.paint_windows(sp, runtime.r32(sp + 4), runtime.r32(sp), op == 0xa90d)) break;
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa903) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k SetFontLock stack\n");
          break;
        }
        const u32 handle = runtime.r32(0x99a);
        const auto entry = std::find_if(runtime.resource_handles.begin(), runtime.resource_handles.end(),
            [handle](const LoadedResource& item) { return item.handle == handle; });
        if (handle < kHandleStart || handle >= kHandleLimit || (handle & 3) ||
            entry == runtime.resource_handles.end() ||
            (entry->resource->type != 0x464f4e54 && entry->resource->type != 0x4e464e54 &&
             entry->resource->type != 0x73666e74)) {
          std::fprintf(stderr, "cocaine: 68k SetFontLock requires a current guest font resource\n");
          break;
        }
        const auto& state = runtime.handle_states[(handle - kHandleStart) / 4];
        if (runtime.r32(handle) != state.address || entry->address != state.address) {
          std::fprintf(stderr, "cocaine: invalid 68k SetFontLock font handle\n");
          break;
        }
        const bool lock = runtime.r8(sp) != 0;
        if (lock) {
          u32 loaded;
          if (!runtime.get_resource(*entry->resource, loaded) || loaded != handle) break;
          runtime.w16(0xa60, 0);
        }
        auto& current = runtime.handle_states[(handle - kHandleStart) / 4];
        if (lock) {
          current.flags &= ~0x40;
          runtime.w16(0x220, 0);
          runtime.memory[0x903] &= ~0x40;
        } else {
          current.flags |= 0x40;
          runtime.w16(0x220, 0);
          runtime.memory[0x903] |= 0x40;
        }
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa900 || op == 0xa902) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, op == 0xa900 ? 8 : 6) || !runtime.quickdraw) {
          std::fprintf(stderr, "cocaine: invalid 68k font query stack or QuickDraw bridge\n");
          break;
        }
        if (!runtime.init_color(sp)) break;
        if (op == 0xa900) {
          const u32 output = runtime.r32(sp), name = runtime.r32(sp + 4);
          if ((output & 1) || output < 0x1000 || !runtime.valid(output, 2) ||
              name < 0x1000 || !runtime.valid(name, 1) ||
              !runtime.valid(name, (u32)runtime.r8(name) + 1)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetFNum name or output\n");
            break;
          }
          int16_t number;
          if (!runtime.quickdraw->font_number(
                {runtime.memory.data() + name, (size_t)runtime.r8(name) + 1}, number)) break;
          runtime.w16(output, (u16)number);
          m68k_set_reg(M68K_REG_SP, sp + 8);
        } else {
          bool available;
          if (!runtime.quickdraw->real_font((int16_t)runtime.r16(sp + 2),
                                            (int16_t)runtime.r16(sp), available)) break;
          runtime.write_boolean(sp + 4, available);
          m68k_set_reg(M68K_REG_SP, sp + 4);
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8b5) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4) || !runtime.quickdraw) {
          std::fprintf(stderr, "cocaine: invalid 68k ScriptUtil stack or QuickDraw bridge\n");
          break;
        }
        const u32 selector = runtime.r32(sp);
        if (selector == 0x84020008) { // GetEnvirons(verb): long, Roman-only script system
          if (!runtime.valid(sp, 10)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetEnvirons stack\n");
            break;
          }
          const int16_t verb = (int16_t)runtime.r16(sp + 4);
          const u32 value = verb == 0 ? 0x0900 :            // smVersion
                            verb == 4 ? 1 : 0;              // smEnabled; everything else Roman/zero
          runtime.w32(sp + 6, value);
          m68k_set_reg(M68K_REG_SP, sp + 6);
          m68k_set_reg(M68K_REG_PC, trap_return);
          if (trap_stub) {
            const u32 nsp = m68k_get_reg(nullptr, M68K_REG_SP);
            runtime.w32(nsp - 4, stub_return);
            m68k_set_reg(M68K_REG_SP, nsp - 4);
          }
          continue;
        }
        const bool line_break = selector == 0x821cfffe;
        const u32 size = line_break ? 32 : 12;
        if (selector != 0x821cfffe && selector != 0x8008001e) {
          std::fprintf(stderr, "cocaine: unsupported 68k ScriptUtil selector 0x%08x\n", selector);
          break;
        }
        if (!runtime.valid(sp, size + (line_break ? 2 : 0))) {
          std::fprintf(stderr, "cocaine: invalid 68k ScriptUtil text stack\n");
          break;
        }
        const int32_t length = line_break ? (int32_t)runtime.r32(sp + 24)
                                         : (int16_t)runtime.r16(sp + 6);
        const u32 text = runtime.r32(sp + (line_break ? 28 : 8));
        if (length < 0 || (length && (text < 0x1000 || !runtime.valid(text, (u32)length)))) {
          std::fprintf(stderr, "cocaine: invalid 68k ScriptUtil text buffer\n");
          break;
        }
        const std::span<const u8> bytes(runtime.memory.data() + (length ? text : 0),
                                       (size_t)length);
        classic_region::Region clip;
        if (!runtime.init_color(sp) || !runtime.valid_color_device() ||
            !runtime.valid_color_port(clip)) break;
        const u32 port = runtime.r32(runtime.graf_global);
        const ClassicTextStyle style = {(int16_t)runtime.r16(port + 68),
            (int16_t)runtime.r16(port + 74), (int16_t)runtime.r16(port + 72),
            runtime.r8(port + 70)};
        if (line_break) {
          const int32_t start = (int32_t)runtime.r32(sp + 20);
          const int32_t end = (int32_t)runtime.r32(sp + 16);
          const u32 width_address = runtime.r32(sp + 8), offset_address = runtime.r32(sp + 4);
          if (start < 0 || end < start || end > length ||
              (width_address & 1) || width_address < 0x1000 ||
              !runtime.valid(width_address, 4) ||
              (offset_address & 1) || offset_address < 0x1000 ||
              !runtime.valid(offset_address, 4)) {
            std::fprintf(stderr, "cocaine: invalid 68k StyledLineBreak range or output\n");
            break;
          }
          int32_t width = (int32_t)runtime.r32(width_address);
          int32_t offset = (int32_t)runtime.r32(offset_address);
          int8_t result;
          if (!runtime.quickdraw->styled_line_break(style, bytes, start, end,
                runtime.r32(sp + 12), width, offset, result)) {
            std::fprintf(stderr, "cocaine: 68k StyledLineBreak failed\n");
            break;
          }
          runtime.w32(width_address, (u32)width);
          runtime.w32(offset_address, (u32)offset);
          runtime.w8(sp + size, (u8)result);
        } else {
          if (runtime.r32(port + 104)) {
            std::fprintf(stderr, "cocaine: 68k DrawJust custom drawing procedures are unsupported\n");
            break;
          }
          std::array<int16_t, 2> point = {(int16_t)runtime.r16(port + 48),
                                         (int16_t)runtime.r16(port + 50)};
          std::array<u16, 3> foreground{}, background{};
          runtime.port_colors(port, foreground, background);
          const auto origin = runtime.color_bitmap_origin(port);
          if (!runtime.quickdraw->draw_justified(style, bytes, (int16_t)runtime.r16(sp + 4),
                point, runtime.clip_rectangles(clip, origin[0], origin[1]),
                foreground, background, runtime.color_port_pixels(port))) {
            std::fprintf(stderr, "cocaine: 68k DrawJust failed\n");
            break;
          }
          runtime.w16(port + 48, (u16)point[0]);
          runtime.w16(port + 50, (u16)point[1]);
        }
        m68k_set_reg(M68K_REG_SP, sp + size);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if ((op >= 0xa885 && op <= 0xa88c) || op == 0xa884) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const bool setting = op >= 0xa887 && op <= 0xa88a;
        const bool raw_text = op == 0xa885 || op == 0xa886;
        const u32 size = setting ? 2 : op == 0xa886 ? 10 : op == 0xa885 ? 8 :
                         op == 0xa88c ? 6 : 4;
        if ((sp & 1) || !runtime.valid(sp, size) || !runtime.quickdraw) {
          std::fprintf(stderr, "cocaine: invalid 68k text stack or QuickDraw bridge\n");
          break;
        }
        classic_region::Region clip;
        if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
        const u32 port = runtime.r32(runtime.graf_global);
        const bool mono = runtime.application_mono_port(port);
        if (mono && setting) {
          if (!runtime.mono_port_handles_intact(port)) {
            std::fprintf(stderr, "cocaine: invalid 68k text port\n");
            break;
          }
        } else if (!(mono ? runtime.valid_mono_bitmap_port(port, clip, true)
                          : runtime.valid_color_port(clip))) break;
        if (setting) {
          if (op == 0xa888) runtime.w8(port + 70, (u8)runtime.r16(sp));
          else {
            const u32 offset = op == 0xa887 ? 68 : op == 0xa889 ? 72 : 74;
            runtime.w16(port + offset, runtime.r16(sp));
          }
        } else {
          const ClassicTextStyle style = {(int16_t)runtime.r16(port + 68),
              (int16_t)runtime.r16(port + 74), (int16_t)runtime.r16(port + 72),
              runtime.r8(port + 70)};
          u32 pointer = runtime.r32(sp + (raw_text ? 4 : 0));
          size_t length = 0;
          if (raw_text) {
            const int16_t first = (int16_t)runtime.r16(sp + 2);
            const int16_t count = (int16_t)runtime.r16(sp);
            const int64_t start = (int64_t)pointer + first;
            if (count < 0 || (count && (start < 0x1000 || start > UINT32_MAX ||
                !runtime.valid((u32)start, (u32)count)))) {
              std::fprintf(stderr, "cocaine: invalid 68k %s buffer range\n",
                           op == 0xa885 ? "DrawText" : "TextWidth");
              break;
            }
            pointer = count ? (u32)start : 0;
            length = (size_t)count;
          } else if (pointer < 0x1000 || !runtime.valid(pointer, op == 0xa88b ? 8 : 1) ||
              (op == 0xa88b && (pointer & 1))) {
            std::fprintf(stderr, "cocaine: invalid 68k text pointer\n");
            break;
          }
          if (op == 0xa88b) {
            std::array<int16_t, 4> info{};
            if (!runtime.quickdraw->font_info(style, info)) break;
            for (u32 n = 0; n < info.size(); ++n) runtime.w16(pointer + 2 * n, (u16)info[n]);
          } else {
            if (!raw_text) {
              length = (size_t)runtime.r8(pointer) + 1;
              if (!runtime.valid(pointer, length)) {
                std::fprintf(stderr, "cocaine: invalid 68k Pascal text length\n");
                break;
              }
            }
            const std::span<const u8> text(runtime.memory.data() + pointer, length);
            if (op == 0xa88c || op == 0xa886) {
              int16_t width;
              const bool measured = op == 0xa886
                  ? runtime.quickdraw->text_width(style, text, width)
                  : runtime.quickdraw->string_width(style, text, width);
              if (!measured) {
                std::fprintf(stderr, "cocaine: 68k text measurement failed (trap=0x%04x)\n", op);
                break;
              }
              runtime.w16(sp + (op == 0xa886 ? 8 : 4), (u16)width);
            } else {
              if (runtime.r32(port + 104)) {
                std::fprintf(stderr, "cocaine: 68k text custom drawing procedures are unsupported\n");
                break;
              }
              std::array<int16_t, 2> point = {(int16_t)runtime.r16(port + 48),
                                             (int16_t)runtime.r16(port + 50)};
              std::array<uint16_t, 3> foreground{}, background{};
              runtime.port_colors(port, foreground, background);
              const auto origin = runtime.color_bitmap_origin(port);
              const auto clipping = runtime.clip_rectangles(clip, origin[0], origin[1]);
              const auto draw = [&](const ClassicClip& drawing_clip, std::span<u8> pixels) {
                return op == 0xa885
                    ? runtime.quickdraw->draw_buffer(style, text, point, drawing_clip,
                                                     foreground, background, pixels)
                    : runtime.quickdraw->draw_string(style, text, point, drawing_clip,
                                                     foreground, background, pixels);
              };
              bool drawn;
              u32 base = 0;
              u16 row = 0, width = 0, height = 0;
              if (mono && !runtime.mono_bitmap(port, base, row, width, height, true)) break;
              const size_t used = (width + 7u) / 8;
              if (mono && used > row) {
                if ((style.mode != 1 && style.mode != 3) ||
                    foreground != std::array<u16, 3>{0, 0, 0} ||
                    background != std::array<u16, 3>{0xffff, 0xffff, 0xffff} ||
                    runtime.quickdraw->region_recording()) {
                  std::fprintf(stderr, "cocaine: unsupported 68k text on overlapping bitmap rows\n");
                  break;
                }
                const size_t padded_row = (width + 15u) / 16 * 2;
                std::vector<u8> staging(padded_row * height);
                for (u32 y = 0; y < height; ++y)
                  std::copy_n(runtime.memory.begin() + base + size_t(y) * row, used,
                              staging.begin() + size_t(y) * padded_row);
                const auto before = staging;
                const ClassicClip empty_clip;
                drawn = draw((int16_t)runtime.r16(port + 66) < 0 ? empty_clip : clipping, staging);
                if (drawn) {
                  for (u32 y = 0; y < height && drawn; ++y)
                    for (size_t x = 0; x < used; ++x) {
                      const size_t offset = size_t(y) * padded_row + x;
                      u8 unexpected = style.mode == 1 ? before[offset] & ~staging[offset]
                                                       : staging[offset] & ~before[offset];
                      if (x + 1 == used && (width & 7)) unexpected &= 0xff << (8 - (width & 7));
                      if (unexpected) {
                        std::fprintf(stderr, "cocaine: unsupported 68k text transfer on overlapping rows\n");
                        drawn = false;
                        break;
                      }
                    }
                }
                if (drawn) {
                  // srcOr and srcBic are commutative across aliased destination bits.
                  for (u32 y = 0; y < height; ++y)
                    for (size_t x = 0; x < used; ++x) {
                      const size_t offset = size_t(y) * padded_row + x;
                      u8 delta = style.mode == 1 ? staging[offset] & ~before[offset]
                                                 : before[offset] & ~staging[offset];
                      if (x + 1 == used && (width & 7)) delta &= 0xff << (8 - (width & 7));
                      u8& dst = runtime.memory[base + size_t(y) * row + x];
                      if (style.mode == 1) dst |= delta;
                      else dst &= ~delta;
                    }
                }
              } else {
                drawn = draw(clipping, runtime.color_port_pixels(port));
              }
              if (!drawn) {
                std::fprintf(stderr, "cocaine: 68k text drawing failed (trap=0x%04x)\n", op);
                break;
              }
              runtime.w16(port + 48, (u16)point[0]);
              runtime.w16(port + 50, (u16)point[1]);
            }
          }
        }
        m68k_set_reg(M68K_REG_SP, sp + (setting ? 2 : raw_text ? 8 : 4));
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa858 || op == 0xa85b) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 12)) {
          std::fprintf(stderr, "cocaine: invalid 68k bitwise operation stack\n");
          break;
        }
        const u32 first = runtime.r32(sp), second = runtime.r32(sp + 4);
        runtime.w32(sp + 8, op == 0xa858 ? first & second : first | second);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa800) {
        const u32 selector = m68k_get_reg(nullptr, M68K_REG_D0);
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (selector == 0x000c0008) {
          if ((sp & 1) || !runtime.valid(sp, 4)) {
            std::fprintf(stderr, "cocaine: invalid 68k SndSoundManagerVersion stack\n");
            break;
          }
          runtime.w32(sp, 0x03008000);
        } else if (ClassicSoundInput::handles(selector)) {
          u32 popped = 0;
          if (!sound_input.dispatch(selector, sp, popped)) break;
          m68k_set_reg(M68K_REG_SP, sp + popped);
        } else if (selector == 0x08040014) {
          if ((sp & 1) || !runtime.valid(sp, 18)) {
            std::fprintf(stderr, "cocaine: invalid 68k SndRecord stack\n");
            break;
          }
          const u32 output = runtime.r32(sp);
          int error = 0;
          if ((output & 1) || output < 0x1000 || !runtime.valid(output, 4) ||
              (output < (u64)sp + 18 && (u64)output + 4 > sp)) error = -50;
          else if (runtime.r32(sp + 12)) {
            std::fprintf(stderr, "cocaine: SndRecord custom modal filters are unsupported\n");
            error = -4;
          }
          std::vector<u8> samples;
          u32 handle = !error ? runtime.r32(output) : 0;
          const int capacity = handle ? runtime.handle_size(handle) : 42 + 60 * 22050;
          if (!error && capacity < 0) error = -109;
          if (!error && capacity <= 42) error = -108;
          const size_t limit = capacity > 42 ? std::min<size_t>(capacity - 42, 60 * 22050) : 0;
          if (!error) error = sound_recording_dialog ? sound_recording_dialog(samples, limit) : -4;
          if (!error && (samples.empty() || samples.size() > limit)) error = -50;
          if (!error) {
            const u32 size = handle ? (u32)capacity : 42 + (u32)samples.size();
            if (!handle) error = runtime.new_handle(size, sp, false, handle);
            if (!error) {
              const u32 data = runtime.r32(handle);
              std::fill_n(runtime.memory.begin() + data, size, 0x80);
              std::fill_n(runtime.memory.begin() + data, 42, 0);
              runtime.w16(data, 1);
              runtime.w16(data + 2, 1);
              runtime.w16(data + 4, 5);
              runtime.w32(data + 6, 0x80);
              runtime.w16(data + 10, 1);
              runtime.w16(data + 12, 0x8051);
              runtime.w32(data + 16, 20);
              runtime.w32(data + 24, (u32)samples.size());
              runtime.w32(data + 28, 22050u << 16);
              runtime.w8(data + 41, 60);
              std::copy(samples.begin(), samples.end(), runtime.memory.begin() + data + 42);
              runtime.w32(output, handle);
            }
          }
          if (error && error != -128)
            std::fprintf(stderr, "cocaine: SndRecord returned %d\n", error);
          runtime.w16(sp + 16, (u16)error);
          m68k_set_reg(M68K_REG_SP, sp + 16);
        } else if (selector == 0x022c0018) {
          if ((sp & 1) || !runtime.valid(sp, 6)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetDefaultOutputVolume stack\n");
            break;
          }
          const u32 output = runtime.r32(sp);
          const bool valid_output = !(output & 1) && output >= 0x1000 &&
                                    runtime.valid(output, 4) &&
                                    !(output < (u64)sp + 6 && (u64)output + 4 > sp);
          if (valid_output) runtime.w32(output, runtime.default_output_volume);
          runtime.w16(sp + 4, valid_output ? 0 : (u16)-50);
          m68k_set_reg(M68K_REG_SP, sp + 4);
        } else if (selector == 0x02300018) {
          if ((sp & 1) || !runtime.valid(sp, 6)) {
            std::fprintf(stderr, "cocaine: invalid 68k SetDefaultOutputVolume stack\n");
            break;
          }
          runtime.default_output_volume = runtime.r32(sp);
          for (auto& channel : runtime.sound_channels) runtime.update_sound_gain(channel);
          runtime.w16(sp + 4, 0);
          m68k_set_reg(M68K_REG_SP, sp + 4);
        } else if (selector == 0x00200008) {
          if ((sp & 1) || !runtime.valid(sp, 10)) {
            std::fprintf(stderr, "cocaine: invalid 68k SndPlayDoubleBuffer stack\n");
            break;
          }
          const u32 header = runtime.r32(sp);
          SoundChannel* channel = runtime.sound_channel(runtime.r32(sp + 4));
          int error = channel ? 0 : -205;
          if (!error && runtime.sound_busy(*channel)) error = -209;
          if (!error && ((header & 1) || header < 0x1000 || !runtime.valid(header, 24)))
            error = -50;
          if (!error) {
            const u32 channels = runtime.r16(header), bits = runtime.r16(header + 2);
            const u32 rate = runtime.r32(header + 8), callback = runtime.r32(header + 20);
            const u32 first = runtime.r32(header + 12), second = runtime.r32(header + 16);
            if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16) ||
                runtime.r16(header + 4) != 0 || rate < 1000u * 65536u ||
                (callback & 1) || callback < 0x1000 || !runtime.valid(callback, 2) ||
                first == second) {
              error = -50;
            } else if (!runtime.double_buffer_output || !*runtime.double_buffer_output) {
              error = -4;
            } else {
              channel->double_channels = channels;
              channel->double_bits = bits;
              channel->double_buffers = {first, second};
              channel->double_callback = callback;
              channel->double_playback = (*runtime.double_buffer_output)(
                  rate / 65536.0, runtime.sound_gain(*channel, false),
                  runtime.sound_gain(*channel, true));
              if (!channel->double_playback) {
                error = -4;
              } else if (!runtime.submit_double_buffer(*channel, 0) ||
                         !runtime.submit_double_buffer(*channel, 1)) {
                error = -50;
              } else if (!channel->double_playback->start()) {
                error = -4;
              }
              if (error && channel->double_playback) {
                channel->double_playback->stop();
                channel->double_playback.reset();
              }
            }
          }
          runtime.w16(sp + 8, (u16)error);
          m68k_set_reg(M68K_REG_SP, sp + 8);
        } else if (selector == 0x00100008 || selector == 0x05100008) {
          if ((sp & 1) || !runtime.valid(sp, 12)) {
            std::fprintf(stderr, "cocaine: invalid 68k SndChannelStatus stack\n");
            break;
          }
          const u32 status = runtime.r32(sp);
          const u16 length = runtime.r16(sp + 4);
          SoundChannel* channel = runtime.sound_channel(runtime.r32(sp + 6));
          int error = 0;
          if (!channel || length < 24 || (status & 1) || status < 0x1000 ||
              !runtime.valid(status, 24) ||
              (status < (u64)sp + 12 && (u64)status + 24 > sp) ||
              (status < (u64)channel->address + 36 + (u64)channel->capacity * 8 &&
               (u64)status + 24 > channel->address)) {
            error = -50;
          } else {
            for (u32 i = 0; i < 24; ++i) runtime.w8(status + i, 0);
            if (channel->playback) {
              runtime.w32(status + 4, channel->playback->end_time());
              runtime.w32(status + 8, channel->playback->current_time());
            }
            runtime.w8(status + 12, runtime.sound_busy(*channel));
            runtime.w32(status + 16, channel->attributes);
          }
          runtime.w16(sp + 10, (u16)error);
          m68k_set_reg(M68K_REG_SP, sp + 10);
        } else {
          std::fprintf(stderr, "cocaine: unsupported 68k SoundDispatch selector 0x%08x\n",
                       selector);
          break;
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa85d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 10)) {
          std::fprintf(stderr, "cocaine: invalid 68k BitTst stack\n");
          break;
        }
        const u32 base = runtime.r32(sp + 4);
        const int32_t bit = (int32_t)runtime.r32(sp);
        const int64_t offset = bit / 8 - (bit < 0 && bit % 8 != 0);
        const int64_t address = (int64_t)base + offset;
        if (!base || !runtime.valid(base, 1) || address < 0 ||
            address > UINT32_MAX || !runtime.valid((u32)address, 1)) {
          std::fprintf(stderr, "cocaine: invalid 68k BitTst pointer 0x%08x bit=%d\n",
                       base, bit);
          break;
        }
        const u8 mask = (u8)(0x80u >> ((u32)bit & 7));
        runtime.write_boolean(sp + 8, (runtime.r8((u32)address) & mask) != 0);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa807) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 16)) {
          std::fprintf(stderr, "cocaine: invalid 68k SndNewChannel stack\n");
          break;
        }
        const u32 output = runtime.r32(sp + 10);
        const bool valid_output = !(output & 1) && output >= 0x1000 &&
                                  runtime.valid(output, 4) &&
                                  !(output < (u64)sp + 16 && (u64)output + 4 > sp);
        int error = valid_output ? 0 : -50;
        const u32 callback = runtime.r32(sp);
        const u32 attributes = runtime.r32(sp + 4);
        const int16_t synth = (int16_t)runtime.r16(sp + 8);
        if (!error && (!sound_manager_output || synth != 5)) error = -4;
        if (!error && callback && ((callback & 1) || callback < 0x1000 ||
                                   !runtime.valid(callback, 2))) error = -50;
        u32 channel = valid_output ? runtime.r32(output) : 0;
        const bool owned = channel == 0;
        u16 capacity = 128;
        if (!error && !owned) {
          if ((channel & 1) || channel < 0x1000 || !runtime.valid(channel, 36)) {
            error = -205;
          } else {
            capacity = runtime.r16(channel + 30);
            if (!capacity || capacity > 32767 || !runtime.valid(channel, 36 + (u64)capacity * 8) ||
                runtime.sound_channel(channel) ||
                (channel < (u64)sp + 16 && (u64)channel + 36 + (u64)capacity * 8 > sp) ||
                (output < (u64)channel + 36 + (u64)capacity * 8 &&
                 (u64)output + 4 > channel))
              error = -205;
          }
        }
        if (!error && owned)
          error = runtime.new_pointer(36 + 128 * 8, sp, true, true, channel);
        if (!error && owned && output < (u64)channel + 36 + 128 * 8 &&
            (u64)output + 4 > channel) {
          runtime.pointer_operation(channel, true);
          error = -50;
        }
        if (!error) {
          runtime.w32(channel, 0);
          runtime.w32(channel + 4, 0);
          runtime.w32(channel + 8, callback);
          runtime.w32(channel + 12, 0);
          runtime.w32(channel + 16, 0);
          runtime.w16(channel + 28, 1);
          runtime.w16(channel + 30, capacity);
          runtime.w16(channel + 32, 0);
          runtime.w16(channel + 34, 0);
          SoundChannel entry{};
          entry.address = channel;
          entry.callback = callback;
          entry.attributes = attributes;
          entry.owned = owned;
          entry.capacity = capacity;
          runtime.sound_channels.push_back(std::move(entry));
          runtime.w32(output, channel);
        }
        runtime.w16(sp + 14, (u16)error);
        const char* trace_sound = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
        if (error || !trace_sound || std::strcmp(trace_sound, "0") != 0)
          std::fprintf(stderr, "cocaine: 68k SndNewChannel synth=%d attributes=0x%08x "
                       "channel=0x%08x result=%d\n", synth, attributes, channel, error);
        m68k_set_reg(M68K_REG_SP, sp + 14);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa801 || op == 0xa803 || op == 0xa804) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 args = op == 0xa801 ? 6 : op == 0xa803 ? 10 : 8;
        if ((sp & 1) || !runtime.valid(sp, args + 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k Sound Manager stack\n");
          break;
        }
        const u32 address = runtime.r32(sp + (op == 0xa801 ? 2 : op == 0xa803 ? 6 : 4));
        SoundChannel* channel = runtime.sound_channel(address);
        int error = channel ? 0 : -50;
        if (!error && op == 0xa801) {
          const bool quiet = runtime.r8(sp) != 0;
          if (!quiet && runtime.sound_busy(*channel)) {
            error = -4;
          } else {
            if (channel->playback) channel->playback->stop();
            if (channel->double_playback) channel->double_playback->stop();
            const bool owned = channel->owned;
            std::erase_if(runtime.sound_channels, [address](const SoundChannel& value) {
              return value.address == address;
            });
            if (owned) error = runtime.pointer_operation(address, true);
          }
        } else if (!error) {
          const u32 command_address = runtime.r32(sp + (op == 0xa803 ? 2 : 0));
          if ((command_address & 1) || command_address < 0x1000 ||
              !runtime.valid(command_address, 8)) {
            error = -50;
          } else {
            const SoundCommand command{runtime.r16(command_address), runtime.r16(command_address + 2),
                                       runtime.r32(command_address + 4)};
            error = op == 0xa803 ? runtime.queue_sound_command(*channel, command)
                                 : runtime.sound_command(*channel, command, true);
            if (error)
              std::fprintf(stderr, "cocaine: 68k %s command=%u param1=%u param2=0x%08x "
                           "failed (%d)\n", op == 0xa803 ? "SndDoCommand" : "SndDoImmediate",
                           command.code, command.param1, command.param2, error);
          }
        }
        runtime.w16(sp + args, (u16)error);
        m68k_set_reg(M68K_REG_SP, sp + args);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8ae) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k EmptyRect stack\n");
          break;
        }
        const u32 rect = runtime.r32(sp);
        if ((rect & 1) || rect < 0x1000 || !runtime.valid(rect, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k EmptyRect rectangle 0x%08x\n", rect);
          break;
        }
        const bool empty = (int16_t)runtime.r16(rect + 4) <= (int16_t)runtime.r16(rect) ||
                           (int16_t)runtime.r16(rect + 6) <= (int16_t)runtime.r16(rect + 2);
        runtime.write_boolean(sp + 4, empty);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8a7) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.set_rect(sp)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8a8 || op == 0xa8a9) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.offset_rect(sp, op == 0xa8a9)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8aa) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.sect_rect(sp)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9ea) {
        if (!runtime.standard_file(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9eb) {
        if (!runtime.sane(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa86a || op == 0xa86b) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s stack\n",
                       op == 0xa86a ? "HiWord" : "LoWord");
          break;
        }
        runtime.w16(sp + 4, runtime.r16(sp + (op == 0xa86b ? 2 : 0)));
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa869) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k FixRatio stack\n");
          break;
        }
        const int16_t denominator = (int16_t)runtime.r16(sp);
        const int16_t numerator = (int16_t)runtime.r16(sp + 2);
        if (!denominator) {
          std::fprintf(stderr, "cocaine: 68k FixRatio denominator is zero\n");
          break;
        }
        const int64_t ratio = ((int64_t)numerator * 65536) / denominator;
        const int32_t result = (int32_t)std::clamp<int64_t>(
            ratio, INT32_MIN, INT32_MAX);
        runtime.w32(sp + 4, (u32)result);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_D0, (u32)result);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa83f) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k Long2Fix stack\n");
          break;
        }
        const u32 result = runtime.r32(sp) << 16;
        runtime.w32(sp + 4, result);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_D0, result);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa868) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 12)) {
          std::fprintf(stderr, "cocaine: invalid 68k FixMul stack\n");
          break;
        }
        const int64_t left = (int32_t)runtime.r32(sp + 4);
        const int64_t right = (int32_t)runtime.r32(sp);
        const int64_t product = left * right;
        int64_t result = product / 65536;
        if (product < 0 && product % 65536) --result;
        const u32 fixed = (u32)result;
        runtime.w32(sp + 8, fixed);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_D0, fixed);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa840) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k Fix2Long stack\n");
          break;
        }
        const int64_t fixed = (int32_t)runtime.r32(sp);
        const int64_t rounded = fixed + 0x8000;
        int64_t result = rounded / 65536;
        if (rounded < 0 && rounded % 65536) --result;
        const u32 integer = (u32)(int32_t)result;
        runtime.w32(sp + 4, integer);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_D0, integer);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa924) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.window_port || (sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k FrontWindow stack or window manager state\n");
          break;
        }
        runtime.w32(sp, runtime.front_window);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa92c) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 10)) {
          std::fprintf(stderr, "cocaine: invalid 68k FindWindow stack\n");
          break;
        }
        const u32 output = runtime.r32(sp);
        if ((output & 1) || output < 0x1000 || !runtime.valid(output, 4) ||
            (output < sp + 10 && (u64)output + 4 > sp)) {
          std::fprintf(stderr, "cocaine: invalid 68k FindWindow output\n");
          break;
        }
        const int16_t v = (int16_t)runtime.r16(sp + 4);
        const int16_t h = (int16_t)runtime.r16(sp + 6);
        u16 part = 0;
        u32 window = 0;
        if (runtime.close_event_window && runtime.known_window(runtime.close_event_window) &&
            runtime.memory[runtime.close_event_window + 110] &&
            runtime.memory[runtime.close_event_window + 112] &&
            h == runtime.close_event_h && v == runtime.close_event_v) {
          part = 6;
          window = runtime.close_event_window;
        } else if (v >= 0 && v < 20 && h >= 0 && h < runtime.screen_width) {
          part = 1;
        } else {
          if (!runtime.window_list_intact()) {
            std::fprintf(stderr, "cocaine: invalid 68k FindWindow window list\n");
            break;
          }
          auto in_content = [&](u32 candidate, u32 handle) {
            if (!runtime.memory[candidate + 110]) return true;
            classic_region::Region content;
            if (runtime.r32(candidate + 118) != handle || !runtime.read_region(handle, content)) {
              std::fprintf(stderr, "cocaine: invalid 68k FindWindow content region\n");
              return false;
            }
            if (classic_region::contains_point(content, h, v)) {
              part = 3;
              window = candidate;
            }
            return true;
          };
          if (runtime.app_window &&
              !in_content(runtime.app_window, runtime.window_content_region)) break;
          bool valid = true;
          for (auto it = runtime.retained_windows.rbegin();
               !window && it != runtime.retained_windows.rend(); ++it) {
            if (!in_content(it->address, it->content)) {
              valid = false;
              break;
            }
          }
          if (!valid) break;
        }
        runtime.w32(output, window);
        runtime.w16(sp + 8, part);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa905 || op == 0xa926) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.begin_region_drag(sp, op == 0xa905)) break;
        m68k_set_reg(M68K_REG_SP, sp + 22);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa91e) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 10)) {
          std::fprintf(stderr, "cocaine: invalid 68k TrackGoAway stack\n");
          break;
        }
        const int16_t v = (int16_t)runtime.r16(sp), h = (int16_t)runtime.r16(sp + 2);
        const u32 window = runtime.r32(sp + 4);
        if (!runtime.known_window(window)) {
          std::fprintf(stderr, "cocaine: invalid 68k TrackGoAway window\n");
          break;
        }
        if (!integrated || runtime.close_event_window != window ||
            runtime.close_event_h != h || runtime.close_event_v != v) {
          std::fprintf(stderr, "cocaine: 68k TrackGoAway requires a native close-box event\n");
          break;
        }
        runtime.close_event_window = 0;
        runtime.write_boolean(sp + 8, runtime.memory[window + 110] &&
                                       runtime.memory[window + 112]);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa915 || op == 0xa916) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.set_window_visible(sp, op == 0xa915)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa91f || op == 0xa920) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.order_window(sp, op == 0xa91f)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa919 || op == 0xa91a) {
        if (!runtime.window_title(m68k_get_reg(nullptr, M68K_REG_SP), op == 0xa91a)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa91d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.set_window_size(sp)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa91b) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.move_window(sp)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa91c) {
        if (!runtime.hilite_window(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa917 || op == 0xa918) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.window_refcon(sp, op == 0xa918)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa922 || op == 0xa923) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.window_update(sp, op == 0xa922)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op >= 0xa927 && op <= 0xa92a) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.change_window_update(sp, op == 0xa928 || op == 0xa92a,
                                          op == 0xa927 || op == 0xa928)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa908) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6) ||
            !runtime.set_window_visible(sp + 2, runtime.memory[sp] != 0)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa45 || op == 0xa913) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (trace && !(sp & 1) && runtime.valid(sp, 30))
          std::fprintf(stderr, "68k %s storage=%08x bounds=%08x title=%08x "
                       "visible=%u proc=%d behind=%08x goaway=%u refcon=%08x\n",
                       op == 0xa913 ? "NewWindow" : "NewCWindow",
                       runtime.r32(sp + 22), runtime.r32(sp + 18), runtime.r32(sp + 14),
                       runtime.r8(sp + 12), (int16_t)runtime.r16(sp + 10),
                       runtime.r32(sp + 6), runtime.r8(sp + 4), runtime.r32(sp));
        // Approximate the monochrome API with the existing color-window machinery.
        if (!runtime.new_color_window(sp, op == 0xa913)) break;
        m68k_set_reg(M68K_REG_SP, sp + 26);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa46 || op == 0xa9bd) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.get_new_color_window(sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 10);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa914 || op == 0xa92d) {
        if (!runtime.dispose_window(m68k_get_reg(nullptr, M68K_REG_SP), op == 0xa914)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa92e || op == 0xa92f) {
        if (!runtime.window_picture(m68k_get_reg(nullptr, M68K_REG_SP), op == 0xa92e)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa204 || op == 0xa004) {
        const u32 pb = m68k_get_reg(nullptr, M68K_REG_A0);
        if ((pb & 1) || pb < 0x1000 || !runtime.valid(pb, 30) ||
            runtime.r16(pb + 24) != (u16)-4 || runtime.r16(pb + 26) != 2) {
          if (!(pb & 1) && pb >= 0x1000 && runtime.valid(pb, 30))
            std::fprintf(stderr, "cocaine: unsupported 68k device control request "
                                 "refnum=%d code=%d immediate=%d\n",
                         (int)(int16_t)runtime.r16(pb + 24),
                         (int)(int16_t)runtime.r16(pb + 26), op == 0xa204);
          else
            std::fprintf(stderr, "cocaine: invalid 68k device control parameter block 0x%08x\n", pb);
          break;
        }
        runtime.memory[0x260] = (runtime.memory[0x260] & ~7u) | (runtime.r16(pb + 28) & 7);
        runtime.w16(pb + 16, 0);
        if (!sound_output && !runtime.sound_warning) {
          std::fprintf(stderr, "cocaine: 68k sound volume recorded; sound playback is not supported\n");
          runtime.sound_warning = true;
        }
        m68k_set_reg(M68K_REG_D0, 0);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | 4u);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa033 || op == 0xa034) {
        const int error = runtime.vbl.operation(m68k_get_reg(nullptr, M68K_REG_A0), op == 0xa033);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error < 0 ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa9b1) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k CreateResFile stack\n");
          break;
        }
        if (!runtime.create_resource_file(runtime.r32(sp))) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa997) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k OpenResFile stack\n");
          break;
        }
        const u32 name = runtime.r32(sp);
        if (name < 0x1000 || !runtime.valid(name, 1) ||
            !runtime.valid(name, (u32)runtime.r8(name) + 1)) {
          std::fprintf(stderr, "cocaine: invalid 68k OpenResFile filename\n");
          break;
        }
        std::vector<u8> filename(runtime.r8(name));
        for (u32 n = 0; n < filename.size(); ++n) filename[n] = runtime.r8(name + 1 + n);
        u16 reference;
        if (!runtime.open_resource_file(filename, reference)) break;
        runtime.w16(sp + 4, reference);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa99b) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k SetResLoad stack\n");
          break;
        }
        runtime.memory[0xa5e] = runtime.r8(sp) != 0;
        runtime.w16(0xa60, 0);
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa99c) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k CountResources stack\n");
          break;
        }
        const u32 type = runtime.r32(sp);
        if (type == 0x43555253 && runtime.quickdraw) {
          std::fprintf(stderr, "cocaine: 68k CountResources cannot enumerate Leopard-backed system cursors\n");
          break;
        }
        const auto count = runtime.count_resources(type);
        if (count > INT16_MAX) {
          std::fprintf(stderr, "cocaine: 68k CountResources result exceeds a signed word\n");
          break;
        }
        runtime.w16(sp + 4, (u16)count);
        runtime.w16(0xa60, 0);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9a2) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k LoadResource stack\n");
          break;
        }
        const u32 handle = runtime.r32(sp);
        const auto entry = std::find_if(runtime.resource_handles.begin(), runtime.resource_handles.end(),
            [handle](const LoadedResource& item) { return item.handle == handle; });
        if (entry == runtime.resource_handles.end()) {
          std::fprintf(stderr, "cocaine: 68k LoadResource handle 0x%08x is not a resource\n", handle);
          runtime.w16(0xa60, (u16)-192);
        } else {
          u32 loaded_handle;
          if (!runtime.get_resource(*entry->resource, loaded_handle)) break;
          runtime.w16(0xa60, 0);
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9a1 || op == 0xa820) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 12)) {
          std::fprintf(stderr, "cocaine: invalid 68k named resource lookup stack\n");
          break;
        }
        const u32 name = runtime.r32(sp), type = runtime.r32(sp + 4);
        if (name < 0x1000 || !runtime.valid(name, 1) ||
            !runtime.valid(name + 1, runtime.memory[name])) {
          std::fprintf(stderr, "cocaine: invalid 68k named resource lookup name\n");
          break;
        }
        const ClassicResource* resource = nullptr;
        if (!runtime.find_named_resource(type,
                std::span<const u8>(runtime.memory.data() + name + 1, runtime.memory[name]),
                op == 0xa820, resource)) break;
        u32 handle = 0;
        if (resource && !runtime.get_resource(*resource, handle, {}, false,
                                              runtime.memory[0xa5e] != 0)) break;
        runtime.w32(sp + 8, handle);
        runtime.w16(0xa60, resource ? 0 : (u16)-192);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9a0 || op == 0xa81f || op == 0xa99d ||
                 op == 0xa9b9 || op == 0xa9ba || op == 0xa9bc ||
                 op == 0xa9b8 || op == 0xa9bb) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const bool indexed = op == 0xa99d;
        const u32 argument_size = op == 0xa9a0 || op == 0xa81f || indexed ? 6 : 2;
        if ((sp & 1) || !runtime.valid(sp, argument_size + 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k resource lookup stack\n");
          break;
        }
        const u16 id = runtime.r16(sp);
        const u32 type = argument_size == 6 ? runtime.r32(sp + 2) :
                         op == 0xa9ba ? 0x53545220 :
                         op == 0xa9bc ? 0x50494354 :
                         op == 0xa9b8 ? 0x50415420 :
                         op == 0xa9bb ? 0x49434f4e : 0x43555253;
        const ClassicResource* resource = nullptr;
        if (indexed) {
          resource = runtime.indexed_resource(type, (int16_t)id);
        } else {
          resource = op == 0xa81f ? runtime.find_current_resource(type, id)
                                   : runtime.find(type, id, true);
        }
        u32 handle = 0;
        if (resource) {
          if (!runtime.get_resource(*resource, handle, {}, false, runtime.memory[0xa5e] != 0)) break;
        } else if (indexed) {
          if ((int16_t)id > 0 && type == 0x43555253 && runtime.quickdraw) {
            std::fprintf(stderr, "cocaine: 68k GetIndResource cannot enumerate Leopard-backed system cursors\n");
            break;
          }
          std::fprintf(stderr, "cocaine: 68k resource 0x%08x index %d not in modeled resource maps\n",
                       type, (int)(int16_t)id);
        } else if (op != 0xa81f && type == 0x43555253 && runtime.quickdraw) {
          if (!runtime.get_system_cursor(id, handle, runtime.memory[0xa5e] != 0)) break;
          if (!handle)
            std::fprintf(stderr, "cocaine: 68k cursor ID %d not available in application or Leopard\n",
                         (int)(int16_t)id);
        } else {
          std::fprintf(stderr, "cocaine: 68k resource 0x%08x ID %d not in %s\n",
                       type, (int)(int16_t)id, op == 0xa81f ? "current resource file" :
                       "resource search chain (system resources unavailable)");
        }
        runtime.w32(sp + argument_size, handle);
        runtime.w16(0xa60, (indexed || op == 0xa9ba) && !resource ? (u16)-192 : 0);
        m68k_set_reg(M68K_REG_SP, sp + argument_size);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa09 || op == 0xaa0a || op == 0xaa0b) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = op == 0xaa09 ? 8 : 4;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k pixel pattern copy stack\n");
          break;
        }
        u32 target = runtime.r32(sp), source = runtime.r32(sp + (op == 0xaa09 ? 4 : 0));
        if (op != 0xaa09) {
          const u32 port = runtime.graf_initialized ? runtime.r32(runtime.graf_global) : 0;
          const auto found = std::find_if(runtime.color_ports.begin(), runtime.color_ports.end(),
              [port](const ColorPort& item) { return item.address == port; });
          if (found == runtime.color_ports.end() || !runtime.color_port_handles_intact(*found)) {
            std::fprintf(stderr, "cocaine: 68k PenPixPat/BackPixPat requires a managed color port\n");
            break;
          }
          target = found->handles[op == 0xaa0a ? 5 : 4];
        }
        if (!runtime.copy_pixel_pattern(sp, source, target)) break;
        m68k_set_reg(M68K_REG_SP, sp + size);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa07 || op == 0xaa08 || op == 0xaa0c || op == 0xaa0d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = op == 0xaa0c ? 6 : op == 0xaa0d ? 8 : 4;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k pixel pattern stack\n");
          break;
        }
        if (op == 0xaa07 || op == 0xaa0d) {
          std::array<u16, 3> color{};
          if (op == 0xaa0d) {
            const u32 address = runtime.r32(sp);
            if ((address & 1) || !runtime.valid(address, 6)) {
              std::fprintf(stderr, "cocaine: invalid 68k MakeRGBPat color\n");
              break;
            }
            for (unsigned i = 0; i < 3; ++i) color[i] = runtime.r16(address + 2 * i);
          }
          ClassicPixelPattern parts;
          if (!runtime.quickdraw) {
            std::fprintf(stderr, "cocaine: 68k pixel pattern allocation requires QuickDraw bridge\n");
            break;
          }
          if (!runtime.quickdraw->make_pixel_pattern(op == 0xaa0d ? &color : nullptr,
                                                     parts)) break;
          if (op == 0xaa07) {
            u32 handle;
            if (!runtime.allocate_pixel_pattern(sp, parts, handle)) break;
            runtime.w32(sp, handle);
          } else {
            if (!runtime.replace_pixel_pattern(sp, runtime.r32(sp + 4), parts)) break;
            m68k_set_reg(M68K_REG_SP, sp + 8);
          }
        } else if (op == 0xaa0c) {
          u32 handle;
          if (!runtime.get_pixel_pattern(sp, runtime.r16(sp), handle)) break;
          runtime.w32(sp + 2, handle);
          m68k_set_reg(M68K_REG_SP, sp + 2);
        } else {
          if (!runtime.dispose_pixel_pattern(runtime.r32(sp))) break;
          m68k_set_reg(M68K_REG_SP, sp + 4);
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa1e || op == 0xaa1f || op == 0xaa25) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = op == 0xaa1e ? 6 : op == 0xaa1f ? 8 : 4;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k color icon stack\n");
          break;
        }
        if (op == 0xaa1e) {
          u32 handle;
          if (!runtime.get_color_icon(sp, runtime.r16(sp), handle)) break;
          runtime.w32(sp + 2, handle);
          m68k_set_reg(M68K_REG_SP, sp + 2);
        } else if (op == 0xaa1f) {
          if (!runtime.plot_color_icon(sp, runtime.r32(sp), runtime.r32(sp + 4))) break;
          m68k_set_reg(M68K_REG_SP, sp + 8);
        } else {
          if (!runtime.dispose_color_icon(runtime.r32(sp))) break;
          m68k_set_reg(M68K_REG_SP, sp + 4);
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa1b || op == 0xaa1c || op == 0xaa26) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, op == 0xaa1b ? 6 : 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k color cursor stack\n");
          break;
        }
        if (op == 0xaa1b) {
          u32 handle;
          if (!runtime.get_color_cursor(sp, runtime.r16(sp), handle)) break;
          runtime.w32(sp + 2, handle);
          m68k_set_reg(M68K_REG_SP, sp + 2);
        } else {
          if (op == 0xaa1c ? !runtime.set_color_cursor(runtime.r32(sp))
                           : !runtime.dispose_color_cursor(runtime.r32(sp))) break;
          m68k_set_reg(M68K_REG_SP, sp + 4);
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa994) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k CurResFile stack\n");
          break;
        }
        runtime.w16(sp, runtime.r16(0xa5a));
        runtime.w16(0xa60, 0);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa998) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k UseResFile stack\n");
          break;
        }
        const u16 reference = runtime.r16(sp);
        if (reference == kApplicationResourceFile || (reference == 0 && runtime.quickdraw) ||
            std::any_of(runtime.resource_files.begin(), runtime.resource_files.end(),
                        [reference](const OpenResourceFile& file) { return file.reference == reference; })) {
          runtime.w16(0xa5a, reference);
          runtime.w16(0xa60, 0);
        } else {
          runtime.w16(0xa60, (u16)-193);
        }
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9a8) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 16)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetResInfo stack\n");
          break;
        }
        const u32 handle = runtime.r32(sp + 12);
        const auto entry = std::find_if(runtime.resource_handles.begin(), runtime.resource_handles.end(),
            [handle](const LoadedResource& resource) { return resource.handle == handle; });
        const bool found = entry != runtime.resource_handles.end() &&
                           runtime.r32(handle) == entry->address;
        if (found) {
          const auto& resource = *entry->resource;
          const u32 name = runtime.r32(sp), type = runtime.r32(sp + 4), id = runtime.r32(sp + 8);
          const auto valid_output = [&](u32 address, u32 size) {
            return address >= 0x1000 && runtime.valid(address, size) &&
                   ((u64)address >= (u64)sp + 16 || (u64)address + size <= sp);
          };
          if (resource.name.size() > 255 || (id & 1) || (type & 1) ||
              !valid_output(id, 2) || !valid_output(type, 4) ||
              !valid_output(name, (u32)resource.name.size() + 1)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetResInfo outputs or resource name\n");
            break;
          }
          runtime.w16(id, resource.id);
          runtime.w32(type, resource.type);
          runtime.w8(name, (u8)resource.name.size());
          for (u32 i = 0; i < resource.name.size(); ++i)
            runtime.w8(name + 1 + i, resource.name[i]);
        } else {
          std::fprintf(stderr, "cocaine: 68k GetResInfo handle 0x%08x is not a valid resource\n", handle);
        }
        runtime.w16(0xa60, found ? 0 : (u16)-192);
        m68k_set_reg(M68K_REG_SP, sp + 16);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9a6) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetResAttrs stack\n");
          break;
        }
        const u32 handle = runtime.r32(sp);
        const auto entry = std::find_if(runtime.resource_handles.begin(), runtime.resource_handles.end(),
            [handle](const LoadedResource& resource) { return resource.handle == handle; });
        const bool found = entry != runtime.resource_handles.end() &&
                           runtime.r32(handle) == entry->address;
        runtime.w16(sp + 4, found ? entry->resource->attributes : 0);
        runtime.w16(0xa60, found ? 0 : (u16)-192);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9a5) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetResourceSizeOnDisk stack\n");
          break;
        }
        const u32 handle = runtime.r32(sp);
        const auto entry = std::find_if(runtime.resource_handles.begin(), runtime.resource_handles.end(),
            [handle](const LoadedResource& resource) { return resource.handle == handle; });
        const bool found = entry != runtime.resource_handles.end() &&
                           runtime.r32(handle) == entry->address;
        // Resource forks are read-only: the parsed disk length stays authoritative
        // when the in-memory handle is resized, purged, or never loaded.
        runtime.w32(sp + 4, found ? entry->resource->size : UINT32_MAX);
        runtime.w16(0xa60, found ? 0 : (u16)-192);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9a4) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k HomeResFile stack\n");
          break;
        }
        const u32 handle = runtime.r32(sp);
        const auto entry = std::find_if(runtime.resource_handles.begin(), runtime.resource_handles.end(),
                                        [handle](const LoadedResource& resource) {
                                          return resource.handle == handle;
                                        });
        const bool found = entry != runtime.resource_handles.end() &&
                           runtime.r32(handle) == entry->address;
        u16 reference = 0;
        if (found && !entry->system) {
          const auto source = runtime.resource_source(*entry->resource);
          if (source.first < 0) {
            std::fprintf(stderr, "cocaine: 68k HomeResFile resource has no open source fork\n");
            break;
          }
          reference = source.second;
        }
        runtime.w16(sp + 4, found ? reference : (u16)-1);
        runtime.w16(0xa60, found ? 0 : (u16)-192);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9af) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k ResError stack\n");
          break;
        }
        runtime.w16(sp, runtime.r16(0xa60));
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9a3 || op == 0xa992) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k resource handle stack\n");
          break;
        }
        if (!(op == 0xa9a3 ? runtime.release_resource(runtime.r32(sp))
                           : runtime.detach_resource(runtime.r32(sp)))) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa86e) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k InitGraf stack\n");
          break;
        }
        if (!runtime.init_graf(runtime.r32(sp), m68k_get_reg(nullptr, M68K_REG_A5), sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa875) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.graf_initialized || (sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k SetPortBits stack or QuickDraw state\n");
          break;
        }
        const u32 bitmap = runtime.r32(sp), port = runtime.r32(runtime.graf_global);
        if ((bitmap & 1) || bitmap < 0x1000 || !runtime.valid(bitmap, 14) ||
            (runtime.r16(bitmap + 4) & 0xc000) || !runtime.mono_port_handles_intact(port)) {
          std::fprintf(stderr, "cocaine: invalid 68k SetPortBits bitmap or monochrome port\n");
          break;
        }
        std::array<u8, 14> bytes{};
        std::copy_n(runtime.memory.begin() + bitmap, bytes.size(), bytes.begin());
        std::copy(bytes.begin(), bytes.end(), runtime.memory.begin() + port + 2);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa876 || op == 0xa877) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!(op == 0xa876 ? runtime.port_size(sp) : runtime.move_port_to(sp, trace))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa870 || op == 0xa871 || op == 0xa878) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k coordinate trap stack\n");
          break;
        }
        if (op == 0xa878) {
          if (!runtime.set_color_origin(sp, (int16_t)runtime.r16(sp + 2),
                                       (int16_t)runtime.r16(sp))) break;
        } else {
          const u32 point = runtime.r32(sp);
          if ((point & 1) || point < 0x1000 || !runtime.valid(point, 4)) {
            std::fprintf(stderr, "cocaine: invalid 68k coordinate point\n");
            break;
          }
          int16_t h, v;
          if (!runtime.screen_port_origin(h, v)) break;
          const int sign = op == 0xa871 ? 1 : -1;
          runtime.w16(point, (u16)(runtime.r16(point) + sign * v));
          runtime.w16(point + 2, (u16)(runtime.r16(point + 2) + sign * h));
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa86d || op == 0xa86f || op == 0xa87d ||
                 op == 0xa873 || op == 0xa874 ||
                 op == 0xaa00 || op == 0xaa01 || op == 0xaa02) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.graf_initialized || (sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k graphics-port trap stack or state\n");
          break;
        }
        const u32 address = runtime.r32(sp);
        if (trace && (op == 0xa873 || op == 0xa874))
          std::fprintf(stderr, "68k %s pc=%08x argument=%08x current=%08x\n",
                       op == 0xa873 ? "SetPort" : "GetPort", pc, address,
                       runtime.r32(runtime.graf_global));
        if (op == 0xa874) {
          if ((address & 1) || address < 0x1000 || !runtime.valid(address, 4)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetPort destination\n");
            break;
          }
          runtime.w32(address, runtime.r32(runtime.graf_global));
        } else if (op == 0xa873) {
          if (address && ((address & 1) || address < 0x1000 || !runtime.valid(address, 108))) {
            std::fprintf(stderr, "cocaine: invalid 68k SetPort destination\n");
            break;
          }
          runtime.w32(runtime.graf_global, address);
        } else if (op == 0xa86f) {
          if (!runtime.open_mono_port(address, sp)) break;
        } else if (op == 0xa86d) {
          const auto port = std::find_if(runtime.mono_ports.begin(), runtime.mono_ports.end(),
              [address](const MonoPort& item) { return item.address == address; });
          if (port == runtime.mono_ports.end() || runtime.r32(address + 24) != port->handles[0] ||
              runtime.r32(address + 28) != port->handles[1]) {
            std::fprintf(stderr, "cocaine: invalid or modified 68k InitPort destination\n");
            break;
          }
          if (!runtime.initialize_mono_port(*port)) break;
        } else if (op == 0xa87d) {
          const bool color = std::any_of(runtime.color_ports.begin(), runtime.color_ports.end(),
              [address](const ColorPort& item) { return item.address == address; });
          if (!(color ? runtime.close_color_port(address) : runtime.close_mono_port(address))) break;
        } else if (op == 0xaa00) {
          if (!runtime.open_color_port(address, sp)) break;
        } else if (op == 0xaa01) {
          if (!runtime.reinitialize_color_port(address)) break;
        } else {
          if (!runtime.close_color_port(address)) break;
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8d8) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k NewRgn stack\n");
          break;
        }
        const std::array<u32, 1> sizes = {10};
        std::array<u32, 1> handles{};
        if (!runtime.allocate_manager_handles("region", sp, sizes, handles)) break;
        const u32 region = runtime.r32(handles[0]);
        runtime.w16(region, 10);
        runtime.regions.push_back({handles[0], region, 12, true});
        runtime.w32(sp, handles[0]);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8da) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        classic_region::Region clipping;
        if (!runtime.init_color(sp) || !runtime.valid_color_device() ||
            !runtime.valid_color_port(clipping) || !runtime.quickdraw->open_region()) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8db) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k CloseRgn stack\n");
          break;
        }
        const u32 handle = runtime.r32(sp);
        classic_region::Region existing, captured;
        std::vector<u8> bytes;
        std::string error;
        if (!runtime.quickdraw || !runtime.read_region(handle, existing) ||
            !runtime.quickdraw->close_region(bytes) ||
            !classic_region::decode(bytes, captured, &error)) {
          if (!error.empty())
            std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw recording region: %s\n",
                         error.c_str());
          break;
        }
        if (!runtime.write_region(handle, captured, sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8d9 || op == 0xa8dc || op == 0xa8dd ||
                 op == 0xa8de || op == 0xa8df || op == 0xa8e0 || op == 0xa8e2 ||
                 (op >= 0xa8e4 && op <= 0xa8e7)) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = op == 0xa8de || (op >= 0xa8e4 && op <= 0xa8e7) ? 12 :
                         op == 0xa8dc || op == 0xa8df || op == 0xa8e0 ? 8 :
                         op == 0xa8e2 ? 6 : 4;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k region trap stack\n");
          break;
        }
        const u32 handle_offset = op == 0xa8de ? 8 : op == 0xa8df || op == 0xa8e0 ? 4 : 0;
        const u32 handle = runtime.r32(sp + handle_offset);
        classic_region::Region destination;
        if (op != 0xa8d9) {
          const auto owned = std::find_if(runtime.regions.begin(), runtime.regions.end(),
              [handle](const OwnedRegion& entry) { return entry.handle == handle; });
          const bool empty_output = owned != runtime.regions.end() && !owned->address &&
              op != 0xa8e0 && op != 0xa8e2;
          if (!empty_output && !runtime.read_region(handle, destination)) break;
        }
        if (op == 0xa8d9) {
          const auto found = std::find_if(runtime.regions.begin(), runtime.regions.end(),
              [handle, &runtime](const OwnedRegion& entry) {
                return entry.disposable && entry.handle == handle && entry.address == runtime.r32(handle);
              });
          if (found == runtime.regions.end()) {
            std::fprintf(stderr, "cocaine: 68k DisposeRgn requires an owned region\n");
            break;
          }
          runtime.disposed_paint_regions.push_back(*found);
          runtime.free_block(runtime.free_resources, {found->address, found->allocation});
          runtime.forget_handle(handle);
          runtime.regions.erase(found);
        } else if (op == 0xa8e2) {
          runtime.write_boolean(sp + 4, destination.bands().empty());
        } else {
          classic_region::Region value;
          std::string error;
          if (op == 0xa8dc) {
            if (!runtime.read_region(runtime.r32(sp + 4), value)) break;
          } else if (op == 0xa8df || op == 0xa8de) {
            std::array<int16_t, 4> rect{};
            if (op == 0xa8df) {
              const u32 source = runtime.r32(sp);
              if ((source & 1) || source < 0x1000 || !runtime.valid(source, 8)) {
                std::fprintf(stderr, "cocaine: invalid 68k region rectangle\n");
                break;
              }
              for (u32 n = 0; n < 4; ++n) rect[n] = (int16_t)runtime.r16(source + n * 2);
            } else {
              rect = {(int16_t)runtime.r16(sp + 4), (int16_t)runtime.r16(sp + 6),
                      (int16_t)runtime.r16(sp), (int16_t)runtime.r16(sp + 2)};
            }
            if (rect[0] < rect[2] && rect[1] < rect[3]) {
              const std::array<classic_region::Band, 1> bands = {
                classic_region::Band{rect[0], rect[2], {{rect[1], rect[3]}}}};
              if (!classic_region::make_region(bands, value, &error)) {
                std::fprintf(stderr, "cocaine: invalid 68k region rectangle: %s\n", error.c_str());
                break;
              }
            }
          } else if (op == 0xa8e0) {
            if (!classic_region::offset(destination, (int16_t)runtime.r16(sp + 2),
                                        (int16_t)runtime.r16(sp), value, &error)) {
              std::fprintf(stderr, "cocaine: cannot offset 68k region: %s\n", error.c_str());
              break;
            }
          } else if (op >= 0xa8e4 && op <= 0xa8e7) {
            classic_region::Region a, b;
            if (!runtime.read_region(runtime.r32(sp + 8), a) ||
                !runtime.read_region(runtime.r32(sp + 4), b)) break;
            bool combined;
            switch (op) {
              case 0xa8e4: combined = classic_region::intersect(a, b, value, &error); break;
              case 0xa8e5: combined = classic_region::unite(a, b, value, &error); break;
              case 0xa8e6: combined = classic_region::subtract(a, b, value, &error); break;
              default: combined = classic_region::exclusive_or(a, b, value, &error); break;
            }
            if (!combined) {
              std::fprintf(stderr, "cocaine: cannot combine 68k regions: %s\n", error.c_str());
              break;
            }
          }
          if (!runtime.write_region(handle, value, sp)) break;
        }
        m68k_set_reg(M68K_REG_SP, sp + (op == 0xa8e2 ? 4 : size));
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8e3 || op == 0xa8e8 || op == 0xa8e9) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 10)) {
          std::fprintf(stderr, "cocaine: invalid 68k region query stack\n");
          break;
        }
        classic_region::Region region;
        if (!runtime.read_region(runtime.r32(sp), region)) break;
        bool result;
        if (op == 0xa8e3) {
          classic_region::Region other;
          if (!runtime.read_region(runtime.r32(sp + 4), other)) break;
          result = region.bands() == other.bands();
        } else if (op == 0xa8e8) {
          result = classic_region::contains_point(region, (int16_t)runtime.r16(sp + 6),
                                                  (int16_t)runtime.r16(sp + 4));
        } else {
          const u32 rect = runtime.r32(sp + 4);
          if ((rect & 1) || rect < 0x1000 || !runtime.valid(rect, 8)) {
            std::fprintf(stderr, "cocaine: invalid 68k region query rectangle\n");
            break;
          }
          result = classic_region::intersects_rect(region, (int16_t)runtime.r16(rect),
              (int16_t)runtime.r16(rect + 2), (int16_t)runtime.r16(rect + 4),
              (int16_t)runtime.r16(rect + 6));
        }
        runtime.write_boolean(sp + 8, result);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa879 || op == 0xa87a || op == 0xa87b) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k clipping trap stack\n");
          break;
        }
        const u32 address = runtime.r32(sp);
        if ((address & 1) || address < 0x1000 || !runtime.valid(address, op == 0xa87b ? 8 : 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k clipping argument\n");
          break;
        }
        classic_region::Region clipping, value;
        if (!runtime.graf_initialized) {
          std::fprintf(stderr, "cocaine: 68k clipping requires InitGraf\n");
          break;
        }
        const u32 port = runtime.r32(runtime.graf_global);
        const auto mono = std::find_if(runtime.mono_ports.begin(), runtime.mono_ports.end(),
                                       [port](const MonoPort& item) { return item.address == port; });
        const auto found = std::find_if(runtime.color_ports.begin(), runtime.color_ports.end(),
                                       [port](const ColorPort& item) { return item.address == port; });
        u32 port_clip;
        if (mono != runtime.mono_ports.end()) {
          if (runtime.r32(port + 24) != mono->handles[0] ||
              runtime.r32(port + 28) != mono->handles[1] ||
              !runtime.read_region(mono->handles[0], clipping) ||
              !runtime.read_region(mono->handles[1], clipping)) {
            std::fprintf(stderr, "cocaine: invalid 68k monochrome port clipping regions\n");
            break;
          }
          port_clip = mono->handles[1];
        } else if (found != runtime.color_ports.end()) {
          if (!runtime.color_port_handles_intact(*found) ||
              !runtime.read_region(found->handles[2], clipping) ||
              !runtime.read_region(found->handles[3], clipping)) break;
          port_clip = found->handles[3];
        } else {
          if (!runtime.init_color(sp) || !runtime.valid_color_device() ||
              !runtime.valid_color_port(clipping)) break;
          if (port != runtime.window_port) {
            std::fprintf(stderr, "cocaine: 68k clipping requires a managed port\n");
            break;
          }
          port_clip = runtime.r32(port + 28);
        }
        if (op == 0xa87b) {
          std::array<int16_t, 4> rect{};
          for (u32 n = 0; n < 4; ++n) rect[n] = (int16_t)runtime.r16(address + 2 * n);
          if (rect[0] < rect[2] && rect[1] < rect[3]) {
            const std::array<classic_region::Band, 1> bands = {
              classic_region::Band{rect[0], rect[2], {{rect[1], rect[3]}}}};
            std::string error;
            if (!classic_region::make_region(bands, value, &error)) {
              std::fprintf(stderr, "cocaine: invalid 68k clip rectangle: %s\n", error.c_str());
              break;
            }
          }
        } else {
          const u32 source = op == 0xa87a ? port_clip : address;
          if (!runtime.read_region(source, value)) break;
          if (op == 0xa87a && !runtime.read_region(address, clipping)) break;
        }
        if (!runtime.write_region(op == 0xa87a ? address : port_clip, value, sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8fe) {
        if (!runtime.init_fonts(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa912) {
        if (!runtime.init_windows(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa910 || op == 0xaa48) {
        const char* name = op == 0xaa48 ? "GetCWMgrPort" : "GetWMgrPort";
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s stack\n", name);
          break;
        }
        const u32 dest = runtime.r32(sp);
        if (!runtime.window_port || (dest & 1) || dest < 0x1000 || !runtime.valid(dest, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s destination or uninitialized manager\n", name);
          break;
        }
        if (op == 0xaa48 && !runtime.init_color_window_port(sp)) break;
        runtime.w32(dest, op == 0xaa48 ? runtime.window_color_port : runtime.window_port);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa930) {
        if (!runtime.init_menus(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9cc) {
        if (!runtime.init_text_edit(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op >= 0xa9f9 && op <= 0xa9fe) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 arguments = op >= 0xa9fd ? 12 : 0;
        if ((sp & 1) || !runtime.valid(sp, arguments + 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k Scrap Manager stack\n");
          break;
        }
        int result = op == 0xa9fe || op == 0xa9fd || op == 0xa9fc
                         ? 0 : runtime.init_scrap(sp);
        if (!result) {
          if (op == 0xa9f9) {
            result = runtime.sync_scrap(sp);
            if (!result) result = 0x960;
            else result = 0;
          }
          else if (op == 0xa9fa) {
            std::fprintf(stderr, "cocaine: 68k UnloadScrap cannot write a shared scrap file\n");
            result = -36;
          } else if (op == 0xa9fb) {
            result = runtime.sync_scrap(sp);
          } else if (op == 0xa9fc) {
            result = runtime.zero_scrap(sp);
          } else if (op == 0xa9fd) {
            result = runtime.get_scrap(sp, runtime.r32(sp + 8),
                                       runtime.r32(sp + 4), runtime.r32(sp));
          } else if (op == 0xa9fe) {
            result = runtime.put_scrap(sp, runtime.r32(sp + 8),
                                       runtime.r32(sp + 4), runtime.r32(sp));
          }
        }
        if (op == 0xa9f9 && result < 0) result = 0;
        runtime.w32(sp + arguments, (u32)result);
        m68k_set_reg(M68K_REG_SP, sp + arguments);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa83d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k TEDispatch stack\n");
          break;
        }
        const u16 selector = runtime.r16(sp);
        if (selector != 7) {
          std::fprintf(stderr, "cocaine: unsupported 68k TEDispatch selector 0x%04x\n", selector);
          break;
        }
        if (!runtime.te_style_insert(sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 18);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa83e || ((op >= 0xa9cb && op <= 0xa9df) && op != 0xa9ce)) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = op == 0xa9d2 || op == 0xa83e ? 12 : op == 0xa9cf || op == 0xa9d1 ||
                         op == 0xa9de ? 12 : op == 0xa9d4 ? 10 :
                         op == 0xa9d3 || op == 0xa9dd ? 8 :
                         op == 0xa9dc || op == 0xa9df ? 6 :
                         op == 0xa9cb ? 8 : 4;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k TextEdit stack\n");
          break;
        }
        if (op == 0xa9d2 || op == 0xa83e) {
          if (!runtime.te_new(sp, op == 0xa83e)) {
            std::fprintf(stderr, "cocaine: 68k TENew failed\n");
            break;
          }
          m68k_set_reg(M68K_REG_SP, sp + 8);
          m68k_set_reg(M68K_REG_PC, trap_return);
          continue;
        }
        const u32 handle = runtime.r32(sp);
        u32 record;
        if (!runtime.te_record(handle, record)) break;
        bool ok = true;
        u32 pop = size;
        if (op == 0xa9cb) {
          runtime.w32(sp + 4, runtime.r32(record + 62));
          pop = 4;
        } else if (op == 0xa9cd) {
          const u32 text = runtime.r32(record + 62);
          if (runtime.dispose_managed_handle(text) || runtime.dispose_managed_handle(handle)) break;
          runtime.text_edits.erase(handle);
        } else if (op == 0xa9cf || op == 0xa9de) {
          const u32 length = runtime.r32(sp + 4), source = runtime.r32(sp + 8);
          if (length > 32767 || (length && (source < 0x1000 || !runtime.valid(source, length)))) {
            std::fprintf(stderr, "cocaine: invalid 68k TextEdit input\n");
            break;
          }
          std::vector<u8> bytes;
          if (length) bytes.assign(runtime.memory.begin() + source, runtime.memory.begin() + source + length);
          const u32 first = op == 0xa9cf ? 0 : runtime.r16(record + 32);
          const u32 last = op == 0xa9cf ? runtime.r16(record + 60) : runtime.r16(record + 34);
          ok = runtime.te_replace(handle, sp, first, last, bytes);
          if (ok && op == 0xa9de) ok = runtime.te_update(handle, 0, sp);
        } else if (op == 0xa9d0) {
          ok = runtime.te_recalculate(handle, sp);
        } else if (op == 0xa9d1) {
          const int length = runtime.r16(record + 60);
          const int a = std::clamp<int32_t>((int32_t)runtime.r32(sp + 8), 0, length);
          const int b = std::clamp<int32_t>((int32_t)runtime.r32(sp + 4), 0, length);
          runtime.w16(record + 32, (u16)std::min(a, b));
          runtime.w16(record + 34, (u16)std::max(a, b));
          runtime.w16(record + 56, 1);
          ok = runtime.te_update(handle, 0, sp);
        } else if (op == 0xa9d3) {
          ok = runtime.te_update(handle, runtime.r32(sp + 4), sp);
        } else if (op == 0xa9d4) {
          ok = runtime.te_begin_click(handle, sp, (int16_t)runtime.r16(sp + 6),
                                      (int16_t)runtime.r16(sp + 8), runtime.r8(sp + 5) != 0);
        } else if (op == 0xa9d5 || op == 0xa9d6) {
          const u32 first = runtime.r16(record + 32), last = runtime.r16(record + 34);
          const u32 text = runtime.r32(runtime.r32(record + 62));
          std::vector<u8> bytes(runtime.memory.begin() + text + first, runtime.memory.begin() + text + last);
          if (runtime.set_handle_size(runtime.text_scrap, (u32)bytes.size(), sp)) {
            std::fprintf(stderr, "cocaine: cannot resize 68k TextEdit scrap\n");
            break;
          }
          std::copy(bytes.begin(), bytes.end(), runtime.memory.begin() + runtime.r32(runtime.text_scrap));
          runtime.text_address = runtime.r32(runtime.text_scrap);
          runtime.w16(0xab0, (u16)bytes.size());
          if (op == 0xa9d6) {
            ok = runtime.te_replace(handle, sp, first, last, {});
            if (ok) ok = runtime.te_update(handle, 0, sp);
          }
        } else if (op == 0xa9d7 || op == 0xa9db || op == 0xa9dc) {
          u32 first = runtime.r16(record + 32), last = runtime.r16(record + 34);
          std::vector<u8> bytes;
          if (op == 0xa9db) {
            const u32 count = runtime.r16(0xab0), scrap = runtime.r32(runtime.text_scrap);
            if (runtime.handle_size(runtime.text_scrap) < (int)count) {
              std::fprintf(stderr, "cocaine: invalid 68k TextEdit scrap\n");
              break;
            }
            bytes.assign(runtime.memory.begin() + scrap, runtime.memory.begin() + scrap + count);
          } else if (op == 0xa9dc) {
            const u8 key = runtime.r8(sp + 5);
            if (key == 8) { if (first == last && first) --first; }
            else bytes.push_back(key);
          }
          ok = runtime.te_replace(handle, sp, first, last, bytes);
          if (ok) ok = runtime.te_update(handle, 0, sp);
        } else if (op == 0xa9d8 || op == 0xa9d9) {
          runtime.w16(record + 36, op == 0xa9d8 ? 0xffff : 0);
          runtime.w16(record + 56, 1);
          ok = runtime.te_update(handle, 0, sp);
        } else if (op == 0xa9da) {
          const auto elapsed = std::chrono::steady_clock::now() - runtime.started;
          const u32 tick = (u32)std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() * 60 / 1000;
          if (runtime.r16(record + 36) && tick - runtime.r32(record + 52) >= 32) {
            runtime.w32(record + 52, tick);
            runtime.w16(record + 56, runtime.r16(record + 56) ? 0 : 1);
            ok = runtime.te_update(handle, 0, sp);
          }
        } else if (op == 0xa9dd) {
          const int dh = (int16_t)runtime.r16(sp + 6), dv = (int16_t)runtime.r16(sp + 4);
          for (u32 i : {0u, 4u}) runtime.w16(record + i, runtime.r16(record + i) + dv);
          for (u32 i : {2u, 6u}) runtime.w16(record + i, runtime.r16(record + i) + dh);
          ok = runtime.te_update(handle, 0, sp);
        } else if (op == 0xa9df) {
          const int alignment = (int16_t)runtime.r16(sp + 4);
          if (alignment < -2 || alignment > 1) {
            std::fprintf(stderr, "cocaine: invalid 68k TextEdit alignment\n");
            break;
          }
          runtime.w16(record + 58, (u16)alignment);
        }
        if (!ok) {
          std::fprintf(stderr, "cocaine: 68k TextEdit trap 0x%04x failed\n", op);
          break;
        }
        m68k_set_reg(M68K_REG_SP, sp + pop);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa97b) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k InitDialogs stack\n");
          break;
        }
        if (!runtime.init_dialogs(sp, runtime.r32(sp))) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa97c || op == 0xa97d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!(op == 0xa97c ? runtime.get_new_dialog(sp) : runtime.new_dialog(sp))) break;
        m68k_set_reg(M68K_REG_SP, sp + (op == 0xa97c ? 10 : 30));
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa983) {
        if (!runtime.dispose_dialog(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa98d || op == 0xa98e) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.get_set_dialog_item(sp, op == 0xa98e)) break;
        m68k_set_reg(M68K_REG_SP, sp + (op == 0xa98e ? 16 : 18));
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa98f || op == 0xa990) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.dialog_text(sp, op == 0xa98f)) break;
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa95d || op == 0xa95e || op == 0xa95f ||
                 op == 0xa960 || op == 0xa963) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        u32 pop;
        if (!runtime.dialog_control_operation(sp, op, pop)) break;
        m68k_set_reg(M68K_REG_SP, sp + pop);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa954) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.new_control(sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 26);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa955 || op == 0xa956) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4) ||
            !(op == 0xa955 ? runtime.dispose_control(runtime.r32(sp))
                           : runtime.kill_standalone_controls(runtime.r32(sp), true))) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa97e) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 10)) break;
        const u32 window = runtime.r32(sp + 6);
        if (!runtime.select_dialog_text(window, (int16_t)runtime.r16(sp + 4),
            (int16_t)runtime.r16(sp + 2), (int16_t)runtime.r16(sp), sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 10);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa981 || op == 0xa978 || op == 0xa991) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 pop = op == 0xa981 ? 4 : 8;
        const char* name = op == 0xa981 ? "DrawDialog" : op == 0xa978 ? "UpdateDialog" : "ModalDialog";
        if ((sp & 1) || sp < 96 || !runtime.valid(sp - 96, pop + 96)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s stack\n", name);
          break;
        }
        if (!runtime.integrated) {
          std::fprintf(stderr, "cocaine: 68k %s requires integrated dialog presentation; "
                       "use COCAINE_CLASSIC_INTEGRATED=1 with the QuickDraw bridge "
                       "(desktop-viewer dialogs are unsupported)\n", name);
          break;
        }
        const u32 window = op == 0xa991 ? runtime.front_window :
            runtime.r32(sp + (op == 0xa978 ? 4 : 0));
        if (!runtime.dialog_state(window)) {
          std::fprintf(stderr, "cocaine: 68k Dialog Manager requires a live dialog\n");
          break;
        }
        DialogFrame frame;
        frame.sp = sp; frame.pop = pop; frame.window = window;
        frame.port = runtime.r32(runtime.graf_global); frame.device = runtime.current_device;
        frame.return_pc = trap_stub ? stub_return : trap_return;
        frame.sr = m68k_get_reg(nullptr, M68K_REG_SR);
        frame.modal = op == 0xa991;
        frame.filter = frame.modal ? runtime.r32(sp + 4) : 0;
        frame.output = frame.modal ? runtime.r32(sp) : 0;
        if (frame.modal && ((frame.output & 1) || !runtime.valid(frame.output, 2) ||
            (frame.filter && ((frame.filter & 1) || frame.filter < 0x1000 ||
                               !runtime.valid(frame.filter, 2))))) {
          std::fprintf(stderr, "cocaine: invalid 68k ModalDialog arguments "
                       "(itemHit=0x%08x filter=0x%08x)\n", frame.output, frame.filter);
          break;
        }
        for (size_t reg = 0; reg < frame.registers.size(); ++reg)
          frame.registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
        runtime.w32(runtime.graf_global, window);
        runtime.current_device = runtime.color_device;
        if (!runtime.synchronize_integrated()) break;
        if (!frame.modal) {
          std::vector<ClassicIntegratedAlertItem> items;
          if (!runtime.dialog_items(window, items, frame.callbacks) ||
              !runtime.synchronize_integrated() ||
              !runtime.integrated->draw_dialog(window, items)) {
            std::fprintf(stderr, "cocaine: 68k %s rendering failed\n", name);
            break;
          }
        }
        dialog_frames.push_back(std::move(frame));
        if (!continue_dialog()) {
          std::fprintf(stderr, "cocaine: 68k %s presentation or event dispatch failed\n", name);
          break;
        }
        continue;
      } else if (op == 0xa979 || op == 0xa97a || op == 0xa989 || op == 0xa98a) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k Could/FreeDialog/Alert stack\n");
          break;
        }
        // These diskette-era residency hints are no-ops in System 7 and later.
        // In particular, they neither load resources nor change purgeability.
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa98b) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.param_text(sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 16);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa030 || op == 0xa031) {
        bool found;
        if (!runtime.event_avail(m68k_get_reg(nullptr, M68K_REG_SP), 0,
                                 (u16)m68k_get_reg(nullptr, M68K_REG_D0),
                                 m68k_get_reg(nullptr, M68K_REG_A0),
                                 op == 0xa031, found, false)) break;
        m68k_set_reg(M68K_REG_D0, found ? 0 : (u32)-1);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa032) {
        const u32 masks = m68k_get_reg(nullptr, M68K_REG_D0);
        u16 stopped;
        if (!runtime.flush_events((u16)masks, (u16)(masks >> 16), stopped)) break;
        m68k_set_reg(M68K_REG_D0, stopped);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa850) {
        if (!runtime.init_cursor()) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa851) {
        if (!runtime.set_cursor(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa852 || op == 0xa853) {
        if (!runtime.change_cursor_visibility(op == 0xa853)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa03b) {
        if (vbl_running || delaying || waiting_for_event) {
          std::fprintf(stderr, "cocaine: invalid or nested 68k Delay at 0x%08x\n", pc);
          break;
        }
        // Delay's OS-trap ABI takes ticks in A0 and returns the final tick count in D0.
        const u32 ticks = m68k_get_reg(nullptr, M68K_REG_A0);
        delay_deadline = std::chrono::steady_clock::now() +
            std::chrono::nanoseconds((u64)ticks * 1000000000ull / 60);
        delaying = true;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa860) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 16) || waiting_for_event || vbl_running) {
          std::fprintf(stderr, "cocaine: invalid or nested 68k WaitNextEvent\n");
          break;
        }
        const u32 mouse_region = runtime.r32(sp), sleep = runtime.r32(sp + 4);
        const u32 dest = runtime.r32(sp + 8);
        const u16 mask = runtime.r16(sp + 12);
        const auto deadline = std::chrono::steady_clock::now() +
            std::chrono::nanoseconds((u64)sleep * 1000000000ull / 60);
        bool found, mouse_left;
        if (!runtime.wait_event(sp, mask, dest, mouse_region, found, mouse_left)) break;
        runtime.write_boolean(sp + 14, found);
        if (!found && !mouse_left && sleep && std::chrono::steady_clock::now() < deadline) {
          waiting_for_event = true;
          wait_sp = sp;
          wait_dest = dest;
          wait_mouse_region = mouse_region;
          wait_mask = mask;
          wait_deadline = deadline;
        }
        m68k_set_reg(M68K_REG_SP, sp + 14);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa970 || op == 0xa971) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k EventAvail stack\n");
          break;
        }
        bool found;
        if (!runtime.event_avail(sp, 8, runtime.r16(sp + 4), runtime.r32(sp),
                                 op == 0xa970, found)) break;
        if (op == 0xa970 && !found && integrated &&
            !integrated->finish_window_transition()) {
          presentation_failed = true;
          break;
        }
        runtime.write_boolean(sp + 6, found);
        m68k_set_reg(M68K_REG_SP, sp + 6);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa975) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k TickCount stack\n");
          break;
        }
        const auto now = std::chrono::steady_clock::now();
        const auto elapsed = now - runtime.started;
        const u32 ticks = (u32)(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() * 60 / 1000);
        if (!vbl_running && !sound_callback_running && !file_completion_running &&
            (m68k_get_reg(nullptr, M68K_REG_SR) & 0x0700) == 0) {
          // Clock-poll waits use the scheduler so audio and VBL callbacks still run.
          auto& [previous_ticks, next_poll] = tick_polls[pc];
          if (previous_ticks == ticks && now < next_poll) {
            polling_ticks = true;
            tick_poll_sp = sp;
            tick_poll_deadline = next_poll;
          } else {
            next_poll = now + std::chrono::milliseconds(1);
          }
          previous_ticks = ticks;
        }
        runtime.w32(0x16a, ticks);
        runtime.w32(sp, ticks);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa98c) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4) || !runtime.dialog_strings[0]) {
          std::fprintf(stderr, "cocaine: invalid 68k ErrorSound stack or uninitialized Dialog Manager\n");
          break;
        }
        runtime.w32(0xa9c, runtime.r32(sp));
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9c8) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k SysBeep stack\n");
          break;
        }
        // NSBeep chooses the system alert sound and does not take a duration.
        if (!runtime.quickdraw || !runtime.quickdraw->alert_sound()) {
          std::fprintf(stderr, "cocaine: 68k SysBeep system alert sound is unavailable\n");
          break;
        }
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op >= 0xa985 && op <= 0xa988) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        Runtime::AlertPlan plan;
        if (op != 0xa985) plan.standard_icon = (int16_t)(op - 0xa986);
        if (!runtime.prepare_alert(sp, plan)) break;
        if (plan.ready && plan.sound_proc && plan.sound_proc != kUnsupportedCallback) {
          const u32 procedure = plan.sound_proc;
          if ((procedure & 1) || procedure < 0x1000 || !runtime.valid(procedure, 2) ||
              runtime.r16(procedure) == 0xaafe || sp < 6 || !runtime.valid(sp - 6, 6)) {
            std::fprintf(stderr, "cocaine: invalid or unsupported 68k alert sound callback or stack\n");
            break;
          }
          AlertSoundFrame frame{std::move(plan), {}, m68k_get_reg(nullptr, M68K_REG_SR),
                                sp, trap_stub ? stub_return : trap_return};
          for (size_t reg = 0; reg < frame.registers.size(); ++reg)
            frame.registers[reg] = m68k_get_reg(nullptr, (m68k_register_t)(M68K_REG_D0 + reg));
          runtime.w16(sp - 2, frame.plan.stage & 3);
          runtime.w32(sp - 6, kAlertSoundReturn);
          alert_sound_frames.push_back(std::move(frame));
          m68k_set_reg(M68K_REG_SP, sp - 6);
          m68k_set_reg(M68K_REG_PC, procedure);
          continue;
        }
        if (plan.ready) {
          if (!complete_alert(sp, plan, trap_stub ? stub_return : trap_return)) break;
          continue;
        } else {
          m68k_set_reg(M68K_REG_SP, sp + 6);
          m68k_set_reg(M68K_REG_PC, trap_return);
        }
      } else if (op == 0xa861) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2) || !runtime.graf_initialized) {
          std::fprintf(stderr, "cocaine: invalid 68k Random stack or graphics state\n");
          break;
        }
        u32 seed = runtime.r32(runtime.graf_global - 126);
        const int16_t value = classix_quickdraw_random(seed);
        runtime.w32(runtime.graf_global - 126, seed);
        runtime.w16(sp, (u16)value);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa973) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (sp < 0x1010) {
          std::fprintf(stderr, "cocaine: invalid 68k StillDown scratch stack\n");
          break;
        }
        bool found = false;
        if (!runtime.event_avail(sp, 2, (1u << 1) | (1u << 2),
                                 sp - 16, false, found, false)) break;
        bool down = !found;
        if (down) {
          ClassicInputEvent input;
          bool ignored = false;
          if (runtime.integrated) {
            if (!runtime.integrated->input_event(0, false, input, ignored)) break;
          } else if (runtime.quickdraw &&
                     !runtime.quickdraw->input_event(0, false, input, ignored)) break;
          if (input.available) down = !(input.modifiers & 0x0080);
        }
        runtime.write_boolean(sp, down);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa972 || op == 0xa974) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, op == 0xa972 ? 4 : 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k mouse-state trap stack\n");
          break;
        }
        u32 destination = 0;
        int16_t origin_h = 0, origin_v = 0;
        if (op == 0xa972) {
          destination = runtime.r32(sp);
          if ((destination & 1) || destination < 0x1000 || !runtime.valid(destination, 4) ||
              !runtime.graf_initialized) {
            std::fprintf(stderr, "cocaine: invalid 68k GetMouse destination or graphics state\n");
            break;
          }
          if (!runtime.screen_port_origin(origin_h, origin_v)) break;
        }
        ClassicInputEvent input;
        if (!runtime.mouse_state(input)) break;
        if (op == 0xa972) {
          runtime.w16(destination, (u16)(input.v + origin_v));
          runtime.w16(destination + 2, (u16)(input.h + origin_h));
          m68k_set_reg(M68K_REG_SP, sp + 4);
        } else {
          runtime.write_boolean(sp, !(input.modifiers & 0x0080));
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa976) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetKeys stack\n");
          break;
        }
        const u32 destination = runtime.r32(sp);
        if ((destination & 1) || destination < 0x1000 || !runtime.valid(destination, 16) ||
            (destination < (u64)sp + 4 && (u64)destination + 16 > sp)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetKeys destination\n");
          break;
        }
        std::array<u8, 16> keys{};
        bool available = false;
        if (runtime.integrated) {
          if (!runtime.integrated->key_state(keys)) break;
          available = true;
        } else if (runtime.quickdraw && !runtime.quickdraw->key_state(keys, available)) break;
        if (!available) {
          std::fprintf(stderr, "cocaine: 68k keyboard state requires Classic display presentation\n");
          break;
        }
        std::copy(keys.begin(), keys.end(), runtime.memory.begin() + destination);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa931) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 10)) {
          std::fprintf(stderr, "cocaine: invalid 68k NewMenu stack\n");
          break;
        }
        u32 handle;
        if (!runtime.new_menu(sp, runtime.r16(sp + 4), runtime.r32(sp), handle)) break;
        runtime.w32(sp + 6, handle);
        m68k_set_reg(M68K_REG_SP, sp + 6);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa932) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k DisposeMenu stack\n");
          break;
        }
        if (!runtime.dispose_menu(runtime.r32(sp))) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa933) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k AppendMenu stack\n");
          break;
        }
        if (!runtime.append_menu(sp, runtime.r32(sp + 4), runtime.r32(sp))) break;
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa9bf || op == 0xa9c0) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetMenu or GetNewMBar stack\n");
          break;
        }
        u32 handle;
        if (!(op == 0xa9bf ? runtime.get_new_menu(sp, runtime.r16(sp), handle)
                           : runtime.get_new_mbar(sp, runtime.r16(sp), handle))) break;
        runtime.w32(sp + 2, handle);
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa93c) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k SetMenuBar stack\n");
          break;
        }
        if (!runtime.set_menu_bar(sp, runtime.r32(sp))) break;
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa935 || op == 0xa936) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = op == 0xa935 ? 6 : 2;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k menu list operation stack\n");
          break;
        }
        if (!runtime.change_menu_list(sp, op == 0xa935 ? runtime.r32(sp + 2) : 0,
                                      (int16_t)runtime.r16(sp), op == 0xa935)) break;
        m68k_set_reg(M68K_REG_SP, sp + size);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa939 || op == 0xa93a) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k menu item state stack\n");
          break;
        }
        if (!runtime.set_menu_item_enabled(runtime.r32(sp + 2),
                                           (int16_t)runtime.r16(sp), op == 0xa939)) break;
        m68k_set_reg(M68K_REG_SP, sp + 6);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa938) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k HiliteMenu stack\n");
          break;
        }
        const u16 id = runtime.r16(sp);
        u32 handle = 0;
        if (id && (!runtime.get_menu_handle(id, handle) || !handle)) {
          std::fprintf(stderr, "cocaine: invalid 68k HiliteMenu menu ID %d\n", (int16_t)id);
          break;
        }
        runtime.w16(0xa26, id);
        if (!runtime.draw_menu_bar(sp)) break;
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa93e) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k MenuKey stack\n");
          break;
        }
        u32 selection;
        if (!runtime.menu_key((u8)runtime.r16(sp), selection)) break;
        if (selection) {
          runtime.w16(0xa26, (u16)(selection >> 16));
          if (!runtime.draw_menu_bar(sp)) break;
        }
        runtime.w32(sp + 2, selection);
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa93d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k MenuSelect stack\n");
          break;
        }
        u32 selection;
        if (!runtime.menu_select(sp, (int16_t)runtime.r16(sp + 2),
                                 (int16_t)runtime.r16(sp), selection)) break;
        runtime.w32(sp + 4, selection);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa945 || op == 0xa946 || op == 0xa950) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = op == 0xa945 ? 8 : op == 0xa946 ? 10 : 6;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k menu item operation stack\n");
          break;
        }
        const u32 handle = runtime.r32(sp + (op == 0xa945 ? 4 : op == 0xa946 ? 6 : 0));
        u32 address;
        std::vector<u32> items;
        if (!runtime.menu_items(handle, address, items)) break;
        if (op == 0xa950) {
          if (items.size() > 32767) {
            std::fprintf(stderr, "cocaine: 68k menu has too many items\n");
            break;
          }
          runtime.w16(sp + 4, (u16)items.size());
          m68k_set_reg(M68K_REG_SP, sp + 4);
        } else {
          const int16_t item = (int16_t)runtime.r16(sp + (op == 0xa945 ? 2 : 4));
          if (item <= 0 || (size_t)item > items.size()) {
            std::fprintf(stderr, "cocaine: invalid 68k menu item %d\n", item);
            break;
          }
          const u32 offset = address + items[item - 1], length = runtime.memory[offset];
          if (op == 0xa945) {
            runtime.memory[offset + length + 3] = runtime.memory[sp] ? 0x12 : 0;
          } else {
            const u32 dest = runtime.r32(sp);
            if (dest < 0x1000 || !runtime.valid(dest, length + 1) ||
                (dest < sp + size && (u64)dest + length + 1 > sp)) {
              std::fprintf(stderr, "cocaine: invalid 68k GetItem destination\n");
              break;
            }
            std::memmove(runtime.memory.data() + dest, runtime.memory.data() + offset, length + 1);
          }
          m68k_set_reg(M68K_REG_SP, sp + size);
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa949) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetMenuHandle stack\n");
          break;
        }
        u32 handle;
        if (!runtime.get_menu_handle(runtime.r16(sp), handle)) break;
        runtime.w32(sp + 2, handle);
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa94d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k AppendResMenu stack\n");
          break;
        }
        if (!runtime.append_res_menu(sp, runtime.r32(sp + 4), runtime.r32(sp))) break;
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa937) {
        if (!runtime.draw_menu_bar(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa029 || op == 0xa02a || op == 0xa049 || op == 0xa04a ||
                 op == 0xa064 || op == 0xa069 || op == 0xa06a) {
        u8 flags = 0;
        const u32 handle = m68k_get_reg(nullptr, M68K_REG_A0);
        int error = runtime.handle_state(handle, op, (u8)m68k_get_reg(nullptr, M68K_REG_D0), flags);
        if (op == 0xa064 && !error) {
          if (flags & 0x80) {
            error = -117;
          } else {
            const auto resource = std::find_if(runtime.resource_handles.begin(), runtime.resource_handles.end(),
                [handle](const LoadedResource& item) { return item.handle == handle; });
            if (resource != runtime.resource_handles.end() && (resource->resource->attributes & 2)) {
              std::fprintf(stderr, "cocaine: MoveHHi of a changed 68k resource is not supported\n");
              break;
            }
          }
        }
        runtime.w16(0x220, (u16)error);
        const int value = op == 0xa069 && !error ? (int)(int8_t)flags : error;
        m68k_set_reg(M68K_REG_D0, (u32)value);
        if (op == 0xa064) {
          const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
          m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error < 0 ? 8u : 4u));
        }
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa055) {
        m68k_set_reg(M68K_REG_D0, m68k_get_reg(nullptr, M68K_REG_D0) & 0x00ffffff);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa05d) {
        const u32 value = m68k_get_reg(nullptr, M68K_REG_D0);
        const u8 previous = runtime.r8(0xcb2);
        runtime.w8(0xcb2, (value & 0xff) ? 1 : 0);
        m68k_set_reg(M68K_REG_D0, (value & 0xffffff00) | previous);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa04b) {
        if (!runtime.set_grow_zone(m68k_get_reg(nullptr, M68K_REG_A0))) break;
        m68k_set_reg(M68K_REG_D0, 0);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa11a) {
        m68k_set_reg(M68K_REG_A0, runtime.r32(0x118));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa01c || op == 0xa41c) {
        const bool system = op == 0xa41c;
        if (!system && runtime.r32(0x118) != 0) {
          std::fprintf(stderr, "cocaine: 68k FreeMem with a custom heap zone is not supported\n");
          break;
        }
        runtime.w16(0x220, 0);
        m68k_set_reg(M68K_REG_D0, runtime.free_pointer_memory(system));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa11e || op == 0xa31e || op == 0xa51e || op == 0xa71e) {
        u32 address;
        const int error = runtime.new_pointer(m68k_get_reg(nullptr, M68K_REG_D0),
                                              m68k_get_reg(nullptr, M68K_REG_SP),
                                              (op & 0x0200) != 0, (op & 0x0400) != 0, address);
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_A0, address);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error < 0 ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa01f || op == 0xa021) {
        const int value = runtime.pointer_operation(m68k_get_reg(nullptr, M68K_REG_A0), op == 0xa01f);
        runtime.w16(0x220, (u16)(value < 0 ? value : 0));
        m68k_set_reg(M68K_REG_D0, (u32)value);
        const u16 word = (u16)value;
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (word == 0 ? 4u : (word & 0x8000 ? 8u : 0u)));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa122 || op == 0xa322 || op == 0xa522 || op == 0xa722) {
        u32 handle;
        const int error = runtime.new_handle(m68k_get_reg(nullptr, M68K_REG_D0),
                                             m68k_get_reg(nullptr, M68K_REG_SP),
                                             (op & 0x0200) != 0, handle, (op & 0x0400) != 0);
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_A0, handle);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error < 0 ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa128) {
        const u32 handle = runtime.recover_handle(m68k_get_reg(nullptr, M68K_REG_A0));
        const int error = handle ? 0 : -111;
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_A0, handle);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error < 0 ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa9e1) {
        const u32 source = m68k_get_reg(nullptr, M68K_REG_A0);
        const int size = runtime.handle_size(source);
        u32 copy = 0;
        const int error = size < 0 ? size :
            runtime.new_handle((u32)size, m68k_get_reg(nullptr, M68K_REG_SP), false, copy,
                               false, source);
        if (!error) {
          std::memcpy(runtime.memory.data() + runtime.r32(copy),
                      runtime.memory.data() + runtime.r32(source), (size_t)size);
          m68k_set_reg(M68K_REG_A0, copy);
        }
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa027 || op == 0xa02b) {
        const u32 handle = m68k_get_reg(nullptr, M68K_REG_A0);
        const int error = op == 0xa02b ? runtime.empty_handle(handle) :
            runtime.reallocate_handle(handle, m68k_get_reg(nullptr, M68K_REG_D0),
                                      m68k_get_reg(nullptr, M68K_REG_SP));
        if (error)
          std::fprintf(stderr, "cocaine: 68k %s failed (%d)\n",
                       op == 0xa02b ? "EmptyHandle" : "ReallocateHandle", error);
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa023 || op == 0xa024 || op == 0xa025) {
        const u32 handle = m68k_get_reg(nullptr, M68K_REG_A0);
        const int value = op == 0xa023 ? runtime.dispose_managed_handle(handle)
                        : op == 0xa024 ? runtime.set_handle_size(
                              handle, m68k_get_reg(nullptr, M68K_REG_D0),
                              m68k_get_reg(nullptr, M68K_REG_SP))
                        : runtime.handle_size(handle);
        const int error = value < 0 ? value : 0;
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_D0, (u32)value);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (value < 0 ? 8u : value == 0 ? 4u : 0u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xaa18) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 6) || !quickdraw) {
          std::fprintf(stderr, "cocaine: invalid 68k GetCTable stack or QuickDraw bridge\n");
          break;
        }
        const u16 id = runtime.r16(sp);
        const ClassicResource* resource = runtime.find(0x636c7574, id, true); // 'clut'
        std::vector<u8> table;
        bool found = true;
        if (resource) {
          u32 source;
          if (!runtime.get_resource(*resource, source)) break;
          const auto& state = runtime.handle_states[(source - kHandleStart) / 4];
          const u32 address = runtime.r32(source);
          if (state.address != address || !runtime.valid(address, state.logical_size)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetCTable resource handle\n");
            break;
          }
          table.assign(runtime.memory.begin() + address,
                       runtime.memory.begin() + address + state.logical_size);
        } else {
          if (!quickdraw->system_color_table((int16_t)id, table, found)) break;
        }
        u32 handle = 0;
        if (found) {
          const int16_t last = table.size() >= 8
              ? (int16_t)((u16)table[6] << 8 | table[7]) : -2;
          if (last < -1 || last > 255 || table.size() < 8 + (u32)(last + 1) * 8) {
            std::fprintf(stderr, "cocaine: invalid 68k GetCTable color table ID %d\n",
                         (int)(int16_t)id);
            break;
          }
          const int error = runtime.new_handle((u32)table.size(), sp, false, handle);
          runtime.w16(0x220, (u16)error);
          if (error) {
            std::fprintf(stderr, "cocaine: cannot allocate 68k GetCTable copy (%d)\n", error);
            break;
          }
          std::copy(table.begin(), table.end(),
                    runtime.memory.begin() + runtime.r32(handle));
        }
        runtime.w32(sp + 2, handle);
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa24) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4) || !quickdraw) {
          std::fprintf(stderr, "cocaine: invalid 68k DisposeCTable stack or QuickDraw state\n");
          break;
        }
        const u32 handle = runtime.r32(sp);
        if (handle) {
          const auto resource = std::find_if(runtime.resource_handles.begin(), runtime.resource_handles.end(),
                                              [handle](const LoadedResource& item) { return item.handle == handle; });
          if (resource != runtime.resource_handles.end() && !runtime.detach_resource(handle)) break;
          if (runtime.dispose_managed_handle(handle)) break;
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa27) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8) ||
            !runtime.r32(sp) || (runtime.r32(sp) & 1) ||
            !runtime.valid(runtime.r32(sp), 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetMaxDevice stack or rectangle\n");
          break;
        }
        if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
        runtime.w32(sp + 4, runtime.color_device);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa28) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetCTSeed stack\n");
          break;
        }
        u32 seed;
        if (!runtime.init_color(sp) || !runtime.quickdraw->color_table_seed(seed)) break;
        runtime.w32(sp, seed);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa29 || op == 0xaa2a || op == 0xaa2b ||
                 op == 0xaa2c || op == 0xaa2d || op == 0xaa31 || op == 0xaa32) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = op == 0xaa2b || op == 0xaa2c || op == 0xaa2d ? 8 : 4;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k QuickDraw device trap stack\n");
          break;
        }
        if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
        if (op == 0xaa29 || op == 0xaa2a || op == 0xaa32) {
          runtime.w32(sp, op == 0xaa32 ? runtime.current_device : runtime.color_device);
        } else {
          const u32 device = runtime.r32(sp + (op == 0xaa2d ? 4 : op == 0xaa2c ? 2 : 0));
          const auto offscreen = std::find_if(runtime.color_ports.begin(), runtime.color_ports.end(),
              [device](const ColorPort& item) { return item.offscreen && item.device_handle == device; });
          const bool accepts_application_device = op == 0xaa2c || op == 0xaa2d || op == 0xaa31;
          const u32 device_size = op == 0xaa31 ? 62 : 22;
          bool valid_device = device == runtime.color_device ||
              (offscreen != runtime.color_ports.end() && runtime.r32(device) == offscreen->device);
          if (accepts_application_device && !valid_device && !(device & 1) && device >= 0x1000 &&
              runtime.valid(device, 4)) {
            const u32 address = runtime.r32(device);
            valid_device = !(address & 1) && address >= 0x1000 && runtime.valid(address, device_size);
            if (valid_device && device >= kHandleStart && device < kHandleLimit && !(device & 3)) {
              const HandleState& state = runtime.handle_states[(device - kHandleStart) / 4];
              valid_device = state.address == address && state.logical_size >= device_size;
            }
          }
          if (!valid_device) {
            std::fprintf(stderr, "cocaine: invalid or unsupported 68k graphics device 0x%08x\n", device);
            break;
          }
          if (op == 0xaa2b) {
            runtime.w32(sp + 4, 0);
            m68k_set_reg(M68K_REG_SP, sp + 4);
          } else if (op == 0xaa2c || op == 0xaa2d) {
            const u16 attribute = runtime.r16(sp + (op == 0xaa2d ? 2 : 0));
            if (attribute >= 16) {
              std::fprintf(stderr, "cocaine: invalid 68k graphics device attribute\n");
              break;
            }
            const u32 flags_address = runtime.r32(device) + 20;
            const u16 bit = (u16)(1u << attribute);
            if (op == 0xaa2c) {
              runtime.write_boolean(sp + 6, (runtime.r16(flags_address) & bit) != 0);
              m68k_set_reg(M68K_REG_SP, sp + 6);
            } else {
              const u16 flags = runtime.r8(sp) ? runtime.r16(flags_address) | bit
                                               : runtime.r16(flags_address) & ~bit;
              runtime.w16(flags_address, flags);
              if (device == runtime.color_device) runtime.color_device_flags = flags;
              m68k_set_reg(M68K_REG_SP, sp + 8);
            }
          } else {
            runtime.current_device = device;
            m68k_set_reg(M68K_REG_SP, sp + 4);
          }
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa862 || op == 0xa863) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.graf_initialized || (sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k ForeColor/BackColor stack or state\n");
          break;
        }
        const u32 value = runtime.r32(sp);
        const auto color = Runtime::legacy_color(value);
        const u32 port = runtime.r32(runtime.graf_global);
        if ((port & 1) || port < 0x1000 || !runtime.valid(port, 108)) {
          std::fprintf(stderr, "cocaine: invalid 68k ForeColor/BackColor port\n");
          break;
        }
        const bool foreground = op == 0xa862;
        if ((runtime.r16(port + 6) & 0xc000) == 0xc000) {
          classic_region::Region clip;
          if (!runtime.init_color(sp) || !runtime.valid_color_device() ||
              !runtime.valid_color_port(clip)) break;
          u32 index;
          if (!runtime.quickdraw->color_to_index(color, index) || index > 255) {
            std::fprintf(stderr, "cocaine: cannot resolve 68k classic color\n");
            break;
          }
          for (u32 n = 0; n < 3; ++n)
            runtime.w16(port + (foreground ? 36 : 42) + n * 2, color[n]);
          runtime.w32(port + (foreground ? 80 : 84), index);
        } else {
          runtime.w32(port + (foreground ? 80 : 84), value);
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa14 || op == 0xaa15 || op == 0xaa19 || op == 0xaa1a) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k RGBColor stack\n");
          break;
        }
        const u32 address = runtime.r32(sp);
        if ((address & 1) || address < 0x1000 || !runtime.valid(address, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k QuickDraw RGBColor pointer\n");
          break;
        }
        classic_region::Region clip;
        if (!runtime.init_color(sp) || !runtime.valid_color_device() || !runtime.valid_color_port(clip)) break;
        const u32 port = runtime.r32(runtime.graf_global);
        const bool foreground = op == 0xaa14 || op == 0xaa19;
        if (op == 0xaa19 || op == 0xaa1a) {
          std::array<uint16_t, 3> color{};
          for (u32 n = 0; n < 3; ++n) color[n] = runtime.r16(port + (foreground ? 36 : 42) + n * 2);
          for (u32 n = 0; n < 3; ++n) runtime.w16(address + n * 2, color[n]);
        } else {
          std::array<uint16_t, 3> color{};
          for (u32 n = 0; n < 3; ++n) color[n] = runtime.r16(address + 2 * n);
          u32 index;
          if (!runtime.quickdraw->color_to_index(color, index) || index > 255) {
            std::fprintf(stderr, "cocaine: cannot resolve 68k QuickDraw RGBColor\n");
            break;
          }
          for (u32 n = 0; n < 3; ++n)
            runtime.w16(port + (foreground ? 36 : 42) + n * 2, color[n]);
          runtime.w32(port + (foreground ? 80 : 84), index);
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa35 || op == 0xaa36) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, op == 0xaa36 ? 6 : 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k color operation stack\n");
          break;
        }
        const u32 address = runtime.r32(sp);
        if ((address & 1) || address < 0x1000 || !runtime.valid(address, 6) ||
            (address < sp + (op == 0xaa36 ? 6 : 4) && (u64)address + 6 > sp)) {
          std::fprintf(stderr, "cocaine: invalid 68k color operation pointer\n");
          break;
        }
        if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
        std::array<uint16_t, 3> color{};
        for (u32 n = 0; n < 3; ++n) color[n] = runtime.r16(address + n * 2);
        if (op == 0xaa35) {
          if (!runtime.quickdraw->invert_color(color)) break;
          for (u32 n = 0; n < 3; ++n) runtime.w16(address + n * 2, color[n]);
        } else {
          bool real;
          if (!runtime.quickdraw->real_color(color, real)) break;
          runtime.w16(sp + 4, real ? 1 : 0);
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa87c || op == 0xa89d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.graf_initialized || !runtime.quickdraw || (sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k pattern trap stack or state\n");
          break;
        }
        const u32 address = runtime.r32(sp), port = runtime.r32(runtime.graf_global);
        if ((address & 1) || address < 0x1000 || !runtime.valid(address, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k port pattern pointer\n");
          break;
        }
        std::array<u8, 8> pen{}, background{};
        if (!runtime.color_patterns(port, pen, background)) break;
        const auto found = std::find_if(runtime.color_ports.begin(), runtime.color_ports.end(),
                                       [port](const ColorPort& item) { return item.address == port; });
        const u32 destination = found == runtime.color_ports.end()
            ? port + (op == 0xa87c ? 32 : 58)
            : found->addresses[op == 0xa87c ? 4 : 5] + 20;
        std::array<u8, 8> bytes{};
        std::copy_n(runtime.memory.begin() + address, 8, bytes.begin());
        if (found != runtime.color_ports.end() &&
            !runtime.clear_port_pixel_pattern(found->handles[op == 0xa87c ? 4 : 5])) break;
        std::copy(bytes.begin(), bytes.end(), runtime.memory.begin() + destination);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa891 || op == 0xa892 || op == 0xa893 || op == 0xa894 ||
                 op == 0xa896 || op == 0xa897 || op == 0xa898 || op == 0xa899 ||
                 op == 0xa89a || op == 0xa89b || op == 0xa89c || op == 0xa89e) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 size = (op >= 0xa891 && op <= 0xa894) || (op >= 0xa898 && op <= 0xa89b) ? 4 :
                         op == 0xa89c ? 2 : 0;
        if (!runtime.graf_initialized || !runtime.quickdraw || (sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k pen trap stack or state\n");
          break;
        }
        const u32 port = runtime.r32(runtime.graf_global);
        const auto found = std::find_if(runtime.color_ports.begin(), runtime.color_ports.end(),
                                       [port](const ColorPort& item) { return item.address == port; });
        const bool monochrome = found == runtime.color_ports.end();
        const bool intact = monochrome
            ? runtime.mono_port_handles_intact(port) : runtime.color_port_handles_intact(*found);
        if (!intact) {
          std::fprintf(stderr, "cocaine: invalid 68k pen port "
                               "(trap=0x%04x pc=0x%08x port=0x%08x)\n", op, pc, port);
          break;
        }
        if (op == 0xa898 || op == 0xa899) {
          const u32 address = runtime.r32(sp);
          if ((address & 1) || address < 0x1000 || !runtime.valid(address, 18)) {
            std::fprintf(stderr, "cocaine: invalid 68k pen-state pointer\n");
            break;
          }
          std::array<u8, 8> pen{}, background{};
          if (monochrome)
            std::copy_n(runtime.memory.begin() + port + 58, 8, pen.begin());
          else if (!runtime.color_patterns(port, pen, background)) break;
          if (op == 0xa898) {
            std::copy_n(runtime.memory.begin() + port + 48, 10, runtime.memory.begin() + address);
            std::copy(pen.begin(), pen.end(), runtime.memory.begin() + address + 10);
          } else {
            if ((int16_t)runtime.r16(address + 4) < 0 ||
                (int16_t)runtime.r16(address + 6) < 0) {
              std::fprintf(stderr, "cocaine: invalid 68k pen-state size\n");
              break;
            }
            std::array<u8, 18> state{};
            std::copy_n(runtime.memory.begin() + address, state.size(), state.begin());
            std::copy_n(state.begin(), 10, runtime.memory.begin() + port + 48);
            const u32 pattern = monochrome ? port + 58 : found->addresses[5] + 20;
            if (!monochrome) {
              if (!runtime.clear_port_pixel_pattern(found->handles[5])) break;
            }
            std::copy_n(state.begin() + 10, 8, runtime.memory.begin() + pattern);
          }
        } else if (op == 0xa89a) {
          const u32 address = runtime.r32(sp);
          if ((address & 1) || address < 0x1000 || !runtime.valid(address, 4)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetPen destination\n");
            break;
          }
          runtime.w32(address, runtime.r32(port + 48));
        } else if (op >= 0xa891 && op <= 0xa894) {
          const u16 v = runtime.r16(sp), h = runtime.r16(sp + 2);
          const bool relative = op == 0xa892 || op == 0xa894;
          const u16 next_v = relative ? runtime.r16(port + 48) + v : v;
          const u16 next_h = relative ? runtime.r16(port + 50) + h : h;
          if (op == 0xa891 || op == 0xa892) {
            classic_region::Region clip;
            std::array<u8, 8> pen_pattern{}, background_pattern{};
            if (!runtime.init_color(sp) || !runtime.valid_color_device() ||
                !runtime.valid_color_port(clip) ||
                !runtime.color_patterns(port, pen_pattern, background_pattern)) break;
            const std::array<int16_t, 2> from = {(int16_t)runtime.r16(port + 48),
                                                  (int16_t)runtime.r16(port + 50)};
            const std::array<int16_t, 2> to = {(int16_t)next_v, (int16_t)next_h};
            const auto origin = runtime.color_bitmap_origin(port);
            std::array<uint16_t, 3> foreground{}, background{};
            runtime.port_colors(port, foreground, background);
            if (!runtime.quickdraw->draw_line(
                  from, to, runtime.clip_rectangles(clip, origin[0], origin[1]),
                  (int16_t)runtime.r16(port + 54), (int16_t)runtime.r16(port + 52),
                  (int16_t)runtime.r16(port + 56), (int16_t)runtime.r16(port + 66) >= 0,
                  foreground, background, pen_pattern, background_pattern,
                  runtime.color_port_pixels(port))) break;
          }
          runtime.w16(port + 48, next_v);
          runtime.w16(port + 50, next_h);
        } else if (op == 0xa896 || op == 0xa897) {
          runtime.w16(port + 66, runtime.r16(port + 66) + (op == 0xa896 ? -1 : 1));
        } else if (op == 0xa89b) {
          const u16 height = runtime.r16(sp), width = runtime.r16(sp + 2);
          if ((int16_t)height < 0 || (int16_t)width < 0) {
            std::fprintf(stderr, "cocaine: invalid 68k pen size\n");
            break;
          }
          runtime.w16(port + 52, height);
          runtime.w16(port + 54, width);
        } else if (op == 0xa89c) {
          runtime.w16(port + 56, runtime.r16(sp));
        } else {
          runtime.w16(port + 52, 1);
          runtime.w16(port + 54, 1);
          runtime.w16(port + 56, 8);
          const u32 pattern = monochrome ? port + 58 : found->addresses[5] + 20;
          if (!monochrome) {
            if (!runtime.clear_port_pixel_pattern(found->handles[5])) break;
          }
          runtime.w32(pattern, 0xffffffff);
          runtime.w32(pattern + 4, 0xffffffff);
        }
        m68k_set_reg(M68K_REG_SP, sp + size);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8d3 || op == 0xaa12 || op == 0xaa0e) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const bool color_fill = op != 0xa8d3;
        const u32 size = color_fill ? 8 : 4;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s stack\n",
                       op == 0xaa0e ? "FillCRect" : color_fill ? "FillCRgn" : "PaintRgn");
          break;
        }
        classic_region::Region region, clip;
        std::vector<u8> pattern;
        if (op == 0xaa0e) {
          const u32 rect = runtime.r32(sp + 4);
          if ((rect & 1) || !runtime.valid(rect, 8)) {
            std::fprintf(stderr, "cocaine: invalid 68k FillCRect rectangle\n");
            break;
          }
          const int16_t top = runtime.r16(rect), left = runtime.r16(rect + 2);
          const int16_t bottom = runtime.r16(rect + 4), right = runtime.r16(rect + 6);
          if (top < bottom && left < right) {
            const std::array<classic_region::Band, 1> bands{
                classic_region::Band{top, bottom, {{left, right}}}};
            std::string error;
            if (!classic_region::make_region(bands, region, &error)) {
              std::fprintf(stderr, "cocaine: invalid 68k FillCRect region: %s\n", error.c_str());
              break;
            }
          }
        } else if (!runtime.read_region(runtime.r32(sp + (color_fill ? 4 : 0)), region)) break;
        if ((color_fill && !runtime.flatten_pixel_pattern(runtime.r32(sp), pattern)) ||
            !runtime.init_color(sp) ||
            !runtime.valid_color_device() || !runtime.valid_color_port(clip)) break;
        const u32 port = runtime.r32(runtime.graf_global);
        std::array<u8, 8> pen_pattern{}, background_pattern{};
        if (!runtime.color_patterns(port, pen_pattern, background_pattern)) break;
        std::array<uint16_t, 3> foreground{}, background{};
        runtime.port_colors(port, foreground, background);
        const auto origin = runtime.color_bitmap_origin(port);
        const auto rectangles = runtime.clip_rectangles(region);
        const auto clipping = runtime.clip_rectangles(clip, origin[0], origin[1]);
        const auto pixels = runtime.color_port_pixels(port);
        const bool drawn = color_fill
            ? runtime.quickdraw->fill_color_region(
                rectangles, clipping, pattern, (int16_t)runtime.r16(port + 54),
                (int16_t)runtime.r16(port + 52), (int16_t)runtime.r16(port + 56),
                (int16_t)runtime.r16(port + 66) >= 0, foreground, background,
                pen_pattern, background_pattern, pixels)
            : runtime.quickdraw->paint_region(
                rectangles, clipping, (int16_t)runtime.r16(port + 54),
                (int16_t)runtime.r16(port + 52), (int16_t)runtime.r16(port + 56),
                (int16_t)runtime.r16(port + 66) >= 0, foreground, background,
                pen_pattern, background_pattern, pixels);
        if (!drawn) break;
        m68k_set_reg(M68K_REG_SP, sp + size);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if ((op >= 0xa8a1 && op <= 0xa8a5) ||
                 (op >= 0xa8b0 && op <= 0xa8b4) ||
                 (op >= 0xa8b7 && op <= 0xa8bb) ||
                 (op >= 0xa8be && op <= 0xa8c2)) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const ClassicShape shape = op <= 0xa8a5 ? ClassicShape::Rectangle :
                                   op <= 0xa8b4 ? ClassicShape::RoundRectangle :
                                   op <= 0xa8bb ? ClassicShape::Oval : ClassicShape::Arc;
        const u16 base = shape == ClassicShape::Rectangle ? 0xa8a1 :
                         shape == ClassicShape::RoundRectangle ? 0xa8b0 :
                         shape == ClassicShape::Oval ? 0xa8b7 : 0xa8be;
        const ClassicRectOperation operation = (ClassicRectOperation)(op - base);
        const bool extra_parameters = shape == ClassicShape::RoundRectangle || shape == ClassicShape::Arc;
        const u32 pattern_size = operation == ClassicRectOperation::Fill ? 4 : 0;
        const u32 parameter_size = extra_parameters ? 4 : 0;
        const u32 size = 4 + pattern_size + parameter_size;
        if ((sp & 1) || !runtime.valid(sp, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k rectangle drawing stack\n");
          break;
        }
        const u32 address = runtime.r32(sp + pattern_size + parameter_size);
        if ((address & 1) || address < 0x1000 || !runtime.valid(address, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k rectangle pointer\n");
          break;
        }
        classic_region::Region clip;
        if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
        const u32 port = runtime.r32(runtime.graf_global);
        const bool mono_erase = op == 0xa8a3 && runtime.application_mono_port(port);
        if (!(mono_erase ? runtime.valid_mono_bitmap_port(port, clip, true)
                         : runtime.valid_color_port(clip))) break;
        std::array<u8, 8> pen_pattern{}, background_pattern{};
        if (!runtime.color_patterns(port, pen_pattern, background_pattern)) break;
        std::array<int16_t, 4> rect{};
        std::array<int16_t, 2> parameters{};
        if (extra_parameters) {
          parameters[0] = (int16_t)runtime.r16(sp + pattern_size + 2);
          parameters[1] = (int16_t)runtime.r16(sp + pattern_size);
        }
        std::array<uint16_t, 3> foreground{}, background{};
        std::array<uint8_t, 8> pattern{};
        if (operation == ClassicRectOperation::Fill) {
          const u32 pattern_address = runtime.r32(sp);
          if ((pattern_address & 1) || pattern_address < 0x1000 ||
              !runtime.valid(pattern_address, pattern.size())) {
            std::fprintf(stderr, "cocaine: invalid 68k fill pattern pointer\n");
            break;
          }
          std::copy_n(runtime.memory.begin() + pattern_address, pattern.size(), pattern.begin());
        }
        for (u32 n = 0; n < 4; ++n) rect[n] = (int16_t)runtime.r16(address + 2 * n);
        runtime.port_colors(port, foreground, background);
        const auto origin = runtime.color_bitmap_origin(port);
        const ClassicClip clipping = runtime.clip_rectangles(clip, origin[0], origin[1]);
        const auto draw = [&](const ClassicClip& drawing_clip, std::span<u8> pixels) {
          return runtime.quickdraw->draw_shape(
              shape, operation, rect, parameters, drawing_clip,
              (int16_t)runtime.r16(port + 54), (int16_t)runtime.r16(port + 52),
              (int16_t)runtime.r16(port + 56), (int16_t)runtime.r16(port + 66) >= 0,
              foreground, background, pen_pattern, background_pattern, pattern, pixels);
        };
        bool drawn = true;
        const int mono_width = mono_erase
            ? (int16_t)runtime.r16(port + 14) - (int16_t)runtime.r16(port + 10) : 0;
        const u32 used = (mono_width + 7) / 8;
        if (mono_erase && used > runtime.r16(port + 6)) {
          if (runtime.quickdraw->region_recording()) {
            std::fprintf(stderr, "cocaine: overlapping 68k bitmap rows during region recording are unsupported\n");
            break;
          }
          u32 base;
          u16 row, width, height;
          if (!runtime.mono_bitmap(port, base, row, width, height, true)) break;
          const size_t padded_row = (width + 15u) / 16 * 2;
          std::vector<u8> staging(padded_row * height);
          // Each scanline must observe writes aliased by the preceding scanline.
          for (int y = 0; y < height && drawn; ++y) {
            ClassicClip line_clip;
            for (const auto& r : clipping)
              if (r[0] <= y && y < r[2])
                line_clip.push_back({(int16_t)y, r[1], (int16_t)(y + 1), r[3]});
            if (line_clip.empty()) continue;
            auto source = runtime.memory.begin() + base + size_t(y) * row;
            auto target = staging.begin() + size_t(y) * padded_row;
            std::copy_n(source, used, target);
            drawn = draw(line_clip, staging);
            if (drawn) std::copy_n(target, used, source);
          }
        } else {
          drawn = draw(clipping, runtime.color_port_pixels(port));
        }
        if (!drawn) break;
        m68k_set_reg(M68K_REG_SP, sp + size);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8f6) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8) || !runtime.quickdraw) {
          std::fprintf(stderr, "cocaine: invalid 68k DrawPicture stack or QuickDraw bridge\n");
          break;
        }
        const u32 rect_address = runtime.r32(sp);
        const u32 handle = runtime.r32(sp + 4);
        if ((rect_address & 1) || rect_address < 0x1000 || !runtime.valid(rect_address, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k DrawPicture picture or rectangle\n");
          break;
        }
        std::array<int16_t, 4> rect{};
        for (u32 n = 0; n < 4; ++n)
          rect[n] = (int16_t)runtime.r16(rect_address + 2 * n);
        if (!runtime.draw_picture_in_port(sp, handle, rect)) break;
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa8ec) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 22)) {
          std::fprintf(stderr, "cocaine: invalid 68k CopyBits stack\n");
          break;
        }
        const u32 mask = runtime.r32(sp), mode = runtime.r16(sp + 4);
        const u32 dst_rect_addr = runtime.r32(sp + 6), src_rect_addr = runtime.r32(sp + 10);
        u32 dst = runtime.r32(sp + 14);
        u32 src = runtime.r32(sp + 18);
        if (mode > 7 || !runtime.quickdraw ||
            (src & 1) || src < 0x1000 || !runtime.valid(src, 14) ||
            (src_rect_addr & 1) || src_rect_addr < 0x1000 || !runtime.valid(src_rect_addr, 8) ||
            (dst_rect_addr & 1) || dst_rect_addr < 0x1000 || !runtime.valid(dst_rect_addr, 8)) {
          std::fprintf(stderr, "cocaine: unsupported or invalid 68k CopyBits arguments\n");
          break;
        }
        classic_region::Region clip;
        if (!runtime.init_color(sp) || !runtime.valid_color_device() || !runtime.valid_color_port(clip)) break;
        const u32 port = runtime.r32(runtime.graf_global);
        if (runtime.r32(port + 104)) {
          std::fprintf(stderr, "cocaine: 68k CopyBits custom drawing procedures are unsupported\n");
          break;
        }
        u32 destination_port = port;
        const auto destination_map = std::find_if(
            runtime.color_ports.begin(), runtime.color_ports.end(),
            [dst](const ColorPort& item) { return item.addresses[0] == dst; });
        if (destination_map != runtime.color_ports.end())
          dst = destination_map->address + 2;
        if (dst != port + 2) {
          const auto destination = std::find_if(
              runtime.color_ports.begin(), runtime.color_ports.end(),
              [dst](const ColorPort& item) { return item.address + 2 == dst; });
          if (destination == runtime.color_ports.end() ||
              !runtime.color_port_handles_intact(*destination) ||
              (runtime.r16(dst + 4) & 0xc000) != 0xc000 ||
              !runtime.valid(destination->addresses[0], 50)) {
            std::fprintf(stderr, "cocaine: unsupported 68k CopyBits destination 0x%08x\n", dst);
            break;
          }
          destination_port = destination->address;
          const u32 map = destination->addresses[0];
          const std::array<classic_region::Band, 1> bounds = {
              classic_region::Band{(int16_t)runtime.r16(map + 6),
                                   (int16_t)runtime.r16(map + 10),
                                   {{(int16_t)runtime.r16(map + 8),
                                     (int16_t)runtime.r16(map + 12)}}}};
          std::string error;
          if (!classic_region::make_region(bounds, clip, &error)) {
            std::fprintf(stderr, "cocaine: invalid 68k CopyBits destination bounds: %s\n",
                         error.c_str());
            break;
          }
        }
        if (mask) {
          classic_region::Region region;
          std::string error;
          if (!runtime.read_region(mask, region)) break;
          if (!classic_region::intersect(clip, region, clip, &error)) {
            std::fprintf(stderr, "cocaine: cannot intersect 68k CopyBits mask: %s\n", error.c_str());
            break;
          }
        }
        const auto source_port = std::find_if(runtime.color_ports.begin(), runtime.color_ports.end(),
            [src](const ColorPort& item) { return item.address + 2 == src; });
        if (source_port != runtime.color_ports.end()) {
          if (!runtime.color_port_handles_intact(*source_port) ||
              runtime.r32(src) != source_port->handles[0] ||
              (runtime.r16(src + 4) & 0xc000) != 0xc000) {
            std::fprintf(stderr, "cocaine: invalid 68k CopyBits source color port\n");
            break;
          }
          src = source_port->addresses[0];
        }
        const u32 base = runtime.r32(src), row_flags = runtime.r16(src + 4);
        const bool pixmap = row_flags & 0x8000;
        const u32 row_bytes = row_flags & 0x3fff;
        const u32 depth = pixmap && runtime.valid(src, 50) ? runtime.r16(src + 32) : 1;
        ClassicBitmapFormat format = ClassicBitmapFormat::Monochrome;
        std::span<const u8> source_table;
        if (pixmap) {
          const bool direct = runtime.valid(src, 50) && runtime.r16(src + 30) == 16;
          if (!runtime.valid(src, 50) || runtime.r16(src + 14) != 0 ||
              runtime.r16(src + 16) != 0 ||
              (direct ? ((depth != 16 && depth != 32) || runtime.r16(src + 34) != 3 ||
                         runtime.r16(src + 36) != (depth == 16 ? 5 : 8)) :
                        (runtime.r16(src + 30) != 0 ||
                         (depth != 1 && depth != 2 && depth != 4 && depth != 8) ||
                         runtime.r16(src + 34) != 1 || runtime.r16(src + 36) != depth)) ||
              runtime.r32(src + 38) != 0) {
            std::fprintf(stderr, "cocaine: unsupported 68k CopyBits pixel map "
                         "at 0x%08x version=%u packType=%u pixelType=%u "
                         "depth=%u components=%u componentSize=%u planeBytes=%u\n",
                         src, runtime.valid(src, 50) ? runtime.r16(src + 14) : 0,
                         runtime.valid(src, 50) ? runtime.r16(src + 16) : 0,
                         runtime.valid(src, 50) ? runtime.r16(src + 30) : 0,
                         depth, runtime.valid(src, 50) ? runtime.r16(src + 34) : 0,
                         runtime.valid(src, 50) ? runtime.r16(src + 36) : 0,
                         runtime.valid(src, 50) ? runtime.r32(src + 38) : 0);
            break;
          }
          format = direct ? ClassicBitmapFormat::Direct : ClassicBitmapFormat::Indexed;
        }
        if (format == ClassicBitmapFormat::Indexed) {
          const u32 handle = runtime.r32(src + 42);
          if ((handle & 1) || handle < 0x1000 || !runtime.valid(handle, 4)) {
            std::fprintf(stderr, "cocaine: invalid 68k CopyBits color-table handle\n");
            break;
          }
          const u32 table = runtime.r32(handle);
          if ((table & 1) || table < 0x1000 || !runtime.valid(table, 8) ||
              runtime.r16(table + 6) > 255) {
            std::fprintf(stderr, "cocaine: unsupported or invalid 68k CopyBits color table\n");
            break;
          }
          const u32 table_size = 8 + ((u32)runtime.r16(table + 6) + 1) * 8;
          if (!runtime.valid(table, table_size)) {
            std::fprintf(stderr, "cocaine: unsupported or invalid 68k CopyBits color table\n");
            break;
          }
          const auto destination_table = runtime.color_port_table(destination_port);
          if (table_size != destination_table.size() ||
              !std::equal(destination_table.begin(), destination_table.end(),
                          runtime.memory.begin() + table))
            source_table = std::span<const u8>(runtime.memory.data() + table, table_size);
        }
        std::array<int16_t, 4> bounds{}, src_rect{}, dst_rect{};
        for (u32 n = 0; n < 4; ++n) {
          bounds[n] = (int16_t)runtime.r16(src + 6 + n * 2);
          src_rect[n] = (int16_t)runtime.r16(src_rect_addr + n * 2);
          dst_rect[n] = (int16_t)runtime.r16(dst_rect_addr + n * 2);
        }
        const int width = (int)bounds[3] - bounds[1], height = (int)bounds[2] - bounds[0];
        const u64 bytes = (u64)row_bytes * (height > 0 ? (u32)height : 0);
        const bool empty = src_rect[2] <= src_rect[0] || src_rect[3] <= src_rect[1] ||
                           dst_rect[2] <= dst_rect[0] || dst_rect[3] <= dst_rect[1];
        if ((row_flags & 0x4001) || !row_bytes || width <= 0 || height <= 0 ||
            (u64)(u32)width * depth > (u64)row_bytes * 8 ||
            base < 0x1000 || !runtime.valid(base, bytes) ||
            (!empty && (src_rect[0] < bounds[0] || src_rect[1] < bounds[1] ||
                        src_rect[2] > bounds[2] || src_rect[3] > bounds[3]))) {
          std::fprintf(stderr, "cocaine: unsupported or invalid 68k CopyBits bitmap or rectangles "
                               "base=0x%08x rowBytes=0x%04x depth=%u "
                               "bounds=(%d,%d,%d,%d) src=(%d,%d,%d,%d) dst=(%d,%d,%d,%d)\n",
                       base, row_flags, depth, bounds[0], bounds[1], bounds[2], bounds[3],
                       src_rect[0], src_rect[1], src_rect[2], src_rect[3],
                       dst_rect[0], dst_rect[1], dst_rect[2], dst_rect[3]);
          break;
        }
        if (!empty) {
          std::array<uint16_t, 3> foreground{}, background{};
          runtime.port_colors(port, foreground, background);
          const auto origin = runtime.color_bitmap_origin(destination_port);
          bool selected = true;
          if (destination_port != port) {
            runtime.w32(runtime.graf_global, destination_port);
            classic_region::Region destination_clip;
            selected = runtime.valid_color_port(destination_clip);
            runtime.w32(runtime.graf_global, port);
          }
          const auto screen_clip = runtime.clip_rectangles(clip, origin[0], origin[1]);
          ClassicClip drag_damage;
          if (!runtime.prepare_screen_drag(destination_port, screen_clip, dst_rect, drag_damage))
            break;
          const bool copied = selected && runtime.quickdraw->copy_bitmap(
                std::span<const u8>(runtime.memory.data() + base, (size_t)bytes), (u16)row_bytes, format,
                (u16)depth,
                (int16_t)mode, source_table,
                bounds, src_rect, dst_rect,
                screen_clip, foreground, background,
                runtime.color_port_pixels(destination_port));
          bool restored = true;
          if (destination_port != port) {
            classic_region::Region current_clip;
            restored = runtime.valid_color_port(current_clip);
          }
          if (!copied || !restored) break;
          runtime.finish_screen_drag(drag_damage);
        }
        m68k_set_reg(M68K_REG_SP, sp + 22);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa16 || op == 0xaa17) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k color pixel stack\n");
          break;
        }
        const u32 color_addr = runtime.r32(sp);
        const int16_t y = (int16_t)runtime.r16(sp + 4), x = (int16_t)runtime.r16(sp + 6);
        if ((color_addr & 1) || color_addr < 0x1000 || !runtime.valid(color_addr, 6) ||
            (color_addr < sp + 8 && (u64)color_addr + 6 > sp)) {
          std::fprintf(stderr, "cocaine: invalid 68k color pixel arguments\n");
          break;
        }
        classic_region::Region clip;
        if (!runtime.init_color(sp) || !runtime.valid_color_device() || !runtime.valid_color_port(clip)) break;
        const u32 port = runtime.r32(runtime.graf_global);
        const auto origin = runtime.color_bitmap_origin(port);
        const int screen_x = (int)x - origin[0];
        const int screen_y = (int)y - origin[1];
        const bool mono = runtime.application_mono_port(port);
        const u32 map = mono ? port + 2 : port == runtime.window_port
            ? runtime.r32(runtime.color_pixmap) : runtime.r32(runtime.r32(port + 2));
        const int width = (int16_t)runtime.r16(map + 12) - (int16_t)runtime.r16(map + 8);
        const int height = (int16_t)runtime.r16(map + 10) - (int16_t)runtime.r16(map + 6);
        const u32 row_bytes = runtime.r16(map + 4) & 0x3fff;
        if (screen_x < 0 || screen_x >= width || screen_y < 0 || screen_y >= height) {
          std::fprintf(stderr, "cocaine: invalid 68k color pixel arguments\n");
          break;
        }
        auto pixels = runtime.color_port_pixels(port);
        const size_t pixel = (size_t)screen_y * row_bytes + (mono ? screen_x / 8 : screen_x);
        const u8 bit = 0x80 >> (screen_x & 7);
        std::array<uint16_t, 3> color{};
        const bool inside = std::any_of(clip.bands().begin(), clip.bands().end(),
            [x, y](const classic_region::Band& band) {
              return y >= band.top && y < band.bottom &&
                     std::any_of(band.spans.begin(), band.spans.end(),
                         [x](const classic_region::Span& span) { return x >= span.left && x < span.right; });
            });
        if (op == 0xaa16 && inside) {
          for (u32 n = 0; n < 3; ++n) color[n] = runtime.r16(color_addr + 2 * n);
          u8 index;
          if (!runtime.quickdraw->set_pixel(x, y, color, index)) break;
          if (mono) pixels[pixel] = (pixels[pixel] & ~bit) | (index ? bit : 0);
          else pixels[pixel] = index;
        } else if (op == 0xaa17) {
          const u8 index = mono ? (pixels[pixel] & bit ? 1 : 0) : pixels[pixel];
          if (!runtime.quickdraw->get_pixel(x, y, index, color)) break;
          for (u32 n = 0; n < 3; ++n) runtime.w16(color_addr + 2 * n, color[n]);
        }
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa40) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k QDError stack\n");
          break;
        }
        int16_t error;
        if (!runtime.init_color(sp) || !runtime.quickdraw->quickdraw_error(error)) break;
        runtime.w16(sp, (u16)error);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa39) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 10)) {
          std::fprintf(stderr, "cocaine: invalid 68k MakeITable stack\n");
          break;
        }
        if (!runtime.init_color(sp) || !runtime.valid_color_device(false)) break;
        if (runtime.r16(sp) || runtime.r32(sp + 2) || runtime.r32(sp + 6)) {
          const u32 device_handle = runtime.current_device;
          if (!runtime.valid(device_handle, 4) || !runtime.valid(runtime.r32(device_handle), 26)) {
            std::fprintf(stderr, "cocaine: invalid 68k MakeITable current device\n");
            break;
          }
          const u32 device = runtime.r32(device_handle);
          u32 table_handle = runtime.r32(sp + 6);
          if (!table_handle) {
            const u32 pixmap_handle = runtime.r32(device + 22);
            if (!runtime.valid(pixmap_handle, 4) || !runtime.valid(runtime.r32(pixmap_handle), 46)) {
              std::fprintf(stderr, "cocaine: invalid 68k MakeITable device pixel map\n");
              break;
            }
            table_handle = runtime.r32(runtime.r32(pixmap_handle) + 42);
          }
          u32 table, count;
          if (!runtime.palette_color_table(table_handle, table, count)) break;
          if (count > 256) {
            std::fprintf(stderr, "cocaine: unsupported 68k MakeITable color count %u\n", count);
            break;
          }
          int16_t resolution = (int16_t)runtime.r16(sp);
          if (!resolution) resolution = (int16_t)runtime.r16(device + 10);
          if (!resolution) resolution = 4;
          if (resolution < 3 || resolution > 5) {
            std::fprintf(stderr, "cocaine: unsupported 68k MakeITable resolution %d\n", resolution);
            break;
          }
          const std::vector<u8> contents(runtime.memory.begin() + table,
                                         runtime.memory.begin() + table + 8 + count * 8);
          std::vector<u8> inverse;
          if (!runtime.quickdraw->make_inverse_table(contents, resolution, inverse)) break;
          u32 inverse_handle = runtime.r32(sp + 2);
          bool created = false;
          if (!inverse_handle) {
            inverse_handle = runtime.r32(device + 6);
            if (!inverse_handle) {
              if (runtime.new_handle(8, sp, true, inverse_handle)) {
                std::fprintf(stderr, "cocaine: cannot allocate 68k inverse-table handle\n");
                break;
              }
              created = true;
            }
          }
          const int error = runtime.set_handle_size(inverse_handle, (u32)inverse.size(), sp);
          if (error) {
            if (created) runtime.dispose_managed_handle(inverse_handle);
            std::fprintf(stderr, "cocaine: cannot resize 68k inverse table: %d\n", error);
            break;
          }
          std::copy(inverse.begin(), inverse.end(), runtime.memory.begin() + runtime.r32(inverse_handle));
          if (created) runtime.w32(device + 6, inverse_handle);
        } else {
          const u32 table = runtime.r32(runtime.color_table);
          if (!std::equal(runtime.color_table_snapshot.begin() + 4,
                          runtime.color_table_snapshot.begin() + 8,
                          runtime.memory.begin() + table + 4)) {
            std::fprintf(stderr, "cocaine: invalid 68k device color-table header\n");
            break;
          }
          const std::span<const u8> contents(runtime.memory.data() + table,
                                             runtime.color_table_snapshot.size());
          if (!runtime.quickdraw->rebuild_device_inverse_table(contents)) break;
          runtime.color_table_snapshot.assign(contents.begin(), contents.end());
        }
        m68k_set_reg(M68K_REG_SP, sp + 10);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa3d || op == 0xaa3e) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const char* name = op == 0xaa3d ? "ProtectEntry" : "ReserveEntry";
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k %s stack\n", name);
          break;
        }
        if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
        if (runtime.current_device != runtime.color_device) {
          std::fprintf(stderr, "cocaine: 68k %s requires the screen graphics device\n", name);
          break;
        }
        std::vector<u8> table = runtime.color_table_snapshot;
        const int16_t index = (int16_t)runtime.r16(sp + 2);
        const bool enabled = runtime.r8(sp) != 0;
        if (!(op == 0xaa3d ? runtime.quickdraw->protect_entry(index, enabled, table)
                           : runtime.quickdraw->reserve_entry(index, enabled, table))) break;
        if (table.size() != runtime.color_table_snapshot.size()) {
          std::fprintf(stderr, "cocaine: invalid updated 68k color entry flags\n");
          break;
        }
        std::copy(table.begin(), table.end(),
                  runtime.memory.begin() + runtime.r32(runtime.color_table));
        runtime.color_table_snapshot = std::move(table);
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa3f) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k SetEntries stack\n");
          break;
        }
        const u32 address = runtime.r32(sp);
        const int16_t count = (int16_t)runtime.r16(sp + 4);
        const int16_t start = (int16_t)runtime.r16(sp + 6);
        if (count < 0 || count > 255 || start < -1 ||
            (start >= 0 && (int)start + count > 255) ||
            (address & 1) || address < 0x1000 ||
            !runtime.valid(address, (u32)(count + 1) * 8)) {
          std::fprintf(stderr, "cocaine: invalid 68k SetEntries arguments\n");
          break;
        }
        if (start == -1) {
          bool valid_indexes = true;
          for (int i = 0; i <= count; ++i)
            if (runtime.r16(address + 8 * i) > 255) valid_indexes = false;
          if (!valid_indexes) {
            std::fprintf(stderr, "cocaine: invalid 68k SetEntries color index\n");
            break;
          }
        }
        if (!runtime.init_color(sp) || !runtime.valid_color_device(false)) break;
        std::vector<u8> entries(runtime.memory.begin() + address,
                                runtime.memory.begin() + address + (count + 1) * 8);
        std::array<bool, 256> changed{};
        for (int i = 0; i <= count; ++i)
          changed[start == -1 ? runtime.r16(address + 8 * i) : start + i] = true;
        const u32 destination = runtime.r32(runtime.color_table);
        bool valid_table = std::equal(runtime.color_table_snapshot.begin(),
                                      runtime.color_table_snapshot.begin() + 8,
                                      runtime.memory.begin() + destination);
        for (size_t i = 0; i < changed.size() && valid_table; ++i)
          if (!changed[i] &&
              !std::equal(runtime.color_table_snapshot.begin() + 8 + i * 8,
                          runtime.color_table_snapshot.begin() + 16 + i * 8,
                          runtime.memory.begin() + destination + 8 + i * 8))
            valid_table = false;
        if (!valid_table) {
          std::fprintf(stderr, "cocaine: 68k SetEntries has unrelated color-table modifications\n");
          break;
        }
        std::vector<u8> table;
        if (!runtime.quickdraw->set_entries(start, entries, table)) break;
        if (table.size() != runtime.color_table_snapshot.size()) {
          std::fprintf(stderr, "cocaine: invalid updated 68k QuickDraw palette\n");
          break;
        }
        std::copy(table.begin(), table.end(), runtime.memory.begin() + destination);
        runtime.color_table_snapshot = std::move(table);
        m68k_set_reg(M68K_REG_SP, sp + 8);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa33 || op == 0xaa34) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 stack_size = 8;
        if ((sp & 1) || !runtime.valid(sp, stack_size) || !runtime.quickdraw ||
            !runtime.graf_initialized) {
          std::fprintf(stderr, "cocaine: 68k color conversion requires InitGraf and the QuickDraw bridge\n");
          break;
        }
        const u32 color_addr = runtime.r32(sp);
        if ((color_addr & 1) || color_addr < 0x1000 || !runtime.valid(color_addr, 6) ||
            (color_addr < sp + stack_size && (u64)color_addr + 6 > sp)) {
          std::fprintf(stderr, "cocaine: invalid 68k QuickDraw RGBColor pointer\n");
          break;
        }
        if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
        std::array<uint16_t, 3> color{};
        if (op == 0xaa33) {
          for (u32 n = 0; n < 3; ++n) color[n] = runtime.r16(color_addr + 2 * n);
          u32 index;
          if (!runtime.quickdraw->color_to_index(color, index)) break;
          if (index > 255) {
            std::fprintf(stderr, "cocaine: Leopard QuickDraw returned an invalid 8-bit color index\n");
            break;
          }
          runtime.w32(sp + 4, index);
          m68k_set_reg(M68K_REG_SP, sp + 4);
        } else {
          const u32 index = runtime.r32(sp + 4);
          if (index > 255 || !runtime.quickdraw->index_to_color(index, color)) {
            std::fprintf(stderr, "cocaine: invalid or unsupported 68k QuickDraw color index\n");
            break;
          }
          for (u32 n = 0; n < 3; ++n) runtime.w16(color_addr + 2 * n, color[n]);
          m68k_set_reg(M68K_REG_SP, sp + 8);
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if ((op & 0xf800) == 0xa000 &&
                 (classic_file_trap(op & 0xff) || (op & 0xff) == 0x60) &&
                 !((op & 0xff) == 0x60 && (u16)m68k_get_reg(nullptr, M68K_REG_D0) == 8)) {
        u16 word = op;
        const u16 d1 = (u16)m68k_get_reg(nullptr, M68K_REG_D1);
        if (trap_stub && (d1 & 0xf0ff) == (op & 0xf0ff)) word = d1;
        const u32 pb = m68k_get_reg(nullptr, M68K_REG_A0);
        int16_t error = 0;
        if (!runtime.file_manager_trap((u8)word, word & 0x200,
                                       (u16)m68k_get_reg(nullptr, M68K_REG_D0), pb, error)) break;
        m68k_set_reg(M68K_REG_D0, (u32)(int32_t)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error < 0 ? 8u : error == 0 ? 4u : 0u));
        m68k_set_reg(M68K_REG_PC, trap_return);
        if ((word & 0x400) && runtime.r32(pb + 12)) file_completions.push_back(pb);
      } else if (op == 0xaa52 || op == 0xa823) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (sp & 1) {
          std::fprintf(stderr, "cocaine: invalid 68k File Manager stack\n");
          break;
        }
        u32 pop = 0;
        if (!runtime.high_level_file_trap(op == 0xa823, (u16)m68k_get_reg(nullptr, M68K_REG_D0),
                                          sp, pop)) break;
        m68k_set_reg(M68K_REG_SP, sp + pop);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if ((op & 0xf9ff) == 0xa060) {
        const u16 selector = (u16)m68k_get_reg(nullptr, M68K_REG_D0);
        const u32 pb = m68k_get_reg(nullptr, M68K_REG_A0);
        if ((pb & 1) || pb < 0x1000 || !runtime.valid(pb, 62)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetFCBInfo parameter block\n");
          break;
        }
        const u32 name = runtime.r32(pb + 18);
        if (name && (name < 0x1000 || !runtime.valid(name, 32) ||
                     (name < pb + 62 && (u64)name + 32 > pb))) {
          std::fprintf(stderr, "cocaine: invalid 68k GetFCBInfo name buffer\n");
          break;
        }
        const int16_t index = (int16_t)runtime.r16(pb + 28);
        const int16_t reference = (int16_t)runtime.r16(pb + 24);
        const int16_t input_volume = (int16_t)runtime.r16(pb + 22);
        const auto* working_directory = runtime.working_directory(input_volume);
        const int16_t volume = working_directory ? working_directory->volume : input_volume;
        if (index < 0) {
          std::fprintf(stderr, "cocaine: unsupported negative 68k GetFCBInfo index\n");
          break;
        }
        int16_t error = 0;
        ClassicFCBInfo info;
        bool forwarded = false;
        if (!index && runtime.leopard_file(reference)) {
          if (!runtime.forward_file_block("PBGetFCBInfoSync", pb, 62,
                                          Runtime::kFileName | Runtime::kFileReference, error)) break;
          forwarded = true;
        } else if (!index && reference != kApplicationResourceFile) {
          error = -51;
        } else if (index > 1 && !volume) {
          error = -38;
        } else if (!runtime.filesystem) {
          std::fprintf(stderr, "cocaine: 68k GetFCBInfo requires the Leopard filesystem bridge\n");
          break;
        } else if (!runtime.filesystem->get_application_fcb(name != 0, info)) {
          break;
        } else {
          error = info.error;
          if (!error && index && volume && volume != info.volume_reference &&
              volume != info.working_directory_reference) {
            std::fprintf(stderr, "cocaine: unsupported 68k GetFCBInfo volume reference %d\n", volume);
            break;
          }
          if (!error && index > 1) error = -38;
        }
        if (!forwarded && !error && name && info.name[0] > 31) {
          std::fprintf(stderr, "cocaine: invalid Classic file-control-block name\n");
          break;
        }
        if (!forwarded) runtime.w32(pb + 12, 0);
        runtime.w16(pb + 16, (u16)error);
        if (!forwarded && !error) {
          runtime.w16(pb + 24, kApplicationResourceFile);
          std::copy(info.fields.begin(), info.fields.end(), runtime.memory.begin() + pb + 32);
          if (name) std::copy_n(info.name.begin(), 1 + info.name[0], runtime.memory.begin() + name);
        }
        m68k_set_reg(M68K_REG_D0, (u32)(int32_t)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error < 0 ? 8u : error == 0 ? 4u : 0u));
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa014 || op == 0xa214) {
        const u32 pb = m68k_get_reg(nullptr, M68K_REG_A0);
        const bool hierarchical = op == 0xa214;
        const u32 pb_size = hierarchical ? 52 : 24;
        if ((pb & 1) || pb < 0x1000 || !runtime.valid(pb, pb_size)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetVol parameter block\n");
          break;
        }
        const u32 name = runtime.r32(pb + 18);
        if (name && (name < 0x1000 || !runtime.valid(name, 32) ||
                     (name < pb + pb_size && (u64)name + 32 > pb))) {
          std::fprintf(stderr, "cocaine: invalid 68k GetVol volume-name buffer\n");
          break;
        }
        if (!runtime.filesystem) {
          std::fprintf(stderr, "cocaine: 68k GetVol requires the Leopard filesystem bridge\n");
          break;
        }
        ClassicVolumeInfo info;
        if (!runtime.filesystem->get_volume(hierarchical, name != 0, info)) break;
        if (!info.error && runtime.default_working_directory &&
            (hierarchical || runtime.default_was_setvol))
          info.reference = runtime.default_working_directory;
        if (!info.error && hierarchical && runtime.default_working_directory)
          if (const auto* wd = runtime.working_directory(runtime.default_working_directory))
            info.process_id = wd->process;
        if (!info.error && !hierarchical && name && runtime.default_was_setvol &&
            runtime.default_working_directory &&
            !runtime.default_directory_name(info.name, info.error)) break;
        if (!info.error && name && info.name[0] > 31) {
          std::fprintf(stderr, "cocaine: invalid Classic filesystem volume name\n");
          break;
        }
        runtime.w16(pb + 16, (u16)info.error);
        if (!info.error) {
          runtime.w16(pb + 22, (u16)info.reference);
          if (hierarchical) {
            runtime.w32(pb + 28, info.process_id);
            runtime.w16(pb + 32, (u16)info.volume_reference);
            runtime.w32(pb + 48, info.directory_id);
          }
          if (name) std::copy_n(info.name.begin(), 1 + info.name[0], runtime.memory.begin() + name);
        }
        m68k_set_reg(M68K_REG_D0, (u32)(int32_t)info.error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (info.error < 0 ? 8u : info.error == 0 ? 4u : 0u));
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa90) {
        if (!runtime.init_palettes(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa91) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.new_palette(sp)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa92) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!quickdraw || (sp & 1) || !runtime.valid(sp, 6)) {
          std::fprintf(stderr, "cocaine: invalid 68k GetNewPalette stack or QuickDraw state\n");
          break;
        }
        const ClassicResource* resource = runtime.find(0x706c7474, runtime.r16(sp), true);
        u32 handle = 0;
        if (resource && !runtime.palette_from_resource(*resource, sp, handle)) break;
        runtime.w32(sp + 2, handle);
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa93 || op == 0xaa94) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k palette operation stack\n");
          break;
        }
        const u32 value = runtime.r32(sp);
        if (op == 0xaa94) {
          if (!runtime.activate_palette(value, sp)) break;
        } else if (value) {
          u32 address, count;
          if (!runtime.palette_data(value, address, count) ||
              runtime.dispose_managed_handle(value)) break;
        }
        m68k_set_reg(M68K_REG_SP, sp + 4);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa95) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.set_palette(sp)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa96) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (!runtime.get_palette(sp)) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa97 || op == 0xaa98) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || !runtime.valid(sp, 2)) {
          std::fprintf(stderr, "cocaine: invalid 68k palette color stack\n");
          break;
        }
        u32 index;
        if (!runtime.palette_color((int16_t)runtime.r16(sp), sp, true, op == 0xaa97, index)) break;
        m68k_set_reg(M68K_REG_SP, sp + 2);
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa99 || op == 0xaa9a) {
        if (!runtime.animate_palette(op, m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaa9f) {
        if (!runtime.ctab_to_palette(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op >= 0xaa9b && op <= 0xaa9e) {
        if (!runtime.palette_entry(op, m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaaa0) {
        if (!runtime.palette_to_ctab(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaaa1) {
        if (!runtime.copy_palette_entries(m68k_get_reg(nullptr, M68K_REG_SP))) break;
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xaaa2) {
        const u32 selector = m68k_get_reg(nullptr, M68K_REG_D0) & 0xffff;
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if (selector == 0) {
          if ((sp & 1) || !runtime.valid(sp, 6)) {
            std::fprintf(stderr, "cocaine: invalid 68k Entry2Index stack\n");
            break;
          }
          u32 index;
          if (!runtime.palette_color((int16_t)runtime.r16(sp), sp, false, false, index)) break;
          runtime.w32(sp + 2, index);
          m68k_set_reg(M68K_REG_SP, sp + 2);
        } else if (selector == 2) {
          if ((sp & 1) || !runtime.valid(sp, 4) ||
              !runtime.init_color(sp) || runtime.r32(sp) != runtime.color_device) {
            std::fprintf(stderr, "cocaine: invalid 68k RestoreDeviceClut device or stack\n");
            break;
          }
          if (!runtime.install_palette_table(runtime.default_color_table)) break;
          runtime.active_palette = 0;
          runtime.palette_reserved.fill(false);
          for (PaletteState& palette : runtime.palettes) palette.indexes.clear();
          m68k_set_reg(M68K_REG_SP, sp + 4);
        } else if (selector == 3) {
          if ((sp & 1) || !runtime.valid(sp, 6)) {
            std::fprintf(stderr, "cocaine: invalid 68k ResizePalette stack\n");
            break;
          }
          const int16_t count = (int16_t)runtime.r16(sp);
          if (count < 0 || !runtime.resize_palette(runtime.r32(sp + 2), (u32)count, sp)) break;
          m68k_set_reg(M68K_REG_SP, sp + 6);
        } else if (selector == 0x0a14) {
          if ((sp & 1) || !runtime.valid(sp, 12)) {
            std::fprintf(stderr, "cocaine: invalid 68k HasDepth stack\n");
            break;
          }
          const u16 flags = runtime.r16(sp), which_flags = runtime.r16(sp + 2);
          const int16_t depth = (int16_t)runtime.r16(sp + 4);
          const u32 device = runtime.r32(sp + 6);
          if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
          if (device != runtime.color_device) {
            std::fprintf(stderr, "cocaine: invalid or unsupported 68k HasDepth graphics device\n");
            break;
          }
          if (which_flags != 0 || flags > 1) {
            std::fprintf(stderr, "cocaine: unsupported 68k HasDepth flags %u/%u\n",
                         which_flags, flags);
            break;
          }
          // The modeled display has only the standard 8-bit color video mode.
          runtime.w16(sp + 10, depth == 8 && flags == 1 ? 0x83 : 0);
          m68k_set_reg(M68K_REG_SP, sp + 10);
        } else if (selector == 0x0616 || selector == 0x0417) {
          const bool set = selector == 0x0616;
          if ((sp & 1) || !runtime.valid(sp, 6)) {
            std::fprintf(stderr, "cocaine: invalid 68k palette updates stack\n");
            break;
          }
          u32 address, count;
          PaletteState* palette = runtime.palette_data(runtime.r32(sp + (set ? 2 : 0)), address, count);
          if (!palette) break;
          if (set) palette->updates = runtime.r16(sp);
          else runtime.w16(sp + 4, palette->updates);
          m68k_set_reg(M68K_REG_SP, sp + (set ? 6 : 4));
        } else {
          std::fprintf(stderr, "cocaine: unsupported 68k PaletteDispatch selector 0x%04x\n", selector);
          break;
        }
        m68k_set_reg(M68K_REG_PC, trap_return);
      } else if (op == 0xa090) {
        const int16_t version = (int16_t)m68k_get_reg(nullptr, M68K_REG_D0);
        const u32 address = m68k_get_reg(nullptr, M68K_REG_A0);
        if ((address & 1) || address < 0x1000 || !runtime.valid(address, 16)) {
          std::fprintf(stderr, "cocaine: invalid 68k SysEnvirons record 0x%08x\n", address);
          break;
        }
        const int error = version <= 0 ? -5501 : version > 2 ? -5502 : 0;
        if (error) {
          std::fprintf(stderr, "cocaine: unsupported 68k SysEnvirons version %d\n", version);
        } else {
          std::fill_n(runtime.memory.begin() + address, 16, 0);
          runtime.w16(address, 2);
          runtime.w16(address + 4, 0x0900);
          runtime.w16(address + 6, 3); // env68020
          runtime.w8(address + 9, quickdraw != nullptr);
        }
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa1ad) {
        const u32 selector = m68k_get_reg(nullptr, M68K_REG_D0);
        const bool system_version = selector == 0x73797376; // 'sysv'
        const bool quickdraw_version = selector == 0x71642020; // 'qd  '
        const bool processor_type = selector == 0x70726f63; // 'proc'
        const bool sound_attributes = selector == 0x736e6420; // 'snd '
        // Mac OS 9 runs on New World Macs, so the matching machine type is reported.
        const bool machine_type = selector == 0x6d616368; // 'mach'
        if (system_version && !runtime.gestalt_warning) {
          std::fprintf(stderr, "cocaine: 68k Gestalt reports a partial Mac OS 9 compatibility target; no System file is present\n");
          runtime.gestalt_warning = true;
        } else if (quickdraw_version && !runtime.quickdraw_warning) {
          std::fprintf(stderr, "cocaine: 68k Gestalt: reporting %s QuickDraw support\n",
                       quickdraw ? "bridge-backed Color" : "partial monochrome");
          runtime.quickdraw_warning = true;
        } else if (!system_version && !quickdraw_version && !machine_type && !processor_type &&
                   !sound_attributes) {
          std::fprintf(stderr, "cocaine: unsupported 68k Gestalt selector 0x%08x\n", selector);
        }
        const int error = system_version || quickdraw_version || machine_type || processor_type ||
                          sound_attributes
                              ? 0 : -5551;
        m68k_set_reg(M68K_REG_A0, system_version ? 0x0900 : machine_type ? 406 : 0);
        if (quickdraw_version && quickdraw) m68k_set_reg(M68K_REG_A0, 0x0220);
        if (processor_type) m68k_set_reg(M68K_REG_A0, 3); // gestalt68020
        if (sound_attributes) {
          const bool output = bool(sound_manager_output);
          const u32 capabilities = output ? 0x1803u : 0; // stereo, mixing, multichannel, 16-bit PCM
          m68k_set_reg(M68K_REG_A0, capabilities | sound_input.attributes() |
              (output && double_buffer_output ? 0x400u : 0));
        }
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if ((op & 0xf8ff) == 0xa046) {
        u32 number = m68k_get_reg(nullptr, M68K_REG_D0);
        bool toolbox = (op & 0x400) != 0;
        if (!(op & 0x200)) {
          number &= 0x1ff;
          toolbox = legacy_toolbox_trap(number);
        }
        m68k_set_reg(M68K_REG_A0, toolbox ? runtime.toolbox_traps[number & 0x3ff]
            : runtime.os_traps[number & 0xff].value_or(
                trap_address(number, false, quickdraw != nullptr, filesystem != nullptr)));
        m68k_set_reg(M68K_REG_D0, 0);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if ((op & 0xf8ff) == 0xa047) {
        u32 number = m68k_get_reg(nullptr, M68K_REG_D0);
        const u32 target = m68k_get_reg(nullptr, M68K_REG_A0);
        const bool legacy = !(op & 0x200);
        const bool toolbox = legacy ? legacy_toolbox_trap(number) : (op & 0x400) != 0;
        if (legacy) number &= 0x1ff;
        if (toolbox) runtime.toolbox_traps[number & 0x3ff] = target;
        else {
          auto& patch = runtime.os_traps[number & 0xff];
          patch = target;
          // Native stubs represent one original OS entry with several flag
          // variants. Restoring any of its stubs restores that whole entry.
          if (target >= kTrapStubs &&
              target < kTrapStubs + sizeof(kTrapEntries) / sizeof(kTrapEntries[0]) * 4 &&
              (target - kTrapStubs) % 4 == 0) {
            const auto& entry = kTrapEntries[(target - kTrapStubs) / 4];
            if (!entry.toolbox && (entry.opcode & 0xff) == (number & 0xff)) patch.reset();
          }
        }
        m68k_set_reg(M68K_REG_D0, 0);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | 4u);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa02d || op == 0xa040 || op == 0xa440) {
        const int error = op == 0xa02d
            ? runtime.set_application_limit(m68k_get_reg(nullptr, M68K_REG_A0))
            : runtime.reserve_memory(m68k_get_reg(nullptr, M68K_REG_D0),
                                     m68k_get_reg(nullptr, M68K_REG_SP), op == 0xa440);
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa036) {
        if (runtime.r32(0x118) != 0) {
          std::fprintf(stderr, "cocaine: 68k MoreMasters with a custom heap zone is not supported\n");
          break;
        }
        const int error = runtime.more_masters() ? 0 : -108;
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa063) {
        if (runtime.r32(0x130) != runtime.application_limit || runtime.r32(0x2aa) != 0) {
          std::fprintf(stderr, "cocaine: 68k MaxApplZone with a custom application zone or limit "
                       "is not supported\n");
          break;
        }
        // The modeled resource arenas are available to their fixed limits from startup.
        runtime.w16(0x220, 0);
        m68k_set_reg(M68K_REG_D0, 0);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa04d || op == 0xa44d) {
        const bool system = op == 0xa44d;
        if (!system && runtime.r32(0x118) != 0) {
          std::fprintf(stderr, "cocaine: 68k PurgeMem with a custom heap zone is not supported\n");
          break;
        }
        const u32 requested = m68k_get_reg(nullptr, M68K_REG_D0);
        const int error = runtime.purge_heap(system, requested,
                                            m68k_get_reg(nullptr, M68K_REG_SP));
        if (error)
          std::fprintf(stderr, "cocaine: 68k PurgeMem cannot satisfy %u bytes (%d)\n",
                       requested, error);
        runtime.w16(0x220, (u16)error);
        m68k_set_reg(M68K_REG_D0, (u32)error);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (error ? 8u : 4u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa061 || op == 0xa461) {
        const bool system = op == 0xa461;
        if (!system && runtime.r32(0x118) != 0) {
          std::fprintf(stderr, "cocaine: 68k MaxBlock with a custom heap zone is not supported\n");
          break;
        }
        u32 size;
        if (!runtime.max_compacted_block(system, m68k_get_reg(nullptr, M68K_REG_SP), size)) break;
        runtime.w16(0x220, 0);
        m68k_set_reg(M68K_REG_D0, size);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa04c || op == 0xa44c) {
        const bool system = op == 0xa44c;
        if (!system && runtime.r32(0x118) != 0) {
          std::fprintf(stderr, "cocaine: 68k CompactMem with a custom heap zone is not supported\n");
          break;
        }
        if (!runtime.compact_heap(system, m68k_get_reg(nullptr, M68K_REG_D0),
                                  m68k_get_reg(nullptr, M68K_REG_SP))) break;
        runtime.w16(0x220, 0);
        m68k_set_reg(M68K_REG_D0,
                    runtime.max_pointer_size(system, m68k_get_reg(nullptr, M68K_REG_SP)));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa162 || op == 0xa562) {
        const bool system = op == 0xa562;
        if (!system && runtime.r32(0x118) != 0) {
          std::fprintf(stderr, "cocaine: 68k PurgeSpace with a custom heap zone is not supported\n");
          break;
        }
        std::pair<u32, u32> space;
        if (!runtime.purge_space(system, m68k_get_reg(nullptr, M68K_REG_SP), space)) break;
        const auto [total, contiguous] = space;
        runtime.w16(0x220, 0);
        m68k_set_reg(M68K_REG_D0, total);
        m68k_set_reg(M68K_REG_A0, contiguous);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa11d || op == 0xa51d) {
        const bool system = op == 0xa51d;
        if (!system && runtime.r32(0x118) != 0) {
          std::fprintf(stderr, "cocaine: 68k MaxMem with a custom heap zone is not supported\n");
          break;
        }
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const int error = runtime.purge_heap(system, UINT32_MAX, sp);
        if (error != 0 && error != -108) break;
        if (!runtime.compact_heap(system, UINT32_MAX, sp)) break;
        runtime.w16(0x220, 0);
        m68k_set_reg(M68K_REG_D0, runtime.max_pointer_size(system, m68k_get_reg(nullptr, M68K_REG_SP)));
        m68k_set_reg(M68K_REG_A0, 0);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if ((op & 0xf8ff) == 0xa03c) {
        // CmpString/EqualString: A0/A1 text, D0 = length1:length2. Case-insensitive unless
        // bit 10 (,CASE); diacriticals only matter with bit 9 (,MARKS) and are compared raw here.
        const u32 a = m68k_get_reg(nullptr, M68K_REG_A0), b = m68k_get_reg(nullptr, M68K_REG_A1);
        const u32 d0 = m68k_get_reg(nullptr, M68K_REG_D0);
        const u32 la = d0 >> 16, lb = d0 & 0xffff;
        if (!runtime.valid(a, la) || !runtime.valid(b, lb)) {
          std::fprintf(stderr, "cocaine: invalid 68k CmpString range\n");
          break;
        }
        bool same = la == lb;
        for (u32 k = 0; same && k < la; ++k) {
          u8 ca = runtime.memory[a + k], cb = runtime.memory[b + k];
          if (!(op & 0x400)) {
            if (ca >= 'a' && ca <= 'z') ca -= 32;
            if (cb >= 'a' && cb <= 'z') cb -= 32;
          }
          same = ca == cb;
        }
        m68k_set_reg(M68K_REG_D0, same ? 0u : 1u);
        const u32 sr = m68k_get_reg(nullptr, M68K_REG_SR);
        m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | (same ? 4u : 0u));
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xa02e || op == 0xa22e) {
        const u32 source = m68k_get_reg(nullptr, M68K_REG_A0);
        const u32 dest = m68k_get_reg(nullptr, M68K_REG_A1);
        const u32 size = m68k_get_reg(nullptr, M68K_REG_D0);
        if (!runtime.valid(source, size) || !runtime.valid(dest, size)) {
          std::fprintf(stderr, "cocaine: invalid 68k BlockMove range\n");
          break;
        }
        memmove(runtime.memory.data() + dest, runtime.memory.data() + source, size);
        runtime.w16(0x220, 0);
        m68k_set_reg(M68K_REG_D0, 0);
        m68k_set_reg(M68K_REG_PC, pc + 2);
      } else if (op == 0xab1d) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        const u32 selector = m68k_get_reg(nullptr, M68K_REG_D0);
        if (selector == 0x00080005) {
          if ((sp & 1) || !runtime.valid(sp, 8)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetGWorld stack\n");
            break;
          }
          const u32 device_out = runtime.r32(sp), port_out = runtime.r32(sp + 4);
          if ((port_out & 1) || port_out < 0x1000 || !runtime.valid(port_out, 4) ||
              (device_out & 1) || device_out < 0x1000 || !runtime.valid(device_out, 4) ||
              (port_out < (u64)sp + 8 && (u64)port_out + 4 > sp) ||
              (device_out < (u64)sp + 8 && (u64)device_out + 4 > sp)) {
            std::fprintf(stderr, "cocaine: invalid 68k GetGWorld destination\n");
            break;
          }
          if (!runtime.init_color(sp) || !runtime.valid_color_device()) break;
          runtime.w32(port_out, runtime.r32(runtime.graf_global));
          runtime.w32(device_out, runtime.current_device);
          m68k_set_reg(M68K_REG_SP, sp + 8);
          m68k_set_reg(M68K_REG_PC, trap_return);
        } else if (selector == 0x00080006) {
          if (!runtime.set_gworld(sp)) break;
          m68k_set_reg(M68K_REG_PC, trap_return);
        } else if (selector == 0x00160000) {
          if ((sp & 1) || !runtime.valid(sp, 24)) {
            std::fprintf(stderr, "cocaine: invalid 68k NewGWorld stack\n");
            break;
          }
          const u32 flags = runtime.r32(sp);
          const u32 device = runtime.r32(sp + 4);
          const u32 table = runtime.r32(sp + 8);
          const u32 bounds = runtime.r32(sp + 12);
          const int16_t depth = (int16_t)runtime.r16(sp + 16);
          const u32 result = runtime.r32(sp + 18);
          if ((flags & ~0x0eu) || (depth != 0 && depth != 8) ||
              (bounds & 1) || !runtime.valid(bounds, 8) ||
              (result & 1) || !runtime.valid(result, 4)) {
            std::fprintf(stderr, "cocaine: unsupported 68k NewGWorld arguments "
                                 "flags=0x%08x device=0x%08x table=0x%08x "
                                 "bounds=0x%08x depth=%d result=0x%08x\n",
                         flags, device, table, bounds, depth, result);
            break;
          }
          if (!runtime.new_gworld(sp, bounds, result, flags, table, device, depth == 0)) break;
          m68k_set_reg(M68K_REG_D0, (u32)(int32_t)(int16_t)runtime.r16(sp + 22));
          m68k_set_reg(M68K_REG_SP, sp + 22);
          m68k_set_reg(M68K_REG_PC, trap_return);
        } else if (selector == 0x00040001 || selector == 0x00040002 ||
                   selector == 0x00040004 || selector == 0x0004000f ||
                   selector == 0x00040012 || selector == 0x00040017) {
          const bool word_result = selector == 0x00040001;
          const bool long_result = selector == 0x0004000f || selector == 0x00040012 ||
                                   selector == 0x00040017;
          if ((sp & 1) || !runtime.valid(sp, 4 + (word_result ? 2 : long_result ? 4 : 0))) {
            std::fprintf(stderr, "cocaine: invalid 68k offscreen operation stack\n");
            break;
          }
          const u32 argument = runtime.r32(sp);
          auto found = std::find_if(runtime.color_ports.begin(), runtime.color_ports.end(),
              [selector, argument](const ColorPort& item) {
                return (item.offscreen || selector != 0x00040004) &&
                       ((selector == 0x00040004 || selector == 0x00040012 ||
                                            selector == 0x00040017)
                                               ? item.address == argument
                                               : item.handles[0] == argument);
              });
          if (found == runtime.color_ports.end() || !runtime.color_port_handles_intact(*found)) {
            std::fprintf(stderr, "cocaine: invalid 68k offscreen world or pixel map "
                         "selector=0x%08x argument=0x%08x\n", selector, argument);
            break;
          }
          if (selector == 0x00040001) {
            found->pixels_locked = true;
            runtime.w16(sp + 4, 1);
          } else if (selector == 0x00040002) {
            found->pixels_locked = false;
          } else if (selector == 0x00040004) {
            if (!runtime.dispose_gworld(argument)) break;
          } else if (selector == 0x0004000f) {
            runtime.w32(sp + 4, runtime.r32(found->addresses[0]));
          } else if (selector == 0x00040012) {
            runtime.w32(sp + 4, !found->offscreen
                                    ? runtime.color_device : found->device_handle);
          } else {
            runtime.w32(sp + 4, found->handles[0]);
          }
          m68k_set_reg(M68K_REG_SP, sp + 4);
          m68k_set_reg(M68K_REG_PC, trap_return);
        } else {
          std::fprintf(stderr,
                       "cocaine: unsupported 68k QDExtensions selector 0x%08x "
                       "arguments=0x%08x,0x%08x\n",
                       selector, runtime.valid(sp, 8) ? runtime.r32(sp) : 0,
                       runtime.valid(sp, 8) ? runtime.r32(sp + 4) : 0);
          break;
        }
      } else {
        std::fprintf(stderr, "cocaine: unimplemented 68k Classic trap 0x%04x at 0x%08x\n",
                     instruction, pc);
        if (std::getenv("COCAINE_CLASSIC_TRAP_DUMP") && pc >= 32 && runtime.valid(pc - 32, 40)) {
          std::fprintf(stderr, "cocaine: code before trap:");
          for (u32 i = 0; i < 40; ++i) std::fprintf(stderr, " %02x", runtime.r8(pc - 32 + i));
          const u32 dsp = m68k_get_reg(nullptr, M68K_REG_SP);
          std::fprintf(stderr, "\ncocaine: sp=0x%08x D0=0x%08x A0=0x%08x stack:", dsp,
                       m68k_get_reg(nullptr, M68K_REG_D0), m68k_get_reg(nullptr, M68K_REG_A0));
          if (runtime.valid(dsp, 16))
            for (u32 i = 0; i < 16; i += 2) std::fprintf(stderr, " %04x", runtime.r16(dsp + i));
          std::fprintf(stderr, "\n");
        }
        break;
      }
      if (trap_stub) {
        const u32 sp = m68k_get_reg(nullptr, M68K_REG_SP);
        if ((sp & 1) || sp < 4 || !runtime.valid(sp - 4, 4)) {
          std::fprintf(stderr, "cocaine: invalid 68k trap return stack\n");
          break;
        }
        runtime.w32(sp - 4, stub_return);
        m68k_set_reg(M68K_REG_SP, sp - 4);
      }
    } else {
      // One call to Musashi for the batch: before each instruction after
      // the first, batch_stop says whether the outer loop must see it
      // first. Low-memory stubs include callback returns handled there.
      const u64 batch = trace ? 1 : std::min<u64>(256 - (i & 255), limit - i);
      static_assert(sizeof(runtime.fault) == 1);
      g_batch_runtime = &runtime;
      cocaine_m68k_batch = {reinterpret_cast<const unsigned char*>(&runtime.fault), batch, 0,
                            kHandleStart};
      if (!runtime.external_valid && !runtime.external_read) {
        g_quick.memory = runtime.memory.data();
        g_quick.size = (u32)runtime.memory.size();
        g_quick.write = !runtime.external_write && !runtime.external_write_observer &&
                        !runtime.soundbase_capturing;
      }
      cocaine_m68k_before = batch_stop;
      m68k_execute(1 << 30);
      cocaine_m68k_before = nullptr;
      g_quick = {};
      const u64 ran = cocaine_m68k_batch.ran;
      cocaine_m68k_batch = {};
      if (ran) i += ran - 1;
      if (runtime.fault) {
        std::fprintf(stderr, "cocaine: 68k memory access outside the address space at 0x%08x\n",
                     runtime.fault_address);
        break;
      }
    }
    if (runtime.color_initialized && !(sound_callback_running && double_callback_channel) &&
        ((i + 1) & 2047) == 0 &&
        !quickdraw->present(std::span<const u8>(runtime.memory.data() + runtime.color_pixels,
                                               runtime.screen_width * runtime.screen_height),
                            runtime.color_table_snapshot)) {
      presentation_failed = true;
      break;
    }
    if (i + 1 == limit) std::fprintf(stderr, "cocaine: 68k instruction limit reached\n");
  }
  if (result == 126)
    std::fprintf(stderr, "cocaine: 68k run stopped at PC=0x%08x SP=0x%08x (presentation_failed=%d)\n",
                 m68k_get_reg(nullptr, M68K_REG_PC), m68k_get_reg(nullptr, M68K_REG_SP),
                 (int)presentation_failed);
  if (integrated) {
    if (!runtime.clear_screen_drag()) presentation_failed = true;
    if (runtime.region_drag &&
        !integrated->set_drag_outline({}, runtime.region_drag->pattern))
      presentation_failed = true;
    integrated->set_idle_callback({});
    bool close_requested = false;
    if (!integrated->take_close_request(close_requested)) {
      presentation_failed = true;
    } else if (close_requested) {
      result = 0;
    }
  }
  if (idle_service_failed) presentation_failed = true;
  if (runtime.color_initialized && !presentation_failed &&
      !quickdraw->present(std::span<const u8>(runtime.memory.data() + runtime.color_pixels,
                                             runtime.screen_width * runtime.screen_height),
                          runtime.color_table_snapshot, true)) result = 126;
  if (runtime.filesystem) runtime.close_open_files();
  active = nullptr;
  return result;
}
