#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "ClassixWindowFrame.h"
#include "ClassixDesktop.h"
#include "ClassixPresentation.h"
@interface NSObject (ClassixWindowFrameTest)
-(NSWindow*)windowForKey:(uint32_t)key;
@end
#include "ClassixWindowPresentation.h"
#include "ClassixWindowOrder.h"
#include "CXIOSurfaceView.h"

static bool nearRect(NSRect a, NSRect b, CGFloat tolerance)
{
  return std::abs(NSMinX(a) - NSMinX(b)) <= tolerance &&
      std::abs(NSMinY(a) - NSMinY(b)) <= tolerance &&
      std::abs(NSWidth(a) - NSWidth(b)) <= tolerance &&
      std::abs(NSHeight(a) - NSHeight(b)) <= tolerance;
}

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
    const NSRect initialDesktop = ClassixDesktopBounds();
    ClassixSetDesktopSize(640, 480);
    const NSRect switchedDesktop = ClassixDesktopBounds();
    if (NSWidth(switchedDesktop) != 640 || NSHeight(switchedDesktop) != 480 ||
        NSMinX(switchedDesktop) != NSMinX(initialDesktop) ||
        NSMaxY(switchedDesktop) != NSMaxY(initialDesktop)) {
      std::fprintf(stderr, "Classic desktop mode did not preserve its top-left origin\n");
      return 1;
    }
    ClassixSetDesktopSize(NSWidth(initialDesktop), NSHeight(initialDesktop));
    if (!NSEqualRects(ClassixDesktopBounds(), initialDesktop)) return 1;
    const NSRect physical = NSMakeRect(0, 0, 1728, 1117);
    const NSRect desktop = ClassixDesktopBounds(physical, 33);
    if (!NSEqualRects(desktop, NSMakeRect(0, 0, 1728, 1104)) ||
        !NSEqualRects(ClassixDesktopBounds(physical, 20), physical)) {
      std::fprintf(stderr, "Classic desktop did not reserve the host menu excess\n");
      return 1;
    }
    for (double menu : {18.0, 20.0, 33.0, 33.5}) {
      const NSRect screen = NSMakeRect(-1500, 100, 1500, 1000);
      const NSRect guest = ClassixDesktopBounds(screen, menu);
      for (bool hidden : {false, true}) {
        NSPoint offset;
        NSRect fitted;
        CGFloat scale;
        const bool fit = ClassixPresentationFit(guest, screen, menu, hidden, &scale, &offset, &fitted);
        if (!fit ||
            scale != 1 ||
            NSWidth(fitted) != NSWidth(guest) || NSHeight(fitted) != NSHeight(guest) ||
            offset.x != 0 ||
            (hidden ? offset.y != std::floor((NSHeight(screen) - NSHeight(guest)) / 2)
                    : offset.y != std::floor((NSHeight(screen) - menu -
                                              (NSHeight(guest) - 20)) / 2) ||
                          NSMaxY(fitted) - 20 > NSMaxY(screen) - menu)) {
          std::fprintf(stderr, "Classic desktop was not fitted at 1:1\n");
          return 1;
        }
      }
      const NSRect guestRect = NSMakeRect(-20, 40, 300, 180);
      const NSPoint guestPoint = NSMakePoint(15, 75);
      ClassixSetPresentationOffset(NSMakePoint(130, -70));
      ClassixSetPresentationScale(1.5);
      if (!NSEqualRects(ClassixPresentRect(guestRect), NSMakeRect(100, -10, 450, 270)) ||
          !NSEqualRects(ClassixUnpresentRect(ClassixPresentRect(guestRect)), guestRect) ||
          !NSEqualPoints(ClassixUnpresentPoint(ClassixPresentPoint(guestPoint)), guestPoint)) {
        std::fprintf(stderr, "Classic scaled coordinate conversion did not round-trip\n");
        return 1;
      }
      ClassixSetPresentationScale(1);
      ClassixSetPresentationOffset(NSZeroPoint);
      {
        NSWindow* scaledWindow = [[NSWindow alloc]
            initWithContentRect:NSMakeRect(100, 200, 80, 60)
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        scaledWindow.releasedWhenClosed = NO;
        NSView* content = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 80, 60)];
        const NSRect guestContent = NSMakeRect(100, 200, 80, 60);
        ClassixInstallFrame(scaledWindow, guestContent, content, NSEdgeInsetsMake(19, 1, 1, 1), nil);
        const NSRect guestFrame = scaledWindow.frame;
        for (CGFloat presentationScale : {1.5, 0.75, 1.5, 0.75}) {
          ClassixApplyWindowPresentation(@[scaledWindow], presentationScale, NSMakePoint(10, -20));
          const NSRect actual = ClassixContentRect(scaledWindow);
          const NSRect expected = ClassixPresentRect(guestContent);
          if (!nearRect(actual, expected, 1) ||
              !NSEqualRects(ClassixWindowGuestContentRect(scaledWindow), guestContent)) {
            std::fprintf(stderr, "Classic framed content %s expected %s, root %s content %s\n",
                         NSStringFromRect(actual).UTF8String, NSStringFromRect(expected).UTF8String,
                         NSStringFromRect(scaledWindow.contentView.bounds).UTF8String,
                         NSStringFromRect(content.frame).UTF8String);
            return 1;
          }
          ClassixApplyWindowPresentation(@[scaledWindow], 1, NSZeroPoint);
          if (!nearRect(scaledWindow.frame, guestFrame, 1) ||
              !nearRect(ClassixContentRect(scaledWindow), guestContent, 1)) {
            std::fprintf(stderr, "Classic framed window did not restore its guest geometry\n");
            return 1;
          }
        }
        scaledWindow.contentView = nil;
        [scaledWindow close];
      }
      NSPoint offset;
      NSRect fitted;
      CGFloat scale;
      const NSRect moved = NSOffsetRect(screen, 123, -57);
      if (!ClassixPresentationFit(guest, moved, menu, true, &scale, &offset, &fitted) ||
          scale != 1 ||
          offset.x != 123 ||
          offset.y != -57 + std::floor((NSHeight(screen) - NSHeight(guest)) / 2) ||
          !NSEqualRects(fitted, NSOffsetRect(guest, offset.x, offset.y))) {
        std::fprintf(stderr, "Classic did not follow a moved host display\n");
        return 1;
      }
      {
        NSWindow* first = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 200, 80, 60)
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        NSWindow* second = [[NSWindow alloc] initWithContentRect:NSMakeRect(250, 300, 50, 40)
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        first.releasedWhenClosed = NO;
        second.releasedWhenClosed = NO;
        NSView* child = [[NSView alloc] initWithFrame:NSMakeRect(5, 6, 20, 15)];
        child.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [first.contentView addSubview:child];
        const NSRect childFrame = child.frame;
        NSArray<NSWindow*>* windows = @[first, second];
        const NSRect firstFrame = first.frame, secondFrame = second.frame;
        ClassixApplyWindowPresentation(windows, 2, NSMakePoint(10, -20));
        [first setFrameOrigin:NSMakePoint(NSMinX(first.frame) + 20, NSMinY(first.frame) - 10)];
        ClassixApplyWindowPresentation(windows, 1, NSZeroPoint);
        if (!NSEqualRects(first.frame, NSOffsetRect(firstFrame, 10, -5)) ||
            !NSEqualRects(second.frame, secondFrame) || !NSEqualRects(child.frame, childFrame)) {
          std::fprintf(stderr, "Classic scaled window movement was not restored in guest coordinates\n");
          return 1;
        }
        [first close];
        [second close];
      }
      {
        ClassixSetPresentationScale(2);
        ClassixSetPresentationOffset(NSMakePoint(10, -20));
        if (!NSEqualPoints(ClassixPanelTopLeft(NSMakeRect(10, 20, 800, 600),
                                              NSMakeSize(200, 150), NSMakePoint(30, 40)),
                           NSMakePoint(70, 540)) ||
            !NSEqualPoints(ClassixPanelTopLeft(NSMakeRect(10, 20, 800, 600),
                                              NSMakeSize(200, 150), NSMakePoint(500, 500)),
                           NSMakePoint(610, 170))) {
          std::fprintf(stderr, "Classic scaled native panel placement was incorrect\n");
          return 1;
        }
        const NSRect guest = NSMakeRect(100, 200, 80, 60);
        const NSRect presented = ClassixPresentRect(guest);
        NSWindow* window = [[NSWindow alloc] initWithContentRect:presented
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        NSView* content = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 80, 60)];
        ClassixInstallFrame(window, presented, content, NSEdgeInsetsMake(19, 1, 1, 1), nil);
        if (!nearRect(ClassixContentRect(window), presented, 1) ||
            !NSEqualSizes(content.bounds.size, guest.size)) {
          std::fprintf(stderr, "Classic framed window created during scaling has incorrect geometry\n");
          return 1;
        }
        ClassixApplyWindowPresentation(@[window], 1, NSZeroPoint);
        if (!nearRect(ClassixContentRect(window), guest, 1)) {
          std::fprintf(stderr, "Classic framed window created during scaling did not restore\n");
          return 1;
        }
        [window close];
      }
      {
        const NSRect guest = NSMakeRect(100, 200, 80, 60);
        NSWindow* dialog = [[NSWindow alloc] initWithContentRect:guest
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        dialog.releasedWhenClosed = NO;
        const NSRect original = dialog.frame;
        ClassixApplyWindowPresentation(@[dialog], 1.5, NSMakePoint(10, -20));
        if (!nearRect(ClassixContentRect(dialog), ClassixPresentRect(guest), 1) ||
            !NSEqualSizes(dialog.contentView.bounds.size, guest.size)) {
          std::fprintf(stderr, "scaled native dialog content has incorrect geometry\n");
          return 1;
        }
        ClassixApplyWindowPresentation(@[dialog], 1, NSZeroPoint);
        if (!nearRect(dialog.frame, original, 1)) {
          std::fprintf(stderr, "native dialog did not restore its frame\n");
          return 1;
        }
        [dialog close];
      }
      for (bool shrink : {false, true}) {
        const NSRect physical = NSScreen.screens.firstObject.frame;
        const NSRect guest = NSMakeRect(NSMinX(physical), NSMinY(physical),
            std::floor(NSWidth(physical) * (shrink ? 2 : 0.5)),
            std::floor(NSHeight(physical) * (shrink ? 2 : 0.5)));
        NSObject* owner = [NSObject new];
        NSWindow* window = [[CXILPresentationPanel alloc] initWithContentRect:guest
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        NSView* child = [[NSView alloc] initWithFrame:NSMakeRect(5, 6, 20, 15)];
        child.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [window.contentView addSubview:child];
        const NSRect childFrame = child.frame;
        [ClassixWindowList(owner) addObject:window];
        [window orderFront:nil];
        ClassixPresentationState(owner).suspended = NO;
        ClassixUpdateWindowPresentation(owner, CXILPresentationPanel.class, true, false, guest);
        if ((shrink ? ClassixPresentationScale() >= 1 : ClassixPresentationScale() <= 1) ||
            !NSEqualRects(ClassixWindowGuestContentRect(window), guest)) {
          std::fprintf(stderr, "Classic did not enter scaled fullscreen\n");
          return 1;
        }
        const NSRect scaledFrame = window.frame;
        ClassixUpdateWindowPresentation(owner, CXILPresentationPanel.class, true, false, guest);
        if ((shrink ? ClassixPresentationScale() >= 1 : ClassixPresentationScale() <= 1) ||
            !NSEqualRects(window.frame, scaledFrame)) {
          std::fprintf(stderr, "Classic did not maintain scaled fullscreen\n");
          return 1;
        }
        ClassixUpdateWindowPresentation(owner, CXILPresentationPanel.class, false, false, guest);
        if (!NSEqualRects(ClassixWindowGuestContentRect(window), guest) ||
            !nearRect(window.contentView.bounds, NSMakeRect(0, 0, NSWidth(guest), NSHeight(guest)), 0.001) ||
            !NSEqualRects(child.frame, childFrame)) {
          std::fprintf(stderr, "Classic menu transition changed guest geometry: content=%s expected=%s bounds=%s child=%s expected-child=%s\n",
              NSStringFromRect(ClassixWindowGuestContentRect(window)).UTF8String,
              NSStringFromRect(guest).UTF8String, NSStringFromRect(window.contentView.bounds).UTF8String,
              NSStringFromRect(child.frame).UTF8String, NSStringFromRect(childFrame).UTF8String);
          return 1;
        }
        ClassixPresentationState(owner).suspended = YES;
        ClassixUpdateWindowPresentation(owner, CXILPresentationPanel.class, false, false, guest);
        if (ClassixPresentationScale() != 1 || !nearRect(window.frame, guest, 1)) {
          std::fprintf(stderr, "Classic did not suspend scaled fullscreen\n");
          return 1;
        }
        ClassixPresentationState(owner).suspended = NO;
        ClassixUpdateWindowPresentation(owner, CXILPresentationPanel.class, true, false, guest);
        if (ClassixPresentationScale() == 1) {
          std::fprintf(stderr, "Classic did not resume scaled fullscreen\n");
          return 1;
        }
        [window orderOut:nil];
        ClassixUpdateWindowPresentation(owner, CXILPresentationPanel.class, true, false, guest);
        if (ClassixPresentationScale() != 1 || !nearRect(window.frame, guest, 1)) {
          std::fprintf(stderr, "Classic did not leave scaled fullscreen\n");
          return 1;
        }
        ClassixEndWindowPresentation(owner);
        [window close];
      }
      if (!ClassixPresentationFit(guest, NSMakeRect(-1500, 100, 1499, 1000), menu,
                                  true, &scale, &offset, &fitted) || scale >= 1 ||
          std::abs(NSWidth(fitted) - 1499) > 0.001) {
        std::fprintf(stderr, "Classic could not compute a scaled host display fit\n");
        return 1;
      }
      if (!ClassixPresentationFit(guest, NSMakeRect(-1500, 100, 1500, 1100), menu,
                                  true, &scale, &offset, &fitted) || scale != 1 ||
          offset.y != std::floor((1100 - NSHeight(guest)) / 2)) {
        std::fprintf(stderr, "Classic could not center a guest on a taller host display\n");
        return 1;
      }
    }
    for (bool hidden : {false, true}) {
      const NSRect guest = NSMakeRect(0, 0, 640, 480);
      const NSRect screen = NSMakeRect(-200, 30, 1440, 900);
      CGFloat scale;
      NSPoint offset;
      NSRect fitted;
      if (!ClassixPresentationFit(guest, screen, 24, hidden, &scale, &offset, &fitted) ||
          std::abs(NSWidth(fitted) / NSHeight(fitted) - 640.0 / 480.0) > 0.000001 ||
          std::abs(scale - (hidden ? 900.0 / 480.0 : 876.0 / 460.0)) > 0.000001 ||
          std::abs(NSMidX(fitted) - NSMidX(screen)) > 0.000001) {
        std::fprintf(stderr, "Classic scaled display fit distorted the guest\n");
        return 1;
      }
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
    ClassixSetPresentationScale(2);
    ClassixSetPresentationOffset(NSMakePoint(10, -20));
    const NSRect scaledContent = ClassixPresentRect(growContent);
    if (!ClassixPresentedGrowHit(0, scaledContent,
                                 ClassixPresentPoint(NSMakePoint(179, 201))) ||
        ClassixPresentedGrowHit(0, scaledContent,
                                ClassixPresentPoint(NSMakePoint(164, 201))) ||
        !nearRect(ClassixPresentedGrowOutline(
                      ClassixPresentRect(NSMakeRect(99, 199, 82, 80)),
                      scaledContent, NSMakeSize(40, 35)),
                  ClassixPresentRect(NSMakeRect(99, 224, 42, 55)), 0.001)) {
      std::fprintf(stderr, "Classic scaled grow geometry was incorrect\n");
      return 1;
    }
    ClassixSetPresentationScale(1);
    ClassixSetPresentationOffset(NSZeroPoint);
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
