#import <Cocoa/Cocoa.h>
#import <CoreImage/CoreImage.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <QuartzCore/CATransaction.h>
#import <objc/runtime.h>

#include "kernel/classic68k.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <unistd.h>

bool classic_native_file_dialog(ClassicFileDialog& dialog);

@interface NSView (ClassicTextureRenderingTest)
- (BOOL)renderToTexture:(id<MTLTexture>)texture commandBuffer:(id<MTLCommandBuffer>)buffer;
@end

namespace {
using Bytes = std::vector<uint8_t>;

int make_icon_fork(std::vector<ClassicResource>& resources, unsigned depth) {
  const std::string path = ".cocaine-icon-test-" + std::to_string(getpid());
  int fd = open(path.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  if (fd < 0) return -1;
  unlink(path.c_str());
  Bytes contents;
  auto append = [&](uint32_t type, uint16_t id, const Bytes& data) {
    resources.push_back({id, contents.size(), (uint32_t)data.size(), 0, type});
    contents.insert(contents.end(), data.begin(), data.end());
  };
  Bytes bundle(36);
  std::memcpy(bundle.data(), "TEST", 4);
  bundle[7] = 1;
  std::memcpy(bundle.data() + 8, "ICN#", 4);
  bundle[13] = 1;
  bundle[15] = 7; bundle[17] = 201;
  bundle[19] = 8; bundle[21] = 202;
  std::memcpy(bundle.data() + 22, "FREF", 4);
  bundle[27] = 1;
  bundle[31] = 200;
  bundle[33] = 1; bundle[35] = 203;
  append(0x424e444c, 1, bundle);
  append(0x46524546, 200, {'A', 'P', 'P', 'L', 0, 7, 0});
  append(0x46524546, 203, {'T', 'E', 'X', 'T', 0, 8, 0});
  Bytes mask(256);
  Bytes colors(depth == 8 ? 1024 : 512);
  for (size_t y = 0; y < 8; ++y) {
    for (size_t x = 0; x < 24; ++x) {
      size_t pixel = y * 32 + x;
      mask[128 + pixel / 8] |= 0x80 >> (pixel % 8);
      if (x < 8) mask[pixel / 8] |= 0x80 >> (pixel % 8);
      uint8_t index = x < 8 ? (depth == 8 ? 255 : 15) :
                      x < 16 ? 0 : (depth == 8 ? 35 : 3);
      if (depth == 8) colors[pixel] = index;
      else colors[pixel / 2] |= index << (x % 2 ? 0 : 4);
    }
  }
  append(0x49434e23, 201, mask);
  if (depth) append(depth == 8 ? 0x69636c38 : 0x69636c34, 201, colors);
  std::fill(mask.begin(), mask.begin() + 128, 0);
  std::fill(colors.begin(), colors.end(), 0);
  append(0x49434e23, 202, mask);
  if (depth) append(depth == 8 ? 0x69636c38 : 0x69636c34, 202, colors);
  if (write(fd, contents.data(), contents.size()) != (ssize_t)contents.size()) {
    close(fd);
    return -1;
  }
  return fd;
}

ClassicIntegratedMenu make_menu() {
  ClassicIntegratedMenu menu;
  menu.id = 7;
  menu.title = {'F', 'i', 'l', 'e'};
  menu.enabled = true;
  menu.items = {
      {{'D', 'i', 's', 'a', 'b', 'l', 'e', 'd'}, false, true, false, 0},
      {{'S', 'e', 'l', 'e', 'c', 't'}, true, false, false, 's'},
  };
  return menu;
}

NSWindow* titled_window(NSString* title) {
  NSWindow* match = nil;
  for (NSWindow* window in NSApplication.sharedApplication.windows)
    if ([window.title isEqualToString:title]) {
      if (window.isVisible) return window;
      match = window;
    }
  return match;
}

NSView* guest_content_view(NSWindow* window) {
  NSView* view = window.contentView;
  return [view respondsToSelector:@selector(image)] ? view : view.subviews.firstObject;
}

NSRect simulated_fullscreen_screen_frame;
NSRect fullscreen_screen_frame(id, SEL) { return simulated_fullscreen_screen_frame; }
NSPoint simulated_backdrop_mouse(id, SEL) { return NSMakePoint(10, 10); }
NSInteger simulated_backdrop_window;
NSInteger fullscreen_backdrop_hit(id, SEL, NSPoint, NSInteger) { return simulated_backdrop_window; }
BOOL fullscreen_backdrop_active(id, SEL) { return YES; }

bool test_fullscreen(ClassicIntegratedPresentation& presenter) {
  const auto original_options = NSApp.presentationOptions;
  ClassicIntegratedWindow guest;
  guest.guest_id = 0xf125;
  guest.title = {'F', 'u', 'l', 'l'};
  guest.bounds = {40, 40, 440, 600};
  guest.visible = true;
  guest.titled = true;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {})) return false;
  NSWindow* window = titled_window(@"Full");
  if (!window || !(window.styleMask & NSWindowStyleMaskTitled) ||
      NSApp.presentationOptions != original_options) {
    std::fprintf(stderr, "fullscreen: initial window or presentation options changed\n");
    return false;
  }
  const NSRect normal_frame = window.frame;
  if (!presenter.cursor_visible(false)) return false;
  guest.bounds = {0, 0, 480, 640};
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {})) return false;
  NSScreen* screen = NSScreen.mainScreen;
  const NSRect frame = screen.frame;
  const double scale = std::min(NSWidth(frame) / 640, NSHeight(frame) / 480);
  NSWindow* background = nil;
  for (NSWindow* candidate in NSApp.windows)
    if ([candidate.identifier isEqualToString:@"cocaine-classic-fullscreen-background"])
      background = candidate;
  const auto background_is_behind = [&] {
    if (!NSApp.isActive) return !background.isVisible;
    NSArray<NSNumber*>* order = [NSWindow windowNumbersWithOptions:0];
    const NSUInteger window_index = [order indexOfObject:@(window.windowNumber)];
    const NSUInteger background_index = [order indexOfObject:@(background.windowNumber)];
    return window_index != NSNotFound && background_index != NSNotFound &&
        window_index < background_index;
  };
  if ((window.styleMask & NSWindowStyleMaskTitled) ||
      !(NSApp.presentationOptions & NSApplicationPresentationHideDock) ||
      !(NSApp.presentationOptions & NSApplicationPresentationHideMenuBar) ||
      !background || !NSEqualRects(background.frame, frame) ||
      background.ignoresMouseEvents || background.canBecomeKeyWindow ||
      !background_is_behind() ||
      std::abs(NSWidth(window.frame) - 640 * scale) > 1 ||
      std::abs(NSHeight(window.frame) - 480 * scale) > 1 ||
      std::abs(NSMidX(window.frame) - NSMidX(frame)) > 1 ||
      std::abs(NSMidY(window.frame) - NSMidY(frame)) > 1) {
    std::fprintf(stderr, "fullscreen: frame %s, screen %s, style %lu, options %lu, "
                        "active %d, background visible %d, behind %d\n",
                 NSStringFromRect(window.frame).UTF8String, NSStringFromRect(frame).UTF8String,
                 (unsigned long)window.styleMask, (unsigned long)NSApp.presentationOptions,
                 NSApp.isActive, background.isVisible, background_is_behind());
    return false;
  }
  NSView* backdrop = background.contentView;
  NSCursor* hidden_cursor = [backdrop valueForKey:@"guestCursor"];
  NSBitmapImageRep* hidden_image =
      (NSBitmapImageRep*)hidden_cursor.image.representations.firstObject;
  if (!hidden_cursor || hidden_cursor != [window.contentView valueForKey:@"guestCursor"] ||
      ![hidden_image isKindOfClass:NSBitmapImageRep.class] || !hidden_image.bitmapData) {
    std::fprintf(stderr, "fullscreen: hidden cursor was not applied to the backdrop\n");
    return false;
  }
  for (NSInteger i = 0; i < hidden_image.bytesPerRow * hidden_image.pixelsHigh; ++i)
    if (hidden_image.bitmapData[i] != 0) return false;
  [backdrop updateTrackingAreas];
  bool tracks_cursor = false;
  for (NSTrackingArea* area in backdrop.trackingAreas)
    tracks_cursor |= (area.options & (NSTrackingActiveInActiveApp | NSTrackingCursorUpdate |
                                      NSTrackingMouseEnteredAndExited)) ==
        (NSTrackingActiveInActiveApp | NSTrackingCursorUpdate | NSTrackingMouseEnteredAndExited);
  [backdrop cursorUpdate:nil];
  if (!tracks_cursor || NSCursor.currentCursor != hidden_cursor ||
      !presenter.cursor_visible(true) ||
      [backdrop valueForKey:@"guestCursor"] != [window.contentView valueForKey:@"guestCursor"] ||
      [backdrop valueForKey:@"guestCursor"] == hidden_cursor) {
    std::fprintf(stderr, "fullscreen: backdrop did not track guest cursor visibility\n");
    return false;
  }
  Method mouse_location = class_getClassMethod(NSEvent.class, @selector(mouseLocation));
  Method hit_test = class_getClassMethod(NSWindow.class,
      @selector(windowNumberAtPoint:belowWindowWithWindowNumber:));
  Method active = class_getInstanceMethod(NSApp.class, @selector(isActive));
  Method visible = class_getInstanceMethod(background.class, @selector(isVisible));
  if (!mouse_location || !hit_test || !active || !visible) return false;
  simulated_backdrop_window = background.windowNumber;
  const IMP old_mouse = method_setImplementation(mouse_location, (IMP)simulated_backdrop_mouse);
  const IMP old_hit = method_setImplementation(hit_test, (IMP)fullscreen_backdrop_hit);
  const IMP old_active = method_setImplementation(active, (IMP)fullscreen_backdrop_active);
  const IMP old_visible = method_setImplementation(visible, (IMP)fullscreen_backdrop_active);
  const bool hide_succeeded = presenter.cursor_visible(false);
  const bool hidden_immediately = NSCursor.currentCursor == hidden_cursor;
  const bool show_succeeded = presenter.cursor_visible(true);
  const bool shown_immediately = NSCursor.currentCursor == [backdrop valueForKey:@"guestCursor"] &&
      NSCursor.currentCursor != hidden_cursor;
  method_setImplementation(visible, old_visible);
  method_setImplementation(active, old_active);
  method_setImplementation(hit_test, old_hit);
  method_setImplementation(mouse_location, old_mouse);
  if (!hide_succeeded || !hidden_immediately || !show_succeeded || !shown_immediately) {
    std::fprintf(stderr, "fullscreen: stationary backdrop cursor did not update\n");
    return false;
  }
  std::array<uint8_t, 68> custom_cursor{};
  custom_cursor[0] = 0x80;
  custom_cursor[32] = 0x80;
  if (!presenter.cursor_visible(false) || !presenter.set_cursor(custom_cursor) ||
      [backdrop valueForKey:@"guestCursor"] != hidden_cursor ||
      !presenter.cursor_visible(true) ||
      [backdrop valueForKey:@"guestCursor"] != [window.contentView valueForKey:@"guestCursor"] ||
      [backdrop valueForKey:@"guestCursor"] == NSCursor.arrowCursor ||
      !presenter.set_cursor({}) ||
      [backdrop valueForKey:@"guestCursor"] != NSCursor.arrowCursor) {
    std::fprintf(stderr, "fullscreen: backdrop lost the guest cursor shape\n");
    return false;
  }
  ClassicInputEvent backdrop_event;
  bool backdrop_found = false;
  constexpr uint32_t mouse_mask = (1u << 1) | (1u << 2);
  for (int i = 0; i < 10; ++i) {
    if (!presenter.input_event(mouse_mask, true, backdrop_event, backdrop_found)) return false;
    if (!backdrop_found) break;
    if (i == 9) return false;
  }
  NSWindow* key_before_backdrop = NSApp.keyWindow;
  for (NSEventType type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp,
                           NSEventTypeRightMouseDown, NSEventTypeRightMouseUp,
                           NSEventTypeOtherMouseDown, NSEventTypeOtherMouseUp}) {
    NSEvent* click = [NSEvent mouseEventWithType:type location:NSMakePoint(1, 1)
        modifierFlags:0 timestamp:0 windowNumber:background.windowNumber context:nil
        eventNumber:1 clickCount:1 pressure:1];
    if (click.window != background) return false;
    [NSApp sendEvent:click];
  }
  if (!presenter.input_event(mouse_mask, true, backdrop_event, backdrop_found) || backdrop_found ||
      NSApp.keyWindow != key_before_backdrop || !background_is_behind()) {
    std::fprintf(stderr, "fullscreen: backdrop click changed focus or reached the guest\n");
    return false;
  }
  Method screen_frame_method = class_getInstanceMethod(screen.class, @selector(frame));
  if (!screen_frame_method) return false;
  simulated_fullscreen_screen_frame = NSIntegralRect(
      NSInsetRect(frame, NSWidth(frame) / 10, NSHeight(frame) / 10));
  const IMP original_screen_frame = method_setImplementation(screen_frame_method,
                                                               (IMP)fullscreen_screen_frame);
  const bool resized = presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {});
  const NSRect resized_frame = window.frame;
  const NSRect resized_background = background.frame;
  method_setImplementation(screen_frame_method, original_screen_frame);
  const double resized_scale = std::min(NSWidth(simulated_fullscreen_screen_frame) / 640,
                                        NSHeight(simulated_fullscreen_screen_frame) / 480);
  if (!resized || !NSEqualRects(resized_background, simulated_fullscreen_screen_frame) ||
      std::abs(NSWidth(resized_frame) - 640 * resized_scale) > 1 ||
      std::abs(NSHeight(resized_frame) - 480 * resized_scale) > 1 ||
      std::abs(NSMidX(resized_frame) - NSMidX(simulated_fullscreen_screen_frame)) > 1 ||
      std::abs(NSMidY(resized_frame) - NSMidY(simulated_fullscreen_screen_frame)) > 1 ||
      !presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {})) {
    std::fprintf(stderr, "fullscreen: host screen change did not refit the guest\n");
    return false;
  }
  ClassicIntegratedGeometryRequest geometry;
  bool geometry_found = false;
  if (!presenter.take_geometry_request(geometry, geometry_found) || geometry_found) {
    std::fprintf(stderr, "fullscreen: unexpected geometry request for %x\n", geometry.guest_id);
    return false;
  }
  ClassicIntegratedWindow panel;
  panel.guest_id = 0xf126;
  panel.title = {'P', 'a', 'n', 'e', 'l'};
  panel.bounds = {100, 120, 200, 320};
  panel.visible = true;
  const std::array layered{panel, guest};
  if (!presenter.synchronize(640, 480, layered, {}, {}, {})) return false;
  NSWindow* panel_window = titled_window(@"Panel");
  NSView* panel_view = guest_content_view(panel_window);
  NSArray<NSNumber*>* layered_order = [NSWindow windowNumbersWithOptions:0];
  if (!panel_view ||
      std::abs(NSWidth(panel_view.bounds) - 200 * scale) > 1 ||
      std::abs(NSHeight(panel_view.bounds) - 100 * scale) > 1 ||
      [layered_order indexOfObject:@(panel_window.windowNumber)] >=
          [layered_order indexOfObject:@(window.windowNumber)] ||
      !background_is_behind()) {
    std::fprintf(stderr, "fullscreen: layered window geometry or order changed\n");
    return false;
  }
  NSEvent* panel_down = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
      location:[panel_view convertPoint:NSMakePoint(NSWidth(panel_view.bounds) / 2,
                                                     NSHeight(panel_view.bounds) / 2) toView:nil]
      modifierFlags:0 timestamp:0 windowNumber:panel_window.windowNumber context:nil
      eventNumber:1 clickCount:1 pressure:1];
  [panel_view mouseDown:panel_down];
  ClassicInputEvent panel_event;
  bool panel_found = false;
  if (!presenter.input_event(1u << 1, true, panel_event, panel_found) || !panel_found ||
      std::abs(panel_event.h - 220) > 1 || std::abs(panel_event.v - 150) > 1) {
    std::fprintf(stderr, "fullscreen: layered mouse mapped to %d,%d\n",
                 panel_event.h, panel_event.v);
    return false;
  }
  NSEvent* panel_up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
      location:panel_down.locationInWindow modifierFlags:0 timestamp:0
      windowNumber:panel_window.windowNumber context:nil eventNumber:2 clickCount:1 pressure:0];
  [panel_view mouseUp:panel_up];
  if (!presenter.input_event(1u << 2, true, panel_event, panel_found) || !panel_found ||
      !presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {})) {
    std::fprintf(stderr, "fullscreen: panel mouse-up or synchronization failed\n");
    return false;
  }
  guest.hidden_top = 20;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {}) ||
      (NSApp.presentationOptions & NSApplicationPresentationHideMenuBar) ||
      !(NSApp.presentationOptions & NSApplicationPresentationHideDock)) {
    std::fprintf(stderr, "fullscreen: visible menu options %lu\n",
                 (unsigned long)NSApp.presentationOptions);
    return false;
  }
  NSView* view = window.contentView;
  NSEvent* down = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
      location:[view convertPoint:NSMakePoint(NSWidth(view.bounds) / 4,
                                               NSHeight(view.bounds) / 2) toView:nil]
      modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil
      eventNumber:1 clickCount:1 pressure:1];
  [view mouseDown:down];
  ClassicInputEvent event;
  bool found = false;
  if (!presenter.input_event(1u << 1, true, event, found) || !found ||
      std::abs(event.h - 160) > 1 || std::abs(event.v - 250) > 1) {
    std::fprintf(stderr, "fullscreen: mouse mapped to %d,%d\n", event.h, event.v);
    return false;
  }
  guest.bounds = {40, 40, 440, 600};
  guest.hidden_top = 0;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {}) ||
      !(window.styleMask & NSWindowStyleMaskTitled) ||
      NSApp.presentationOptions != original_options ||
      background.isVisible ||
      std::abs(NSMinX(window.frame) - NSMinX(normal_frame)) > 1 ||
      std::abs(NSMinY(window.frame) - NSMinY(normal_frame)) > 1 ||
      std::abs(NSWidth(window.frame) - NSWidth(normal_frame)) > 1 ||
      std::abs(NSHeight(window.frame) - NSHeight(normal_frame)) > 1) {
    std::fprintf(stderr, "fullscreen: restored frame %s expected %s, style %lu, options %lu\n",
                 NSStringFromRect(window.frame).UTF8String, NSStringFromRect(normal_frame).UTF8String,
                 (unsigned long)window.styleMask, (unsigned long)NSApp.presentationOptions);
    return false;
  }
  guest.bounds = {0, 0, 480, 640};
  guest.dialog = true;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {}) ||
      NSApp.presentationOptions != original_options) {
    std::fprintf(stderr, "fullscreen: dialog entered fullscreen\n");
    return false;
  }
  guest.dialog = false;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {}) ||
      !background_is_behind()) {
    std::fprintf(stderr, "fullscreen: second entry failed\n");
    return false;
  }
  guest.visible = false;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {}) ||
      background.isVisible || NSApp.presentationOptions != original_options) {
    std::fprintf(stderr, "fullscreen: hiding window did not restore presentation\n");
    return false;
  }
  guest.visible = true;
  const bool shown = presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {});
  if (!shown || !background_is_behind()) {
    std::fprintf(stderr, "fullscreen: showing window failed: sync %d, active %d, "
                         "window %ld visible %d, background %ld visible %d, order %s, app order %s\n",
                 shown, NSApp.isActive, (long)window.windowNumber, window.isVisible,
                 (long)background.windowNumber, background.isVisible,
                 [NSWindow windowNumbersWithOptions:0].description.UTF8String,
                 NSApp.orderedWindows.description.UTF8String);
    return false;
  }
  return true;
}

bool test_standard_file_background(ClassicIntegratedPresentation& presenter) {
  ClassicIntegratedWindow guest;
  guest.guest_id = 0xf124;
  guest.title = {'S', 'c', 'r', 'e', 'e', 'n'};
  guest.bounds = {20, 0, 480, 640};
  guest.visible = true;
  guest.titled = false;
  guest.visible_content = {{20, 0, 480, 640}};
  Bytes pixels(640 * 480), table(8 + 256 * 8, 255);
  for (size_t y = 0; y < 480; ++y)
    for (size_t x = 0; x < 640; ++x)
      pixels[y * 640 + x] = y < 250 ? 42 : 43;
  table[8 + 42 * 8 + 2] = table[8 + 42 * 8 + 3] = 0;
  table[8 + 43 * 8 + 4] = table[8 + 43 * 8 + 5] = 0;
  auto backgrounds = [] {
    NSMutableArray<NSWindow*>* result = [NSMutableArray array];
    for (NSWindow* window in NSApp.windows)
      if (window.isVisible &&
          [window.identifier isEqualToString:@"cocaine-classic-file-background"])
        [result addObject:window];
    return result;
  };
  for (bool dispose : {false, true}) {
    guest.visible = true;
    if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, pixels, table) ||
        !presenter.set_standard_file_background(true) || backgrounds().count ||
        !presenter.set_standard_file_background(false)) return false;
    NSWindow* original = titled_window(@"Screen");
    if (!original || !original.isVisible) return false;
    const NSRect frame = original.frame;
    NSView* original_view = original.contentView;
    NSBitmapImageRep* expected =
        [original_view bitmapImageRepForCachingDisplayInRect:original_view.bounds];
    if (!expected) return false;
    [original_view cacheDisplayInRect:original_view.bounds toBitmapImageRep:expected];
    guest.visible = false;
    if (!(dispose ? presenter.synchronize(640, 480, {}, {}, pixels, table)
                  : presenter.synchronize(640, 480, std::span(&guest, 1), {}, pixels, table)) ||
        original.isVisible || backgrounds().count != 1 ||
        !presenter.set_standard_file_background(true)) return false;
    NSArray<NSWindow*>* shown = backgrounds();
    if (shown.count != 1 || !NSEqualRects(shown.firstObject.frame, frame) ||
        !shown.firstObject.ignoresMouseEvents || ![shown.firstObject.contentView
            isKindOfClass:NSImageView.class] || !((NSImageView*)shown.firstObject.contentView).image)
      return false;
    NSImage* image = ((NSImageView*)shown.firstObject.contentView).image;
    NSBitmapImageRep* actual = (NSBitmapImageRep*)image.representations.firstObject;
    if (![actual isKindOfClass:NSBitmapImageRep.class] ||
        actual.pixelsWide != expected.pixelsWide || actual.pixelsHigh != expected.pixelsHigh ||
        actual.bytesPerRow != expected.bytesPerRow ||
        std::memcmp(actual.bitmapData, expected.bitmapData,
                    expected.bytesPerRow * expected.pixelsHigh)) return false;
    __block bool observed = false;
    ClassicIntegratedPresentation* host = &presenter;
    NSTimer* timer = [NSTimer timerWithTimeInterval:0.5 repeats:NO block:^(NSTimer*) {
      NSWindow* panel = NSApp.modalWindow;
      NSArray<NSNumber*>* order = [NSWindow windowNumbersWithOptions:0];
      const NSUInteger panel_depth = [order indexOfObject:@(panel.windowNumber)];
      const NSUInteger background_depth = [order indexOfObject:@(shown.firstObject.windowNumber)];
      observed = host->finish_window_transition() &&
          [panel isKindOfClass:NSSavePanel.class] &&
          [panel isKindOfClass:NSOpenPanel.class] == !dispose && shown.firstObject.isVisible &&
          panel_depth != NSNotFound && background_depth != NSNotFound &&
          panel_depth < background_depth;
      if ([panel isKindOfClass:NSSavePanel.class]) [(NSSavePanel*)panel cancel:nil];
      else [NSApp stopModalWithCode:NSModalResponseCancel];
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
    ClassicFileDialog dialog;
    dialog.native = true;
    dialog.save = dispose;
    dialog.path = "/tmp";
    const bool success = classic_native_file_dialog(dialog);
    [timer invalidate];
    if (!presenter.set_standard_file_background(false) || !success || !observed ||
        dialog.selection != 0 || backgrounds().count || original.isVisible) return false;
  }
  guest.visible = true;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, pixels, table) ||
      !presenter.synchronize(640, 480, {}, {}, pixels, table) || backgrounds().count != 1 ||
      !presenter.synchronize(640, 480, std::span(&guest, 1), {}, pixels, table) ||
      backgrounds().count || !titled_window(@"Screen").isVisible ||
      !presenter.synchronize(640, 480, {}, {}, pixels, table) || backgrounds().count != 1 ||
      !presenter.finish_window_transition() ||
      backgrounds().count) return false;
  return presenter.set_standard_file_background(true) && !backgrounds().count &&
      presenter.set_standard_file_background(false);
}

bool test_dialog_frame(ClassicIntegratedPresentation& presenter) {
  ClassicIntegratedWindow dialog;
  dialog.guest_id = 0xf123;
  dialog.title = {'F', 'r', 'a', 'm', 'e'};
  dialog.bounds = {40, 30, 120, 210};
  dialog.visible = true;
  dialog.titled = false;
  dialog.dialog = true;
  dialog.resizable = false;
  dialog.visible_content = {{40, 30, 120, 210}};
  Bytes pixels(640 * 480), table(8 + 256 * 8, 255);
  if (!presenter.synchronize(640, 480, std::span(&dialog, 1), {}, pixels, table)) return false;
  NSWindow* native = titled_window(@"Frame");
  NSView* view = guest_content_view(native);
  NSView* frame = native.contentView;
  if (!native || !view || view == frame) return false;
  const CGFloat scale = NSWidth(view.frame) / 180;
  if (std::abs(NSHeight(view.frame) - 80 * scale) > 0.01 ||
      std::abs(NSMinX(view.frame) - scale) > 0.01 ||
      std::abs(NSMinY(view.frame) - scale) > 0.01 ||
      std::abs(NSWidth(frame.bounds) - 182 * scale) > 0.01 ||
      std::abs(NSHeight(frame.bounds) - 82 * scale) > 0.01) return false;
  NSBitmapImageRep* image = [frame bitmapImageRepForCachingDisplayInRect:frame.bounds];
  if (!image) return false;
  [frame cacheDisplayInRect:frame.bounds toBitmapImageRep:image];
  NSColor* border = [[image colorAtX:0 y:image.pixelsHigh / 2]
      colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
  NSImage* content_image = [view valueForKey:@"image"];
  NSBitmapImageRep* content_bitmap = nil;
  for (NSImageRep* rep in content_image.representations)
    if ([rep isKindOfClass:NSBitmapImageRep.class]) content_bitmap = (NSBitmapImageRep*)rep;
  NSColor* background = [[content_bitmap colorAtX:content_bitmap.pixelsWide / 2
                                                y:content_bitmap.pixelsHigh / 2]
      colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
  if (!border || !background ||
      border.redComponent > 0.01 || border.greenComponent > 0.01 || border.blueComponent > 0.01 ||
      background.redComponent < 0.99 || background.greenComponent < 0.99 ||
      background.blueComponent < 0.99) return false;

  NSEvent* down = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
      location:[view convertPoint:NSMakePoint(5 * scale, 7 * scale) toView:nil]
      modifierFlags:0 timestamp:0 windowNumber:native.windowNumber context:nil
      eventNumber:1 clickCount:1 pressure:1];
  [view mouseDown:down];
  ClassicInputEvent event;
  bool found = false;
  if (!presenter.input_event(1u << 1, true, event, found) || !found ||
      event.h != 35 || event.v != 47) return false;
  NSEvent* up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
      location:down.locationInWindow modifierFlags:0 timestamp:0
      windowNumber:native.windowNumber context:nil eventNumber:2 clickCount:1 pressure:0];
  [view mouseUp:up];
  if (!presenter.input_event(1u << 2, true, event, found) || !found) return false;
  ClassicIntegratedGeometryRequest geometry;
  if (!presenter.take_geometry_request(geometry, found) || found) return false;
  [native setFrame:NSOffsetRect(native.frame, 7 * scale, -9 * scale) display:YES];
  if (!presenter.take_geometry_request(geometry, found) || !found ||
      geometry.guest_id != dialog.guest_id ||
      geometry.bounds != std::array<int16_t, 4>{49, 37, 129, 217}) return false;
  dialog.bounds = geometry.bounds;
  if (!presenter.synchronize(640, 480, std::span(&dialog, 1), {}, pixels, table) ||
      !presenter.take_geometry_request(geometry, found) || found) return false;
  dialog.dialog = false;
  if (!presenter.synchronize(640, 480, std::span(&dialog, 1), {}, pixels, table) ||
      native.contentView != view || std::abs(NSWidth(view.frame) - 180 * scale) > 0.01)
    return false;
  return presenter.synchronize(640, 480, {}, {}, {}, {});
}

bool test_dialog_edit_text(ClassicIntegratedPresentation& presenter) {
  ClassicIntegratedWindow dialog;
  dialog.guest_id = 0xf124;
  dialog.title = {'E', 'd', 'i', 't'};
  dialog.bounds = {40, 30, 180, 230};
  dialog.visible = true;
  dialog.titled = false;
  dialog.dialog = true;
  dialog.resizable = false;
  if (!presenter.synchronize(640, 480, std::span(&dialog, 1), {}, {}, {})) return false;
  ClassicIntegratedAlertItem item{1, 16, true, {20, 30, 35, 41}, {'W'}};
  if (!presenter.draw_dialog(dialog.guest_id, std::span(&item, 1))) return false;
  NSWindow* window = titled_window(@"Edit");
  NSTextField* field = nil;
  for (NSView* view in guest_content_view(window).subviews)
    if ([view isKindOfClass:NSTextField.class] && view.tag == 1) field = (NSTextField*)view;
  if (!field) return false;
  const NSRect text_bounds = [field.cell titleRectForBounds:field.bounds];
  const NSSize text_size = field.attributedStringValue.size;
  if (NSWidth(text_bounds) < text_size.width || NSHeight(text_bounds) < text_size.height) {
    std::fprintf(stderr, "narrow Classic edit field clips its letter: text=%.2fx%.2f area=%.2fx%.2f "
                 "font=%.2f border=%d bezel=%d\n", text_size.width, text_size.height,
                 NSWidth(text_bounds), NSHeight(text_bounds), field.font.pointSize,
                 field.bordered, field.bezeled);
    return false;
  }
  if (![window makeFirstResponder:field]) return false;
  NSTextView* editor = (NSTextView*)field.currentEditor;
  if (!editor) return false;
  [editor.layoutManager ensureLayoutForTextContainer:editor.textContainer];
  NSRect glyphs = [editor.layoutManager boundingRectForGlyphRange:NSMakeRange(0, 1)
                                               inTextContainer:editor.textContainer];
  glyphs = NSOffsetRect(glyphs, editor.textContainerOrigin.x, editor.textContainerOrigin.y);
  if (!NSContainsRect(editor.visibleRect, glyphs)) {
    std::fprintf(stderr, "narrow Classic field editor clips its letter: glyphs=%s visible=%s\n",
                 NSStringFromRect(glyphs).UTF8String, NSStringFromRect(editor.visibleRect).UTF8String);
    return false;
  }
  return presenter.synchronize(640, 480, {}, {}, {}, {});
}

bool test_keyboard_input(ClassicIntegratedPresentation& presenter) {
  ClassicIntegratedWindow guest;
  guest.guest_id = 0xf300;
  guest.title = {'K', 'e', 'y', 'b', 'o', 'a', 'r', 'd'};
  guest.bounds = {120, 160, 360, 560};
  guest.visible = true;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {})) return false;
  NSWindow* window = titled_window(@"Keyboard");
  if (!window || !window.isKeyWindow) return false;
  auto key = [&](NSEventType type, unsigned short code, NSString* characters) {
    return [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0
        timestamp:0 windowNumber:window.windowNumber context:nil characters:characters
        charactersIgnoringModifiers:characters isARepeat:NO keyCode:code];
  };
  for (auto mapping : {std::pair<unsigned short, uint8_t>{0, 'a'},
                       {51, 0x08}, {117, 0x7f}}) {
    NSString* characters = mapping.first == 51 ? @"\x7f"
        : mapping.first == 117 ? @"\uf728" : @"a";
    for (NSEventType type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
      NSEvent* input = key(type, mapping.first, characters);
      if (mapping.first == 0)
        [NSApplication.sharedApplication sendEvent:input];
      else
        [NSApplication.sharedApplication postEvent:input atStart:NO];
      std::array<uint8_t, 16> keys{};
      const bool down = type == NSEventTypeKeyDown;
      std::array<uint8_t, 16> expected_keys{};
      if (down) expected_keys[mapping.first / 8] = uint8_t(1u << (mapping.first % 8));
      for (unsigned attempt = 0; attempt < 50; ++attempt) {
        if (!presenter.key_state(keys)) return false;
        if (keys == expected_keys) break;
        usleep(1000);
      }
      for (size_t byte = 0; byte < keys.size(); ++byte) {
        const uint8_t expected = down && byte == mapping.first / 8
            ? uint8_t(1u << (mapping.first % 8)) : 0;
        if (keys[byte] != expected) {
          std::fprintf(stderr, "native key state mismatch: code=%u byte=%zu got=%02x expected=%02x\n",
                       mapping.first, byte, keys[byte], expected);
          return false;
        }
      }
      ClassicInputEvent event;
      bool found = false;
      const uint16_t what = down ? 3 : 4;
      if (!presenter.input_event(1u << what, true, event, found) || !found ||
          event.what != what || event.message != ((uint32_t(mapping.first) << 8) | mapping.second)) {
        std::fprintf(stderr, "native key event missing or incorrectly translated: code=%u\n",
                     mapping.first);
        return false;
      }
    }
  }
  return presenter.synchronize(640, 480, {}, {}, {}, {});
}

