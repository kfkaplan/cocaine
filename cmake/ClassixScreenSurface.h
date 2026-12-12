#pragma once

#include "ClassixScreenCompositor.h"
#include "ClassixWindowFrame.h"
#include "ClassixDesktop.h"
#include "ClassixPresentation.h"
#import "CXIOSurfaceView.h"
#import <IOSurface/IOSurface.h>
#include <cmath>
#include <vector>

static CGRect ClassixScreenDirtyForWindow(NSRect content, NSRect desktop, CGRect dirty)
{
	dirty = CGRectIntersection(dirty, CGRectMake(0, 0, content.size.width, content.size.height));
	if (CGRectIsNull(dirty) || CGRectIsEmpty(dirty))
		return CGRectNull;
	return CGRectOffset(dirty, NSMinX(content) - NSMinX(desktop),
		NSMinY(content) - NSMinY(desktop));
}

static bool ClassixCompositeSurface(NSArray<NSWindow*>* windows, IOSurfaceRef screen,
		NSRect desktop, CGRect dirty, bool screenToWindows)
{
	if (!screen)
		return false;
	if (CGRectIsNull(dirty) || CGRectIsEmpty(dirty))
		return true;
	if (!std::isfinite(dirty.origin.x) || !std::isfinite(dirty.origin.y) ||
		!std::isfinite(dirty.size.width) || !std::isfinite(dirty.size.height))
		return false;
	dirty = CGRectIntersection(dirty, CGRectMake(0, 0,
		IOSurfaceGetWidth(screen), IOSurfaceGetHeight(screen)));
	if (CGRectIsNull(dirty) || CGRectIsEmpty(dirty))
		return true;
	const IOReturn screenLock = IOSurfaceLock(screen,
		screenToWindows ? kIOSurfaceLockReadOnly : 0, nullptr);
	if (screenLock != kIOReturnSuccess) {
		NSLog(@"Classix: cannot lock screen surface: 0x%x", screenLock);
		return false;
	}
	std::vector<IOSurfaceRef> locked;
	std::vector<ClassixScreenWindow> surfaces;
	std::vector<CXIOSurfaceView*> views;
	bool valid = true;
	for (NSWindow* window in windows) {
		const NSRect frame = ClassixUnpresentRect(window.frame);
		const NSRect content = ClassixUnpresentRect(ClassixContentRect(window));
		auto toRect = [desktop](NSRect rect) {
			return ClassixScreenRect{
				static_cast<int>(std::lround(NSMinX(rect) - NSMinX(desktop))),
				static_cast<int>(std::lround(NSMaxY(desktop) - NSMaxY(rect))),
				static_cast<int>(std::lround(NSMaxX(rect) - NSMinX(desktop))),
				static_cast<int>(std::lround(NSMaxY(desktop) - NSMinY(rect)))};
		};
		NSView* contentView = ClassixContentView(window);
		CXIOSurfaceView* view = [contentView isKindOfClass:[CXIOSurfaceView class]]
			? (CXIOSurfaceView*)contentView : nil;
		IOSurfaceRef surface = view ? [view classixSurface] : nullptr;
		ClassixScreenPixels pixels{};
		if (surface) {
			const IOReturn result = IOSurfaceLock(surface,
				screenToWindows ? 0 : kIOSurfaceLockReadOnly, nullptr);
			if (result != kIOReturnSuccess) {
				NSLog(@"Classix: cannot lock window surface: 0x%x", result);
				valid = false;
				break;
			}
			locked.push_back(surface);
			pixels = {static_cast<uint8_t*>(IOSurfaceGetBaseAddress(surface)),
				static_cast<int>(IOSurfaceGetWidth(surface)),
				static_cast<int>(IOSurfaceGetHeight(surface)),
				IOSurfaceGetBytesPerRow(surface)};
		}
		surfaces.push_back({toRect(frame), toRect(content), pixels});
		views.push_back(view);
	}
	ClassixScreenPixels screenPixels{
		static_cast<uint8_t*>(IOSurfaceGetBaseAddress(screen)),
		static_cast<int>(IOSurfaceGetWidth(screen)),
		static_cast<int>(IOSurfaceGetHeight(screen)),
		IOSurfaceGetBytesPerRow(screen)};
	const ClassixScreenRect changed{
		static_cast<int>(std::floor(CGRectGetMinX(dirty))),
		screenPixels.height - static_cast<int>(std::ceil(CGRectGetMaxY(dirty))),
		static_cast<int>(std::ceil(CGRectGetMaxX(dirty))),
		screenPixels.height - static_cast<int>(std::floor(CGRectGetMinY(dirty)))};
	if (valid)
		valid = ClassixCompositeScreen(screenPixels, surfaces, changed, screenToWindows);
	for (IOSurfaceRef surface : locked)
		IOSurfaceUnlock(surface, screenToWindows ? 0 : kIOSurfaceLockReadOnly, nullptr);
	IOSurfaceUnlock(screen, screenToWindows ? kIOSurfaceLockReadOnly : 0, nullptr);
	if (!valid) {
		NSLog(@"Classix: screen compositing failed");
		return false;
	}
	if (screenToWindows) {
		for (size_t i = 0; i < surfaces.size(); ++i) {
			if (!views[i])
				continue;
			const auto rect = ClassixScreenIntersection(changed, surfaces[i].content);
			if (ClassixScreenEmpty(rect))
				continue;
			const auto& content = surfaces[i].content;
			[views[i] setNeedsDisplayInRect:NSMakeRect(
				rect.left - content.left, content.bottom - rect.bottom,
				rect.right - rect.left, rect.bottom - rect.top)];
		}
	}
	return true;
}

static bool ClassixCompositeSurface(NSDictionary* windows, IOSurfaceRef screen,
		NSRect desktop, CGRect dirty, bool screenToWindows)
{
	NSMutableArray<NSWindow*>* ordered = [NSMutableArray array];
	NSArray* managed = windows.allValues;
	for (NSWindow* window in NSApp.orderedWindows)
		if (window.visible && [managed containsObject:window])
			[ordered addObject:window];
	return ClassixCompositeSurface(ordered, screen, desktop, dirty, screenToWindows);
}
