#import <AppKit/AppKit.h>
#include "ClassixDesktop.h"
#include "CommonDefinitions.h"
#include "CXILApplication.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unistd.h>

@interface CXILApplication (ColorPickerTest)
-(void)initializeWindowDelegate;
@end

static bool writeAll(int fd, const void* data, size_t size) {
	const auto* bytes = static_cast<const uint8_t*>(data);
	while (size) {
		const ssize_t count = write(fd, bytes, size);
		if (count <= 0) return false;
		bytes += count;
		size -= static_cast<size_t>(count);
	}
	return true;
}

static bool readAll(int fd, void* data, size_t size) {
	auto* bytes = static_cast<uint8_t*>(data);
	while (size) {
		const ssize_t count = read(fd, bytes, size);
		if (count <= 0) return false;
		bytes += count;
		size -= static_cast<size_t>(count);
	}
	return true;
}

int main(int argc, char** argv) {
	if (argc == 1) {
		int input[2], output[2];
		if (pipe(input) != 0 || pipe(output) != 0) return 1;
		char readFD[16], writeFD[16], inputFD[16], outputFD[16];
		std::snprintf(readFD, sizeof readFD, "%d", input[0]);
		std::snprintf(writeFD, sizeof writeFD, "%d", output[1]);
		std::snprintf(inputFD, sizeof inputFD, "%d", input[1]);
		std::snprintf(outputFD, sizeof outputFD, "%d", output[0]);
		if (setenv("COCAINE_TEST_COLOR_OUTPUT_FD", outputFD, 1) != 0) return 1;
		execl(argv[0], argv[0], readFD, writeFD, inputFD, nullptr);
		return 2;
	}
	if (argc != 4) return 2;
	@autoreleasepool {
		CXILApplication* app = [CXILApplication sharedApplication];
		[app initializeWindowDelegate];
		[app finishLaunching];
		const int input = std::atoi(argv[3]);
		const char* outputText = std::getenv("COCAINE_TEST_COLOR_OUTPUT_FD");
		if (!outputText) return 3;
		const int output = std::atoi(outputText);
		std::atomic<int> stage{0};
		std::atomic<bool> observed{true};
		std::atomic<int>* currentStage = &stage;
		std::atomic<bool>* observations = &observed;
		__block int handled = -1;
		NSTimer* timer = [NSTimer timerWithTimeInterval:0.1 repeats:YES block:^(NSTimer*) {
				const int round = currentStage->load();
				NSColorPanel* panel = [NSColorPanel sharedColorPanel];
				if (round >= 3 || round == handled || NSApp.modalWindow != panel) return;
				handled = round;
				NSColor* current = [panel.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
				NSButton* button = nil;
				bool promptFound = false;
				for (NSView* view in panel.accessoryView.subviews) {
					if ([view isKindOfClass:[NSTextField class]] &&
						[((NSTextField*)view).stringValue isEqualToString:@"Pick \u00e9"])
						promptFound = true;
					if ([view isKindOfClass:[NSButton class]] &&
						[((NSButton*)view).title isEqualToString:round ? @"Cancel" : @"OK"])
						button = (NSButton*)view;
				}
				const NSRect desktop = ClassixDesktopBounds();
				const bool positioned = round != 0 ||
					(std::fabs(NSMinX(panel.frame) - (NSMinX(desktop) + 50)) < 1 &&
					 std::fabs(NSMaxY(panel.frame) - (NSMaxY(desktop) - 40)) < 1);
				if (!(current && promptFound && button && positioned &&
					std::lround(current.redComponent * 65535.0) == 0x1234 &&
					std::lround(current.greenComponent * 65535.0) == 0x5678 &&
					std::lround(current.blueComponent * 65535.0) == 0x9abc))
					observations->store(false);
				panel.color = [NSColor colorWithSRGBRed:1 green:0.5 blue:0 alpha:1];
				if (round == 2) [panel.delegate windowShouldClose:panel];
				else if (round == 0 && button) {
					NSEvent* event = [NSEvent keyEventWithType:NSEventTypeKeyDown
						location:NSZeroPoint modifierFlags:0 timestamp:0
						windowNumber:panel.windowNumber context:nil characters:@"\r"
						charactersIgnoringModifiers:@"\r" isARepeat:NO keyCode:36];
					[NSApp postEvent:event atStart:NO];
				}
				else if (button) [button performClick:nil];
				else [NSApp stopModalWithCode:NSModalResponseCancel];
		}];
		[NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
		[NSRunLoop.mainRunLoop addTimer:timer forMode:NSDefaultRunLoopMode];
		dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
			int status = 0;
			for (int round = 0; round < 3 && !status; ++round) {
				const auto message = InterfaceLib::IPCMessage::ChooseColor;
				InterfaceLib::Point point = InterfaceLib::Point::FromWord(
					round == 0 ? (40u << 16) | 50u : round == 1 ? 0u : 0xffffffffu);
				InterfaceLib::RGBColor color{};
				color.red = 0x1234;
				color.green = 0x5678;
				color.blue = 0x9abc;
				const char prompt[] = "Pick \x8e";
				const uint32_t length = sizeof prompt - 1;
				const char done[] = {'D', 'O', 'N', 'E'};
				if (!writeAll(input, &message, sizeof message) ||
					!writeAll(input, &point, sizeof point) ||
					!writeAll(input, &length, sizeof length) ||
					!writeAll(input, prompt, length) ||
					!writeAll(input, &color, sizeof color) ||
					!writeAll(input, done, sizeof done)) {
					status = 4;
					break;
				}
				uint64_t result = 0;
				char reply[4];
				if (!readAll(output, &result, sizeof result) ||
					!readAll(output, reply, sizeof reply) || std::memcmp(reply, done, 4)) {
					status = 5;
					break;
				}
				if ((!round && result != ((uint64_t{1} << 48) |
					(uint64_t{65535} << 32) | (uint64_t{32768} << 16))) ||
					(round && result != 0))
					status = 6;
				currentStage->store(round + 1);
			}
			if (!observations->load()) status = 7;
			std::exit(status);
		});
		[app run];
	}
	return 0;
}