bool test_event_polling(ClassicIntegratedPresentation& presenter) {
  __block unsigned entries = 0;
  CFRunLoopObserverRef observer = CFRunLoopObserverCreateWithHandler(
      kCFAllocatorDefault, kCFRunLoopEntry, true, 0,
      ^(CFRunLoopObserverRef, CFRunLoopActivity) { ++entries; });
  if (!observer) {
    std::fprintf(stderr, "cannot observe native Classic event polling\n");
    return false;
  }
  CFRunLoopAddObserver(CFRunLoopGetMain(), observer, kCFRunLoopDefaultMode);
  bool success = true;
  for (unsigned i = 0; i < 1000; ++i) {
    ClassicInputEvent event;
    bool found = false;
    if (!presenter.input_event(0, false, event, found) || !event.available) {
      success = false;
      break;
    }
  }
  CFRunLoopRemoveObserver(CFRunLoopGetMain(), observer, kCFRunLoopDefaultMode);
  CFRelease(observer);
  if (!success || entries >= 100) {
    std::fprintf(stderr, "Classic input polling reentered the native run loop %u times\n", entries);
    return false;
  }
  return true;
}

bool test_toolbar_focus(ClassicIntegratedPresentation& presenter) {
  ClassicIntegratedWindow document;
  document.guest_id = 0xf200;
  document.title = {'W', 'o', 'r', 'k', 's', 'p', 'a', 'c', 'e'};
  document.bounds = {120, 160, 360, 560};
  document.visible = true;
  if (!presenter.synchronize(640, 480, std::span(&document, 1), {}, {}, {})) return false;
  NSWindow* owner = titled_window(@"Workspace");
  if (!owner || !owner.isKeyWindow || !owner.isMainWindow) {
    std::fprintf(stderr, "toolbar document focus: window=%d key=%d main=%d active=%d\n",
                 owner != nil, owner.isKeyWindow, owner.isMainWindow, NSApp.isActive);
    return false;
  }
  ClassicIntegratedWindow toolbar;
  toolbar.guest_id = 0xf201;
  toolbar.title = {'T', 'o', 'o', 'l', 's'};
  toolbar.bounds = {24, 8, 90, 120};
  toolbar.visible = true;
  toolbar.titled = false;
  toolbar.resizable = false;
  std::array windows{toolbar, document};
  if (!presenter.synchronize(640, 480, windows, {}, {}, {})) return false;
  NSWindow* panel = titled_window(@"Tools");
  if (!panel || !panel.isVisible || panel.canBecomeKeyWindow || panel.canBecomeMainWindow ||
      !owner.isKeyWindow || !owner.isMainWindow ||
      panel.contentView.window != panel || panel.contentView.superview == owner.contentView)
    return false;
  const NSRect panel_frame = panel.frame;
  NSView* view = panel.contentView;
  const CGFloat scale = NSWidth(view.bounds) / 112;
  auto mouse = [&](NSEventType type, CGFloat x, CGFloat y) {
    NSEvent* event = [NSEvent mouseEventWithType:type
        location:[view convertPoint:NSMakePoint(x * scale, y * scale) toView:nil]
        modifierFlags:0 timestamp:0 windowNumber:panel.windowNumber context:nil
        eventNumber:1 clickCount:1 pressure:type == NSEventTypeLeftMouseUp ? 0 : 1];
    [NSApplication.sharedApplication sendEvent:event];
  };
  mouse(NSEventTypeLeftMouseDown, 10, 10);
  ClassicInputEvent event;
  bool found = false;
  if (!presenter.input_event(1u << 1, true, event, found) || !found ||
      event.h != 18 || event.v != 34 || (event.modifiers & 0x80)) return false;
  mouse(NSEventTypeLeftMouseDragged, 200, 220);
  if (!presenter.synchronize(640, 480, windows, {}, {}, {}) ||
      !presenter.input_event(0, false, event, found) || found ||
      event.h != 208 || event.v != 244 || (event.modifiers & 0x80) ||
      !owner.isKeyWindow || !owner.isMainWindow) return false;
  mouse(NSEventTypeLeftMouseUp, 200, 220);
  if (!presenter.input_event(1u << 2, true, event, found) || !found ||
      !(event.modifiers & 0x80) || !owner.isKeyWindow || !owner.isMainWindow) return false;
  ClassicIntegratedGeometryRequest geometry;
  if (!presenter.take_geometry_request(geometry, found) || found) return false;
  [owner setFrame:NSOffsetRect(owner.frame, 12 * scale, -9 * scale) display:YES];
  if (!presenter.take_geometry_request(geometry, found) || !found ||
      geometry.guest_id != document.guest_id ||
      geometry.bounds != std::array<int16_t, 4>{129, 172, 369, 572}) return false;
  windows[1].bounds = geometry.bounds;
  if (!presenter.synchronize(640, 480, windows, {}, {}, {}) ||
      !NSEqualRects(panel.frame, panel_frame)) return false;

  ClassicIntegratedWindow dialog = toolbar;
  dialog.guest_id = 0xf202;
  dialog.title = {'D', 'i', 'a', 'l', 'o', 'g'};
  dialog.dialog = true;
  dialog.bounds = {160, 200, 240, 380};
  const std::array modal{dialog, toolbar, windows[1]};
  if (!presenter.synchronize(640, 480, modal, {}, {}, {})) return false;
  NSWindow* native_dialog = titled_window(@"Dialog");
  if (!native_dialog || !native_dialog.canBecomeKeyWindow || !native_dialog.isKeyWindow)
    return false;
  if (!presenter.synchronize(640, 480, std::span(&toolbar, 1), {}, {}, {}) ||
      !panel.canBecomeKeyWindow) return false;
  return presenter.synchronize(640, 480, {}, {}, {}, {});
}

class NativeMenuRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  NativeMenuRuntimeBridge(ClassicIntegratedPresentation& host,
                          std::vector<ClassicIntegratedWindow> windows,
                          std::vector<ClassicIntegratedMenu> menus)
      : host_(host), windows_(std::move(windows)), menus_(std::move(menus)) {}

  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow>,
                   std::span<const ClassicIntegratedMenu>,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> color_table) override {
    return host_.synchronize(width, height, windows_, menus_, pixels, color_table);
  }
  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                   bool& found) override {
    if (!host_.input_event(mask, consume, event, found)) return false;
    if (found) delivered_events_.push_back(event);
    return true;
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    if (!host_.take_menu_selection(result, found)) return false;
    if (found) {
      selection_delivered_ = true;
      selection_result_ = result;
      selection_followed_events_ = delivered_events_.size() == 3 &&
          delivered_events_[0].what == 1 && !(delivered_events_[0].modifiers & 0x0080) &&
          delivered_events_[1].what == 2 && (delivered_events_[1].modifiers & 0x0080) &&
          delivered_events_[2].what == 2 && (delivered_events_[2].modifiers & 0x0080);
    }
    return true;
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest& request,
                             bool& found) override {
    return host_.take_geometry_request(request, found);
  }
  bool key_state(std::array<uint8_t, 16>& keys) override {
    return host_.key_state(keys);
  }
  bool take_close_request(bool& requested) override {
    return host_.take_close_request(requested);
  }
  void set_idle_callback(std::function<void()> callback) override {
    host_.set_idle_callback(std::move(callback));
  }

  bool selection_delivered() const { return selection_delivered_; }
  bool selection_followed_events() const { return selection_followed_events_; }
  uint32_t selection_result() const { return selection_result_; }

 private:
  ClassicIntegratedPresentation& host_;
  std::vector<ClassicIntegratedWindow> windows_;
  std::vector<ClassicIntegratedMenu> menus_;
  std::vector<ClassicInputEvent> delivered_events_;
  bool selection_delivered_ = false;
  bool selection_followed_events_ = false;
  uint32_t selection_result_ = 0;
};

int run_native_menu_guest(ClassicIntegratedPresentation& integrated) {
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&guest](uint16_t word) { guest.push_back(word); };
  auto check_word = [&](uint16_t address, uint16_t expected) {
    emit(0x3038); emit(address);
    emit(0x0c40); emit(expected);
    emit(0x6702); emit(0xafff);
  };
  auto event_result = [&] {
    emit(0x101f); emit(0x0c00); emit(1); emit(0x6702); emit(0xafff);
  };
  auto wait_next_event = [&](uint16_t destination, uint16_t mask) {
    emit(0x558f); emit(0x3f3c); emit(mask);
    emit(0x2f3c); emit(0); emit(destination);
    emit(0x2f3c); emit(0); emit(0);
    emit(0x2f3c); emit(0); emit(0);
    emit(0xa860);
    event_result();
  };
  auto get_next_event = [&](uint16_t destination, uint16_t mask) {
    emit(0x558f); emit(0x3f3c); emit(mask);
    emit(0x2f3c); emit(0); emit(destination);
    emit(0xa970);
    event_result();
  };
  auto event_avail = [&](uint16_t destination, uint16_t mask) {
    emit(0x558f); emit(0x3f3c); emit(mask);
    emit(0x2f3c); emit(0); emit(destination);
    emit(0xa971);
    event_result();
  };
  emit(0x31fc); emit(200); emit(0x0830);
  emit(0x31fc); emit(300); emit(0x0832);
  wait_next_event(0x4800, 1u << 1);
  check_word(0x4800, 1);
  check_word(0x480e, 0);
  check_word(0x0830, 0);
  emit(0x4267);
  emit(0x3f38); emit(0x480c);
  emit(0x3f38); emit(0x480a);
  emit(0x2f3c); emit(0); emit(0x4840);
  emit(0xa92c);
  emit(0x301f); emit(0x0c40); emit(1); emit(0x6702); emit(0xafff);
  check_word(0x4840, 0);
  check_word(0x4842, 0);
  event_avail(0x4820, 1u << 2);
  check_word(0x4820, 2);
  check_word(0x482e, 0x0080);
  get_next_event(0x4848, 1u << 2);
  check_word(0x4848, 2);
  check_word(0x4856, 0x0080);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x3f3c); emit(0);
  emit(0x3f3c); emit(0);
  emit(0xa93d);
  emit(0x201f); emit(0x0c80); emit(0x0007); emit(0x0002);
  emit(0x6702); emit(0xafff);
  check_word(0x0a26, 7);
  emit(0xa9f4);
  Bytes zero(32);
  auto put16 = [](Bytes& bytes, size_t offset, uint16_t value) {
    bytes[offset] = (uint8_t)(value >> 8);
    bytes[offset + 1] = (uint8_t)value;
  };
  auto put32 = [&](Bytes& bytes, size_t offset, uint32_t value) {
    put16(bytes, offset, (uint16_t)(value >> 16));
    put16(bytes, offset + 2, (uint16_t)value);
  };
  put32(zero, 0, 128); put32(zero, 4, 32); put32(zero, 8, 16); put32(zero, 12, 32);
  put16(zero, 18, 0x3f3c); put16(zero, 20, 1); put16(zero, 22, 0xa9f0);
  put16(zero, 26, 0x3f3c); put16(zero, 28, 2); put16(zero, 30, 0xa9f0);
  Bytes first(guest.size() * 2);
  for (size_t i = 0; i < guest.size(); ++i) put16(first, i * 2, guest[i]);
  const Bytes second{0, 8, 0, 1, 0x72, 0x2a, 0x4e, 0x75};
  const std::string path = ".classic-integrated-menu-" + std::to_string(getpid());
  const int fork = open(path.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  if (fork < 0) return 126;
  unlink(path.c_str());
  const std::array<const Bytes*, 3> resources_data{&zero, &first, &second};
  std::vector<ClassicResource> resources;
  uint64_t offset = 0;
  for (uint16_t id = 0; id < resources_data.size(); ++id) {
    const Bytes& bytes = *resources_data[id];
    resources.push_back({id, offset, (uint32_t)bytes.size()});
    if (write(fork, bytes.data(), bytes.size()) != (ssize_t)bytes.size()) {
      close(fork);
      return 126;
    }
    offset += bytes.size();
  }
  const int result = run_classic68k(fork, resources, 1000, false, nullptr, nullptr,
                                    {}, &integrated);
  close(fork);
  return result;
}

class TestQuickDraw : public ClassicQuickDraw {
 public:
  bool set_fullscreen(bool) override { return true; }
  bool alert_sound() override { ++alert_sounds_; return alert_sound_available_; }
  unsigned alert_sounds() const { return alert_sounds_; }
  void set_alert_sound_available(bool available) { alert_sound_available_ = available; }
  bool initialize(std::vector<uint8_t>& table, std::vector<uint8_t>& pixels) override {
    table.assign(8 + 256 * 8, 0);
    table[7] = 255;
    pixels.assign(640 * 480, 0);
    for (int y = 0; y < 480; ++y)
      for (int x = 0; x < 640; ++x)
        pixels[(size_t)y * 640 + x] = (uint8_t)((x * 3 + y * 17 + x * y) % 251 + 1);
    return true;
  }
  bool color_to_index(const std::array<uint16_t, 3>&, uint32_t& index) override {
    index = 0; return true;
  }
  bool index_to_color(uint32_t, std::array<uint16_t, 3>& color) override {
    color = {}; return true;
  }
  bool invert_color(std::array<uint16_t, 3>& color) override {
    for (auto& component : color) component = 65535 - component;
    return true;
  }
  bool real_color(const std::array<uint16_t, 3>&, bool& real) override {
    real = true; return true;
  }
  bool set_entries(int16_t, std::span<const uint8_t>, std::vector<uint8_t>&) override {
    return true;
  }
  bool color_table_seed(uint32_t& seed) override { seed = 0; return true; }
  bool quickdraw_error(int16_t& error) override { error = 0; return true; }
  bool rebuild_device_inverse_table(std::span<const uint8_t>) override { return true; }
  bool make_inverse_table(std::span<const uint8_t>, int16_t, std::vector<uint8_t>&) override {
    return false;
  }
  bool set_pixel(int16_t, int16_t, const std::array<uint16_t, 3>&,
                 uint8_t& index) override { index = 0; return true; }
  bool get_pixel(int16_t, int16_t, uint8_t, std::array<uint16_t, 3>& color) override {
    color = {}; return true;
  }
  bool highlight_color(std::array<uint16_t, 3>& color) override {
    color = {}; return true;
  }
  bool system_color_table(int16_t, std::vector<uint8_t>& table, bool& found) override {
    table.clear(); found = false; return true;
  }
  struct SystemResource {
    uint32_t type;
    int16_t id;
    Bytes bytes;
  };
  std::vector<SystemResource> system_resources;
  std::vector<std::pair<uint32_t, int16_t>> system_resource_requests;
  bool system_resource(uint32_t type, int16_t id, Bytes& bytes, bool& found) override {
    system_resource_requests.emplace_back(type, id);
    const auto resource = std::find_if(system_resources.begin(), system_resources.end(),
        [type, id](const auto& entry) { return entry.type == type && entry.id == id; });
    found = resource != system_resources.end();
    bytes = found ? resource->bytes : Bytes{};
    return true;
  }
  bool system_cursor(int16_t, std::array<uint8_t, 68>&, bool& found) override {
    found = false; return true;
  }
  bool system_color_cursor(int16_t, std::vector<uint8_t>&, bool& found) override { found = false; return true; }
  bool cursor_visible(bool) override { return true; }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    event = {}; found = false; return true;
  }
  bool key_state(std::array<uint8_t, 16>& keys, bool& available) override {
    keys = {}; available = false; return true;
  }
  bool select_surface(uint16_t, uint16_t, uint16_t, std::span<const uint8_t>,
                      bool screen) override {
    screen_surface_ = screen;
    if (!screen && pending_screen_copy_) {
      restored_after_screen_copy_ = true;
      pending_screen_copy_ = false;
    }
    return true;
  }
  bool set_origin(int16_t h, int16_t v) override {
    origin_h_ = h;
    origin_v_ = v;
    return true;
  }
  bool open_region() override { return true; }
  bool close_region(std::vector<uint8_t>& region) override { region.clear(); return true; }
  bool present(std::span<const uint8_t>, std::span<const uint8_t>, bool) override {
    return true;
  }
  bool draw_line(const std::array<int16_t, 2>&, const std::array<int16_t, 2>& to,
                 const ClassicClip& clip, int16_t, int16_t, int16_t, bool,
                 const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                 const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                 std::span<uint8_t> pixels) override {
    const int h = to[1], v = to[0];
    const int screen_h = h - origin_h_, screen_v = v - origin_v_;
    const bool visible = std::any_of(clip.begin(), clip.end(),
        [screen_h, screen_v](const auto& rect) {
          return screen_v >= rect[0] && screen_v < rect[2] &&
                 screen_h >= rect[1] && screen_h < rect[3];
        });
    last_draw_origin_ = {origin_h_, origin_v_};
    last_draw_global_ = {(int16_t)screen_h, (int16_t)screen_v};
    line_drawn_ = visible && screen_h >= 0 && screen_h < 640 &&
        screen_v >= 0 && screen_v < 480 && pixels.size() == 640 * 480;
    if (line_drawn_) {
      pixels[(size_t)screen_v * 640 + screen_h] = 0xd5;
      drawn_pixel_value_ = pixels[(size_t)screen_v * 640 + screen_h];
    }
    return true;
  }
  bool draw_shape(ClassicShape, ClassicRectOperation operation, const std::array<int16_t, 4>&,
                  const std::array<int16_t, 2>&, const ClassicClip&, int16_t, int16_t,
                  int16_t, bool, const std::array<uint16_t, 3>&,
                  const std::array<uint16_t, 3>& background, const std::array<uint8_t, 8>&,
                  const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                  std::span<uint8_t>) override {
    if (operation == ClassicRectOperation::Erase) erased_backgrounds.push_back(background);
    return true;
  }
  bool draw_styled_text(const ClassicTextStyle& style, std::span<const uint8_t> text,
      std::span<const uint8_t> scrap, const std::array<int16_t, 4>&,
      const std::array<int16_t, 4>&, int16_t, const ClassicClip&,
      const std::array<uint16_t, 3>& foreground, const std::array<uint16_t, 3>& background,
      std::span<uint8_t>) override {
    ++styled_draws;
    styled_text.assign(text.begin(), text.end());
    styled_scrap.assign(scrap.begin(), scrap.end());
    drawn_style = style;
    styled_foreground = foreground;
    styled_background = background;
    return true;
  }
  unsigned styled_draws = 0;
  ClassicTextStyle drawn_style{};
  Bytes styled_text, styled_scrap, requested_font;
  std::array<uint16_t, 3> styled_foreground{}, styled_background{};
  std::vector<std::array<uint16_t, 3>> erased_backgrounds;
  bool paint_region(const ClassicClip&, const ClassicClip&, int16_t, int16_t, int16_t,
                    bool, const std::array<uint16_t, 3>&,
                    const std::array<uint16_t, 3>&, const std::array<uint8_t, 8>&,
                    const std::array<uint8_t, 8>&, std::span<uint8_t>) override {
    return true;
  }
  bool copy_bitmap(std::span<const uint8_t> source, uint16_t source_row_bytes,
                   ClassicBitmapFormat format, uint16_t depth, int16_t mode,
                   std::span<const uint8_t>, const std::array<int16_t, 4>& bounds,
                   const std::array<int16_t, 4>& source_rect,
                   const std::array<int16_t, 4>& destination_rect,
                   const ClassicClip& clip, const std::array<uint16_t, 3>&,
                   const std::array<uint16_t, 3>&, std::span<uint8_t> pixels) override {
    if (format == ClassicBitmapFormat::Monochrome && source_row_bytes == 4 &&
        bounds == std::array<int16_t, 4>{0, 0, 32, 32}) {
      if (destination_rect == std::array<int16_t, 4>{10, 20, 42, 52}) {
        standard_alert_icon_drawn_ = depth == 1 && mode == 0 && source.size() == 128 &&
            source[0] == 0x80 && source[127] == 0x01 && source_rect == bounds && !clip.empty();
        return standard_alert_icon_drawn_;
      }
      alert_icon_drawn_ = depth == 1 && mode == 0 && source.size() == 128 &&
          source[0] == 0x80 && source[127] == 0x01 && source_rect == bounds &&
          destination_rect == std::array<int16_t, 4>{2, 2, 30, 30} && !clip.empty();
      return alert_icon_drawn_;
    }
    if (format == ClassicBitmapFormat::Indexed && source_row_bytes == 1 &&
        bounds == std::array<int16_t, 4>{0, 0, 2, 2} &&
        destination_rect == std::array<int16_t, 4>{2, 2, 30, 30}) {
      alert_color_icon_drawn_ = depth == 1 && mode == 0 && source.size() == 2 &&
          source[0] == 0x80 && source[1] == 0x40 && source_rect == bounds && !clip.empty();
      return alert_color_icon_drawn_;
    }
    if (format == ClassicBitmapFormat::Indexed && depth == 1 && source_row_bytes == 1 &&
        bounds == std::array<int16_t, 4>{0, 0, 2, 2}) {
      icon_drawn_ = source.size() == 2 && source[0] == 0x80 && source[1] == 0x40 &&
          source_rect == bounds && destination_rect == std::array<int16_t, 4>{40, 40, 44, 44} &&
          clip == ClassicClip{{40, 40, 42, 42}, {42, 42, 44, 44}};
      return icon_drawn_;
    }
    if (format != ClassicBitmapFormat::Monochrome || depth != 1 ||
        bounds[0] != 0 || bounds[1] != 0 || bounds[2] != 480 || bounds[3] != 640 ||
        source.size() < (size_t)source_row_bytes * 480 || pixels.size() != 640 * 480)
      return false;
    ++screen_copy_count_;
    restored_after_screen_copy_ = false;
    pending_screen_copy_ = true;
    for (const auto& rect : clip)
      for (int y = std::max<int>(0, rect[0]); y < std::min<int>(480, rect[2]); ++y)
        for (int x = std::max<int>(0, rect[1]); x < std::min<int>(640, rect[3]); ++x) {
          const uint8_t byte = source[(size_t)y * source_row_bytes + x / 8];
          const uint8_t bit = (byte >> (7 - (x & 7))) & 1;
          pixels[(size_t)y * 640 + x] = bit ? 0 : 255;
        }
    return true;
  }
  bool draw_picture(std::span<const uint8_t>, const std::array<int16_t, 4>&,
                    const ClassicClip&, std::span<uint8_t>) override {
    ++pictures_drawn_;
    return true;
  }
  bool font_number(std::span<const uint8_t> name, int16_t& number) override {
    requested_font.assign(name.begin(), name.end());
    number = 0; return true;
  }
  bool real_font(int16_t, int16_t, bool& available) override {
    available = false; return true;
  }
  bool font_info(const ClassicTextStyle&, std::array<int16_t, 4>& info) override {
    info = {}; return true;
  }
  bool string_width(const ClassicTextStyle&, std::span<const uint8_t>,
                    int16_t& width) override { width = 0; return true; }
  bool draw_string(const ClassicTextStyle&, std::span<const uint8_t>,
                   std::array<int16_t, 2>& point, const ClassicClip& clip,
                   const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                   std::span<uint8_t>) override {
    const int x = point[1] - origin_h_, y = point[0] - origin_v_;
    text_visible_ = std::any_of(clip.begin(), clip.end(), [x, y](const auto& rect) {
      return y >= rect[0] && y < rect[2] && x >= rect[1] && x < rect[3];
    });
    return true;
  }
  bool line_drawn() const { return line_drawn_; }
  std::array<int16_t, 2> last_draw_origin() const { return last_draw_origin_; }
  std::array<int16_t, 2> last_draw_global() const { return last_draw_global_; }
  uint8_t drawn_pixel_value() const { return drawn_pixel_value_; }
  bool screen_surface_selected() const { return screen_surface_; }
  size_t screen_copy_count() const { return screen_copy_count_; }
  bool restored_after_screen_copy() const { return restored_after_screen_copy_; }
  bool icon_drawn() const { return icon_drawn_; }
  bool alert_icon_drawn() const { return alert_icon_drawn_; }
  bool standard_alert_icon_drawn() const { return standard_alert_icon_drawn_; }
  bool alert_color_icon_drawn() const { return alert_color_icon_drawn_; }
  bool text_visible() const { return text_visible_; }
  unsigned pictures_drawn() const { return pictures_drawn_; }

 private:
  unsigned alert_sounds_ = 0;
  bool alert_sound_available_ = true;
  int16_t origin_h_ = 0, origin_v_ = 0;
  bool screen_surface_ = true;
  bool icon_drawn_ = false;
  bool alert_icon_drawn_ = false, alert_color_icon_drawn_ = false;
  bool standard_alert_icon_drawn_ = false;
  bool text_visible_ = false;
  unsigned pictures_drawn_ = 0;
  bool pending_screen_copy_ = false;
  bool restored_after_screen_copy_ = false;
  size_t screen_copy_count_ = 0;
  bool line_drawn_ = false;
  uint8_t drawn_pixel_value_ = 0;
  std::array<int16_t, 2> last_draw_origin_{};
  std::array<int16_t, 2> last_draw_global_{};
};

class PaletteQuickDraw final : public TestQuickDraw {
 public:
  bool initialize(std::vector<uint8_t>& table, std::vector<uint8_t>& pixels) override {
    if (!TestQuickDraw::initialize(table, pixels)) return false;
    table_ = table;
    return true;
  }
  bool set_entries(int16_t, std::span<const uint8_t> entries,
                   std::vector<uint8_t>& table) override {
    if (entries.size() % 8) return false;
    for (size_t i = 0; i < entries.size(); i += 8) {
      const unsigned index = (unsigned(entries[i]) << 8) | entries[i + 1];
      if (index >= 256) return false;
      std::copy_n(entries.begin() + i + 2, 6, table_.begin() + 10 + index * 8);
    }
    table = table_;
    return true;
  }

 private:
  std::vector<uint8_t> table_;
};

class NativeGeometryRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  explicit NativeGeometryRuntimeBridge(ClassicIntegratedPresentation& host)
      : host_(host) {}

  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> color_table) override {
    if (!host_.synchronize(width, height, windows, menus, pixels, color_table)) return false;
    for (const auto& guest : windows) {
      if (!guest.visible || guest.title != std::vector<uint8_t>(
              {'G', 'e', 'o', 'm', 'e', 't', 'r', 'y'})) continue;
      NSWindow* window = titled_window(@"Geometry");
      if (!window) return false;
      if (resize_requested_) {
        if (geometry_delivered_ && guest.bounds != original_bounds_) {
          const size_t x = (size_t)guest.bounds[1] + 12;
          const size_t y = (size_t)guest.bounds[0] + 12;
          if (x >= width || y >= height || pixels.size() != (size_t)width * height)
            return false;
          moved_content_preserved_ = pixels[y * width + x] == original_content_pixel_;
        }
        continue;
      }
      const size_t old_x = (size_t)guest.bounds[1] + 12;
      const size_t old_y = (size_t)guest.bounds[0] + 12;
      if (old_x >= width || old_y >= height ||
          pixels.size() != (size_t)width * height) return false;
      original_bounds_ = guest.bounds;
      original_content_pixel_ = pixels[old_y * width + old_x];
      [window setFrame:NSOffsetRect(window.frame, 8, -7) display:YES];
      NSRect content = [NSWindow contentRectForFrameRect:window.frame
                                               styleMask:window.styleMask];
      content.size.width += 20;
      content.size.height += 15;
      resize_requested_ = true;
      [window setFrame:[NSWindow frameRectForContentRect:content
                                                styleMask:window.styleMask]
               display:YES];
    }
    return true;
  }
  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                   bool& found) override {
    return host_.input_event(mask, consume, event, found);
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    return host_.take_menu_selection(result, found);
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest& request,
                             bool& found) override {
    if (!host_.take_geometry_request(request, found)) return false;
    if (found) {
      geometry_delivered_ = true;
      delivered_bounds_ = request.bounds;
    }
    return true;
  }
  bool key_state(std::array<uint8_t, 16>& keys) override {
    return host_.key_state(keys);
  }
  bool take_close_request(bool& requested) override {
    return host_.take_close_request(requested);
  }
  void set_idle_callback(std::function<void()> callback) override {
    host_.set_idle_callback(std::move(callback));
  }
  bool geometry_delivered() const { return geometry_delivered_; }
  bool resize_requested() const { return resize_requested_; }
  bool moved_content_preserved() const { return moved_content_preserved_; }
  std::array<int16_t, 4> original_bounds() const { return original_bounds_; }
  std::array<int16_t, 4> delivered_bounds() const { return delivered_bounds_; }

 private:
  ClassicIntegratedPresentation& host_;
  bool resize_requested_ = false;
  bool geometry_delivered_ = false;
  bool moved_content_preserved_ = false;
  uint8_t original_content_pixel_ = 0;
  std::array<int16_t, 4> original_bounds_{};
  std::array<int16_t, 4> delivered_bounds_{};
};

struct GuestResource {
  uint32_t type;
  uint16_t id;
  Bytes data;
};

int run_native_window_code(std::vector<uint16_t> guest, const char* title,
                           ClassicQuickDraw& quickdraw,
                           ClassicIntegratedPresentation& integrated,
                           int16_t procedure = 0, const Bytes& icon = {},
                           const std::vector<GuestResource>& extra = {}) {
  auto put16 = [](Bytes& bytes, size_t offset, uint16_t value) {
    bytes[offset] = (uint8_t)(value >> 8);
    bytes[offset + 1] = (uint8_t)value;
  };
  auto put32 = [&](Bytes& bytes, size_t offset, uint32_t value) {
    put16(bytes, offset, (uint16_t)(value >> 16));
    put16(bytes, offset + 2, (uint16_t)value);
  };
  Bytes zero(32);
  put32(zero, 0, 128); put32(zero, 4, 32); put32(zero, 8, 16); put32(zero, 12, 32);
  put16(zero, 18, 0x3f3c); put16(zero, 20, 1); put16(zero, 22, 0xa9f0);
  put16(zero, 26, 0x3f3c); put16(zero, 28, 2); put16(zero, 30, 0xa9f0);
  Bytes first(guest.size() * 2);
  for (size_t i = 0; i < guest.size(); ++i) put16(first, i * 2, guest[i]);
  const Bytes second{0, 8, 0, 1, 0x72, 0x2a, 0x4e, 0x75};
  Bytes wind(std::max<size_t>(27, 19 + strlen(title)));
  put16(wind, 0, 40); put16(wind, 2, 50); put16(wind, 4, 140); put16(wind, 6, 200);
  put16(wind, 8, (uint16_t)procedure);
  wind[10] = 1;
  wind[12] = 1;
  wind[18] = (uint8_t)strlen(title);
  std::copy_n(title, wind[18], wind.begin() + 19);
  const std::string path = ".classic-integrated-window-" + std::to_string(getpid());
  const int fork = open(path.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  if (fork < 0) return 126;
  unlink(path.c_str());
  const std::array<const Bytes*, 4> resource_data{&zero, &first, &second, &wind};
  std::vector<ClassicResource> resources;
  uint64_t offset = 0;
  for (size_t i = 0; i < resource_data.size(); ++i) {
    const Bytes& bytes = *resource_data[i];
    resources.push_back({(uint16_t)(i == 3 ? 100 : i), offset,
                         (uint32_t)bytes.size(), 0,
                         i == 3 ? 0x57494e44u : 0x434f4445u});
    if (write(fork, bytes.data(), bytes.size()) != (ssize_t)bytes.size()) {
      close(fork);
      return 126;
    }
    offset += bytes.size();
  }
  if (!icon.empty()) {
    resources.push_back({128, offset, (uint32_t)icon.size(), 0, 0x6369636e});
    if (write(fork, icon.data(), icon.size()) != (ssize_t)icon.size()) {
      close(fork);
      return 126;
    }
    offset += icon.size();
  }
  for (const auto& entry : extra) {
    resources.push_back({entry.id, offset, (uint32_t)entry.data.size(), 0, entry.type});
    if (write(fork, entry.data.data(), entry.data.size()) != (ssize_t)entry.data.size()) {
      close(fork);
      return 126;
    }
    offset += entry.data.size();
  }
  const int result = run_classic68k(fork, resources, 1000000, false, &quickdraw, nullptr,
                                    {}, &integrated);
  close(fork);
  return result;
}

class DragRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  DragRuntimeBridge(ClassicIntegratedPresentation& host, bool interrupted)
      : host_(host), interrupted_(interrupted) {}
  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> table) override {
    return host_.synchronize(width, height, windows, menus, pixels, table);
  }
  bool set_drag_outline(std::span<const ClassicIntegratedRect> rects,
                        const std::array<uint8_t, 8>& pattern) override {
    if (!host_.set_drag_outline(rects, pattern)) return false;
    outlines.emplace_back(rects.begin(), rects.end());
    patterns.push_back(pattern);
    return true;
  }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    found = false;
    event = {};
    if (interrupted_ && samples_ > 0) return true;
    event.available = true;
    event.h = samples_ == 0 ? 40 : 60;
    event.v = samples_ == 0 ? 30 : 50;
    event.modifiers = samples_ >= 2 ? 0x0080 : 0;
    ++samples_;
    return true;
  }
  bool take_menu_selection(uint32_t&, bool& found) override { found = false; return true; }
  bool take_geometry_request(ClassicIntegratedGeometryRequest& request, bool& found) override {
    return host_.take_geometry_request(request, found);
  }
  bool key_state(std::array<uint8_t, 16>& keys) override { keys.fill(0); return true; }
  bool take_close_request(bool& requested) override { requested = false; return true; }
  void set_idle_callback(std::function<void()> callback) override {
    host_.set_idle_callback(std::move(callback));
  }
  std::vector<std::vector<ClassicIntegratedRect>> outlines;
  std::vector<std::array<uint8_t, 8>> patterns;
 private:
  ClassicIntegratedPresentation& host_;
  bool interrupted_;
  unsigned samples_ = 0;
};

