#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <objc/runtime.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#import "CXILApplication.h"
#import "CXILWindowDelegate.h"
#import "ClassixDesktop.h"
#import "ClassixPresentation.h"
#include "ClassixWindowList.h"
#include "CommonDefinitions.h"

uint8_t ClassixKeyCharacter(NSEvent* event);

static NSInteger testHitWindowNumber;
static NSRect testScreenFrame;
static NSInteger testWindowNumberAtPoint(id, SEL, NSPoint, NSInteger)
{
	return testHitWindowNumber;
}

static NSRect testMovedScreenFrame(id, SEL)
{
	return testScreenFrame;
}

static BOOL testApplicationInactive(id, SEL)
{
	return NO;
}

@interface CXILApplication (PublicationTest)
-(void)initializeWindowDelegate;
-(void)createControl;
-(void)getKeyMap;
-(void)receiveNotification:(NSNotification*)notification;
-(InterfaceLib::Point)xPointToClassicPoint:(NSPoint)point;
-(void)pickMenuItem:(NSMenuItem*)item;
-(void)peekNextEvent;
-(void)discardNextEvent;
-(void)menuSelect;
-(void)checkMenuItem;
-(void)setMenuBarHidden;
-(void)moveWindow;
-(void)setDesktopMode;
@end

@interface TestTrackingMenu : NSMenu
@property(nonatomic) int cancellations;
@end

@implementation TestTrackingMenu
-(void)cancelTracking
{
	++self.cancellations;
	[super cancelTracking];
}
@end

