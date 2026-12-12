#import <Cocoa/Cocoa.h>
#import <CoreImage/CoreImage.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>

#include "kernel/classic68k.h"
#include "kernel/classic_bitmap_mask.h"
#include "kernel/classic_cursor.h"
#include "viewer/host_identity.h"
#include "../../cmake/ClassicPresentationShared.h"
#include "../../cmake/ClassixStandardFile.h"
#include "../../cmake/ClassixSaveFile.h"
#include "../../cmake/ClassixNativeFile.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

bool classic_native_file_dialog(ClassicFileDialog& dialog) {
  if (![NSThread isMainThread]) {
    std::fprintf(stderr, "cocaine: Classic Standard File requires the main thread\n");
    return false;
  }
  if (!NSApp) {
    [NSApplication sharedApplication];
    if (!NSApp) {
      std::fprintf(stderr, "cocaine: cannot initialize Classic Standard File presentation\n");
      return false;
    }
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    [NSApp finishLaunching];
  }
  [NSApp activateIgnoringOtherApps:YES];
  if (dialog.native) {
    const auto result = ClassixShowNativeFile(dialog.save, dialog.prompt, dialog.path,
                                             dialog.name, dialog.error, dialog.save ? 31 : 63);
    dialog.error.clear();
    if (result.code == -2) {
      std::fprintf(stderr, "cocaine: invalid Classic Standard File panel arguments\n");
      return false;
    }
    if (result.code == -1) {
      dialog.error = dialog.save
          ? "Classic save names must be at most 31 Mac Roman characters without a colon."
          : "Classic filenames must be at most 63 Mac Roman characters without a colon.";
      dialog.selection = -4;
      return true;
    }
    dialog.selection = result.code;
    if (result.code == 1) {
      dialog.path = result.path;
      dialog.name.assign(reinterpret_cast<const char*>(result.name + 1), result.name[0]);
    }
    return true;
  }
  if (dialog.confirm_replace) {
    NSString* name = [[NSString alloc] initWithBytes:dialog.name.data()
        length:dialog.name.size() encoding:NSMacOSRomanStringEncoding];
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"Replace existing file?";
    alert.informativeText = name ?: @"";
    [alert addButtonWithTitle:@"Replace"];
    [alert addButtonWithTitle:@"Cancel"];
    dialog.selection = [alert runModal] == NSAlertFirstButtonReturn ? 1 : 0;
    return true;
  }
  NSScreen* screen = NSScreen.mainScreen;
  if (!screen) {
    std::fprintf(stderr, "cocaine: no display for Classic Standard File\n");
    return false;
  }
  NSString* folder = [[NSString alloc] initWithBytes:dialog.folder.data()
      length:dialog.folder.size() encoding:NSMacOSRomanStringEncoding];
  if (!folder || !folder.UTF8String) {
    std::fprintf(stderr, "cocaine: invalid Classic Standard File folder name\n");
    return false;
  }
  const std::string folder_utf8 = folder.UTF8String;
  if (dialog.save) {
    const auto result = ClassixShowSaveFile(dialog.point, dialog.prompt, folder_utf8,
                                           dialog.name, dialog.entries, screen.visibleFrame);
    dialog.selection = result.code;
    if (result.code == 1)
      dialog.name.assign(reinterpret_cast<const char*>(result.name + 1), result.name[0]);
  } else {
    dialog.selection = ClassixShowStandardFile(dialog.point, dialog.prompt, folder_utf8,
                                              dialog.entries, screen.visibleFrame);
  }
  return true;
}

void classic_native_alert_sound() {
  NSBeep();
}

namespace {
constexpr size_t kClassicScrapLimit = 0x300000;
NSString* const kClassicScrapType = @"com.cocaine.classic-scrap";

bool valid_scrap_records(std::span<const uint8_t> records) {
  if (records.size() > kClassicScrapLimit) return false;
  for (size_t at = 0; at < records.size();) {
    if (records.size() - at < 8) return false;
    const uint32_t length = (uint32_t(records[at + 4]) << 24) |
        (uint32_t(records[at + 5]) << 16) | (uint32_t(records[at + 6]) << 8) |
        records[at + 7];
    const uint64_t next = uint64_t(at) + 8 + ((uint64_t(length) + 1) & ~1ull);
    if (next > records.size()) return false;
    at = (size_t)next;
  }
  return true;
}

class NativeScrapBridge final : public ClassicScrapBridge {
 public:
  explicit NativeScrapBridge(NSPasteboard* board) : board_(board) {}

  int read(std::vector<uint8_t>& records, uint64_t& generation) override {
    if (!board_ || ![NSThread isMainThread]) return unavailable();
    for (int attempt = 0; attempt < 3; ++attempt) {
      const NSInteger before = board_.changeCount;
      std::vector<uint8_t> result;
      NSData* raw = [board_ dataForType:kClassicScrapType];
      if (raw) {
        if (raw.length > kClassicScrapLimit) return -108;
        const auto* bytes = static_cast<const uint8_t*>(raw.bytes);
        if (raw.length) result.assign(bytes, bytes + raw.length);
        if (!valid_scrap_records(result)) return -50;
      } else {
        NSString* text = [board_ stringForType:NSPasteboardTypeString];
        if (text) {
          text = [text stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\r"];
          text = [text stringByReplacingOccurrencesOfString:@"\n" withString:@"\r"];
          NSData* data = [text dataUsingEncoding:NSMacOSRomanStringEncoding
                           allowLossyConversion:NO];
          if (!data) {
            std::fprintf(stderr, "cocaine: host clipboard text is not representable in MacRoman\n");
            return -50;
          }
          if (data.length > kClassicScrapLimit - 8) return -108;
          const uint32_t n = (uint32_t)data.length;
          result = {'T', 'E', 'X', 'T', uint8_t(n >> 24), uint8_t(n >> 16),
                    uint8_t(n >> 8), uint8_t(n)};
          if (n) {
            const auto* bytes = static_cast<const uint8_t*>(data.bytes);
            result.insert(result.end(), bytes, bytes + n);
          }
          if (n & 1) result.push_back(0);
        }
      }
      if (before == board_.changeCount) {
        records = std::move(result);
        generation = (uint64_t)before;
        return 0;
      }
    }
    return unavailable();
  }

  int write(std::span<const uint8_t> records, uint64_t expected_generation,
            bool clear, uint64_t& generation) override {
    if (!board_ || ![NSThread isMainThread]) return unavailable();
    if (!valid_scrap_records(records)) return -50;
    if (clear && !records.empty()) return -50;
    if (!clear && (uint64_t)board_.changeCount != expected_generation) return unavailable();
    if (!clear && board_.pasteboardItems.count && ![board_ dataForType:kClassicScrapType]) {
      std::fprintf(stderr, "cocaine: cannot append Classic scrap to an externally owned host clipboard\n");
      return -50;
    }
    if (clear) {
      [board_ clearContents];
      if (board_.pasteboardItems.count) return unavailable();
      generation = (uint64_t)board_.changeCount;
      return 0;
    }
    NSPasteboardItem* item = [[NSPasteboardItem alloc] init];
    NSData* raw = [NSData dataWithBytes:records.data() length:records.size()];
    if (!item || !raw || ![item setData:raw forType:kClassicScrapType]) return unavailable();
    for (size_t at = 0; at < records.size();) {
      const uint32_t n = (uint32_t(records[at + 4]) << 24) |
          (uint32_t(records[at + 5]) << 16) | (uint32_t(records[at + 6]) << 8) |
          records[at + 7];
      if (records[at] == 'T' && records[at + 1] == 'E' &&
          records[at + 2] == 'X' && records[at + 3] == 'T') {
        NSString* text = [[NSString alloc] initWithBytes:records.data() + at + 8
                                                 length:n encoding:NSMacOSRomanStringEncoding];
        if (!text) return -50;
        text = [text stringByReplacingOccurrencesOfString:@"\r" withString:@"\n"];
        if (![item setString:text forType:NSPasteboardTypeString]) return unavailable();
        break;
      }
      at += 8 + ((size_t(n) + 1) & ~size_t(1));
    }
    if ((uint64_t)board_.changeCount != expected_generation) return unavailable();
    [board_ clearContents];
    if (![board_ writeObjects:@[item]]) return unavailable();
    generation = (uint64_t)board_.changeCount;
    return 0;
  }

 private:
  int unavailable() {
    std::fprintf(stderr, "cocaine: 68k host clipboard unavailable or changed during transfer\n");
    return -36;
  }
  __strong NSPasteboard* board_;
};
}  // namespace

std::unique_ptr<ClassicScrapBridge> create_classic_native_scrap_bridge(
    const std::string& pasteboard_name) {
  NSPasteboard* board = nil;
  if (!pasteboard_name.empty()) {
    NSString* name = [[NSString alloc] initWithBytes:pasteboard_name.data()
                                              length:pasteboard_name.size()
                                            encoding:NSUTF8StringEncoding];
    if (!name) return {};
    board = [NSPasteboard pasteboardWithName:name];
  } else board = NSPasteboard.generalPasteboard;
  if (!board) return {};
  return std::make_unique<NativeScrapBridge>(board);
}



class ClassicIntegratedPresentationImpl;

enum class ClassicInterpolation : NSInteger {
  Nearest, Bilinear, CatmullRom, Mitchell, BSpline, Lanczos
};
static constexpr std::array<const char*, 6> classic_interpolation_names{
    "nearest", "bilinear", "catmull-rom", "mitchell", "bspline", "lanczos"};

struct ClassicImageRenderer {
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  id<MTLCommandQueue> queue = [device newCommandQueue];
  CIContext* context = queue ? [CIContext contextWithMTLDevice:device
      options:@{kCIContextCacheIntermediates: @NO}] : nil;
  CGColorSpaceRef color_space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);

  ClassicImageRenderer() {
    if (!context || !color_space)
      std::fprintf(stderr, "cocaine: cannot initialize Classic Metal image renderer\n");
  }
  ~ClassicImageRenderer() {
    if (color_space) CGColorSpaceRelease(color_space);
  }
};

static ClassicImageRenderer& classic_image_renderer() {
  static ClassicImageRenderer renderer;
  return renderer;
}

@interface CocaineClassicIntegratedView : MTKView {
  NSImage* resampled_source_;
  CIImage* resampled_image_;
  NSSize resampled_size_;
  ClassicInterpolation resampled_interpolation_;
}
@property(nonatomic, assign) ClassicIntegratedPresentationImpl* owner;
@property(nonatomic, assign) uint32_t guestWindow;
@property(nonatomic, strong) NSImage* image;
@property(nonatomic, assign) ClassicInterpolation interpolation;
@property(nonatomic, strong) NSCursor* guestCursor;
- (BOOL)renderToTexture:(id<MTLTexture>)texture commandBuffer:(id<MTLCommandBuffer>)buffer;
@end

@interface CocaineClassicIntegratedWindow : NSWindow
@property(nonatomic, assign) BOOL auxiliary;
@end

@interface CocaineClassicFullscreenBackdrop : NSView
@property(nonatomic, strong) NSCursor* guestCursor;
@property(nonatomic, strong) NSTrackingArea* cursorTracking;
- (void)refreshCursor;
@end

@interface CocaineClassicDialogFrame : NSView
@property(nonatomic, assign) CGFloat frameWidth;
@end

@interface CocaineClassicIntegratedTarget : NSObject
    <NSWindowDelegate>
@property(nonatomic, assign) ClassicIntegratedPresentationImpl* owner;
- (void)selectMenuItem:(NSMenuItem*)item;
- (void)selectPixelScale:(NSMenuItem*)item;
- (void)selectResolution:(NSMenuItem*)item;
- (void)selectInterpolation:(NSMenuItem*)item;
- (void)selectAlertItem:(NSButton*)item;
- (void)idleTick:(NSTimer*)timer;
- (BOOL)windowShouldClose:(NSWindow*)window;
- (void)windowDidMove:(NSNotification*)notification;
- (void)windowDidResize:(NSNotification*)notification;
- (void)windowDidMiniaturize:(NSNotification*)notification;
- (void)windowDidDeminiaturize:(NSNotification*)notification;
@end

class ClassicIntegratedPresentationImpl final : public ClassicIntegratedPresentation {
 public:
  ClassicIntegratedPresentationImpl(NSString* application_name, NSString* guest_path, NSImage* icon) {
    settings_key_ = [NSURL fileURLWithPath:guest_path].URLByStandardizingPath
        .URLByResolvingSymlinksInPath.path;
     application_name_ = application_name;
    old_display_name_ = NSRunningApplication.currentApplication.localizedName ?:
        NSProcessInfo.processInfo.processName;
     CFMutableDictionaryRef bundle_info =
         (CFMutableDictionaryRef)CFBundleGetInfoDictionary(CFBundleGetMainBundle());
     if (bundle_info) {
       CFDictionarySetValue(bundle_info, CFSTR("CFBundleName"),
                            (__bridge CFStringRef)application_name);
       CFDictionarySetValue(bundle_info, CFSTR("CFBundleDisplayName"),
                            (__bridge CFStringRef)application_name);
     }
     NSProcessInfo.processInfo.processName = application_name;
    if (!old_display_name_) {
      std::fprintf(stderr, "cocaine: cannot obtain the host application display name\n");
    } else if (!NSApp) {
      NSDictionary* registration =
          integrated_application_registration(application_name, guest_path, bundle_directory_);
      if (registration)
        display_name_changed_ = set_application_display_name(application_name, registration);
    }
    application_ = [NSApplication sharedApplication];
    if (!application_) return;
    old_menu_ = application_.mainMenu;
    old_activation_policy_ = application_.activationPolicy;
    if (old_display_name_)
      display_name_changed_ = set_application_display_name(application_name) || display_name_changed_;
    if (![application_ setActivationPolicy:NSApplicationActivationPolicyRegular]) return;
    [application_ finishLaunching];
    auto& renderer = classic_image_renderer();
    if (!renderer.context || !renderer.color_space) return;
    if (!old_menu_ && application_.mainMenu)
      old_menu_ = application_.mainMenu;
    if (icon) {
      old_icon_ = application_.applicationIconImage;
      application_.applicationIconImage = icon;
    }
    target_ = [[CocaineClassicIntegratedTarget alloc] init];
    target_.owner = this;
    valid_ = target_ != nil;
    if (valid_) activate_host_app();
  }