class DragQuickDraw final : public TestQuickDraw {
 public:
  bool paint_region(const ClassicClip&, const ClassicClip&, int16_t, int16_t, int16_t,
                    bool, const std::array<uint16_t, 3>&,
                    const std::array<uint16_t, 3>&, const std::array<uint8_t, 8>&,
                    const std::array<uint8_t, 8>&, std::span<uint8_t>) override {
    ++paint_calls;
    return true;
  }
  unsigned paint_calls = 0;
};

int run_drag_guest(ClassicIntegratedPresentation& bridge, TestQuickDraw& quickdraw,
                   bool custom_pattern) {
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&](std::initializer_list<uint16_t> words) {
    guest.insert(guest.end(), words);
  };
  emit({0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
        0x486d, 0xfe70, 0xaa48, 0x2f2d, 0xfe70, 0xa873,
        0x598f, 0xa8d8, 0x205f, 0x2b48, 0xfe7c, 0x2f08,
        0x3f3c, 40, 0x3f3c, 30, 0x3f3c, 50, 0x3f3c, 40, 0xa8de,
        0x2b7c, 20, 20, 0xfe80, 0x2b7c, 100, 100, 0xfe84,
        0x2b7c, 0, 0, 0xfe88, 0x2b7c, 120, 120, 0xfe8c});
  if (custom_pattern)
    emit({0x21fc, 0xffff, 0xffff, 0x0a34, 0x21fc, 0xffff, 0xffff, 0x0a38});
  emit({0x598f, 0x2f2d, 0xfe7c, 0x2f3c, 30, 40,
        0x486d, 0xfe80, 0x486d, 0xfe88, 0x3f3c, 0,
        0x42a7, (uint16_t)(custom_pattern ? 0xa926 : 0xa905),
        0x201f, 0x0c80, 20, 20, 0x6702, 0xafff, 0xa9f4});
  return run_native_window_code(std::move(guest), "Drag", quickdraw, bridge);
}

bool test_region_drag(ClassicIntegratedPresentation& presenter) {
  for (bool custom : {false, true}) {
    DragRuntimeBridge bridge(presenter, false);
    DragQuickDraw quickdraw;
    if (run_drag_guest(bridge, quickdraw, custom) != 0 ||
        quickdraw.paint_calls != 0 ||
        bridge.outlines.size() != 3 || bridge.outlines[0].empty() ||
        bridge.outlines[1].empty() || !bridge.outlines[2].empty() ||
        bridge.outlines[0][0].top != 30 || bridge.outlines[0][0].left != 40 ||
        bridge.outlines[1][0].top != 50 || bridge.outlines[1][0].left != 60 ||
        bridge.patterns[0][0] != (custom ? 0xff : 0xaa) ||
        bridge.patterns[0][1] != (custom ? 0xff : 0x55)) {
      std::fprintf(stderr, "integrated guest drag outline failed\n");
      return false;
    }
  }
  DragRuntimeBridge bridge(presenter, true);
  DragQuickDraw quickdraw;
  if (run_drag_guest(bridge, quickdraw, false) != 126 ||
      quickdraw.paint_calls != 0 ||
      bridge.outlines.size() != 2 || bridge.outlines[0].empty() ||
      !bridge.outlines[1].empty()) {
    std::fprintf(stderr, "interrupted integrated drag was not cleared\n");
    return false;
  }
  return true;
}

class ScreenDragQuickDraw final : public TestQuickDraw {
 public:
  bool initialize(Bytes& table, Bytes& pixels) override {
    if (!TestQuickDraw::initialize(table, pixels)) return false;
    std::fill(pixels.begin(), pixels.end(), 0);
    table[14] = table[15] = 255;
    table[8 + 255 * 8 + 2] = table[8 + 255 * 8 + 3] = 255;
    return true;
  }
  bool copy_bitmap(std::span<const uint8_t> source, uint16_t row,
                   ClassicBitmapFormat format, uint16_t depth, int16_t mode,
                   std::span<const uint8_t> table, const std::array<int16_t, 4>& bounds,
                   const std::array<int16_t, 4>& src, const std::array<int16_t, 4>& dst,
                   const ClassicClip& clip, const std::array<uint16_t, 3>& foreground,
                   const std::array<uint16_t, 3>& background,
                   std::span<uint8_t> pixels) override {
    if (bounds[0] != 0 || bounds[1] != 0 || bounds[2] != 2 || bounds[3] < 2)
      return TestQuickDraw::copy_bitmap(source, row, format, depth, mode, table,
                                       bounds, src, dst, clip, foreground, background, pixels);
    if (row != ((bounds[3] + 15) / 16) * 2 || source.size() != (size_t)row * 2 || mode != 0 ||
        format != ClassicBitmapFormat::Monochrome || depth != 1) return false;
    ++copies;
    for (int y = dst[0]; y < dst[2]; ++y)
      for (int x = dst[1]; x < dst[3]; ++x) {
        if (!std::any_of(clip.begin(), clip.end(), [x, y](const auto& rect) {
              return y >= rect[0] && y < rect[2] && x >= rect[1] && x < rect[3];
            })) continue;
        pixels[(size_t)y * 640 + x] =
            source[(y - dst[0]) * row + (x - dst[1]) / 8] &
                (0x80 >> ((x - dst[1]) & 7)) ? 255 : 0;
      }
    return true;
  }
  unsigned copies = 0;
};

class ScreenDragRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  ScreenDragRuntimeBridge(ClassicIntegratedPresentation& host, ScreenDragQuickDraw& qd,
                          unsigned destination_copy)
      : host_(host), qd_(qd), destination_copy_(destination_copy) {}
  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> table) override {
    if (qd_.copies == 1 || qd_.copies == 3 || qd_.copies == destination_copy_) {
      const int x = qd_.copies == 1 ? 100 : qd_.copies == 3 ? 250 : 350;
      if (pixels[(size_t)80 * width + x] != 0) return false;
    }
    if (!host_.synchronize(width, height, windows, menus, pixels, table)) return false;
    if (!document_ && windows.size() == 2) document_ = NSApplication.sharedApplication.keyWindow;
    return true;
  }
  bool set_drag_image(std::span<const uint8_t> pixels, std::span<const uint8_t> coverage,
                      std::span<const uint8_t> table) override {
    if (!host_.set_drag_image(pixels, coverage, table)) return false;
    NSWindow* overlay = nil;
    for (NSWindow* candidate in NSApplication.sharedApplication.windows)
      if (candidate.isVisible && candidate.ignoresMouseEvents) overlay = candidate;
    const size_t count = std::count_if(coverage.begin(), coverage.end(),
                                     [](uint8_t value) { return value != 0; });
    if (!count) {
      if (overlay) return false;
      restored |= qd_.copies == 2;
      cleared |= destination;
      return true;
    }
    if (last_publication_ == qd_.copies) {
      std::fprintf(stderr, "unchanged drag image was republished\n");
      return false;
    }
    last_publication_ = qd_.copies;
    const int x = qd_.copies == 1 ? 100 : qd_.copies == 3 ? 250 : 350;
    if (count != 2 || !overlay || overlay.isOpaque || overlay.hasShadow ||
        !document_.isKeyWindow || NSApplication.sharedApplication.mainWindow != document_)
      return false;
    NSImage* image = [overlay.contentView valueForKey:@"image"];
    NSBitmapImageRep* bitmap = (NSBitmapImageRep*)image.representations.firstObject;
    if (bitmap.pixelsWide != 2 || bitmap.pixelsHigh != 2) {
      std::fprintf(stderr, "drag bitmap was not cropped to its 2x2 image\n");
      return false;
    }
    const uint8_t* red = bitmap.bitmapData;
    const uint8_t* background = red + 4;
    if (red[0] != 255 || red[1] || red[2] || red[3] != 255 ||
        background[0] || background[1] || background[2] || background[3] ||
        red[8 + 3] || red[12] != 255 || red[12 + 3] != 255) return false;
    const NSRect visible = NSScreen.mainScreen.visibleFrame;
    const CGFloat scale = std::min<CGFloat>(1, std::min(NSWidth(visible) / 640,
                                                       NSHeight(visible) / 480));
    const CGFloat left = NSMinX(visible) + (NSWidth(visible) - 640 * scale) / 2 + x * scale;
    const CGFloat bottom = NSMinY(visible) + (NSHeight(visible) - 480 * scale) / 2 +
                           (480 - 82) * scale;
    if (std::abs(NSMinX(overlay.frame) - left) > 1 ||
        std::abs(NSMinY(overlay.frame) - bottom) > 1 ||
        std::abs(NSWidth(overlay.frame) - 2 * scale) > 1 ||
        std::abs(NSHeight(overlay.frame) - 2 * scale) > 1) return false;
    NSArray<NSNumber*>* order = [NSWindow windowNumbersWithOptions:0];
    for (NSWindow* window in NSApplication.sharedApplication.windows)
      if (window.isVisible && [window.title isEqualToString:@"Screen drag"] &&
          [order indexOfObject:@(overlay.windowNumber)] >=
              [order indexOfObject:@(window.windowNumber)]) return false;
    source |= qd_.copies == 1;
    gap |= qd_.copies == 3;
    destination |= qd_.copies == destination_copy_;
    return true;
  }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    if (++input_queries_ > 1 && !destination) {
      std::fprintf(stderr, "drawing unexpectedly polled the input stream\n");
      return false;
    }
    found = false;
    event = {};
    event.available = true;
    event.modifiers = destination ? 0x0080 : 0;
    return true;
  }
  bool take_menu_selection(uint32_t&, bool& found) override { found = false; return true; }
  bool take_geometry_request(ClassicIntegratedGeometryRequest& request, bool& found) override {
    return host_.take_geometry_request(request, found);
  }
  bool key_state(std::array<uint8_t, 16>& keys) override { keys.fill(0); return true; }
  bool take_close_request(bool& requested) override { requested = false; return true; }
  void set_idle_callback(std::function<void()> callback) override {
    host_.set_idle_callback(std::move(callback));
  }
  bool source = false, gap = false, destination = false, restored = false, cleared = false;
 private:
  ClassicIntegratedPresentation& host_;
  ScreenDragQuickDraw& qd_;
  unsigned destination_copy_;
  unsigned input_queries_ = 0;
  unsigned last_publication_ = 0;
  __strong NSWindow* document_ = nil;
};

bool test_drag_overlay_scale(ClassicIntegratedPresentation& presenter) {
  const NSRect visible = NSScreen.mainScreen.visibleFrame;
  const uint16_t width = (uint16_t)std::ceil(NSWidth(visible) + 16);
  if (!presenter.synchronize(width, 480, {}, {}, {}, {})) return false;
  const std::array rects{ClassicIntegratedRect{30, 40, 40, 50}};
  const std::array<uint8_t, 8> pattern{255, 255, 255, 255, 255, 255, 255, 255};
  if (!presenter.set_drag_outline(rects, pattern)) return false;
  for (NSWindow* overlay in NSApplication.sharedApplication.windows) {
    if (!overlay.isVisible || !overlay.ignoresMouseEvents) continue;
    const NSRect view = overlay.contentView.frame;
    if (std::abs(NSWidth(view) - NSWidth(overlay.frame)) > 0.01 ||
        std::abs(NSHeight(view) - NSHeight(overlay.frame)) > 0.01) {
      std::fprintf(stderr, "drag overlay view %.1fx%.1f does not match window %.1fx%.1f\n",
                   NSWidth(view), NSHeight(view), NSWidth(overlay.frame), NSHeight(overlay.frame));
      return false;
    }
    NSView* content = overlay.contentView;
    NSBitmapImageRep* rendered = [content bitmapImageRepForCachingDisplayInRect:content.bounds];
    [content cacheDisplayInRect:content.bounds toBitmapImageRep:rendered];
    NSColor* pixel = [[rendered colorAtX:45 * rendered.pixelsWide / width
                                     y:35 * rendered.pixelsHigh / 480]
        colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
    if (!pixel || pixel.alphaComponent < 0.99 || pixel.redComponent > 0.01) return false;
    return presenter.set_drag_outline({}, pattern);
  }
  return false;
}

bool test_drag_opacity(ClassicIntegratedPresentation& presenter) {
  Bytes pixels(640 * 480), coverage(pixels.size()), table(8 + 256 * 8);
  table[7] = table[14] = table[15] = 255;
  table[8 + 255 * 8 + 2] = table[8 + 255 * 8 + 3] = 255;
  for (int y = 31; y <= 35; ++y)
    for (int x = 41; x <= 45; ++x)
      if (x == 41 || x == 45 || y == 31 || y == 35)
        coverage[(size_t)y * 640 + x] = pixels[(size_t)y * 640 + x] = 255;
  for (int x : {40, 46})
    coverage[(size_t)33 * 640 + x] = pixels[(size_t)33 * 640 + x] = 255;
  if (!presenter.synchronize(640, 480, {}, {}, {}, {}) ||
      !presenter.set_drag_image(pixels, coverage, table)) return false;
  for (NSWindow* overlay in NSApplication.sharedApplication.windows) {
    if (!overlay.isVisible || !overlay.ignoresMouseEvents) continue;
    NSImage* image = [overlay.contentView valueForKey:@"image"];
    NSBitmapImageRep* bitmap = (NSBitmapImageRep*)image.representations.firstObject;
    if (bitmap.pixelsWide != 7 || bitmap.pixelsHigh != 5) return false;
    const uint8_t* center = bitmap.bitmapData + (2 * 7 + 3) * 4;
    const uint8_t* border = bitmap.bitmapData + 4;
    if (center[0] || center[1] || center[2] != 255 || center[3] != 255 ||
        border[0] != 255 || border[3] != 255 || bitmap.bitmapData[3]) {
      std::fprintf(stderr, "drag silhouette lost its opaque interior or transparent exterior\n");
      return false;
    }
    return presenter.set_drag_image({}, {}, {});
  }
  return false;
}

bool test_screen_drag(ClassicIntegratedPresentation& presenter, bool interrupted,
                       bool application_port = false) {
  ScreenDragQuickDraw quickdraw;
  ScreenDragRuntimeBridge bridge(presenter, quickdraw, application_port ? 4 : 5);
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&](std::initializer_list<uint16_t> words) {
    guest.insert(guest.end(), words);
  };
  auto delay = [&] { emit({0x207c, 0, 2, 0xa03b}); };
  auto copy = [&](int x, bool restore, int width = 2, int sprite_offset = 0) {
    const int row = ((width + 15) / 16) * 2;
    for (int i = 0; i < row * 2; i += 4) emit({0x42b8, (uint16_t)(0x4900 + i)});
    if (!restore)
      emit({0x11fc, (uint16_t)(0x80 >> (sprite_offset & 7)),
            (uint16_t)(0x4900 + sprite_offset / 8),
            0x11fc, (uint16_t)(0x80 >> ((sprite_offset + 1) & 7)),
            (uint16_t)(0x4900 + row + (sprite_offset + 1) / 8)});
    emit({0x31fc, (uint16_t)row, 0x4804, 0x31fc, (uint16_t)width, 0x480c,
          0x21fc, 80, (uint16_t)x, 0x4840,
          0x21fc, 82, (uint16_t)(x + width), 0x4844,
          0x4878, 0x4800, 0x2078, 0x4880, 0x4868, 2,
          0x4878, 0x4806, 0x4878, 0x4840, 0x4267, 0x42a7, 0xa8ec});
  };
  emit({0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
        0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x265f,
        0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x285f,
        0x2f0c, 0x3f3c, 300, 0x3f3c, 40, 0x3f3c, 1, 0xa91b});
  if (application_port)
    emit({0x706c, 0xa31e, 0x21c8, 0x4880, 0x2f08, 0xaa00,
          0x2078, 0x4880, 0x2f38, 0x09ee, 0x2f28, 24, 0xa8dc});
  else
    emit({0x4878, 0x4880, (uint16_t)(interrupted ? 0xa910 : 0xaa48)});
  emit({0x2f38, 0x4880, 0xa873,
        0x21fc, 0, 0x4900, 0x4800, 0x31fc, 2, 0x4804,
        0x42b8, 0x4806, 0x21fc, 2, 2, 0x480a});
  delay();
  emit({0x558f, 0xa974, 0x548f});
  copy(100, false); delay();
  copy(100, true); delay();
  copy(250, false); delay();
  if (application_port) copy(250, false, 102, 100);
  else {
    copy(250, true);
    copy(350, false);
  }
  delay();
  if (!interrupted) {
    emit({0x558f, 0xa974, 0x548f});
    copy(350, true); delay();
  }
  emit({0xa9f4});
  const int result = run_native_window_code(std::move(guest), "Screen drag", quickdraw, bridge);
  if (result || !bridge.source || !bridge.gap || !bridge.destination ||
      !bridge.restored || !bridge.cleared)
    std::fprintf(stderr, "screen drag result=%d copies=%u source=%d gap=%d destination=%d "
                         "restored=%d cleared=%d\n", result, quickdraw.copies, bridge.source,
                 bridge.gap, bridge.destination, bridge.restored, bridge.cleared);
  return !result && bridge.source && bridge.gap && bridge.destination &&
      bridge.restored && bridge.cleared;
}

class ScrapRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  explicit ScrapRuntimeBridge(ClassicScrapBridge* scrap) : scrap_(scrap) {}
  ClassicScrapBridge* scrap_bridge() override { return scrap_; }
  bool synchronize(uint16_t, uint16_t, std::span<const ClassicIntegratedWindow>,
                   std::span<const ClassicIntegratedMenu>, std::span<const uint8_t>,
                   std::span<const uint8_t>) override { return true; }
  bool input_event(uint16_t, bool, ClassicInputEvent&, bool& found) override {
    found = false; return true;
  }
  bool take_menu_selection(uint32_t&, bool& found) override { found = false; return true; }
  bool take_geometry_request(ClassicIntegratedGeometryRequest&, bool& found) override {
    found = false; return true;
  }
  bool key_state(std::array<uint8_t, 16>& keys) override { keys.fill(0); return true; }
  bool take_close_request(bool& requested) override { requested = false; return true; }
  void set_idle_callback(std::function<void()>) override {}
 private:
  ClassicScrapBridge* scrap_;
};

int run_scrap_fixture(ClassicIntegratedPresentation& presentation, bool write_scrap,
                      int expected_get = 3) {
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&](uint16_t w) { guest.push_back(w); };
  auto check = [&](int32_t expected) {
    emit(0x201f); emit(0x0c80); emit((uint32_t)expected >> 16);
    emit((uint16_t)expected); emit(0x6702); emit(0xafff);
  };
  auto get = [&](uint16_t hi, uint16_t lo, bool destination) {
    emit(0x598f);
    if (destination) { emit(0x2f2d); emit(0xfffc); } else emit(0x42a7);
    emit(0x2f3c); emit(hi); emit(lo); emit(0x4878); emit(0x4900); emit(0xa9fd);
  };
  if (write_scrap) {
    emit(0x598f); emit(0xa9fc); check(0);
    emit(0x21fc); emit(0x618e); emit(0x0d00); emit(0x4800);
    unsigned index = 0;
    for (auto type : {std::pair{0x5445, 0x5854}, std::pair{0x5049, 0x4354},
                      std::pair{0x5445, 0x5854}}) {
      if (index++ == 2) {
        emit(0x21fc); emit(0x7a7a); emit(0x7a00); emit(0x4800);
      }
      emit(0x598f); emit(0x2f3c); emit(0); emit(3);
      emit(0x2f3c); emit(type.first); emit(type.second); emit(0x4878); emit(0x4800);
      emit(0xa9fe); check(0);
    }
  } else {
    emit(0x7000); emit(0xa122); emit(0x2b48); emit(0xfffc);
    get(0x5445, 0x5854, true); check(expected_get);
    if (expected_get == 3) {
      emit(0x0cb8); emit(0); emit(8); emit(0x4900); emit(0x6702); emit(0xafff);
      emit(0x206d); emit(0xfffc); emit(0x2250);
      emit(0x0c69); emit(0x618e); emit(0); emit(0x6702); emit(0xafff);
      emit(0x0c29); emit(0x000d); emit(2); emit(0x6702); emit(0xafff);
      get(0x5049, 0x4354, false); check(3);
      emit(0x0cb8); emit(0); emit(20); emit(0x4900); emit(0x6702); emit(0xafff);
      get(0x7374, 0x796c, false); check(-102);
    } else if (expected_get == 9) {
      emit(0x206d); emit(0xfffc); emit(0x2250);
      emit(0x0c91); emit(0x6361); emit(0x668e); emit(0x6702); emit(0xafff);
      emit(0x0c29); emit(0x000d); emit(4); emit(0x6702); emit(0xafff);
    }
  }
  emit(0xa9f4);
  TestQuickDraw quickdraw;
  return run_native_window_code(std::move(guest), "Scrap", quickdraw, presentation);
}

bool test_native_scrap() {
  NSPasteboard* board = [NSPasteboard pasteboardWithUniqueName];
  if (!board) return false;
  const std::string name = board.name.UTF8String;
  auto first = create_classic_native_scrap_bridge(name);
  auto second = create_classic_native_scrap_bridge(name);
  if (!first || !second) return false;
  ScrapRuntimeBridge writer(first.get()), reader(second.get()), unavailable(nullptr);
  const char* old = std::getenv("COCAINE_CLASSIC_LOCAL_SCRAP");
  const bool had_old = old != nullptr;
  const std::string old_value = old ? old : "";
  unsetenv("COCAINE_CLASSIC_LOCAL_SCRAP");
  bool ok = run_scrap_fixture(writer, true) == 0 &&
            run_scrap_fixture(reader, false) == 0 &&
            [[board stringForType:NSPasteboardTypeString] isEqualToString:@"aé\n"] &&
            run_scrap_fixture(unavailable, false, -36) == 0;
  std::vector<uint8_t> records;
  uint64_t generation = 0, next = 0;
  ok = ok && second->read(records, generation) == 0 && records.size() == 36;
  [board clearContents];
  ok = ok && [board writeObjects:@[@"café\r\nline"]];
  ok = ok && first->write(records, generation, false, next) == -36;
  ok = ok && second->read(records, generation) == 0 &&
       records == Bytes({'T','E','X','T', 0,0,0,9, 'c','a','f',0x8e,'\r','l','i','n','e',0});
  ok = ok && run_scrap_fixture(reader, false, 9) == 0;
  ok = ok && first->write(records, generation, false, next) == -50;
  [board clearContents];
  ok = ok && [board writeObjects:@[@"😀"]];
  ok = ok && run_scrap_fixture(reader, false, -50) == 0 &&
       second->read(records, generation) == -50 &&
       first->write({}, 0, true, next) == 0 &&
       second->read(records, generation) == 0 && records.empty();
  setenv("COCAINE_CLASSIC_LOCAL_SCRAP", "1", 1);
  ok = ok && run_scrap_fixture(unavailable, true) == 0 &&
       run_scrap_fixture(unavailable, false, -102) == 0 &&
       run_scrap_fixture(writer, true) == 0 &&
       board.pasteboardItems.count == 0;
  if (had_old) setenv("COCAINE_CLASSIC_LOCAL_SCRAP", old_value.c_str(), 1);
  else unsetenv("COCAINE_CLASSIC_LOCAL_SCRAP");
  [board releaseGlobally];
  return ok;
}

class AlertRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  explicit AlertRuntimeBridge(ClassicIntegratedPresentation* host = nullptr,
                              bool invalid_selection = false, bool icon = false,
                              bool icon_enabled = false)
      : host_(host), invalid_selection_(invalid_selection), icon_(icon),
        icon_enabled_(icon_enabled) {}
  bool synchronize(uint16_t width, uint16_t height, std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus, std::span<const uint8_t> pixels,
                   std::span<const uint8_t> table) override {
    if (!windows.empty()) shown_ = shown_ || windows.front().visible;
    if (windows.empty() && shown_) dismissed_ = true;
    return !host_ || host_->synchronize(width, height, windows, menus, pixels, table);
  }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    event = {}; found = false; return true;
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    result = 0; found = false; return true;
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest&, bool& found) override {
    found = false; return true;
  }
  bool key_state(std::array<uint8_t, 16>& keys) override { keys = {}; return true; }
  bool take_close_request(bool& requested) override { requested = false; return true; }
  void set_idle_callback(std::function<void()>) override {}
  bool run_alert(uint32_t window, std::span<const ClassicIntegratedAlertItem> items,
                 int16_t default_item, int16_t& result) override {
    called_ = shown_ && items.size() == 3 && default_item == 1 &&
        items[0].number == 1 && items[0].type == (icon_ ? 32 : 64) &&
        (!icon_ || items[0].enabled == icon_enabled_) &&
        items[1].number == 2 && items[1].type == 4 && items[1].enabled &&
        items[1].text == Bytes{'O', 'K'} &&
        items[2].type == 8 && items[2].text == Bytes{'V', 'a', 'l', 'u', 'e'};
    if (!called_) return false;
    if (invalid_selection_) { result = 1; return true; }
    if (!host_) { result = icon_enabled_ ? 1 : 2; return true; }
    NSTimer* timer = [NSTimer timerWithTimeInterval:0.05 repeats:NO block:^(NSTimer*) {
      for (NSWindow* candidate in NSApplication.sharedApplication.windows) {
        if (!candidate.isVisible) continue;
        for (NSView* view in guest_content_view(candidate).subviews) {
          if ([view isKindOfClass:NSButton.class] &&
              ((NSButton*)view).tag == (icon_enabled_ ? 1 : 2) &&
              (icon_enabled_ || [((NSButton*)view).title isEqualToString:@"OK"])) {
            clicked_ = true;
            [(NSButton*)view performClick:nil];
            return;
          }
        }
      }
      [NSApplication.sharedApplication stopModalWithCode:-1];
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
    return host_->run_alert(window, items, default_item, result);
  }
  bool called() const { return called_; }
  bool clicked() const { return clicked_; }
  bool dismissed() const { return dismissed_; }

 private:
  ClassicIntegratedPresentation* host_;
  bool invalid_selection_;
  bool icon_, icon_enabled_;
  bool shown_ = false, called_ = false, clicked_ = false, dismissed_ = false;
};

bool test_early_main_device() {
  for (bool indirect : {false, true}) {
    AlertRuntimeBridge bridge;
    TestQuickDraw quickdraw;
    std::vector<uint16_t> guest{0, 1};
    if (indirect) guest.insert(guest.end(), {0x303c, 0xaa2a, 0xa746, 0x2448});
    const uint16_t call = indirect ? 0x4e92 : 0xaa2a;
    guest.insert(guest.end(), {
        0x598f, call, 0x23df, 0, 0x4800,
        0x4ab9, 0, 0x4800, 0x6602, 0xafff,
        0x486d, 0xffc0, 0xa86e,
        0x598f, call, 0x201f, 0xb0b9, 0, 0x4800, 0x6702, 0xafff,
        0xa9f4});
    if (run_native_window_code(guest, "Early main device", quickdraw, bridge) != 0) {
      std::fprintf(stderr, "early GetMainDevice failed indirect=%d\n", indirect);
      return false;
    }
  }
  return true;
}

enum class AlertCase { Normal, Missing, Suppressed, Malformed, Filter, MissingPicture,
                       Icon, EnabledIcon, ColorIcon, SystemIcon, SystemColorIcon,
                       ReleasedSystemIcon, DetachedSystemIcon,
                       MissingIcon, ShortIcon, BadIconLength };
enum class StandardAlertIcon { Application, System, Missing, Short };

Bytes make_test_color_icon() {
  Bytes color(112);
  auto put16 = [&](size_t p, uint16_t value) { color[p] = value >> 8; color[p + 1] = value; };
  put16(4, 0x8001); put16(10, 2); put16(12, 2);
  put16(32, 1); put16(34, 1); put16(36, 1);
  put16(54, 1); put16(60, 2); put16(62, 2);
  put16(68, 1); put16(74, 2); put16(76, 2);
  color[82] = 0x80; color[83] = 0x40; color[84] = 0x80; color[85] = 0x40;
  put16(92, 1); color[110] = 0x80; color[111] = 0x40;
  return color;
}

int run_sysbeep_guest(AlertRuntimeBridge& bridge, TestQuickDraw& quickdraw,
                      bool indirect, uint16_t duration) {
  std::vector<uint16_t> guest{0, 1, 0x3f3c, 0x1357};
  if (indirect) guest.insert(guest.end(), {0x303c, 0xa9c8, 0xa746, 0x2448});
  guest.insert(guest.end(), {0x3f3c, duration, (uint16_t)(indirect ? 0x4e92 : 0xa9c8),
                             0x301f, 0x0c40, 0x1357, 0x6702, 0xafff, 0xa9f4});
  return run_native_window_code(guest, "SysBeep", quickdraw, bridge);
}

int run_alert_stages(AlertRuntimeBridge& bridge, TestQuickDraw& quickdraw,
                     std::span<const uint16_t> ids) {
  std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0xa9cc, 0x42a7, 0xa97b};
  for (size_t i = 0; i < ids.size(); ++i) {
    const uint16_t id = ids[i];
    guest.insert(guest.end(), {0x558f, 0x3f3c, id, 0x42a7, 0xa985,
                               0x301f, 0x0c40, 0xffff, 0x6702, 0xafff});
  }
  guest.push_back(0xa9f4);
  const Bytes alrt{0, 40, 0, 50, 0, 140, 0, 200, 3, 0xe8, 0x32, 0x10};
  const std::vector<GuestResource> resources{{0x414c5254, 1000, alrt},
                                              {0x414c5254, 1001, alrt}};
  return run_native_window_code(guest, "Alert stages", quickdraw, bridge, 0, {}, resources);
}

int run_alert_stage_accessors(AlertRuntimeBridge& bridge, TestQuickDraw& quickdraw) {
  std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0xa9cc, 0x42a7, 0xa97b,
      0x3f3c, 0x1357};
  auto check_stage = [&](uint16_t stage) {
    // The inline accessor writes its Pascal result into a caller-reserved word.
    guest.insert(guest.end(), {0x558f, 0x3eb8, 0x0a9a, 0x301f, 0x0c40, stage, 0x6702, 0xafff});
  };
  auto alert = [&](uint16_t id, uint16_t stage) {
    guest.insert(guest.end(), {0x558f, 0x3f3c, id, 0x42a7, 0xa985,
                               0x301f, 0x0c40, 0xffff, 0x6702, 0xafff});
    check_stage(stage);
    guest.insert(guest.end(), {0x0c78, id, 0x0a98, 0x6702, 0xafff});
  };
  check_stage(0);
  alert(0, 1);
  alert(1000, 1);
  alert(1000, 2);
  alert(1000, 3);
  alert(1000, 3);
  alert(1000, 3);
  // ResetAlertStage/ResetAlrtStage clear ACount, not ANumber.
  guest.insert(guest.end(), {0x4278, 0x0a9a, 0x4278, 0x0a9a});
  check_stage(0);
  guest.insert(guest.end(), {0x0c78, 1000, 0x0a98, 0x6702, 0xafff});
  alert(1000, 1);
  alert(1000, 2);
  alert(1001, 1);
  alert(1000, 1);
  guest.insert(guest.end(), {0x558f, 0x3f3c, 1002, 0x42a7, 0xa985,
                             0x301f, 0x0c40, 0xffff, 0x6702, 0xafff});
  check_stage(1);
  guest.insert(guest.end(), {0x0c78, 1000, 0x0a98, 0x6702, 0xafff,
                             0x301f, 0x0c40, 0x1357, 0x6702, 0xafff, 0xa9f4});
  const Bytes alrt{0, 40, 0, 50, 0, 140, 0, 200, 3, 0xe8, 0x32, 0x10};
  const std::vector<GuestResource> resources{{0x414c5254, 0, alrt},
                                              {0x414c5254, 1000, alrt},
                                              {0x414c5254, 1001, alrt}};
  return run_native_window_code(guest, "Alert stage accessors", quickdraw, bridge, 0, {}, resources);
}

