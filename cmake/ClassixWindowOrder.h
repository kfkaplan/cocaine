#pragma once

#import <AppKit/AppKit.h>

static void ClassixOrderWindowBehind(NSWindow* window, NSWindow* behind)
{
	[window orderWindow:NSWindowBelow relativeTo:behind ? behind.windowNumber : 0];
}

struct ClassixWindowOrderGuard
{
	__weak NSWindow* clicked = nil;
	__weak NSWindow* above = nil;
	__weak NSWindow* oldKey = nil;
	bool restoring = false;

	void clear()
	{
		clicked = nil;
		above = nil;
		oldKey = nil;
	}

	void begin(NSWindow* window, NSArray<NSWindow*>* ordered, NSWindow* key)
	{
		clear();
		NSWindow* previous = nil;
		for (NSWindow* candidate in ordered) {
			if (!candidate.visible) continue;
			if (candidate == window) {
				if (previous) {
					clicked = window;
					above = previous;
					oldKey = key;
				}
				return;
			}
			previous = candidate;
		}
	}

	bool handle(NSNotification* notification)
	{
		if ([notification.name isEqualToString:NSApplicationDidResignActiveNotification]) {
			clear();
			return false;
		}
		const bool became = [notification.name isEqualToString:NSWindowDidBecomeKeyNotification];
		const bool resigned = [notification.name isEqualToString:NSWindowDidResignKeyNotification];
		if (!became && !resigned) return false;
		if (restoring) return true;
		NSWindow* window = clicked;
		NSWindow* previous = above;
		NSWindow* key = oldKey;
		if (!window || !previous || !window.visible || !previous.visible) {
			clear();
			return false;
		}
		if (resigned && notification.object == key) return true;
		if (!became || notification.object != window) return false;
		clear();
		restoring = true;
		ClassixOrderWindowBehind(window, previous);
		if (key && key.visible && key != window) [key makeKeyWindow];
		restoring = false;
		return true;
	}
};
