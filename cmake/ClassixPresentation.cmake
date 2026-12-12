configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixPresentation.h"
  "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixPresentation.h" COPYONLY)
configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassicPresentationShared.h"
  "${classix_SOURCE_DIR}/InterfaceLibHead/ClassicPresentationShared.h" COPYONLY)
configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassicPresentationGeometry.h"
  "${classix_SOURCE_DIR}/InterfaceLibHead/ClassicPresentationGeometry.h" COPYONLY)
configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixWindowPresentation.h"
  "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixWindowPresentation.h" COPYONLY)

file(READ "${classix_head_window_delegate_header}" text)
if(NOT text MATCHES "classixNoteGuestMenuRequest")
  classix_replace("-(void)updateDockPresentation;"
    "-(void)updateDockPresentation;\n-(void)classixNoteGuestMenuRequest;"
    text "${text}")
endif()
file(WRITE "${classix_head_window_delegate_header}" "${text}")

file(READ "${classix_head_application}" text)
if(NOT text MATCHES "cocaine-classix-fullscreen-backdrop")
  classix_replace(
    "-(void)sendEvent:(NSEvent *)theEvent\n{"
    [=[-(void)sendEvent:(NSEvent *)theEvent
{
	if ([theEvent.window.identifier isEqualToString:@"cocaine-classix-fullscreen-backdrop"] &&
		(theEvent.type == NSEventTypeLeftMouseDown || theEvent.type == NSEventTypeLeftMouseUp ||
		 theEvent.type == NSEventTypeRightMouseDown || theEvent.type == NSEventTypeRightMouseUp ||
		 theEvent.type == NSEventTypeOtherMouseDown || theEvent.type == NSEventTypeOtherMouseUp ||
		 theEvent.type == NSEventTypeLeftMouseDragged || theEvent.type == NSEventTypeRightMouseDragged ||
		 theEvent.type == NSEventTypeOtherMouseDragged || theEvent.type == NSEventTypeMouseMoved)) {
		[super sendEvent:theEvent];
		return;
	}]=]
    text "${text}")
endif()
if(NOT text MATCHES "IPC_INDEX\\(SetDesktopMode\\)")
  classix_replace(
    "IPC_INDEX(SetGrowOutline) = @selector(setGrowOutline),"
    "IPC_INDEX(SetGrowOutline) = @selector(setGrowOutline),\n\tIPC_INDEX(SetDesktopMode) = @selector(setDesktopMode),"
    text "${text}")
  classix_replace(
    "-(void)registerScreenPort\n{"
    [=[-(void)setDesktopMode
{
	IPC_PARAM(width, uint32_t);
	IPC_PARAM(height, uint32_t);
	IPC_PARAM(surfaceId, IOSurfaceID);
	[self expectDone];
	IOSurfaceRef surface = IOSurfaceLookup(surfaceId);
	bool success = surface && width > 0 && width <= 0x3fff / 4 &&
		height > 0 && height <= 0x7fff &&
		IOSurfaceGetWidth(surface) == width && IOSurfaceGetHeight(surface) == height;
	if (success) {
		const NSRect previous = ClassixDesktopBounds();
		ClassixSetDesktopSize(width, height);
		success = [windowDelegate replaceScreenPortsSurface:surface];
		if (success) {
			screenBounds = ClassixDesktopBoundsStorage();
			[windowDelegate updateDockPresentation];
		} else {
			ClassixSetDesktopSize(NSWidth(previous), NSHeight(previous));
		}
	}
	if (surface) CFRelease(surface);
	channel->Write(success);
	[self sendDone:_cmd];
}

-(void)registerScreenPort
{]=]
    text "${text}")
endif()
if(NOT text MATCHES "#include \"ClassixPresentation.h\"")
  classix_prepend_once(text "${text}" "#include \"ClassixPresentation.h\"\n")
endif()
if(NOT text MATCHES "pt = ClassixUnpresentPoint\\(pt\\)")
classix_replace(
  "return [self classicRectToXRect:rect reference:screenBounds];"
  "return ClassixPresentRect([self classicRectToXRect:rect reference:screenBounds]);"
  text "${text}")
classix_replace(
  "return NSMakePoint(x, y);\n}\n\n-(InterfaceLib::Point)xPointToClassicPoint:"
  "return ClassixPresentPoint(NSMakePoint(x, y));\n}\n\n-(InterfaceLib::Point)xPointToClassicPoint:"
  text "${text}")
classix_replace(
  "InterfaceLib::Point outPoint;\n\toutPoint.h = static_cast<int16_t>(pt.x - NSMinX(screenBounds));"
  "pt = ClassixUnpresentPoint(pt);\n\tInterfaceLib::Point outPoint;\n\toutPoint.h = static_cast<int16_t>(pt.x - NSMinX(screenBounds));"
  text "${text}")
classix_replace(
  "frame.origin.x += NSMinX(screenBounds) + h - NSMinX(content);\n\tframe.origin.y += NSMaxY(screenBounds) - v - NSMaxY(content);"
  "const NSPoint target = ClassixPresentPoint(NSMakePoint(NSMinX(screenBounds) + h, NSMaxY(screenBounds) - v));\n\tframe.origin.x += target.x - NSMinX(content);\n\tframe.origin.y += target.y - NSMaxY(content);"
  text "${text}")
classix_replace(
  "result = ClassixShowSaveFile(point, prompt, folder, suggested, labels, screenBounds);"
  "result = ClassixShowSaveFile(point, prompt, folder, suggested, labels, ClassixPresentRect(screenBounds));"
  text "${text}")
classix_replace(
  "result = ClassixShowStandardFile(point, prompt, folder, labels, screenBounds);"
  "result = ClassixShowStandardFile(point, prompt, folder, labels, ClassixPresentRect(screenBounds));"
  text "${text}")
classix_replace(
  "color.blue.Get(), point.h.Get(), point.v.Get(), screenBounds);"
  "color.blue.Get(), point.h.Get(), point.v.Get(), ClassixPresentRect(screenBounds));"
  text "${text}")
endif()
string(REPLACE
  "windowDelegate.classixMenuBarHidden = hidden;\n\t[windowDelegate updateDockPresentation];"
  "windowDelegate.classixMenuBarHidden = hidden;\n\tmenuGate.ignoresMouseEvents = hidden;\n\t[windowDelegate updateDockPresentation];"
  text "${text}")
string(REPLACE "menuGate.ignoresMouseEvents = NO;"
  "menuGate.ignoresMouseEvents = windowDelegate.classixMenuBarHidden;"
  text "${text}")
classix_replace(
  "\tmenuGate.ignoresMouseEvents = hidden;\n\t[windowDelegate updateDockPresentation];"
  "\tmenuGate.ignoresMouseEvents = hidden;\n\t[windowDelegate classixNoteGuestMenuRequest];\n\t[windowDelegate updateDockPresentation];"
  text "${text}")
if(NOT text MATCHES "pt = ClassixUnpresentPoint\\(pt\\)" OR
   NOT text MATCHES "return ClassixPresentRect\\(\\[self classicRectToXRect" OR
   NOT text MATCHES "const NSPoint target = ClassixPresentPoint")
  message(FATAL_ERROR "Could not install Classix presentation coordinate conversions")
endif()
string(REPLACE
  "outPoint.h = static_cast<int16_t>(pt.x - NSMinX(screenBounds));\n\toutPoint.v = static_cast<int16_t>(NSMaxY(screenBounds) - pt.y);"
  "outPoint.h = static_cast<int16_t>(ClassixSnapGuestCoordinate(pt.x - NSMinX(screenBounds), pt.x, ClassixPresentationOffset().x));\n\toutPoint.v = static_cast<int16_t>(ClassixSnapGuestCoordinate(NSMaxY(screenBounds) - pt.y, pt.y, ClassixPresentationOffset().y));"
  text "${text}")
if(NOT text MATCHES "ClassixSnapGuestCoordinate\\(")
  message(FATAL_ERROR "Could not install Classix scaled mouse-coordinate rounding")
endif()
file(WRITE "${classix_head_application}" "${text}")

file(READ "${classix_head_window_delegate}" text)
string(REPLACE "#include \"ClassixWindowPresentation.h\"\n" "" text "${text}")
if(NOT text MATCHES "#include \"ClassixWindowPresentation.h\"")
  classix_replace("#import \"CXILWindowDelegate.h\""
    "#import \"CXILWindowDelegate.h\"\n#include \"ClassixWindowPresentation.h\""
    text "${text}")
endif()
if(NOT text MATCHES "classixUnconstrainedFrame")
  classix_replace(
    "-(BOOL)canBecomeMainWindow { return YES; }\n"
    "-(BOOL)canBecomeMainWindow { return YES; }\n-(NSRect)constrainFrameRect:(NSRect)frameRect toScreen:(NSScreen*)screen\n{\n\tif (objc_getAssociatedObject(NSApp, @selector(classixUnconstrainedFrame)) || !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) return frameRect;\n\treturn [super constrainFrameRect:frameRect toScreen:screen];\n}\n"
    text "${text}")
endif()
string(REPLACE
  "if (objc_getAssociatedObject(NSApp, @selector(classixUnconstrainedFrame))) return frameRect;"
  "if (objc_getAssociatedObject(NSApp, @selector(classixUnconstrainedFrame)) || !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) return frameRect;"
  text "${text}")
if(NOT text MATCHES "CXILClassicDialogWindow")
  classix_replace(
    "@implementation CXILWindowDelegate"
    [=[@interface CXILClassicDialogWindow : NSWindow
@end
@implementation CXILClassicDialogWindow
-(NSRect)constrainFrameRect:(NSRect)frameRect toScreen:(NSScreen*)screen
{
	if (objc_getAssociatedObject(NSApp, @selector(classixUnconstrainedFrame)) || !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) return frameRect;
	return [super constrainFrameRect:frameRect toScreen:screen];
}
@end

@implementation CXILWindowDelegate]=]
    text "${text}")
  classix_replace(
    "NSWindow* window = [[NSWindow alloc] initWithContentRect:rect styleMask:windowStyle backing:NSBackingStoreBuffered defer:NO];"
    "NSWindow* window = [[CXILClassicDialogWindow alloc] initWithContentRect:rect styleMask:windowStyle backing:NSBackingStoreBuffered defer:NO];"
    text "${text}")
endif()
if(NOT text MATCHES "ClassixUpdateWindowPresentation\\(self")
classix_replace(
  "\tClassixInsertListedWindow(self, window, behindKey);\n\t[self updateDockPresentation];\n\tNSView* contentView"
  "\tClassixInsertListedWindow(self, window, behindKey);\n\tobjc_setAssociatedObject(window, @selector(classixPresentationOwner), self, OBJC_ASSOCIATION_ASSIGN);\n\tNSView* contentView"
  text "${text}")
classix_replace(
  "\t\twindow.contentView = rootView;\n}\n\n-(void)resizeWindow:"
  "\t\twindow.contentView = rootView;\n\t[self updateDockPresentation];\n}\n\n-(void)resizeWindow:"
  text "${text}")
classix_replace(
  "\tClassixInsertListedWindow(self, window, 0xffffffff);\n\t[self updateDockPresentation];"
  "\tClassixInsertListedWindow(self, window, 0xffffffff);\n\tobjc_setAssociatedObject(window, @selector(classixPresentationOwner), self, OBJC_ASSOCIATION_ASSIGN);\n\t[self updateDockPresentation];"
  text "${text}")
classix_replace(
  "\tmenuGate = window;\n"
  "\tmenuGate = window;\n\t[NSNotificationCenter.defaultCenter addObserver:self selector:@selector(classixScreenChanged:) name:NSApplicationDidChangeScreenParametersNotification object:nil];\n"
  text "${text}")
classix_replace(
  "-(void)dealloc\n{\n"
  "-(void)dealloc\n{\n\t[NSNotificationCenter.defaultCenter removeObserver:self];\n\tClassixEndWindowPresentation(self);\n"
  text "${text}")
classix_replace(
  "-(void)updateDockPresentation\n{\n"
  "-(void)classixScreenChanged:(NSNotification*)notification\n{\n\t[self updateDockPresentation];\n}\n\n-(void)updateDockPresentation\n{\n\tClassixUpdateWindowPresentation(self, CXILClassicWindow.class, self.classixMenuBarHidden);\n"
  text "${text}")
classix_replace(
  "\telse if (event.type == NSLeftMouseUp)\n\t{\n\t\tfor (CXILEventHandlerRemovedAction"
  "\telse if (event.type == NSLeftMouseUp)\n\t{\n\t\t[objc_getAssociatedObject(draggedWindow, @selector(classixPresentationOwner)) updateDockPresentation];\n\t\tfor (CXILEventHandlerRemovedAction"
  text "${text}")
endif()
classix_replace(
  "\t[NSNotificationCenter.defaultCenter addObserver:self selector:@selector(classixScreenChanged:) name:NSApplicationDidChangeScreenParametersNotification object:nil];"
  "\t[NSNotificationCenter.defaultCenter addObserver:self selector:@selector(classixScreenChanged:) name:NSApplicationDidChangeScreenParametersNotification object:nil];\n\t[NSNotificationCenter.defaultCenter addObserver:self selector:@selector(classixScreenChanged:) name:NSWindowDidMiniaturizeNotification object:nil];\n\t[NSNotificationCenter.defaultCenter addObserver:self selector:@selector(classixScreenChanged:) name:NSWindowDidDeminiaturizeNotification object:nil];"
  text "${text}")
if(NOT text MATCHES "classixActivationChanged:")
  classix_replace(
    "\tmenuGate = window;\n"
    "\tmenuGate = window;\n\tClassixPresentationState(self);\n\t[NSNotificationCenter.defaultCenter addObserver:self selector:@selector(classixActivationChanged:) name:NSApplicationDidResignActiveNotification object:NSApp];\n\t[NSNotificationCenter.defaultCenter addObserver:self selector:@selector(classixActivationChanged:) name:NSApplicationDidBecomeActiveNotification object:NSApp];\n"
    text "${text}")
  classix_replace(
    "-(void)classixScreenChanged:(NSNotification*)notification\n"
    "-(void)classixNoteGuestMenuRequest\n{\n\tClassixNoteGuestMenuRequest(self);\n}\n\n-(void)classixActivationChanged:(NSNotification*)notification\n{\n\tClassixPresentationState(self).suspended = [notification.name isEqualToString:NSApplicationDidResignActiveNotification];\n\t[self updateDockPresentation];\n}\n\n-(void)classixScreenChanged:(NSNotification*)notification\n"
    text "${text}")
endif()
classix_replace(
  "ClassixScreenDirtyForWindow(ClassixContentRect(window), desktop, dirty)"
  "ClassixScreenDirtyForWindow(ClassixUnpresentRect(ClassixContentRect(window)), desktop, dirty)"
  text "${text}")
classix_replace(
  "if (point.y >= menuGate.frame.origin.y)"
  "if (!self.classixMenuBarHidden && point.y >= menuGate.frame.origin.y)"
  text "${text}")
if(NOT text MATCHES "classixUpdatingPresentation")
  classix_replace("\tNSWindow* menuGate;"
    "\tNSWindow* menuGate;\n\tBOOL classixUpdatingPresentation;\n\tBOOL classixNeedsPresentation;"
    text "${text}")
  classix_replace(
    "-(void)updateDockPresentation\n{\n\tClassixUpdateWindowPresentation"
    "-(void)updateDockPresentation\n{\n\tif (classixUpdatingPresentation) {\n\t\tclassixNeedsPresentation = YES;\n\t\treturn;\n\t}\n\tclassixUpdatingPresentation = YES;\n\t@try {\n\tClassixUpdateWindowPresentation"
    text "${text}")
  classix_replace(
    "\tif (options != NSApp.presentationOptions)\n\t\tNSApp.presentationOptions = options;\n}\n\n-(void)destroyWindow:"
    "\tif (options != NSApp.presentationOptions)\n\t\tNSApp.presentationOptions = options;\n\t} @finally {\n\t\tclassixUpdatingPresentation = NO;\n\t\tif (classixNeedsPresentation) {\n\t\t\tclassixNeedsPresentation = NO;\n\t\t\t[self updateDockPresentation];\n\t\t}\n\t}\n}\n\n-(void)destroyWindow:"
    text "${text}")
endif()
if(NOT text MATCHES "classixMenuBarHidden, shouldHideDock")
string(REPLACE
  "\tClassixUpdateWindowPresentation(self, CXILClassicWindow.class, self.classixMenuBarHidden);\n"
  "" text "${text}")
string(REPLACE
  "\tif (options != NSApp.presentationOptions)\n\t\tNSApp.presentationOptions = options;"
  "\tClassixSetPresentationOptions(self, options);"
  text "${text}")
classix_replace(
  "\tClassixSetPresentationOptions(self, options);\n\t} @finally"
  "\tClassixSetPresentationOptions(self, options);\n\tClassixUpdateWindowPresentation(self, CXILClassicWindow.class, self.classixMenuBarHidden);\n\t} @finally"
  text "${text}")
classix_replace(
  [=[	NSApplicationPresentationOptions options = NSApp.presentationOptions;
	options &= ~(NSApplicationPresentationHideMenuBar | NSApplicationPresentationAutoHideMenuBar |
		NSApplicationPresentationHideDock | NSApplicationPresentationAutoHideDock);
	if (self.classixMenuBarHidden) {
		options |= NSApplicationPresentationHideMenuBar | NSApplicationPresentationHideDock;
	} else if (shouldHideDock) {
		options |= NSApplicationPresentationHideDock;
	}
	ClassixSetPresentationOptions(self, options);
	ClassixUpdateWindowPresentation(self, CXILClassicWindow.class, self.classixMenuBarHidden);]=]
  "\tClassixUpdateWindowPresentation(self, CXILClassicWindow.class, self.classixMenuBarHidden, shouldHideDock);"
  text "${text}")
endif()
string(REPLACE
  "ClassixStandardGrowHit(((CXILClassicWindow*)window).classixProcID, viewFrame, point)"
  "ClassixPresentedGrowHit(((CXILClassicWindow*)window).classixProcID, viewFrame, point)"
  text "${text}")
string(REPLACE
  "ClassixGrowOutlineFrame(window.frame, ClassixContentRect(window),"
  "ClassixPresentedGrowOutline(window.frame, ClassixContentRect(window),"
  text "${text}")
string(REPLACE
  "const CGFloat bottom = bounds.bottom.Get() - NSHeight(content);\n\tconst CGFloat right = bounds.right.Get() - NSWidth(content);"
  "const CGFloat bottom = bounds.bottom.Get() - NSHeight(content) / ClassixPresentationScale();\n\tconst CGFloat right = bounds.right.Get() - NSWidth(content) / ClassixPresentationScale();"
  text "${text}")
string(REPLACE
  "bitmap.pixelsWide == NSWidth(content) + left + right &&\n\t    bitmap.pixelsHigh == NSHeight(content) + top + bottom"
  "bitmap.pixelsWide == NSWidth(content) / ClassixPresentationScale() + left + right &&\n\t    bitmap.pixelsHigh == NSHeight(content) / ClassixPresentationScale() + top + bottom"
  text "${text}")
string(REPLACE
  "\t\twindow.contentView = rootView;\n\t[self updateDockPresentation];"
  "\t\twindow.contentView = rootView;\n\t[rootView setBoundsSize:NSMakeSize(IOSurfaceGetWidth(surface), IOSurfaceGetHeight(surface))];\n\t[self updateDockPresentation];"
  text "${text}")
string(REPLACE
  "\t\twindow.contentView = rootView;\n\t}\n}\n\n-(NSRect)contentRectOfWindow:"
  "\t\twindow.contentView = rootView;\n\t}\n\t[ClassixContentView(window) setBoundsSize:NSMakeSize(IOSurfaceGetWidth(surface), IOSurfaceGetHeight(surface))];\n}\n\n-(NSRect)contentRectOfWindow:"
  text "${text}")
string(REPLACE
  "NSWindow* window = [[CXILClassicDialogWindow alloc] initWithContentRect:rect styleMask:windowStyle backing:NSBackingStoreBuffered defer:NO];\n\twindow.title = title;"
  "NSWindow* window = [[CXILClassicDialogWindow alloc] initWithContentRect:rect styleMask:windowStyle backing:NSBackingStoreBuffered defer:NO];\n\t[window.contentView setBoundsSize:NSMakeSize(NSWidth(rect) / ClassixPresentationScale(), NSHeight(rect) / ClassixPresentationScale())];\n\twindow.title = title;"
  text "${text}")
if(NOT text MATCHES "const NSSize guestViewSize = view.bounds.size;")
  string(REPLACE
    "\t\t\t[view removeFromSuperview];\n\t\t\twindow.styleMask = NSWindowStyleMaskTitled"
    "\t\t\tconst NSSize guestViewSize = view.bounds.size;\n\t\t\t[view removeFromSuperview];\n\t\t\twindow.styleMask = NSWindowStyleMaskTitled"
    text "${text}")
  string(REPLACE
    "\t\t\t[window setFrame:[window frameRectForContentRect:content] display:YES];"
    "\t\t\t[window setFrame:[window frameRectForContentRect:content] display:YES];\n\t\t\t[view setBoundsSize:guestViewSize];"
    text "${text}")
endif()
if(NOT text MATCHES "ClassixPresentationScale\\(\\) != 1")
  string(REPLACE
    "|| !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) return frameRect;"
    "|| ClassixPresentationScale() != 1 || !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) return frameRect;"
    text "${text}")
endif()
if(NOT text MATCHES "ClassixPresentedGrowHit\\(" OR
   NOT text MATCHES "ClassixPresentedGrowOutline\\(" OR
   NOT text MATCHES "bounds.bottom.Get\\(\\) - NSHeight\\(content\\) / ClassixPresentationScale\\(\\)" OR
   NOT text MATCHES "\\[ClassixContentView\\(window\\) setBoundsSize:NSMakeSize\\(IOSurfaceGetWidth\\(surface\\)" OR
   NOT text MATCHES "setBoundsSize:NSMakeSize\\(NSWidth\\(rect\\) / ClassixPresentationScale\\(\\)")
  message(FATAL_ERROR "Could not install Classix scaled window geometry")
endif()
if(NOT text MATCHES "ClassixUpdateWindowPresentation\\(self" OR
   NOT text MATCHES "ClassixScreenDirtyForWindow\\(ClassixUnpresentRect" OR
   NOT text MATCHES "classixScreenChanged:" OR
   NOT text MATCHES "classixPresentationOwner")
  message(FATAL_ERROR "Could not install Classix fullscreen transitions")
endif()
file(WRITE "${classix_head_window_delegate}" "${text}")