enum class AlertSoundCase { Callback, Nested, SysBeep, Change, Null, Invalid, Descriptor, BadStack };

int run_custom_alert_sound(AlertRuntimeBridge& bridge, TestQuickDraw& quickdraw,
                           bool indirect, AlertSoundCase test_case) {
  std::vector<uint16_t> callback{
      0x302f, 4, 0x33c0, 0, 0x4800, 0x5279, 0, 0x4802};
  if (test_case == AlertSoundCase::Nested) {
    callback.insert(callback.end(), {0x0c79, 1, 0, 0x4802});
    const size_t branch = callback.size();
    callback.push_back(0x6600);
    callback.insert(callback.end(), {
        0x558f, 0x3f3c, 1001, 0x42a7, 0xa985,
        0x321f, 0x0c41, 0xffff, 0x6702, 0xafff});
    callback[branch] |= (uint16_t)(2 * (callback.size() - branch - 1));
  }
  if (test_case == AlertSoundCase::SysBeep)
    callback.insert(callback.end(), {0x3f3c, 1, 0xa9c8});
  if (test_case == AlertSoundCase::Change)
    callback.insert(callback.end(), {0x42a7, 0xa98c});
  callback.insert(callback.end(), {0x263c, 0, 0});
  if (test_case == AlertSoundCase::BadStack) callback.push_back(0x4e75);
  else callback.insert(callback.end(), {0x205f, 0x548f, 0x4ed0});
  if (test_case == AlertSoundCase::Descriptor) callback[0] = 0xaafe;
  std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0xa9cc, 0x42a7, 0xa97b,
      0x3f3c, 0x1357};
  for (size_t i = 0; i < callback.size(); ++i)
    guest.insert(guest.end(), {0x33fc, callback[i], 0, (uint16_t)(0x4900 + 2 * i)});
  if (indirect) {
    guest.insert(guest.end(), {0x303c, 0xa98c, 0xa746, 0x2648,
                               0x303c, 0xa985, 0xa746, 0x2448});
  }
  const uint16_t address = test_case == AlertSoundCase::Null ? 0 :
                           test_case == AlertSoundCase::Invalid ? 0x4901 : 0x4900;
  guest.insert(guest.end(), {0x2f3c, 0, address, (uint16_t)(indirect ? 0x4e93 : 0xa98c),
                             0x263c, 0x1234, 0x5678});
  const unsigned calls = test_case == AlertSoundCase::Callback ||
                         test_case == AlertSoundCase::Change || test_case == AlertSoundCase::Null
      ? 5 : 1;
  for (unsigned i = 0; i < calls; ++i) {
    guest.insert(guest.end(), {0x558f, 0x3f3c, 1000, 0x42a7,
                               (uint16_t)(indirect ? 0x4e92 : 0xa985),
                               0x301f, 0x0c40, 0xffff, 0x6702, 0xafff});
    const uint16_t sound = test_case == AlertSoundCase::Nested ? 3 :
                           (test_case == AlertSoundCase::Null || test_case == AlertSoundCase::Change)
                               ? 0 : (uint16_t)std::min(i, 3u);
    const uint16_t count = test_case == AlertSoundCase::Null ? 0 :
                           test_case == AlertSoundCase::Nested ? 2 :
                           test_case == AlertSoundCase::Change ? 1 : (uint16_t)(i + 1);
    guest.insert(guest.end(), {0x0c79, sound, 0, 0x4800, 0x6702, 0xafff,
                               0x0c79, count, 0, 0x4802, 0x6702, 0xafff,
                               0x0c83, 0x1234, 0x5678, 0x6702, 0xafff});
  }
  guest.insert(guest.end(), {0x301f, 0x0c40, 0x1357, 0x6702, 0xafff, 0xa9f4});
  Bytes alrt{0, 40, 0, 50, 0, 140, 0, 200, 3, 0xe8, 0x32, 0x10};
  if (test_case == AlertSoundCase::Nested) alrt[11] = 0x13;
  const Bytes nested{0, 40, 0, 50, 0, 140, 0, 200, 3, 0xe8, 0, 3};
  const std::vector<GuestResource> resources{{0x414c5254, 1000, alrt},
                                              {0x414c5254, 1001, nested}};
  return run_native_window_code(guest, "Alert sound", quickdraw, bridge, 0, {}, resources);
}

int run_alert_guest(AlertRuntimeBridge& bridge, TestQuickDraw& quickdraw, bool indirect,
                    AlertCase test_case = AlertCase::Normal, bool sound = false,
                    uint16_t trap = 0xa985,
                    StandardAlertIcon standard_icon = StandardAlertIcon::Application) {
  Bytes alrt{0, 40, 0, 50, 0, 140, 0, 200, 3, 0xe8, 0x44, 0x44};
  if (test_case == AlertCase::Suppressed) alrt[11] = 0x40;
  else if (sound) alrt[11] = 0x47;
  Bytes ditl{0, 2};
  auto append = [&](const std::array<uint16_t, 4>& rect, uint8_t type, const Bytes& text) {
    const size_t start = ditl.size();
    ditl.resize(start + 14 + text.size() + (text.size() & 1));
    for (size_t i = 0; i < rect.size(); ++i) {
      ditl[start + 4 + 2 * i] = rect[i] >> 8;
      ditl[start + 5 + 2 * i] = rect[i];
    }
    ditl[start + 12] = type; ditl[start + 13] = text.size();
    std::copy(text.begin(), text.end(), ditl.begin() + start + 14);
  };
  const bool icon = test_case >= AlertCase::Icon;
  const bool enabled_icon = test_case == AlertCase::EnabledIcon;
  const bool released_icon = test_case == AlertCase::ReleasedSystemIcon;
  const bool detached_icon = test_case == AlertCase::DetachedSystemIcon;
  const bool system_icon = test_case == AlertCase::SystemIcon ||
                           test_case == AlertCase::SystemColorIcon || released_icon || detached_icon;
  const uint16_t icon_id = system_icon ? 2 : 0x5e30;
  append({2, 2, 30, 30}, icon ? (enabled_icon ? 32 : 0xa0) : 64,
         test_case == AlertCase::BadIconLength ? Bytes{0} :
         icon ? Bytes{(uint8_t)(icon_id >> 8), (uint8_t)icon_id} : Bytes{0, 128});
  append({60, 30, 80, 80}, 4, {'O', 'K'});
  append({35, 10, 55, 100}, 8, {'^', '0'});
  if (test_case == AlertCase::Malformed) ditl.pop_back();
  std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930, 0xa9cc, 0x42a7, 0xa97b,
      0x23fc, 0x0556, 0x616c, 0, 0x4800, 0x33fc, 0x7565, 0, 0x4804,
      0x2f3c, 0, 0x4800, 0x42a7, 0x42a7, 0x42a7, 0xa98b,
      0x2f3c, 0, 0x4808, 0xa874};
  if (indirect) guest.insert(guest.end(), {0x303c, trap, 0xa746, 0x2448});
  guest.insert(guest.end(), {0x558f, 0x3f3c, 1000});
  if (test_case == AlertCase::Filter)
    guest.insert(guest.end(), {0x2f3c, 0, 0x4800});
  else
    guest.push_back(0x42a7);
  const uint16_t expected = test_case == AlertCase::Missing || test_case == AlertCase::Suppressed
      ? 0xffff : enabled_icon ? 1 : 2;
  guest.insert(guest.end(), {
                            (uint16_t)(indirect ? 0x4e92 : trap),
                            0x301f, 0x0c40, expected, 0x6702, 0xafff,
                            0x2f3c, 0, 0x480c, 0xa874,
                            0x2039, 0, 0x4808, 0xb0b9, 0, 0x480c,
                            0x6702, 0xafff});
  if (released_icon || detached_icon) {
    guest.insert(guest.end(), {
        0x598f, 0x2f3c, 0x4943, 0x4f4e, 0x3f3c, icon_id, 0xa9a0, 0x265f,
        0x200b, 0x6602, 0xafff,
        0x2f0b, (uint16_t)(released_icon ? 0xa9a3 : 0xa992),
        0x4a78, 0x0a60, 0x6702, 0xafff});
    if (detached_icon)
      guest.insert(guest.end(), {0x2053, 0x10bc, 0x0042});
    guest.insert(guest.end(), {
        0x558f, 0x3f3c, 1000, 0x42a7, (uint16_t)(indirect ? 0x4e92 : 0xa985),
        0x301f, 0x0c40, expected, 0x6702, 0xafff});
    if (detached_icon)
      guest.insert(guest.end(), {0x2053, 0x0c10, 0x0042, 0x6702, 0xafff,
                                0x204b, 0xa023});
  }
  guest.push_back(0xa9f4);
  std::vector<GuestResource> resources;
  if (test_case != AlertCase::Missing) resources.push_back({0x414c5254, 1000, alrt});
  if (test_case != AlertCase::Suppressed) resources.push_back({0x4449544c, 1000, ditl});
  if (test_case != AlertCase::MissingPicture)
    resources.push_back({0x50494354, 128, Bytes(10)});
  if (icon && test_case != AlertCase::MissingIcon) {
    Bytes bitmap(test_case == AlertCase::ShortIcon ? 127 : 128);
    bitmap.front() = 0x80; bitmap.back() = 0x01;
    if (system_icon) quickdraw.system_resources.push_back({0x49434f4e, (int16_t)icon_id, bitmap});
    else resources.push_back({0x49434f4e, icon_id, bitmap});
    if (test_case == AlertCase::Icon)
      quickdraw.system_resources.push_back({0x49434f4e, (int16_t)icon_id, Bytes(128)});
  }
  if (test_case == AlertCase::ColorIcon || test_case == AlertCase::SystemColorIcon) {
    const Bytes color = make_test_color_icon();
    if (system_icon) quickdraw.system_resources.push_back({0x6369636e, (int16_t)icon_id, color});
    else resources.push_back({0x6369636e, icon_id, color});
  }
  if (trap >= 0xa986 && trap <= 0xa988 && standard_icon != StandardAlertIcon::Missing) {
    const uint16_t id = trap - 0xa986;
    Bytes bitmap(standard_icon == StandardAlertIcon::Short ? 127 : 128);
    bitmap.front() = 0x80; bitmap.back() = 0x01;
    if (standard_icon == StandardAlertIcon::System)
      quickdraw.system_resources.push_back({0x49434f4e, (int16_t)id, bitmap});
    else {
      resources.push_back({0x49434f4e, id, bitmap});
      quickdraw.system_resources.push_back({0x49434f4e, (int16_t)id, Bytes(128)});
    }
  }
  return run_native_window_code(guest, "Alert", quickdraw, bridge, 0, {}, resources);
}

bool test_alert_icons(ClassicIntegratedPresentation& presenter) {
  for (bool indirect : {false, true}) {
    for (uint16_t trap : {0xa986, 0xa987, 0xa988}) {
      for (StandardAlertIcon source : {StandardAlertIcon::Application, StandardAlertIcon::System,
                                       StandardAlertIcon::Missing, StandardAlertIcon::Short}) {
        AlertRuntimeBridge bridge;
        TestQuickDraw quickdraw;
        const bool valid = source == StandardAlertIcon::Application ||
                           source == StandardAlertIcon::System;
        const int result = run_alert_guest(bridge, quickdraw, indirect, AlertCase::Normal,
                                           false, trap, source);
        const auto request = std::pair<uint32_t, int16_t>{0x49434f4e, (int16_t)(trap - 0xa986)};
        const bool requested = std::find(quickdraw.system_resource_requests.begin(),
                                         quickdraw.system_resource_requests.end(), request) !=
                               quickdraw.system_resource_requests.end();
        if (result != (valid ? 0 : 126) || bridge.called() != valid ||
            quickdraw.standard_alert_icon_drawn() != valid ||
            requested != (source == StandardAlertIcon::System ||
                          source == StandardAlertIcon::Missing)) {
          std::fprintf(stderr, "standard alert trap 0x%04x source %d indirect=%d failed\n",
                       trap, (int)source, indirect);
          return false;
        }
      }
      AlertRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      if (run_alert_guest(bridge, quickdraw, indirect, AlertCase::Suppressed, false, trap,
                          StandardAlertIcon::Missing) != 0 ||
          bridge.called() || !quickdraw.system_resource_requests.empty()) {
        std::fprintf(stderr, "suppressed standard alert 0x%04x indirect=%d failed\n", trap, indirect);
        return false;
      }
    }
    for (AlertCase test_case : {AlertCase::Icon, AlertCase::EnabledIcon, AlertCase::ColorIcon,
                               AlertCase::SystemIcon, AlertCase::SystemColorIcon,
                               AlertCase::ReleasedSystemIcon, AlertCase::DetachedSystemIcon}) {
      const bool enabled = test_case == AlertCase::EnabledIcon;
      const bool color = test_case == AlertCase::ColorIcon ||
                         test_case == AlertCase::SystemColorIcon;
      AlertRuntimeBridge bridge(nullptr, false, true, enabled);
      TestQuickDraw quickdraw;
      if (run_alert_guest(bridge, quickdraw, indirect, test_case) != 0 ||
          !bridge.called() || !bridge.dismissed() ||
          quickdraw.alert_icon_drawn() != !color ||
          quickdraw.alert_color_icon_drawn() != color) {
        std::fprintf(stderr, "alert icon case %d indirect=%d failed\n", (int)test_case, indirect);
        return false;
      }
      if (test_case == AlertCase::Icon &&
          std::find(quickdraw.system_resource_requests.begin(),
                    quickdraw.system_resource_requests.end(),
                    std::pair<uint32_t, int16_t>{0x49434f4e, 0x5e30}) !=
              quickdraw.system_resource_requests.end()) {
        std::fprintf(stderr, "system alert icon lookup overrode application resource\n");
        return false;
      }
      if ((test_case == AlertCase::ReleasedSystemIcon ||
           test_case == AlertCase::DetachedSystemIcon) &&
          std::count(quickdraw.system_resource_requests.begin(),
                     quickdraw.system_resource_requests.end(),
                     std::pair<uint32_t, int16_t>{0x49434f4e, 2}) != 1) {
        std::fprintf(stderr, "alert icon backing was not retained across resource removal\n");
        return false;
      }
    }
    for (AlertCase test_case : {AlertCase::MissingIcon, AlertCase::ShortIcon,
                               AlertCase::BadIconLength}) {
      AlertRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      const int result = run_alert_guest(bridge, quickdraw, indirect, test_case);
      if (result != 126 || bridge.called() || quickdraw.alert_sounds() != 0) {
        std::fprintf(stderr, "alert icon edge case %d indirect=%d failed: result=%d\n",
                     (int)test_case, indirect, result);
        return false;
      }
    }
  }
  {
    AlertRuntimeBridge bridge(&presenter, false, true, true);
    TestQuickDraw quickdraw;
    if (run_alert_guest(bridge, quickdraw, false, AlertCase::EnabledIcon) != 0 ||
        !bridge.called() || !bridge.clicked() || !quickdraw.alert_icon_drawn()) {
      std::fprintf(stderr, "native alert icon activation failed\n");
      return false;
    }
  }
  {
    AlertRuntimeBridge bridge(nullptr, true, true);
    TestQuickDraw quickdraw;
    if (run_alert_guest(bridge, quickdraw, false, AlertCase::Icon) != 126 ||
        !bridge.called() || !bridge.dismissed()) {
      std::fprintf(stderr, "disabled alert icon selection was accepted\n");
      return false;
    }
  }
  return true;
}

class DialogRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  explicit DialogRuntimeBridge(ClassicIntegratedPresentation* host = nullptr) : host_(host) {}
  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels, std::span<const uint8_t> table) override {
    if (!windows.empty()) shown = true;
    if (windows.empty() && shown) dismissed = true;
    return !host_ || host_->synchronize(width, height, windows, menus, pixels, table);
  }
  bool input_event(uint16_t, bool, ClassicInputEvent& event, bool& found) override {
    event = {}; found = false; return true;
  }
  bool take_menu_selection(uint32_t&, bool& found) override { found = false; return true; }
  bool take_geometry_request(ClassicIntegratedGeometryRequest&, bool& found) override {
    found = false; return true;
  }
  bool key_state(std::array<uint8_t, 16>& keys) override { keys = {}; return true; }
  bool take_close_request(bool& requested) override { requested = false; return true; }
  void set_idle_callback(std::function<void()>) override {}
  bool draw_dialog(uint32_t window, std::span<ClassicIntegratedAlertItem> items) override {
    ++draws;
    if (items.size() > 2) styled_label_seen |= items[2].guest_drawn;
    return items.size() == (icon ? 8u : 7u) && items[0].text == Bytes({'O', 'K'}) &&
        (!icon || (items[7].type == (enabled_icon ? 0 : picture ? 64 : 32) &&
                   items[7].enabled == enabled_icon)) &&
        items[2].text == Bytes({'N','a','m','e',' ','S','a','m'}) &&
        items[3].selection_start == 0 && items[3].selection_end == 32767 &&
        items[4].text == Bytes({'R','a','d','i','o'}) &&
        (items[4].value == 1 || (popup && items[4].value == 2)) &&
        (!popup || (items[4].type == 7 && items[4].menu_items.size() == 3 &&
                    !items[4].menu_items[2].enabled)) &&
        items[6].type == 5 && !items[6].enabled &&
        (!host_ || host_->draw_dialog(window, items));
  }
  bool run_dialog(uint32_t window, std::span<ClassicIntegratedAlertItem> items,
                  int16_t default_item, int16_t& result, ClassicInputEvent& event) override {
    ++calls;
    const Bytes expected = calls == 1 ? Bytes{'s','e','e','d'} : Bytes{'e','d','i','t','e','d'};
    if (default_item != 1 || items.size() != (icon ? 8u : 7u) || items[3].text != expected ||
        items[4].value != (popup && calls > 1 ? 2 : 1)) return false;
    const int16_t hit = calls == 1 ? (enabled_icon || invalid_icon_selection ? 8 : 5) : 1;
    if (!host_) {
      items[3].text = {'e','d','i','t','e','d'};
      if (popup) items[4].value = 2;
      result = hit;
      event = {}; event.what = 1;
      return true;
    }
    NSTimer* timer = [NSTimer timerWithTimeInterval:0.03 repeats:NO block:^(NSTimer*) {
      NSWindow* host = titled_window(@"Resource dialog");
      for (NSView* view in guest_content_view(host).subviews) {
        if ([view isKindOfClass:NSTextField.class] && view.tag == 4)
          ((NSTextField*)view).stringValue = @"edited";
      }
      for (NSView* view in guest_content_view(host).subviews) {
        if (popup && hit == 5 && [view isKindOfClass:NSPopUpButton.class] && view.tag == 5) {
          NSPopUpButton* control = (NSPopUpButton*)view;
          if (control.numberOfItems != 3 || [control itemAtIndex:2].enabled) {
            [NSApplication.sharedApplication stopModalWithCode:-1];
            return;
          }
          [control selectItemAtIndex:1];
          ++clicks;
          [NSApplication.sharedApplication sendAction:control.action to:control.target from:control];
          return;
        }
        if ([view isKindOfClass:NSButton.class] && view.tag == hit) {
          ++clicks;
          [(NSButton*)view performClick:nil];
          return;
        }
      }
      [NSApplication.sharedApplication stopModalWithCode:-1];
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
    return host_->run_dialog(window, items, default_item, result, event);
  }
  int draws = 0, calls = 0, clicks = 0;
  bool shown = false, dismissed = false;
  bool styled_label_seen = false;
  bool popup = false;
  bool icon = false, enabled_icon = false, invalid_icon_selection = false, picture = false;
 private:
  ClassicIntegratedPresentation* host_;
};

enum class DialogCase {
  Normal, Missing, Malformed, Unsupported, BadCallback, Colors, ItemColorsOnly, BadItemStyle,
  FilteredUpdates, ResourceRadio, ResourcePopup, BadControl, BadControlProcedure,
  Icon, EnabledIcon, ColorIcon, SystemIcon, SystemColorIcon, MissingIcon, ShortIcon,
  BadIconLength, BadColorIcon, Picture, EnabledPicture
};

int run_resource_dialog(DialogRuntimeBridge& bridge, TestQuickDraw& quickdraw, bool indirect,
                        DialogCase test_case = DialogCase::Normal) {
  Bytes dlog{0,40,0,50,0,220,1,114, 0,1,1,0,0,0, 0,0,0,0, 0x16,0x2e, 15};
  const char* title = "Resource dialog";
  dlog.insert(dlog.end(), title, title + strlen(title));
  Bytes ditl{0,6};
  auto append = [&](uint8_t type, const Bytes& text, uint16_t top, uint16_t left) {
    const size_t p = ditl.size();
    ditl.resize(p + 14 + text.size() + (text.size() & 1));
    for (auto [off, value] : {std::pair{4,top}, {6,left}, {8,uint16_t(top + 20)},
                              {10,uint16_t(left + 90)}}) {
      ditl[p + off] = value >> 8; ditl[p + off + 1] = value;
    }
    ditl[p + 12] = type; ditl[p + 13] = text.size();
    std::copy(text.begin(), text.end(), ditl.begin() + p + 14);
  };
  append(4, {'O','K'}, 140, 210); append(4, {'C','a','n','c','e','l'}, 140, 100);
  append(0x88, {'N','a','m','e',' ','^','0'}, 10, 10);
  append(16, {'b','e','f','o','r','e'}, 40, 10);
  const bool resource_control = test_case == DialogCase::ResourceRadio ||
      test_case == DialogCase::ResourcePopup || test_case == DialogCase::BadControl ||
      test_case == DialogCase::BadControlProcedure;
  append(resource_control ? 7 : 6,
         resource_control ? Bytes{4,76} : Bytes{'C','h','o','i','c','e'}, 70, 10);
  append(0, {}, 100, 10);
  append(0x85, {'D','i','s','a','b','l','e','d'}, 100, 120);
  const bool picture = test_case == DialogCase::Picture || test_case == DialogCase::EnabledPicture;
  const bool icon = test_case >= DialogCase::Icon && !picture;
  const bool image = icon || picture;
  const bool color_icon = test_case == DialogCase::ColorIcon ||
                          test_case == DialogCase::SystemColorIcon;
  const bool system_icon = test_case == DialogCase::SystemIcon ||
                           test_case == DialogCase::SystemColorIcon;
  const bool enabled_icon = test_case == DialogCase::EnabledIcon ||
                            test_case == DialogCase::EnabledPicture;
  const uint8_t image_type = picture ? (enabled_icon ? 64 : 0xc0) :
                                      (enabled_icon ? 32 : 0xa0);
  bridge.icon = image;
  bridge.picture = picture;
  bridge.enabled_icon = enabled_icon;
  if (image) {
    ditl[1] = 7;
    const size_t offset = ditl.size();
    append(image_type,
           test_case == DialogCase::BadIconLength ? Bytes{0} : Bytes{0, 2}, 2, 2);
    ditl[offset + 9] = 30; ditl[offset + 11] = 30;
  }
  if (test_case == DialogCase::Malformed) ditl.pop_back();
  if (test_case == DialogCase::Unsupported) ditl[14] = 7;
  std::vector<uint16_t> guest{
      0,1,0x486d,0xffc0,0xa86e,0xa8fe,0xa912,0xa930,0xa9cc,0x42a7,0xa97b,
      0x3f3c,0x1357};
  auto emit = [&](std::initializer_list<uint16_t> words) {
    guest.insert(guest.end(), words);
  };
  auto check = [&](uint16_t address, uint16_t value) {
    emit({0x0c79,value,0,address,0x6702,0xafff});
  };
  auto call = [&](uint16_t trap) {
    if (indirect) emit({0x303c,trap,0xa746,0x4e90});
    else emit({trap});
  };
  auto string = [&](uint16_t address, const Bytes& bytes) {
    for (size_t i = 0; i < bytes.size(); ++i)
      emit({0x13fc,bytes[i],0,uint16_t(address + i)});
  };
  emit({0x4878,0x4860}); call(0xa874);
  for (bool manager : {true, false}) {
    if (manager) {
      emit({0x4878,0x4864}); call(0xa910);
      emit({0x2479,0,0x4864});
    } else {
      emit({0x247c,2,0,0x2f0a}); call(0xa86f);
    }
    emit({0x2f0a}); call(0xa873);
    emit({0x4878,0x48d0}); call(0xa898);
    emit({0x2c2a,24,0x2e2a,28});
    const Bytes pen{0xff,0xf9,0,9,0,2,0,3,0,10,0xaa,0x55,0x81,0x18,0x24,0x42,0x99,0x66};
    string(0x48a0, pen);
    emit({0x4878,0x48a0}); call(0xa899);
    emit({0x4878,0x48b4}); call(0xa898);
    for (size_t i = 0; i < pen.size(); i += 2)
      check(0x48b4 + i, (uint16_t(pen[i]) << 8) | pen[i + 1]);
    emit({0x3f3c,10,0x3f3c,20}); call(0xa893);
    emit({0x3f3c,0xfffd,0x3f3c,4}); call(0xa894);
    emit({0x4878,0x48b4}); call(0xa89a);
    check(0x48b4,24); check(0x48b6,7);
    emit({0x3f3c,4,0x3f3c,5}); call(0xa89b);
    emit({0x3f3c,9}); call(0xa89c);
    emit({0x4878,0x48b4}); call(0xa898);
    check(0x48b8,5); check(0x48ba,4); check(0x48bc,9);
    call(0xa896);
    emit({0x302a,66,0x0c40,0xffff,0x6702,0xafff});
    call(0xa897);
    call(0xa89e);
    emit({0x4878,0x48b4}); call(0xa898);
    check(0x48b4,24); check(0x48b6,7);
    check(0x48b8,1); check(0x48ba,1); check(0x48bc,8);
    for (uint16_t address : {0x48be,0x48c0,0x48c2,0x48c4}) check(address,0xffff);
    emit({0xbcaa,24,0x6702,0xafff,0xbeaa,28,0x6702,0xafff});
    emit({0x4878,0x48d0}); call(0xa899);
    if (!manager) { emit({0x2f0a}); call(0xa87d); }
  }
  emit({0x2f39,0,0x4860}); call(0xa873);
  string(0x4800, {3,'S','a','m'});
  emit({0x4878,0x4800,0x42a7,0x42a7,0x42a7}); call(0xa98b);
  emit({0x598f,0x3f3c,1234,0x42a7,0x2f3c,0xffff,0xffff}); call(0xa97c);
  emit({0x265f});
  if (test_case == DialogCase::Missing) {
    emit({0x200b,0x6702,0xafff,0x301f,0x0c40,0x1357,0x6702,0xafff,0xa9f4});
    return run_native_window_code(guest, title, quickdraw, bridge);
  }
  emit({0x200b,0x6602,0xafff});
  emit({0x206b,160,0x2008,0x6602,0xafff,0x42a7,0x2f3c,0,32767,0x2f08});
  call(0xa9d1);
  auto get_item = [&](uint16_t number) {
    emit({0x2f0b,0x3f3c,number,0x4878,0x4810,0x4878,0x4814,0x4878,0x4818});
    call(0xa98d);
  };
  if (image) {
    get_item(8);
    check(0x4810, image_type);
    emit({0x2879,0,0x4814});
    emit({0x2f0b,0x3f3c,8,0x3f3c,uint16_t(image_type),
          0x2f0c,0x4878,0x4818});
    call(0xa98e);
  }
  get_item(4);
  string(0x4820, {4,'s','e','e','d'});
  emit({0x2f39,0,0x4814,0x4878,0x4820}); call(0xa98f);
  emit({0x2f0b,0x3f3c,4,0x4267,0x3f3c,32767}); call(0xa97e);
  get_item(5); check(0x4810,resource_control ? 7 : 6);
  check(0x4818,70); check(0x481a,10);
  emit({0x2f39,0,0x4814,0x3f3c,1}); call(0xa963);
  emit({0x558f,0x2f39,0,0x4814}); call(0xa960);
  emit({0x301f,0x0c40,1,0x6702,0xafff});
  string(0x4820, {5,'R','a','d','i','o'});
  emit({0x2f39,0,0x4814,0x4878,0x4820}); call(0xa95f);
  emit({0x2f39,0,0x4814,0x4878,0x4830}); call(0xa95e);
  check(0x4830,0x0552);
  if (test_case == DialogCase::ResourceRadio) {
    emit({0x242b,140,0x23fc,0,0,0,0x49a0,0x23fc,20,60,0,0x49a4,
          0x11fc,0,0x49a8,0x598f,0x2f0b,0x4878,0x49a0,0x4878,0x49a8,
          0x4267,0x4267,0x4267,0x3f3c,1,0x4267,0x42a7});
    call(0xa954);
    emit({0x285f,0x200c,0x6602,0xafff,0x206b,140,0xb1cc,0x6702,0xafff,
          0x2f0c});
    call(0xa955);
    emit({0x202b,140,0xb082,0x6702,0xafff});
    emit({0x598f,0x2f0b,0x4878,0x49a0,0x4878,0x49a8,
          0x4267,0x4267,0x4267,0x3f3c,1,0x4267,0x42a7});
    call(0xa954);
    emit({0x285f,0x200c,0x6602,0xafff});
  }
  get_item(6);
  const std::vector<uint16_t> drawing{
      0x302f,4,0x0c40,6,0x6702,0xafff,
      0x206f,6,0xb1cb,0x6702,0xafff,
      0x4878,0x4880,0xa898,0x4878,0x4880,0xa899,0x5279,0,0x4840,
      0x263c,0,0,0x4e74,6};
  std::vector<uint16_t> filter{0x48e7,0xfffe,0x4cdf,0x7fff,
      0x206f,8,0x0c50,6,0x6600,0,
      0x5279,0,0x4846};
  if (test_case == DialogCase::FilteredUpdates) {
    const std::vector<uint16_t> update{
        0x202f,12,0xb0a8,2,0x6702,0xafff,
        0x2f2f,12,0xa922,
        0x598f,0x3f3c,4321,0xa9bc,0x206f,16,0x4868,16,0xa8f6,
        0x206f,12,0x2f08,0x2f28,122,0xa978,
        0x2f2f,12,0xa923,0x1f7c,1,16,0x4e74,12};
    filter.insert(filter.end(), update.begin(), update.end());
  } else {
    filter.insert(filter.end(), {0x422f,16,0x4e74,12});
  }
  filter[9] = (uint16_t)((filter.size() - 9) * 2);
  const std::vector<uint16_t> mouse_filter{
      0x206f,8,0x0c50,1,0x6702,0xafff,
      0x206f,4,0x30bc,2,0x1f7c,1,16,0x5279,0,0x4842,0x4e74,12};
  filter.insert(filter.end(), mouse_filter.begin(), mouse_filter.end());
  for (auto [address, code] : {std::pair{uint16_t{0x4900},drawing},
                               {uint16_t{0x4980},filter}})
    for (size_t i = 0; i < code.size(); ++i)
      emit({0x33fc,code[i],0,uint16_t(address + 2 * i)});
  emit({0x2f0b,0x3f3c,6,0x4267,0x4878,
        uint16_t(test_case == DialogCase::BadCallback ? 0x4901 : 0x4900),0x4878,0x4818});
  call(0xa98e);
  emit({0x2f0b}); call(0xa981);
  check(0x4840,1);
  emit({0x42a7,0x4878,0x4844}); call(0xa991);
  check(0x4844,enabled_icon ? 8 : 5);
  if (test_case == DialogCase::ResourcePopup) {
    get_item(5);
    emit({0x558f,0x2f39,0,0x4814}); call(0xa960);
    emit({0x301f,0x0c40,2,0x6702,0xafff});
  }
  get_item(4);
  emit({0x2f39,0,0x4814,0x4878,0x4850}); call(0xa990);
  check(0x4850,0x0665);
  emit({0x2f0b}); call(0xa873);
  emit({0x486b,16}); call(0xa928);
  emit({0x4878,0x4980,0x4878,0x4844}); call(0xa991);
  check(0x4844,2); check(0x4842,1); check(0x4840,3); check(0x4846,1);
  emit({0x2f0b}); call(0xa983);
  if (test_case == DialogCase::ResourceRadio)
    emit({0x204c,0xa025,0x0c80,0xffff,0xff91,0x6702,0xafff});
  if (image) {
    emit({0x204c,0xa025});
    emit({0x0c80,uint16_t(color_icon ? 0xffff : 0),
          uint16_t(color_icon ? -111 : picture ? 10 : 128),0x6702,0xafff});
  }
  emit({0x301f,0x0c40,0x1357,0x6702,0xafff,0xa9f4});
  std::vector<GuestResource> resources{{0x444c4f47,1234,dlog},{0x4449544c,5678,ditl}};
  if (picture) resources.push_back({0x50494354,2,Bytes{0,10,0,0,0,0,0,20,0,20}});
  if (icon && test_case != DialogCase::MissingIcon) {
    Bytes bitmap(test_case == DialogCase::ShortIcon ? 127 : 128);
    bitmap.front() = 0x80; bitmap.back() = 1;
    if (system_icon) quickdraw.system_resources.push_back({0x49434f4e, 2, bitmap});
    else resources.push_back({0x49434f4e, 2, bitmap});
    if (color_icon || test_case == DialogCase::BadColorIcon) {
      Bytes color = make_test_color_icon();
      if (test_case == DialogCase::BadColorIcon) color.resize(81);
      if (system_icon) quickdraw.system_resources.push_back({0x6369636e, 2, color});
      else resources.push_back({0x6369636e, 2, color});
    }
  }
  if (resource_control) {
    Bytes control(29);
    auto put = [](Bytes& bytes, size_t at, uint16_t value) {
      bytes[at] = value >> 8; bytes[at + 1] = value;
    };
    put(control, 4, 20); put(control, 6, 90);
    control[10] = 1;
    put(control, 12, 1);
    put(control, 16, 2);
    control[22] = 6;
    std::copy_n("Choice", 6, control.begin() + 23);
    if (test_case == DialogCase::ResourcePopup) {
      put(control, 12, 0); put(control, 14, 42); put(control, 16, 0x0800);
      Bytes menu(15);
      put(menu, 0, 42); menu[13] = 7;
      for (const Bytes title : {Bytes{'O','n','e'}, Bytes{'T','w','o'}, Bytes{'M','u','t','e','d'}}) {
        menu.push_back((uint8_t)title.size());
        menu.insert(menu.end(), title.begin(), title.end());
        menu.insert(menu.end(), 4, 0);
      }
      menu.push_back(0);
      resources.push_back({0x4d454e55,42,menu});
    }
    if (test_case == DialogCase::BadControl) control.resize(22);
    if (test_case == DialogCase::BadControlProcedure) put(control, 16, 32);
    resources.push_back({0x434e544c,1100,control});
  }
  if (test_case == DialogCase::FilteredUpdates)
    resources.push_back({0x50494354,4321,Bytes{0,10,0,0,0,0,0,20,0,20}});
  if (test_case == DialogCase::Colors || test_case == DialogCase::ItemColorsOnly ||
      test_case == DialogCase::BadItemStyle) {
    Bytes colors(16), styles(52);
    auto put = [](Bytes& bytes, size_t at, uint16_t value) {
      bytes[at] = value >> 8; bytes[at + 1] = value;
    };
    for (size_t n = 0; n < 3; ++n) put(colors, 10 + n * 2, 0xcfcf);
    put(styles, 8, 0xa00f); put(styles, 10, 28);
    put(styles, 28, 48); put(styles, 30, 1); put(styles, 32, 18);
    put(styles, 34, 0xffff); put(styles, 44, 0xffff);
    styles[48] = 3; styles[49] = 'T'; styles[50] = 'e'; styles[51] = 's';
    if (test_case == DialogCase::BadItemStyle) put(styles, 10, 50);
    if (test_case != DialogCase::ItemColorsOnly)
      resources.push_back({0x64637462,1234,colors});
    resources.push_back({0x69637462,5678,styles});
  }
  return run_native_window_code(guest, title, quickdraw, bridge, 0, {}, resources);
}

bool test_dialog_icons() {
  for (bool indirect : {false, true}) {
    for (DialogCase test_case : {DialogCase::Icon, DialogCase::EnabledIcon, DialogCase::ColorIcon,
                                DialogCase::SystemIcon, DialogCase::SystemColorIcon,
                                DialogCase::MissingIcon, DialogCase::ShortIcon,
                                DialogCase::BadIconLength, DialogCase::BadColorIcon}) {
      DialogRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      const bool invalid = test_case >= DialogCase::MissingIcon;
      const bool color = test_case == DialogCase::ColorIcon ||
                         test_case == DialogCase::SystemColorIcon;
      const int result = run_resource_dialog(bridge, quickdraw, indirect, test_case);
      if (result != (invalid ? 126 : 0) || bridge.calls != (invalid ? 0 : 2) ||
          (!invalid && (!bridge.dismissed || bridge.draws != 3 ||
                        quickdraw.alert_icon_drawn() != !color ||
                        quickdraw.alert_color_icon_drawn() != color))) {
        std::fprintf(stderr, "dialog icon case %d indirect=%d failed: result=%d calls=%d draws=%d\n",
                     (int)test_case, indirect, result, bridge.calls, bridge.draws);
        return false;
      }
    }
    DialogRuntimeBridge bridge;
    bridge.invalid_icon_selection = true;
    TestQuickDraw quickdraw;
    if (run_resource_dialog(bridge, quickdraw, indirect, DialogCase::Icon) != 126 ||
        bridge.calls != 1) {
      std::fprintf(stderr, "disabled dialog icon selection was accepted\n");
      return false;
    }
  }
  return true;
}

bool test_dialog_pictures(ClassicIntegratedPresentation& presenter) {
  for (bool indirect : {false, true}) {
    for (DialogCase test_case : {DialogCase::Picture, DialogCase::EnabledPicture}) {
      DialogRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      if (run_resource_dialog(bridge, quickdraw, indirect, test_case) != 0 ||
          bridge.calls != 2 || !bridge.dismissed || !quickdraw.pictures_drawn()) {
        std::fprintf(stderr, "dialog picture case %d indirect=%d failed\n", (int)test_case, indirect);
        return false;
      }
    }
    DialogRuntimeBridge bridge;
    bridge.invalid_icon_selection = true;
    TestQuickDraw quickdraw;
    if (run_resource_dialog(bridge, quickdraw, indirect, DialogCase::Picture) != 126 ||
        bridge.calls != 1) {
      std::fprintf(stderr, "disabled dialog picture selection was accepted\n");
      return false;
    }
  }
  DialogRuntimeBridge bridge(&presenter);
  TestQuickDraw quickdraw;
  if (run_resource_dialog(bridge, quickdraw, false, DialogCase::EnabledPicture) != 0 ||
      bridge.clicks != 2 || !bridge.dismissed || !quickdraw.pictures_drawn()) {
    std::fprintf(stderr, "native dialog picture activation failed\n");
    return false;
  }
  ClassicIntegratedWindow dialog;
  dialog.guest_id = 0xf125;
  dialog.title = {'P','i','c','t','u','r','e'};
  dialog.bounds = {40, 30, 140, 230};
  dialog.visible = true;
  dialog.dialog = true;
  ClassicIntegratedAlertItem picture{1, 0, true, {0, 0, 100, 200}, {}};
  if (!presenter.synchronize(640, 480, std::span(&dialog, 1), {}, {}, {})) return false;
  NSTimer* timer = [NSTimer timerWithTimeInterval:0.03 repeats:NO block:^(NSTimer*) {
    NSWindow* window = titled_window(@"Picture");
    for (NSView* view in guest_content_view(window).subviews) {
      if ([view isKindOfClass:NSButton.class] && view.tag == 1) {
        [(NSButton*)view performClick:nil];
        return;
      }
    }
    [NSApplication.sharedApplication stopModalWithCode:-1];
  }];
  [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
  int16_t selected = 0;
  ClassicInputEvent event;
  const bool hit = presenter.run_dialog(dialog.guest_id, std::span(&picture, 1), 1, selected, event);
  return hit && selected == 1 && event.what == 1 && event.h == 130 && event.v == 90 &&
         presenter.synchronize(640, 480, {}, {}, {}, {});
}

bool test_dialog_colors() {
  for (const auto test_case : {DialogCase::Colors, DialogCase::ItemColorsOnly,
                               DialogCase::BadItemStyle}) {
    TestQuickDraw quickdraw;
    DialogRuntimeBridge bridge;
    const int result = run_resource_dialog(bridge, quickdraw, false, test_case);
    if (test_case == DialogCase::BadItemStyle) {
      if (result != 126 || bridge.calls) return false;
      continue;
    }
    if (result || bridge.calls != 2 || !bridge.dismissed) return false;
    if (test_case == DialogCase::ItemColorsOnly) {
      if (quickdraw.styled_draws || bridge.styled_label_seen) return false;
      continue;
    }
    const std::array<uint16_t, 3> gray{0xcfcf, 0xcfcf, 0xcfcf};
    if (quickdraw.styled_draws < 3 || !bridge.styled_label_seen ||
        quickdraw.styled_text != Bytes({'N','a','m','e',' ','S','a','m'}) ||
        quickdraw.requested_font != Bytes({3,'T','e','s'}) ||
        quickdraw.drawn_style.size != 18 || quickdraw.drawn_style.face != 1 ||
        quickdraw.styled_foreground != std::array<uint16_t, 3>{0xffff, 0, 0} ||
        quickdraw.styled_background != std::array<uint16_t, 3>{0, 0, 0xffff} ||
        quickdraw.styled_scrap.size() != 22 || quickdraw.styled_scrap[14] != 0 ||
        quickdraw.styled_scrap[15] != 18 ||
        std::find(quickdraw.erased_backgrounds.begin(), quickdraw.erased_backgrounds.end(),
                  gray) == quickdraw.erased_backgrounds.end()) return false;
  }
  return true;
}

bool test_dialog_updates() {
  for (const auto test_case : {DialogCase::Normal, DialogCase::FilteredUpdates}) {
    TestQuickDraw quickdraw;
    DialogRuntimeBridge bridge;
    if (run_resource_dialog(bridge, quickdraw, false, test_case) ||
        bridge.calls != 2 || !bridge.dismissed ||
        quickdraw.pictures_drawn() != (test_case == DialogCase::FilteredUpdates ? 1u : 0u)) {
      std::fprintf(stderr, "dialog update filter or default redraw failed\n");
      return false;
    }
  }
  return true;
}

bool test_dialog_controls(const char* executable, ClassicIntegratedPresentation* existing = nullptr) {
  for (const auto test_case : {DialogCase::ResourceRadio, DialogCase::ResourcePopup,
                               DialogCase::BadControl, DialogCase::BadControlProcedure}) {
    std::string error;
    auto host = test_case == DialogCase::ResourcePopup && !existing
        ? create_classic_integrated_presentation(executable, -1, {}, error) : nullptr;
    if (test_case == DialogCase::ResourcePopup && !host && !existing) {
      std::fprintf(stderr, "resource popup presenter initialization failed: %s\n", error.c_str());
      return false;
    }
    TestQuickDraw quickdraw;
    DialogRuntimeBridge bridge(host ? host.get() :
        (test_case == DialogCase::ResourcePopup ? existing : nullptr));
    bridge.popup = test_case == DialogCase::ResourcePopup;
    const int result = run_resource_dialog(bridge, quickdraw, false, test_case);
    const bool invalid = test_case == DialogCase::BadControl ||
                         test_case == DialogCase::BadControlProcedure;
    if (invalid ? (result != 126 || bridge.calls) :
        (result || bridge.calls != 2 || !bridge.dismissed || (bridge.popup && bridge.clicks != 2))) {
      std::fprintf(stderr, "resource-backed dialog control failed: result=%d calls=%d %s\n",
                   result, bridge.calls, error.c_str());
      return false;
    }
  }
  return true;
}

int run_color_icon_guest(ClassicIntegratedPresentation& bridge, TestQuickDraw& quickdraw) {
  Bytes icon(112);
  auto put16 = [&](size_t p, uint16_t value) { icon[p] = value >> 8; icon[p + 1] = value; };
  put16(4, 0x8001); put16(10, 2); put16(12, 2);
  put16(32, 1); put16(34, 1); put16(36, 1);
  put16(54, 1); put16(60, 2); put16(62, 2);
  put16(68, 1); put16(74, 2); put16(76, 2);
  icon[82] = 0x80; icon[83] = 0x40; icon[84] = 0x80; icon[85] = 0x40;
  put16(92, 1);
  icon[110] = 0x80; icon[111] = 0x40;
  const std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x598f, 0x3f3c, 128, 0xaa1e, 0x265f,
      0x23fc, 40, 40, 0, 0x4800, 0x23fc, 44, 44, 0, 0x4804,
      0x2f3c, 0, 0x4800, 0x2f0b, 0xaa1f,
      0x2f0b, 0xaa25, 0xa9f4};
  return run_native_window_code(guest, "Icon", quickdraw, bridge, 0, icon);
}

int run_select_window_guest(ClassicIntegratedPresentation& bridge, TestQuickDraw& quickdraw) {
  const std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x265f,
      0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x285f,
      0x2f0b, 0xa91f,
      0x2038, 0x09d6, 0xb08b, 0x6702, 0xafff,
      0x204b, 0x2028, 144, 0xb08c, 0x6702, 0xafff,
      0x598f, 0xa924, 0x201f, 0xb08b, 0x6702, 0xafff,
      0x2f0b, 0xa916,
      0x303c, 0xa91f, 0xa746, 0x2448, 0x2f0b, 0x4e92,
      0x0c2b, 0, 110, 0x6702, 0xafff,
      0x598f, 0xa924, 0x201f, 0xb08b, 0x6702, 0xafff,
      0x2f0b, 0xa915,
      0x2f0b, 0xa914, 0x2f0c, 0xa914, 0xa9f4};
  return run_native_window_code(guest, "Select", quickdraw, bridge);
}