int main(int argc, char** argv)
{
	if (argc == 1) {
		int input[2], output[2];
		if (pipe(input) != 0 || pipe(output) != 0)
			return 1;
		char readFD[16], writeFD[16], inputFD[16], outputFD[16];
		std::snprintf(readFD, sizeof readFD, "%d", input[0]);
		std::snprintf(writeFD, sizeof writeFD, "%d", output[1]);
		std::snprintf(inputFD, sizeof inputFD, "%d", input[1]);
		std::snprintf(outputFD, sizeof outputFD, "%d", output[0]);
		if (setenv("CLASSIX_TEST_OUTPUT_FD", outputFD, 1) != 0) return 17;
		execl(argv[0], argv[0], readFD, writeFD, inputFD, nullptr);
		return 2;
	}
	if (argc != 4)
		return 2;
	IOSurfaceRef surface = nullptr;
	IOSurfaceRef fullSurface = nullptr;
	@autoreleasepool {
		CXILApplication* app = [CXILApplication sharedApplication];
		[app initializeWindowDelegate];
		[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidBecomeActiveNotification object:app];
		const NSRect desktop = ClassixDesktopBounds();
		const CGFloat x = NSMidX(desktop), top = NSMaxY(desktop);
		if ([app xPointToClassicPoint:NSMakePoint(x, top + 1)].v.Get() != -1 ||
				[app xPointToClassicPoint:NSMakePoint(x, top)].v.Get() != 0 ||
				[app xPointToClassicPoint:NSMakePoint(x, top - 1)].v.Get() != 1 ||
				[app xPointToClassicPoint:NSMakePoint(x, top + 2)].v.Get() != -2)
			return 28;
		auto keyEvent = [](NSEventType type, unsigned short code, NSString* characters) {
			return [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0
				timestamp:0 windowNumber:0 context:nil characters:characters
				charactersIgnoringModifiers:characters isARepeat:NO keyCode:code];
		};
		for (NSEventType type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
			for (auto mapping : {std::pair<unsigned short, uint8_t>{123, 0x1c},
					{124, 0x1d}, {125, 0x1f}, {126, 0x1e}}) {
				NSEvent* event = keyEvent(type, mapping.first, @"\uf700");
				if (!event || ClassixKeyCharacter(event) != mapping.second) return 15;
				[app handleEvent:event];
			}
			NSEvent* unicode = keyEvent(type, 0, @"\U0001f680");
			NSEvent* macRoman = keyEvent(type, 14, @"\u00e9");
			if (!unicode || !macRoman || ClassixKeyCharacter(unicode) != 0 ||
					ClassixKeyCharacter(macRoman) != 0x8e ||
					ClassixKeyCharacter(keyEvent(type, 51, @"")) != 0x08 ||
					ClassixKeyCharacter(keyEvent(type, 117, @"")) != 0x7f)
				return 16;
			[app handleEvent:unicode];
		}
		auto readKeyMap = [&](uint8_t (&keys)[16]) {
			char done[4];
			if (write(atoi(argv[3]), "DONE", 4) != 4) return false;
			[app getKeyMap];
			const int outputFD = atoi(getenv("CLASSIX_TEST_OUTPUT_FD"));
			return read(outputFD, keys, sizeof keys) == sizeof keys &&
				read(outputFD, done, sizeof done) == sizeof done &&
				std::memcmp(done, "DONE", 4) == 0;
		};
		uint8_t keys[16]{};
		[app sendEvent:keyEvent(NSEventTypeKeyDown, 0, @"a")];
		[app sendEvent:keyEvent(NSEventTypeKeyDown, 7, @"x")];
		[app sendEvent:keyEvent(NSEventTypeKeyDown, 126, @"\uf700")];
		if (!readKeyMap(keys) || keys[0] != 0x81 || keys[15] != 0x40) return 18;
		[app sendEvent:keyEvent(NSEventTypeKeyUp, 7, @"x")];
		if (!readKeyMap(keys) || keys[0] != 1 || keys[15] != 0x40) return 19;
		auto shiftEvent = [](unsigned short code, NSEventModifierFlags flags) {
			return [NSEvent keyEventWithType:NSEventTypeFlagsChanged location:NSZeroPoint
				modifierFlags:flags timestamp:0 windowNumber:0 context:nil characters:@""
				charactersIgnoringModifiers:@"" isARepeat:NO keyCode:code];
		};
		[app sendEvent:shiftEvent(56, NSEventModifierFlagShift)];
		[app sendEvent:shiftEvent(60, NSEventModifierFlagShift)];
		if (!readKeyMap(keys) || keys[7] != 0x11) return 22;
		[app sendEvent:shiftEvent(56, NSEventModifierFlagShift)];
		if (!readKeyMap(keys) || keys[7] != 0x10) return 23;
		[app sendEvent:shiftEvent(60, 0)];
		if (!readKeyMap(keys) || keys[7] != 0) return 24;
		[app receiveNotification:[NSNotification notificationWithName:
			NSApplicationDidResignActiveNotification object:app]];
		if (!readKeyMap(keys)) return 20;
		for (uint8_t byte : keys) if (byte != 0) return 21;
		TestTrackingMenu* mainMenu = [[TestTrackingMenu alloc] initWithTitle:@""];
		TestTrackingMenu* submenu = [[TestTrackingMenu alloc] initWithTitle:@"File"];
		NSMenuItem* menuItem = [mainMenu addItemWithTitle:@"File" action:nil keyEquivalent:@""];
		menuItem.submenu = submenu;
		app.mainMenu = mainMenu;
		Ivar gateIvar = class_getInstanceVariable([CXILApplication class], "menuGate");
		if (!gateIvar) return 25;
		NSWindow* gate = object_getIvar(app, gateIvar);
		gate.ignoresMouseEvents = YES;
		[app setValue:@YES forKey:@"classixMenuSelectPending"];
		[app receiveNotification:[NSNotification notificationWithName:
			NSApplicationDidResignActiveNotification object:app]];
		uint16_t menuResult[2] = {1, 1};
		char menuDone[4];
		const int menuOutput = atoi(getenv("CLASSIX_TEST_OUTPUT_FD"));
		if (mainMenu.cancellations != 1 || submenu.cancellations != 1 ||
				gate.ignoresMouseEvents ||
				read(menuOutput, menuResult, sizeof menuResult) != sizeof menuResult ||
				read(menuOutput, menuDone, sizeof menuDone) != sizeof menuDone ||
				menuResult[0] != 0 || menuResult[1] != 0 ||
				std::memcmp(menuDone, "DONE", 4) != 0) return 26;
		[app receiveNotification:[NSNotification notificationWithName:
			@"NSMenuDidCompleteInteractionNotification" object:submenu]];
		gate.ignoresMouseEvents = YES;
		[app receiveNotification:[NSNotification notificationWithName:
			NSApplicationDidResignActiveNotification object:app]];
		if (!readKeyMap(keys)) return 27;
		gate.ignoresMouseEvents = NO;
		menuItem.tag = 128;
		NSMenuItem* quit = [submenu addItemWithTitle:@"Quit" action:nil keyEquivalent:@""];
		const int menuInput = atoi(argv[3]);
		const uint16_t menuID = 128, itemIndex = 0;
		for (bool checked : {true, false}) {
			if (write(menuInput, &menuID, sizeof menuID) != sizeof menuID ||
					write(menuInput, &itemIndex, sizeof itemIndex) != sizeof itemIndex ||
					write(menuInput, &checked, sizeof checked) != sizeof checked ||
					write(menuInput, "DONE", 4) != 4) return 35;
			[app checkMenuItem];
			if (read(menuOutput, menuDone, 4) != 4 ||
					std::memcmp(menuDone, "DONE", 4) != 0 ||
					app.mainMenu != mainMenu || [submenu itemAtIndex:0] != quit ||
					quit.state != (checked ? NSControlStateValueOn : NSControlStateValueOff)) {
				std::fprintf(stderr, "Menu check update replaced the menu or lost its state\n");
				return 36;
			}
		}
		[app pickMenuItem:quit];
		const uint16_t mouseDownMask = static_cast<uint16_t>(InterfaceLib::EventMask::mDownMask);
		const uint32_t timeout = 0;
		InterfaceLib::MacRegion region{};
		region.rgnSize = 10;
		if (write(menuInput, &mouseDownMask, sizeof mouseDownMask) != sizeof mouseDownMask ||
				write(menuInput, &timeout, sizeof timeout) != sizeof timeout ||
				write(menuInput, &region, sizeof region) != sizeof region ||
				write(menuInput, "DONE", 4) != 4) return 29;
		[app peekNextEvent];
		InterfaceLib::EventRecord event{};
		if (read(menuOutput, &event, sizeof event) != sizeof event ||
				read(menuOutput, menuDone, 4) != 4 ||
				event.what.Get() != static_cast<uint16_t>(InterfaceLib::EventCode::mouseDown) ||
				event.where.v.Get() != 0 || std::memcmp(menuDone, "DONE", 4) != 0)
			return 30;
		if (write(menuInput, &mouseDownMask, sizeof mouseDownMask) != sizeof mouseDownMask ||
				write(menuInput, "DONE", 4) != 4) return 33;
		[app discardNextEvent];
		if (read(menuOutput, menuDone, 4) != 4 ||
				std::memcmp(menuDone, "DONE", 4) != 0) return 34;
		if (write(menuInput, &event.where, sizeof event.where) != sizeof event.where ||
				write(menuInput, "DONE", 4) != 4) return 31;
		[app menuSelect];
		if (read(menuOutput, menuResult, sizeof menuResult) != sizeof menuResult ||
				read(menuOutput, menuDone, 4) != 4 ||
				menuResult[0] != 128 || menuResult[1] != 0 ||
				std::memcmp(menuDone, "DONE", 4) != 0) return 32;
		Ivar ivar = class_getInstanceVariable([CXILApplication class], "windowDelegate");
		if (!ivar)
			return 3;
		CXILWindowDelegate* delegate = object_getIvar(app, ivar);
		for (CGFloat scale : {0.6, 1.3, 1.5}) {
			ClassixSetPresentationScale(scale);
			ClassixSetPresentationOffset(NSMakePoint(7.25, -3.75));
			for (int h = 0; h <= 100; ++h) {
				const NSPoint guestPoint = NSMakePoint(NSMinX(desktop) + h, NSMaxY(desktop) - h);
				const auto point = [app xPointToClassicPoint:ClassixPresentPoint(guestPoint)];
				if (point.h.Get() != h || point.v.Get() != h) {
					std::fprintf(stderr, "scaled mouse position did not round-trip: %d -> %d,%d at %.2f\n",
						h, point.h.Get(), point.v.Get(), scale);
					return 67;
				}
			}
			const NSPoint fractional = NSMakePoint(NSMinX(desktop) + 10.25,
				NSMaxY(desktop) - 10.75);
			const auto point = [app xPointToClassicPoint:ClassixPresentPoint(fractional)];
			if (point.h.Get() != 10 || point.v.Get() != 10) return 68;
		}
		ClassixSetPresentationScale(1);
		ClassixSetPresentationOffset(NSZeroPoint);
		NSDictionary* properties = @{
			(__bridge NSString*)kIOSurfaceWidth: @32,
			(__bridge NSString*)kIOSurfaceHeight: @32,
			(__bridge NSString*)kIOSurfaceBytesPerElement: @4,
			(__bridge NSString*)kIOSurfaceBytesPerRow: @128,
		};
		surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
		if (!surface)
			return 4;
		{
			const uint32_t originalWidth = NSWidth(desktop), originalHeight = NSHeight(desktop);
			NSDictionary* restoreProperties = @{
				(__bridge NSString*)kIOSurfaceWidth: @(originalWidth),
				(__bridge NSString*)kIOSurfaceHeight: @(originalHeight),
				(__bridge NSString*)kIOSurfaceBytesPerElement: @4,
				(__bridge NSString*)kIOSurfaceBytesPerRow: @(originalWidth * 4),
			};
			IOSurfaceRef restoreSurface = IOSurfaceCreate((__bridge CFDictionaryRef)restoreProperties);
			if (!restoreSurface) return 69;
			if (![delegate registerScreenPort:701 surface:restoreSurface] ||
			    ![delegate registerScreenPort:702 surface:restoreSurface]) return 69;
			Ivar screenPortsIvar = class_getInstanceVariable([CXILWindowDelegate class], "screenPorts");
			if (!screenPortsIvar) return 69;
			NSDictionary* screenPorts = object_getIvar(delegate, screenPortsIvar);
			auto registeredSurface = [&](NSNumber* key) {
				IOSurfaceRef registered = static_cast<IOSurfaceRef>([screenPorts[key] pointerValue]);
				return registered ? IOSurfaceGetID(registered) : IOSurfaceID{0};
			};
			auto setMode = [&](uint32_t width, uint32_t height, IOSurfaceRef modeSurface,
			                   bool expected) {
				const IOSurfaceID id = IOSurfaceGetID(modeSurface);
				if (write(menuInput, &width, sizeof width) != sizeof width ||
				    write(menuInput, &height, sizeof height) != sizeof height ||
				    write(menuInput, &id, sizeof id) != sizeof id ||
				    write(menuInput, "DONE", 4) != 4) return false;
				[app setDesktopMode];
				bool success = false;
				char done[4];
				return read(menuOutput, &success, sizeof success) == sizeof success &&
					read(menuOutput, done, 4) == 4 && success == expected &&
					std::memcmp(done, "DONE", 4) == 0;
			};
			if (!setMode(32, 32, surface, true) ||
			    NSWidth(ClassixDesktopBounds()) != 32 ||
			    NSHeight(ClassixDesktopBounds()) != 32 ||
			    NSMaxY(ClassixDesktopBounds()) != NSMaxY(desktop) ||
			    registeredSurface(@701) != IOSurfaceGetID(surface) ||
			    registeredSurface(@702) != IOSurfaceGetID(surface) ||
			    !setMode(31, 32, surface, false) ||
			    NSWidth(ClassixDesktopBounds()) != 32 ||
			    registeredSurface(@701) != IOSurfaceGetID(surface) ||
			    !setMode(originalWidth, originalHeight, restoreSurface, true) ||
			    registeredSurface(@701) != IOSurfaceGetID(restoreSurface) ||
			    registeredSurface(@702) != IOSurfaceGetID(restoreSurface) ||
			    !NSEqualRects(ClassixDesktopBounds(), desktop)) {
				std::fprintf(stderr, "Classic desktop mode IPC did not switch and restore\n");
				CFRelease(restoreSurface);
				return 70;
			}
			[delegate unregisterScreenPort:701];
			[delegate unregisterScreenPort:702];
			CFRelease(restoreSurface);
		}
		@autoreleasepool {
		Method hitMethod = class_getClassMethod([NSWindow class],
			@selector(windowNumberAtPoint:belowWindowWithWindowNumber:));
		if (!hitMethod) return 35;
		IMP originalHit = method_setImplementation(hitMethod, (IMP)testWindowNumberAtPoint);
		for (uint16_t proc : {uint16_t{0}, uint16_t{8}, uint16_t{4}, uint16_t{12}, uint16_t{2}, uint16_t{2048}}) {
			const uint32_t testKey = 321 + proc;
			[delegate createWindow:testKey
				withRect:NSMakeRect(NSMidX(desktop), NSMidY(desktop), 32, 32)
				surface:surface title:@"" visible:NO behind:0xffffffff procID:proc];
			NSWindow* testWindow = [delegate windowForKey:testKey];
			testHitWindowNumber = testWindow.windowNumber;
			const NSRect content = [delegate contentRectOfWindow:testWindow];
			int16_t part = 0;
			const uint32_t hit = [delegate findWindowUnderPoint:
				NSMakePoint(NSMaxX(content) - 2, NSMinY(content) + 2) area:&part];
			const auto expected = (proc == 0 || proc == 8)
				? InterfaceLib::WindowPartCode::inGrow : InterfaceLib::WindowPartCode::inContent;
			if (hit != testKey || part != static_cast<int16_t>(expected)) {
				std::fprintf(stderr, "window %u grow-box hit returned key=%u part=%d\n", proc, hit, part);
				return 36;
			}
			[delegate destroyWindow:testKey];
		}
		for (uint16_t proc : {uint16_t{0}, uint16_t{4}}) {
			const uint32_t key = 500 + proc;
			const NSRect guest = NSMakeRect(NSMinX(desktop) + 50, NSMinY(desktop) + 50, 32, 32);
			[delegate createWindow:key withRect:guest surface:surface title:@""
				visible:NO behind:0xffffffff procID:proc];
			NSWindow* window = [delegate windowForKey:key];
			NSView* root = window.contentView;
			const NSSize rootSize = root.bounds.size;
			ClassixSetPresentationScale(2);
			ClassixSetPresentationOffset(NSMakePoint(10, -20));
			[window setFrame:ClassixPresentRect(window.frame) display:NO];
			[root setBoundsSize:rootSize];
			[root resizeSubviewsWithOldSize:rootSize];
			testHitWindowNumber = window.windowNumber;
			const NSRect content = [delegate contentRectOfWindow:window];
			int16_t part = 0;
			[delegate findWindowUnderPoint:NSMakePoint(NSMaxX(content) - 20, NSMinY(content) + 4)
				area:&part];
			const auto expected = proc == 0 ? InterfaceLib::WindowPartCode::inGrow
				: InterfaceLib::WindowPartCode::inContent;
			if (part != static_cast<int16_t>(expected)) return 61;
			[delegate resizeWindow:key withRect:ClassixPresentRect(guest) surface:surface];
			if (!NSEqualSizes([delegate guestContentOfWindow:window].bounds.size, NSMakeSize(32, 32))) {
				std::fprintf(stderr, "scaled resize changed guest content bounds\n");
				return 62;
			}
			if (proc == 4) {
				NSDictionary* frameProperties = @{
					(__bridge NSString*)kIOSurfaceWidth: @34,
					(__bridge NSString*)kIOSurfaceHeight: @52,
					(__bridge NSString*)kIOSurfaceBytesPerElement: @4,
					(__bridge NSString*)kIOSurfaceBytesPerRow: @136,
				};
				IOSurfaceRef frameSurface = IOSurfaceCreate((__bridge CFDictionaryRef)frameProperties);
				if (!frameSurface) return 63;
				InterfaceLib::Rect bounds{};
				bounds.top = -19;
				bounds.left = -1;
				bounds.bottom = 33;
				bounds.right = 33;
				[delegate setWindowDecoration:key surface:frameSurface bounds:bounds];
				CFRelease(frameSurface);
				if (![window.contentView isKindOfClass:NSClassFromString(@"CXILFrameView")] ||
				    !NSEqualSizes([delegate guestContentOfWindow:window].bounds.size, NSMakeSize(32, 32))) {
					std::fprintf(stderr, "scaled guest window decoration was not installed\n");
					return 64;
				}
			}
			ClassixSetPresentationScale(1);
			ClassixSetPresentationOffset(NSZeroPoint);
			[delegate destroyWindow:key];
		}
		for (uint16_t proc : {uint16_t{0}, uint16_t{4}}) {
			const uint32_t key = 510 + proc;
			const NSRect guest = NSMakeRect(NSMinX(desktop) + 60, NSMinY(desktop) + 60, 32, 32);
			ClassixSetPresentationScale(2);
			ClassixSetPresentationOffset(NSMakePoint(10, -20));
			[delegate createWindow:key withRect:ClassixPresentRect(guest)
				surface:surface title:@"" visible:NO behind:0xffffffff procID:proc];
			NSWindow* window = [delegate windowForKey:key];
			const NSRect content = [delegate contentRectOfWindow:window];
			if (!NSEqualSizes([delegate guestContentOfWindow:window].bounds.size, guest.size) ||
			    std::abs(NSMinX(content) - NSMinX(guest)) > 1 ||
			    std::abs(NSMinY(content) - NSMinY(guest)) > 1 ||
			    std::abs(NSWidth(content) - NSWidth(guest)) > 1 ||
			    std::abs(NSHeight(content) - NSHeight(guest)) > 1) {
				std::fprintf(stderr, "window created during scaled presentation did not restore\n");
				return 65;
			}
			[delegate destroyWindow:key];
		}
		{
			const NSRect guest = NSMakeRect(NSMinX(desktop) + 60, NSMinY(desktop) + 60, 32, 32);
			ClassixSetPresentationScale(2);
			ClassixSetPresentationOffset(NSMakePoint(10, -20));
			[delegate createDialog:520 withRect:ClassixPresentRect(guest) title:@"" visible:NO];
			NSWindow* dialog = [delegate windowForKey:520];
			const NSRect content = [delegate contentRectOfWindow:dialog];
			if (!NSEqualSizes(dialog.contentView.bounds.size, guest.size) ||
			    std::abs(NSMinX(content) - NSMinX(guest)) > 1 ||
			    std::abs(NSMinY(content) - NSMinY(guest)) > 1 ||
			    std::abs(NSWidth(content) - NSWidth(guest)) > 1 ||
			    std::abs(NSHeight(content) - NSHeight(guest)) > 1) {
				std::fprintf(stderr, "dialog created during scaled presentation did not restore\n");
				return 66;
			}
			[delegate destroyWindow:520];
		}
		method_setImplementation(hitMethod, originalHit);
		}
		{
			auto setMenuHidden = [&](bool hidden) {
				char done[4];
				if (write(menuInput, &hidden, sizeof hidden) != sizeof hidden ||
				    write(menuInput, "DONE", 4) != 4) return false;
				[app setMenuBarHidden];
				return read(menuOutput, done, 4) == 4 &&
					std::memcmp(done, "DONE", 4) == 0 &&
					gate.ignoresMouseEvents == hidden;
			};
			[delegate createDialog:900 withRect:desktop title:@"" visible:YES];
			if (objc_getAssociatedObject(delegate, @selector(classixPresentationPanels))) return 40;
			[delegate destroyWindow:900];
			const int width = NSWidth(desktop), height = NSHeight(desktop);
			NSDictionary* fullProperties = @{
				(__bridge NSString*)kIOSurfaceWidth: @(width),
				(__bridge NSString*)kIOSurfaceHeight: @(height),
				(__bridge NSString*)kIOSurfaceBytesPerElement: @4,
				(__bridge NSString*)kIOSurfaceBytesPerRow: @(width * 4),
			};
			fullSurface = IOSurfaceCreate((__bridge CFDictionaryRef)fullProperties);
			if (!fullSurface) return 41;
			[delegate createWindow:904 withRect:desktop surface:fullSurface title:@"Titled"
				visible:NO behind:0xffffffff procID:0];
			NSWindow* titled = [delegate windowForKey:904];
			if (objc_getAssociatedObject(delegate, @selector(classixPresentationPanels))) return 58;
			const NSApplicationPresentationOptions baseline = NSApplicationPresentationAutoHideDock;
			NSApp.presentationOptions = baseline;
			[titled orderFront:nil];
			[delegate updateDockPresentation];
			if (!NSContainsRect(ClassixUnpresentRect([delegate contentRectOfWindow:titled]), desktop) ||
			    NSContainsRect(desktop, titled.frame) ||
			    ![objc_getAssociatedObject(delegate, @selector(classixPresentationPanels)) count]) {
				std::fprintf(stderr, "covering titled window content=%s desktop=%s\n",
					NSStringFromRect(ClassixUnpresentRect([delegate contentRectOfWindow:titled])).UTF8String,
					NSStringFromRect(desktop).UTF8String);
				return 53;
			}
			if (!(NSApp.presentationOptions & NSApplicationPresentationHideDock) ||
			    (NSApp.presentationOptions & (NSApplicationPresentationAutoHideDock |
			                                  NSApplicationPresentationHideMenuBar))) return 60;
			[delegate destroyWindow:904];
			NSArray<NSPanel*>* disposedPanels = objc_getAssociatedObject(delegate,
				@selector(classixPresentationPanels));
			if (NSApp.presentationOptions != baseline ||
			    !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) {
				std::fprintf(stderr, "disposal options=%lu expected=%lu offset=%s\n",
					(unsigned long)NSApp.presentationOptions, (unsigned long)baseline,
					NSStringFromPoint(ClassixPresentationOffset()).UTF8String);
				return 61;
			}
			for (NSPanel* panel in disposedPanels) if (panel.visible) return 62;
			titled.contentView = nil;
			const NSRect smallRect = NSMakeRect(NSMidX(desktop) - 16, NSMidY(desktop) - 16, 32, 32);
			if (!setMenuHidden(true)) return 74;
			[delegate createWindow:906 withRect:desktop surface:fullSurface title:@""
				visible:YES behind:0xffffffff procID:2];
			[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidResignActiveNotification object:app];
			if (NSApp.presentationOptions != baseline) {
				std::fprintf(stderr, "deactivation did not restore host presentation settings\n");
				return 79;
			}
			[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidBecomeActiveNotification object:app];
			if (!(NSApp.presentationOptions & NSApplicationPresentationHideMenuBar) ||
			    !(NSApp.presentationOptions & NSApplicationPresentationHideDock)) return 80;
			if (!setMenuHidden(false)) return 75;
			[delegate destroyWindow:906];
			if (NSApp.presentationOptions != baseline) {
				std::fprintf(stderr, "fullscreen exit did not restore windowed Dock settings\n");
				return 76;
			}
			[delegate createWindow:907 withRect:desktop surface:fullSurface title:@""
				visible:YES behind:0xffffffff procID:2];
			if (!setMenuHidden(true)) return 77;
			[delegate destroyWindow:907];
			if (!(NSApp.presentationOptions & NSApplicationPresentationHideMenuBar) ||
			    !(NSApp.presentationOptions & NSApplicationPresentationHideDock) ||
			    !setMenuHidden(false) || NSApp.presentationOptions != baseline) {
				std::fprintf(stderr, "windowed menu change did not restore Dock settings\n");
				return 78;
			}
			[delegate createWindow:901 withRect:smallRect surface:surface title:@"" visible:YES
				behind:0xffffffff procID:2];
			NSWindow* small = [delegate windowForKey:901];
			NSApp.presentationOptions = baseline;
			[delegate createWindow:902 withRect:desktop surface:fullSurface title:@"" visible:YES
				behind:0 procID:2];
			NSWindow* full = [delegate windowForKey:902];
			NSArray* list = [ClassixWindowList(delegate) copy];
			if (![objc_getAssociatedObject(delegate, @selector(classixPresentationPanels)) count] ||
			    !NSEqualRects(ClassixUnpresentRect(full.frame), desktop) ||
			    !NSEqualRects(ClassixUnpresentRect(small.frame), smallRect)) return 42;
			if (!setMenuHidden(true)) return 54;
			NSPoint offset;
			NSRect fitted;
			CGFloat scale;
			if (!ClassixPresentationFit(desktop, NSScreen.screens.firstObject.frame,
					ClassixHostMenuHeight(), true, &scale, &offset, &fitted) || scale != 1 ||
			    !NSEqualPoints(ClassixPresentationOffset(), offset) ||
			    !NSEqualRects(ClassixUnpresentRect(full.frame), desktop) ||
			    !NSEqualRects(ClassixUnpresentRect(small.frame), smallRect) ||
			    ![ClassixWindowList(delegate) isEqualToArray:list] ||
			    [NSApp.orderedWindows indexOfObjectIdenticalTo:small] >=
			        [NSApp.orderedWindows indexOfObjectIdenticalTo:full]) {
				std::fprintf(stderr, "presentation offset=%s expected=%s full=%s expected=%s small=%s expected=%s stack=%d\n",
					NSStringFromPoint(ClassixPresentationOffset()).UTF8String, NSStringFromPoint(offset).UTF8String,
					NSStringFromRect(ClassixUnpresentRect(full.frame)).UTF8String, NSStringFromRect(desktop).UTF8String,
					NSStringFromRect(ClassixUnpresentRect(small.frame)).UTF8String, NSStringFromRect(smallRect).UTF8String,
					[ClassixWindowList(delegate) isEqualToArray:list]);
				return 43;
			}
			NSArray<NSPanel*>* panels = objc_getAssociatedObject(delegate,
				@selector(classixPresentationPanels));
			const NSRect physical = NSScreen.screens.firstObject.frame;
			if (panels.count != 5 || !panels[0].visible ||
			    panels[0].ignoresMouseEvents || panels[1].ignoresMouseEvents ||
			    panels[0].canBecomeKeyWindow || panels[1].canBecomeKeyWindow ||
			    !NSEqualRects(panels[0].frame, physical) ||
			    (NSMinY(fitted) > NSMinY(physical) &&
			     (!panels[1].visible || NSMaxY(panels[1].frame) != NSMinY(fitted))) ||
			    (NSMaxY(fitted) < NSMaxY(physical) &&
			     (!panels[2].visible || NSMinY(panels[2].frame) != NSMaxY(fitted))))
			{
				std::fprintf(stderr, "bars active=%d backdrop=%d bottom=%s/%d top=%s/%d fit=%s screen=%s\n",
					app.active, panels[0].visible, NSStringFromRect(panels[1].frame).UTF8String,
					panels[1].visible, NSStringFromRect(panels[2].frame).UTF8String,
					panels[2].visible, NSStringFromRect(fitted).UTF8String, NSStringFromRect(physical).UTF8String);
				return 59;
			}
			for (NSPanel* panel in panels)
				if (panel.ignoresMouseEvents || panel.canBecomeKeyWindow ||
				    panel.canBecomeMainWindow) return 83;
			const uint16_t mouseMask = static_cast<uint16_t>(InterfaceLib::EventMask::mDownMask) |
				static_cast<uint16_t>(InterfaceLib::EventMask::mUpMask);
			auto peekMouse = [&]() {
				if (write(menuInput, &mouseMask, sizeof mouseMask) != sizeof mouseMask ||
				    write(menuInput, &timeout, sizeof timeout) != sizeof timeout ||
				    write(menuInput, &region, sizeof region) != sizeof region ||
				    write(menuInput, "DONE", 4) != 4) return -1;
				[app peekNextEvent];
				InterfaceLib::EventRecord mouse{};
				char done[4];
				if (read(menuOutput, &mouse, sizeof mouse) != sizeof mouse ||
				    read(menuOutput, done, 4) != 4 || std::memcmp(done, "DONE", 4)) return -1;
				return static_cast<int>(mouse.what.Get());
			};
			for (int i = 0; i < 32; ++i) {
				const int what = peekMouse();
				if (what < 0) return 81;
				if (!what) break;
				if (i == 31 || write(menuInput, &mouseMask, sizeof mouseMask) != sizeof mouseMask ||
				    write(menuInput, "DONE", 4) != 4) return 81;
				[app discardNextEvent];
				char done[4];
				if (read(menuOutput, done, 4) != 4 || std::memcmp(done, "DONE", 4)) return 81;
			}
			NSWindow* keyBeforeBackdrop = NSApp.keyWindow;
			for (NSEventType type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp,
			                         NSEventTypeRightMouseDown, NSEventTypeRightMouseUp,
			                         NSEventTypeOtherMouseDown, NSEventTypeOtherMouseUp}) {
				NSEvent* click = [NSEvent mouseEventWithType:type location:NSMakePoint(1, 1)
					modifierFlags:0 timestamp:0 windowNumber:panels[0].windowNumber context:nil
					eventNumber:1 clickCount:1 pressure:1];
				if (click.window != panels[0]) return 82;
				[app sendEvent:click];
			}
			if (peekMouse() != 0 || NSApp.keyWindow != keyBeforeBackdrop) {
				std::fprintf(stderr, "fullscreen backdrop click changed focus or reached the guest\n");
				return 82;
			}
			const NSPoint guestPoint = NSMakePoint(NSMinX(desktop) + 12, NSMaxY(desktop) - 13);
			const InterfaceLib::Point converted = [app xPointToClassicPoint:ClassixPresentPoint(guestPoint)];
			if (converted.h.Get() != 12 || converted.v.Get() != 13) return 44;
			NSScreen* hostScreen = NSScreen.screens.firstObject;
			Method screenFrameMethod = class_getInstanceMethod(object_getClass(hostScreen), @selector(frame));
			testScreenFrame = NSOffsetRect(physical, 100, -50);
			IMP oldScreenFrame = method_setImplementation(screenFrameMethod, (IMP)testMovedScreenFrame);
			[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidChangeScreenParametersNotification object:app];
			const NSPoint movedOffset = NSMakePoint(offset.x + 100, offset.y - 50);
			const InterfaceLib::Point movedPoint = [app xPointToClassicPoint:ClassixPresentPoint(guestPoint)];
			const bool movedScreenOK = NSEqualPoints(ClassixPresentationOffset(), movedOffset) &&
				NSEqualRects(ClassixUnpresentRect(full.frame), desktop) &&
				NSEqualRects(ClassixUnpresentRect(small.frame), smallRect) &&
				movedPoint.h.Get() == 12 && movedPoint.v.Get() == 13;
			method_setImplementation(screenFrameMethod, oldScreenFrame);
			[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidChangeScreenParametersNotification object:app];
			if (!movedScreenOK || !NSEqualPoints(ClassixPresentationOffset(), offset) ||
			    !NSEqualRects(ClassixUnpresentRect(full.frame), desktop) ||
			    !NSEqualRects(ClassixUnpresentRect(small.frame), smallRect)) {
				std::fprintf(stderr, "presentation did not follow and restore a moved host screen\n");
				return 73;
			}
			Method fullscreenHit = class_getClassMethod([NSWindow class],
				@selector(windowNumberAtPoint:belowWindowWithWindowNumber:));
			IMP oldHit = method_setImplementation(fullscreenHit, (IMP)testWindowNumberAtPoint);
			testHitWindowNumber = full.windowNumber;
			int16_t part = 0;
			const uint32_t hit = [delegate findWindowUnderPoint:ClassixPresentPoint(
				NSMakePoint(NSMidX(desktop), NSMaxY(desktop) - 1)) area:&part];
			method_setImplementation(fullscreenHit, oldHit);
			if (hit != 902 || part != static_cast<int16_t>(InterfaceLib::WindowPartCode::inContent))
				return 52;
			for (int cycle = 0; cycle < 2; ++cycle) {
				[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidResignActiveNotification object:app];
				if (NSApp.presentationOptions != baseline ||
				    !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint) ||
				    !NSEqualRects(full.frame, desktop) || !NSEqualRects(small.frame, smallRect))
					return 63;
				for (NSPanel* panel in panels) if (panel.visible) return 64;
				[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidBecomeActiveNotification object:app];
				if (!(NSApp.presentationOptions & NSApplicationPresentationHideDock) ||
				    !(NSApp.presentationOptions & NSApplicationPresentationHideMenuBar) ||
				    !NSEqualPoints(ClassixPresentationOffset(), offset) ||
				    !NSEqualRects(ClassixUnpresentRect(full.frame), desktop) ||
				    !NSEqualRects(ClassixUnpresentRect(small.frame), smallRect)) return 65;
			}
			[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidResignActiveNotification object:app];
			if (!setMenuHidden(false) || NSApp.presentationOptions != baseline) return 66;
			[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidBecomeActiveNotification object:app];
			if (!(NSApp.presentationOptions & NSApplicationPresentationHideDock) ||
			    (NSApp.presentationOptions & NSApplicationPresentationHideMenuBar) ||
			    !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) return 67;
			if (!setMenuHidden(false)) return 55;
			if (!NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint) ||
			    !NSEqualRects(full.frame, desktop) || !NSEqualRects(small.frame, smallRect)) return 48;
			if (!setMenuHidden(true)) return 56;
			if (!NSEqualPoints(ClassixPresentationOffset(), offset) ||
			    !NSEqualRects(ClassixUnpresentRect(full.frame), desktop)) return 49;
			[delegate createDialog:903 withRect:ClassixPresentRect(smallRect) title:@"" visible:YES];
			NSWindow* dialog = [delegate windowForKey:903];
			const NSRect dialogFrame = ClassixUnpresentRect(dialog.frame);
			[full orderOut:nil];
			[NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidMiniaturizeNotification object:full];
			if (!NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint) ||
			    !NSEqualRects(small.frame, smallRect) ||
			    !NSEqualRects(dialog.frame, dialogFrame) ||
			    !(NSApp.presentationOptions & NSApplicationPresentationHideMenuBar) ||
			    !(NSApp.presentationOptions & NSApplicationPresentationHideDock)) return 45;
			[full orderFront:nil];
			[NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidDeminiaturizeNotification object:full];
			if (!NSEqualPoints(ClassixPresentationOffset(), offset)) return 46;
			[delegate resizeWindow:902 withRect:ClassixPresentRect(NSMakeRect(0, 0, 32, 32)) surface:surface];
			[delegate updateDockPresentation];
			if (!NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) return 50;
			[delegate resizeWindow:902 withRect:desktop surface:fullSurface];
			[delegate updateDockPresentation];
			if (!NSEqualPoints(ClassixPresentationOffset(), offset) ||
			    !NSEqualRects(ClassixUnpresentRect(full.frame), desktop)) return 51;
			const uint32_t moveKey = 902;
			const int16_t moveV = 0;
			const bool moveFront = false;
			auto moveFullscreenWindow = [&](int16_t h) {
				char done[4];
				if (write(menuInput, &moveKey, sizeof moveKey) != sizeof moveKey ||
				    write(menuInput, &h, sizeof h) != sizeof h ||
				    write(menuInput, &moveV, sizeof moveV) != sizeof moveV ||
				    write(menuInput, &moveFront, sizeof moveFront) != sizeof moveFront ||
				    write(menuInput, "DONE", 4) != 4) return false;
				[app moveWindow];
				return read(menuOutput, done, sizeof done) == sizeof done &&
					std::memcmp(done, "DONE", sizeof done) == 0;
			};
			if (!moveFullscreenWindow(10)) return 81;
			if (!NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint) ||
			    !NSEqualRects(full.frame, NSOffsetRect(desktop, 10, 0)) ||
			    !NSEqualRects(small.frame, smallRect)) return 47;
			if (!moveFullscreenWindow(0) ||
			    !NSEqualPoints(ClassixPresentationOffset(), offset) ||
			    !NSEqualRects(ClassixUnpresentRect(full.frame), desktop) ||
			    !NSEqualRects(ClassixUnpresentRect(small.frame), smallRect)) return 84;
			if (!setMenuHidden(false)) return 57;
			if (NSApp.presentationOptions & NSApplicationPresentationHideMenuBar) return 70;
			[delegate destroyWindow:903];
			[delegate destroyWindow:902];
			[delegate destroyWindow:901];
			full.contentView = nil;
		}
		{
			const NSApplicationPresentationOptions baseline = NSApplicationPresentationAutoHideDock;
			NSApp.presentationOptions = baseline;
			Method activeMethod = class_getInstanceMethod([NSApplication class], @selector(isActive));
			IMP oldActive = method_setImplementation(activeMethod, (IMP)testApplicationInactive);
			CXILWindowDelegate* background = [[CXILWindowDelegate alloc] initWithMenuGate:gate];
			method_setImplementation(activeMethod, oldActive);
			[background createWindow:908 withRect:desktop surface:fullSurface title:@""
				visible:YES behind:0xffffffff procID:2];
			if (NSApp.presentationOptions != baseline ||
			    [objc_getAssociatedObject(background, @selector(classixPresentationPanels)) count]) {
				std::fprintf(stderr, "inactive startup entered fullscreen\n");
				return 85;
			}
			[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidBecomeActiveNotification object:app];
			if (!(NSApp.presentationOptions & NSApplicationPresentationHideDock) ||
			    ![objc_getAssociatedObject(background, @selector(classixPresentationPanels)) count]) return 86;
			[background destroyWindow:908];
			background = nil;
			__weak CXILWindowDelegate* weakDelegate;
			@autoreleasepool {
				CXILWindowDelegate* temporary = [[CXILWindowDelegate alloc] initWithMenuGate:gate];
				weakDelegate = temporary;
				[NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidBecomeActiveNotification object:app];
				[temporary createWindow:905 withRect:desktop surface:fullSurface title:@""
					visible:YES behind:0xffffffff procID:2];
				if (!(NSApp.presentationOptions & NSApplicationPresentationHideDock)) return 71;
				temporary = nil;
			}
			if (weakDelegate || NSApp.presentationOptions != baseline ||
			    !NSEqualPoints(ClassixPresentationOffset(), NSZeroPoint)) return 72;
		}
		const uint32_t key = 123;
		[delegate createWindow:key withRect:NSMakeRect(0, 0, 32, 32)
			surface:surface title:@"" visible:NO behind:0 procID:0];
		NSView* view = [delegate guestContentOfWindow:[delegate windowForKey:key]];
		if (!view)
			return 5;
		NSWindow* outlinedWindow = [delegate windowForKey:key];
		NSRect originalFrame = outlinedWindow.frame;
		Ivar outlineIvar = class_getInstanceVariable([CXILWindowDelegate class], "growOutline");
		if (!outlineIvar) return 37;
		[delegate setGrowOutline:key width:20 height:25 visible:YES];
		NSWindow* outlineWindow = object_getIvar(delegate, outlineIvar);
		if (!outlineWindow || !outlineWindow.ignoresMouseEvents || outlineWindow.opaque ||
				!NSEqualRects(outlinedWindow.frame, originalFrame) ||
				NSWidth(outlineWindow.frame) != NSWidth(originalFrame) - 12 ||
				NSHeight(outlineWindow.frame) != NSHeight(originalFrame) - 7 ||
				NSMaxY(outlineWindow.frame) != NSMaxY(originalFrame)) return 38;
		[delegate setGrowOutline:key width:0 height:0 visible:NO];
		if (object_getIvar(delegate, outlineIvar)) return 39;
		auto createButton = [&](bool enabled) {
			const uint32_t type = 4;
			const uint8_t bounds[8] = {0, 0, 0, 0, 0, 16, 0, 32};
			const uint32_t labelSize = 2;
			return write(atoi(argv[3]), &key, sizeof key) == sizeof key &&
				write(atoi(argv[3]), &type, sizeof type) == sizeof type &&
				write(atoi(argv[3]), &enabled, sizeof enabled) == sizeof enabled &&
				write(atoi(argv[3]), bounds, sizeof bounds) == sizeof bounds &&
				write(atoi(argv[3]), &labelSize, sizeof labelSize) == sizeof labelSize &&
				write(atoi(argv[3]), "OKDONE", 6) == 6;
		};
		if (!createButton(false)) return 9;
		[app createControl];
		NSButton* disabled = (NSButton*)view.subviews.lastObject;
		if (![disabled isKindOfClass:NSButton.class] || disabled.enabled) return 10;
		NSWindow* window = [delegate windowForKey:key];
		NSPoint point = [disabled convertPoint:NSMakePoint(8, 8) toView:nil];
		NSEvent* press = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
			location:point modifierFlags:0 timestamp:0 windowNumber:window.windowNumber
			context:nil eventNumber:1 clickCount:1 pressure:1];
		if (!press || press.window != window) return 13;
		[app handleEvent:press];
		if (disabled.cell.isHighlighted) return 14;
		if (!createButton(true)) return 11;
		[app createControl];
		NSButton* enabled = (NSButton*)view.subviews.lastObject;
		if (![enabled isKindOfClass:NSButton.class] || !enabled.enabled) return 12;
		[view displayIfNeeded];
		if (view.needsDisplay) {
			std::fprintf(stderr, "could not clear initial view invalidation\n");
			return 8;
		}
		struct {
			uint32_t key;
			float x, y, width, height;
			char done[4];
		} message = {key, 0, 0, 16, 16, {'D', 'O', 'N', 'E'}};
		if (write(atoi(argv[3]), &message, sizeof message) != sizeof message)
			return 6;
		[app setDirtyRect];
		bool marked = view.needsDisplay;
		if (!marked) {
			std::fprintf(stderr, "window drawing was not marked for display until an event call\n");
			return 7;
		}
	}
	CFRelease(fullSurface);
	CFRelease(surface);
	return 0;
}
