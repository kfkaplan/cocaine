#pragma once

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

// AppKit drops ordered-out windows; Classic keeps them in the window list.
static NSMutableArray<NSWindow*>* ClassixWindowList(id delegate)
{
	const void* key = sel_registerName("cocaineClassicWindowList");
	NSMutableArray* list = objc_getAssociatedObject(delegate, key);
	if (!list) {
		list = [NSMutableArray array];
		objc_setAssociatedObject(delegate, key, list, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
	return list;
}

static void ClassixPlaceListedWindow(id delegate, NSWindow* window)
{
	if (!window.visible) return;
	NSWindow* above = nil;
	for (NSWindow* candidate in ClassixWindowList(delegate)) {
		if (candidate == window) {
			if (above)
				[window orderWindow:NSWindowBelow relativeTo:above.windowNumber];
			else
				[window orderFront:nil];
			return;
		}
		if (candidate.visible) above = candidate;
	}
}

// macOS raises a clicked window while activating the app, before the click
// reaches it; Classic stacking only changes when the program asks.
static void ClassixRestoreListedOrder(id delegate)
{
	NSMutableArray<NSWindow*>* listed = [NSMutableArray array];
	for (NSWindow* window in ClassixWindowList(delegate))
		if (window.visible) [listed addObject:window];
	NSMutableArray<NSWindow*>* ordered = [NSMutableArray array];
	for (NSWindow* window in NSApp.orderedWindows)
		if ([listed indexOfObjectIdenticalTo:window] != NSNotFound) [ordered addObject:window];
	if (listed.count == 0) return;
	if (![ordered isEqualToArray:listed]) {
		NSWindow* above = nil;
		for (NSWindow* window in listed) {
			if (above)
				[window orderWindow:NSWindowBelow relativeTo:above.windowNumber];
			else
				[window orderFront:nil];
			above = window;
		}
	}
	NSWindow* key = NSApp.keyWindow;
	if (key && key != listed[0] && [listed indexOfObjectIdenticalTo:key] != NSNotFound)
		[listed[0] makeKeyWindow];
}

static void ClassixInsertListedWindow(id delegate, NSWindow* window, uint32_t behindKey)
{
	NSMutableArray* list = ClassixWindowList(delegate);
	NSWindow* behind = [delegate windowForKey:behindKey];
	if (window == behind) return;
	[list removeObjectIdenticalTo:window];
	NSUInteger index = behind ? [list indexOfObjectIdenticalTo:behind] : NSNotFound;
	if (behindKey == 0)
		[list addObject:window];
	else if (index != NSNotFound)
		[list insertObject:window atIndex:index + 1];
	else
		[list insertObject:window atIndex:0];
	ClassixPlaceListedWindow(delegate, window);
}
