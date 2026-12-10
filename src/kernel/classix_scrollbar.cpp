#include "kernel/classix_scrollbar.h"

#include "InterfaceLib.h"

#include <CoreGraphics/CoreGraphics.h>
#include <initializer_list>
#include <stdexcept>

void classix_draw_scrollbar(InterfaceLib::Globals* globals, const ClassixControlRecord& control) {
  if (!control.visible || !control.owner.Get()) return;
  auto* port = globals->allocator.ToPointer<InterfaceLib::UGrafPort>(control.owner.Get());
  CGContextRef context = globals->grafPorts.ContextOfGrafPort(*port);
  if (!context) throw std::runtime_error("scrollbar requires a window graphics context");
  const auto& bounds = control.bounds;
  const int left = bounds.left.Get(), top = bounds.top.Get();
  const int right = bounds.right.Get(), bottom = bounds.bottom.Get();
  if (right <= left || bottom <= top) return;
  const auto geometry = classix_scrollbar_geometry(control);
  const CGFloat height = CGBitmapContextGetHeight(context);
  const auto rect = [height](int l, int t, int r, int b) {
    return CGRectMake(l, height - b, r - l, b - t);
  };
  const auto section = [&](int start, int end) {
    return geometry.vertical ? rect(left, start, right, end) : rect(start, top, end, bottom);
  };
  const CGRect box = rect(left, top, right, bottom);
  CGContextSaveGState(context);
  CGContextClipToRect(context, box);
  CGContextSetShouldAntialias(context, false);
  CGContextSetRGBFillColor(context, 0.78, 0.78, 0.78, 1);
  CGContextFillRect(context, box);
  CGContextSetRGBFillColor(context, 0.93, 0.93, 0.93, 1);
  CGContextFillRect(context, section(geometry.start, geometry.start + geometry.button));
  CGContextFillRect(context, section(geometry.end - geometry.button, geometry.end));
  CGContextFillRect(context, section(geometry.thumbStart, geometry.thumbEnd));
  CGContextSetRGBStrokeColor(context, 0, 0, 0, 1);
  CGContextSetLineWidth(context, 1);
  for (CGRect frame : {box, section(geometry.start, geometry.start + geometry.button),
                       section(geometry.end - geometry.button, geometry.end),
                       section(geometry.thumbStart, geometry.thumbEnd)}) {
    if (frame.size.width > 0 && frame.size.height > 0)
      CGContextStrokeRect(context, CGRectInset(frame, 0.5, 0.5));
  }
  const bool disabled = static_cast<uint8_t>(control.hilite) == 255;
  CGContextSetRGBFillColor(context, disabled ? 0.6 : 0, disabled ? 0.6 : 0,
                           disabled ? 0.6 : 0, 1);
  for (int end = 0; end < 2; ++end) {
    const int center = end ? geometry.end - geometry.button / 2
                           : geometry.start + geometry.button / 2;
    const int cross = geometry.vertical ? (left + right) / 2 : (top + bottom) / 2;
    CGContextBeginPath(context);
    if (geometry.vertical) {
      CGContextMoveToPoint(context, cross, height - (center + (end ? 3 : -3)));
      CGContextAddLineToPoint(context, cross - 4, height - (center + (end ? -2 : 2)));
      CGContextAddLineToPoint(context, cross + 4, height - (center + (end ? -2 : 2)));
    } else {
      CGContextMoveToPoint(context, center + (end ? 3 : -3), height - cross);
      CGContextAddLineToPoint(context, center + (end ? -2 : 2), height - (cross - 4));
      CGContextAddLineToPoint(context, center + (end ? -2 : 2), height - (cross + 4));
    }
    CGContextClosePath(context);
    CGContextFillPath(context);
  }
  CGContextRestoreGState(context);
  if (!globals->grafPorts.UpdateRegion(*port, box))
    globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetDirtyRect,
        control.owner.Get(), globals->grafPorts.SurfaceRect(*port, box));
}
