#pragma once

#import <Cocoa/Cocoa.h>
#include "../src/kernel/classix_dialog_text.h"

#include <algorithm>
#include <cstring>

inline void ClassixSetDialogText(NSTextField* field, NSString* text) {
  NSTextView* editor = (NSTextView*)field.currentEditor;
  const NSRange range = editor ? editor.selectedRange : NSMakeRange(0, 0);
  field.stringValue = text;
  if (editor) {
    editor.string = text;
    const NSUInteger start = std::min(range.location, text.length);
    const NSUInteger end = std::min(NSMaxRange(range), text.length);
    editor.selectedRange = NSMakeRange(start, end - start);
  }
}

inline ClassixDialogTextResult ClassixEditDialogText(
    NSWindow* window, NSView* content, uint32_t handle, ClassixDialogTextAction action,
    int16_t start, int16_t end, uint32_t message, uint16_t modifiers) {
  ClassixDialogTextResult result{};
  if (!window || !content) return result;
  NSTextField* field = nil;
  for (NSView* view in content.subviews) {
    if (![view isKindOfClass:[NSTextField class]]) continue;
    NSTextField* candidate = (NSTextField*)view;
    if ((handle && candidate.tag == handle) ||
        (!handle && candidate.currentEditor && candidate.currentEditor == window.firstResponder)) {
      field = candidate;
      break;
    }
  }
  if (!field && !handle && action == ClassixDialogTextAction::Key) {
    for (NSView* view in content.subviews) {
      if ([view isKindOfClass:[NSTextField class]] &&
          [(NSTextField*)view isEditable] && [(NSTextField*)view isEnabled] && !view.hidden) {
        field = (NSTextField*)view;
        break;
      }
    }
  }
  if (!field) return result;
  const bool editing = action != ClassixDialogTextAction::Read;
  if (editing && (!field.editable || !field.enabled || field.hidden)) return result;
  if (editing && !field.currentEditor && ![window makeFirstResponder:field]) return result;
  NSTextView* editor = (NSTextView*)field.currentEditor;
  if (editing && !editor) return result;
  NSString* previous = [NSString stringWithString:(editor ? editor.string : field.stringValue)];
  NSRange previousSelection = editor ? editor.selectedRange : NSMakeRange(0, 0);
  if (action == ClassixDialogTextAction::Select) {
    const NSUInteger length = previous.length;
    const NSUInteger first = std::min<NSUInteger>(std::max<int>(0, start), length);
    const NSUInteger last = std::max(first,
        std::min<NSUInteger>(std::max<int>(0, end), length));
    editor.selectedRange = NSMakeRange(first, last - first);
  } else if (action == ClassixDialogTextAction::Key) {
    const uint8_t character = static_cast<uint8_t>(message);
    if (character == '\t') {
      NSMutableArray<NSTextField*>* fields = [NSMutableArray array];
      for (NSView* view in content.subviews)
        if ([view isKindOfClass:[NSTextField class]] && [(NSTextField*)view isEditable] &&
            [(NSTextField*)view isEnabled] && !view.hidden)
          [fields addObject:(NSTextField*)view];
      const NSUInteger index = [fields indexOfObjectIdenticalTo:field];
      if (index != NSNotFound && fields.count) {
        const NSUInteger next = (index + ((modifiers & 0x200) ? fields.count - 1 : 1)) % fields.count;
        [window makeFirstResponder:fields[next]];
        [fields[next] selectText:nil];
      }
      editor = (NSTextView*)field.currentEditor;
    } else {
      unichar native = 0;
      switch ((message >> 8) & 255) {
        case 123: native = NSLeftArrowFunctionKey; break;
        case 124: native = NSRightArrowFunctionKey; break;
        case 125: native = NSDownArrowFunctionKey; break;
        case 126: native = NSUpArrowFunctionKey; break;
        case 115: native = NSHomeFunctionKey; break;
        case 119: native = NSEndFunctionKey; break;
        case 117: native = NSDeleteFunctionKey; break;
      }
      NSString* characters = native ? [NSString stringWithCharacters:&native length:1] :
          [[NSString alloc] initWithBytes:&character length:1 encoding:NSMacOSRomanStringEncoding];
      NSEventModifierFlags flags = 0;
      if (modifiers & 0x100) flags |= NSEventModifierFlagCommand;
      if (modifiers & 0x200) flags |= NSEventModifierFlagShift;
      if (modifiers & 0x800) flags |= NSEventModifierFlagOption;
      if (modifiers & 0x1000) flags |= NSEventModifierFlagControl;
      if ((flags & NSEventModifierFlagCommand) && character == 'a') [editor selectAll:nil];
      else if ((flags & NSEventModifierFlagCommand) && character == 'c') [editor copy:nil];
      else if ((flags & NSEventModifierFlagCommand) && character == 'x') [editor cut:nil];
      else if ((flags & NSEventModifierFlagCommand) && character == 'v') [editor pasteAsPlainText:nil];
      else {
        NSEvent* event = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
            modifierFlags:flags timestamp:0 windowNumber:window.windowNumber context:nil
            characters:characters charactersIgnoringModifiers:characters isARepeat:NO
            keyCode:(message >> 8) & 255];
        [editor interpretKeyEvents:@[event]];
      }
      NSData* encoded = [editor.string dataUsingEncoding:NSMacOSRomanStringEncoding
                                  allowLossyConversion:NO];
      if (!encoded || encoded.length > sizeof(result.text)) {
        editor.string = previous;
        editor.selectedRange = previousSelection;
        NSBeep();
      }
    }
  }
  NSString* text = editor ? editor.string : field.stringValue;
  NSData* bytes = [text dataUsingEncoding:NSMacOSRomanStringEncoding allowLossyConversion:NO];
  if (!bytes || bytes.length > sizeof(result.text)) return result;
  if (editor) ClassixSetDialogText(field, text);
  result.handle = static_cast<uint32_t>(field.tag);
  result.length = static_cast<uint16_t>(bytes.length);
  if (bytes.length) std::memcpy(result.text, bytes.bytes, bytes.length);
  const NSRange range = editor ? editor.selectedRange : NSMakeRange(0, 0);
  result.start = static_cast<uint16_t>(range.location);
  result.end = static_cast<uint16_t>(NSMaxRange(range));
  result.success = 1;
  return result;
}
