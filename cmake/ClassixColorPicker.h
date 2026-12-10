#pragma once

#import <AppKit/AppKit.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

@interface ClassixColorPickerController : NSObject <NSWindowDelegate>
-(void)accept:(id)sender;
-(void)cancel:(id)sender;
@end

@implementation ClassixColorPickerController
-(void)accept:(id)sender {
	[NSApp stopModalWithCode:NSModalResponseOK];
}

-(void)cancel:(id)sender {
	[NSApp stopModalWithCode:NSModalResponseCancel];
}

-(BOOL)windowShouldClose:(id)sender {
	[self cancel:sender];
	return NO;
}
@end

static uint64_t ClassixShowColorPicker(NSString* prompt, uint16_t red, uint16_t green,
	uint16_t blue, int16_t horizontal, int16_t vertical, NSRect desktop)
{
	NSColorPanel* panel = [NSColorPanel sharedColorPanel];
	ClassixColorPickerController* controller = [[ClassixColorPickerController alloc] init];
	id<NSWindowDelegate> oldDelegate = panel.delegate;
	NSView* oldAccessory = panel.accessoryView;
	NSString* oldTitle = panel.title;
	NSColor* oldColor = panel.color;
	NSRect oldFrame = panel.frame;
	BOOL oldShowsAlpha = panel.showsAlpha;
	BOOL oldVisible = panel.visible;
	NSView* accessory = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 360, 65)];
	NSTextField* label = [NSTextField labelWithString:prompt];
	label.frame = NSMakeRect(8, 39, 344, 20);
	[accessory addSubview:label];
	NSButton* cancel = [NSButton buttonWithTitle:@"Cancel" target:controller
		action:@selector(cancel:)];
	cancel.frame = NSMakeRect(184, 4, 80, 28);
	cancel.keyEquivalent = @"\e";
	[accessory addSubview:cancel];
	NSButton* accept = [NSButton buttonWithTitle:@"OK" target:controller
		action:@selector(accept:)];
	accept.frame = NSMakeRect(270, 4, 80, 28);
	accept.keyEquivalent = @"\r";
	[accessory addSubview:accept];

	uint64_t result = 0;
	@try {
		panel.delegate = controller;
		panel.accessoryView = accessory;
		panel.showsAlpha = NO;
		panel.color = [NSColor colorWithSRGBRed:red / 65535.0
			green:green / 65535.0 blue:blue / 65535.0 alpha:1];
		if ((horizontal == -1 && vertical == -1) ||
			(horizontal == 0 && vertical == 0)) {
			[panel center];
		} else {
			NSPoint topLeft = NSMakePoint(NSMinX(desktop) + horizontal,
				NSMaxY(desktop) - vertical);
			topLeft.x = std::max(NSMinX(desktop), std::min(topLeft.x,
				std::max(NSMinX(desktop), NSMaxX(desktop) - NSWidth(panel.frame))));
			topLeft.y = std::min(NSMaxY(desktop), std::max(topLeft.y,
				std::min(NSMaxY(desktop), NSMinY(desktop) + NSHeight(panel.frame))));
			[panel setFrameTopLeftPoint:topLeft];
		}
		[panel makeKeyAndOrderFront:nil];
		if ([NSApp runModalForWindow:panel] == NSModalResponseOK) {
			NSColor* color = [panel.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
			if (!color)
				[NSException raise:NSInternalInconsistencyException
					format:@"Classix cannot convert the selected color to RGB"];
			auto component = [](CGFloat value) {
				if (!std::isfinite(value))
					[NSException raise:NSInternalInconsistencyException
						format:@"Classix received a non-finite color component"];
				return static_cast<uint16_t>(std::lround(
					std::max(0.0, std::min(value, 1.0)) * 65535.0));
			};
			const auto r = component(color.redComponent);
			const auto g = component(color.greenComponent);
			const auto b = component(color.blueComponent);
			result = (uint64_t{1} << 48) | (uint64_t{r} << 32) | (uint64_t{g} << 16) | b;
		}
	} @finally {
		[panel orderOut:nil];
		panel.delegate = oldDelegate;
		panel.accessoryView = oldAccessory;
		panel.showsAlpha = oldShowsAlpha;
		panel.color = oldColor;
		panel.title = oldTitle;
		[panel setFrame:oldFrame display:NO];
		if (oldVisible) [panel orderFront:nil];
	}
	return result;
}