  ~ClassicIntegratedPresentationImpl() override {
    set_idle_callback({});
    set_standard_file_background(false);
    if (fullscreen_) application_.presentationOptions = saved_presentation_options_;
    [fullscreen_background_ orderOut:nil];
    [fullscreen_background_ close];
    [drag_window_ orderOut:nil];
    [drag_window_ close];
    guest_disposing_ = true;
    for (auto& [id, window] : windows_) {
      (void)id;
      [window.window orderOut:nil];
      [window.window close];
      window.view.owner = nullptr;
    }
    target_.owner = nullptr;
    if (old_icon_) application_.applicationIconImage = old_icon_;
    if (application_) application_.mainMenu = old_menu_;
    if (application_)
      [application_ setActivationPolicy:old_activation_policy_];
    if (display_name_changed_) set_application_display_name(old_display_name_);
    if (bundle_directory_) {
      NSError* error = nil;
      if (![NSFileManager.defaultManager removeItemAtPath:bundle_directory_ error:&error] &&
          !([error.domain isEqualToString:NSCocoaErrorDomain] &&
            error.code == NSFileNoSuchFileError))
        std::fprintf(stderr, "cocaine: cannot remove integrated application bundle: %s\n",
                     error.localizedDescription.UTF8String);
    }
  }

  bool valid() const { return valid_; }

  ClassicScrapBridge* scrap_bridge() override {
    if (!scrap_bridge_) scrap_bridge_ = create_classic_native_scrap_bridge();
    return scrap_bridge_.get();
  }

