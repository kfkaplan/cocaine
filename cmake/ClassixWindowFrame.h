#pragma once

#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>

#include <cstdio>
#include <cstdlib>

#include "ClassixPresentation.h"
#include "ClassixWindowStyle.h"

static NSRect ClassixStandardGrowBox(NSRect content)
{
	return NSIntersectionRect(content, NSMakeRect(NSMaxX(content) - 15, NSMinY(content), 15, 15));
}

static bool ClassixStandardGrowHit(uint16_t procID, NSRect content, NSPoint point)
{
	return classix_window_has_grow_box(procID) &&
		NSPointInRect(point, ClassixStandardGrowBox(content));
}

static NSRect ClassixGrowOutlineFrame(NSRect frame, NSRect content, NSSize size)
{
	const CGFloat top = NSMaxY(frame);
	frame.size.width += size.width - NSWidth(content);
	frame.size.height += size.height - NSHeight(content);
	frame.origin.y = top - frame.size.height;
	return frame;
}

@interface CXILGrowOutlineView : NSView
@end
@implementation CXILGrowOutlineView
-(void)drawRect:(NSRect)dirty
{
	[[NSColor whiteColor] setFill];
	NSFrameRectWithWidth(self.bounds, 2);
	[[NSColor blackColor] setFill];
	NSFrameRectWithWidth(NSInsetRect(self.bounds, 1, 1), 1);
}
@end

static NSRect ClassixConstrainDragFrame(NSRect frame, NSRect bounds)
{
	if (NSWidth(frame) > NSWidth(bounds))
		frame.origin.x = NSMinX(bounds);
	else
		frame.origin.x = MAX(NSMinX(bounds), MIN(frame.origin.x, NSMaxX(bounds) - NSWidth(frame)));
	if (NSHeight(frame) > NSHeight(bounds))
		frame.origin.y = NSMaxY(bounds) - NSHeight(frame);
	else
		frame.origin.y = MAX(NSMinY(bounds), MIN(frame.origin.y, NSMaxY(bounds) - NSHeight(frame)));
	return frame;
}

@interface CXILFrameView : NSView
@property(nonatomic, strong) NSView* guestContent;
@property(nonatomic, strong) NSBitmapImageRep* guestFrame;
@property(nonatomic) NSEdgeInsets insets;
@end

