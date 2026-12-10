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
#include "CommonDefinitions.h"

uint8_t ClassixKeyCharacter(NSEvent* event);

static NSInteger testHitWindowNumber;
static NSInteger testWindowNumberAtPoint(id, SEL, NSPoint, NSInteger)
{
	return testHitWindowNumber;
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
	@autoreleasepool {
		CXILApplication* app = [CXILApplication sharedApplication];
		[app initializeWindowDelegate];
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
		NSDictionary* properties = @{
			(__bridge NSString*)kIOSurfaceWidth: @32,
			(__bridge NSString*)kIOSurfaceHeight: @32,
			(__bridge NSString*)kIOSurfaceBytesPerElement: @4,
			(__bridge NSString*)kIOSurfaceBytesPerRow: @128,
		};
		IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
		if (!surface)
			return 4;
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
		method_setImplementation(hitMethod, originalHit);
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
		CFRelease(surface);
		if (!marked) {
			std::fprintf(stderr, "window drawing was not marked for display until an event call\n");
			return 7;
		}
	}
	return 0;
}