  bool set_cursor(std::span<const uint8_t> cursor) override {
    if (!valid_ || ![NSThread isMainThread]) {
      std::fprintf(stderr, "cocaine: integrated Classic cursor control requires the macOS main thread\n");
      return false;
    }
    if (cursor.empty()) {
      shape_cursor_ = NSCursor.arrowCursor;
    } else {
      if (cursor.size() != 68) {
        std::fprintf(stderr, "cocaine: invalid integrated Classic cursor record\n");
        return false;
      }
      NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
          pixelsWide:16 pixelsHigh:16 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES
          isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
      if (!bitmap.bitmapData) {
        std::fprintf(stderr, "cocaine: cannot create integrated Classic cursor image\n");
        return false;
      }
      const auto shape = classic_monochrome_cursor(std::span<const uint8_t, 68>(cursor.data(), 68));
      for (unsigned y = 0; y < 16; ++y)
        std::copy_n(shape.rgba.data() + y * 64, 64, bitmap.bitmapData + y * bitmap.bytesPerRow);
      if (shape.inverse && !cursor_inverse_warning_) {
        std::fprintf(stderr, "cocaine: integrated Classic cursor inverse pixels are approximated as black\n");
        cursor_inverse_warning_ = true;
      }
      NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(16, 16)];
      [image addRepresentation:bitmap];
      shape_cursor_ = [[NSCursor alloc] initWithImage:image hotSpot:NSMakePoint(shape.h, shape.v)];
      if (!shape_cursor_) {
        std::fprintf(stderr, "cocaine: cannot create integrated Classic cursor\n");
        return false;
      }
    }
    refresh_cursor();
    return true;
  }

  bool set_color_cursor(std::span<const uint8_t> rgba, int16_t h, int16_t v) override {
    if (!valid_ || ![NSThread isMainThread] || rgba.size() != 16 * 16 * 4) {
      std::fprintf(stderr, "cocaine: invalid integrated Classic color cursor\n");
      return false;
    }
    NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
        pixelsWide:16 pixelsHigh:16 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES
        isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    if (!bitmap.bitmapData) return false;
    for (unsigned y = 0; y < 16; ++y)
      std::copy_n(rgba.data() + y * 64, 64, bitmap.bitmapData + y * bitmap.bytesPerRow);
    NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(16, 16)];
    [image addRepresentation:bitmap];
    shape_cursor_ = [[NSCursor alloc] initWithImage:image hotSpot:NSMakePoint(h, v)];
    if (!shape_cursor_) return false;
    refresh_cursor();
    return true;
  }

  bool cursor_visible(bool visible) override {
    if (!valid_ || ![NSThread isMainThread]) {
      std::fprintf(stderr, "cocaine: integrated Classic cursor control requires the macOS main thread\n");
      return false;
    }
    if (!visible && !hidden_cursor_) {
      hidden_cursor_ = classic_presentation::transparent_cursor();
      if (!hidden_cursor_) {
        std::fprintf(stderr, "cocaine: cannot create integrated Classic hidden cursor\n");
        return false;
      }
    }
    cursor_visible_ = visible;
    refresh_cursor();
    return true;
  }

  void refresh_cursor() {
    NSCursor* cursor = cursor_visible_ ? (shape_cursor_ ?: NSCursor.arrowCursor)
                                       : hidden_cursor_;
    for (auto& [id, host] : windows_) {
      (void)id;
      host.view.guestCursor = cursor;
      NSWindow* window = host.view.window;
      [window invalidateCursorRectsForView:host.view];
      NSPoint point = [host.view convertPoint:window.mouseLocationOutsideOfEventStream
                                      fromView:nil];
      if (window.isKeyWindow && NSPointInRect(point, host.view.bounds))
        [host.view.guestCursor set];
    }
    if (fullscreen_background_) {
      CocaineClassicFullscreenBackdrop* backdrop =
          (CocaineClassicFullscreenBackdrop*)fullscreen_background_.contentView;
      backdrop.guestCursor = cursor;
      [fullscreen_background_ invalidateCursorRectsForView:backdrop];
      [backdrop refreshCursor];
    }
  }

  bool set_drag_outline(std::span<const ClassicIntegratedRect> rectangles,
                        const std::array<uint8_t, 8>& pattern) override {
    if (!valid_ || ![NSThread isMainThread]) return false;
    if (rectangles.empty()) {
      [drag_window_ orderOut:nil];
      drag_view_.image = nil;
      return true;
    }
    NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:nil pixelsWide:screen_width_ pixelsHigh:screen_height_
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
        colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:screen_width_ * 4 bitsPerPixel:32];
    if (!bitmap.bitmapData) return false;
    std::memset(bitmap.bitmapData, 0, (size_t)screen_width_ * screen_height_ * 4);
    for (const auto& rect : rectangles) {
      for (int y = std::max<int>(0, rect.top);
           y < std::min<int>(screen_height_, rect.bottom); ++y) {
        for (int x = std::max<int>(0, rect.left);
             x < std::min<int>(screen_width_, rect.right); ++x) {
          uint8_t* pixel = bitmap.bitmapData + ((size_t)y * screen_width_ + x) * 4;
          const uint8_t value = (pattern[y & 7] & (0x80 >> (x & 7))) ? 0 : 255;
          pixel[0] = pixel[1] = pixel[2] = value;
          pixel[3] = 255;
        }
      }
    }
    return show_drag_bitmap(bitmap, {0, 0, (int16_t)screen_height_, (int16_t)screen_width_});
  }

  bool set_drag_image(std::span<const uint8_t> pixels,
                      std::span<const uint8_t> coverage,
                      std::span<const uint8_t> table) override {
    if (!valid_ || ![NSThread isMainThread]) return false;
    const size_t count = (size_t)screen_width_ * screen_height_;
    if (!coverage.empty() &&
        (coverage.size() != count || pixels.size() != count || table.size() != 8 + 256 * 8)) {
      std::fprintf(stderr, "cocaine: invalid integrated Classic screen drag image\n");
      return false;
    }
    std::array<int16_t, 4> bounds{(int16_t)screen_height_, (int16_t)screen_width_, 0, 0};
    if (!coverage.empty()) {
      for (int y = 0; y < screen_height_; ++y) {
        const auto row = coverage.subspan((size_t)y * screen_width_, screen_width_);
        const auto first = std::find_if(row.begin(), row.end(),
                                       [](uint8_t value) { return value != 0; });
        if (first == row.end()) continue;
        const auto last = std::find_if(row.rbegin(), row.rend(),
                                      [](uint8_t value) { return value != 0; });
        bounds[0] = std::min<int16_t>(bounds[0], (int16_t)y);
        bounds[1] = std::min<int16_t>(bounds[1], (int16_t)(first - row.begin()));
        bounds[2] = (int16_t)(y + 1);
        bounds[3] = std::max<int16_t>(bounds[3], (int16_t)(row.rend() - last));
      }
    }
    if (bounds[0] >= bounds[2]) {
      [drag_window_ orderOut:nil];
      drag_view_.image = nil;
      return true;
    }
    const int width = bounds[3] - bounds[1], height = bounds[2] - bounds[0];
    NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:nil pixelsWide:width pixelsHigh:height
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
        colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:width * 4 bitsPerPixel:32];
    if (!bitmap.bitmapData) {
      std::fprintf(stderr, "cocaine: cannot allocate integrated Classic screen drag image\n");
      return false;
    }
    const auto colors = palette_colors(table);
    const auto exterior = classic_bitmap_mask::flood_background(
        width, height, {}, true, [&](int x, int y) {
          return coverage[(size_t)(y + bounds[0]) * screen_width_ + x + bounds[1]] != 0;
        });
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const size_t index = (size_t)(y + bounds[0]) * screen_width_ + x + bounds[1];
        uint8_t* pixel = bitmap.bitmapData + ((size_t)y * width + x) * 4;
        if (!exterior[(size_t)y * width + x])
          std::memcpy(pixel, colors[pixels[index]].data(), 4);
        else std::memset(pixel, 0, 4);
      }
    return show_drag_bitmap(bitmap, bounds);
  }

  bool synchronize(uint16_t screen_width, uint16_t screen_height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> color_table) override {
    if (!valid_ || ![NSThread isMainThread]) {
      std::fprintf(stderr, "cocaine: integrated Classic presentation requires the macOS main thread\n");
      return false;
    }
    if (!screen_width || !screen_height ||
        (!pixels.empty() && pixels.size() != (size_t)screen_width * screen_height) ||
        (!color_table.empty() && color_table.size() != 8 + 256 * 8)) {
      std::fprintf(stderr, "cocaine: invalid integrated Classic display snapshot\n");
      return false;
    }
    const bool any_visible = std::any_of(windows.begin(), windows.end(),
        [](const auto& guest) { return guest.visible; });
    if (!any_visible && file_background_windows_.empty()) {
      std::vector<FileBackground> background;
      for (uint32_t id : window_order_) {
        const auto found = windows_.find(id);
        if (found == windows_.end() || !found->second.visible ||
            found->second.miniaturized || !found->second.window.isVisible ||
            found->second.window.isMiniaturized) continue;
        NSWindow* window = found->second.window;
        NSView* view = window.contentView;
        NSBitmapImageRep* bitmap = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        if (!bitmap) {
          std::fprintf(stderr, "cocaine: cannot retain integrated Classic window for file dialog\n");
          return false;
        }
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:bitmap];
        NSImage* image = [[NSImage alloc] initWithSize:view.bounds.size];
        [image addRepresentation:bitmap];
        background.push_back({window.frame, window.styleMask, window.title,
                              window.hasShadow, image});
      }
      if (!background.empty()) {
        file_background_ = std::move(background);
        if (!show_file_background()) return false;
      }
    }
    const bool display_changed = screen_width_ != screen_width || screen_height_ != screen_height;
    screen_width_ = screen_width;
    screen_height_ = screen_height;
    if (!sync_menu(menus)) return false;
    update_host_events(true);
    const auto full = std::find_if(windows.begin(), windows.end(), [&](const auto& guest) {
      const auto host = windows_.find(guest.guest_id);
      return classic_window_covers_display(guest.bounds, guest.visible, guest.dialog,
                                           screen_width, screen_height) &&
          (host == windows_.end() || (!host->second.miniaturized &&
                                      !host->second.window.isMiniaturized));
    });
    const uint32_t fullscreen_id = full == windows.end() ? 0 : full->guest_id;
    const int16_t menu_rows = full == windows.end() ? 0 :
        (int16_t)std::clamp<int>(full->bounds[0] + full->hidden_top, 0, screen_height - 1);
    const bool fullscreen_changed = fullscreen_id != fullscreen_window_ ||
        menu_rows != fullscreen_menu_rows_ || display_changed;
    applying_guest_geometry_ = true;
    const bool fullscreen_updated = update_fullscreen(fullscreen_id, menu_rows);
    applying_guest_geometry_ = false;
    if (!fullscreen_updated) return false;
    const NSRect guest_area = host_guest_area();
    if (NSIsEmptyRect(guest_area)) {
      std::fprintf(stderr, "cocaine: invalid integrated Classic presentation geometry\n");
      return false;
    }
    const bool presentation_changed = fullscreen_changed || !NSEqualRects(guest_area, guest_area_);
    guest_area_ = guest_area;
    std::vector<uint32_t> order;
    order.reserve(windows.size());
    const bool has_document = std::any_of(windows.begin(), windows.end(),
        [](const auto& guest) { return guest.visible && guest.titled && !guest.dialog; });
    NSWindow* focus_window = nil;
    for (const auto& guest : windows) {
      if (guest.bounds[0] >= guest.bounds[2] || guest.bounds[1] >= guest.bounds[3]) {
        std::fprintf(stderr, "cocaine: invalid integrated Classic window bounds\n");
        return false;
      }
      if (guest.bounds[2] - guest.bounds[0] > 4096 ||
          guest.bounds[3] - guest.bounds[1] > 4096) {
        std::fprintf(stderr, "cocaine: integrated Classic window exceeds 4096 pixels\n");
        return false;
      }
      order.push_back(guest.guest_id);
      auto found = windows_.find(guest.guest_id);
      if (found == windows_.end()) {
        GuestWindow created;
        created.id = guest.guest_id;
        created.title = guest.title;
        created.bounds = guest.bounds;
        created.visible = false;
        created.indices.assign(window_width(guest), 0);
        created.view = [[CocaineClassicIntegratedView alloc] initWithFrame:
            NSMakeRect(0, 0, window_pixel_width(guest), presented_height(guest))];
        created.view.owner = this;
        created.view.interpolation = interpolation_;
        created.view.guestWindow = guest.guest_id;
        created.view.guestCursor = cursor_visible_ ? (shape_cursor_ ?: NSCursor.arrowCursor)
                                                  : hidden_cursor_;
        created.window = [[CocaineClassicIntegratedWindow alloc]
            initWithContentRect:NSMakeRect(0, 0, window_pixel_width(guest), presented_height(guest))
                      styleMask:window_style(guest.titled && guest.guest_id != fullscreen_window_,
                                             guest.resizable)
                        backing:NSBackingStoreBuffered defer:NO];
        if (!created.window) {
          std::fprintf(stderr, "cocaine: cannot create integrated Classic window\n");
          return false;
        }
        created.window.releasedWhenClosed = NO;
        created.window.movable = guest.titled && guest.guest_id != fullscreen_window_;
        created.window.acceptsMouseMovedEvents = YES;
        created.window.hidesOnDeactivate = NO;
        // Later frames follow bounds changes; a window first seen at its final bounds needs one now.
        applying_guest_geometry_ = true;
        [created.window setFrame:native_frame(presented_bounds(guest), created.window.styleMask,
            guest_area, screen_height_, guest.dialog && !guest.titled) display:NO];
        applying_guest_geometry_ = false;
        created.window.delegate = target_;
        const CGFloat host_scale = guest_area.size.width / screen_width_;
        created.window.contentMinSize = NSMakeSize(host_scale, host_scale);
        created.window.contentMaxSize = NSMakeSize(
            screen_width_ * host_scale, screen_height_ * host_scale);
        created.window.contentView = created.view;
        created.window.title = mac_roman(guest.title);
        found = windows_.emplace(guest.guest_id, std::move(created)).first;
      }
      GuestWindow& host = found->second;
      host.window.auxiliary = has_document && !guest.titled && !guest.dialog &&
          guest.guest_id != fullscreen_window_;
      const bool framed = guest.dialog && !guest.titled;
      const bool framing_changed = host.framed != framed;
      if (framing_changed) {
        host.framed = framed;
        if (framed) {
          host.frame_view = [[CocaineClassicDialogFrame alloc]
              initWithFrame:host.window.contentView.bounds];
          host.window.contentView = host.frame_view;
          [host.frame_view addSubview:host.view];
        } else {
          [host.view removeFromSuperview];
          host.window.contentView = host.view;
          host.frame_view = nil;
        }
      }
      const auto style = window_style(guest.titled && guest.guest_id != fullscreen_window_,
                                      guest.resizable);
      constexpr NSWindowStyleMask classic_styles = NSWindowStyleMaskTitled |
          NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
      if ((host.window.styleMask & classic_styles) != style) {
        applying_guest_geometry_ = true;
        host.window.styleMask = (host.window.styleMask & ~classic_styles) | style;
        host.window.movable = guest.titled && guest.guest_id != fullscreen_window_;
        applying_guest_geometry_ = false;
      }
      [host.window standardWindowButton:NSWindowCloseButton].enabled = guest.closable;
      [host.window standardWindowButton:NSWindowZoomButton].enabled = guest.resizable;
      const bool resized = host.bounds[2] - host.bounds[0] !=
                               guest.bounds[2] - guest.bounds[0] ||
                           host.bounds[3] - host.bounds[1] !=
                               guest.bounds[3] - guest.bounds[1];
      if (resized) {
        std::vector<uint8_t> resized_indices(window_width(guest));
        if (!classic_integrated_resize_backing(
                (uint16_t)(host.bounds[3] - host.bounds[1]),
                (uint16_t)(host.bounds[2] - host.bounds[0]), host.indices,
                (uint16_t)(guest.bounds[3] - guest.bounds[1]),
                (uint16_t)(guest.bounds[2] - guest.bounds[0]), resized_indices)) {
          std::fprintf(stderr, "cocaine: cannot retain integrated Classic window backing\n");
          return false;
        }
        host.indices = std::move(resized_indices);
      }
      const bool crop_changed = host.hidden_top != guest.hidden_top;
      if (resized || crop_changed) {
        host.view.frame = NSMakeRect(0, 0, window_pixel_width(guest), presented_height(guest));
        host.window.contentView = host.framed ? host.frame_view : host.view;
      }
      if (host.title != guest.title) {
        host.title = guest.title;
        host.window.title = mac_roman(guest.title);
      }
      const bool became_visible = guest.visible && !host.visible;
      if (host.bounds != guest.bounds || resized || crop_changed || framing_changed ||
          presentation_changed) {
        applying_guest_geometry_ = true;
        const CGFloat host_scale = guest_area.size.width / screen_width_;
        host.window.contentMinSize = NSMakeSize(host_scale, host_scale);
        host.window.contentMaxSize = NSMakeSize(screen_width_ * host_scale,
                                                screen_height_ * host_scale);
        [host.window setFrame:native_frame(presented_bounds(guest), host.window.styleMask, guest_area,
                                           screen_height_, host.framed) display:YES];
        applying_guest_geometry_ = false;
        host.bounds = guest.bounds;
        host.hidden_top = guest.hidden_top;
      }
      if (host.framed) {
        const CGFloat border = guest_area.size.width / screen_width_;
        host.frame_view.frameWidth = border;
        host.view.frame = NSInsetRect(host.frame_view.bounds, border, border);
        [host.frame_view setNeedsDisplay:YES];
      }
      if (!guest.visible) {
        if (host.visible) [host.window orderOut:nil];
      } else if (became_visible ||
                 (!host.window.isVisible && !host.miniaturized &&
                  !host.window.isMiniaturized)) {
        activate_host_app();
        [host.window orderFront:nil];
        if (!host.window.auxiliary && !focus_window) focus_window = host.window;
      }
      host.visible = guest.visible;
      if (!pixels.empty()) {
        bool dirty = resized || crop_changed;
        bool updated = false;
        if (!classic_integrated_update_backing(screen_width_, screen_height_, guest.bounds,
                guest.visible_content, pixels, host.indices, updated,
                guest.invalid_content)) {
          std::fprintf(stderr, "cocaine: cannot update integrated Classic window backing\n");
          return false;
        }
        dirty |= updated;
        if (dirty || host.color_table.size() != color_table.size() ||
            !std::equal(host.color_table.begin(), host.color_table.end(),
                        color_table.begin(), color_table.end())) {
          host.color_table.assign(color_table.begin(), color_table.end());
          if (!update_image(host)) return false;
        }
      }
    }
    if (focus_window) [focus_window makeKeyWindow];
    for (auto it = windows_.begin(); it != windows_.end();) {
      if (std::find(order.begin(), order.end(), it->first) == order.end()) {
        [it->second.view removeFromSuperview];
        [it->second.window orderOut:nil];
        guest_disposing_ = true;
        [it->second.window close];
        guest_disposing_ = false;
        it->second.view.owner = nullptr;
        it = windows_.erase(it);
      } else {
        ++it;
      }
    }
    if (order != window_order_) {
      window_order_ = std::move(order);
      for (auto it = window_order_.rbegin(); it != window_order_.rend(); ++it) {
        const auto found = windows_.find(*it);
        if (found != windows_.end() && found->second.visible &&
            !found->second.miniaturized &&
            !found->second.window.isMiniaturized)
          [found->second.window orderFrontRegardless];
      }
    }
    restore_guest_stacking();
    if (fullscreen_background_ && fullscreen_) {
      const auto back = windows_.find(fullscreen_window_);
      if (back != windows_.end() && back->second.window.isVisible &&
          fullscreen_background_.isVisible) {
        // AppKit's window list can lag the actual order after re-showing a window.
        [fullscreen_background_ orderWindow:NSWindowBelow
                                  relativeTo:back->second.window.windowNumber];
      }
    }
    if (any_visible && !file_background_modal_ && !finish_window_transition()) return false;
    if (drag_window_.isVisible) order_drag_window();
    last_windows_.assign(windows.begin(), windows.end());
    update_host_events(true);
    return true;
  }

  // The host may raise a window when it is clicked, shown or moved; the guest's own order stays
  // authoritative until the guest changes it. Reordering relative to one another neither
  // activates nor makes windows key, and minimized windows are left where they are.
  void restore_guest_stacking() {
    std::vector<NSWindow*> shown;
    for (const uint32_t id : window_order_) {
      const auto found = windows_.find(id);
      if (found == windows_.end() || !found->second.visible || found->second.miniaturized) continue;
      NSWindow* window = found->second.window;
      if (window.isVisible && !window.isMiniaturized) shown.push_back(window);
    }
    if (shown.size() < 2) return;
    NSArray<NSNumber*>* native = [NSWindow windowNumbersWithOptions:0];
    std::vector<NSInteger> depth;
    depth.reserve(shown.size());
    for (NSWindow* window : shown) {
      const NSUInteger index = [native indexOfObject:@(window.windowNumber)];
      depth.push_back(index == NSNotFound ? NSIntegerMax : (NSInteger)index);
    }
    if (std::is_sorted(depth.begin(), depth.end())) return;
    for (size_t i = 1; i < shown.size(); ++i)
      [shown[i] orderWindow:NSWindowBelow relativeTo:shown[i - 1].windowNumber];
  }

  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                   bool& found) override {
    if (!valid_ || ![NSThread isMainThread]) return false;
    update_host_events();
    event = {};
    event.available = true;
    event.h = mouse_h_;
    event.v = mouse_v_;
    event.modifiers = current_modifiers_ | (mouse_button_down_ ? 0 : 0x0080);
    found = false;
    const auto queued = std::find_if(events_.begin(), events_.end(),
        [mask](const ClassicInputEvent& item) { return mask & (1u << item.what); });
    if (queued != events_.end()) {
      event = *queued;
      event.available = true;
      if (consume) events_.erase(queued);
      found = true;
    }
    return true;
  }

  bool take_menu_selection(uint32_t& result, bool& found) override {
    found = menu_selection_available_;
    result = found ? menu_selection_ : 0;
    menu_selection_available_ = false;
    return true;
  }

  bool take_geometry_request(ClassicIntegratedGeometryRequest& request,
                             bool& found) override {
    if (!valid_ || ![NSThread isMainThread]) return false;
    found = !pending_geometry_.empty();
    if (!found) return true;
    const auto first = pending_geometry_.begin();
    request.guest_id = first->first;
    request.bounds = first->second;
    pending_geometry_.erase(first);
    return true;
  }

  bool key_state(std::array<uint8_t, 16>& keys) override {
    if (!valid_ || ![NSThread isMainThread]) return false;
    update_host_events();
    keys = {};
    for (size_t key = 0; key < pressed_keys_.size(); ++key) {
      if (pressed_keys_[key])
        keys[key / 8] |= (uint8_t)(1u << (key % 8));
    }
    return true;
  }

  bool take_close_request(bool& requested) override {
    if (!valid_ || ![NSThread isMainThread]) return false;
    requested = close_requested_;
    close_requested_ = false;
    return true;
  }

  void set_idle_callback(std::function<void()> callback) override {
    if (!valid_ || ![NSThread isMainThread]) return;
    idle_callback_ = std::move(callback);
    if (idle_callback_ && !idle_timer_) {
      idle_timer_ = [NSTimer timerWithTimeInterval:1.0 / 60.0
                                           target:target_
                                         selector:@selector(idleTick:)
                                         userInfo:nil
                                          repeats:YES];
      NSRunLoop* loop = NSRunLoop.mainRunLoop;
      [loop addTimer:idle_timer_ forMode:NSEventTrackingRunLoopMode];
      [loop addTimer:idle_timer_ forMode:NSModalPanelRunLoopMode];
    } else if (!idle_callback_ && idle_timer_) {
      [idle_timer_ invalidate];
      idle_timer_ = nil;
    }
  }

  bool set_standard_file_background(bool show) override {
    if (![NSThread isMainThread]) {
      std::fprintf(stderr, "cocaine: Classic file dialog background requires the macOS main thread\n");
      return false;
    }
    if (!show) {
      file_background_modal_ = false;
      for (NSWindow* window : file_background_windows_) {
        [window orderOut:nil];
        [window close];
      }
      file_background_windows_.clear();
      return true;
    }
    if (!valid_) {
      std::fprintf(stderr, "cocaine: Classic file dialog background is unavailable\n");
      return false;
    }
    if (file_background_modal_) {
      std::fprintf(stderr, "cocaine: Classic file dialog background is already active\n");
      return false;
    }
    file_background_modal_ = true;
    if (!file_background_windows_.empty()) return true;
    for (const auto& [id, guest] : windows_) {
      (void)id;
      if ((guest.visible && guest.window.isVisible) ||
          guest.miniaturized || guest.window.isMiniaturized) return true;
    }
    if (show_file_background()) return true;
    file_background_modal_ = false;
    return false;
  }

  bool finish_window_transition() override {
    if (file_background_modal_) return true;
    if (!set_standard_file_background(false)) return false;
    file_background_.clear();
    return true;
  }

  bool show_file_background() {
    for (auto it = file_background_.rbegin(); it != file_background_.rend(); ++it) {
      NSWindow* window = [[NSWindow alloc]
          initWithContentRect:[NSWindow contentRectForFrameRect:it->frame styleMask:it->style]
                    styleMask:it->style backing:NSBackingStoreBuffered defer:NO];
      if (!window) {
        std::fprintf(stderr, "cocaine: cannot create Classic file dialog background\n");
        set_standard_file_background(false);
        return false;
      }
      window.releasedWhenClosed = NO;
      window.ignoresMouseEvents = YES;
      window.hidesOnDeactivate = NO;
      window.hasShadow = it->shadow;
      window.title = it->title;
      window.identifier = @"cocaine-classic-file-background";
      NSImageView* view = [[NSImageView alloc] initWithFrame:window.contentView.bounds];
      view.image = it->image;
      view.imageScaling = NSImageScaleAxesIndependently;
      view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
      window.contentView = view;
      [window setFrame:it->frame display:NO];
      [window orderFront:nil];
      file_background_windows_.push_back(window);
    }
    return true;
  }

  bool run_alert(uint32_t window, std::span<const ClassicIntegratedAlertItem> items,
                 int16_t default_item, int16_t& result) override {
    std::vector<ClassicIntegratedAlertItem> copy(items.begin(), items.end());
    return run_native_dialog(window, copy, default_item, result, false);
  }

  bool run_dialog(uint32_t window, std::span<ClassicIntegratedAlertItem> items,
                  int16_t default_item, int16_t& result, ClassicInputEvent& event) override {
    if (!run_native_dialog(window, items, default_item, result, true)) return false;
    const auto item = std::find_if(items.begin(), items.end(),
        [result](const auto& entry) { return entry.number == result; });
    if (item == items.end()) return false;
    const auto& bounds = windows_.at(window).bounds;
    event = {};
    event.available = true;
    event.what = 1;
    event.h = bounds[1] + (item->bounds[1] + item->bounds[3]) / 2;
    event.v = bounds[0] + (item->bounds[0] + item->bounds[2]) / 2;
    return true;
  }

  bool draw_dialog(uint32_t window, std::span<ClassicIntegratedAlertItem> items) override {
    int16_t unused = 0;
    return run_native_dialog(window, items, 0, unused, true, false);
  }

  bool run_native_dialog(uint32_t window, std::span<ClassicIntegratedAlertItem> items,
                         int16_t default_item, int16_t& result, bool dialog, bool modal = true) {
    const auto found = windows_.find(window);
    if (!valid_ || ![NSThread isMainThread] || found == windows_.end() ||
        (modal && !found->second.window.isVisible)) {
      std::fprintf(stderr, "cocaine: cannot present integrated 68k alert\n");
      return false;
    }
    GuestWindow& host = found->second;
    for (NSView* view in [host.view.subviews copy])
      if ([view isKindOfClass:NSControl.class]) [view removeFromSuperview];
    const CGFloat scale_x = NSWidth(host.view.bounds) / (host.bounds[3] - host.bounds[1]);
    const CGFloat scale_y = NSHeight(host.view.bounds) /
        (host.bounds[2] - host.bounds[0] - host.hidden_top);
    NSMutableArray<NSView*>* controls = [NSMutableArray array];
    bool has_button = false;
    for (const auto& item : items) {
      if (item.guest_drawn || !item.visible) continue;
      if (item.type != 4 && item.type != 8 && !(item.type == 32 && item.enabled && !dialog) &&
          (!dialog || (item.type != 0 && item.type != 5 && item.type != 6 &&
                       item.type != 7 && item.type != 16)))
        continue;
      const auto& rect = item.bounds;
      NSRect frame = NSMakeRect(rect[1] * scale_x, (rect[0] - host.hidden_top) * scale_y,
                                (rect[3] - rect[1]) * scale_x, (rect[2] - rect[0]) * scale_y);
      NSView* control;
      if (item.type == 0 || item.type == 32 || (item.type >= 4 && item.type <= 6)) {
        NSButton* button = [[NSButton alloc] initWithFrame:frame];
        button.title = mac_roman(item.text);
        button.bezelStyle = NSBezelStyleRounded;
        if (item.type == 0 || item.type == 32) button.transparent = YES;
        else if (item.type == 5) [button setButtonType:NSButtonTypeSwitch];
        else if (item.type == 6) [button setButtonType:NSButtonTypeRadio];
        button.state = item.value ? NSControlStateValueOn : NSControlStateValueOff;
        button.enabled = item.enabled;
        has_button |= item.enabled;
        button.tag = item.number;
        button.target = target_;
        button.action = @selector(selectAlertItem:);
        if (item.enabled && item.number == default_item && item.type == 4) {
          button.keyEquivalent = @"\r";
        } else if (dialog && item.enabled && item.number == 2 && item.type == 4) {
          button.keyEquivalent = @"\e";
        }
        control = button;
      } else if (item.type == 7) {
        if (item.value < 0 || (size_t)item.value > item.menu_items.size()) {
          std::fprintf(stderr, "cocaine: invalid integrated Classic popup selection\n");
          return false;
        }
        if (item.popup_title_width) {
          const CGFloat width = item.popup_title_width * scale_x;
          if (width >= NSWidth(frame)) {
            std::fprintf(stderr, "cocaine: invalid integrated Classic popup title width\n");
            return false;
          }
          NSTextField* title = [NSTextField labelWithString:mac_roman(item.text)];
          title.frame = NSMakeRect(frame.origin.x, frame.origin.y, width, NSHeight(frame));
          [host.view addSubview:title];
          frame.origin.x += width;
          frame.size.width -= width;
        }
        NSPopUpButton* popup = [[NSPopUpButton alloc] initWithFrame:frame pullsDown:NO];
        popup.menu.autoenablesItems = NO;
        for (const auto& entry : item.menu_items) {
          if (entry.hierarchical) {
            std::fprintf(stderr, "cocaine: hierarchical 68k popup controls are unsupported\n");
            return false;
          }
          if (entry.separator) {
            [popup.menu addItem:[NSMenuItem separatorItem]];
          } else {
            NSMenuItem* option = [[NSMenuItem alloc] initWithTitle:mac_roman(entry.title)
                                                        action:nil keyEquivalent:@""];
            option.enabled = entry.enabled;
            [popup.menu addItem:option];
          }
        }
        [popup selectItemAtIndex:item.value - 1];
        popup.enabled = item.enabled;
        popup.tag = item.number;
        popup.target = target_;
        popup.action = @selector(selectAlertItem:);
        has_button |= item.enabled;
        control = popup;
      } else if (item.type == 16) {
        NSTextField* text = [[NSTextField alloc] initWithFrame:frame];
        // Classic edit rectangles reserve text space, not AppKit bezel padding.
        text.bezeled = NO;
        text.bordered = NO;
        text.drawsBackground = YES;
        text.backgroundColor = NSColor.whiteColor;
        text.textColor = NSColor.blackColor;
        text.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize * scale_y];
        text.stringValue = mac_roman(item.text);
        text.enabled = item.enabled;
        text.tag = item.number;
        control = text;
      } else {
        NSTextField* text = [NSTextField labelWithString:mac_roman(item.text)];
        text.frame = frame;
        text.lineBreakMode = NSLineBreakByWordWrapping;
        text.maximumNumberOfLines = 0;
        control = text;
      }
      [host.view addSubview:control];
      [controls addObject:control];
      if (item.type == 16 && item.selection_start >= 0) {
        [host.window makeFirstResponder:control];
        NSText* editor = [host.window fieldEditor:YES forObject:control];
        const NSUInteger start = std::min<NSUInteger>(item.selection_start, editor.string.length);
        const NSUInteger end = std::min<NSUInteger>(
            std::max(item.selection_end, item.selection_start), editor.string.length);
        editor.selectedRange = NSMakeRange(start, end - start);
      }
    }
    if (!modal) return true;
    if (!has_button) {
      for (NSView* control in controls) [control removeFromSuperview];
      std::fprintf(stderr, "cocaine: 68k alert has no enabled button\n");
      return false;
    }
    const NSModalResponse response = [application_ runModalForWindow:host.window];
    bool text_valid = true;
    for (NSView* control in controls) {
      if ([control isKindOfClass:NSPopUpButton.class]) {
        const auto item = std::find_if(items.begin(), items.end(), [&](const auto& entry) {
          return entry.number == control.tag && entry.type == 7;
        });
        if (item != items.end())
          item->value = (int16_t)(((NSPopUpButton*)control).indexOfSelectedItem + 1);
        continue;
      }
      if (![control isKindOfClass:NSTextField.class] || !control.tag) continue;
      const auto item = std::find_if(items.begin(), items.end(),
          [&](const auto& entry) { return entry.number == control.tag && entry.type == 16; });
      if (item == items.end()) continue;
      NSData* bytes = [((NSTextField*)control).stringValue
          dataUsingEncoding:NSMacOSRomanStringEncoding allowLossyConversion:NO];
      if (!bytes || bytes.length > 32767) { text_valid = false; break; }
      const uint8_t* data = static_cast<const uint8_t*>(bytes.bytes);
      if (bytes.length) item->text.assign(data, data + bytes.length);
      else item->text.clear();
    }
    for (NSView* control in controls) [control removeFromSuperview];
    if (!text_valid || response <= 0 || response > INT16_MAX) {
      std::fprintf(stderr, "cocaine: integrated 68k alert was interrupted\n");
      return false;
    }
    result = (int16_t)response;
    return true;
  }

  void selectAlertItem(int16_t item) { [application_ stopModalWithCode:item]; }

  void idleTick() {
    if (idle_running_ || !idle_callback_) return;
    idle_running_ = true;
    idle_callback_();
    idle_running_ = false;
  }

  BOOL windowShouldClose(NSWindow* window) {
    if (guest_disposing_) return YES;
    const auto host = std::find_if(windows_.begin(), windows_.end(),
        [window](const auto& entry) { return entry.second.window == window; });
    if (host == windows_.end()) return NO;
    const auto guest = std::find_if(last_windows_.begin(), last_windows_.end(),
        [&](const ClassicIntegratedWindow& item) { return item.guest_id == host->first; });
    if (guest == last_windows_.end() || !guest->visible || !guest->closable) return NO;
    ClassicInputEvent event;
    event.available = true;
    event.what = 1;
    event.v = guest->bounds[0];
    event.h = guest->bounds[1];
    event.modifiers = current_modifiers_ & ~0x0080;
    event.close_window = guest->guest_id;
    events_.push_back(event);
    return NO;
  }

  void windowGeometryChanged(NSWindow* window) {
    if (applying_guest_geometry_ || ![NSThread isMainThread]) return;
    const auto guest = std::find_if(windows_.begin(), windows_.end(),
        [window](const auto& entry) { return entry.second.window == window; });
    if (guest == windows_.end() || !guest->second.visible) return;
    std::array<int16_t, 4> bounds{};
    if (!bounds_for_native_window(window, bounds)) return;
    if (bounds == guest->second.bounds) return;
    pending_geometry_[guest->first] = bounds;
  }

  void windowMiniaturizationChanged(NSWindow* window, bool miniaturized) {
    const auto guest = std::find_if(windows_.begin(), windows_.end(),
        [window](const auto& entry) { return entry.second.window == window; });
    if (guest != windows_.end()) guest->second.miniaturized = miniaturized;
  }

  void mouseEvent(uint32_t guest_id, NSEvent* event, uint16_t what) {
    const auto found = windows_.find(guest_id);
    if (found == windows_.end()) return;
    const ClassicIntegratedWindow* guest = nullptr;
    for (const auto& candidate : last_windows_)
      if (candidate.guest_id == guest_id) { guest = &candidate; break; }
    if (!guest) return;
    const NSPoint point = [found->second.view convertPoint:event.locationInWindow
                                                   fromView:nil];
    const NSRect bounds = found->second.view.bounds;
    if (!classic_integrated_map_mouse_point(presented_bounds(*guest), point.x, point.y,
                                            bounds.size.width, bounds.size.height,
                                            mouse_h_, mouse_v_)) {
      std::fprintf(stderr, "cocaine: invalid integrated Classic mouse coordinates or view bounds\n");
      return;
    }
    ClassicInputEvent input;
    input.available = true;
    input.what = what;
    input.h = mouse_h_;
    input.v = mouse_v_;
    input.modifiers = classic_modifiers(event.modifierFlags);
    if (what == 1) mouse_button_down_ = true;
    if (what == 2) mouse_button_down_ = false;
    current_modifiers_ = input.modifiers;
    if (!mouse_button_down_) input.modifiers |= 0x0080;
    if (what == 1 || what == 2) events_.push_back(input);
  }

  void keyEvent(NSEvent* event, uint16_t what, bool has_character = true) {
    const uint16_t keycode = event.keyCode;
    if (keycode < pressed_keys_.size()) {
      pressed_keys_[keycode] = what != 4;
    }
    uint8_t character = 0;
    if (has_character) {
      NSString* characters = event.characters ?: @"";
      NSData* encoded = [characters dataUsingEncoding:NSMacOSRomanStringEncoding
                                   allowLossyConversion:YES];
      if (encoded.length) character = ((const uint8_t*)encoded.bytes)[0];
      if (keycode == 51) character = 0x08;
      else if (keycode == 117) character = 0x7f;
    }
    ClassicInputEvent input;
    input.available = true;
    input.what = what;
    input.h = mouse_h_;
    input.v = mouse_v_;
    input.modifiers = classic_modifiers(event.modifierFlags);
    current_modifiers_ = input.modifiers;
    if (!mouse_button_down_) input.modifiers |= 0x0080;
    input.message = ((uint32_t)(uint8_t)keycode << 8) | character;
    events_.push_back(input);
  }

  void modifierEvent(NSEvent* event) {
    const uint16_t keycode = event.keyCode;
    const NSEventModifierFlags flag = modifier_flag_for_keycode(keycode);
    if (flag == 0) return;
    const bool down = (event.modifierFlags & flag) != 0;
    keyEvent(event, down ? 3 : 4, false);
  }

  void selectMenuItem(uint32_t tag) {
    menu_selection_ = tag;
    menu_selection_available_ = true;
    mouse_button_down_ = false;
    const NSPoint pointer = NSEvent.mouseLocation;
    const NSRect area = host_guest_area();
    mouse_h_ = (int16_t)classic_presentation::guest_point(
        pointer, area, NSMakeSize(screen_width_, screen_height_)).x;
    mouse_v_ = 0;
    ClassicInputEvent input;
    input.available = true;
    input.what = 1;
    input.h = mouse_h_;
    input.v = mouse_v_;
    input.modifiers = current_modifiers_;
    events_.push_front(input);
  }

 private:
  std::unique_ptr<ClassicScrapBridge> scrap_bridge_;
  bool show_drag_bitmap(NSBitmapImageRep* bitmap, const std::array<int16_t, 4>& bounds) {
    const NSRect frame = native_frame(bounds, NSWindowStyleMaskBorderless,
                                      host_guest_area(), screen_height_);
    if (!drag_window_) {
      drag_view_ = [[CocaineClassicIntegratedView alloc]
          initWithFrame:NSMakeRect(0, 0, screen_width_, screen_height_)];
      drag_view_.interpolation = interpolation_;
      drag_window_ = [[NSWindow alloc]
          initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless
                       backing:NSBackingStoreBuffered defer:NO];
      if (!drag_window_ || !drag_view_) {
        std::fprintf(stderr, "cocaine: cannot create integrated Classic drag overlay\n");
        return false;
      }
      drag_window_.releasedWhenClosed = NO;
      drag_window_.opaque = NO;
      drag_window_.backgroundColor = NSColor.clearColor;
      drag_window_.hasShadow = NO;
      drag_window_.ignoresMouseEvents = YES;
      drag_window_.contentView = drag_view_;
    }
    NSImage* image = [[NSImage alloc] initWithSize:
        NSMakeSize(bitmap.pixelsWide, bitmap.pixelsHigh)];
    [image addRepresentation:bitmap];
    [drag_window_ setFrame:frame display:NO];
    const NSRect content = [drag_window_ contentRectForFrameRect:drag_window_.frame];
    drag_view_.frame = NSMakeRect(0, 0, NSWidth(content), NSHeight(content));
    drag_view_.image = image;
    [drag_view_ setNeedsDisplay:YES];
    order_drag_window();
    [drag_window_ displayIfNeeded];
    return true;
  }

  static std::array<std::array<uint8_t, 4>, 256> palette_colors(
      std::span<const uint8_t> table) {
    std::array<std::array<uint8_t, 4>, 256> colors;
    for (size_t index = 0; index < colors.size(); ++index) {
      for (unsigned component = 0; component < 3; ++component) {
        const uint16_t value = color_component(table, (uint8_t)index, component);
        colors[index][component] = (uint8_t)((value * 255u + 32767u) / 65535u);
      }
      colors[index][3] = 255;
    }
    return colors;
  }

  void order_drag_window() {
    for (uint32_t id : window_order_) {
      const auto found = windows_.find(id);
      if (found != windows_.end() && found->second.window.isVisible &&
          !found->second.window.isMiniaturized) {
        [drag_window_ orderWindow:NSWindowAbove relativeTo:found->second.window.windowNumber];
        return;
      }
    }
    [drag_window_ orderFront:nil];
  }
  void activate_host_app() {
    [application_ activateIgnoringOtherApps:YES];
  }

  struct GuestWindow {
    uint32_t id = 0;
    std::vector<uint8_t> title;
    std::array<int16_t, 4> bounds{};
    int16_t hidden_top = 0;
    bool visible = false;
    bool miniaturized = false;
    bool framed = false;
    std::vector<uint8_t> indices;
    std::vector<uint8_t> color_table;
    __strong CocaineClassicIntegratedWindow* window = nil;
    __strong CocaineClassicIntegratedView* view = nil;
    __strong CocaineClassicDialogFrame* frame_view = nil;
  };

  struct FileBackground {
    NSRect frame;
    NSWindowStyleMask style;
    __strong NSString* title;
    BOOL shadow;
    __strong NSImage* image;
  };

  static size_t window_pixel_width(const ClassicIntegratedWindow& guest) {
    return (size_t)(guest.bounds[3] - guest.bounds[1]);
  }
  static size_t window_pixel_height(const ClassicIntegratedWindow& guest) {
    return (size_t)(guest.bounds[2] - guest.bounds[0]);
  }
  // The part of a window shown on the host: rows under the guest menu bar are left out.
  static std::array<int16_t, 4> presented_bounds(const std::array<int16_t, 4>& bounds,
                                                 int16_t hidden_top) {
    auto shown = bounds;
    shown[0] = (int16_t)(bounds[0] + std::clamp<int>(hidden_top, 0,
                                                     std::max(0, bounds[2] - bounds[0] - 1)));
    return shown;
  }
  static std::array<int16_t, 4> presented_bounds(const ClassicIntegratedWindow& guest) {
    return presented_bounds(guest.bounds, guest.hidden_top);
  }
  static size_t presented_height(const ClassicIntegratedWindow& guest) {
    const auto shown = presented_bounds(guest);
    return (size_t)(shown[2] - shown[0]);
  }
  static size_t window_width(const ClassicIntegratedWindow& guest) {
    return window_pixel_width(guest) * window_pixel_height(guest);
  }
  static NSString* mac_roman(const std::vector<uint8_t>& text) {
    NSString* value = [[NSString alloc] initWithBytes:text.data()
                                               length:text.size()
                                             encoding:NSMacOSRomanStringEncoding];
    return value ?: @"";
  }
  static uint16_t color_component(std::span<const uint8_t> table, uint8_t index,
                                  unsigned component) {
    const size_t offset = 8 + (size_t)index * 8 + 2 + component * 2;
    return ((uint16_t)table[offset] << 8) | table[offset + 1];
  }
  static uint16_t classic_modifiers(NSEventModifierFlags flags) {
    uint16_t result = 0;
    if (flags & NSEventModifierFlagCommand) result |= 0x0100;
    if (flags & NSEventModifierFlagShift) result |= 0x0200;
    if (flags & NSEventModifierFlagOption) result |= 0x0800;
    if (flags & NSEventModifierFlagControl) result |= 0x1000;
    if (flags & NSEventModifierFlagCapsLock) result |= 0x0001;
    return result;
  }
  static NSEventModifierFlags modifier_flag_for_keycode(uint16_t keycode) {
    switch (keycode) {
      case 54: case 55: return NSEventModifierFlagCommand;
      case 56: case 60: return NSEventModifierFlagShift;
      case 57: return NSEventModifierFlagCapsLock;
      case 58: case 61: return NSEventModifierFlagOption;
      case 59: case 62: return NSEventModifierFlagControl;
      default: return 0;
    }
  }

  // Numbered scales are exact Mac points per guest pixel; only Fit is
  // constrained by the available screen area.
  static constexpr int kPixelScaleFit = -1, kPixelScaleLargestWhole = -2,
                       kPixelScaleViewSize = -3;
  static constexpr int kMenuPixelScales = 5;
  static constexpr std::array<std::array<uint16_t, 2>, 17> resolutions{{
      {640, 480}, {800, 600}, {1024, 768}, {1152, 864}, {1280, 720}, {1280, 800},
      {1280, 960}, {1280, 1024}, {1360, 768}, {1440, 900}, {1600, 1200},
      {1680, 1050}, {1920, 1080}, {1920, 1200}, {2560, 1440}, {2560, 1600},
      {3840, 2160}}};

  static int initial_pixel_scale() {
    const char* mode = std::getenv("COCAINE_VIEWER_SCALE");
    if (mode && !std::strcmp(mode, "fit")) return kPixelScaleFit;
    if (mode && !std::strcmp(mode, "integer")) return kPixelScaleLargestWhole;
    if (mode && !std::strcmp(mode, "view")) return kPixelScaleViewSize;
    if (mode && mode[0] >= '1' && mode[0] <= '9' && !mode[1]) return mode[0] - '0';
    return 1;
  }

  static std::array<uint16_t, 2> initial_view_resolution() {
    unsigned width = 0, height = 0;
    if (const char* value = std::getenv("COCAINE_CLASSIC_VIEW_SIZE"))
      std::sscanf(value, "%ux%u", &width, &height);
    return {(uint16_t)width, (uint16_t)height};
  }

  static ClassicInterpolation initial_interpolation() {
    if (const char* value = std::getenv("COCAINE_CLASSIC_INTERPOLATION"))
      for (size_t index = 0; index < classic_interpolation_names.size(); ++index)
        if (!std::strcmp(value, classic_interpolation_names[index]))
          return static_cast<ClassicInterpolation>(index);
    return ClassicInterpolation::Nearest;
  }

  bool save_settings(NSDictionary<NSString*, NSString*>* changes) {
    NSUserDefaults* defaults = [[NSUserDefaults alloc] initWithSuiteName:@"io.github.cocaine.launcher"];
    if (!defaults || !settings_key_) {
      std::fprintf(stderr, "cocaine: cannot open per-app Classic settings\n");
      return false;
    }
    if (![defaults synchronize]) {
      std::fprintf(stderr, "cocaine: cannot refresh per-app Classic settings\n");
      return false;
    }
    NSMutableDictionary* apps = [[defaults dictionaryForKey:@"classicAppSettings"] mutableCopy]
        ?: [NSMutableDictionary dictionary];
    NSMutableDictionary* settings = [@{@"guestResolution": @"", @"viewResolution": @"",
                                      @"scale": @"1", @"interpolation": @"nearest"} mutableCopy];
    id saved = apps[settings_key_];
    if (saved) {
      if (![saved isKindOfClass:NSDictionary.class]) {
        std::fprintf(stderr, "cocaine: invalid saved per-app Classic settings\n");
        return false;
      }
      [settings addEntriesFromDictionary:saved];
    }
    [settings addEntriesFromDictionary:changes];
    apps[settings_key_] = settings;
    [defaults setObject:apps forKey:@"classicAppSettings"];
    if (NSString* resolution = changes[@"guestResolution"]) {
      NSMutableDictionary* displays = [[defaults dictionaryForKey:@"classicDisplayResolutions"] mutableCopy]
          ?: [NSMutableDictionary dictionary];
      displays[settings_key_] = resolution;
      [defaults setObject:displays forKey:@"classicDisplayResolutions"];
    }
    if (![defaults synchronize]) {
      std::fprintf(stderr, "cocaine: cannot save per-app Classic settings\n");
      return false;
    }
    return true;
  }