int run_dispose_background_window_guest(ClassicIntegratedPresentation& bridge,
                                        TestQuickDraw& quickdraw) {
  const std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x265f,
      0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x285f,
      0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x245f,
      0x2f0c, 0xa914,
      0x2038, 0x09d6, 0xb08a, 0x6702, 0xafff,
      0x204a, 0x2028, 144, 0xb08b, 0x6702, 0xafff,
      0x598f, 0xa924, 0x201f, 0xb08a, 0x6702, 0xafff,
      0x2f0a, 0xa916,
      0x598f, 0xa924, 0x201f, 0xb08b, 0x6702, 0xafff,
      0x2f0a, 0xa914,
      0x2038, 0x09d6, 0xb08b, 0x6702, 0xafff,
      0x2f0b, 0xa914, 0xa9f4};
  return run_native_window_code(guest, "Dispose", quickdraw, bridge);
}

int run_window_activation_guest(ClassicIntegratedPresentation& bridge, TestQuickDraw& quickdraw) {
  std::vector<uint16_t> guest{0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912};
  auto emit = [&](std::initializer_list<uint16_t> words) {
    guest.insert(guest.end(), words);
  };
  auto create = [&](uint16_t pop_address_register) {
    emit({0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd,
          pop_address_register});
  };
  auto event = [&](uint16_t trap, uint16_t mask, int address_register, int active) {
    emit({0x558f, 0x3f3c, mask, 0x4878, 0x4800, trap,
          0x101f, 0x0c00, (uint16_t)(address_register >= 0), 0x6702, 0xafff});
    if (address_register < 0) return;
    emit({0x0c78, 8, 0x4800, 0x6702, 0xafff,
          0x2038, 0x4802, (uint16_t)(0xb088 + address_register), 0x6702, 0xafff,
          0x3038, 0x480e, 0x0240, 1, 0x0c40, (uint16_t)active, 0x6702, 0xafff});
  };
  create(0x265f); // A3
  // An OS queue event must not outrank a Toolbox activation.
  emit({0x42b8, 0x4900, 0x31fc, 1, 0x4906,
        0x21fc, 0, 0x4900, 0x014c, 0x21fc, 0, 0x4900, 0x0150,
        0x303c, 0x0100, 0x41f8, 0x4800, 0xa030,
        0x0c80, 0xffff, 0xffff, 0x6702, 0xafff});
  // OSEventAvail ignores Window Manager events. Toolbox EventAvail peeks twice,
  // while a zero mask leaves the activation pending.
  event(0xa971, 0xffff, 3, 1);
  event(0xa970, 0, -1, 0);
  event(0xa971, 0x100, 3, 1);
  emit({0x558f, 0x3f3c, 0xffff, 0x4878, 0x4800, 0x42a7, 0x42a7, 0xa860,
        0x101f, 0x0c00, 1, 0x6702, 0xafff,
        0x0c78, 8, 0x4800, 0x6702, 0xafff,
        0x2038, 0x4802, 0xb08b, 0x6702, 0xafff});
  emit({0x558f, 0x3f3c, 2, 0x4878, 0x4800, 0xa970,
        0x101f, 0x0c00, 1, 0x6702, 0xafff,
        0x0c78, 1, 0x4800, 0x6702, 0xafff});
  event(0xa970, 0x100, -1, 0);
  create(0x285f); // A4
  event(0xa971, 0x100, 3, 0);
  event(0xa970, 0x100, 3, 0);
  event(0xa971, 0x100, 4, 1);
  event(0xa970, 0x100, 4, 1);
  // Returning to the already delivered front before polling cancels the transition.
  emit({0x2f0b, 0xa91f, 0x2f0c, 0xa91f});
  event(0xa970, 0x100, -1, 0);
  emit({0x2f0b, 0xa91f});
  event(0xa970, 0x100, 4, 0);
  // A new selection between the two events replaces the pending activation.
  emit({0x2f0c, 0xa91f});
  event(0xa970, 0x100, 4, 1);
  // Hiding and showing a background window must not select it.
  emit({0x2f0b, 0xa916, 0x2f0b, 0xa915,
        0x598f, 0xa924, 0x201f, 0xb08c, 0x6702, 0xafff});
  event(0xa970, 0x100, -1, 0);
  // Hiding the front window exposes the next one without changing the list.
  emit({0x2f0c, 0xa916});
  emit({0x2038, 0x09d6, 0xb08c, 0x6702, 0xafff,
        0x204c, 0x2028, 144, 0xb08b, 0x6702, 0xafff,
        0x598f, 0xa924, 0x201f, 0xb08b, 0x6702, 0xafff});
  event(0xa970, 0x100, 4, 0);
  event(0xa970, 0x100, 3, 1);
  emit({0x2f0c, 0xa915});
  event(0xa970, 0x100, 3, 0);
  event(0xa970, 0x100, 4, 1);
  // Draw into the re-shown window where it overlaps the other window.
  emit({0x2f0c, 0xa873, 0x3f3c, 20, 0x3f3c, 20, 0xa893,
        0x31fc, 0x0141, 0x4900, 0x4878, 0x4900, 0xa884});
  emit({0x2f0c, 0xa91f});
  event(0xa970, 0x100, -1, 0);
  emit({0x2f0c, 0xa916});
  event(0xa970, 0x100, 4, 0);
  event(0xa970, 0x100, 3, 1);
  emit({0x2f0c, 0xa91f, 0x0c2c, 0, 110, 0x6702, 0xafff});
  event(0xa970, 0x100, 3, 0);
  event(0xa970, 0x100, 4, 1);
  emit({0x2f0c, 0xa915});
  event(0xa970, 0x100, -1, 0);
  // A never-delivered front window must not leave a dangling event.
  create(0x245f); // A2
  emit({0x2f0a, 0xa914});
  event(0xa970, 0x100, -1, 0);
  create(0x245f);
  event(0xa970, 0x100, 4, 0);
  emit({0x2f0a, 0xa914});
  event(0xa970, 0x100, 4, 1);
  // Disposing the active window skips an event referencing freed storage.
  emit({0x2f0c, 0xa914});
  event(0xa970, 0x100, 3, 1);
  emit({0x2f0b, 0xa916, 0x2f0b, 0xa915});
  event(0xa970, 0x100, -1, 0);
  emit({0x2f0b, 0xa916});
  event(0xa970, 0x100, 3, 0);
  emit({0x2f0b, 0xa915});
  event(0xa970, 0x100, 3, 1);
  emit({0x2f0b, 0xa914, 0xa9f4});
  return run_native_window_code(std::move(guest), "Activation", quickdraw, bridge);
}

int run_palette_update_guest(ClassicIntegratedPresentation& bridge, ClassicQuickDraw& quickdraw) {
  std::vector<uint16_t> guest{0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912};
  auto emit = [&](std::initializer_list<uint16_t> words) {
    guest.insert(guest.end(), words);
  };
  auto clear_update = [&](uint16_t push_window) {
    emit({push_window, 0xa922, push_window, 0xa923});
  };
  auto update_event = [&](int address_register) {
    emit({0x558f, 0x3f3c, 0x40, 0x4878, 0x4800, 0xa970,
          0x101f, 0x0c00, (uint16_t)(address_register >= 0), 0x6702, 0xafff});
    if (address_register >= 0)
      emit({0x2038, 0x4802, (uint16_t)(0xb088 + address_register), 0x6702, 0xafff});
  };
  auto set_color = [&](uint16_t push_palette, uint16_t red) {
    emit({0x31fc, red, 0x4900, 0x42b8, 0x4902,
          push_palette, 0x3f3c, 0, 0x4878, 0x4900, 0xaa9c});
  };
  emit({0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x265f});
  clear_update(0x2f0b);
  emit({0x598f, 0x3f3c, 1, 0x42a7, 0x3f3c, 4, 0x3f3c, 0, 0xaa91, 0x245f});
  set_color(0x2f0a, 0x1234);
  emit({0x2f0b, 0x2f0a, 0x3f3c, 0x8000, 0xaa95});
  update_event(-1);
  emit({0x2f0b, 0x2f0a, 0x3f3c, 0xc000, 0xaa95});
  update_event(-1);
  set_color(0x2f0a, 0x5678);
  emit({0x2f0b, 0xaa94});
  update_event(3);
  clear_update(0x2f0b);
  emit({0x2f0b, 0xaa94});
  update_event(-1);
  // The legacy false Boolean still requests foreground updates.
  emit({0x2f0b, 0x2f0a, 0x3f3c, 0x0008, 0xaa95,
        0x558f, 0x2f0a, 0x303c, 0x0417, 0xaaa2,
        0x301f, 0x0c40, 0xc000, 0x6702, 0xafff});

  // A background window receives color updates only when its policy permits.
  emit({0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x285f,
        0x598f, 0x3f3c, 1, 0x42a7, 0x3f3c, 4, 0x3f3c, 0, 0xaa91, 0x2c5f,
        0x2f0b, 0x2f0e, 0x3f3c, 0xa000, 0xaa95,
        0x598f, 0x3f3c, 1, 0x42a7, 0x3f3c, 4, 0x3f3c, 0, 0xaa91, 0x2a5f});
  set_color(0x2f0d, 0x2345);
  emit({0x2f0c, 0x2f0d, 0x3f3c, 0xc000, 0xaa95});
  clear_update(0x2f0c);
  clear_update(0x2f0b);
  set_color(0x2f0d, 0x6789);
  emit({0x2f0c, 0xaa94});
  update_event(4);
  clear_update(0x2f0c);
  update_event(3);
  clear_update(0x2f0b);
  emit({0x2f0b, 0x2f0e, 0x3f3c, 0xc000, 0xaa95});
  set_color(0x2f0d, 0x789a);
  emit({0x2f0c, 0xaa94});
  update_event(4);
  clear_update(0x2f0c);
  update_event(-1);
  emit({0x2f0c, 0xa914, 0x2f0b, 0xa914, 0xa9f4});
  return run_native_window_code(std::move(guest), "Palette", quickdraw, bridge);
}

int run_multiwindow_update_guest(ClassicIntegratedPresentation& bridge, TestQuickDraw& quickdraw) {
  const std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x265f,
      0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x285f,
      // The newest window's update precedes the older window's update.
      0x558f, 0x3f3c, 0x40, 0x4878, 0x4800, 0xa971,
      0x101f, 0x0c00, 1, 0x6702, 0xafff,
      0x2038, 0x4802, 0xb08c, 0x6702, 0xafff,
      0x2f0c, 0xa922, 0x2f0c, 0xa923,
      0x558f, 0x3f3c, 0x40, 0x4878, 0x4800, 0xa970,
      0x101f, 0x0c00, 1, 0x6702, 0xafff,
      0x2038, 0x4802, 0xb08b, 0x6702, 0xafff,
      0x2f0b, 0xa922, 0x2f0b, 0xa923,
      0x558f, 0x3f3c, 0x40, 0x4878, 0x4800, 0xa970,
      0x101f, 0x0c00, 0, 0x6702, 0xafff,
      // Invalidating the older current port must also deliver its update.
      0x2f0b, 0xa873,
      0x23fc, 0, 0, 0, 0x4810, 0x23fc, 10, 10, 0, 0x4814,
      0x4878, 0x4810, 0xa928,
      0x558f, 0x3f3c, 0x40, 0x4878, 0x4800, 0xa971,
      0x101f, 0x0c00, 1, 0x6702, 0xafff,
      0x2038, 0x4802, 0xb08b, 0x6702, 0xafff,
      0x2f0b, 0xa916,
      0x558f, 0x3f3c, 0x40, 0x4878, 0x4800, 0xa970,
      0x101f, 0x0c00, 0, 0x6702, 0xafff,
      0x2f0b, 0xa915,
      0x558f, 0x3f3c, 0x40, 0x4878, 0x4800, 0xa970,
      0x101f, 0x0c00, 1, 0x6702, 0xafff,
      0x2038, 0x4802, 0xb08b, 0x6702, 0xafff,
      0x2f0b, 0xa922, 0x2f0b, 0xa923,
      // Switch back to a previously saved visibility region.
      0x2f0c, 0xa922, 0x2f0c, 0xa923,
      // Hit-test front-to-back, then find the older window after moving the front one.
      0x558f, 0x2f3c, 60, 60, 0x4878, 0x4820, 0xa92c,
      0x301f, 0x0c40, 3, 0x6702, 0xafff,
      0x2038, 0x4820, 0xb08c, 0x6702, 0xafff,
      0x2f0c, 0x3f3c, 300, 0x3f3c, 40, 0x3f3c, 0, 0xa91b,
      0x558f, 0x2f3c, 60, 60, 0x4878, 0x4820, 0xa92c,
      0x301f, 0x0c40, 3, 0x6702, 0xafff,
      0x2038, 0x4820, 0xb08b, 0x6702, 0xafff,
      0x558f, 0x2f3c, 60, 310, 0x4878, 0x4820, 0xa92c,
      0x301f, 0x0c40, 3, 0x6702, 0xafff,
      0x2038, 0x4820, 0xb08c, 0x6702, 0xafff,
      0x2f0c, 0xa914, 0x2f0b, 0xa914, 0xa9f4};
  return run_native_window_code(guest, "Updates", quickdraw, bridge);
}

int run_native_geometry_guest(NativeGeometryRuntimeBridge& bridge,
                              ClassicQuickDraw& quickdraw) {
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&guest](uint16_t word) { guest.push_back(word); };
  auto fail_if = [&] {
    emit(0x6702); emit(0xafff);
  };
  auto check_word = [&](uint16_t address, uint16_t expected) {
    emit(0x3038); emit(address);
    emit(0x0c40); emit(expected);
    fail_if();
  };
  auto check_long_address_word = [&](uint32_t address, uint16_t expected) {
    emit(0x3039); emit((uint16_t)(address >> 16)); emit((uint16_t)address);
    emit(0x0c40); emit(expected);
    fail_if();
  };
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0x42a7); // reserve the GetNewCWindow result slot
  emit(0x3f3c); emit(100);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x2f3c); emit(0xffff); emit(0xffff);
  emit(0xa9bd);
  emit(0x201f); emit(0x23c0); emit(0x00e8); emit(0x0020);
  emit(0x2f39); emit(0x00e8); emit(0x0020); emit(0xa922);
  emit(0x2f39); emit(0x00e8); emit(0x0020); emit(0xa923);
  emit(0x2f39); emit(0x00e8); emit(0x0020); emit(0xa873);
  emit(0x33fc); emit(60); emit(0); emit(0x4870);
  emit(0x33fc); emit(70); emit(0); emit(0x4872);
  emit(0x2f3c); emit(0); emit(0x4870); emit(0xa870);
  emit(0x3038); emit(0x4870); emit(0x33c0); emit(0); emit(0x4874);
  emit(0x3038); emit(0x4872); emit(0x33c0); emit(0); emit(0x4876);
  emit(0x558f); emit(0x3f3c); emit(0x0040);
  emit(0x2f3c); emit(0x00e8); emit(0);
  emit(0x2f3c); emit(0); emit(120);
  emit(0x2f3c); emit(0); emit(0); emit(0xa860);
  emit(0x101f); emit(0x0c00); emit(1); fail_if();
  emit(0x33fc); emit(60); emit(0); emit(0x4870);
  emit(0x33fc); emit(70); emit(0); emit(0x4872);
  emit(0x2f3c); emit(0); emit(0x4870); emit(0xa870);
  emit(0x3038); emit(0x4870); emit(0xb078); emit(0x4874);
  emit(0x660c); emit(0x3038); emit(0x4872);
  emit(0xb078); emit(0x4876); emit(0x6702); emit(0xafff);
  emit(0x2f3c); emit(0); emit(0x4870); emit(0xa871);
  check_word(0x4870, 60);
  check_word(0x4872, 70);
  emit(0x3f3c); emit(70); emit(0x3f3c); emit(60); emit(0xa893);
  emit(0x3f3c); emit(70); emit(0x3f3c); emit(60); emit(0xa891);
  check_long_address_word(0x00e80000, 6);
  emit(0x2079); emit(0x00e8); emit(0x0020);
  // portRect stays local: (0,0) is the content's top-left after a host resize.
  emit(0x0c68); emit(115); emit(20); fail_if();
  emit(0x0c68); emit(170); emit(22); fail_if();
  emit(0xa9f4);
  return run_native_window_code(std::move(guest), "Geometry", quickdraw, bridge);
}

size_t visible_native_windows(NSString* title) {
  size_t count = 0;
  for (NSWindow* window in NSApplication.sharedApplication.windows)
    if (window.isVisible && [window.title isEqualToString:title]) ++count;
  return count;
}

class NativeLifecycleRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  explicit NativeLifecycleRuntimeBridge(ClassicIntegratedPresentation& host, bool request_close = false)
      : host_(host), request_close_(request_close) {}

  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> color_table) override {
    if (!host_.synchronize(width, height, windows, menus, pixels, color_table)) return false;
    if (request_close_ && !close_sent_ && !windows.empty() && windows[0].visible) {
      NSWindow* window = titled_window(@"Lifecycle");
      if (!window) return false;
      [window performClose:nil];
      close_sent_ = true;
      stayed_open_ = window.isVisible;
    }
    size_t visible = 0;
    for (const auto& guest : windows) visible += guest.visible;
    if (visible == 2) {
      both_shown_ = both_shown_ || visible_native_windows(@"Lifecycle") == 2;
    } else if (both_shown_ && windows.size() == 1 && visible == 1) {
      ++syncs_after_disposal_;
      NSWindow* main = titled_window(@"Lifecycle");
      main_kept_ = (syncs_after_disposal_ == 1 || main_kept_) && main && main.isVisible &&
          windows[0].titled && (main.styleMask & NSWindowStyleMaskTitled) &&
          visible_native_windows(@"Lifecycle") == 1;
    }
    return true;
  }
  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                   bool& found) override {
    return host_.input_event(mask, consume, event, found);
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    return host_.take_menu_selection(result, found);
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest& request,
                             bool& found) override {
    return host_.take_geometry_request(request, found);
  }
  bool key_state(std::array<uint8_t, 16>& keys) override {
    return host_.key_state(keys);
  }
  bool take_close_request(bool& requested) override {
    if (!host_.take_close_request(requested)) return false;
    close_requested_ = close_requested_ || requested;
    return true;
  }
  void set_idle_callback(std::function<void()> callback) override {
    host_.set_idle_callback(std::move(callback));
  }
  bool both_shown() const { return both_shown_; }
  bool main_kept() const { return main_kept_; }
  int syncs_after_disposal() const { return syncs_after_disposal_; }
  bool close_requested() const { return close_requested_; }
  bool close_sent() const { return close_sent_; }
  bool stayed_open() const { return stayed_open_; }

 private:
  ClassicIntegratedPresentation& host_;
  bool both_shown_ = false;
  bool main_kept_ = false;
  bool close_requested_ = false;
  bool request_close_ = false;
  bool close_sent_ = false;
  bool stayed_open_ = false;
  int syncs_after_disposal_ = 0;
};

int run_native_close_guest(NativeLifecycleRuntimeBridge& bridge, ClassicQuickDraw& quickdraw) {
  const std::vector<uint16_t> guest{
      0, 1, 0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
      0x598f, 0x3f3c, 100, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x265f,
      0x558f, 0x3f3c, 2, 0x4878, 0x4800, 0x2f3c, 0, 120, 0x42a7, 0xa860,
      0x101f, 0x0c00, 1, 0x6702, 0xafff,
      0x558f, 0x2f38, 0x480a, 0x4878, 0x4820, 0xa92c,
      0x301f, 0x0c40, 6, 0x6702, 0xafff,
      0x2038, 0x4820, 0xb08b, 0x6702, 0xafff,
      0x558f, 0x2f0b, 0x2f38, 0x480a, 0xa91e,
      0x101f, 0x0c00, 1, 0x6702, 0xafff,
      0x0c2b, 1, 110, 0x6702, 0xafff,
      0x2f0b, 0xa914, 0xa9f4};
  return run_native_window_code(guest, "Lifecycle", quickdraw, bridge);
}

