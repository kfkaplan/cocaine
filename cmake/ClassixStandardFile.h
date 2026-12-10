#pragma once

#import <AppKit/AppKit.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

@interface ClassixFilePanel : NSPanel
@end
@implementation ClassixFilePanel
-(BOOL)canBecomeKeyWindow { return YES; }
@end

@interface ClassixFileTable : NSTableView
@end
@implementation ClassixFileTable
-(void)keyDown:(NSEvent*)event {
  if (event.keyCode == 36 || event.keyCode == 76)
    [NSApp sendAction:self.doubleAction to:self.target from:self];
  else if (event.keyCode == 53)
    [NSApp stopModalWithCode:0];
  else
    [super keyDown:event];
}
@end

@interface ClassixFileController : NSObject <NSWindowDelegate, NSTableViewDataSource,
    NSTableViewDelegate>
@property(nonatomic, strong) NSArray<NSString*>* labels;
@property(nonatomic, strong) NSTableView* table;
-(void)select:(id)sender;
-(void)cancel:(id)sender;
-(void)navigate:(NSControl*)sender;
@end

@implementation ClassixFileController
-(NSInteger)numberOfRowsInTableView:(NSTableView*)table { return self.labels.count; }
-(id)tableView:(NSTableView*)table objectValueForTableColumn:(NSTableColumn*)column
    row:(NSInteger)row { return self.labels[row]; }
-(void)select:(id)sender {
  if (self.table.selectedRow >= 0)
    [NSApp stopModalWithCode:self.table.selectedRow + 1];
}
-(void)cancel:(id)sender { [NSApp stopModalWithCode:0]; }
-(void)navigate:(NSControl*)sender { [NSApp stopModalWithCode:sender.tag]; }
-(BOOL)windowShouldClose:(id)sender { [self cancel:sender]; return NO; }
@end

static int32_t ClassixShowStandardFile(uint32_t point, const std::string& prompt,
    const std::string& folder, const std::vector<std::string>& labels, NSRect desktop)
{
  // Deliberately not NSOpenPanel: only the guest's descriptor-confined catalog
  // is present here. The UI cannot navigate or resolve a host filesystem path.
  ClassixFileController* controller = [[ClassixFileController alloc] init];
  NSMutableArray<NSString*>* rows = [NSMutableArray arrayWithCapacity:labels.size()];
  for (const auto& label : labels) {
    if (label.empty()) return 0;
    NSString* name = [[NSString alloc] initWithBytes:label.data() + 1
        length:label.size() - 1 encoding:NSMacOSRomanStringEncoding];
    if (!name) return 0;
    [rows addObject:label.front() == '+' ? [@"▸ " stringByAppendingString:name] : name];
  }
  controller.labels = rows;
  NSPanel* panel = [[ClassixFilePanel alloc] initWithContentRect:NSMakeRect(0, 0, 520, 390)
      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
      backing:NSBackingStoreBuffered defer:NO];
  panel.releasedWhenClosed = NO;
  panel.title = @"Open";
  panel.delegate = controller;
  NSString* message = [[NSString alloc] initWithBytes:prompt.data() length:prompt.size()
      encoding:NSMacOSRomanStringEncoding];
  NSString* current = [[NSString alloc] initWithBytes:folder.data() length:folder.size()
      encoding:NSUTF8StringEncoding];
  NSTextField* heading = [NSTextField labelWithString:message.length ? message : @"Open a file"];
  heading.frame = NSMakeRect(16, 356, 488, 22);
  [panel.contentView addSubview:heading];
  NSTextField* location = [NSTextField labelWithString:current ?: @"Folder"];
  location.frame = NSMakeRect(16, 328, 488, 22);
  [panel.contentView addSubview:location];
  NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 82, 488, 240)];
  scroll.hasVerticalScroller = YES;
  NSTableView* table = [[ClassixFileTable alloc] initWithFrame:scroll.bounds];
  NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:@"name"];
  column.width = 465;
  column.editable = NO;
  [table addTableColumn:column];
  table.headerView = nil;
  table.dataSource = controller;
  table.delegate = controller;
  table.target = controller;
  table.doubleAction = @selector(select:);
  table.allowsEmptySelection = YES;
  controller.table = table;
  scroll.documentView = table;
  [panel.contentView addSubview:scroll];
  auto button = [&](NSString* title, SEL action, CGFloat x, CGFloat y, CGFloat width,
                    NSInteger tag, NSString* key) {
    NSButton* control = [NSButton buttonWithTitle:title target:controller action:action];
    control.frame = NSMakeRect(x, y, width, 28);
    control.tag = tag;
    control.keyEquivalent = key;
    [panel.contentView addSubview:control];
  };
  button(@"Up", @selector(navigate:), 16, 48, 55, -1, @"");
  button(@"Classic documents", @selector(navigate:), 76, 48, 160, -2, @"");
  button(@"Application folder", @selector(navigate:), 242, 48, 160, -3, @"");
  button(@"Cancel", @selector(cancel:), 318, 12, 88, 0, @"\e");
  button(@"Open", @selector(select:), 412, 12, 92, 0, @"\r");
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
  int32_t result = 0;
  @try {
    [panel makeKeyAndOrderFront:nil];
    [panel makeFirstResponder:table];
    result = static_cast<int32_t>([NSApp runModalForWindow:panel]);
  } @finally {
    [panel orderOut:nil];
    panel.delegate = nil;
  }
  return result;
}
