#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>

#include "ClassixScreenSurface.h"
#include <array>
#include <cstdio>
#include <cstring>

static IOSurfaceRef makeSurface(int width, int height, uint8_t value)
{
	NSDictionary* properties = @{
		(__bridge NSString*)kIOSurfaceWidth: @(width),
		(__bridge NSString*)kIOSurfaceHeight: @(height),
		(__bridge NSString*)kIOSurfaceBytesPerElement: @4,
		(__bridge NSString*)kIOSurfaceBytesPerRow: @(width * 4),
	};
	IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
	if (surface)
		std::memset(IOSurfaceGetBaseAddress(surface), value, width * height * 4);
	return surface;
}

int main()
{
	IOSurfaceRef screen = nullptr;
	IOSurfaceRef frontSurface = nullptr;
	IOSurfaceRef backSurface = nullptr;
	@autoreleasepool {
		[NSApplication sharedApplication];
		screen = makeSurface(12, 12, 0);
		frontSurface = makeSurface(4, 4, 0x22);
		backSurface = makeSurface(6, 6, 0x11);
		if (!screen || !frontSurface || !backSurface)
			return 1;
		{
			IOSurfaceRef stripes = makeSurface(16, 4, 0xff);
			if (!stripes) return 8;
			auto* data = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(stripes));
			for (int y = 0; y < 4; ++y)
				for (int x = 0; x < 16; ++x)
					for (int component = 1; component < 4; ++component)
						data[(y * 16 + x) * 4 + component] = (x + y) % 2 ? 0 : 255;
			CXIOSurfaceView* view = [[CXIOSurfaceView alloc]
				initWithFrame:NSMakeRect(0, 0, 16, 4) surface:stripes
				surfaceBounds:CGRectMake(0, 0, 16, 4)];
			auto render = [&](CGRect dirty) {
				std::array<uint8_t, 32 * 8 * 4> output{};
				CGColorSpaceRef colors = CGColorSpaceCreateDeviceRGB();
				CGContextRef context = CGBitmapContextCreate(output.data(), 32, 8, 8, 32 * 4,
					colors, static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) |
						kCGBitmapByteOrder32Big);
				CGColorSpaceRelease(colors);
				CGContextScaleCTM(context, 2, 2);
				CGContextClipToRect(context, dirty);
				[NSGraphicsContext saveGraphicsState];
				NSGraphicsContext.currentContext =
					[NSGraphicsContext graphicsContextWithCGContext:context flipped:NO];
				[view drawRect:dirty];
				[NSGraphicsContext restoreGraphicsState];
				CGContextFlush(context);
				CGContextRelease(context);
				return output;
			};
			const auto full = render(CGRectMake(0, 0, 16, 4));
			const auto partial = render(CGRectMake(0.5, 0.5, 11, 2.5));
			view = [[CXIOSurfaceView alloc]
				initWithFrame:NSMakeRect(0, 0, 24, 6) surface:stripes
				surfaceBounds:CGRectMake(0, 0, 24, 6)];
			[view setBoundsSize:NSMakeSize(16, 4)];
			const auto scaledFrame = render(CGRectMake(0, 0, 16, 4));
			for (int y = 2; y < 6; ++y) {
				for (int x = 2; x < 22; ++x) {
					const auto expected = (x / 2 + y / 2) % 2 ? 0 : 255;
					if (full[(y * 32 + x) * 4 + 1] != expected ||
						partial[(y * 32 + x) * 4 + 1] != expected ||
						scaledFrame[(y * 32 + x) * 4 + 1] != expected) {
						std::fprintf(stderr, "screen redraw distorted pixel %d,%d\n", x, y);
						return 9;
					}
				}
			}
			view = nil;
			CFRelease(stripes);
		}
		NSWindow* front = [[NSWindow alloc] initWithContentRect:NSMakeRect(4, 4, 4, 4)
			styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
		NSWindow* back = [[NSWindow alloc] initWithContentRect:NSMakeRect(2, 2, 6, 6)
			styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
		front.contentView = [[CXIOSurfaceView alloc]
			initWithFrame:NSMakeRect(0, 0, 4, 4) surface:frontSurface
			surfaceBounds:CGRectMake(0, 0, 4, 4)];
		back.contentView = [[CXIOSurfaceView alloc]
			initWithFrame:NSMakeRect(0, 0, 6, 6) surface:backSurface
			surfaceBounds:CGRectMake(0, 0, 6, 6)];
		NSArray<NSWindow*>* windows = @[front, back];
		const NSRect desktop = NSMakeRect(100, 50, 12, 12);
		[front setFrameOrigin:NSMakePoint(104, 54)];
		[back setFrameOrigin:NSMakePoint(102, 52)];
		if (!ClassixCompositeSurface(windows, screen, desktop, CGRectMake(0, 0, 12, 12), false))
			return 2;
		auto* pixels = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(screen));
		if (pixels[(5 * 12 + 5) * 4] != 0x22 ||
			pixels[(5 * 12 + 3) * 4] != 0x11)
			return 3;
		ClassixSetPresentationOffset(NSMakePoint(7, -3));
		[front setFrame:NSOffsetRect(front.frame, 7, -3) display:NO];
		[back setFrame:NSOffsetRect(back.frame, 7, -3) display:NO];
		std::memset(pixels, 0, 12 * 12 * 4);
		if (!ClassixCompositeSurface(windows, screen, desktop, CGRectMake(0, 0, 12, 12), false) ||
		    pixels[(5 * 12 + 5) * 4] != 0x22 || pixels[(5 * 12 + 3) * 4] != 0x11)
			return 10;
		auto* changed = pixels + (6 * 12 + 5) * 4;
		changed[0] = 0x77;
		changed[1] = 0x88;
		changed[2] = 0x99;
		changed[3] = 0xaa;
		if (!ClassixCompositeSurface(windows, screen, desktop, CGRectMake(5, 5, 1, 1), true))
			return 11;
		const auto* translatedFront = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(frontSurface));
		const auto* translatedBack = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(backSurface));
		if (std::memcmp(translatedFront + (2 * 4 + 1) * 4, changed, 4) != 0 ||
		    translatedBack[(2 * 6 + 3) * 4] != 0x11)
			return 12;
		[front setFrame:NSOffsetRect(front.frame, -7, 3) display:NO];
		[back setFrame:NSOffsetRect(back.frame, -7, 3) display:NO];
		ClassixSetPresentationOffset(NSZeroPoint);
		const NSRect frontFrame = front.frame, backFrame = back.frame;
		for (CGFloat scale : {1.5, 0.5}) {
			ClassixSetPresentationScale(scale);
			ClassixSetPresentationOffset(NSMakePoint(7, -3));
			[front setFrame:ClassixPresentRect(frontFrame) display:NO];
			[back setFrame:ClassixPresentRect(backFrame) display:NO];
			std::memset(pixels, 0, 12 * 12 * 4);
			if (!ClassixCompositeSurface(windows, screen, desktop, CGRectMake(0, 0, 12, 12), false) ||
			    pixels[(5 * 12 + 5) * 4] != 0x22 || pixels[(5 * 12 + 3) * 4] != 0x11)
				return 13;
			changed[0] = 0x55;
			if (!ClassixCompositeSurface(windows, screen, desktop, CGRectMake(5, 5, 1, 1), true) ||
			    translatedFront[(2 * 4 + 1) * 4] != 0x55 ||
			    translatedBack[(2 * 6 + 3) * 4] != 0x11)
				return 14;
		}
		[front setFrame:frontFrame display:NO];
		[back setFrame:backFrame display:NO];
		ClassixSetPresentationScale(1);
		ClassixSetPresentationOffset(NSZeroPoint);
		auto* frontData = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(frontSurface));
		std::memset(frontData, 0x33, 4 * 4 * 4);
		const CGRect dirty = ClassixScreenDirtyForWindow(
			ClassixContentRect(front), desktop, CGRectMake(1, 1, 2, 1));
		if (!CGRectEqualToRect(dirty, CGRectMake(5, 5, 2, 1)) ||
				!ClassixCompositeSurface(windows, screen, desktop, dirty, false) ||
				pixels[(6 * 12 + 5) * 4] != 0x33 ||
				pixels[(6 * 12 + 7) * 4] != 0x22 ||
				pixels[(5 * 12 + 5) * 4] != 0x22)
			return 6;
		const CGRect clipped = ClassixScreenDirtyForWindow(
			ClassixContentRect(front), desktop, CGRectMake(-1, -1, 2, 2));
		if (!CGRectEqualToRect(clipped, CGRectMake(4, 4, 1, 1)) ||
				!CGRectIsNull(ClassixScreenDirtyForWindow(
					ClassixContentRect(front), desktop, CGRectMake(5, 5, 1, 1))))
			return 7;
		CGColorSpaceRef colors = CGColorSpaceCreateDeviceRGB();
		CGContextRef context = CGBitmapContextCreate(pixels, 12, 12, 8, 48, colors,
			kCGImageAlphaNoneSkipFirst);
		CGColorSpaceRelease(colors);
		CGContextSetRGBFillColor(context, 1, 0, 0, 1);
		CGContextFillRect(context, CGRectMake(3, 5, 4, 1));
		CGContextFlush(context);
		if (!ClassixCompositeSurface(windows, screen, desktop, CGRectMake(3, 5, 4, 1), true))
			return 4;
		const auto* frontPixels = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(frontSurface));
		const auto* backPixels = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(backSurface));
		const size_t frontPixel = (2 * 4) * 4;
		const size_t backPixel = (2 * 6 + 1) * 4;
		if (frontPixels[frontPixel + 1] != 255 || frontPixels[frontPixel + 2] != 0 ||
			backPixels[backPixel + 1] != 255 || backPixels[backPixel + 2] != 0 ||
			backPixels[(2 * 6 + 2) * 4] != 0x11)
			return 5;
		CGContextRelease(context);
		front.contentView = nil;
		back.contentView = nil;
	}
	CFRelease(screen);
	CFRelease(frontSurface);
	CFRelease(backSurface);
	return 0;
}