@implementation CXILFrameView
-(BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
-(void)mouseDown:(NSEvent*)event
{
	[NSApp preventWindowOrdering];
}

-(void)resizeSubviewsWithOldSize:(NSSize)oldSize
{
	const NSEdgeInsets p = self.insets;
	self.guestContent.frame = NSMakeRect(p.left, p.bottom,
		self.bounds.size.width - p.left - p.right,
		self.bounds.size.height - p.top - p.bottom);
}

-(void)drawRect:(NSRect)dirty
{
	if (self.guestFrame) {
		[NSGraphicsContext saveGraphicsState];
		NSGraphicsContext.currentContext.imageInterpolation = NSImageInterpolationNone;
		[self.guestFrame drawInRect:self.bounds];
		[NSGraphicsContext restoreGraphicsState];
		return;
	}
	const BOOL active = self.window.isKeyWindow;
	const NSRect bounds = self.bounds;
	const CGFloat y = NSHeight(bounds) - self.insets.top;
	[[NSColor colorWithWhite:0.15 alpha:1] setFill];
	NSRectFill(bounds);
	const NSRect header = NSMakeRect(1, y + 1, NSWidth(bounds) - 2, self.insets.top - 2);
	[[NSColor colorWithWhite:active ? 0.82 : 0.91 alpha:1] setFill];
	NSRectFill(header);
	if (active) {
		for (int row = 3; row < self.insets.top - 3; row += 2) {
			[[NSColor colorWithWhite:0.98 alpha:1] setFill];
			NSRectFill(NSMakeRect(2, y + row + 1, NSWidth(bounds) - 4, 1));
			[[NSColor colorWithWhite:0.41 alpha:1] setFill];
			NSRectFill(NSMakeRect(2, y + row, NSWidth(bounds) - 4, 1));
		}
	}
	NSMutableParagraphStyle* paragraph = [[NSMutableParagraphStyle alloc] init];
	paragraph.alignment = NSTextAlignmentCenter;
	paragraph.lineBreakMode = NSLineBreakByTruncatingTail;
	NSDictionary* attributes = @{
		NSFontAttributeName: [NSFont boldSystemFontOfSize:12],
		NSForegroundColorAttributeName: [NSColor colorWithWhite:active ? 0.05 : 0.43 alpha:1],
		NSParagraphStyleAttributeName: paragraph,
	};
	NSString* title = self.window.title;
	CGFloat width = MIN(ceil([title sizeWithAttributes:attributes].width) + 10, NSWidth(header));
	if (title.length && width > 0) {
		NSRect label = NSMakeRect(floor(NSMidX(header) - width / 2), y + 1, width, NSHeight(header));
		[[NSColor colorWithWhite:active ? 0.82 : 0.91 alpha:1] setFill];
		NSRectFill(label);
		[title drawInRect:NSInsetRect(label, 4, 0) withAttributes:attributes];
	}
}
@end

static CXILFrameView* ClassixFrameView(NSWindow* window)
{
	NSView* root = window.contentView;
	return [root isKindOfClass:CXILFrameView.class] ? (CXILFrameView*)root : nil;
}

static NSView* ClassixContentView(NSWindow* window)
{
	CXILFrameView* frame = ClassixFrameView(window);
	return frame ? frame.guestContent : window.contentView;
}

static NSRect ClassixContentRect(NSWindow* window)
{
	CXILFrameView* frame = ClassixFrameView(window);
	if (!frame) return [window contentRectForFrameRect:window.frame];
	return [window convertRectToScreen:[frame convertRect:frame.guestContent.frame toView:nil]];
}

static void ClassixInstallFrame(NSWindow* window, NSRect contentRect, NSView* content,
                               NSEdgeInsets insets, NSBitmapImageRep* bitmap)
{
	const CGFloat scale = ClassixPresentationScale();
	NSRect outer = NSMakeRect(contentRect.origin.x - insets.left * scale,
		contentRect.origin.y - insets.bottom * scale,
		NSWidth(contentRect) + (insets.left + insets.right) * scale,
		NSHeight(contentRect) + (insets.top + insets.bottom) * scale);
	CXILFrameView* frame = ClassixFrameView(window);
	if (!frame) {
		frame = [[CXILFrameView alloc] initWithFrame:NSMakeRect(0, 0, NSWidth(outer), NSHeight(outer))];
		[content removeFromSuperview];
		window.styleMask = NSWindowStyleMaskBorderless;
		window.contentView = frame;
	}
	if (frame.guestContent != content) {
		[frame.guestContent removeFromSuperview];
		frame.guestContent = content;
		[frame addSubview:content];
	}
	frame.insets = insets;
	frame.guestFrame = bitmap;
	window.opaque = bitmap == nil;
	window.backgroundColor = bitmap ? NSColor.clearColor : NSColor.windowBackgroundColor;
	const BOOL autoresizes = frame.autoresizesSubviews;
	frame.autoresizesSubviews = NO;
	@try {
		[window setFrame:outer display:NO];
		[frame setBoundsSize:NSMakeSize(NSWidth(outer) / scale, NSHeight(outer) / scale)];
	} @finally {
		frame.autoresizesSubviews = autoresizes;
	}
	[frame resizeSubviewsWithOldSize:frame.bounds.size];
	[frame setNeedsDisplay:YES];
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace && *trace != '0') {
		NSScreen* screen = NSScreen.screens.firstObject;
		const NSRect physical = screen.frame, visible = screen.visibleFrame;
		const NSRect actual = window.frame, placedContent = ClassixContentRect(window);
		std::fprintf(stderr, "CLASSIX_FRAME_GEOMETRY window=%s frame=(%.0f,%.0f %.0fx%.0f) "
			"content=(%.0f,%.0f %.0fx%.0f) screen=(%.0f,%.0f %.0fx%.0f) "
			"visible=(%.0f,%.0f %.0fx%.0f) menu=%.0f\n",
			window.title.UTF8String, NSMinX(actual), NSMinY(actual), NSWidth(actual), NSHeight(actual),
			NSMinX(placedContent), NSMinY(placedContent), NSWidth(placedContent), NSHeight(placedContent),
			NSMinX(physical), NSMinY(physical), NSWidth(physical), NSHeight(physical),
			NSMinX(visible), NSMinY(visible), NSWidth(visible), NSHeight(visible),
			NSStatusBar.systemStatusBar.thickness);
	}
}

static NSBitmapImageRep* ClassixCopyFrameSurface(IOSurfaceRef surface)
{
	const NSInteger w = IOSurfaceGetWidth(surface), h = IOSurfaceGetHeight(surface);
	const NSInteger stride = IOSurfaceGetBytesPerRow(surface);
	NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
		pixelsWide:w pixelsHigh:h bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES
		isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bitmapFormat:0
		bytesPerRow:w * 4 bitsPerPixel:32];
	if (!bitmap || IOSurfaceLock(surface, kIOSurfaceLockReadOnly, nullptr) != kIOReturnSuccess)
		return nil;
	const auto* src = static_cast<const uint8_t*>(IOSurfaceGetBaseAddress(surface));
	auto* dst = bitmap.bitmapData;
	for (NSInteger y = 0; y < h; ++y) {
		for (NSInteger x = 0; x < w * 4; x += 4) {
			dst[x] = src[x + 2];
			dst[x + 1] = src[x + 1];
			dst[x + 2] = src[x];
			dst[x + 3] = src[x + 3];
		}
		dst += bitmap.bytesPerRow;
		src += stride;
	}
	if (IOSurfaceUnlock(surface, kIOSurfaceLockReadOnly, nullptr) != kIOReturnSuccess) return nil;
	return bitmap;
}
