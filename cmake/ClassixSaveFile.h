#pragma once

#import <AppKit/AppKit.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// The save half of Standard File receives catalog labels, never host paths.
// Returns 0 to cancel, 1 to save as `name` (a Pascal string), -1/-2/-3 to
// navigate as the open panel does, and 2 + row to open the folder at that row.
struct ClassixSaveFileReply {
  int32_t code;
  uint8_t name[32];
};

@interface ClassixSaveController : NSObject <NSWindowDelegate, NSTableViewDataSource,
    NSTableViewDelegate, NSTextFieldDelegate>
@property(nonatomic, strong) NSArray<NSString*>* labels;
@property(nonatomic, strong) NSArray<NSNumber*>* folders;
@property(nonatomic, strong) NSTableView* table;
@property(nonatomic, strong) NSTextField* field;
@end

@implementation ClassixSaveController
-(NSInteger)numberOfRowsInTableView:(NSTableView*)table { return self.labels.count; }
-(id)tableView:(NSTableView*)table objectValueForTableColumn:(NSTableColumn*)column
    row:(NSInteger)row { return self.labels[row]; }
-(void)tableViewSelectionDidChange:(NSNotification*)notification {
  const NSInteger row = self.table.selectedRow;
  if (row >= 0 && !self.folders[row].boolValue) self.field.stringValue = self.labels[row];
}
-(void)open:(id)sender {
  const NSInteger row = self.table.clickedRow >= 0 ? self.table.clickedRow : self.table.selectedRow;
  if (row >= 0 && self.folders[row].boolValue) [NSApp stopModalWithCode:2 + row];
}
-(void)save:(id)sender { if (self.field.stringValue.length) [NSApp stopModalWithCode:1]; }
-(void)cancel:(id)sender { [NSApp stopModalWithCode:0]; }
-(void)navigate:(NSControl*)sender { [NSApp stopModalWithCode:sender.tag]; }
-(BOOL)windowShouldClose:(id)sender { [self cancel:sender]; return NO; }
@end

static ClassixSaveFileReply ClassixShowSaveFile(uint32_t point, const std::string& prompt,
    const std::string& folder, const std::string& suggested,
    const std::vector<std::string>& labels, NSRect desktop)
{
  ClassixSaveFileReply reply{};
  ClassixSaveController* controller = [[ClassixSaveController alloc] init];
  NSMutableArray<NSString*>* rows = [NSMutableArray arrayWithCapacity:labels.size()];
  NSMutableArray<NSNumber*>* folders = [NSMutableArray arrayWithCapacity:labels.size()];
  for (const auto& label : labels) {
    if (label.empty()) return reply;
    NSString* name = [[NSString alloc] initWithBytes:label.data() + 1
        length:label.size() - 1 encoding:NSMacOSRomanStringEncoding];
    if (!name) return reply;
    [rows addObject:name];
    [folders addObject:@(label.front() == '+')];
  }
  controller.labels = rows;
  controller.folders = folders;
  NSPanel* panel = [[ClassixFilePanel alloc] initWithContentRect:NSMakeRect(0, 0, 520, 430)
      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
      backing:NSBackingStoreBuffered defer:NO];
  panel.releasedWhenClosed = NO;
  panel.title = @"Save";
  panel.delegate = controller;
  NSString* current = [[NSString alloc] initWithBytes:folder.data() length:folder.size()
      encoding:NSUTF8StringEncoding];
  NSTextField* location = [NSTextField labelWithString:current ?: @"Folder"];
  location.frame = NSMakeRect(16, 396, 488, 22);
  [panel.contentView addSubview:location];
  NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 150, 488, 240)];
  scroll.hasVerticalScroller = YES;
  NSTableView* table = [[NSTableView alloc] initWithFrame:scroll.bounds];
  NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:@"name"];
  column.width = 465;
  column.editable = NO;
  [table addTableColumn:column];
  table.headerView = nil;
  table.dataSource = controller;
  table.delegate = controller;
  table.target = controller;
  table.doubleAction = @selector(open:);
  table.allowsEmptySelection = YES;
  controller.table = table;
  scroll.documentView = table;
  [panel.contentView addSubview:scroll];
  NSString* message = [[NSString alloc] initWithBytes:prompt.data() length:prompt.size()
      encoding:NSMacOSRomanStringEncoding];
  NSTextField* heading = [NSTextField labelWithString:message.length ? message : @"Save as"];
  heading.frame = NSMakeRect(16, 118, 488, 22);
  [panel.contentView addSubview:heading];
  NSString* initial = [[NSString alloc] initWithBytes:suggested.data() length:suggested.size()
      encoding:NSMacOSRomanStringEncoding];
  NSTextField* field = [NSTextField textFieldWithString:initial ?: @""];
  field.frame = NSMakeRect(16, 88, 488, 24);
  controller.field = field;
  [panel.contentView addSubview:field];
  auto button = [&](NSString* title, SEL action, CGFloat x, CGFloat y, CGFloat width,
                    NSInteger tag, NSString* key) {
    NSButton* control = [NSButton buttonWithTitle:title target:controller action:action];
    control.frame = NSMakeRect(x, y, width, 28);
    control.tag = tag;
    control.keyEquivalent = key;
    [panel.contentView addSubview:control];
  };
  button(@"Up", @selector(navigate:), 16, 48, 55, -1, @"");
  button(@"Classic documents", @selector(navigate:), 76, 48, 130, -2, @"");
  button(@"Application folder", @selector(navigate:), 212, 48, 145, -3, @"");
  button(@"Open folder", @selector(open:), 363, 48, 141, 0, @"");
  button(@"Cancel", @selector(cancel:), 318, 12, 88, 0, @"\e");
  button(@"Save", @selector(save:), 412, 12, 92, 0, @"\r");
  [panel center];
  const int16_t h = static_cast<int16_t>(point);
  const int16_t v = static_cast<int16_t>(point >> 16);
  if (point != UINT32_MAX && point != 0) {
    [panel setFrameTopLeftPoint:NSMakePoint(
        std::max(NSMinX(desktop), std::min(NSMinX(desktop) + h,
            std::max(NSMinX(desktop), NSMaxX(desktop) - NSWidth(panel.frame)))),
        std::min(NSMaxY(desktop), std::max(NSMaxY(desktop) - v,
            std::min(NSMaxY(desktop), NSMinY(desktop) + NSHeight(panel.frame)))))];
  }
  @try {
    [panel makeKeyAndOrderFront:nil];
    [panel makeFirstResponder:field];
    [field selectText:nil];
    reply.code = static_cast<int32_t>([NSApp runModalForWindow:panel]);
  } @finally {
    [panel orderOut:nil];
    panel.delegate = nil;
  }
  if (reply.code == 1) {
    NSData* bytes = [field.stringValue dataUsingEncoding:NSMacOSRomanStringEncoding
                                    allowLossyConversion:YES];
    const size_t length = std::min<size_t>(bytes.length, 31);
    reply.name[0] = static_cast<uint8_t>(length);
    std::memcpy(reply.name + 1, bytes.bytes, length);
    if (!length) reply.code = 0;
  }
  return reply;
}
