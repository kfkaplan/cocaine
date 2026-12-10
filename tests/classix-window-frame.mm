#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "ClassixWindowFrame.h"
#include "ClassixDesktop.h"
#include "ClassixWindowOrder.h"
#include "CXIOSurfaceView.h"

static bool testWindowOrdering()
{
  NSWindow* first = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(0, 0, 20, 20)
      styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
  NSWindow* second = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(0, 0, 20, 20)
      styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
  NSWindow* third = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(0, 0, 20, 20)
      styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
  [first orderFront:nil];
  [second orderFront:nil];
  [third orderFront:nil];
  ClassixOrderWindowBehind(third, first);
  NSArray<NSWindow*>* ordered = NSApp.orderedWindows;
  bool ok = [ordered indexOfObject:second] < [ordered indexOfObject:first] &&
      [ordered indexOfObject:first] < [ordered indexOfObject:third];
  ClassixOrderWindowBehind(second, nil);
  ordered = NSApp.orderedWindows;
  ok = ok && [ordered indexOfObject:first] < [ordered indexOfObject:third] &&
      [ordered indexOfObject:third] < [ordered indexOfObject:second];
  ClassixWindowOrderGuard guard;
  guard.begin(second, @[first, third, second], first);
  NSNotification* resign = [NSNotification
      notificationWithName:NSWindowDidResignKeyNotification object:first];
  ok = ok && guard.handle(resign);
  [second orderFront:nil];
  NSNotification* activate = [NSNotification
      notificationWithName:NSWindowDidBecomeKeyNotification object:second];
  ok = ok && guard.handle(activate);
  ordered = NSApp.orderedWindows;
  ok = ok && [ordered indexOfObject:first] < [ordered indexOfObject:third] &&
      [ordered indexOfObject:third] < [ordered indexOfObject:second];
  guard.begin(second, @[first, third, second], nil);
  guard.clear();
  [second orderFront:nil];
  ok = ok && !guard.handle(activate) &&
      [NSApp.orderedWindows indexOfObject:second] < [NSApp.orderedWindows indexOfObject:first];
  if (!ok) std::fprintf(stderr, "Classic window ordering did not preserve the requested stack\n");
  [first orderOut:nil];
  [second orderOut:nil];
  [third orderOut:nil];
  return ok;
}