// Two windows from one WIND; the guest disposes the second and keeps polling events.
int run_native_lifecycle_guest(NativeLifecycleRuntimeBridge& bridge,
                               ClassicQuickDraw& quickdraw) {
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&guest](uint16_t word) { guest.push_back(word); };
  auto get_new_window = [&](uint16_t destination) {
    emit(0x42a7); emit(0x3f3c); emit(100);
    emit(0x2f3c); emit(0); emit(0);
    emit(0x2f3c); emit(0xffff); emit(0xffff);
    emit(0xa9bd);
    emit(0x201f); emit(0x6602); emit(0xafff);
    emit(0x23c0); emit(0); emit(destination);
  };
  auto null_event = [&] {
    emit(0x558f); emit(0x3f3c); emit(0);
    emit(0x2f3c); emit(0); emit(0x4900);
    emit(0x2f3c); emit(0); emit(3);
    emit(0x2f3c); emit(0); emit(0); emit(0xa860);
    emit(0x101f);
  };
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  get_new_window(0x4880);
  get_new_window(0x4884);
  null_event();
  emit(0x2f39); emit(0); emit(0x4884); emit(0xa914);
  for (int i = 0; i < 3; ++i) null_event();
  emit(0x2079); emit(0); emit(0x4880);
  emit(0x4a28); emit(110); emit(0x6602); emit(0xafff);
  emit(0xa9f4);
  return run_native_window_code(std::move(guest), "Lifecycle", quickdraw, bridge);
}

// A plainDBox (procID 2) window has no title bar: it is shown borderless, exactly at its bounds.
class NativeDialogRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  explicit NativeDialogRuntimeBridge(ClassicIntegratedPresentation& host) : host_(host) {}

  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> color_table) override {
    if (!host_.synchronize(width, height, windows, menus, pixels, color_table)) return false;
    for (const auto& guest : windows) {
      if (!guest.visible) continue;
      NSWindow* native = titled_window(@"Panel");
      if (!native || !native.isVisible) continue;
      seen_ = true;
      untitled_ = untitled_ || !guest.titled;
      const NSRect content = [NSWindow contentRectForFrameRect:native.frame
                                                     styleMask:native.styleMask];
      const CGFloat scale = NSWidth(content) / (guest.bounds[3] - guest.bounds[1]);
      borderless_ = native.styleMask == NSWindowStyleMaskBorderless &&
          NSEqualRects(content, native.frame) && scale > 0 &&
          std::abs(NSHeight(content) - (guest.bounds[2] - guest.bounds[0]) * scale) < 1;
    }
    return true;
  }
  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                   bool& found) override {
    return host_.input_event(mask, consume, event, found);
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    return host_.take_menu_selection(result, found);
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest& request,
                             bool& found) override {
    return host_.take_geometry_request(request, found);
  }
  bool key_state(std::array<uint8_t, 16>& keys) override {
    return host_.key_state(keys);
  }
  bool take_close_request(bool& requested) override {
    return host_.take_close_request(requested);
  }
  void set_idle_callback(std::function<void()> callback) override {
    host_.set_idle_callback(std::move(callback));
  }
  bool seen() const { return seen_; }
  bool untitled() const { return untitled_; }
  bool borderless() const { return borderless_; }

 private:
  ClassicIntegratedPresentation& host_;
  bool seen_ = false;
  bool untitled_ = false;
  bool borderless_ = false;
};

int run_native_dialog_guest(NativeDialogRuntimeBridge& bridge, ClassicQuickDraw& quickdraw) {
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&guest](uint16_t word) { guest.push_back(word); };
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0x42a7); emit(0x3f3c); emit(100);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x2f3c); emit(0xffff); emit(0xffff);
  emit(0xa9bd);
  emit(0x201f); emit(0x6602); emit(0xafff);
  for (int i = 0; i < 3; ++i) {
    emit(0x558f); emit(0x3f3c); emit(0);
    emit(0x2f3c); emit(0); emit(0x4900);
    emit(0x2f3c); emit(0); emit(3);
    emit(0x2f3c); emit(0); emit(0); emit(0xa860);
    emit(0x101f);
  }
  emit(0xa9f4);
  return run_native_window_code(std::move(guest), "Panel", quickdraw, bridge, 2);
}

// Records how a guest window moving between the top of the screen (under the menu bar) and an
// inset position is presented, as an application hiding and showing its background does.
class NativeBandRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  explicit NativeBandRuntimeBridge(ClassicIntegratedPresentation& host) : host_(host) {}

  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> color_table) override {
    if (!host_.synchronize(width, height, windows, menus, pixels, color_table)) return false;
    for (const auto& guest : windows) {
      if (!guest.visible) continue;
      NSWindow* native = titled_window(@"Band2");
      if (!native || !native.isVisible) continue;
      const NSRect content = [NSWindow contentRectForFrameRect:native.frame
                                                     styleMask:native.styleMask];
      const CGFloat scale = NSWidth(content) / (guest.bounds[3] - guest.bounds[1]);
      if (std::abs(NSHeight(content) -
                   (guest.bounds[2] - guest.bounds[0] - guest.hidden_top) * scale) >= 1)
        ++mismatches_;
      if (guest.bounds == std::array<int16_t, 4>{0, 0, 480, 640})
        ++(guest.hidden_top == 20 ? full_ : guest.hidden_top == 0 ? bare_ : mismatches_);
      else if (guest.bounds == std::array<int16_t, 4>{36, 52, 444, 588})
        ++(guest.hidden_top == 0 ? inset_ : mismatches_);
    }
    return true;
  }
  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                   bool& found) override {
    return host_.input_event(mask, consume, event, found);
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    return host_.take_menu_selection(result, found);
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest& request,
                             bool& found) override {
    if (!host_.take_geometry_request(request, found)) return false;
    requests_ += found;
    return true;
  }
  bool key_state(std::array<uint8_t, 16>& keys) override {
    return host_.key_state(keys);
  }
  bool take_close_request(bool& requested) override {
    return host_.take_close_request(requested);
  }
  void set_idle_callback(std::function<void()> callback) override {
    host_.set_idle_callback(std::move(callback));
  }
  int full() const { return full_; }
  int inset() const { return inset_; }
  int bare() const { return bare_; }
  int mismatches() const { return mismatches_; }
  int requests() const { return requests_; }

 private:
  ClassicIntegratedPresentation& host_;
  int full_ = 0;
  int inset_ = 0;
  int bare_ = 0;
  int mismatches_ = 0;
  int requests_ = 0;
};

int run_native_band_guest(NativeBandRuntimeBridge& bridge, ClassicQuickDraw& quickdraw) {
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&guest](uint16_t word) { guest.push_back(word); };
  auto wait_event = [&] {
    emit(0x558f); emit(0x3f3c); emit(0);
    emit(0x2f3c); emit(0); emit(0x4900);
    emit(0x2f3c); emit(0); emit(3);
    emit(0x2f3c); emit(0); emit(0); emit(0xa860);
    emit(0x101f);
  };
  auto place = [&](uint16_t h, uint16_t v, uint16_t width, uint16_t height) {
    emit(0x2f39); emit(0x00e8); emit(0x0020);
    emit(0x3f3c); emit(h); emit(0x3f3c); emit(v); emit(0x1f3c); emit(1);
    emit(0xa91b);
    emit(0x2f39); emit(0x00e8); emit(0x0020);
    emit(0x3f3c); emit(width); emit(0x3f3c); emit(height); emit(0x1f3c); emit(1);
    emit(0xa91d);
    wait_event();
  };
  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0x42a7); emit(0x3f3c); emit(100);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x2f3c); emit(0xffff); emit(0xffff);
  emit(0xa9bd);
  emit(0x201f); emit(0x6602); emit(0xafff);
  emit(0x23c0); emit(0x00e8); emit(0x0020);
  for (int i = 0; i < 8; ++i) {
    place(0, 0, 640, 480);
    place(52, 36, 536, 408);
  }
  // With no menu bar the whole window shows.
  emit(0x31fc); emit(0); emit(0x0baa);
  place(0, 0, 640, 480);
  emit(0x31fc); emit(20); emit(0x0baa);
  emit(0xa9f4);
  return run_native_window_code(std::move(guest), "Band2", quickdraw, bridge);
}

class NativeExposureRuntimeBridge final : public ClassicIntegratedPresentation {
 public:
  NativeExposureRuntimeBridge(ClassicIntegratedPresentation& host,
                              TestQuickDraw& quickdraw)
      : host_(host), quickdraw_(quickdraw) {}

  bool synchronize(uint16_t width, uint16_t height,
                   std::span<const ClassicIntegratedWindow> windows,
                   std::span<const ClassicIntegratedMenu> menus,
                   std::span<const uint8_t> pixels,
                   std::span<const uint8_t> color_table) override {
    if (!host_.synchronize(width, height, windows, menus, pixels, color_table)) return false;
    for (const auto& guest : windows) {
      if (guest.title != std::vector<uint8_t>(
              {'E', 'x', 'p', 'o', 's', 'u', 'r', 'e'})) continue;
      constexpr size_t sample = 100 * 640 + 100;
      if (guest.visible && !visible_sample_seen_) {
        if (pixels.size() != (size_t)width * height || sample >= pixels.size()) return false;
        visible_sample_ = pixels[sample];
        visible_screen_copy_count_ = quickdraw_.screen_copy_count();
        visible_sample_seen_ = true;
      } else if (!guest.visible && visible_sample_seen_) {
        hidden_sync_seen_ = true;
        if (quickdraw_.screen_copy_count() > visible_screen_copy_count_) {
          screen_copy_seen_ = true;
          surface_restored_ = quickdraw_.restored_after_screen_copy();
          if (pixels.size() == (size_t)width * height && sample < pixels.size())
            exposed_pixel_ = pixels[sample];
          framebuffer_changed_ = exposed_pixel_ == 0 && exposed_pixel_ != visible_sample_;
        }
      }
    }
    return true;
  }
  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                   bool& found) override {
    return host_.input_event(mask, consume, event, found);
  }
  bool take_menu_selection(uint32_t& result, bool& found) override {
    return host_.take_menu_selection(result, found);
  }
  bool take_geometry_request(ClassicIntegratedGeometryRequest& request,
                             bool& found) override {
    return host_.take_geometry_request(request, found);
  }
  bool key_state(std::array<uint8_t, 16>& keys) override {
    return host_.key_state(keys);
  }
  bool take_close_request(bool& requested) override {
    return host_.take_close_request(requested);
  }
  void set_idle_callback(std::function<void()> callback) override {
    host_.set_idle_callback(std::move(callback));
  }
  bool visible_sample_seen() const { return visible_sample_seen_; }
  bool hidden_sync_seen() const { return hidden_sync_seen_; }
  bool screen_copy_seen() const { return screen_copy_seen_; }
  bool surface_restored() const { return surface_restored_; }
  bool framebuffer_changed() const { return framebuffer_changed_; }
  uint8_t visible_sample() const { return visible_sample_; }
  uint8_t exposed_pixel() const { return exposed_pixel_; }

 private:
  ClassicIntegratedPresentation& host_;
  TestQuickDraw& quickdraw_;
  bool visible_sample_seen_ = false;
  bool hidden_sync_seen_ = false;
  bool screen_copy_seen_ = false;
  bool surface_restored_ = false;
  bool framebuffer_changed_ = false;
  uint8_t visible_sample_ = 0;
  uint8_t exposed_pixel_ = 0;
  size_t visible_screen_copy_count_ = 0;
};

int run_native_exposure_guest(NativeExposureRuntimeBridge& bridge,
                              ClassicQuickDraw& quickdraw) {
  std::vector<uint16_t> guest{0, 1};
  auto emit = [&guest](uint16_t word) { guest.push_back(word); };
  auto fail_if = [&] { emit(0x6702); emit(0xafff); };
  auto check_word = [&](uint16_t address, uint16_t expected) {
    emit(0x3038); emit(address);
    emit(0x0c40); emit(expected);
    fail_if();
  };
  auto get_gworld = [&] {
    emit(0x2f3c); emit(0); emit(0x4888);
    emit(0x2f3c); emit(0); emit(0x4884);
    emit(0x203c); emit(0x0008); emit(0x0005); emit(0xab1d);
  };

  emit(0x486d); emit(0xffc0); emit(0xa86e); emit(0xa8fe); emit(0xa912);
  emit(0x42a7);
  emit(0x3f3c); emit(100);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x2f3c); emit(0xffff); emit(0xffff);
  emit(0xa9bd);
  emit(0x201f); emit(0x23c0); emit(0x00e8); emit(0x0020);
  emit(0x2f39); emit(0x00e8); emit(0x0020); emit(0xa922);
  emit(0x2f39); emit(0x00e8); emit(0x0020); emit(0xa923);
  emit(0x2f39); emit(0x00e8); emit(0x0020); emit(0xa873);
  emit(0x558f); emit(0x3f3c); emit(0);
  emit(0x2f3c); emit(0); emit(0x4800);
  emit(0x2f3c); emit(0); emit(3); // longer than the 16 ms presentation interval
  emit(0x2f3c); emit(0); emit(0);
  emit(0xa860);

  emit(0x33fc); emit(0); emit(0); emit(0x4878);
  emit(0x33fc); emit(0); emit(0); emit(0x487a);
  emit(0x33fc); emit(32); emit(0); emit(0x487c);
  emit(0x33fc); emit(32); emit(0); emit(0x487e);
  emit(0x3f3c); emit(0);
  emit(0x2f3c); emit(0); emit(0x4880);
  emit(0x3f3c); emit(8);
  emit(0x2f3c); emit(0); emit(0x4878);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x203c); emit(0x0016); emit(0); emit(0xab1d);
  emit(0x2f39); emit(0); emit(0x4880);
  emit(0x2f3c); emit(0); emit(0);
  emit(0x203c); emit(0x0008); emit(0x0006); emit(0xab1d);
  get_gworld();
  emit(0x2039); emit(0); emit(0x4888);
  emit(0xb0b9); emit(0); emit(0x4880); fail_if();
  emit(0x2039); emit(0); emit(0x4884);
  emit(0x23c0); emit(0); emit(0x488c);
  emit(0x2039); emit(0); emit(0x4888);
  emit(0x23c0); emit(0); emit(0x4890);
  emit(0x2f39); emit(0x00e8); emit(0x0020); emit(0xa916);
  emit(0x207c); emit(0); emit(30); emit(0xa03b);
  get_gworld();
  emit(0x2039); emit(0); emit(0x4888);
  emit(0xb0b9); emit(0); emit(0x4890); fail_if();
  emit(0x2039); emit(0); emit(0x4884);
  emit(0xb0b9); emit(0); emit(0x488c); fail_if();
  emit(0xa9f4);
  return run_native_window_code(std::move(guest), "Exposure", quickdraw, bridge);
}
}

struct ClassicPreferenceGuard {
  NSUserDefaults* defaults = [[NSUserDefaults alloc] initWithSuiteName:@"io.github.cocaine.launcher"];
  NSString* key;
  id app;
  id display;
  explicit ClassicPreferenceGuard(const char* path) {
    if (![defaults synchronize]) std::fprintf(stderr, "could not refresh Classic test preferences\n");
    key = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]].URLByStandardizingPath
        .URLByResolvingSymlinksInPath.path;
    app = [defaults dictionaryForKey:@"classicAppSettings"][key];
    display = [defaults dictionaryForKey:@"classicDisplayResolutions"][key];
  }
  ~ClassicPreferenceGuard() {
    if (![defaults synchronize]) std::fprintf(stderr, "could not refresh Classic test preferences\n");
    for (NSString* name in @[@"classicAppSettings", @"classicDisplayResolutions"]) {
      NSMutableDictionary* values = [[defaults dictionaryForKey:name] mutableCopy]
          ?: [NSMutableDictionary dictionary];
      id previous = [name isEqualToString:@"classicAppSettings"] ? app : display;
      if (previous) values[key] = previous;
      else [values removeObjectForKey:key];
      [defaults setObject:values forKey:name];
    }
    if (![defaults synchronize]) std::fprintf(stderr, "could not restore Classic test preferences\n");
  }
};

static bool test_app_settings(ClassicIntegratedPresentation& presenter, const char* path) {
  ClassicPreferenceGuard preferences(path);
  const std::string other_path = std::string(path) + "-other";
  ClassicPreferenceGuard other(other_path.c_str());
  NSMutableDictionary* apps = [[preferences.defaults dictionaryForKey:@"classicAppSettings"] mutableCopy]
      ?: [NSMutableDictionary dictionary];
  NSDictionary* settings = @{@"guestResolution": @"800x600", @"viewResolution": @"800x600",
                             @"scale": @"view", @"interpolation": @"lanczos"};
  apps[preferences.key] = settings;
  apps[other.key] = settings;
  [preferences.defaults setObject:apps forKey:@"classicAppSettings"];
  if (![preferences.defaults synchronize]) return false;
  ClassicIntegratedWindow guest;
  guest.guest_id = 0xf160;
  guest.title = {'S', 'e', 't', 't', 'i', 'n', 'g', 's'};
  guest.bounds = {100, 100, 200, 200};
  guest.visible = true;
  guest.titled = false;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {})) return false;
  NSWindow* window = titled_window(@"Settings");
  NSMenu* application = NSApplication.sharedApplication.mainMenu.itemArray.firstObject.submenu;
  NSMenu* interpolation = [application itemWithTitle:@"Interpolation"].submenu;
  NSMenu* resolution = [application itemWithTitle:@"Resolution"].submenu;
  NSMenu* view_sizes = [resolution itemWithTitle:@"View Size Only"].submenu;
  if (!window || std::abs(NSWidth(window.contentView.bounds) - 125) > 0.01 ||
      [interpolation itemWithTitle:@"Lanczos"].state != NSControlStateValueOn ||
      [view_sizes itemWithTitle:@"800x600"].state != NSControlStateValueOn) return false;
  for (NSMenuItem* choice in @[[interpolation itemWithTitle:@"Bilinear"],
                               [[application itemWithTitle:@"Integer Scaling"].submenu itemWithTag:3],
                               [view_sizes itemWithTitle:@"1024x768"]]) {
    if (![NSApplication.sharedApplication sendAction:choice.action to:choice.target from:choice])
      return false;
  }
  NSUserDefaults* reopened = [[NSUserDefaults alloc] initWithSuiteName:@"io.github.cocaine.launcher"];
  if (![reopened synchronize]) return false;
  NSDictionary* saved = [reopened dictionaryForKey:@"classicAppSettings"][preferences.key];
  return [saved[@"guestResolution"] isEqual:@"800x600"] &&
         [saved[@"viewResolution"] isEqual:@"1024x768"] &&
         [saved[@"scale"] isEqual:@"view"] && [saved[@"interpolation"] isEqual:@"bilinear"] &&
         [[reopened dictionaryForKey:@"classicAppSettings"][other.key] isEqual:settings];
}

static bool test_interpolation(ClassicIntegratedPresentation& presenter) {
  ClassicIntegratedWindow guest;
  guest.guest_id = 0xf150;
  guest.title = {'I', 'n', 't', 'e', 'r', 'p', 'o', 'l', 'a', 't', 'i', 'o', 'n'};
  guest.bounds = {100, 100, 164, 164};
  guest.visible = true;
  guest.titled = false;
  if (!presenter.synchronize(640, 480, std::span(&guest, 1), {}, {}, {})) return false;
  NSWindow* native = titled_window(@"Interpolation");
  if (!native) return false;
  NSMenu* application_menu = NSApplication.sharedApplication.mainMenu.itemArray.firstObject.submenu;
  NSMenu* scales = [application_menu itemWithTitle:@"Integer Scaling"].submenu;
  NSMenuItem* actual = [scales itemWithTag:1];
  if (!actual || ![NSApplication.sharedApplication sendAction:actual.action to:actual.target from:actual])
    return false;
  NSMenu* interpolation = [application_menu itemWithTitle:@"Interpolation"].submenu;
  if (!interpolation) return false;
  NSBitmapImageRep* source = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:nullptr pixelsWide:2 pixelsHigh:2 bitsPerSample:8 samplesPerPixel:4
      hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:8 bitsPerPixel:32];
  if (!source.bitmapData) return false;
  for (int pixel = 0; pixel < 4; ++pixel) {
    const uint8_t value = pixel == 1 || pixel == 2 ? 255 : 0;
    std::fill_n(source.bitmapData + pixel * 4, 3, value);
    source.bitmapData[pixel * 4 + 3] = 255;
  }
  NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(2, 2)];
  [image addRepresentation:source];
  std::vector<uint8_t> rendered_pixels;
  std::vector<std::vector<uint8_t>> profiles;
  double linear_transition = 0;
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  id<MTLCommandQueue> queue = [device newCommandQueue];
  if (!queue || ![native.contentView isKindOfClass:MTKView.class]) return false;
  const auto mixed_pixels = [&](NSView* view, int backing = 1, bool opaque = true) {
    [view setValue:image forKey:@"image"];
    [view setNeedsDisplay:YES];
    [view displayIfNeeded];
    [CATransaction flush];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    const int dimension = 64 * backing;
    Bytes rendered(dimension * dimension * 4);
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
        width:dimension height:dimension mipmapped:NO];
    descriptor.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite |
                       MTLTextureUsageRenderTarget;
    descriptor.storageMode = MTLStorageModeShared;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    id<MTLCommandBuffer> buffer = [queue commandBuffer];
    if (!texture || !buffer || ![view renderToTexture:texture commandBuffer:buffer]) return -1;
    [buffer commit];
    [buffer waitUntilCompleted];
    if (buffer.error) {
      std::fprintf(stderr, "interpolation GPU render failed: %s\n",
                   buffer.error.localizedDescription.UTF8String);
      return -1;
    }
    [texture getBytes:rendered.data() bytesPerRow:dimension * 4
        fromRegion:MTLRegionMake2D(0, 0, dimension, dimension) mipmapLevel:0];
    const double encoded = rendered[20 * 4] / 255.0;
    linear_transition = encoded <= 0.04045 ? encoded / 12.92 :
        std::pow((encoded + 0.055) / 1.055, 2.4);
    int mixed = 0;
    rendered_pixels.resize(dimension * dimension);
    for (int pixel = 0; pixel < dimension * dimension; ++pixel) {
      if (opaque && rendered[pixel * 4 + 3] != 255) {
        std::fprintf(stderr, "interpolation bitmap alpha at %d is %u\n", pixel,
                     rendered[pixel * 4 + 3]);
        return -1;
      }
      if (!opaque) {
        const uint8_t alpha = rendered[pixel * 4 + 3];
        if (alpha > 128 || (pixel == 0 && alpha) ||
            (pixel == dimension * dimension - 1 && alpha != 128) ||
            std::any_of(rendered.data() + pixel * 4,
                        rendered.data() + pixel * 4 + 3,
                        [alpha](uint8_t channel) { return channel > alpha; }))
          return -1;
      }
      const uint8_t value = rendered[pixel * 4];
      rendered_pixels[pixel] = value;
      if (value > 8 && value < 247) ++mixed;
    }
    return mixed;
  };
  for (NSString* name in @[@"Nearest Neighbor", @"Bilinear", @"Bicubic (Catmull-Rom)",
                           @"Mitchell-Netravali", @"Cubic B-Spline", @"Lanczos", @"Nearest Neighbor"]) {
    NSMenuItem* choice = [interpolation itemWithTitle:name];
    if (!choice || ![NSApplication.sharedApplication sendAction:choice.action
                                                           to:choice.target from:choice])
      return false;
    const int mixed = mixed_pixels(native.contentView);
    const bool nearest = [name isEqualToString:@"Nearest Neighbor"];
    if (mixed < 0 || (nearest ? mixed != 0 : mixed < 64)) {
      std::fprintf(stderr, "interpolation %s produced %d blended pixels\n", name.UTF8String, mixed);
      return false;
    }
    if (!nearest || profiles.empty()) {
      if (!profiles.empty() &&
          std::abs((int)rendered_pixels.front() - profiles.front().front()) > 64) {
        std::fprintf(stderr, "interpolation %s changed the image orientation or border\n", name.UTF8String);
        return false;
      }
      for (const auto& previous : profiles) {
        if (previous == rendered_pixels) {
          std::fprintf(stderr, "interpolation %s duplicates another filter's output\n", name.UTF8String);
          return false;
        }
      }
      profiles.push_back(rendered_pixels);
    } else if (rendered_pixels != profiles.front()) {
      return false;
    }
    if ([name isEqualToString:@"Bilinear"]) {
      const double expected = (20.5 / 32) - 0.5;
      if (std::min(std::abs(linear_transition - expected),
                   std::abs(linear_transition - (1 - expected))) > 0.005) {
        std::fprintf(stderr, "bilinear transition is not a linear-light blend: %.4f (pixel %u)\n",
                     linear_transition, rendered_pixels[20]);
        return false;
      }
    }
    for (NSMenuItem* item in interpolation.itemArray)
      if (item.state != (item == choice ? NSControlStateValueOn : NSControlStateValueOff))
        return false;
    if ([name isEqualToString:@"Lanczos"]) {
      auto other = guest;
      other.guest_id++;
      other.title = {'N', 'e', 'w'};
      other.visible = false;
      const std::array guests{guest, other};
      const std::array menus{make_menu()};
      if (!presenter.synchronize(640, 480, guests, menus, {}, {})) return false;
      NSWindow* created = titled_window(@"New");
      if (!created || mixed_pixels(created.contentView) < 64) return false;
      application_menu = NSApplication.sharedApplication.mainMenu.itemArray.firstObject.submenu;
      interpolation = [application_menu itemWithTitle:@"Interpolation"].submenu;
      if ([interpolation itemWithTitle:name].state != NSControlStateValueOn) return false;
    }
  }
  NSMenuItem* bilinear = [interpolation itemWithTitle:@"Bilinear"];
  if (![NSApplication.sharedApplication sendAction:bilinear.action to:bilinear.target from:bilinear] ||
      mixed_pixels(native.contentView, 2) < 0) return false;
  const auto retina = rendered_pixels;
  if (mixed_pixels(native.contentView) < 0 || rendered_pixels != profiles[1] ||
      mixed_pixels(native.contentView, 2) < 0 || rendered_pixels != retina) {
    std::fprintf(stderr, "interpolation cache did not follow the drawing context's backing scale\n");
    return false;
  }
  NSBitmapImageRep* checker = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:nullptr pixelsWide:128 pixelsHigh:128 bitsPerSample:8 samplesPerPixel:4
      hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:512 bitsPerPixel:32];
  if (!checker.bitmapData) return false;
  for (int y = 0; y < 128; ++y)
    for (int x = 0; x < 128; ++x) {
      uint8_t* pixel = checker.bitmapData + y * 512 + x * 4;
      std::fill_n(pixel, 3, (x + y) % 2 ? 255 : 0);
      pixel[3] = 255;
    }
  image = [[NSImage alloc] initWithSize:NSMakeSize(128, 128)];
  [image addRepresentation:checker];
  for (NSString* name in @[@"Bilinear", @"Bicubic (Catmull-Rom)", @"Mitchell-Netravali",
                           @"Cubic B-Spline", @"Lanczos"]) {
    NSMenuItem* choice = [interpolation itemWithTitle:name];
    if (!choice || ![NSApplication.sharedApplication sendAction:choice.action
                                                           to:choice.target from:choice] ||
        mixed_pixels(native.contentView) < 3000) {
      std::fprintf(stderr, "interpolation %s did not filter the downscaled checkerboard\n", name.UTF8String);
      return false;
    }
  }
  NSBitmapImageRep* gray = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:nullptr pixelsWide:2 pixelsHigh:2 bitsPerSample:8 samplesPerPixel:4
      hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:8 bitsPerPixel:32];
  if (!gray.bitmapData) return false;
  for (int pixel = 0; pixel < 4; ++pixel) {
    std::fill_n(gray.bitmapData + pixel * 4, 3, 96);
    gray.bitmapData[pixel * 4 + 3] = 255;
  }
  image = [[NSImage alloc] initWithSize:NSMakeSize(2, 2)];
  [image addRepresentation:gray];
  const CGFloat gray_srgb = [[[gray colorAtX:0 y:0]
      colorUsingColorSpace:NSColorSpace.sRGBColorSpace] redComponent] * 255;
  for (NSString* name in @[@"Lanczos", @"Nearest Neighbor", @"Bilinear", @"Bicubic (Catmull-Rom)",
                           @"Mitchell-Netravali", @"Cubic B-Spline"]) {
    NSMenuItem* choice = [interpolation itemWithTitle:name];
    if (!choice || ![NSApplication.sharedApplication sendAction:choice.action
                                                           to:choice.target from:choice] ||
        mixed_pixels(native.contentView) < 0 ||
        std::any_of(rendered_pixels.begin(), rendered_pixels.end(),
                    [gray_srgb](uint8_t value) { return std::abs(value - gray_srgb) > 2; })) {
      std::fprintf(stderr, "interpolation %s changed a flat color or reused a stale frame\n", name.UTF8String);
      return false;
    }
  }
  NSBitmapImageRep* transparent = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:nullptr pixelsWide:2 pixelsHigh:2 bitsPerSample:8 samplesPerPixel:4
      hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:8 bitsPerPixel:32];
  if (!transparent.bitmapData) return false;
  for (int pixel = 0; pixel < 4; ++pixel) {
    uint8_t* rgba = transparent.bitmapData + pixel * 4;
    rgba[0] = pixel ? 48 : 0;
    rgba[1] = pixel ? 24 : 0;
    rgba[2] = pixel ? 96 : 0;
    rgba[3] = pixel ? 128 : 0;
  }
  image = [[NSImage alloc] initWithSize:NSMakeSize(2, 2)];
  [image addRepresentation:transparent];
  for (NSString* name in @[@"Nearest Neighbor", @"Bilinear"]) {
    NSMenuItem* choice = [interpolation itemWithTitle:name];
    if (![NSApplication.sharedApplication sendAction:choice.action to:choice.target from:choice] ||
        mixed_pixels(native.contentView, 1, false) < 0) {
      std::fprintf(stderr, "interpolation %s changed transparent overlay pixels\n", name.UTF8String);
      return false;
    }
  }
  NSMenuItem* reset = [interpolation itemWithTitle:@"Nearest Neighbor"];
  if (![NSApplication.sharedApplication sendAction:reset.action to:reset.target from:reset])
    return false;
  return presenter.synchronize(640, 480, {}, {}, {}, {});
}

static bool test_pixel_scale(ClassicIntegratedPresentation& presenter) {
  ClassicIntegratedWindow guest;
  guest.guest_id = 0xf140;
  guest.title = {'P', 'i', 'x', 'e', 'l', ' ', 'S', 'c', 'a', 'l', 'e'};
  guest.bounds = {1998, 1968, 2098, 2128};
  guest.visible = true;
  guest.titled = false;
  const auto synchronize = [&] {
    return presenter.synchronize(4096, 4096, std::span(&guest, 1), {}, {}, {});
  };
  if (!synchronize()) return false;
  NSWindow* native = titled_window(@"Pixel Scale");
  if (!native) return false;
  const NSRect visible = NSScreen.mainScreen.visibleFrame;
  const CGFloat fit = std::min(NSWidth(visible), NSHeight(visible)) / 4096;
  for (int tag : {1, 2, 3, 4, 5, -1, 3, 1}) {
    NSMenu* application_menu = NSApplication.sharedApplication.mainMenu.itemArray.firstObject.submenu;
    NSMenu* scales = [application_menu itemWithTitle:@"Integer Scaling"].submenu;
    if (scales.numberOfItems != 5) return false;
    NSMenuItem* choice = tag == -1 ? [application_menu itemWithTitle:@"Fit"]
                                   : [scales itemWithTag:tag];
    if (!choice || ![NSApplication.sharedApplication sendAction:choice.action
                                                           to:choice.target from:choice])
      return false;
    const CGFloat scale = tag == -1 ? fit : tag;
    const CGFloat tolerance = tag == -1 ? 1 : 0.01;
    const auto check_size = [&] {
      return std::abs(NSWidth(native.contentView.bounds) - 160 * scale) < tolerance &&
             std::abs(NSHeight(native.contentView.bounds) - 100 * scale) < tolerance;
    };
    if (!check_size() || choice.state != NSControlStateValueOn || !synchronize() ||
        !check_size()) {
      std::fprintf(stderr, "pixel scale %d produced %.2fx%.2f; expected %.2fx%.2f\n",
                   tag, NSWidth(native.contentView.bounds), NSHeight(native.contentView.bounds),
                   160 * scale, 100 * scale);
      return false;
    }
    for (NSMenuItem* item in scales.itemArray)
      if (item.state != (item.tag == tag ? NSControlStateValueOn : NSControlStateValueOff))
        return false;
  }
  NSMenu* application_menu = NSApplication.sharedApplication.mainMenu.itemArray.firstObject.submenu;
  NSMenu* resolution_menu = [application_menu itemWithTitle:@"Resolution"].submenu;
  NSMenu* view_sizes = [resolution_menu itemWithTitle:@"View Size Only"].submenu;
  NSMenu* guest_sizes = [resolution_menu itemWithTitle:@"Guest Display (Restart Game)"].submenu;
  if (view_sizes.numberOfItems < 6 || view_sizes.numberOfItems != guest_sizes.numberOfItems)
    return false;
  for (NSString* title in @[@"800x600", @"1024x768"]) {
    NSMenuItem* choice = [view_sizes itemWithTitle:title];
    if (!choice || ![NSApplication.sharedApplication sendAction:choice.action
                                                           to:choice.target from:choice] ||
        choice.state != NSControlStateValueOn ||
        presenter.restart_resolution() != std::array<uint16_t, 2>{})
      return false;
    const CGFloat scale = [title isEqualToString:@"800x600"] ? 600.0 / 4096 : 768.0 / 4096;
    if (std::abs(NSWidth(native.contentView.bounds) - 160 * scale) >= 1 ||
        std::abs(NSHeight(native.contentView.bounds) - 100 * scale) >= 1 ||
        !synchronize())
      return false;
  }
  NSMenu* scales = [application_menu itemWithTitle:@"Integer Scaling"].submenu;
  NSMenuItem* reset = [scales itemWithTag:1];
  if (![NSApplication.sharedApplication sendAction:reset.action to:reset.target from:reset])
    return false;
  for (NSMenuItem* item in view_sizes.itemArray)
    if (item.state != NSControlStateValueOff) return false;
  return presenter.synchronize(640, 480, {}, {}, {}, {});
}