public:
  static bool validate_options(std::string& error) {
    const char* scale = std::getenv("COCAINE_VIEWER_SCALE");
    if (scale && std::strcmp(scale, "actual") && std::strcmp(scale, "integer") &&
        std::strcmp(scale, "fit") && std::strcmp(scale, "view") &&
        !(scale[0] >= '1' && scale[0] <= '9' && !scale[1])) {
      error = "invalid COCAINE_VIEWER_SCALE for integrated Classic presentation";
      return false;
    }
    if (const char* value = std::getenv("COCAINE_CLASSIC_INTERPOLATION")) {
      if (std::none_of(classic_interpolation_names.begin(), classic_interpolation_names.end(),
                       [value](const char* name) { return std::strcmp(name, value) == 0; })) {
        error = "invalid COCAINE_CLASSIC_INTERPOLATION";
        return false;
      }
    }
    const char* view = std::getenv("COCAINE_CLASSIC_VIEW_SIZE");
    if (view) {
      unsigned width = 0, height = 0;
      char extra = 0;
      if (std::sscanf(view, "%ux%u%c", &width, &height, &extra) != 2 ||
          std::none_of(resolutions.begin(), resolutions.end(), [&](const auto& size) {
            return size[0] == width && size[1] == height;
          })) {
        error = "invalid COCAINE_CLASSIC_VIEW_SIZE";
        return false;
      }
    } else if (scale && !std::strcmp(scale, "view")) {
      error = "View Size Only scaling requires COCAINE_CLASSIC_VIEW_SIZE";
      return false;
    }
    return true;
  }

  void selectInterpolation(ClassicInterpolation interpolation) {
    if (interpolation_ == interpolation) return;
    interpolation_ = interpolation;
    for (NSMenuItem* item in interpolation_menu_.itemArray)
      item.state = item.tag == static_cast<NSInteger>(interpolation)
          ? NSControlStateValueOn : NSControlStateValueOff;
    for (auto& entry : windows_) {
      entry.second.view.interpolation = interpolation;
      [entry.second.view setNeedsDisplay:YES];
    }
    drag_view_.interpolation = interpolation;
    [drag_view_ setNeedsDisplay:YES];
    save_settings(@{@"interpolation": [NSString stringWithUTF8String:
        classic_interpolation_names[static_cast<size_t>(interpolation)]]});
  }

  std::array<uint16_t, 2> restart_resolution() const override {
    return restart_resolution_;
  }

  void selectResolution(NSMenuItem* item) {
    const auto size = resolutions.at(item.tag);
    if (item.menu == guest_resolution_menu_) {
      if (size == std::array<uint16_t, 2>{screen_width_, screen_height_}) return;
      NSAlert* alert = [[NSAlert alloc] init];
      alert.messageText = @"Restart to change the guest display?";
      alert.informativeText = @"The game will restart at the selected resolution. Unsaved progress will be lost.";
      [alert addButtonWithTitle:@"Restart"];
      [alert addButtonWithTitle:@"Cancel"];
      if ([alert runModal] != NSAlertFirstButtonReturn) return;
      if (!save_settings(@{@"guestResolution":
          [NSString stringWithFormat:@"%ux%u", size[0], size[1]]})) return;
      restart_resolution_ = size;
      close_requested_ = true;
    } else {
      view_resolution_ = size;
      // A second resolution selection must also reapply the geometry.
      if (pixel_scale_ == kPixelScaleViewSize) pixel_scale_ = 0;
      selectPixelScale(kPixelScaleViewSize);
    }
  }

  void selectPixelScale(int mode) {
    if (mode == pixel_scale_) return;
    pixel_scale_ = mode;
    for (NSMenuItem* item in pixel_scale_menu_.itemArray)
      item.state = item.tag == mode ? NSControlStateValueOn : NSControlStateValueOff;
    fit_item_.state = mode == kPixelScaleFit ? NSControlStateValueOn : NSControlStateValueOff;
    for (NSMenuItem* item in view_resolution_menu_.itemArray)
      item.state = mode == kPixelScaleViewSize && resolutions[item.tag] == view_resolution_
          ? NSControlStateValueOn : NSControlStateValueOff;
    const NSRect area = host_guest_area();
    const CGFloat scale = area.size.width / std::max<uint16_t>(1, screen_width_);
    applying_guest_geometry_ = true;
    for (auto& entry : windows_) {
      GuestWindow& host = entry.second;
      host.window.contentMinSize = NSMakeSize(scale, scale);
      host.window.contentMaxSize = NSMakeSize(screen_width_ * scale, screen_height_ * scale);
      [host.window setFrame:native_frame(presented_bounds(host.bounds, host.hidden_top),
                                         host.window.styleMask, area, screen_height_,
                                         host.framed) display:YES];
      if (host.framed) {
        host.frame_view.frameWidth = scale;
        host.view.frame = NSInsetRect(host.frame_view.bounds, scale, scale);
        [host.frame_view setNeedsDisplay:YES];
      }
    }
    applying_guest_geometry_ = false;
    NSString* scale_value = mode == kPixelScaleFit ? @"fit" :
                      mode == kPixelScaleLargestWhole ? @"integer" :
                      mode == kPixelScaleViewSize ? @"view" :
                      [NSString stringWithFormat:@"%d", mode];
    if (mode == kPixelScaleViewSize) {
      save_settings(@{@"scale": scale_value, @"viewResolution":
          [NSString stringWithFormat:@"%ux%u", view_resolution_[0], view_resolution_[1]]});
    } else {
      save_settings(@{@"scale": scale_value});
    }
  }

