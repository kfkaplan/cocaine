#pragma once

#include <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <cmath>

extern "C" CGRect classix_desktop_bounds();
extern "C" double classix_desktop_menu_height();
extern "C" void classix_desktop_set_size(int width, int height);

inline CGRect ClassixFitInitialTitledWindow(CGRect content, double screenHeight,
                                           double menuHeight)
{
	constexpr double classicMenuHeight = 20;
	constexpr double titleHeight = 19;
	const double titleTop = content.origin.y - titleHeight;
	if (titleTop < classicMenuHeight || titleTop >= menuHeight ||
			CGRectGetHeight(content) <= 0)
		return content;
	const double shift = std::ceil(menuHeight - titleTop);
	if (CGRectGetMaxY(content) <= screenHeight &&
			CGRectGetMaxY(content) + shift > screenHeight) {
		if (CGRectGetHeight(content) <= shift) return content;
		content.origin.y += shift;
		content.size.height -= shift;
	} else {
		content.origin.y += shift;
	}
	return content;
}

#ifdef __OBJC__
#import <AppKit/AppKit.h>

inline NSRect ClassixDesktopBounds(NSRect screenFrame, double menuHeight)
{
	NSRect desktop = screenFrame;
	desktop.size.height -= std::max(0.0, std::ceil(menuHeight - 20.0));
	if (!std::isfinite(NSWidth(desktop)) || !std::isfinite(NSHeight(desktop)) ||
			NSWidth(desktop) < 1 || NSWidth(desktop) > 0x3fff ||
			NSHeight(desktop) < 1 || NSHeight(desktop) > 0x7fff)
		[NSException raise:NSInternalInconsistencyException
			format:@"Classix: desktop dimensions cannot be represented by QuickDraw"];
	return desktop;
}

inline double ClassixHostMenuHeight(NSScreen* screen)
{
	return std::max<double>(NSStatusBar.systemStatusBar.thickness,
		NSMaxY(screen.frame) - NSMaxY(screen.visibleFrame));
}

inline double ClassixHostMenuHeight()
{
	static const double height = [] {
		NSScreen* screen = NSScreen.screens.firstObject;
		if (!screen)
			[NSException raise:NSInternalInconsistencyException
				format:@"Classix: no screen is available"];
		return ClassixHostMenuHeight(screen);
	}();
	return height;
}

inline NSRect& ClassixDesktopBoundsStorage()
{
	static NSRect desktop = [] {
		NSScreen* screen = NSScreen.screens.firstObject;
		if (!screen)
			[NSException raise:NSInternalInconsistencyException
				format:@"Classix: no screen is available"];
		// Keep the coordinate space stable when the Dock changes visibleFrame.
		return ClassixDesktopBounds(screen.frame, ClassixHostMenuHeight());
	}();
	return desktop;
}

inline NSRect ClassixDesktopBounds()
{
	return ClassixDesktopBoundsStorage();
}

inline void ClassixSetDesktopSize(int width, int height)
{
	if (width < 1 || width > 0x3fff || height < 1 || height > 0x7fff)
		[NSException raise:NSInvalidArgumentException
			format:@"Classix: desktop dimensions cannot be represented by QuickDraw"];
	NSRect& desktop = ClassixDesktopBoundsStorage();
	desktop.origin.y += NSHeight(desktop) - height;
	desktop.size = NSMakeSize(width, height);
}
#endif
