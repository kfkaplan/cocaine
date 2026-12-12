#pragma once

#include "ClassixPresentation.h"
#include "ClassixWindowFrame.h"
#include "ClassixWindowList.h"

@interface CXILPresentationPanel : NSPanel
@end
@implementation CXILPresentationPanel
-(NSRect)constrainFrameRect:(NSRect)frameRect toScreen:(NSScreen*)screen { return frameRect; }
-(BOOL)canBecomeKeyWindow { return NO; }
-(BOOL)canBecomeMainWindow { return NO; }
@end

@interface CXILPresentationBackdrop : NSView
@end
@implementation CXILPresentationBackdrop
-(BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
-(void)mouseDown:(NSEvent*)event { [NSApp preventWindowOrdering]; }
-(void)rightMouseDown:(NSEvent*)event { [NSApp preventWindowOrdering]; }
-(void)otherMouseDown:(NSEvent*)event { [NSApp preventWindowOrdering]; }
-(void)mouseUp:(NSEvent*)event {}
-(void)rightMouseUp:(NSEvent*)event {}
-(void)otherMouseUp:(NSEvent*)event {}
-(void)mouseDragged:(NSEvent*)event {}
-(void)rightMouseDragged:(NSEvent*)event {}
-(void)otherMouseDragged:(NSEvent*)event {}
@end

@interface CXILPresentationState : NSObject
@property(nonatomic) NSApplicationPresentationOptions initialOptions;
@property(nonatomic) NSApplicationPresentationOptions savedOptions;
@property(nonatomic) NSUInteger menuRevision;
@property(nonatomic) NSUInteger savedMenuRevision;
@property(nonatomic) BOOL saved;
@property(nonatomic) BOOL suspended;
@property(nonatomic) BOOL rejectedGeometry;
@property(nonatomic) BOOL normalSaved;
@property(nonatomic) NSApplicationPresentationOptions normalOptions;
@property(nonatomic) NSUInteger appliedMenuRevision;
@end
@implementation CXILPresentationState
@end

@interface CXILPresentedWindowGeometry : NSObject
@property(nonatomic) NSRect guestRect;
@property(nonatomic) NSRect hostRect;
@end
@implementation CXILPresentedWindowGeometry
@end

static bool ClassixPresentedGrowHit(uint16_t procID, NSRect content, NSPoint point)
{
	return ClassixStandardGrowHit(procID, ClassixUnpresentRect(content),
		ClassixUnpresentPoint(point));
}

static NSRect ClassixPresentedGrowOutline(NSRect frame, NSRect content, NSSize guestSize)
{
	const CGFloat scale = ClassixPresentationScale();
	return ClassixGrowOutlineFrame(frame, content,
		NSMakeSize(guestSize.width * scale, guestSize.height * scale));
}

static NSRect ClassixWindowGuestRect(NSWindow* window)
{
	const NSRect current = [window contentRectForFrameRect:window.frame];
	CXILPresentedWindowGeometry* geometry = objc_getAssociatedObject(window, @selector(classixPresentedWindowGeometry));
	if (!geometry) return ClassixUnpresentRect(current);
	const CGFloat scale = ClassixPresentationScale();
	const NSRect prior = geometry.hostRect;
	NSRect guest = geometry.guestRect;
	guest.origin.x += (current.origin.x - prior.origin.x) / scale;
	guest.origin.y += (current.origin.y - prior.origin.y) / scale;
	guest.size.width += (current.size.width - prior.size.width) / scale;
	guest.size.height += (current.size.height - prior.size.height) / scale;
	return guest;
}

static NSRect ClassixWindowGuestContentRect(NSWindow* window)
{
	NSRect guest = ClassixWindowGuestRect(window);
	if (CXILFrameView* frame = ClassixFrameView(window)) {
		const NSEdgeInsets insets = frame.insets;
		guest.origin.x += insets.left;
		guest.origin.y += insets.bottom;
		guest.size.width -= insets.left + insets.right;
		guest.size.height -= insets.top + insets.bottom;
	}
	return guest;
}

static CXILPresentationState* ClassixPresentationState(id owner)
{
	const void* key = @selector(classixPresentationState);
	CXILPresentationState* state = objc_getAssociatedObject(owner, key);
	if (!state) {
		state = [CXILPresentationState new];
		state.initialOptions = NSApp.presentationOptions;
		state.suspended = !NSApp.active;
		objc_setAssociatedObject(owner, key, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
	return state;
}

static void ClassixNoteGuestMenuRequest(id owner)
{
	++ClassixPresentationState(owner).menuRevision;
}

static void ClassixSetPresentationOptions(id owner, NSApplicationPresentationOptions options);

static NSApplicationPresentationOptions ClassixRestoreGuestMenu(
		NSApplicationPresentationOptions options, bool menuHidden)
{
	options &= ~(NSApplicationPresentationHideMenuBar | NSApplicationPresentationAutoHideMenuBar);
	if (menuHidden) {
		options &= ~NSApplicationPresentationAutoHideDock;
		options |= NSApplicationPresentationHideMenuBar | NSApplicationPresentationHideDock;
	}
	return options;
}

static void ClassixApplyWindowPresentation(NSArray<NSWindow*>* windows,
                                           CGFloat scale, NSPoint offset)
{
	const CGFloat oldScale = ClassixPresentationScale();
	const NSPoint oldOffset = ClassixPresentationOffset();
	if (oldScale == scale && NSEqualPoints(oldOffset, offset)) return;
	NSMutableArray<NSValue*>* guestFrames = [NSMutableArray arrayWithCapacity:windows.count];
	NSMutableArray<NSValue*>* viewBounds = [NSMutableArray arrayWithCapacity:windows.count];
	for (NSWindow* window in windows) {
		CXILPresentedWindowGeometry* geometry = objc_getAssociatedObject(window, @selector(classixPresentedWindowGeometry));
		const NSRect guest = ClassixWindowGuestRect(window);
		if (!geometry) {
			geometry = [CXILPresentedWindowGeometry new];
			objc_setAssociatedObject(window, @selector(classixPresentedWindowGeometry), geometry,
				OBJC_ASSOCIATION_RETAIN_NONATOMIC);
		}
		geometry.guestRect = guest;
		[guestFrames addObject:[NSValue valueWithRect:guest]];
		[viewBounds addObject:[NSValue valueWithSize:window.contentView.bounds.size]];
	}
	ClassixSetPresentationScale(scale);
	ClassixSetPresentationOffset(offset);
	objc_setAssociatedObject(NSApp, @selector(classixUnconstrainedFrame), @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	@try {
		for (NSUInteger i = 0; i < windows.count; ++i) {
			NSWindow* window = windows[i];
			const NSRect frame = [window frameRectForContentRect:ClassixPresentRect(guestFrames[i].rectValue)];
			if (oldScale == scale) {
				[window setFrameOrigin:frame.origin];
			} else {
				NSView* root = window.contentView;
				const BOOL autoresizes = root.autoresizesSubviews;
				root.autoresizesSubviews = NO;
				@try {
					[window setFrame:frame display:NO];
					[root setBoundsSize:viewBounds[i].sizeValue];
				} @finally {
					root.autoresizesSubviews = autoresizes;
				}
				if ([root isKindOfClass:CXILFrameView.class])
					[root resizeSubviewsWithOldSize:viewBounds[i].sizeValue];
			}
			CXILPresentedWindowGeometry* geometry = objc_getAssociatedObject(window, @selector(classixPresentedWindowGeometry));
			geometry.hostRect = [window contentRectForFrameRect:window.frame];
		}
	} @finally {
		objc_setAssociatedObject(NSApp, @selector(classixUnconstrainedFrame), nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
}

static void ClassixUpdateWindowPresentation(id owner, Class windowClass, bool menuHidden,
                                           bool shouldHideDock, NSRect desktop)
{
	CXILPresentationState* state = ClassixPresentationState(owner);
	NSArray<NSWindow*>* windows = ClassixWindowList(owner);
	NSScreen* screen = NSScreen.screens.firstObject;
	NSPoint next = NSZeroPoint;
	NSRect fitted = NSZeroRect;
	CGFloat scale = 1;
	bool covers = false;
	for (NSWindow* window in windows) {
		if (![window isKindOfClass:windowClass] || !window.visible || window.miniaturized)
			continue;
		const NSRect content = ClassixWindowGuestContentRect(window);
		if (classic_presentation::covers_display(NSMinX(content), NSMinY(content),
		        NSMaxX(content), NSMaxY(content), NSMinX(desktop), NSMinY(desktop),
		        NSMaxX(desktop), NSMaxY(desktop))) {
			covers = true;
			break;
		}
	}
	const bool geometrySupported = screen &&
		ClassixPresentationFit(desktop, screen.frame, ClassixHostMenuHeight(),
			menuHidden, &scale, &next, &fitted);
	const bool rejected = !geometrySupported && (covers || state.saved);
	if (rejected && !state.rejectedGeometry) {
		NSLog(@"Classix: fullscreen presentation unavailable for desktop %@, screen %@, menu %.2f (hidden %d); using ordinary windows",
			NSStringFromRect(desktop), screen ? NSStringFromRect(screen.frame) : @"unavailable",
			ClassixHostMenuHeight(), menuHidden);
	}
	state.rejectedGeometry = rejected;
	const bool fits = covers && geometrySupported;
	const bool active = fits && !state.suspended;
	if (active && !state.saved) {
		state.savedOptions = NSApp.presentationOptions;
		state.savedMenuRevision = state.menuRevision;
		state.saved = YES;
	}
	if (state.suspended) {
		if (state.saved)
			ClassixSetPresentationOptions(owner,
				state.normalSaved ? state.normalOptions : state.savedOptions);
	} else if (active) {
		NSApplicationPresentationOptions options =
			classic_presentation::fullscreen_options(state.savedOptions, menuHidden);
		ClassixSetPresentationOptions(owner, options);
	} else {
		if (state.saved) {
			NSApplicationPresentationOptions options = state.savedOptions;
			if ((menuHidden || shouldHideDock) && !state.normalSaved) {
				state.normalOptions = options;
				state.normalSaved = YES;
			}
			if (state.menuRevision != state.savedMenuRevision)
				options = ClassixRestoreGuestMenu(options, menuHidden);
			state.saved = NO;
			ClassixSetPresentationOptions(owner, options);
		}
		if (menuHidden || shouldHideDock) {
			if (!state.normalSaved) {
				state.normalOptions = NSApp.presentationOptions;
				state.normalSaved = YES;
			}
			NSApplicationPresentationOptions options = state.normalOptions;
			if (state.menuRevision != 0 || menuHidden)
				options = ClassixRestoreGuestMenu(options, menuHidden);
			options &= ~NSApplicationPresentationAutoHideDock;
			options |= NSApplicationPresentationHideDock;
			ClassixSetPresentationOptions(owner, options);
		} else if (state.normalSaved) {
			NSApplicationPresentationOptions options = state.normalOptions;
			if (state.menuRevision != 0)
				options = ClassixRestoreGuestMenu(options, false);
			state.normalSaved = NO;
			ClassixSetPresentationOptions(owner, options);
		} else if (state.appliedMenuRevision != state.menuRevision) {
			ClassixSetPresentationOptions(owner,
				ClassixRestoreGuestMenu(NSApp.presentationOptions, false));
		}
	}
	if (!state.suspended) state.appliedMenuRevision = state.menuRevision;
	if (!active) next = NSZeroPoint;
	ClassixApplyWindowPresentation(windows, active ? scale : 1, next);
	const void* key = @selector(classixPresentationPanels);
	NSMutableArray<NSPanel*>* panels = objc_getAssociatedObject(owner, key);
	if (!active) {
		for (NSPanel* panel in panels) [panel orderOut:nil];
		return;
	}
	if (!panels) {
		panels = [NSMutableArray array];
		for (int i = 0; i < 5; ++i) {
			NSPanel* panel = [[CXILPresentationPanel alloc] initWithContentRect:NSMakeRect(0, 0, 1, 1)
				styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
			panel.releasedWhenClosed = NO;
			panel.identifier = @"cocaine-classix-fullscreen-backdrop";
			panel.backgroundColor = NSColor.blackColor;
			panel.opaque = YES;
			panel.hasShadow = NO;
			panel.contentView = [[CXILPresentationBackdrop alloc] initWithFrame:panel.contentView.bounds];
			panel.ignoresMouseEvents = NO;
			panel.hidesOnDeactivate = YES;
			panel.level = i == 0 ? NSNormalWindowLevel : NSFloatingWindowLevel;
			[panels addObject:panel];
		}
		objc_setAssociatedObject(owner, key, panels, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
	NSRect s = screen.frame;
	NSRect clip = NSIntersectionRect(s, fitted);
	NSRect rects[] = {
		s,
		NSMakeRect(NSMinX(s), NSMinY(s), NSWidth(s), NSMinY(clip) - NSMinY(s)),
		NSMakeRect(NSMinX(s), NSMaxY(clip), NSWidth(s), NSMaxY(s) - NSMaxY(clip)),
		NSMakeRect(NSMinX(s), NSMinY(clip), NSMinX(clip) - NSMinX(s), NSHeight(clip)),
		NSMakeRect(NSMaxX(clip), NSMinY(clip), NSMaxX(s) - NSMaxX(clip), NSHeight(clip)),
	};
	NSWindow* bottom = nil;
	for (NSWindow* window in windows)
		if (window.visible) bottom = window;
	for (int i = 0; i < 5; ++i) {
		NSPanel* panel = panels[i];
		if (NSIsEmptyRect(rects[i])) {
			[panel orderOut:nil];
			continue;
		}
		[panel setFrame:rects[i] display:YES];
		if (i == 0 && bottom)
			[panel orderWindow:NSWindowBelow relativeTo:bottom.windowNumber];
		else
			[panel orderFront:nil];
	}
}

static void ClassixUpdateWindowPresentation(id owner, Class windowClass, bool menuHidden,
                                           bool shouldHideDock)
{
	ClassixUpdateWindowPresentation(owner, windowClass, menuHidden, shouldHideDock,
		ClassixDesktopBounds());
}

static void ClassixSetPresentationOptions(id owner, NSApplicationPresentationOptions options)
{
	if (options == NSApp.presentationOptions) return;
	NSArray<NSWindow*>* windows = [ClassixWindowList(owner) copy];
	NSMutableArray<NSValue*>* frames = [NSMutableArray arrayWithCapacity:windows.count];
	NSMutableArray<NSValue*>* bounds = [NSMutableArray arrayWithCapacity:windows.count];
	NSMutableArray<NSNumber*>* autoresizes = [NSMutableArray arrayWithCapacity:windows.count];
	for (NSWindow* window in windows) {
		[frames addObject:[NSValue valueWithRect:window.frame]];
		[bounds addObject:[NSValue valueWithRect:window.contentView.bounds]];
		[autoresizes addObject:@(window.contentView.autoresizesSubviews)];
		window.contentView.autoresizesSubviews = NO;
	}
	objc_setAssociatedObject(NSApp, @selector(classixUnconstrainedFrame), @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	@try {
		NSApp.presentationOptions = options;
		for (NSUInteger i = 0; i < windows.count; ++i) {
			if (!NSEqualRects(windows[i].frame, frames[i].rectValue))
				[windows[i] setFrame:frames[i].rectValue display:NO];
			[windows[i].contentView setBounds:bounds[i].rectValue];
		}
	} @finally {
		for (NSUInteger i = 0; i < windows.count; ++i)
			windows[i].contentView.autoresizesSubviews = autoresizes[i].boolValue;
		objc_setAssociatedObject(NSApp, @selector(classixUnconstrainedFrame), nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
}

static void ClassixEndWindowPresentation(id owner)
{
	CXILPresentationState* state = ClassixPresentationState(owner);
	ClassixSetPresentationOptions(owner, state.initialOptions);
	for (NSWindow* window in ClassixWindowList(owner)) {
		objc_setAssociatedObject(window, @selector(classixPresentationOwner), nil, OBJC_ASSOCIATION_ASSIGN);
		[window orderOut:nil];
	}
	NSArray<NSPanel*>* panels = objc_getAssociatedObject(owner, @selector(classixPresentationPanels));
	for (NSPanel* panel in panels) [panel close];
	objc_setAssociatedObject(owner, @selector(classixPresentationPanels), nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	ClassixSetPresentationOffset(NSZeroPoint);
	ClassixSetPresentationScale(1);
}
