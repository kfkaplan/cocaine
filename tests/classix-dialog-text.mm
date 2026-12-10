#include "../cmake/ClassixDialogText.h"

int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];
    NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 300, 150)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    NSTextField* field = [[NSTextField alloc] initWithFrame:NSMakeRect(10, 10, 200, 30)];
    field.tag = 123;
    field.stringValue = @"original";
    [window.contentView addSubview:field];
    NSTextField* other = [[NSTextField alloc] initWithFrame:NSMakeRect(10, 60, 200, 30)];
    other.tag = 124;
    other.stringValue = @"second";
    [window.contentView addSubview:other];
    field.nextKeyView = other;
    other.nextKeyView = field;
    auto action = [&](uint32_t handle, ClassixDialogTextAction command, int16_t start = 0,
                      int16_t end = 0, uint32_t message = 0, uint16_t modifiers = 0) {
      return ClassixEditDialogText(window, window.contentView, handle, command,
                                   start, end, message, modifiers);
    };
    auto result = action(123, ClassixDialogTextAction::Select, 0, 32767);
    if (!result.success || result.start != 0 || result.end != 8 ||
        field.currentEditor != window.firstResponder) return 1;
    result = action(0, ClassixDialogTextAction::Key, 0, 0, 'A');
    if (!result.success || result.length != 1 || result.text[0] != 'A' ||
        result.start != 1 || result.end != 1) return 2;
    action(0, ClassixDialogTextAction::Key, 0, 0, 123u << 8);
    result = action(0, ClassixDialogTextAction::Key, 0, 0, 'B');
    if (result.length != 2 || std::memcmp(result.text, "BA", 2)) return 3;
    result = action(123, ClassixDialogTextAction::Select, -5, 1);
    if (result.start != 0 || result.end != 1) return 4;
    result = action(0, ClassixDialogTextAction::Key, 0, 0, 8);
    if (result.length != 1 || result.text[0] != 'A') return 5;
    result = action(123, ClassixDialogTextAction::Select, 300, 32767);
    if (result.start != 1 || result.end != 1) return 6;
    result = action(0, ClassixDialogTextAction::Key, 0, 0, 0x8e); // MacRoman e-acute
    if (result.length != 2 || static_cast<uint8_t>(result.text[1]) != 0x8e) return 7;
    result = action(0, ClassixDialogTextAction::Key, 0, 0, '\t');
    if (other.currentEditor != window.firstResponder) return 8;
    result = action(123, ClassixDialogTextAction::Read);
    if (result.length != 2 || result.text[0] != 'A') return 9;
    action(0, ClassixDialogTextAction::Key, 0, 0, '\t', 0x200);
    if (field.currentEditor != window.firstResponder) return 12;
    ClassixSetDialogText(field, @"");
    result = action(123, ClassixDialogTextAction::Select, 0, 32767);
    if (!result.success || result.start || result.end) return 13;
    ClassixSetDialogText(field, [@"" stringByPaddingToLength:255 withString:@"X" startingAtIndex:0]);
    action(123, ClassixDialogTextAction::Select, 32767, 32767);
    result = action(0, ClassixDialogTextAction::Key, 0, 0, 'Y');
    if (result.length != 255 || result.start != 255 || result.text[254] != 'X') return 14;
    field.enabled = NO;
    if (action(123, ClassixDialogTextAction::Select).success) return 10;
    field.enabled = YES;
    field.editable = NO;
    if (action(123, ClassixDialogTextAction::Select).success) return 11;
    [window orderOut:nil];
  }
}
