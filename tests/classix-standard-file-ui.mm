#import <AppKit/AppKit.h>
#include "ClassixDesktop.h"
#include "ClassixNativeFile.h"
#include "CommonDefinitions.h"
#include "CXILApplication.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

@interface CXILApplication (StandardFileTest)
-(void)initializeWindowDelegate;
@end

static bool transfer(int fd, void* buffer, size_t size, bool writing) {
  auto* bytes = static_cast<uint8_t*>(buffer);
  while (size) {
    const ssize_t count = writing ? write(fd, bytes, size) : read(fd, bytes, size);
    if (count <= 0) return false;
    bytes += count;
    size -= count;
  }
  return true;
}

int main(int argc, char** argv) {
  if (argc == 1) {
    int input[2], output[2];
    if (pipe(input) || pipe(output)) return 1;
    char in[16], out[16], writer[16], reader[16];
    std::snprintf(in, sizeof(in), "%d", input[0]);
    std::snprintf(out, sizeof(out), "%d", output[1]);
    std::snprintf(writer, sizeof(writer), "%d", input[1]);
    std::snprintf(reader, sizeof(reader), "%d", output[0]);
    if (setenv("COCAINE_TEST_FILE_OUTPUT_FD", reader, 1)) return 1;
    execl(argv[0], argv[0], in, out, writer, nullptr);
    return 1;
  }
  if (argc != 4) return 1;
  @autoreleasepool {
    const auto selected = ClassixNativeFileSelection(
        [NSURL fileURLWithPath:@"/tmp/Cafe\u0301"], 31);
    if (selected.code != 1 || selected.name[0] != 4 ||
        std::memcmp(selected.name + 1, "Caf\x8e", 4) ||
        std::strcmp(selected.path, "/tmp/Cafe\xcc\x81") ||
        ClassixNativeFileSelection([NSURL fileURLWithPath:@"/tmp/Name:Bad"], 31).code != -1 ||
        ClassixNativeFileSelection([NSURL fileURLWithPath:@"/tmp/\U0001F680"], 31).code != -1 ||
        ClassixNativeFileSelection([NSURL fileURLWithPath:
            [@"/tmp/" stringByAppendingString:[@"x" stringByPaddingToLength:32
                withString:@"x" startingAtIndex:0]]], 31).code != -1)
      return 1;
    CXILApplication* app = [CXILApplication sharedApplication];
    [app initializeWindowDelegate];
    [app finishLaunching];
    const char* outputText = std::getenv("COCAINE_TEST_FILE_OUTPUT_FD");
    if (!outputText) return 1;
    const int input = std::atoi(argv[3]), output = std::atoi(outputText);
    std::atomic<int> stage{0};
    std::atomic<bool> valid{true};
    auto* round = &stage;
    auto* passed = &valid;
    __block int handled = -1;
    NSTimer* timer = [NSTimer timerWithTimeInterval:0.03 repeats:YES block:^(NSTimer*) {
      NSWindow* panel = NSApp.modalWindow;
      const int current = round->load();
      if (!panel || current == handled || current >= 6) return;
      handled = current;
      if (current >= 4) {
        const bool open = [panel isKindOfClass:NSOpenPanel.class];
        const bool save = [panel isKindOfClass:NSSavePanel.class];
        if (!save || open != (current == 4)) {
          passed->store(false);
          [NSApp stopModalWithCode:NSModalResponseCancel];
        } else {
          NSSavePanel* native = (NSSavePanel*)panel;
          if (![native.directoryURL.path.stringByResolvingSymlinksInPath
                  isEqualToString:[@"/tmp" stringByResolvingSymlinksInPath]] ||
              ![native.message isEqualToString:@"Choose Caf\u00e9"])
            passed->store(false);
          [(NSSavePanel*)panel cancel:nil];
        }
        return;
      }
      NSTableView* table = nil;
      NSButton* button = nil;
      bool prompt = false;
      for (NSView* view in panel.contentView.subviews) {
        if ([view isKindOfClass:NSScrollView.class])
          table = (NSTableView*)((NSScrollView*)view).documentView;
        if ([view isKindOfClass:NSTextField.class] &&
            [((NSTextField*)view).stringValue isEqualToString:@"Choose Caf\u00e9"])
          prompt = true;
        NSString* title = current == 0 ? @"Open" : current == 1 ? @"Up" :
            current == 2 ? @"Classic documents" : @"Cancel";
        if ([view isKindOfClass:NSButton.class] &&
            [((NSButton*)view).title isEqualToString:title]) button = (NSButton*)view;
      }
      if (!prompt || !table || table.numberOfRows != 2 || !button ||
          ![[table.dataSource tableView:table objectValueForTableColumn:table.tableColumns[0]
              row:1] isEqualToString:@"Caf\u00e9"])
        passed->store(false);
      if (current == 0) [table selectRowIndexes:[NSIndexSet indexSetWithIndex:1]
          byExtendingSelection:NO];
      if (button && (current == 0 || current == 3)) {
        NSString* key = current == 0 ? @"\r" : @"\e";
        NSEvent* event = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
            modifierFlags:0 timestamp:0 windowNumber:panel.windowNumber context:nil
            characters:key charactersIgnoringModifiers:key isARepeat:NO
            keyCode:current == 0 ? 36 : 53];
        [NSApp postEvent:event atStart:NO];
      }
      else if (button) [button performClick:nil];
      else [NSApp stopModalWithCode:0];
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSDefaultRunLoopMode];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      int status = 0;
      for (int current = 0; current < 6 && !status; ++current) {
        auto send = [&](const void* bytes, size_t size) {
          return transfer(input, const_cast<void*>(bytes), size, true);
        };
        auto text = [&](const char* string) {
          const uint32_t length = std::strlen(string);
          return send(&length, sizeof(length)) && send(string, length);
        };
        if (current < 4) {
          const auto message = InterfaceLib::IPCMessage::ChooseFile;
          const uint32_t point = 0x00640050, count = 2;
          if (!send(&message, sizeof(message)) || !send(&point, sizeof(point)) ||
              !text("Choose Caf\x8e") || !text("Classic documents") ||
              !send(&count, sizeof(count)) || !text("+Pilots") || !text(" Caf\x8e") ||
              !send("DONE", 4)) { status = 1; break; }
          int32_t result = 0;
          char done[4];
          const int32_t expected[] = {2, -1, -2, 0};
          if (!transfer(output, &result, sizeof(result), false) ||
              !transfer(output, done, 4, false) || result != expected[current] ||
              std::memcmp(done, "DONE", 4)) status = 1;
        } else {
          const auto message = InterfaceLib::IPCMessage::ChooseNativeFile;
          const bool save = current == 5;
          if (!send(&message, sizeof(message)) || !send(&save, sizeof(save)) ||
              !text("Choose Caf\x8e") || !text("/tmp") || !text("") || !text("") ||
              !send("DONE", 4)) { status = 1; break; }
          ClassixNativeFileReply result{};
          char done[4];
          if (!transfer(output, &result, sizeof(result), false) ||
              !transfer(output, done, 4, false) || result.code != 0 ||
              std::memcmp(done, "DONE", 4)) {
            std::fprintf(stderr, "native panel stage %d returned %d\n", current, result.code);
            status = 1;
          }
        }
        round->store(current + 1);
      }
      std::exit(status || !passed->load());
    });
    [app run];
    return 1;
  }
}