private:
  bool update_fullscreen(uint32_t window, int16_t menu_rows) {
    if (!window) {
      if (fullscreen_) {
        [fullscreen_background_ orderOut:nil];
        application_.presentationOptions = saved_presentation_options_;
      }
      fullscreen_ = false;
      fullscreen_window_ = 0;
      fullscreen_menu_rows_ = 0;
      return true;
    }
    NSScreen* screen = NSScreen.mainScreen;
    if (!screen) {
      std::fprintf(stderr, "cocaine: no host screen for Classic fullscreen presentation\n");
      return false;
    }
    if (!fullscreen_background_) {
      fullscreen_background_ = [[CocaineClassicIntegratedWindow alloc]
          initWithContentRect:screen.frame styleMask:NSWindowStyleMaskBorderless
                      backing:NSBackingStoreBuffered defer:NO];
      if (!fullscreen_background_) {
        std::fprintf(stderr, "cocaine: cannot create Classic fullscreen background\n");
        return false;
      }
      fullscreen_background_.releasedWhenClosed = NO;
      fullscreen_background_.identifier = @"cocaine-classic-fullscreen-background";
      fullscreen_background_.auxiliary = YES;
      fullscreen_background_.contentView = [[CocaineClassicFullscreenBackdrop alloc]
          initWithFrame:fullscreen_background_.contentView.bounds];
      ((CocaineClassicFullscreenBackdrop*)fullscreen_background_.contentView).guestCursor =
          cursor_visible_ ? (shape_cursor_ ?: NSCursor.arrowCursor) : hidden_cursor_;
      fullscreen_background_.ignoresMouseEvents = NO;
      fullscreen_background_.hidesOnDeactivate = YES;
      fullscreen_background_.backgroundColor = NSColor.blackColor;
    }
    const bool entering_fullscreen = !fullscreen_;
    if (entering_fullscreen) saved_presentation_options_ = application_.presentationOptions;
    fullscreen_ = true;
    fullscreen_window_ = window;
    fullscreen_menu_rows_ = menu_rows;
    const NSApplicationPresentationOptions options =
        classic_presentation::fullscreen_options(saved_presentation_options_, !menu_rows);
    if (application_.presentationOptions != options) application_.presentationOptions = options;
    [fullscreen_background_ setFrame:screen.frame display:NO];
    if (application_.isActive && !fullscreen_background_.isVisible)
      [fullscreen_background_ orderFront:nil];
    if (entering_fullscreen)
      [(CocaineClassicFullscreenBackdrop*)fullscreen_background_.contentView refreshCursor];
    return true;
  }

  NSRect host_guest_area() const {
    NSScreen* screen = NSScreen.mainScreen;
    if (fullscreen_ && screen) {
      classic_presentation::Fit fit;
      if (!classic_presentation::fullscreen_fit(
              NSMakeRect(0, 0, screen_width_, screen_height_), screen.frame,
              fullscreen_menu_rows_,
              fullscreen_menu_rows_ ? NSStatusBar.systemStatusBar.thickness : 0,
              false, fit)) return NSZeroRect;
      return fit.desktop;
    }
    const NSRect visible = screen ? screen.visibleFrame : NSMakeRect(0, 0, 1280, 800);
    const CGFloat fit = classic_presentation::fit_scale(
        NSMakeSize(std::max<uint16_t>(1, screen_width_), std::max<uint16_t>(1, screen_height_)),
        visible.size);
    const CGFloat backing = screen ? screen.backingScaleFactor : 1;
    CGFloat scale = pixel_scale_;
    if (pixel_scale_ == kPixelScaleFit) scale = fit;
    else if (pixel_scale_ == kPixelScaleLargestWhole)
      scale = fit * backing >= 1 ? std::floor(fit * backing) / backing : fit;
    else if (pixel_scale_ == kPixelScaleViewSize)
      scale = std::min((CGFloat)view_resolution_[0] / screen_width_,
                       (CGFloat)view_resolution_[1] / screen_height_);
    const CGFloat width = screen_width_ * scale;
    const CGFloat height = screen_height_ * scale;
    return classic_presentation::centered(NSMakeSize(width, height), visible);
  }

  NSRect native_frame(const std::array<int16_t, 4>& shown, NSWindowStyleMask style, NSRect area,
                      uint16_t screen_height, bool framed = false) const {
    const CGFloat scale = area.size.width / screen_width_;
    const NSRect content = classic_presentation::present_rect(
        NSMakeRect(shown[1], screen_height - shown[2],
                   shown[3] - shown[1], shown[2] - shown[0]), scale, area.origin);
    return [NSWindow frameRectForContentRect:
        framed ? NSInsetRect(content, -scale, -scale) : content styleMask:style];
  }

  // Guest windows without a title bar (dialog-box variants) are shown without host chrome.
  static NSWindowStyleMask window_style(bool titled, bool resizable) {
    return titled ? (NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                     NSWindowStyleMaskMiniaturizable |
                     (resizable ? NSWindowStyleMaskResizable : 0))
                  : NSWindowStyleMaskBorderless;
  }

  bool bounds_for_native_window(NSWindow* window,
                                std::array<int16_t, 4>& bounds) {
    const NSRect area = host_guest_area();
    const CGFloat scale = area.size.width / std::max<uint16_t>(1, screen_width_);
    if (scale <= 0) return false;
    const auto guest = std::find_if(windows_.begin(), windows_.end(),
        [window](const auto& entry) { return entry.second.window == window; });
    const bool framed = guest != windows_.end() && guest->second.framed;
    NSRect content = [NSWindow contentRectForFrameRect:window.frame
                                          styleMask:window.styleMask];
    if (framed) content = NSInsetRect(content, scale, scale);
    const NSRect guest_content = classic_presentation::unpresent_rect(content, scale, area.origin);
    int32_t width = (int32_t)std::lround(guest_content.size.width);
    int32_t height = (int32_t)std::lround(guest_content.size.height);
    width = std::clamp<int32_t>(width, 1, screen_width_);
    height = std::clamp<int32_t>(height, 1, screen_height_);
    int32_t left = (int32_t)std::lround(guest_content.origin.x);
    int32_t top = screen_height_ - (int32_t)std::lround(guest_content.origin.y) - height;
    left = std::clamp<int32_t>(left, 0, screen_width_ - width);
    top = std::clamp<int32_t>(top, 0, screen_height_ - height);
    bounds = {(int16_t)top, (int16_t)left, (int16_t)(top + height),
              (int16_t)(left + width)};
    if (guest != windows_.end()) {
      const auto requested = guest->second.bounds;
      const auto shown = presented_bounds(requested, guest->second.hidden_top);
      if (shown != bounds) {
        applying_guest_geometry_ = true;
        [window setFrame:native_frame(bounds, window.styleMask,
                                      area, screen_height_, framed) display:YES];
        applying_guest_geometry_ = false;
      }
      // The host shows the window below its rows under the guest menu bar; moving its top edge
      // moves the guest's top by as much, so the hidden rows stay part of the guest window.
      const int32_t top_edge = std::clamp<int32_t>(requested[0] + (bounds[0] - shown[0]), 0,
                                                   bounds[2] - 1);
      bounds[0] = (int16_t)top_edge;
    }
    return true;
  }

  bool sync_menu(std::span<const ClassicIntegratedMenu> menus) {
    const NSMenu* current = application_.mainMenu;
    for (NSMenuItem* item in guest_resolution_menu_.itemArray)
      item.state = resolutions[item.tag] == std::array<uint16_t, 2>{screen_width_, screen_height_}
          ? NSControlStateValueOn : NSControlStateValueOff;
    if (menus_equal(menus, last_menus_) && current == native_menu_) return true;
    NSMenu* root = old_menu_ ? [old_menu_ copy] : [[NSMenu alloc] initWithTitle:@""];
    while (root.numberOfItems > 1) [root removeItemAtIndex:1];
    const auto make_submenu = [&](const auto& self, NSString* title,
                                  const std::vector<ClassicIntegratedMenuItem>& items,
                                  int16_t menu_id) -> NSMenu* {
      NSMenu* submenu = [[NSMenu alloc] initWithTitle:title];
      for (size_t index = 0; index < items.size(); ++index) {
        const auto& item = items[index];
        if (item.separator) {
          [submenu addItem:[NSMenuItem separatorItem]];
          continue;
        }
        NSString* key = item.shortcut
            ? mac_roman(std::vector<uint8_t>{item.shortcut}) : @"";
        SEL action = item.hierarchical ? nullptr : @selector(selectMenuItem:);
        NSMenuItem* native = [[NSMenuItem alloc] initWithTitle:mac_roman(item.title)
                                                       action:action
                                                keyEquivalent:key];
        native.target = item.hierarchical ? nil : target_;
        native.enabled = item.enabled && (!item.hierarchical || item.submenu_available);
        native.state = item.checked ? NSControlStateValueOn : NSControlStateValueOff;
        native.tag = ((uint32_t)(uint16_t)menu_id << 16) | (uint32_t)(index + 1);
        if (item.shortcut) native.keyEquivalentModifierMask = NSEventModifierFlagCommand;
        if (item.submenu_available)
          native.submenu = self(self, mac_roman(item.title), item.submenu_items,
                                item.submenu_id);
        [submenu addItem:native];
      }
      return submenu;
    };
    NSMenuItem* application = root.itemArray.firstObject;
    bool has_application_menu = application != nil;
    for (const auto& guest : menus) {
      const bool is_apple_menu = guest.title.size() == 1 && guest.title[0] == 0x14;
      NSString* guest_title = is_apple_menu ? application_name_ : mac_roman(guest.title);
      if (is_apple_menu && application) {
        application.title = application_name_;
        application.submenu.title = application_name_;
        NSMenu* guest_menu = make_submenu(make_submenu, guest_title,
                                           guest.items, guest.id);
        while (guest_menu.numberOfItems) {
          NSMenuItem* item = guest_menu.itemArray.firstObject;
          [guest_menu removeItemAtIndex:0];
          [application.submenu addItem:item];
        }
        NSString* quit_title = [@"Quit " stringByAppendingString:application_name_];
        if ([application.submenu indexOfItemWithTitle:quit_title] == -1) {
          NSMenuItem* quit = [application.submenu addItemWithTitle:quit_title
                                                            action:@selector(terminate:)
                                                     keyEquivalent:@"q"];
          quit.target = application_;
        }
        continue;
      }
      NSMenuItem* title = [[NSMenuItem alloc] initWithTitle:guest_title
                                                    action:nil keyEquivalent:@""];
      title.submenu = make_submenu(make_submenu, guest_title,
                                   guest.items, guest.id);
      if (is_apple_menu) {
        NSMenuItem* quit = [title.submenu addItemWithTitle:
            [@"Quit " stringByAppendingString:application_name_]
                                                   action:@selector(terminate:)
                                            keyEquivalent:@"q"];
        quit.target = application_;
      }
      title.enabled = guest.enabled;
      [root addItem:title];
    }
    if (!has_application_menu) {
      application = [[NSMenuItem alloc] initWithTitle:application_name_
                                               action:nil
                                        keyEquivalent:@""];
      NSMenu* application_menu = [[NSMenu alloc] initWithTitle:application_name_];
      NSMenuItem* quit = [application_menu addItemWithTitle:
          [@"Quit " stringByAppendingString:application_name_]
                                                    action:@selector(terminate:)
                                             keyEquivalent:@"q"];
      quit.target = application_;
      application.submenu = application_menu;
      [root insertItem:application atIndex:0];
    }
    // The game's menu gets the pixel scale choices above Quit.
    NSMenu* game_menu = root.itemArray.firstObject.submenu;
    NSInteger quit_index = [game_menu indexOfItemWithTitle:
        [@"Quit " stringByAppendingString:application_name_]];
    NSInteger at = quit_index >= 0 ? quit_index : game_menu.numberOfItems;
    [game_menu insertItem:[NSMenuItem separatorItem] atIndex:at++];
    NSMenu* resolution_menu = [[NSMenu alloc] initWithTitle:@"Resolution"];
    guest_resolution_menu_ = [[NSMenu alloc] initWithTitle:@"Guest Display (Restart Game)"];
    view_resolution_menu_ = [[NSMenu alloc] initWithTitle:@"View Size Only"];
    for (NSMenu* menu in @[guest_resolution_menu_, view_resolution_menu_]) {
      for (size_t index = 0; index < resolutions.size(); ++index) {
        const auto size = resolutions[index];
        NSMenuItem* choice = [[NSMenuItem alloc]
            initWithTitle:[NSString stringWithFormat:@"%dx%d", size[0], size[1]]
                   action:@selector(selectResolution:) keyEquivalent:@""];
        choice.target = target_;
        choice.tag = index;
        const bool selected = menu == guest_resolution_menu_
            ? size == std::array<uint16_t, 2>{screen_width_, screen_height_}
            : pixel_scale_ == kPixelScaleViewSize && size == view_resolution_;
        choice.state = selected ? NSControlStateValueOn : NSControlStateValueOff;
        [menu addItem:choice];
      }
      NSMenuItem* title = [[NSMenuItem alloc] initWithTitle:menu.title
                                                  action:nil keyEquivalent:@""];
      title.submenu = menu;
      [resolution_menu addItem:title];
    }
    NSMenuItem* resolution_item = [[NSMenuItem alloc] initWithTitle:@"Resolution"
                                                           action:nil keyEquivalent:@""];
    resolution_item.submenu = resolution_menu;
    [game_menu insertItem:resolution_item atIndex:at++];
    pixel_scale_menu_ = [[NSMenu alloc] initWithTitle:@"Integer Scaling"];
    const auto add_scale = [&](NSString* title, int tag) {
      NSMenuItem* choice = [[NSMenuItem alloc] initWithTitle:title
                                                      action:@selector(selectPixelScale:)
                                               keyEquivalent:@""];
      choice.target = target_;
      choice.tag = tag;
      choice.state = tag == pixel_scale_ ? NSControlStateValueOn : NSControlStateValueOff;
      [pixel_scale_menu_ addItem:choice];
    };
    for (int n = 1; n <= kMenuPixelScales; ++n)
      add_scale([NSString stringWithFormat:@"%dx", n], n);
    NSMenuItem* scale_item = [[NSMenuItem alloc] initWithTitle:@"Integer Scaling"
                                                        action:nil keyEquivalent:@""];
    scale_item.submenu = pixel_scale_menu_;
    [game_menu insertItem:scale_item atIndex:at++];
    fit_item_ = [[NSMenuItem alloc] initWithTitle:@"Fit"
                                         action:@selector(selectPixelScale:) keyEquivalent:@""];
    fit_item_.target = target_;
    fit_item_.tag = kPixelScaleFit;
    fit_item_.state = pixel_scale_ == kPixelScaleFit ? NSControlStateValueOn : NSControlStateValueOff;
    [game_menu insertItem:fit_item_ atIndex:at++];
    interpolation_menu_ = [[NSMenu alloc] initWithTitle:@"Interpolation"];
    const struct { NSString* title; ClassicInterpolation value; } interpolations[] = {
        {@"Nearest Neighbor", ClassicInterpolation::Nearest},
        {@"Bilinear", ClassicInterpolation::Bilinear},
        {@"Bicubic (Catmull-Rom)", ClassicInterpolation::CatmullRom},
        {@"Mitchell-Netravali", ClassicInterpolation::Mitchell},
        {@"Cubic B-Spline", ClassicInterpolation::BSpline},
        {@"Lanczos", ClassicInterpolation::Lanczos}};
    for (const auto& interpolation : interpolations) {
      NSMenuItem* choice = [[NSMenuItem alloc] initWithTitle:interpolation.title
                                                    action:@selector(selectInterpolation:)
                                             keyEquivalent:@""];
      choice.target = target_;
      choice.tag = static_cast<NSInteger>(interpolation.value);
      choice.state = interpolation.value == interpolation_ ? NSControlStateValueOn
                                                           : NSControlStateValueOff;
      [interpolation_menu_ addItem:choice];
    }
    NSMenuItem* interpolation_item = [[NSMenuItem alloc] initWithTitle:@"Interpolation"
                                                              action:nil keyEquivalent:@""];
    interpolation_item.submenu = interpolation_menu_;
    [game_menu insertItem:interpolation_item atIndex:at++];
    if (quit_index >= 0) [game_menu insertItem:[NSMenuItem separatorItem] atIndex:at];
    native_menu_ = root;
    application_.mainMenu = root;
    last_menus_.assign(menus.begin(), menus.end());
    return true;
  }

  static bool menus_equal(std::span<const ClassicIntegratedMenu> left,
                          const std::vector<ClassicIntegratedMenu>& right) {
    if (left.size() != right.size()) return false;
    for (size_t i = 0; i < left.size(); ++i) {
      const auto& a = left[i];
      const auto& b = right[i];
      if (a.id != b.id || a.title != b.title || a.enabled != b.enabled ||
          a.items.size() != b.items.size()) return false;
      const auto items_equal = [](const auto& self,
                                  const std::vector<ClassicIntegratedMenuItem>& x,
                                  const std::vector<ClassicIntegratedMenuItem>& y) -> bool {
        if (x.size() != y.size()) return false;
        for (size_t index = 0; index < x.size(); ++index) {
          const auto& left_item = x[index];
          const auto& right_item = y[index];
          if (left_item.title != right_item.title || left_item.enabled != right_item.enabled ||
              left_item.checked != right_item.checked ||
              left_item.separator != right_item.separator ||
              left_item.shortcut != right_item.shortcut ||
              left_item.submenu_id != right_item.submenu_id ||
              left_item.hierarchical != right_item.hierarchical ||
              left_item.submenu_available != right_item.submenu_available ||
              !self(self, left_item.submenu_items, right_item.submenu_items)) return false;
        }
        return true;
      };
      if (!items_equal(items_equal, a.items, b.items)) return false;
    }
    return true;
  }

  void update_host_events(bool force = false) {
    const auto now = std::chrono::steady_clock::now();
    if (!force && now < next_event_pump_) return;
    next_event_pump_ = now + std::chrono::milliseconds(1);
    @autoreleasepool {
      NSEvent* event;
      while ((event = [application_ nextEventMatchingMask:NSEventMaskAny
                                                untilDate:[NSDate distantPast]
                                                   inMode:NSDefaultRunLoopMode
                                                  dequeue:YES])) {
        [application_ sendEvent:event];
      }
      [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode
                            beforeDate:[NSDate distantPast]];
    }
    last_windows_.clear();
    last_windows_.reserve(window_order_.size());
    for (const uint32_t id : window_order_) {
      const auto found = windows_.find(id);
      if (found == windows_.end()) continue;
      const auto& host = found->second;
      ClassicIntegratedWindow copy;
      copy.guest_id = id;
      copy.title = host.title;
      copy.bounds = host.bounds;
      copy.hidden_top = host.hidden_top;
      copy.visible = host.visible;
      last_windows_.push_back(std::move(copy));
    }
  }

  bool update_image(GuestWindow& host) {
    if (host.color_table.size() != 8 + 256 * 8) return true;
    const size_t width = host.bounds[3] - host.bounds[1];
    const auto shown = presented_bounds(host.bounds, host.hidden_top);
    const size_t height = shown[2] - shown[0];
    const size_t first = (size_t)(shown[0] - host.bounds[0]) * width;
    if (first + width * height > host.indices.size()) {
      std::fprintf(stderr, "cocaine: integrated Classic window backing is smaller than its bounds\n");
      return false;
    }
    // Palette fades republish every frame, so convert the 256 colours once, not per pixel.
    const auto colors = palette_colors(host.color_table);
    NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:nil pixelsWide:(NSInteger)width pixelsHigh:(NSInteger)height
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
        colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:(NSInteger)(width * 4)
        bitsPerPixel:32];
    if (!bitmap.bitmapData) {
      std::fprintf(stderr, "cocaine: cannot allocate integrated Classic window image\n");
      return false;
    }
    uint8_t* rgba = bitmap.bitmapData;
    for (size_t i = 0; i < width * height; ++i)
      std::memcpy(rgba + i * 4, colors[host.indices[first + i]].data(), 4);
    NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(width, height)];
    [image addRepresentation:bitmap];
    host.view.image = image;
    [host.view setNeedsDisplay:YES];
    return true;
  }

  __strong NSApplication* application_ = nil;
  __strong NSString* bundle_directory_ = nil;
  __strong NSString* application_name_ = nil;
  __strong NSImage* old_icon_ = nil;
  __strong NSString* old_display_name_ = nil;
  __strong NSMenu* old_menu_ = nil;
  __strong NSMenu* native_menu_ = nil;
  __strong NSCursor* hidden_cursor_ = nil;
  __strong NSCursor* shape_cursor_ = nil;
  __strong CocaineClassicIntegratedTarget* target_ = nil;
  __strong NSTimer* idle_timer_ = nil;
  __strong NSWindow* drag_window_ = nil;
  __strong CocaineClassicIntegratedWindow* fullscreen_background_ = nil;
  __strong CocaineClassicIntegratedView* drag_view_ = nil;
  NSRect guest_area_ = NSZeroRect;
  std::map<uint32_t, GuestWindow> windows_;
  std::chrono::steady_clock::time_point next_event_pump_{};
  std::vector<FileBackground> file_background_;
  std::vector<__strong NSWindow*> file_background_windows_;
  std::map<uint32_t, std::array<int16_t, 4>> pending_geometry_;
  std::vector<uint32_t> window_order_;
  std::vector<ClassicIntegratedWindow> last_windows_;
  std::vector<ClassicIntegratedMenu> last_menus_;
  int pixel_scale_ = initial_pixel_scale();
  NSMenu* pixel_scale_menu_ = nil;
  NSMenu* guest_resolution_menu_ = nil;
  NSMenu* view_resolution_menu_ = nil;
  NSMenuItem* fit_item_ = nil;
  NSMenu* interpolation_menu_ = nil;
  ClassicInterpolation interpolation_ = initial_interpolation();
  std::array<uint16_t, 2> view_resolution_ = initial_view_resolution();
  NSString* settings_key_ = nil;
  std::array<uint16_t, 2> restart_resolution_{};
  std::deque<ClassicInputEvent> events_;
  std::array<bool, 128> pressed_keys_{};
  std::function<void()> idle_callback_;
  uint16_t screen_width_ = 640, screen_height_ = 480;
  int16_t mouse_h_ = 0, mouse_v_ = 0;
  uint16_t current_modifiers_ = 0;
  uint32_t menu_selection_ = 0;
  NSApplicationActivationPolicy old_activation_policy_ = NSApplicationActivationPolicyRegular;
  NSApplicationPresentationOptions saved_presentation_options_ = NSApplicationPresentationDefault;
  uint32_t fullscreen_window_ = 0;
  int16_t fullscreen_menu_rows_ = 0;
  bool fullscreen_ = false;
  bool menu_selection_available_ = false;
  bool close_requested_ = false;
  bool guest_disposing_ = false;
  bool mouse_button_down_ = false;
  bool idle_running_ = false;
  bool file_background_modal_ = false;
  bool applying_guest_geometry_ = false;
  bool display_name_changed_ = false;
  bool cursor_visible_ = true;
  bool cursor_inverse_warning_ = false;
  bool valid_ = false;
};

