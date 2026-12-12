# ClassixInterfaceHostApplication patches; included in Classix execution order.
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixDesktop.h"
    "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixDesktop.h" COPYONLY)
  if(NOT classix_head_application_text MATCHES "#include \"ClassixDesktop.h\"")
    classix_prepend_once(classix_head_application_text "${classix_head_application_text}" "#include \"ClassixDesktop.h\"\n")
  endif()
  string(REPLACE
    "screenBounds = ClassixDesktopBounds();\n\t\t\t[windowDelegate updateDockPresentation];"
    "screenBounds = ClassixDesktopBoundsStorage();\n\t\t\t[windowDelegate updateDockPresentation];"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace( "screenBounds = NSScreen.mainScreen.frame;"
    "screenBounds = ClassixDesktopBounds();"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace(
    "NSMakeRect(0, screenBounds.size.height - menubarThickness, screenBounds.size.width, menubarThickness)"
    "NSMakeRect(NSMinX(NSScreen.screens.firstObject.frame), NSMaxY(NSScreen.screens.firstObject.frame) - menubarThickness, NSWidth(NSScreen.screens.firstObject.frame), menubarThickness)"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "screenBounds = ClassixDesktopBounds")
    message(FATAL_ERROR "Could not apply Classic usable desktop geometry")
  endif()
  classix_replace(
    [=[trace != nullptr && *trace != '\0')]=]
    [=[trace != nullptr && *trace != '\0' && *trace != '0')]=]
    classix_head_application_text "${classix_head_application_text}" ALL)
  classix_replace(
    "trace != nullptr && *trace != '\\0' &&\n"
    "trace != nullptr && *trace != '\\0' && *trace != '0' &&\n"
    classix_head_application_text "${classix_head_application_text}")
  file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  set(classix_head_application_header
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILApplication.h")
  file(READ "${classix_head_application_header}" classix_head_application_header_text)
  if(NOT classix_head_application_header_text MATCHES "moveWindow")
    classix_replace( "-(void)createWindow;"
      "-(void)createWindow;\n-(void)moveWindow;"
      classix_head_application_header_text "${classix_head_application_header_text}")
  endif()
  if(NOT classix_head_application_header_text MATCHES "setWindowVisibility")
    classix_replace( "-(void)moveWindow;"
      "-(void)moveWindow;\n-(void)setWindowVisibility;"
      classix_head_application_header_text "${classix_head_application_header_text}")
  endif()
  if(NOT classix_head_application_header_text MATCHES "sendBehind")
    classix_replace( "-(void)setWindowVisibility;"
      "-(void)setWindowVisibility;\n-(void)sendBehind;"
      classix_head_application_header_text "${classix_head_application_header_text}")
  endif()
  if(NOT classix_head_application_header_text MATCHES "resizeWindow")
    classix_replace( "-(void)createWindow;"
      "-(void)createWindow;\n-(void)resizeWindow;"
      classix_head_application_header_text "${classix_head_application_header_text}")
  endif()
  if(NOT classix_head_application_header_text MATCHES "setWindowTitle")
    classix_replace( "-(void)createWindow;"
      "-(void)createWindow;\n-(void)setWindowTitle;"
      classix_head_application_header_text "${classix_head_application_header_text}")
  endif()
  file(WRITE "${classix_head_application_header}"
    "${classix_head_application_header_text}")
  set(classix_head_window_delegate
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILWindowDelegate.mm")
  file(READ "${classix_head_window_delegate}" classix_head_window_delegate_text)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixDockVisibility.h"
    "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixDockVisibility.h" COPYONLY)
  if(NOT classix_head_window_delegate_text MATCHES "#include \"ClassixDockVisibility.h\"")
    classix_prepend_once(classix_head_window_delegate_text "${classix_head_window_delegate_text}" "#include \"ClassixDockVisibility.h\"\n")
  endif()
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixWindowStyle.h"
    "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixWindowStyle.h" COPYONLY)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixWindowFrame.h"
    "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixWindowFrame.h" COPYONLY)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixWindowOrder.h"
    "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixWindowOrder.h" COPYONLY)
  set(classix_head_surface_view "${classix_SOURCE_DIR}/InterfaceLibHead/CXIOSurfaceView.m")
  file(READ "${classix_head_surface_view}" classix_head_surface_view_text)
  set(classix_head_surface_view_original "${classix_head_surface_view_text}")
  if(NOT classix_head_surface_view_text MATCHES "#include <stdlib.h>")
    classix_replace( "#import \"CXIOSurfaceView.h\""
      "#import \"CXIOSurfaceView.h\"\n#include <stdlib.h>"
      classix_head_surface_view_text "${classix_head_surface_view_text}")
  endif()
  if(classix_head_surface_view_text MATCHES "CLASSIX_SCREEN_DRAW")
    classix_replace(
      "#include <stdlib.h>\n#include <stdio.h>\n#import <objc/runtime.h>"
      "#include <stdlib.h>"
      classix_head_surface_view_text "${classix_head_surface_view_text}")
    classix_replace(
      [=[	const void* traceKey = sel_registerName("classixScreenTracePending");
	NSNumber* pending = objc_getAssociatedObject(self, traceKey);
	if (pending) {
		fprintf(stderr, "CLASSIX_SCREEN_DRAW time=%.6f pending=%u\n",
			[NSDate timeIntervalSinceReferenceDate], pending.unsignedIntValue);
		objc_setAssociatedObject(self, traceKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
]=]
      "" classix_head_surface_view_text "${classix_head_surface_view_text}")
  endif()
  classix_replace( "-(BOOL)wantsDefaultClipping { return NO; }"
    "-(BOOL)wantsDefaultClipping { return YES; }"
    classix_head_surface_view_text "${classix_head_surface_view_text}")
  if(NOT classix_head_surface_view_text MATCHES "classixImageRegion")
    classix_replace(
      [=[	CGRect imageDirtyRegion = dirtyRect;
	imageDirtyRegion.origin.y = CGImageGetHeight(image) - imageDirtyRegion.origin.y - imageDirtyRegion.size.height;
	CGImageRef smaller = CGImageCreateWithImageInRect(image, imageDirtyRegion);
	CGImageRelease(image);
	
	CGContextRef currentContext = NSGraphicsContext.currentContext.graphicsPort;
	CGContextDrawImage(currentContext, dirtyRect, smaller);]=]
      [=[	CGRect classixImageRegion = dirtyRect;
	classixImageRegion.origin.y = CGImageGetHeight(image) - CGRectGetMaxY(dirtyRect);
	classixImageRegion = CGRectIntersection(CGRectIntegral(classixImageRegion),
		CGRectMake(0, 0, CGImageGetWidth(image), CGImageGetHeight(image)));
	if (CGRectIsNull(classixImageRegion) || CGRectIsEmpty(classixImageRegion)) {
		CGImageRelease(image);
		return;
	}
	CGRect destination = CGRectMake(classixImageRegion.origin.x,
		CGImageGetHeight(image) - CGRectGetMaxY(classixImageRegion),
		classixImageRegion.size.width, classixImageRegion.size.height);
	CGImageRef smaller = CGImageCreateWithImageInRect(image, classixImageRegion);
	CGImageRelease(image);

	CGContextRef currentContext = NSGraphicsContext.currentContext.graphicsPort;
	CGContextSaveGState(currentContext);
	CGContextSetInterpolationQuality(currentContext, kCGInterpolationNone);
	CGContextDrawImage(currentContext, destination, smaller);
	CGContextRestoreGState(currentContext);]=]
      classix_head_surface_view_text "${classix_head_surface_view_text}")
  endif()
  if(NOT classix_head_surface_view_text MATCHES "dirtyRect = NSIntersectionRect")
    classix_replace( "-(void)drawRect:(NSRect)dirtyRect\n{\n"
      "-(void)drawRect:(NSRect)dirtyRect\n{\n\tdirtyRect = NSIntersectionRect(dirtyRect, self.bounds);\n\tif (NSIsEmptyRect(dirtyRect)) return;\n"
      classix_head_surface_view_text "${classix_head_surface_view_text}")
  endif()
  if(NOT classix_head_surface_view_text MATCHES "preventWindowOrdering")
    classix_replace(
      "-(BOOL)wantsDefaultClipping"
      [=[-(BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
-(void)mouseDown:(NSEvent*)event
{
	[NSApp preventWindowOrdering];
}

-(BOOL)wantsDefaultClipping]=]
      classix_head_surface_view_text "${classix_head_surface_view_text}")
  endif()
  classix_replace(
    [=[	if (getenv("COCAINE_CLASSIX_TRACE_DRAWING"))
		NSLog(@"CLASSIX_WINDOW_ORDER content mouseDown");
]=]
    "" classix_head_surface_view_text "${classix_head_surface_view_text}")
  if(NOT classix_head_surface_view_text MATCHES "wantsDefaultClipping \\{ return YES; \\}" OR
     NOT classix_head_surface_view_text MATCHES "dirtyRect = NSIntersectionRect" OR
     NOT classix_head_surface_view_text MATCHES "classixImageRegion" OR
     NOT classix_head_surface_view_text MATCHES "preventWindowOrdering")
    message(FATAL_ERROR "Could not enable clipping for Classix window content")
  endif()
  if(NOT classix_head_surface_view_text STREQUAL classix_head_surface_view_original)
    file(WRITE "${classix_head_surface_view}" "${classix_head_surface_view_text}")
  endif()
  classix_replace(
    "IPC_PARAM(createBehind, uint32_t);\n\t[self expectDone];"
    "IPC_PARAM(createBehind, uint32_t);\n\tIPC_PARAM(procID, uint16_t);\n\t[self expectDone];"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace(
    "visible:visible behind:createBehind];"
    "visible:visible behind:createBehind procID:procID];"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "IPC_PARAM\\(procID, uint16_t\\)")
    message(FATAL_ERROR "Could not receive Classix window definition IDs")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(SetWindowDecoration\\)")
    classix_replace( "IPC_INDEX(SetWindowTitle) = @selector(setWindowTitle),"
      "IPC_INDEX(SetWindowTitle) = @selector(setWindowTitle),\n\tIPC_INDEX(SetWindowDecoration) = @selector(setWindowDecoration),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)createWindow\n{\n"
      [=[-(void)setWindowDecoration
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(surfaceId, IOSurfaceID);
	IPC_PARAM(frameBounds, InterfaceLib::Rect);
	[self expectDone];

	IOSurfaceRef surface = surfaceId ? IOSurfaceLookup(surfaceId) : nullptr;
	if (surfaceId && !surface)
		NSLog(@"Classix: could not look up WDEF frame surface %u", surfaceId);
	[windowDelegate setWindowDecoration:key surface:surface bounds:frameBounds];
	if (surface) CFRelease(surface);
	[self sendDone:_cmd];
}

-(void)createWindow
{
]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "NSRect contentRect = [window contentRectForFrameRect:window.frame];"
      "NSRect contentRect = [windowDelegate contentRectOfWindow:window];"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "NSRect frame = window.frame;\n\tframe.origin.x = h;\n\tframe.origin.y = screenBounds.size.height - v - frame.size.height;"
      "NSRect frame = window.frame;\n\tNSRect content = [windowDelegate contentRectOfWindow:window];\n\tframe.origin.x += h - NSMinX(content);\n\tframe.origin.y += screenBounds.size.height - v - NSMaxY(content);"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "NSRect windowBounds = [window.contentView bounds];"
      "NSView* guestContent = [windowDelegate guestContentOfWindow:window];\n\tNSRect windowBounds = guestContent.bounds;"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "[window.contentView addSubview:control];" "[guestContent addSubview:control];"
      classix_head_application_text "${classix_head_application_text}")
  endif()
  file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  # The fetched AppKit sources survive reconfiguration. Normalize the full
  # suffix so existing builds with duplicate procID arguments also recover.
  set(classix_window_selector_end "behind:(uint32_t)behindKey procID:(uint16_t)procID")
  set(classix_window_selector_pattern "behind:\\(uint32_t\\)behindKey( procID:\\(uint16_t\\)procID)*")
  string(REGEX REPLACE
    "${classix_window_selector_pattern}\n"
    "${classix_window_selector_end}\n"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  classix_patch_count(classix_window_selector_count
    "${classix_head_window_delegate_text}" "${classix_window_selector_end}")
  if(NOT classix_window_selector_count EQUAL 1)
    message(FATAL_ERROR
      "Could not normalize the Classix window selector: found ${classix_window_selector_count}")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "ClassixWindowStyle.h")
    classix_replace(
      "#include \"CommonDefinitions.h\""
      "#include \"CommonDefinitions.h\"\n#include \"ClassixWindowStyle.h\"\n#include <cstdio>\n#include <cstdlib>"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      "@implementation CXILWindowDelegate"
      [=[@interface CXILClassicWindow : NSWindow
@end
@implementation CXILClassicWindow
-(BOOL)canBecomeKeyWindow { return YES; }
-(BOOL)canBecomeMainWindow { return YES; }
@end

@implementation CXILWindowDelegate]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      "-(void)createWindow:(uint32_t)key withRect:(NSRect)rect surface:(IOSurfaceRef)surface title:(NSString *)title visible:(BOOL)visible behind:(uint32_t)behindKey procID:(uint16_t)procID\n{\n\tNSUInteger windowStyle = NSTitledWindowMask | NSMiniaturizableWindowMask;\n\tNSWindow* window = [[NSWindow alloc] initWithContentRect:rect styleMask:windowStyle backing:NSBackingStoreBuffered defer:NO];"
      [=[-(void)createWindow:(uint32_t)key withRect:(NSRect)rect surface:(IOSurfaceRef)surface title:(NSString *)title visible:(BOOL)visible behind:(uint32_t)behindKey procID:(uint16_t)procID
{
	ClassixWindowStyle classicStyle = classix_window_style(procID);
	if (classicStyle == ClassixWindowStyle::Unsupported)
		NSLog(@"Classix: unsupported window definition ID %u; using titled window", procID);
	if (std::getenv("COCAINE_CLASSIX_TRACE_DRAWING") != nullptr)
		std::fprintf(stderr, "CLASSIX_WINDOW_STYLE key=0x%08x proc=%u style=%s\n",
			key, procID, classicStyle == ClassixWindowStyle::Untitled ? "untitled" : "titled");
	NSUInteger windowStyle = classicStyle == ClassixWindowStyle::Untitled
		? NSBorderlessWindowMask : NSTitledWindowMask | NSMiniaturizableWindowMask;
	NSWindow* window = [[CXILClassicWindow alloc] initWithContentRect:rect styleMask:windowStyle backing:NSBackingStoreBuffered defer:NO];]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  string(FIND "${classix_head_window_delegate_text}" "${classix_window_selector_end}\n"
    classix_window_selector_implementation)
  if(classix_window_selector_implementation EQUAL -1 OR
     NOT classix_head_window_delegate_text MATCHES "classix_window_style\\(procID\\)")
    message(FATAL_ERROR "Could not apply Classix window styles")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "classixProcID")
    classix_replace(
      "@interface CXILClassicWindow : NSWindow\n@end"
      "@interface CXILClassicWindow : NSWindow\n@property(nonatomic) uint16_t classixProcID;\n@end"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      "NSWindow* window = [[CXILClassicWindow alloc] initWithContentRect:rect styleMask:windowStyle backing:NSBackingStoreBuffered defer:NO];\n\twindow.title = title;"
      "NSWindow* window = [[CXILClassicWindow alloc] initWithContentRect:rect styleMask:windowStyle backing:NSBackingStoreBuffered defer:NO];\n\t((CXILClassicWindow*)window).classixProcID = procID;\n\twindow.title = title;"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      [=[			*partCode = NSPointInRect(point, viewFrame)
				? static_cast<int16_t>(InterfaceLib::WindowPartCode::inContent)
				: static_cast<int16_t>(InterfaceLib::WindowPartCode::inDrag);]=]
      [=[			if ([window isKindOfClass:CXILClassicWindow.class] &&
					ClassixStandardGrowHit(((CXILClassicWindow*)window).classixProcID, viewFrame, point))
				*partCode = static_cast<int16_t>(InterfaceLib::WindowPartCode::inGrow);
			else
				*partCode = NSPointInRect(point, viewFrame)
					? static_cast<int16_t>(InterfaceLib::WindowPartCode::inContent)
					: static_cast<int16_t>(InterfaceLib::WindowPartCode::inDrag);]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(classix_head_window_delegate_text MATCHES "classix_window_has_grow_box\\(\\(\\(CXILClassicWindow")
    classix_replace(
      "classix_window_has_grow_box(((CXILClassicWindow*)window).classixProcID) &&\n\t\t\t\t\tNSPointInRect(point, ClassixStandardGrowBox(viewFrame))"
      "ClassixStandardGrowHit(((CXILClassicWindow*)window).classixProcID, viewFrame, point)"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "setGrowOutline:")
    classix_replace(
      "\tNSWindow* menuGate;"
      "\tNSWindow* menuGate;\n\tNSWindow* growOutline;"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      "-(id<CXILEventHandler>)startDragWindow:"
      [=[-(void)setGrowOutline:(uint32_t)key width:(int16_t)width height:(int16_t)height visible:(BOOL)visible
{
	if (!visible || width <= 0 || height <= 0) {
		[growOutline orderOut:nil];
		growOutline = nil;
		return;
	}
	NSWindow* window = [self windowForKey:key];
	NSAssert(window, @"SetGrowOutline got an unknown window key");
	if (!growOutline) {
		growOutline = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1, 1)
			styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
		growOutline.releasedWhenClosed = NO;
		growOutline.opaque = NO;
		growOutline.backgroundColor = NSColor.clearColor;
		growOutline.hasShadow = NO;
		growOutline.ignoresMouseEvents = YES;
		growOutline.contentView = [[CXILGrowOutlineView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1)];
	}
	growOutline.level = window.level;
	const NSRect frame = ClassixGrowOutlineFrame(window.frame, ClassixContentRect(window),
		NSMakeSize(width, height));
	[growOutline setFrame:frame display:YES];
	[growOutline.contentView setNeedsDisplay:YES];
	if (!growOutline.isVisible)
		[growOutline orderWindow:NSWindowAbove relativeTo:window.windowNumber];
}

-(id<CXILEventHandler>)startDragWindow:]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "resizeWindow:")
    classix_replace(
      "-(void)createDialog:(uint32_t)key withRect:(NSRect)rect title:(NSString *)title visible:(BOOL)visible\n{"
      [=[-(void)resizeWindow:(uint32_t)key withRect:(NSRect)rect surface:(IOSurfaceRef)surface
{
	NSWindow* window = [self windowForKey:key];
	NSAssert(window != nil, @"ResizeWindow got an unknown window key");
	[window setContentSize:rect.size];
	CXIOSurfaceView* rootView = [[CXIOSurfaceView alloc] initWithFrame:window.contentView.frame surface:surface surfaceBounds:rect];
	window.contentView = rootView;
}

-(void)createDialog:(uint32_t)key withRect:(NSRect)rect title:(NSString *)title visible:(BOOL)visible
{]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
      if(NOT classix_head_window_delegate_text MATCHES "keys.count == 0")
        classix_replace(
          "-(uint32_t)keyOfWindow:(NSWindow *)window\n{\n\treturn [[windows allKeysForObject:window][0] unsignedIntValue];\n}"
          [=[-(uint32_t)keyOfWindow:(NSWindow *)window
{
	NSArray* keys = [windows allKeysForObject:window];
	if (keys.count == 0)
		return 0;
	return [keys[0] unsignedIntValue];
}]=]
          classix_head_window_delegate_text "${classix_head_window_delegate_text}")
      endif()
  if(NOT classix_head_window_delegate_text MATCHES "orderedWindows")
    classix_replace(
      [=[-(uint32_t)keyOfFrontWindow
{
	uint32_t windowKey = 0;
	NSInteger bestLevel = NSIntegerMin;
	for (NSNumber* key : windows)
	{
		NSWindow* window = windows[key];
		NSInteger level = window.level;
		if (level > bestLevel)
		{
			CFNumberGetValue((CFNumberRef)key, kCFNumberSInt32Type, &windowKey);
			bestLevel = level;
		}
	}
	return windowKey;
}]=]
      [=[-(uint32_t)keyOfFrontWindow
{
	for (NSWindow* window in [NSApp orderedWindows])
	{
		uint32_t key = [self keyOfWindow:window];
		if (key != 0)
			return key;
	}
	return 0;
}]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "window.releasedWhenClosed = NO")
    classix_replace(
      [=[-(void)destroyWindow:(uint32_t)windowID
{
	[windows removeObjectForKey:@(windowID)];
}]=]
    [=[-(void)destroyWindow:(uint32_t)windowID
{
	NSWindow* window = [windows objectForKey:@(windowID)];
	if (window == nil)
		return;
	window.releasedWhenClosed = NO;
	[window close];
	[windows removeObjectForKey:@(windowID)];
	[self updateDockPresentation];
}]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  string(FIND "${classix_head_window_delegate_text}"
    "-(void)updateDockPresentation" classix_dock_method_position)
  if(classix_dock_method_position EQUAL -1)
    classix_replace(
      "-(void)destroyWindow:(uint32_t)windowID\n{"
      [=[-(void)updateDockPresentation
{
	NSScreen* screen = NSScreen.mainScreen;
	BOOL shouldHideDock = NO;
	if (screen) {
		const NSRect screenFrame = screen.frame;
		const NSRect visibleFrame = screen.visibleFrame;
		const ClassixDockRect screenBounds{
			NSMinX(screenFrame), NSMinY(screenFrame),
			NSMaxX(screenFrame), NSMaxY(screenFrame)};
		const ClassixDockRect visibleBounds{
			NSMinX(visibleFrame), NSMinY(visibleFrame),
			NSMaxX(visibleFrame), NSMaxY(visibleFrame)};
		const ClassixDockRect dockBounds =
			classix_dock_area(screenBounds, visibleBounds, 80.0);
		for (NSWindow* window in windows.allValues) {
			if (!window.isVisible || window.isMiniaturized)
				continue;
			const NSRect frame = window.frame;
			const ClassixDockRect windowBounds{
				NSMinX(frame), NSMinY(frame), NSMaxX(frame), NSMaxY(frame)};
			if (classix_window_overlaps_dock(windowBounds, dockBounds)) {
				shouldHideDock = YES;
				break;
			}
		}
	}

	NSApplicationPresentationOptions options = NSApp.presentationOptions;
	if (shouldHideDock)
		options |= NSApplicationPresentationHideDock;
	else
		options &= ~NSApplicationPresentationHideDock;
	if (options != NSApp.presentationOptions)
		NSApp.presentationOptions = options;
}

-(void)destroyWindow:(uint32_t)windowID
{]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(classix_head_window_delegate_text MATCHES "NSScreen\\.screens\\.firstObject")
    classix_replace(
        [=[-(void)updateDockPresentation
{
	NSScreen* screen = NSScreen.screens.firstObject;
	BOOL shouldHideDock = NO;
	if (screen) {
		const NSRect screenFrame = screen.frame;
		const NSRect visibleFrame = screen.visibleFrame;
		const double menuBarHeight = NSStatusBar.systemStatusBar.thickness;
		for (NSWindow* window in windows.allValues) {
			if (!window.isVisible || window.isMiniaturized)
				continue;
			const NSRect frame = window.frame;
			const ClassixDockRect windowBounds{
				NSMinX(frame), NSMinY(frame), NSMaxX(frame), NSMaxY(frame)};
			const ClassixDockRect screenBounds{
				NSMinX(screenFrame), NSMinY(screenFrame),
				NSMaxX(screenFrame), NSMaxY(screenFrame)};
			const ClassixDockRect usableBounds{
				NSMinX(visibleFrame), NSMinY(visibleFrame),
				NSMaxX(visibleFrame), NSMaxY(visibleFrame)};
			if (classix_should_hide_dock(windowBounds, screenBounds,
					usableBounds, menuBarHeight)) {
				shouldHideDock = YES;
				break;
			}
		}
	}

	NSApplicationPresentationOptions options = NSApp.presentationOptions;
	if (shouldHideDock)
		options |= NSApplicationPresentationHideDock;
	else
		options &= ~NSApplicationPresentationHideDock;
	if (options != NSApp.presentationOptions)
		NSApp.presentationOptions = options;
}
]=]
    [=[-(void)updateDockPresentation
{
	NSScreen* screen = NSScreen.mainScreen;
	BOOL shouldHideDock = NO;
	if (screen) {
		const NSRect screenFrame = screen.frame;
		const NSRect visibleFrame = screen.visibleFrame;
		const ClassixDockRect screenBounds{
			NSMinX(screenFrame), NSMinY(screenFrame),
			NSMaxX(screenFrame), NSMaxY(screenFrame)};
		const ClassixDockRect visibleBounds{
			NSMinX(visibleFrame), NSMinY(visibleFrame),
			NSMaxX(visibleFrame), NSMaxY(visibleFrame)};
		const ClassixDockRect dockBounds =
			classix_dock_area(screenBounds, visibleBounds, 80.0);
		for (NSWindow* window in windows.allValues) {
			if (!window.isVisible || window.isMiniaturized)
				continue;
			const NSRect frame = window.frame;
			const ClassixDockRect windowBounds{
				NSMinX(frame), NSMinY(frame), NSMaxX(frame), NSMaxY(frame)};
			if (classix_window_overlaps_dock(windowBounds, dockBounds)) {
				shouldHideDock = YES;
				break;
			}
		}
	}

	NSApplicationPresentationOptions options = NSApp.presentationOptions;
	if (shouldHideDock)
		options |= NSApplicationPresentationHideDock;
	else
		options &= ~NSApplicationPresentationHideDock;
	if (options != NSApp.presentationOptions)
		NSApp.presentationOptions = options;
}
]=]
        classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  string(FIND "${classix_head_window_delegate_text}"
    "classix_window_overlaps_dock" classix_main_screen_dock)
  if(classix_main_screen_dock EQUAL -1)
    classix_replace(
      [=[-(void)updateDockPresentation
{
	BOOL shouldHideDock = NO;
	for (NSWindow* window in windows.allValues) {
		if (!window.isVisible || window.isMiniaturized)
			continue;
		shouldHideDock = YES;
		break;
	}

	NSApplicationPresentationOptions options = NSApp.presentationOptions;
	if (shouldHideDock)
		options |= NSApplicationPresentationHideDock;
	else
		options &= ~NSApplicationPresentationHideDock;
	if (options != NSApp.presentationOptions)
		NSApp.presentationOptions = options;
}
]=]
    [=[-(void)updateDockPresentation
{
	NSScreen* screen = NSScreen.mainScreen;
	BOOL shouldHideDock = NO;
	if (screen) {
		const NSRect screenFrame = screen.frame;
		const NSRect visibleFrame = screen.visibleFrame;
		const ClassixDockRect screenBounds{
			NSMinX(screenFrame), NSMinY(screenFrame),
			NSMaxX(screenFrame), NSMaxY(screenFrame)};
		const ClassixDockRect visibleBounds{
			NSMinX(visibleFrame), NSMinY(visibleFrame),
			NSMaxX(visibleFrame), NSMaxY(visibleFrame)};
		const ClassixDockRect dockBounds =
			classix_dock_area(screenBounds, visibleBounds, 80.0);
		for (NSWindow* window in windows.allValues) {
			if (!window.isVisible || window.isMiniaturized)
				continue;
			const NSRect frame = window.frame;
			const ClassixDockRect windowBounds{
				NSMinX(frame), NSMinY(frame), NSMaxX(frame), NSMaxY(frame)};
			if (classix_window_overlaps_dock(windowBounds, dockBounds)) {
				shouldHideDock = YES;
				break;
			}
		}
	}

	NSApplicationPresentationOptions options = NSApp.presentationOptions;
	if (shouldHideDock)
		options |= NSApplicationPresentationHideDock;
	else
		options &= ~NSApplicationPresentationHideDock;
	if (options != NSApp.presentationOptions)
		NSApp.presentationOptions = options;
}
]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  string(FIND "${classix_head_window_delegate_text}"
    "removeObjectForKey:@(windowID)];\n\t[self updateDockPresentation];"
    classix_destroy_dock_update)
  if(classix_destroy_dock_update EQUAL -1)
    classix_replace(
      "\t[windows removeObjectForKey:@(windowID)];"
      "\t[windows removeObjectForKey:@(windowID)];\n\t[self updateDockPresentation];"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "releasedWhenClosed = NO")
    classix_replace(
      "\t[window close];"
      "\twindow.releasedWhenClosed = NO;\n\t[window close];"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "ClassixWindowFrame.h")
    classix_prepend_once(classix_head_window_delegate_text "${classix_head_window_delegate_text}" "#include \"ClassixWindowFrame.h\"\n")
    classix_replace(
      "-(BOOL)canBecomeMainWindow { return YES; }\n@end"
      [=[-(BOOL)canBecomeMainWindow { return YES; }
-(void)setTitle:(NSString*)title
{
	[super setTitle:title];
	[ClassixFrameView(self) setNeedsDisplay:YES];
}
-(void)becomeKeyWindow
{
	[super becomeKeyWindow];
	[ClassixFrameView(self) setNeedsDisplay:YES];
}
-(void)resignKeyWindow
{
	[super resignKeyWindow];
	[ClassixFrameView(self) setNeedsDisplay:YES];
}
@end]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      "NSUInteger windowStyle = classicStyle == ClassixWindowStyle::Untitled"
      "NSUInteger windowStyle = classicStyle != ClassixWindowStyle::Unsupported"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      "unsupported window definition ID %u; using titled window"
      "nonstandard window definition ID %u; starting with native frame"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      "window.contentView = rootView;\n}\n\n-(void)resizeWindow:"
      [=[if (classicStyle == ClassixWindowStyle::Titled)
		ClassixInstallFrame(window, rect, rootView, NSEdgeInsetsMake(19, 1, 1, 1), nil);
	else
		window.contentView = rootView;
}

-(void)resizeWindow:]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace(
      [=[	[window setContentSize:rect.size];
	CXIOSurfaceView* rootView = [[CXIOSurfaceView alloc] initWithFrame:window.contentView.frame surface:surface surfaceBounds:rect];
	window.contentView = rootView;]=]
      [=[	CXILFrameView* frame = ClassixFrameView(window);
	if (frame) {
		NSRect content = ClassixContentRect(window);
		content.origin.y = NSMaxY(content) - NSHeight(rect);
		content.size = rect.size;
		CXIOSurfaceView* rootView = [[CXIOSurfaceView alloc]
			initWithFrame:NSMakeRect(0, 0, NSWidth(rect), NSHeight(rect))
			surface:surface surfaceBounds:rect];
		ClassixInstallFrame(window, content, rootView, frame.insets, frame.guestFrame);
	} else {
		[window setContentSize:rect.size];
		CXIOSurfaceView* rootView = [[CXIOSurfaceView alloc]
			initWithFrame:window.contentView.frame surface:surface surfaceBounds:rect];
		window.contentView = rootView;
	}]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace( "-(void)createDialog:(uint32_t)key"
      [=[-(NSRect)contentRectOfWindow:(NSWindow*)window
{
	return ClassixContentRect(window);
}

-(NSView*)guestContentOfWindow:(NSWindow*)window
{
	return ClassixContentView(window);
}

-(void)setWindowDecoration:(uint32_t)key surface:(IOSurfaceRef)surface bounds:(InterfaceLib::Rect)bounds
{
	NSWindow* window = [self windowForKey:key];
	NSAssert(window, @"SetWindowDecoration got an unknown window key");
	NSRect content = ClassixContentRect(window);
	NSView* view = ClassixContentView(window);
	NSBitmapImageRep* bitmap = surface ? ClassixCopyFrameSurface(surface) : nil;
	const CGFloat top = -bounds.top.Get(), left = -bounds.left.Get();
	const CGFloat bottom = bounds.bottom.Get() - NSHeight(content);
	const CGFloat right = bounds.right.Get() - NSWidth(content);
	if (bitmap && top >= 0 && left >= 0 && bottom >= 0 && right >= 0 &&
	    bitmap.pixelsWide == NSWidth(content) + left + right &&
	    bitmap.pixelsHigh == NSHeight(content) + top + bottom) {
		ClassixInstallFrame(window, content, view, NSEdgeInsetsMake(top, left, bottom, right), bitmap);
		if (std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"))
			std::fprintf(stderr, "CLASSIX_WDEF_FRAME key=0x%08x insets=(%.0f,%.0f,%.0f,%.0f)\n",
				key, top, left, bottom, right);
	} else {
		if (surface) NSLog(@"Classix: could not install WDEF frame for window %u", key);
		if (ClassixFrameView(window)) {
			[view removeFromSuperview];
			window.styleMask = NSWindowStyleMaskTitled | NSWindowStyleMaskMiniaturizable;
			window.contentView = view;
			window.opaque = YES;
			window.backgroundColor = NSColor.windowBackgroundColor;
			[window setFrame:[window frameRectForContentRect:content] display:YES];
		}
	}
}

-(void)createDialog:(uint32_t)key]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace( "[[window contentView] setNeedsDisplayInRect:rect];"
      "[ClassixContentView(window) setNeedsDisplayInRect:rect];"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace( "NSRect viewFrame = [window.contentView frame];\n\t\t\tviewFrame.origin = window.frame.origin;"
      "NSRect viewFrame = ClassixContentRect(window);"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "ClassixInstallFrame\\(window, rect, rootView")
    message(FATAL_ERROR "Could not install Classic frames on Classix windows")
  endif()
  classix_replace(
    [=[			if (NSWindow* above = [self windowForID:behindKey])
			{
				[window orderWindow:NSWindowBelow relativeTo:above.orderedIndex];
				[window makeKeyWindow];
			}]=]
    [=[			if (behindKey == 0)
			{
				ClassixOrderWindowBehind(window, nil);
			}
			else if (NSWindow* above = [self windowForID:behindKey])
			{
				ClassixOrderWindowBehind(window, above);
			}]=]
    classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  if(NOT classix_head_window_delegate_text MATCHES "#include \"ClassixWindowOrder.h\"")
    classix_prepend_once(classix_head_window_delegate_text "${classix_head_window_delegate_text}" "#include \"ClassixWindowOrder.h\"\n")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "ClassixOrderWindowBehind\\(window, above\\)" OR
     NOT classix_head_window_delegate_text MATCHES "ClassixOrderWindowBehind\\(window, nil\\)")
    message(FATAL_ERROR "Could not fix Classix initial window ordering")
  endif()
  classix_replace(
    [=[	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace)
		std::fprintf(stderr, "CLASSIX_WINDOW_ORDER create key=0x%08x behind=0x%08x proc=%u visible=%d title=%s\n",
			key, behindKey, procID, visible, title.UTF8String);
]=]
    "" classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  file(WRITE "${classix_head_window_delegate}" "${classix_head_window_delegate_text}")