static bool test_restart_resolution(ClassicIntegratedPresentation& presenter) {
  if (!presenter.synchronize(640, 480, {}, {}, {}, {})) return false;
  NSMenu* application_menu = NSApplication.sharedApplication.mainMenu.itemArray.firstObject.submenu;
  NSMenu* resolution_menu = [application_menu itemWithTitle:@"Resolution"].submenu;
  NSMenu* guest_sizes = [resolution_menu itemWithTitle:@"Guest Display (Restart Game)"].submenu;
  if ([guest_sizes itemWithTitle:@"640x480"].state != NSControlStateValueOn) return false;
  NSMenuItem* choice = [guest_sizes itemWithTitle:@"1024x768"];
  if (!choice) return false;
  for (NSModalResponse response : {NSAlertSecondButtonReturn, NSAlertFirstButtonReturn}) {
    NSTimer* timer = [NSTimer timerWithTimeInterval:0.1 repeats:NO block:^(NSTimer*) {
      [NSApplication.sharedApplication stopModalWithCode:response];
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
    if (![NSApplication.sharedApplication sendAction:choice.action to:choice.target from:choice])
      return false;
    bool close_requested = false;
    const bool accepted = response == NSAlertFirstButtonReturn;
    if (!presenter.take_close_request(close_requested) || close_requested != accepted ||
        presenter.restart_resolution() != (accepted ? std::array<uint16_t, 2>{1024, 768}
                                                    : std::array<uint16_t, 2>{}))
      return false;
  }
  return true;
}

int main(int argc, char** argv) {
  @autoreleasepool {
    std::string error;
    ClassicPreferenceGuard preferences(argv[0]);
    if (argc == 2 && std::strcmp(argv[1], "--event-polling") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter) {
        std::fprintf(stderr, "event polling presenter initialization failed: %s\n", error.c_str());
        return 77;
      }
      return test_keyboard_input(*presenter) && test_event_polling(*presenter) ? 0 : 99;
    }
    if (argc == 2 && std::strcmp(argv[1], "--app-settings") == 0) {
      if (setenv("COCAINE_CLASSIC_INTERPOLATION", "invalid", 1) != 0 ||
          create_classic_integrated_presentation(argv[0], -1, {}, error) ||
          error.find("COCAINE_CLASSIC_INTERPOLATION") == std::string::npos) return 98;
      if (setenv("COCAINE_CLASSIC_INTERPOLATION", "lanczos", 1) != 0 ||
          setenv("COCAINE_VIEWER_SCALE", "view", 1) != 0 ||
          unsetenv("COCAINE_CLASSIC_VIEW_SIZE") != 0 ||
          create_classic_integrated_presentation(argv[0], -1, {}, error) ||
          error.find("COCAINE_CLASSIC_VIEW_SIZE") == std::string::npos) return 98;
      for (const char* view : {"800x600extra", "0x480", "8192x768"}) {
        if (setenv("COCAINE_CLASSIC_VIEW_SIZE", view, 1) != 0 ||
            create_classic_integrated_presentation(argv[0], -1, {}, error) ||
            error.find("COCAINE_CLASSIC_VIEW_SIZE") == std::string::npos) return 98;
      }
      if (setenv("COCAINE_CLASSIC_VIEW_SIZE", "800x600", 1) != 0) return 98;
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter) {
        std::fprintf(stderr, "app settings presenter initialization failed: %s\n", error.c_str());
        return 77;
      }
      return test_app_settings(*presenter, argv[0]) ? 0 : 98;
    }
    if (argc == 2 && std::strcmp(argv[1], "--interpolation") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter) {
        std::fprintf(stderr, "interpolation presenter initialization failed: %s\n", error.c_str());
        return 77;
      }
      __block unsigned contexts = 0;
      Method init_method = class_getInstanceMethod(CIContext.class, @selector(initWithOptions:));
      IMP original_init = method_getImplementation(init_method);
      IMP observed_init = imp_implementationWithBlock(^id(id context, NSDictionary* options) {
        ++contexts;
        return reinterpret_cast<id (*)(id, SEL, NSDictionary*)>(original_init)(
            context, @selector(initWithOptions:), options);
      });
      __block unsigned layer_depth = 0, layer_updates = 0, layer_readbacks = 0;
      const SEL update_selector = NSSelectorFromString(@"presentFrame");
      Method update_method = class_getInstanceMethod(
          NSClassFromString(@"CocaineClassicIntegratedView"), update_selector);
      IMP original_update = method_getImplementation(update_method);
      IMP observed_update = imp_implementationWithBlock(^(NSView* view) {
        ++layer_depth;
        if ([view valueForKey:@"image"]) ++layer_updates;
        reinterpret_cast<void (*)(id, SEL)>(original_update)(view, update_selector);
        --layer_depth;
      });
      Method read_method = class_getInstanceMethod(CIContext.class, @selector(createCGImage:fromRect:));
      IMP original_read = method_getImplementation(read_method);
      IMP observed_read = imp_implementationWithBlock(
          ^CGImageRef(CIContext* context, CIImage* image, CGRect rect) {
        if (layer_depth) ++layer_readbacks;
        return reinterpret_cast<CGImageRef (*)(id, SEL, CIImage*, CGRect)>(original_read)(
            context, @selector(createCGImage:fromRect:), image, rect);
      });
      method_setImplementation(init_method, observed_init);
      method_setImplementation(update_method, observed_update);
      method_setImplementation(read_method, observed_read);
      const bool success = test_interpolation(*presenter);
      method_setImplementation(init_method, original_init);
      method_setImplementation(update_method, original_update);
      method_setImplementation(read_method, original_read);
      imp_removeBlock(observed_init);
      imp_removeBlock(observed_update);
      imp_removeBlock(observed_read);
      if (!layer_updates || layer_readbacks) {
        std::fprintf(stderr, "Classic GPU frames=%u readbacks=%u\n", layer_updates, layer_readbacks);
        return 97;
      }
      if (contexts > 2) {
        std::fprintf(stderr, "Classic interpolation created %u rendering contexts\n", contexts);
        return 97;
      }
      return success ? 0 : 97;
    }
    if (argc == 2 && std::strcmp(argv[1], "--pixel-scale") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter) {
        std::fprintf(stderr, "pixel scale presenter initialization failed: %s\n", error.c_str());
        return 77;
      }
      if (!test_pixel_scale(*presenter)) {
        std::fprintf(stderr, "pixel scale or view resolution test failed\n");
        return 96;
      }
      if (!test_restart_resolution(*presenter)) {
        std::fprintf(stderr, "guest resolution restart test failed\n");
        return 96;
      }
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--early-main-device") == 0)
      return test_early_main_device() ? 0 : 91;
    if (argc == 2 && std::strcmp(argv[1], "--dialog-icons") == 0)
      return test_dialog_icons() ? 0 : 90;
    if (argc == 2 && std::strcmp(argv[1], "--dialog-pictures") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter) {
        std::fprintf(stderr, "dialog picture presenter initialization failed: %s\n", error.c_str());
        return 77;
      }
      return test_dialog_pictures(*presenter) ? 0 : 92;
    }
    if (argc == 2 && std::strcmp(argv[1], "--alert-icons") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter) {
        std::fprintf(stderr, "alert icon presenter initialization failed: %s\n", error.c_str());
        return 77;
      }
      return test_alert_icons(*presenter) ? 0 : 45;
    }
    if (argc == 2 && std::strcmp(argv[1], "--screen-drag") == 0) {
      {
        auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
        if (!presenter || !test_drag_overlay_scale(*presenter)) return 87;
        if (!test_drag_opacity(*presenter)) return 87;
      }
      {
        auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
        if (!presenter || !test_screen_drag(*presenter, false, true)) return 87;
      }
      for (bool interrupted : {false, true}) {
        auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
        if (!presenter || !test_screen_drag(*presenter, interrupted)) {
          std::fprintf(stderr, "native screen drag failed: %s\n", error.c_str());
          return 87;
        }
      }
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter || !test_region_drag(*presenter)) return 87;
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--dialog-controls") == 0)
      return test_dialog_controls(argv[0]) ? 0 : 86;
    if (argc == 2 && std::strcmp(argv[1], "--dialog-updates") == 0)
      return test_dialog_updates() && test_dialog_colors() ? 0 : 86;
    if (argc == 2 && std::strcmp(argv[1], "--dialog-colors") == 0) {
      if (!test_dialog_colors()) {
        std::fprintf(stderr, "dialog resource colors failed\n");
        return 86;
      }
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--dialog-frame") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter || !test_dialog_frame(*presenter)) {
        std::fprintf(stderr, "native dialog frame failed: %s\n", error.c_str());
        return 85;
      }
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--fullscreen") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      const auto original_options = NSApp.presentationOptions;
      if (!presenter || !test_fullscreen(*presenter)) {
        std::fprintf(stderr, "Classic fullscreen transition failed: %s\n", error.c_str());
        return 85;
      }
      presenter.reset();
      if (NSApp.presentationOptions != original_options) {
        std::fprintf(stderr, "Classic fullscreen teardown did not restore presentation\n");
        return 85;
      }
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--standard-file-background") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter || !test_standard_file_background(*presenter)) {
        std::fprintf(stderr, "standard file background failed: %s\n", error.c_str());
        return 85;
      }
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--dialog-edit-text") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter || !test_dialog_edit_text(*presenter)) {
        std::fprintf(stderr, "native dialog edit text failed: %s\n", error.c_str());
        return 89;
      }
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--toolbar-focus") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter || !test_toolbar_focus(*presenter)) {
        std::fprintf(stderr, "native toolbar focus failed: %s\n", error.c_str());
        return 87;
      }
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--keyboard-input") == 0) {
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter || !test_keyboard_input(*presenter)) {
        std::fprintf(stderr, "native keyboard input failed: %s\n", error.c_str());
        return 88;
      }
      return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--menu-identity") == 0) {
      NSString* path = [NSString stringWithUTF8String:argv[0]];
      NSString* name = path.lastPathComponent;
      auto presenter = create_classic_integrated_presentation(argv[0], -1, {}, error);
      if (!presenter) {
        std::fprintf(stderr, "native menu identity presenter failed: %s\n", error.c_str());
        return 77;
      }
      ClassicIntegratedMenu apple = make_menu();
      apple.id = 1;
      apple.title = {0x14};
      apple.items = {{{'A', 'b', 'o', 'u', 't'}, true, false, false, 0}};
      const std::array menus{apple, make_menu()};
      if (!presenter->synchronize(640, 480, {}, menus, {}, {})) return 1;
      NSArray<NSMenuItem*>* items = NSApplication.sharedApplication.mainMenu.itemArray;
      if (items.count != 2 || ![items[0].title isEqualToString:name] ||
          ![items[0].submenu.title isEqualToString:name] ||
          ![items[0].submenu.itemArray.firstObject.title isEqualToString:@"About"] ||
          ![items[0].submenu.itemArray.lastObject.title isEqualToString:
              [@"Quit " stringByAppendingString:name]] ||
          ![items[1].title isEqualToString:@"File"]) {
        std::fprintf(stderr, "integrated Classic application menu reverted to %s\n",
                     items.firstObject.title.UTF8String ?: "(null)");
        return 94;
      }
      if (![NSProcessInfo.processInfo.processName isEqualToString:name] ||
          ![[[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleName"]
              description] isEqualToString:name])
        return 96;
      if (!presenter->synchronize(640, 480, {}, {}, {}, {})) return 2;
      items = NSApplication.sharedApplication.mainMenu.itemArray;
      return items.count == 1 && [items[0].title isEqualToString:name] ? 0 : 95;
    }
    NSString* original_name = NSProcessInfo.processInfo.processName;
    auto wait_for_name = [](NSString* name) {
      NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:1];
      while (deadline.timeIntervalSinceNow > 0 &&
             ![NSRunningApplication.currentApplication.localizedName isEqualToString:name])
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:deadline];
      return [NSRunningApplication.currentApplication.localizedName isEqualToString:name];
    };
    NSString* test_directory = [NSFileManager.defaultManager.currentDirectoryPath
        stringByAppendingPathComponent:
            [@".cocaine-dock-test-" stringByAppendingString:NSUUID.UUID.UUIDString]];
    NSError* file_error = nil;
    if (![NSFileManager.defaultManager createDirectoryAtPath:test_directory
        withIntermediateDirectories:YES attributes:nil error:&file_error]) return 42;
    NSString* guest_path = [test_directory stringByAppendingPathComponent:@"Example: Game"];
    ClassicPreferenceGuard guest_preferences(guest_path.fileSystemRepresentation);
    if (![NSFileManager.defaultManager createFileAtPath:guest_path contents:[NSData data]
                                             attributes:nil]) return 42;
    __block NSString* name_at_initialization = nil;
    __block NSURL* bundle_at_initialization = nil;
    Method init_method = class_getInstanceMethod(NSApplication.class, @selector(init));
    IMP original_init = method_getImplementation(init_method);
    IMP observed_init = imp_implementationWithBlock(^id(id application) {
      name_at_initialization = NSRunningApplication.currentApplication.localizedName;
      bundle_at_initialization = NSRunningApplication.currentApplication.bundleURL;
      return reinterpret_cast<id (*)(id, SEL)>(original_init)(application, @selector(init));
    });
    method_setImplementation(init_method, observed_init);
    std::unique_ptr<ClassicIntegratedPresentation> presenter =
        create_classic_integrated_presentation(guest_path.fileSystemRepresentation, -1, {}, error);
    method_setImplementation(init_method, original_init);
    imp_removeBlock(observed_init);
    if (!presenter) return 77;
    if (!test_native_scrap()) {
      std::fprintf(stderr, "integrated Classic scrap bridge failed\n");
      return 78;
    }
    if (![name_at_initialization isEqualToString:@"Example: Game"]) {
      std::fprintf(stderr, "integrated name before AppKit registration: %s\n",
                   name_at_initialization.UTF8String ?: "(null)");
      return 41;
    }
    if (![bundle_at_initialization.path.stringByResolvingSymlinksInPath
            isEqualToString:guest_path.stringByResolvingSymlinksInPath]) {
      std::fprintf(stderr, "integrated Dock location: %s\n",
                   bundle_at_initialization.path.UTF8String ?: "(null)");
      return 42;
    }
    if (!wait_for_name(@"Example: Game")) {
      std::fprintf(stderr, "integrated name after initialization: %s\n",
                   NSRunningApplication.currentApplication.localizedName.UTF8String ?: "(null)");
      return 28;
    }
    if (NSApplication.sharedApplication.activationPolicy !=
        NSApplicationActivationPolicyRegular) return 23;
    if (!test_dialog_frame(*presenter)) return 85;
    if (!test_dialog_edit_text(*presenter)) return 89;
    if (!test_dialog_icons()) return 90;
    if (!test_dialog_pictures(*presenter)) return 92;
    if (!test_early_main_device()) return 91;
    if (!test_dialog_colors() || !test_dialog_updates() || !test_dialog_controls(argv[0], presenter.get())) return 86;
    if (!test_toolbar_focus(*presenter)) return 87;
    if (!test_keyboard_input(*presenter)) return 88;
    if (!test_pixel_scale(*presenter)) return 96;
    if (!test_interpolation(*presenter)) return 97;

    const std::array menus{make_menu()};
    if (!presenter->synchronize(640, 480, {}, menus, {}, {})) return 1;
    NSMenuItem* application = NSApplication.sharedApplication.mainMenu.itemArray.firstObject;
    if (!application ||
        ![application.title isEqualToString:@"Example: Game"] ||
        ![application.submenu.title isEqualToString:@"Example: Game"]) {
      std::fprintf(stderr, "integrated application menu: %s / %s\n",
                   application.title.UTF8String ?: "(null)",
                   application.submenu.title.UTF8String ?: "(null)");
      return 94;
    }
    NSMenuItem* file = NSApplication.sharedApplication.mainMenu.itemArray[1];
    if (!file || ![file.title isEqualToString:@"File"] ||
        ![file.submenu.title isEqualToString:@"File"] ||
        file.submenu.numberOfItems != 2) return 2;
    NSMenuItem* disabled = file.submenu.itemArray[0];
    NSMenuItem* select = file.submenu.itemArray[1];
    if (disabled.enabled || disabled.state != NSControlStateValueOn ||
        !select.enabled || ![select.keyEquivalent isEqualToString:@"s"] ||
        select.keyEquivalentModifierMask != NSEventModifierFlagCommand) return 3;
    ClassicIntegratedMenu edit = make_menu();
    edit.id = 8;
    edit.title = {'E', 'd', 'i', 't'};
    const std::array two_menus{menus[0], edit};
    if (!presenter->synchronize(640, 480, {}, two_menus, {}, {}) ||
        ![NSApplication.sharedApplication.mainMenu.itemArray[0].title
            isEqualToString:@"Example: Game"] ||
        ![NSApplication.sharedApplication.mainMenu.itemArray[1].title
            isEqualToString:@"File"] ||
        ![NSApplication.sharedApplication.mainMenu.itemArray[2].title
            isEqualToString:@"Edit"] ||
        !presenter->synchronize(640, 480, {}, menus, {}, {})) return 25;
    file = NSApplication.sharedApplication.mainMenu.itemArray[1];
    select = file.submenu.itemArray[1];
    [NSApplication.sharedApplication sendAction:select.action to:select.target from:select];
    ClassicInputEvent event;
    bool found = false;
    if (!presenter->input_event(1u << 1, true, event, found) ||
        !found || event.what != 1) return 4;
    uint32_t selection = 0;
    if (!presenter->take_menu_selection(selection, found) || !found ||
        selection != 0x00070002) return 5;

    ClassicIntegratedMenu hierarchical = make_menu();
    ClassicIntegratedMenuItem cascade;
    cascade.title = {'M', 'o', 'r', 'e'};
    cascade.enabled = true;
    cascade.submenu_id = 181;
    cascade.hierarchical = true;
    cascade.submenu_available = true;
    ClassicIntegratedMenuItem choice;
    choice.title = {'C', 'h', 'o', 'i', 'c', 'e'};
    choice.enabled = true;
    cascade.submenu_items.push_back(choice);
    hierarchical.items.push_back(cascade);
    const std::array hierarchical_menus{hierarchical};
    if (!presenter->synchronize(640, 480, {}, hierarchical_menus, {}, {})) return 43;
    file = NSApplication.sharedApplication.mainMenu.itemArray[1];
    NSMenuItem* parent = file.submenu.itemArray[2];
    if (!parent.enabled || !parent.submenu || parent.submenu.numberOfItems != 1 ||
        ![parent.title isEqualToString:@"More"]) return 44;
    NSMenuItem* leaf = parent.submenu.itemArray.firstObject;
    [NSApplication.sharedApplication sendAction:leaf.action to:leaf.target from:leaf];
    if (!presenter->input_event(1u << 1, true, event, found) ||
        !found || event.what != 1 ||
        !presenter->take_menu_selection(selection, found) || !found ||
        selection != 0x00b50001 ||
        !presenter->synchronize(640, 480, {}, menus, {}, {})) return 45;

    ClassicIntegratedWindow guest;
    guest.guest_id = 0x1234;
    guest.title = {'T', 'e', 's', 't'};
    guest.bounds = {20, 20, 120, 220};
    guest.visible = false;
    const std::array windows{guest};
    if (!presenter->synchronize(640, 480, windows, menus, {}, {})) return 6;
    NSWindow* native = titled_window(@"Test");
    if (!native || native.isVisible) return 7;
    guest.visible = true;
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {})) return 8;
    if (!native.isVisible || !native.isKeyWindow || !NSApplication.sharedApplication.isActive ||
        NSApplication.sharedApplication.mainWindow != native) return 8;
    {
      const std::array<uint8_t, 8> gray{0xaa, 0x55, 0xaa, 0x55,
                                        0xaa, 0x55, 0xaa, 0x55};
      const std::array rects{ClassicIntegratedRect{30, 40, 31, 44},
                             ClassicIntegratedRect{-2, 638, 2, 642}};
      if (!presenter->set_drag_outline(rects, gray)) return 84;
      NSWindow* overlay = nil;
      for (NSWindow* candidate in NSApplication.sharedApplication.windows)
        if (candidate.isVisible && candidate.ignoresMouseEvents) overlay = candidate;
      if (!overlay || overlay.isOpaque || overlay.hasShadow || !native.isKeyWindow) return 84;
      NSImage* image = [overlay.contentView valueForKey:@"image"];
      NSBitmapImageRep* bitmap = (NSBitmapImageRep*)image.representations.firstObject;
      if (!bitmap.bitmapData || bitmap.pixelsWide != 640 || bitmap.pixelsHigh != 480)
        return 84;
      auto pixel = [&](int x, int y) { return bitmap.bitmapData + ((size_t)y * 640 + x) * 4; };
      if (pixel(40, 30)[0] != 0 || pixel(40, 30)[3] != 255 ||
          pixel(41, 30)[0] != 255 || pixel(41, 30)[3] != 255 ||
          pixel(39, 30)[3] != 0 || pixel(638, 0)[3] != 255 ||
          pixel(637, 0)[3] != 0) return 84;
      const NSRect content = [native contentRectForFrameRect:native.frame];
      if (std::abs(NSMinX(content) - (NSMinX(overlay.frame) +
                   20 * NSWidth(overlay.frame) / 640)) > 1 ||
          std::abs(NSMaxY(content) - (NSMaxY(overlay.frame) -
                   20 * NSHeight(overlay.frame) / 480)) > 1) return 84;
      const std::array moved{ClassicIntegratedRect{50, 60, 51, 64}};
      if (!presenter->set_drag_outline(moved, gray)) return 84;
      image = [overlay.contentView valueForKey:@"image"];
      bitmap = (NSBitmapImageRep*)image.representations.firstObject;
      if (pixel(40, 30)[3] != 0 || pixel(60, 50)[3] != 255 ||
          !presenter->set_drag_outline({}, gray) || overlay.isVisible ||
          !native.isKeyWindow) return 84;
    }
    NSCursor* arrow = [native.contentView valueForKey:@"guestCursor"];
    if (!arrow || !presenter->cursor_visible(false)) return 80;
    NSCursor* hidden = [native.contentView valueForKey:@"guestCursor"];
    if (!hidden || hidden == arrow || !presenter->cursor_visible(true) ||
        [native.contentView valueForKey:@"guestCursor"] != arrow) return 81;
    std::array<uint8_t, 68> cursor{};
    cursor[0] = 0x80;
    cursor[32] = 0xc0;
    cursor[65] = 3;
    cursor[67] = 4;
    if (!presenter->cursor_visible(false) || !presenter->set_cursor(cursor) ||
        [native.contentView valueForKey:@"guestCursor"] != hidden ||
        !presenter->cursor_visible(true)) return 82;
    NSCursor* custom = [native.contentView valueForKey:@"guestCursor"];
    NSBitmapImageRep* cursor_bitmap = (NSBitmapImageRep*)custom.image.representations.firstObject;
    if (!custom || custom == arrow || ![cursor_bitmap isKindOfClass:NSBitmapImageRep.class] ||
        !cursor_bitmap.bitmapData || custom.hotSpot.x != 4 || custom.hotSpot.y != 3 ||
        cursor_bitmap.bitmapData[0] != 0 || cursor_bitmap.bitmapData[3] != 255 ||
        cursor_bitmap.bitmapData[4] != 255 || cursor_bitmap.bitmapData[7] != 255 ||
        cursor_bitmap.bitmapData[8] != 0 || cursor_bitmap.bitmapData[9] != 0 ||
        cursor_bitmap.bitmapData[10] != 0 || cursor_bitmap.bitmapData[11] != 0 ||
        !presenter->set_cursor({}) ||
        [native.contentView valueForKey:@"guestCursor"] != arrow) return 82;
    std::array<uint8_t, 16 * 16 * 4> color_cursor{};
    color_cursor[0] = 230; color_cursor[1] = 20; color_cursor[2] = 70; color_cursor[3] = 255;
    if (!presenter->cursor_visible(false) ||
        !presenter->set_color_cursor(color_cursor, 6, 5) ||
        [native.contentView valueForKey:@"guestCursor"] != hidden ||
        !presenter->cursor_visible(true)) return 82;
    custom = [native.contentView valueForKey:@"guestCursor"];
    cursor_bitmap = (NSBitmapImageRep*)custom.image.representations.firstObject;
    if (custom.hotSpot.x != 6 || custom.hotSpot.y != 5 ||
        !cursor_bitmap.bitmapData || cursor_bitmap.bitmapData[0] != 230 ||
        cursor_bitmap.bitmapData[1] != 20 || cursor_bitmap.bitmapData[2] != 70 ||
        cursor_bitmap.bitmapData[3] != 255 || cursor_bitmap.bitmapData[7] != 0 ||
        !presenter->set_cursor({})) return 82;
    [native orderOut:nil];
    NSNotification* minimized =
        [NSNotification notificationWithName:NSWindowDidMiniaturizeNotification
                                      object:native];
    [native.delegate windowDidMiniaturize:minimized];
    ClassicIntegratedWindow other_guest;
    other_guest.guest_id = 0x5678;
    other_guest.title = {'O', 't', 'h', 'e', 'r'};
    other_guest.bounds = {30, 30, 80, 100};
    other_guest.visible = true;
    std::array two_guests{guest, other_guest};
    for (int i = 0; i < 3; ++i) {
      if (!presenter->synchronize(640, 480, two_guests, menus, {}, {}) ||
          native.isVisible) return 35;
    }
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {}) ||
        native.isVisible) return 35;
    NSNotification* deminimized =
        [NSNotification notificationWithName:NSWindowDidDeminiaturizeNotification
                                      object:native];
    [native.delegate windowDidDeminiaturize:deminimized];
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {}) ||
        !native.isVisible) return 36;
    guest.bounds[2] = 140;
    guest.bounds[3] = 240;
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {})) return 9;
    ClassicIntegratedGeometryRequest geometry;
    if (!presenter->take_geometry_request(geometry, found) || found) return 25;
    const auto original_bounds = guest.bounds;
    [native setFrame:NSOffsetRect(native.frame, 12, -9) display:YES];
    if (!presenter->take_geometry_request(geometry, found) || !found ||
        geometry.guest_id != guest.guest_id || geometry.bounds == original_bounds ||
        geometry.bounds[2] - geometry.bounds[0] !=
            original_bounds[2] - original_bounds[0] ||
        geometry.bounds[3] - geometry.bounds[1] !=
            original_bounds[3] - original_bounds[1]) return 26;
    guest.bounds = geometry.bounds;
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {}) ||
        !presenter->take_geometry_request(geometry, found) || found) return 27;

    // A window first seen at its final bounds is placed there, not at AppKit's default.
    ClassicIntegratedWindow placed;
    placed.guest_id = 0x9abc;
    placed.title = {'P', 'l', 'a', 'c', 'e', 'd'};
    placed.bounds = {148, 96, 332, 544};
    placed.visible = true;
    const std::array placed_pair{guest, placed};
    if (!presenter->synchronize(640, 480, placed_pair, menus, {}, {})) return 38;
    NSWindow* placed_native = titled_window(@"Placed");
    const NSRect guest_content = [NSWindow contentRectForFrameRect:native.frame
                                                          styleMask:native.styleMask];
    const CGFloat placed_scale = NSWidth(guest_content) / (guest.bounds[3] - guest.bounds[1]);
    const CGFloat area_x = NSMinX(guest_content) - guest.bounds[1] * placed_scale;
    const CGFloat area_top = NSMaxY(guest_content) + guest.bounds[0] * placed_scale;
    const NSRect placed_content = placed_native ?
        [NSWindow contentRectForFrameRect:placed_native.frame
                                styleMask:placed_native.styleMask] : NSZeroRect;
    if (!placed_native ||
        std::abs(NSMinX(placed_content) - (area_x + 96 * placed_scale)) > 1 ||
        std::abs(NSMaxY(placed_content) - (area_top - 148 * placed_scale)) > 1 ||
        !presenter->take_geometry_request(geometry, found) || found) {
      std::fprintf(stderr, "placed window frame %.0f,%.0f expected %.0f,%.0f\n",
                   NSMinX(placed_content), NSMaxY(placed_content),
                   area_x + 96 * placed_scale, area_top - 148 * placed_scale);
      return 38;
    }
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {})) return 38;

    NSView* view = native.contentView;
    const NSPoint local_center = NSMakePoint(NSMidX(view.bounds), NSMidY(view.bounds));
    NSEvent* mouse_down = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                              location:local_center
                                         modifierFlags:0
                                             timestamp:0
                                          windowNumber:native.windowNumber
                                               context:nil
                                           eventNumber:2
                                            clickCount:1
                                              pressure:1];
    [view mouseDown:mouse_down];
    if (!presenter->input_event(1u << 1, true, event, found) || !found ||
        event.h != guest.bounds[1] + (guest.bounds[3] - guest.bounds[1]) / 2 ||
        event.v != guest.bounds[0] + (guest.bounds[2] - guest.bounds[0]) / 2 ||
        (event.modifiers & 0x80)) return 28;
    for (int i = 0; i < 2; ++i)
      if (!presenter->input_event(0, false, event, found) || found ||
          (event.modifiers & 0x80)) return 28;
    for (const auto& fraction : {std::array{1.5, -0.25}, std::array{-0.25, 1.5}}) {
      const NSPoint outside = [view convertPoint:NSMakePoint(
          view.bounds.size.width * fraction[0], view.bounds.size.height * fraction[1])
                                          toView:nil];
      NSEvent* drag = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDragged
                                        location:outside
                                   modifierFlags:0
                                       timestamp:0
                                    windowNumber:native.windowNumber
                                         context:nil
                                     eventNumber:2
                                      clickCount:1
                                        pressure:1];
      [view mouseDragged:drag];
      const int expected_h = (int)std::floor(guest.bounds[1] +
          (guest.bounds[3] - guest.bounds[1]) * fraction[0]);
      const int expected_v = (int)std::floor(guest.bounds[0] +
          (guest.bounds[2] - guest.bounds[0]) * fraction[1]);
      if (!presenter->input_event(0, false, event, found) || found ||
          event.h != expected_h || event.v != expected_v || (event.modifiers & 0x80)) {
        std::fprintf(stderr, "native drag outside its source window was pinned or lost\n");
        return 28;
      }
    }
    NSEvent* mouse_up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
                                            location:local_center
                                       modifierFlags:0
                                           timestamp:0
                                        windowNumber:native.windowNumber
                                             context:nil
                                         eventNumber:2
                                          clickCount:1
                                            pressure:0];
    [view mouseUp:mouse_up];
    if (!presenter->input_event(1u << 2, true, event, found) || !found ||
        !(event.modifiers & 0x80) ||
        !presenter->input_event(0, false, event, found) || found ||
        !(event.modifiers & 0x80)) return 29;

    const NSRect content = [NSWindow contentRectForFrameRect:native.frame
                                                     styleMask:native.styleMask];
    NSRect larger_content = content;
    larger_content.size.width += 20;
    larger_content.size.height += 15;
    [native setFrame:[NSWindow frameRectForContentRect:larger_content
                                              styleMask:native.styleMask]
             display:YES];
    const int old_height = guest.bounds[2] - guest.bounds[0];
    const int old_width = guest.bounds[3] - guest.bounds[1];
    if (!presenter->take_geometry_request(geometry, found) || !found ||
        geometry.guest_id != guest.guest_id ||
        geometry.bounds[2] - geometry.bounds[0] <= old_height ||
        geometry.bounds[3] - geometry.bounds[1] <= old_width) {
      std::fprintf(stderr, "host resize geometry missing/invalid: found=%d id=%x "
                   "got=%d,%d,%d,%d old=%d,%d,%d,%d\n", found, geometry.guest_id,
                   geometry.bounds[0], geometry.bounds[1], geometry.bounds[2],
                   geometry.bounds[3], guest.bounds[0], guest.bounds[1],
                   guest.bounds[2], guest.bounds[3]);
      return 30;
    }
    guest.bounds = geometry.bounds;
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {}) ||
        !presenter->take_geometry_request(geometry, found) || found ||
        (int)NSWidth(native.contentView.bounds) !=
            guest.bounds[3] - guest.bounds[1] ||
        (int)NSHeight(native.contentView.bounds) !=
            guest.bounds[2] - guest.bounds[0]) return 31;

    NSEvent* down = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                      location:NSZeroPoint
                                 modifierFlags:(NSEventModifierFlagShift |
                                                NSEventModifierFlagOption)
                                     timestamp:0
                                  windowNumber:native.windowNumber
                                       context:nil
                                    characters:@"A"
                   charactersIgnoringModifiers:@"a"
                                     isARepeat:NO
                                       keyCode:0];
    [view keyDown:down];
    if (!presenter->input_event(1u << 3, true, event, found) ||
        !found || event.what != 3 || event.message != 'A' ||
        event.modifiers != (0x0080 | 0x0200 | 0x0800)) return 12;
    std::array<uint8_t, 16> keys{};
    if (!presenter->key_state(keys) || keys[0] != 0x01) return 13;

    NSEvent* repeat = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                        location:NSZeroPoint
                                   modifierFlags:NSEventModifierFlagShift
                                       timestamp:0
                                    windowNumber:native.windowNumber
                                         context:nil
                                      characters:@"A"
                     charactersIgnoringModifiers:@"a"
                                       isARepeat:YES
                                         keyCode:0];
    [view keyDown:repeat];
    if (!presenter->input_event(1u << 5, true, event, found) ||
        !found || event.what != 5 || event.message != 'A') return 14;

    NSEvent* up = [NSEvent keyEventWithType:NSEventTypeKeyUp
                                    location:NSZeroPoint
                               modifierFlags:0
                                   timestamp:0
                                windowNumber:native.windowNumber
                                     context:nil
                                  characters:@"a"
                 charactersIgnoringModifiers:@"a"
                                   isARepeat:NO
                                     keyCode:0];
    [view keyUp:up];
    if (!presenter->input_event(1u << 4, true, event, found) ||
        !found || event.what != 4 || event.message != 'a' ||
        !presenter->key_state(keys) || keys[0] != 0) return 15;

    NSEvent* shift_down = [NSEvent keyEventWithType:NSEventTypeFlagsChanged
                                            location:NSZeroPoint
                                       modifierFlags:NSEventModifierFlagShift
                                           timestamp:0
                                        windowNumber:native.windowNumber
                                             context:nil
                                          characters:@""
                         charactersIgnoringModifiers:@""
                                           isARepeat:NO
                                             keyCode:56];
    [view flagsChanged:shift_down];
    if (!presenter->input_event(1u << 3, true, event, found) ||
        !found || event.what != 3 || event.message != (56u << 8) ||
        !presenter->key_state(keys) || !(keys[7] & 0x01)) return 16;
    NSEvent* shift_up = [NSEvent keyEventWithType:NSEventTypeFlagsChanged
                                          location:NSZeroPoint
                                     modifierFlags:0
                                         timestamp:0
                                      windowNumber:native.windowNumber
                                           context:nil
                                        characters:@""
                       charactersIgnoringModifiers:@""
                                         isARepeat:NO
                                           keyCode:56];
    [view flagsChanged:shift_up];
    if (!presenter->input_event(1u << 4, true, event, found) ||
        !found || event.what != 4 || !presenter->key_state(keys) ||
        (keys[7] & 0x01)) return 17;

    NSEvent* physical_up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
                                               location:NSMakePoint(10, 10)
                                          modifierFlags:0
                                              timestamp:0
                                           windowNumber:native.windowNumber
                                                context:nil
                                            eventNumber:1
                                             clickCount:1
                                               pressure:0];
    [view mouseUp:physical_up];
    [NSApplication.sharedApplication sendAction:select.action to:select.target from:select];
    NativeMenuRuntimeBridge runtime_bridge(*presenter, {guest}, {make_menu()});
    const int menu_guest_result = run_native_menu_guest(runtime_bridge);
    if (menu_guest_result != 0 || !runtime_bridge.selection_delivered() ||
        !runtime_bridge.selection_followed_events()) {
      std::fprintf(stderr, "native menu guest failed: result=%d selected=%d tag=%08x "
                   "events=%d\n", menu_guest_result, runtime_bridge.selection_delivered(),
                   runtime_bridge.selection_result(), runtime_bridge.selection_followed_events());
      return 24;
    }
    [view mouseDown:mouse_down];
    if (!presenter->input_event(1u << 1, true, event, found) || !found) return 24;
    [NSApplication.sharedApplication sendAction:select.action to:select.target from:select];
    if (!presenter->input_event(1u << 1, true, event, found) || !found ||
        !presenter->take_menu_selection(selection, found) || !found ||
        !presenter->input_event(0, false, event, found) ||
        !(event.modifiers & 0x0080)) return 24;
    for (bool indirect : {false, true}) {
      DialogRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      const int result = run_resource_dialog(bridge, quickdraw, indirect);
      if (result != 0 || bridge.calls != 2 || bridge.draws != 3 || !bridge.dismissed) {
        std::fprintf(stderr, "resource dialog failed: indirect=%d result=%d calls=%d draws=%d\n",
                     indirect, result, bridge.calls, bridge.draws);
        return 45;
      }
    }
    for (DialogCase test_case : {DialogCase::Missing, DialogCase::Malformed,
                                 DialogCase::Unsupported, DialogCase::BadCallback}) {
      DialogRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      const int result = run_resource_dialog(bridge, quickdraw, false, test_case);
      const int expected = test_case == DialogCase::Missing ? 0 : 126;
      if (result != expected || bridge.calls) {
        std::fprintf(stderr, "invalid resource dialog failed: case=%d result=%d\n",
                     (int)test_case, result);
        return 45;
      }
    }
    {
      DialogRuntimeBridge bridge(presenter.get());
      TestQuickDraw quickdraw;
      const int result = run_resource_dialog(bridge, quickdraw, false);
      if (result != 0 || bridge.clicks != 2 || !bridge.dismissed) {
        std::fprintf(stderr, "native resource dialog failed: result=%d clicks=%d\n",
                     result, bridge.clicks);
        return 45;
      }
    }
    for (bool indirect : {false, true}) {
      for (uint16_t duration : {uint16_t{0}, uint16_t{30}, uint16_t{0xffff}}) {
        AlertRuntimeBridge bridge;
        TestQuickDraw quickdraw;
        if (run_sysbeep_guest(bridge, quickdraw, indirect, duration) != 0 ||
            quickdraw.alert_sounds() != 1) {
          std::fprintf(stderr, "SysBeep failed: indirect=%d duration=%d sounds=%u\n",
                       indirect, (int16_t)duration, quickdraw.alert_sounds());
          return 45;
        }
      }
      AlertRuntimeBridge bridge;
      TestQuickDraw unavailable;
      unavailable.set_alert_sound_available(false);
      if (run_sysbeep_guest(bridge, unavailable, indirect, 1) != 126 ||
          unavailable.alert_sounds() != 1) {
        std::fprintf(stderr, "unavailable SysBeep was not reported\n");
        return 45;
      }
    }
    for (bool indirect : {false, true}) {
      AlertRuntimeBridge alert_bridge;
      TestQuickDraw alert_quickdraw;
      const int alert_result = run_alert_guest(alert_bridge, alert_quickdraw, indirect);
      if (alert_result != 0 || !alert_bridge.called() || !alert_bridge.dismissed() ||
          alert_quickdraw.pictures_drawn() != 1 || alert_quickdraw.alert_sounds() != 0) {
        std::fprintf(stderr, "alert guest failed: result=%d called=%d pictures=%u\n",
                     alert_result, alert_bridge.called(), alert_quickdraw.pictures_drawn());
        return 45;
      }
    }
    if (!test_alert_icons(*presenter)) return 45;
    {
      AlertRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      if (run_alert_guest(bridge, quickdraw, false, AlertCase::Normal, true) != 0 ||
          !bridge.called() || quickdraw.alert_sounds() != 3) {
        std::fprintf(stderr, "displayed alert did not request three sounds\n");
        return 45;
      }
    }
    for (AlertCase test_case : {AlertCase::Missing, AlertCase::Suppressed,
                                AlertCase::Malformed, AlertCase::Filter,
                                AlertCase::MissingPicture}) {
      AlertRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      const int result = run_alert_guest(bridge, quickdraw, false, test_case);
      const bool returns_without_display = test_case == AlertCase::Missing ||
                                           test_case == AlertCase::Suppressed;
      if (result != (returns_without_display ? 0 : 126) || bridge.called() ||
          quickdraw.alert_sounds() != 0) {
        std::fprintf(stderr, "alert edge case %d failed: result=%d called=%d\n",
                     (int)test_case, result, bridge.called());
        return 45;
      }
    }
    for (size_t calls = 1; calls <= 5; ++calls) {
      AlertRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      const std::array<uint16_t, 5> ids{1000, 1000, 1000, 1000, 1000};
      const std::array<unsigned, 5> expected{0, 1, 3, 6, 9};
      const int result = run_alert_stages(bridge, quickdraw, std::span(ids).first(calls));
      if (result != 0 || bridge.called() || quickdraw.alert_sounds() != expected[calls - 1]) {
        std::fprintf(stderr, "alert stage %zu failed: result=%d sounds=%u\n",
                     calls, result, quickdraw.alert_sounds());
        return 46;
      }
    }
    {
      AlertRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      const std::array<uint16_t, 4> ids{1000, 1000, 1001, 1000};
      if (run_alert_stages(bridge, quickdraw, ids) != 0 || bridge.called() ||
          quickdraw.alert_sounds() != 1) {
        std::fprintf(stderr, "alert stage did not reset when its ID changed\n");
        return 46;
      }
    }
    {
      AlertRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      if (run_alert_stage_accessors(bridge, quickdraw) != 0 || bridge.called() ||
          quickdraw.alert_sounds() != 10) {
        std::fprintf(stderr, "alert stage accessor or reset failed\n");
        return 46;
      }
    }
    for (bool indirect : {false, true}) {
      for (AlertSoundCase test_case : {AlertSoundCase::Callback, AlertSoundCase::Nested,
                                       AlertSoundCase::SysBeep, AlertSoundCase::Change,
                                       AlertSoundCase::Null, AlertSoundCase::Invalid,
                                       AlertSoundCase::Descriptor, AlertSoundCase::BadStack}) {
        AlertRuntimeBridge bridge;
        TestQuickDraw quickdraw;
        const bool rejected = test_case == AlertSoundCase::Invalid ||
                              test_case == AlertSoundCase::Descriptor ||
                              test_case == AlertSoundCase::BadStack;
        const int result = run_custom_alert_sound(bridge, quickdraw, indirect, test_case);
        if (result != (rejected ? 126 : 0) ||
            quickdraw.alert_sounds() != (test_case == AlertSoundCase::SysBeep ? 1u : 0u) ||
            bridge.called()) {
          std::fprintf(stderr, "custom alert sound case %d indirect=%d failed: %d\n",
                       (int)test_case, indirect, result);
          return 46;
        }
      }
    }
    {
      AlertRuntimeBridge bridge;
      TestQuickDraw quickdraw;
      quickdraw.set_alert_sound_available(false);
      const std::array<uint16_t, 2> ids{1000, 1000};
      if (run_alert_stages(bridge, quickdraw, ids) != 126 ||
          quickdraw.alert_sounds() != 1) {
        std::fprintf(stderr, "unavailable alert sound was not reported\n");
        return 46;
      }
    }
    AlertRuntimeBridge invalid_alert_bridge(nullptr, true);
    TestQuickDraw invalid_alert_quickdraw;
    if (run_alert_guest(invalid_alert_bridge, invalid_alert_quickdraw, false) != 126 ||
        !invalid_alert_bridge.called() || !invalid_alert_bridge.dismissed()) {
      std::fprintf(stderr, "invalid alert selection did not clean up\n");
      return 45;
    }
    AlertRuntimeBridge native_alert_bridge(presenter.get());
    TestQuickDraw native_alert_quickdraw;
    const int native_alert_result =
        run_alert_guest(native_alert_bridge, native_alert_quickdraw, false);
    if (native_alert_result != 0 || !native_alert_bridge.called() ||
        !native_alert_bridge.clicked()) {
      std::fprintf(stderr, "native alert guest failed: result=%d called=%d clicked=%d\n",
                   native_alert_result, native_alert_bridge.called(), native_alert_bridge.clicked());
      return 46;
    }
    TestQuickDraw icon_quickdraw;
    const int icon_guest_result = run_color_icon_guest(*presenter, icon_quickdraw);
    if (icon_guest_result != 0 || !icon_quickdraw.icon_drawn()) {
      std::fprintf(stderr, "color icon guest failed: result=%d drawn=%d\n",
                   icon_guest_result, icon_quickdraw.icon_drawn());
      return 43;
    }
    TestQuickDraw select_quickdraw;
    const int select_guest_result = run_select_window_guest(*presenter, select_quickdraw);
    if (select_guest_result != 0) {
      std::fprintf(stderr, "window selection guest failed: result=%d\n", select_guest_result);
      return 44;
    }
    TestQuickDraw dispose_quickdraw;
    if (run_dispose_background_window_guest(*presenter, dispose_quickdraw) != 0) {
      std::fprintf(stderr, "background window disposal failed\n");
      return 44;
    }
    TestQuickDraw activation_quickdraw;
    if (run_window_activation_guest(*presenter, activation_quickdraw) != 0 ||
        !activation_quickdraw.text_visible()) {
      std::fprintf(stderr, "window activation events failed\n");
      return 44;
    }
    PaletteQuickDraw palette_quickdraw;
    if (run_palette_update_guest(*presenter, palette_quickdraw) != 0) {
      std::fprintf(stderr, "palette update events failed\n");
      return 44;
    }
    TestQuickDraw update_quickdraw;
    const int update_guest_result = run_multiwindow_update_guest(*presenter, update_quickdraw);
    if (update_guest_result != 0) {
      std::fprintf(stderr, "multiwindow update guest failed: result=%d\n", update_guest_result);
      return 44;
    }
    TestQuickDraw exposure_quickdraw;
    NativeExposureRuntimeBridge exposure_bridge(*presenter, exposure_quickdraw);
    const int exposure_guest_result =
        run_native_exposure_guest(exposure_bridge, exposure_quickdraw);
    if (exposure_guest_result != 0 || !exposure_bridge.visible_sample_seen() ||
        !exposure_bridge.hidden_sync_seen() || !exposure_bridge.screen_copy_seen() ||
        !exposure_bridge.surface_restored() || !exposure_bridge.framebuffer_changed()) {
      std::fprintf(stderr, "native exposure guest failed: result=%d visible=%d "
                   "hidden=%d copied=%d restored=%d changed=%d before=%u after=%u copies=%zu\n",
                   exposure_guest_result, exposure_bridge.visible_sample_seen(),
                   exposure_bridge.hidden_sync_seen(), exposure_bridge.screen_copy_seen(),
                   exposure_bridge.surface_restored(), exposure_bridge.framebuffer_changed(),
                   exposure_bridge.visible_sample(),
                   exposure_bridge.exposed_pixel(), exposure_quickdraw.screen_copy_count());
      return 34;
    }
    TestQuickDraw lifecycle_quickdraw;
    NativeLifecycleRuntimeBridge lifecycle_bridge(*presenter);
    const int lifecycle_guest_result =
        run_native_lifecycle_guest(lifecycle_bridge, lifecycle_quickdraw);
    if (lifecycle_guest_result != 0 || !lifecycle_bridge.both_shown() ||
        !lifecycle_bridge.main_kept() || lifecycle_bridge.syncs_after_disposal() < 2 ||
        lifecycle_bridge.close_requested()) {
      std::fprintf(stderr, "native lifecycle guest failed: result=%d both=%d kept=%d "
                   "syncs=%d close=%d\n", lifecycle_guest_result,
                   lifecycle_bridge.both_shown(), lifecycle_bridge.main_kept(),
                   lifecycle_bridge.syncs_after_disposal(), lifecycle_bridge.close_requested());
      return 37;
    }
    TestQuickDraw close_quickdraw;
    NativeLifecycleRuntimeBridge close_bridge(*presenter, true);
    if (run_native_close_guest(close_bridge, close_quickdraw) != 0 ||
        !close_bridge.close_sent() || !close_bridge.stayed_open() ||
        close_bridge.close_requested()) {
      std::fprintf(stderr, "native close event guest failed\n");
      return 37;
    }
    TestQuickDraw dialog_quickdraw;
    NativeDialogRuntimeBridge dialog_bridge(*presenter);
    const int dialog_guest_result = run_native_dialog_guest(dialog_bridge, dialog_quickdraw);
    if (dialog_guest_result != 0 || !dialog_bridge.seen() || !dialog_bridge.untitled() ||
        !dialog_bridge.borderless()) {
      std::fprintf(stderr, "native dialog guest failed: result=%d seen=%d untitled=%d "
                   "borderless=%d\n", dialog_guest_result, dialog_bridge.seen(),
                   dialog_bridge.untitled(), dialog_bridge.borderless());
      return 39;
    }

    TestQuickDraw band_quickdraw;
    NativeBandRuntimeBridge band_bridge(*presenter);
    const int band_guest_result = run_native_band_guest(band_bridge, band_quickdraw);
    if (band_guest_result != 0 || band_bridge.full() < 8 || band_bridge.inset() < 8 ||
        band_bridge.bare() < 1 || band_bridge.mismatches() || band_bridge.requests()) {
      std::fprintf(stderr, "native band guest failed: result=%d full=%d inset=%d bare=%d "
                   "mismatches=%d requests=%d\n", band_guest_result, band_bridge.full(),
                   band_bridge.inset(), band_bridge.bare(), band_bridge.mismatches(),
                   band_bridge.requests());
      return 42;
    }

    // Rows under the guest menu bar are not presented, through repeated full-screen and inset
    // transitions; host mouse positions and moves map back to the guest's own coordinates.
    {
      std::vector<uint8_t> band_pixels(640 * 480);
      for (size_t y = 0; y < 480; ++y)
        std::fill_n(band_pixels.begin() + y * 640, 640, (uint8_t)(y % 251 + 1));
      std::vector<uint8_t> band_table(8 + 256 * 8, 0);
      for (size_t i = 0; i < 256; ++i) {
        band_table[8 + i * 8 + 2] = (uint8_t)i;
        band_table[8 + i * 8 + 3] = (uint8_t)i;
      }
      auto first_row_red = [](NSWindow* window) -> int {
        NSImage* image = [window.contentView valueForKey:@"image"];
        for (NSImageRep* rep in image.representations)
          if ([rep isKindOfClass:NSBitmapImageRep.class])
            return (int)((NSBitmapImageRep*)rep).bitmapData[0];
        return -1;
      };
      ClassicIntegratedWindow band;
      band.guest_id = 0xbadd;
      band.title = {'B', 'a', 'n', 'd'};
      band.visible = true;
      for (int i = 0; i < 12; ++i) {
        const bool full = i % 2 == 0;
        band.bounds = full ? std::array<int16_t, 4>{0, 0, 480, 640}
                           : std::array<int16_t, 4>{36, 52, 444, 588};
        band.hidden_top = full ? 20 : 0;
        band.visible_content = {{band.bounds[0], band.bounds[1], band.bounds[2], band.bounds[3]}};
        if (!presenter->synchronize(640, 480, std::span(&band, 1), menus, band_pixels,
                                    band_table)) return 41;
        NSWindow* window = titled_window(@"Band");
        const int shown_top = band.bounds[0] + band.hidden_top;
        NSImage* image = [window.contentView valueForKey:@"image"];
        if (!window || !window.isVisible ||
            (int)image.size.height != band.bounds[2] - shown_top ||
            (int)image.size.width != band.bounds[3] - band.bounds[1] ||
            first_row_red(window) != shown_top % 251 + 1 ||
            !presenter->take_geometry_request(geometry, found) || found) {
          std::fprintf(stderr, "menu band transition %d: height=%.0f row=%d found=%d\n", i,
                       window ? NSHeight(window.contentView.bounds) : 0.0,
                       window ? first_row_red(window) : -1, found);
          return 41;
        }
      }
      band.bounds = {0, 0, 200, 300};
      band.hidden_top = 20;
      band.visible_content = {{0, 0, 200, 300}};
      if (!presenter->synchronize(640, 480, std::span(&band, 1), menus, band_pixels,
                                  band_table)) return 41;
      NSWindow* band_native = titled_window(@"Band");
      NSView* band_view = band_native.contentView;
      NSEvent* band_down = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                              location:[band_view convertPoint:NSMakePoint(5, 0.25)
                                                                        toView:nil]
                                         modifierFlags:0
                                             timestamp:0
                                          windowNumber:band_native.windowNumber
                                               context:nil
                                           eventNumber:3
                                            clickCount:1
                                              pressure:1];
      [band_view mouseDown:band_down];
      if (!presenter->input_event(1u << 1, true, event, found) || !found ||
          event.v != 20 || event.h != 5) {
        std::fprintf(stderr, "menu band mouse %d,%d\n", event.v, event.h);
        return 41;
      }
      NSEvent* band_up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
                                            location:band_down.locationInWindow
                                       modifierFlags:0
                                           timestamp:0
                                        windowNumber:band_native.windowNumber
                                             context:nil
                                         eventNumber:3
                                            clickCount:1
                                               pressure:0];
      [band_view mouseUp:band_up];
      if (!presenter->input_event(1u << 2, true, event, found) || !found) return 41;
      // Moving the shown part down by 30 guest pixels moves the whole guest window by 30.
      const CGFloat band_scale = NSWidth([NSWindow contentRectForFrameRect:band_native.frame
          styleMask:band_native.styleMask]) / 300;
      [band_native setFrame:NSOffsetRect(band_native.frame, 0, -30 * band_scale) display:YES];
      if (!presenter->take_geometry_request(geometry, found) || !found ||
          geometry.bounds != std::array<int16_t, 4>{30, 0, 230, 300}) {
        std::fprintf(stderr, "menu band move %d,%d,%d,%d\n", geometry.bounds[0],
                     geometry.bounds[1], geometry.bounds[2], geometry.bounds[3]);
        return 41;
      }
      if (!presenter->synchronize(640, 480, {}, menus, {}, {})) return 41;
    }

    // The guest's order wins over the host raising a window, without activating it or
    // bringing back a minimized one; a guest reorder still goes through.
    {
      ClassicIntegratedWindow front;
      front.guest_id = 0xf0;
      front.title = {'F', 'r', 'o', 'n', 't'};
      front.bounds = {100, 100, 200, 300};
      front.visible = true;
      ClassicIntegratedWindow back;
      back.guest_id = 0xb0;
      back.title = {'B', 'a', 'c', 'k'};
      back.bounds = {60, 60, 300, 400};
      back.visible = true;
      std::array stacked{front, back};
      if (!presenter->synchronize(640, 480, stacked, menus, {}, {})) return 40;
      NSWindow* front_native = titled_window(@"Front");
      NSWindow* back_native = titled_window(@"Back");
      auto depth = [](NSWindow* window) {
        return [[NSWindow windowNumbersWithOptions:0] indexOfObject:@(window.windowNumber)];
      };
      if (!front_native || !back_native || depth(front_native) > depth(back_native)) return 40;
      [back_native orderFront:nil];
      if (depth(front_native) < depth(back_native)) return 40;
      NSWindow* key_before = NSApplication.sharedApplication.keyWindow;
      if (!presenter->synchronize(640, 480, stacked, menus, {}, {}) ||
          depth(front_native) > depth(back_native) ||
          NSApplication.sharedApplication.keyWindow != key_before) {
        std::fprintf(stderr, "guest stacking not restored: front=%lu back=%lu\n",
                     (unsigned long)depth(front_native), (unsigned long)depth(back_native));
        return 40;
      }
      [front_native orderOut:nil];
      [front_native.delegate windowDidMiniaturize:
          [NSNotification notificationWithName:NSWindowDidMiniaturizeNotification
                                        object:front_native]];
      for (int i = 0; i < 3; ++i)
        if (!presenter->synchronize(640, 480, stacked, menus, {}, {}) ||
            front_native.isVisible) return 40;
      [front_native.delegate windowDidDeminiaturize:
          [NSNotification notificationWithName:NSWindowDidDeminiaturizeNotification
                                        object:front_native]];
      if (!presenter->synchronize(640, 480, stacked, menus, {}, {}) ||
          !front_native.isVisible || depth(front_native) > depth(back_native)) return 40;
      std::array reordered{back, front};
      if (!presenter->synchronize(640, 480, reordered, menus, {}, {}) ||
          depth(back_native) > depth(front_native)) return 40;
      if (!presenter->synchronize(640, 480, {}, menus, {}, {})) return 40;
    }
    TestQuickDraw test_quickdraw;
    NativeGeometryRuntimeBridge geometry_bridge(*presenter);
    const int geometry_guest_result =
        run_native_geometry_guest(geometry_bridge, test_quickdraw);
    const auto guest_bounds = geometry_bridge.delivered_bounds();
    const auto geometry_original_bounds = geometry_bridge.original_bounds();
    const auto surface_origin = test_quickdraw.last_draw_origin();
    const auto drawn_global = test_quickdraw.last_draw_global();
    if (geometry_guest_result != 0 || !geometry_bridge.resize_requested() ||
        !geometry_bridge.geometry_delivered() ||
        !geometry_bridge.moved_content_preserved() ||
        !test_quickdraw.line_drawn() || test_quickdraw.drawn_pixel_value() != 0xd5 ||
        surface_origin[0] != -guest_bounds[1] || surface_origin[1] != -guest_bounds[0] ||
        drawn_global[0] != guest_bounds[1] + 70 ||
        drawn_global[1] != guest_bounds[0] + 60 ||
        guest_bounds[2] - guest_bounds[0] != 115 ||
        guest_bounds[3] - guest_bounds[1] != 170) {
      std::fprintf(stderr, "native geometry guest failed: result=%d resize=%d "
                   "request=%d bounds=%d,%d,%d,%d old=%d,%d,%d,%d "
                   "retained=%d draw=%d pixel=%u origin=%d,%d point=%d,%d\n",
                   geometry_guest_result,
                   geometry_bridge.resize_requested(), geometry_bridge.geometry_delivered(),
                   guest_bounds[0], guest_bounds[1], guest_bounds[2], guest_bounds[3],
                   geometry_original_bounds[0], geometry_original_bounds[1],
                   geometry_original_bounds[2], geometry_original_bounds[3],
                   geometry_bridge.moved_content_preserved(),
                   test_quickdraw.line_drawn(),
                   test_quickdraw.drawn_pixel_value(), surface_origin[0], surface_origin[1],
                   drawn_global[0], drawn_global[1]);
      return 32;
    }
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {}))
      return 33;
    native = titled_window(@"Test");
    if (!native || !native.isVisible) return 33;
    view = native.contentView;

    int idle_ticks = 0;
    presenter->set_idle_callback([&idle_ticks] { ++idle_ticks; });
    NSMenu* menu_before_tracking = NSApplication.sharedApplication.mainMenu;
    NSDate* default_deadline = [NSDate dateWithTimeIntervalSinceNow:0.08];
    while (default_deadline.timeIntervalSinceNow > 0)
      [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:default_deadline];
    if (idle_ticks != 0) {
      std::fprintf(stderr, "tracking idle timer fired in default mode: %d\n", idle_ticks);
      return 18;
    }
    bool entered_nested_loop = false;
    presenter->set_idle_callback([&] {
      ++idle_ticks;
      if (entered_nested_loop) return;
      entered_nested_loop = true;
      NSDate* nested_deadline = [NSDate dateWithTimeIntervalSinceNow:0.05];
      while (nested_deadline.timeIntervalSinceNow > 0)
        [[NSRunLoop mainRunLoop] runMode:NSEventTrackingRunLoopMode
                              beforeDate:nested_deadline];
    });
    NSDate* tracking_deadline = [NSDate dateWithTimeIntervalSinceNow:0.08];
    while (!idle_ticks && tracking_deadline.timeIntervalSinceNow > 0)
      [[NSRunLoop mainRunLoop] runMode:NSEventTrackingRunLoopMode
                            beforeDate:tracking_deadline];
    presenter->set_idle_callback({});
    if (idle_ticks < 1 || !entered_nested_loop ||
        NSApplication.sharedApplication.mainMenu != menu_before_tracking) {
      return 18;
    }

    guest.visible = false;
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {}) ||
        native.isVisible) return 10;
    if (!presenter->synchronize(640, 480, {}, menus, {}, {}) ||
        (titled_window(@"Test") && titled_window(@"Test").isVisible)) return 11;
    bool close_requested = true;
    if (!presenter->take_close_request(close_requested) || close_requested) return 19;

    guest.visible = true;
    if (!presenter->synchronize(640, 480, std::span(&guest, 1), menus, {}, {})) return 20;
    native = titled_window(@"Test");
    if (!native || !native.isVisible) return 21;
    [native performClose:nil];
    ClassicInputEvent close_event;
    bool close_found = false;
    if (!presenter->input_event(1u << 1, true, close_event, close_found) ||
        !close_found || close_event.close_window != guest.guest_id || !native.isVisible ||
        !presenter->take_close_request(close_requested) || close_requested) return 22;
    if (!test_region_drag(*presenter)) return 85;
    presenter.reset();
    if (![NSFileManager.defaultManager fileExistsAtPath:guest_path]) return 43;
    if (![NSFileManager.defaultManager removeItemAtPath:test_directory error:&file_error]) return 43;
    if (!original_name || !wait_for_name(original_name)) {
      std::fprintf(stderr, "display name restore: expected %s, got %s\n",
                   original_name.UTF8String ?: "(null)",
                   NSRunningApplication.currentApplication.localizedName.UTF8String ?: "(null)");
      return 26;
    }
    presenter = create_classic_integrated_presentation(
        "/Games/Bundle Name.app/Contents/MacOS/Executable", -1, {}, error);
    if (!presenter || !presenter->synchronize(640, 480, {}, menus, {}, {}) ||
        !wait_for_name(@"Bundle Name")) return 27;
    presenter.reset();
    NSImage* original_icon = NSApplication.sharedApplication.applicationIconImage;
    for (unsigned depth : {8u, 4u, 0u}) {
      std::vector<ClassicResource> icon_resources;
      int icon_fork = make_icon_fork(icon_resources, depth);
      if (icon_fork < 0) return 35;
      presenter = create_classic_integrated_presentation(
          "/Games/Icon Test", icon_fork, icon_resources, error);
      close(icon_fork);
      if (!presenter) return 35;
      NSImage* icon = NSApplication.sharedApplication.applicationIconImage;
      CGImageRef image = [icon CGImageForProposedRect:nil context:nil hints:nil];
      if (!image || CGImageGetWidth(image) < 32 || CGImageGetHeight(image) < 32)
        return 35;
      NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc] initWithCGImage:image];
      NSInteger scale = (NSInteger)CGImageGetWidth(image) / 32;
      auto pixel = [&](NSInteger x) {
        return [[bitmap colorAtX:x * scale y:4 * scale]
            colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
      };
      NSColor* black = pixel(4);
      NSColor* white = pixel(12);
      NSColor* red = pixel(20);
      NSColor* clear = pixel(28);
      if (!black || !white || !red || !clear || black.redComponent > 0.1 ||
          white.redComponent < 0.95 || black.alphaComponent < 0.95 ||
          clear.alphaComponent > 0.05 ||
          (depth && (red.redComponent < 0.8 || red.greenComponent > 0.4 ||
                     red.blueComponent > 0.3))) {
        std::fprintf(stderr, "Classic Dock icon depth %u: black=%s white=%s red=%s clear=%s\n",
                     depth, black.description.UTF8String, white.description.UTF8String,
                     red.description.UTF8String, clear.description.UTF8String);
        return 36;
      }
      presenter.reset();
      if (NSApplication.sharedApplication.applicationIconImage != original_icon) return 37;
    }
  }
  return 0;
}