@implementation CocaineClassicIntegratedWindow
- (BOOL)canBecomeKeyWindow { return !self.auxiliary; }
- (BOOL)canBecomeMainWindow { return !self.auxiliary; }
@end

@implementation CocaineClassicFullscreenBackdrop
- (void)updateTrackingAreas {
  [super updateTrackingAreas];
  if (self.cursorTracking) [self removeTrackingArea:self.cursorTracking];
  self.cursorTracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
      options:NSTrackingInVisibleRect | NSTrackingActiveInActiveApp |
          NSTrackingCursorUpdate | NSTrackingMouseEnteredAndExited
      owner:self userInfo:nil];
  [self addTrackingArea:self.cursorTracking];
}
- (void)resetCursorRects {
  if (self.guestCursor) [self addCursorRect:self.bounds cursor:self.guestCursor];
}
- (void)refreshCursor {
  const NSPoint point = NSEvent.mouseLocation;
  if (NSApp.isActive && self.window.isVisible &&
      [NSWindow windowNumberAtPoint:point belowWindowWithWindowNumber:0] == self.window.windowNumber)
    [self.guestCursor set];
}
- (void)cursorUpdate:(NSEvent*)event { [self.guestCursor set]; }
- (void)mouseEntered:(NSEvent*)event { [self.guestCursor set]; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (void)mouseDown:(NSEvent*)event { [NSApp preventWindowOrdering]; }
- (void)rightMouseDown:(NSEvent*)event { [NSApp preventWindowOrdering]; }
- (void)otherMouseDown:(NSEvent*)event { [NSApp preventWindowOrdering]; }
- (void)mouseUp:(NSEvent*)event {}
- (void)rightMouseUp:(NSEvent*)event {}
- (void)otherMouseUp:(NSEvent*)event {}
- (void)mouseDragged:(NSEvent*)event {}
- (void)rightMouseDragged:(NSEvent*)event {}
- (void)otherMouseDragged:(NSEvent*)event {}
@end

@implementation CocaineClassicIntegratedView
- (instancetype)initWithFrame:(NSRect)frame {
  auto& renderer = classic_image_renderer();
  self = [super initWithFrame:frame device:renderer.device];
  if (self) {
    self.paused = YES;
    self.enableSetNeedsDisplay = YES;
    self.framebufferOnly = NO;
    self.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    self.colorspace = renderer.color_space;
    self.layer.opaque = NO;
    ((CAMetalLayer*)self.layer).maximumDrawableCount = 2;
    // Display-refresh backpressure must not block guest sound refills.
    ((CAMetalLayer*)self.layer).displaySyncEnabled = NO;
  }
  return self;
}
- (void)presentFrame {
  if (!self.image || NSIsEmptyRect(self.bounds)) return;
  id<CAMetalDrawable> drawable = self.currentDrawable;
  if (!drawable) {
    std::fprintf(stderr, "cocaine: cannot acquire Classic presentation drawable\n");
    return;
  }
  id<MTLCommandBuffer> buffer = [classic_image_renderer().queue commandBuffer];
  if (!buffer || ![self renderToTexture:drawable.texture commandBuffer:buffer]) {
    std::fprintf(stderr, "cocaine: cannot submit Classic presentation frame\n");
    return;
  }
  [buffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
    if (completed.error)
      std::fprintf(stderr, "cocaine: Classic GPU presentation failed: %s\n",
                   completed.error.localizedDescription.UTF8String);
  }];
  [buffer presentDrawable:drawable];
  [buffer commit];
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event {
  return !self.window.canBecomeKeyWindow || [super acceptsFirstMouse:event];
}
- (void)resetCursorRects {
  if (self.guestCursor) [self addCursorRect:self.bounds cursor:self.guestCursor];
}
- (CIImage*)filteredImageForSize:(NSSize)size {
  if (!std::isfinite(size.width) || !std::isfinite(size.height) ||
      size.width < 1 || size.height < 1) {
    std::fprintf(stderr, "cocaine: invalid Classic interpolation dimensions\n");
    return nil;
  }
  if (resampled_source_ == self.image && NSEqualSizes(size, resampled_size_) &&
      resampled_interpolation_ == self.interpolation)
    return resampled_image_;
  CGImageRef source = [self.image CGImageForProposedRect:nullptr context:nil hints:nil];
  if (!source) {
    std::fprintf(stderr, "cocaine: cannot read Classic image for interpolation\n");
    return nil;
  }
  const size_t width = CGImageGetWidth(source), height = CGImageGetHeight(source);
  const CGFloat sx = size.width / width, sy = size.height / height;
  CIImage* input = [[CIImage imageWithCGImage:source] imageByClampingToExtent];
  CIImage* image = nil;
  if (self.interpolation == ClassicInterpolation::Nearest ||
      self.interpolation == ClassicInterpolation::Bilinear) {
    input = self.interpolation == ClassicInterpolation::Nearest
        ? [input imageBySamplingNearest] : [input imageBySamplingLinear];
    image = [input imageByApplyingTransform:CGAffineTransformMakeScale(sx, sy)];
  } else {
    const bool lanczos = self.interpolation == ClassicInterpolation::Lanczos;
    CIFilter* filter = [CIFilter filterWithName:lanczos ? @"CILanczosScaleTransform"
                                                      : @"CIBicubicScaleTransform"];
    [filter setValue:input forKey:kCIInputImageKey];
    [filter setValue:@(sy) forKey:kCIInputScaleKey];
    [filter setValue:@(sx / sy) forKey:kCIInputAspectRatioKey];
    if (!lanczos) {
      const float b = self.interpolation == ClassicInterpolation::BSpline ? 1 :
                      self.interpolation == ClassicInterpolation::Mitchell ? 1.0f / 3 : 0;
      const float c = self.interpolation == ClassicInterpolation::CatmullRom ? 0.5f :
                      self.interpolation == ClassicInterpolation::Mitchell ? 1.0f / 3 : 0;
      [filter setValue:@(b) forKey:@"inputB"];
      [filter setValue:@(c) forKey:@"inputC"];
    }
    image = filter.outputImage;
  }
  if (!image) {
    std::fprintf(stderr, "cocaine: cannot create interpolated Classic image\n");
    return nil;
  }
  image = [image imageByCroppingToRect:CGRectMake(0, 0, size.width, size.height)];
  resampled_source_ = self.image;
  resampled_size_ = size;
  resampled_interpolation_ = self.interpolation;
  resampled_image_ = image;
  return image;
}
- (BOOL)renderToTexture:(id<MTLTexture>)texture commandBuffer:(id<MTLCommandBuffer>)buffer {
  CIImage* image = [self filteredImageForSize:NSMakeSize(texture.width, texture.height)];
  if (!image) return NO;
  CIRenderDestination* destination = [[CIRenderDestination alloc]
      initWithMTLTexture:texture commandBuffer:buffer];
  destination.flipped = YES;
  destination.alphaMode = CIRenderDestinationAlphaPremultiplied;
  destination.colorSpace = classic_image_renderer().color_space;
  NSError* error = nil;
  if (![classic_image_renderer().context startTaskToRender:image
      toDestination:destination error:&error]) {
    std::fprintf(stderr, "cocaine: cannot encode Classic presentation image: %s\n",
                 error.localizedDescription.UTF8String);
    return NO;
  }
  return YES;
}
- (void)drawRect:(NSRect)dirtyRect {
  [self presentFrame];
}
- (void)mouseDown:(NSEvent*)event {
  [self.window makeFirstResponder:self];
  if (self.owner) self.owner->mouseEvent(self.guestWindow, event, 1);
}
- (void)mouseUp:(NSEvent*)event {
  if (self.owner) self.owner->mouseEvent(self.guestWindow, event, 2);
}
- (void)mouseDragged:(NSEvent*)event {
  if (self.owner) self.owner->mouseEvent(self.guestWindow, event, 6);
}
- (void)mouseMoved:(NSEvent*)event {
  if (self.owner) self.owner->mouseEvent(self.guestWindow, event, 0);
}
- (void)keyDown:(NSEvent*)event {
  if (self.owner) self.owner->keyEvent(event, event.isARepeat ? 5 : 3);
}
- (void)keyUp:(NSEvent*)event {
  if (self.owner) self.owner->keyEvent(event, 4);
}
- (void)flagsChanged:(NSEvent*)event {
  if (self.owner) self.owner->modifierEvent(event);
}
@end

@implementation CocaineClassicDialogFrame
- (void)drawRect:(NSRect)dirtyRect {
  [super drawRect:dirtyRect];
  [NSColor.blackColor setFill];
  NSFrameRectWithWidth(self.bounds, self.frameWidth);
}
@end

@implementation CocaineClassicIntegratedTarget
- (void)selectAlertItem:(NSButton*)item {
  if (self.owner) self.owner->selectAlertItem((int16_t)item.tag);
}
- (void)selectMenuItem:(NSMenuItem*)item {
  if (self.owner) self.owner->selectMenuItem((uint32_t)item.tag);
}
- (void)selectPixelScale:(NSMenuItem*)item {
  if (self.owner) self.owner->selectPixelScale((int)item.tag);
}
- (void)selectResolution:(NSMenuItem*)item {
  if (self.owner) self.owner->selectResolution(item);
}
- (void)selectInterpolation:(NSMenuItem*)item {
  if (self.owner) self.owner->selectInterpolation(static_cast<ClassicInterpolation>(item.tag));
}
- (void)idleTick:(NSTimer*)timer {
  (void)timer;
  if (self.owner) self.owner->idleTick();
}
- (BOOL)windowShouldClose:(NSWindow*)window {
  return self.owner ? self.owner->windowShouldClose(window) : YES;
}
- (void)windowDidMove:(NSNotification*)notification {
  if (self.owner) self.owner->windowGeometryChanged(notification.object);
}
- (void)windowDidResize:(NSNotification*)notification {
  if (self.owner) self.owner->windowGeometryChanged(notification.object);
}
- (void)windowDidMiniaturize:(NSNotification*)notification {
  if (self.owner) self.owner->windowMiniaturizationChanged(notification.object, true);
}
- (void)windowDidDeminiaturize:(NSNotification*)notification {
  if (self.owner) self.owner->windowMiniaturizationChanged(notification.object, false);
}
@end

std::unique_ptr<ClassicIntegratedPresentation> create_classic_integrated_presentation(
    const std::string& application_path, int resource_fork,
    std::span<const ClassicResource> resources, std::string& error) {
  if (![NSThread isMainThread]) {
    error = "integrated Classic presentation must be created on the macOS main thread";
    return nullptr;
  }
  if (!ClassicIntegratedPresentationImpl::validate_options(error)) return nullptr;
  NSString* path = [[NSFileManager defaultManager]
      stringWithFileSystemRepresentation:application_path.c_str()
                                  length:application_path.size()];
  NSString* name = path.lastPathComponent;
  NSRange app = [path rangeOfString:@".app/"
                           options:NSBackwardsSearch | NSCaseInsensitiveSearch];
  if (app.location != NSNotFound)
    name = [[path substringToIndex:app.location + app.length - 1] lastPathComponent];
  if ([name.pathExtension.lowercaseString isEqualToString:@"app"])
    name = name.stringByDeletingPathExtension;
  if (!name.length) {
    error = "cannot determine integrated Classic application name";
    return nullptr;
  }
  NSString* icon_path = app.location != NSNotFound
      ? [path substringToIndex:app.location + app.length - 1] : path;
  NSImage* icon = classic_application_icon(path, resource_fork, resources);
  if (!icon && [[NSFileManager defaultManager] fileExistsAtPath:icon_path])
    icon = [[NSWorkspace sharedWorkspace] iconForFile:icon_path];
  auto result = std::make_unique<ClassicIntegratedPresentationImpl>(name, icon_path, icon);
  if (!result->valid()) {
    error = "cannot initialize AppKit for integrated Classic presentation";
    return nullptr;
  }
  std::fprintf(stderr,
               "cocaine: integrated Classic windows are constrained to the modeled single display\n");
  return result;
}
