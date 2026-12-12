#pragma once

#import <AppKit/AppKit.h>
#import <objc/runtime.h>
#include "ClassixDesktop.h"
#include "ClassicPresentationShared.h"
#include <limits>

// Coordinates in the rest of the Classic implementation are guest pixels,
// positioned relative to the original (untranslated) desktop.
static NSPoint ClassixPresentationOffset()
{
	NSValue* value = objc_getAssociatedObject(NSApp, @selector(classixPresentationOffset));
	return value ? value.pointValue : NSZeroPoint;
}

static CGFloat ClassixPresentationScale()
{
	NSNumber* value = objc_getAssociatedObject(NSApp, @selector(classixPresentationScale));
	return value ? value.doubleValue : 1;
}

static NSRect ClassixPresentRect(NSRect rect)
{
	return classic_presentation::present_rect(rect, ClassixPresentationScale(),
	                                           ClassixPresentationOffset());
}

static NSRect ClassixUnpresentRect(NSRect rect)
{
	return classic_presentation::unpresent_rect(rect, ClassixPresentationScale(),
	                                             ClassixPresentationOffset());
}

static NSPoint ClassixPresentPoint(NSPoint point)
{
	NSPoint offset = ClassixPresentationOffset();
	const CGFloat scale = ClassixPresentationScale();
	return NSMakePoint(point.x * scale + offset.x, point.y * scale + offset.y);
}

static NSPoint ClassixUnpresentPoint(NSPoint point)
{
	NSPoint offset = ClassixPresentationOffset();
	const CGFloat scale = ClassixPresentationScale();
	return NSMakePoint((point.x - offset.x) / scale, (point.y - offset.y) / scale);
}

static CGFloat ClassixSnapGuestCoordinate(CGFloat value, CGFloat absolute, CGFloat offset)
{
	const CGFloat rounded = std::round(value);
	const CGFloat magnitude = std::max({CGFloat(1), std::abs(absolute),
		std::abs(offset / ClassixPresentationScale())});
	const CGFloat tolerance = 8 * std::numeric_limits<CGFloat>::epsilon() * magnitude;
	return std::abs(value - rounded) <= tolerance ? rounded : value;
}

static NSPoint ClassixPanelTopLeft(NSRect desktop, NSSize panel, NSPoint guestOffset)
{
	const CGFloat scale = ClassixPresentationScale();
	return NSMakePoint(
		std::max(NSMinX(desktop), std::min(NSMinX(desktop) + guestOffset.x * scale,
			std::max(NSMinX(desktop), NSMaxX(desktop) - panel.width))),
		std::min(NSMaxY(desktop), std::max(NSMaxY(desktop) - guestOffset.y * scale,
			std::min(NSMaxY(desktop), NSMinY(desktop) + panel.height))));
}

static bool ClassixPresentationFit(NSRect desktop, NSRect screen, double menuHeight,
                                   bool menuHidden, CGFloat* scale, NSPoint* offset, NSRect* fitted)
{
	classic_presentation::Fit fit;
	if (!std::isfinite(menuHeight) || menuHeight < 0 ||
	    !classic_presentation::fullscreen_fit(desktop, screen, menuHidden ? 0 : 20,
	                                          menuHidden ? 0 : menuHeight, true, fit))
		return false;
	*scale = fit.scale;
	*offset = fit.offset;
	*fitted = fit.desktop;
	return true;
}

static void ClassixSetPresentationOffset(NSPoint offset)
{
	objc_setAssociatedObject(NSApp, @selector(classixPresentationOffset),
		[NSValue valueWithPoint:offset], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static void ClassixSetPresentationScale(CGFloat scale)
{
	objc_setAssociatedObject(NSApp, @selector(classixPresentationScale),
		[NSNumber numberWithDouble:scale], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