int main() {
  IOSurfaceRef surface = nullptr;
  bool ok = false;
  @autoreleasepool {
    [NSApplication sharedApplication];
    NSScreen* screen = NSScreen.screens.firstObject;
    if (!screen || !NSEqualRects(ClassixDesktopBounds(),
                                 ClassixDesktopBounds(screen.frame, ClassixHostMenuHeight()))) {
      std::fprintf(stderr, "Classic desktop bounds changed with Dock visibility\n");
      return 1;
    }
    const NSRect physical = NSMakeRect(0, 0, 1728, 1117);
    const NSRect desktop = ClassixDesktopBounds(physical, 33);
    if (!NSEqualRects(desktop, NSMakeRect(0, 0, 1728, 1104)) ||
        !NSEqualRects(ClassixDesktopBounds(physical, 20), physical)) {
      std::fprintf(stderr, "Classic desktop did not reserve the host menu excess\n");
      return 1;
    }
    const CGRect fullWindow = CGRectMake(0, 40, 1727, NSHeight(desktop) - 40);
    const CGRect fitted = ClassixFitInitialTitledWindow(fullWindow, NSHeight(desktop), 20);
    if (!CGRectEqualToRect(fitted, fullWindow) ||
        NSMaxY(desktop) - CGRectGetMinY(fitted) + 19 > NSMaxY(physical) - 33 ||
        NSMaxY(desktop) - CGRectGetMaxY(fitted) < NSMinY(physical)) {
      std::fprintf(stderr, "Classic full-height window did not fit below the host menu\n");
      return 1;
    }
    const struct { CGRect input, expected; double menu; } placements[] = {
      {CGRectMake(0, 40, 1727, 1077), CGRectMake(0, 52, 1727, 1065), 33},
      {CGRectMake(10, 40, 200, 200), CGRectMake(10, 52, 200, 200), 33},
      {CGRectMake(10, 52, 200, 200), CGRectMake(10, 52, 200, 200), 33},
      {CGRectMake(10, 10, 200, 200), CGRectMake(10, 10, 200, 200), 33},
      {CGRectMake(0, 40, 1727, 1077), CGRectMake(0, 40, 1727, 1077), 20},
    };
    for (const auto& placement : placements) {
      if (!CGRectEqualToRect(ClassixFitInitialTitledWindow(
              placement.input, 1117, placement.menu), placement.expected)) {
        std::fprintf(stderr, "Classic initial title placement was incorrect\n");
        return 1;
      }
    }
    const NSRect growContent = NSMakeRect(100, 200, 80, 60);
    for (uint16_t proc : {uint16_t{0}, uint16_t{8}, uint16_t{4}, uint16_t{12},
                          uint16_t{2}, uint16_t{2048}}) {
      const bool growable = proc == 0 || proc == 8;
      if (ClassixStandardGrowHit(proc, growContent, NSMakePoint(179, 201)) != growable ||
          ClassixStandardGrowHit(proc, growContent, NSMakePoint(164, 201)) ||
          ClassixStandardGrowHit(proc, growContent, NSMakePoint(179, 215)) ||
          ClassixStandardGrowHit(proc, growContent, NSMakePoint(180, 201))) {
        std::fprintf(stderr, "Classic grow-box hit testing failed for proc %u\n", proc);
        return 1;
      }
    }
    const NSRect outline = ClassixGrowOutlineFrame(NSMakeRect(99, 199, 82, 80),
        growContent, NSMakeSize(40, 35));
    if (!NSEqualRects(outline, NSMakeRect(99, 224, 42, 55))) {
      std::fprintf(stderr, "Classic grow outline did not preserve the window's top-left corner\n");
      return 1;
    }
    const NSRect dragBounds = NSMakeRect(80, 100, 640, 480);
    const struct { NSRect frame, expected; } drags[] = {
      {NSMakeRect(-100, -100, 100, 100), NSMakeRect(80, 100, 100, 100)},
      {NSMakeRect(800, 800, 100, 100), NSMakeRect(620, 480, 100, 100)},
      {NSMakeRect(100, 200, 100, 100), NSMakeRect(100, 200, 100, 100)},
      {NSMakeRect(100, 200, 1713, 1010), NSMakeRect(80, -430, 1713, 1010)},
      {NSMakeRect(-100, -100, 1713, 100), NSMakeRect(80, 100, 1713, 100)},
    };
    for (const auto& drag : drags) {
      if (!NSEqualRects(ClassixConstrainDragFrame(drag.frame, dragBounds), drag.expected)) {
        std::fprintf(stderr, "Classic drag moved the title bar outside its allowed bounds\n");
        return 1;
      }
    }
    const NSRect screenFrames[] = {
      NSMakeRect(0, 0, 1440, 900),
      NSMakeRect(80, 0, 1360, 875),
      NSMakeRect(-1440, 100, 1440, 775),
    };
    for (NSRect screenFrame : screenFrames) {
      const NSRect desktop = ClassixDesktopBounds(screenFrame, 20);
      if (!NSEqualRects(desktop, screenFrame)) {
        std::fprintf(stderr, "Classic desktop extends beyond the physical display\n");
        return 1;
      }
      const NSRect positionedGuestScreen = NSMakeRect(
          NSMinX(desktop), NSMaxY(desktop) - NSHeight(desktop),
          NSWidth(desktop), NSHeight(desktop));
      if (!NSEqualRects(positionedGuestScreen, screenFrame)) {
        std::fprintf(stderr, "Classic full-screen content left a band at the screen edge\n");
        return 1;
      }
    }
    if (!testWindowOrdering()) return 1;
    NSDictionary* properties = @{
      (__bridge NSString*)kIOSurfaceWidth: @4,
      (__bridge NSString*)kIOSurfaceHeight: @4,
      (__bridge NSString*)kIOSurfaceBytesPerElement: @4,
      (__bridge NSString*)kIOSurfaceBytesPerRow: @16,
    };
    surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
    if (!surface) return 1;
    if (IOSurfaceLock(surface, 0, nullptr) != kIOReturnSuccess) {
      CFRelease(surface);
      return 1;
    }
    std::memset(IOSurfaceGetBaseAddress(surface), 0xff, 64);
    if (IOSurfaceUnlock(surface, 0, nullptr) != kIOReturnSuccess) {
      CFRelease(surface);
      return 1;
    }
    NSWindow* window = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, 4, 4)
        styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed = NO;
    CXIOSurfaceView* content = [[CXIOSurfaceView alloc]
        initWithFrame:NSMakeRect(0, 0, 4, 4)
        surface:surface surfaceBounds:CGRectMake(0, 0, 4, 4)];
    NSBitmapImageRep* frame = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:nullptr pixelsWide:6 pixelsHigh:8 bitsPerSample:8
        samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bitmapFormat:0 bytesPerRow:24 bitsPerPixel:32];
    for (int y = 0; y < 3; ++y) {
      for (int x = 0; x < 6; ++x) {
        uint8_t* pixel = frame.bitmapData + y * frame.bytesPerRow + x * 4;
        const uint8_t color = (x + y) % 2 ? 255 : 0;
        pixel[0] = pixel[1] = pixel[2] = color;
        pixel[3] = 255;
      }
    }
    ClassixInstallFrame(window, NSMakeRect(0, 0, 4, 4), content,
                        NSEdgeInsetsMake(3, 1, 1, 1), frame);
    CXILFrameView* view = ClassixFrameView(window);
    NSBitmapImageRep* result = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:result];
    const NSInteger scaleX = result.pixelsWide / 6;
    const NSInteger scaleY = result.pixelsHigh / 8;
    NSColor* dark = [[result colorAtX:scaleX / 2 y:scaleY / 2]
        colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
    NSColor* light = [[result colorAtX:scaleX + scaleX / 2 y:scaleY / 2]
        colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
    NSColor* body = [[result colorAtX:2 * scaleX y:4 * scaleY]
        colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
    ok = dark && light && body && dark.redComponent < 0.25 &&
        light.redComponent > 0.75 && body.redComponent > 0.75;
    if (!ok) std::fprintf(stderr, "Frame colors: dark=%.2f light=%.2f body=%.2f scale=%ldx%ld\n",
                          dark.redComponent, light.redComponent, body.redComponent,
                          (long)scaleX, (long)scaleY);
    view.guestFrame = nil;
    [view setNeedsDisplay:YES];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:result];
    NSColor* standardBorder = [[result colorAtX:scaleX / 2 y:scaleY / 2]
        colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
    if (!standardBorder || standardBorder.redComponent > 0.3) {
      std::fprintf(stderr, "Guest content obscured the standard window frame\n");
      ok = false;
    }
    view.guestContent = nil;
    [content removeFromSuperview];
    content = nil;
    window.contentView = nil;
  }
  CFRelease(surface);
  return ok ? 0 : 1;
}
