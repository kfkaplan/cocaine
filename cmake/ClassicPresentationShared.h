#pragma once

#import <AppKit/AppKit.h>

#include "ClassicPresentationGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace classic_presentation {

inline NSCursor* transparent_cursor() {
  NSBitmapImageRep* pixels = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
      pixelsWide:16 pixelsHigh:16 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES
      isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
  if (!pixels.bitmapData) return nil;
  std::memset(pixels.bitmapData, 0, pixels.bytesPerRow * pixels.pixelsHigh);
  NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(16, 16)];
  [image addRepresentation:pixels];
  return [[NSCursor alloc] initWithImage:image hotSpot:NSZeroPoint];
}

inline CGFloat fit_scale(NSSize source, NSSize target) {
  return std::min(target.width / source.width, target.height / source.height);
}

inline NSRect centered(NSSize size, NSRect target, CGFloat alignment = 0) {
  CGFloat x = (target.size.width - size.width) / 2;
  CGFloat y = (target.size.height - size.height) / 2;
  if (alignment > 0) {
    x = std::floor(x * alignment) / alignment;
    y = std::floor(y * alignment) / alignment;
  }
  return NSMakeRect(NSMinX(target) + x, NSMinY(target) + y, size.width, size.height);
}

inline NSRect present_rect(NSRect rect, CGFloat scale, NSPoint offset) {
  return NSMakeRect(rect.origin.x * scale + offset.x, rect.origin.y * scale + offset.y,
                    rect.size.width * scale, rect.size.height * scale);
}

inline NSRect unpresent_rect(NSRect rect, CGFloat scale, NSPoint offset) {
  return NSMakeRect((rect.origin.x - offset.x) / scale, (rect.origin.y - offset.y) / scale,
                    rect.size.width / scale, rect.size.height / scale);
}

inline NSPoint guest_point(NSPoint point, NSRect area, NSSize guest) {
  return NSMakePoint(std::clamp((point.x - NSMinX(area)) * guest.width / NSWidth(area),
                                CGFloat(0), guest.width - 1),
                     std::clamp((NSMaxY(area) - point.y) * guest.height / NSHeight(area),
                                CGFloat(0), guest.height - 1));
}

struct Fit {
  CGFloat scale;
  NSPoint offset;
  NSRect desktop;
};

inline bool fullscreen_fit(NSRect desktop, NSRect screen, CGFloat guest_menu,
                           CGFloat host_menu, bool align_unity, Fit& result) {
  if (!std::isfinite(NSMinX(desktop)) || !std::isfinite(NSMinY(desktop)) ||
      !std::isfinite(NSWidth(desktop)) || !std::isfinite(NSHeight(desktop)) ||
      !std::isfinite(NSMinX(screen)) || !std::isfinite(NSMinY(screen)) ||
      !std::isfinite(NSWidth(screen)) || !std::isfinite(NSHeight(screen)) ||
      !std::isfinite(guest_menu) || !std::isfinite(host_menu) ||
      guest_menu < 0 || host_menu < 0 ||
      NSWidth(desktop) <= 0 || NSHeight(desktop) <= guest_menu ||
      NSWidth(screen) <= 0 || NSHeight(screen) <= host_menu)
    return false;
  NSSize visible = desktop.size;
  visible.height -= guest_menu;
  NSRect target = screen;
  target.size.height -= host_menu;
  const CGFloat scale = fit_scale(visible, target.size);
  if (!std::isfinite(scale) || scale <= 0) return false;
  const NSRect fitted = centered(NSMakeSize(visible.width * scale, visible.height * scale),
                                 target, align_unity && scale == 1 ? 1 : 0);
  result.scale = scale;
  result.offset = NSMakePoint(NSMinX(fitted) - NSMinX(desktop) * scale,
                              NSMinY(fitted) - NSMinY(desktop) * scale);
  result.desktop = NSMakeRect(NSMinX(fitted), NSMinY(fitted),
                              NSWidth(desktop) * scale, NSHeight(desktop) * scale);
  return true;
}

inline NSApplicationPresentationOptions fullscreen_options(
    NSApplicationPresentationOptions saved, bool hide_menu) {
  saved &= ~(NSApplicationPresentationHideDock | NSApplicationPresentationAutoHideDock |
             NSApplicationPresentationHideMenuBar | NSApplicationPresentationAutoHideMenuBar);
  saved |= NSApplicationPresentationHideDock;
  if (hide_menu) saved |= NSApplicationPresentationHideMenuBar;
  return saved;
}

}  // namespace classic_presentation
