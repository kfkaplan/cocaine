#pragma once

#include <cstdint>
#include <cstring>
#include <string>

struct ClassixNativeFileReply {
  int32_t code = 0;
  char path[4096]{};
  uint8_t name[64]{};
};

#ifdef __OBJC__
#import <AppKit/AppKit.h>

static ClassixNativeFileReply ClassixNativeFileSelection(NSURL* url, uint32_t max_name) {
  ClassixNativeFileReply result{};
  NSData* encoded = [url.lastPathComponent.precomposedStringWithCanonicalMapping
      dataUsingEncoding:NSMacOSRomanStringEncoding allowLossyConversion:NO];
  const char* selected = url.fileSystemRepresentation;
  if (!selected || std::strlen(selected) >= sizeof(result.path) ||
      !encoded || !encoded.length || encoded.length > max_name || max_name > 63 ||
      [url.lastPathComponent containsString:@":"]) {
    result.code = -1;
    return result;
  }
  std::memcpy(result.path, selected, std::strlen(selected) + 1);
  result.name[0] = static_cast<uint8_t>(encoded.length);
  std::memcpy(result.name + 1, encoded.bytes, encoded.length);
  result.code = 1;
  return result;
}

static ClassixNativeFileReply ClassixShowNativeFile(
    bool save, const std::string& prompt, const std::string& directory,
    const std::string& suggested, const std::string& error, uint32_t max_name) {
  ClassixNativeFileReply result{};
  if (!error.empty()) {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"Cannot use this location";
    alert.informativeText = [NSString stringWithUTF8String:error.c_str()];
    [alert runModal];
  }
  NSSavePanel* panel = save ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
  panel.treatsFilePackagesAsDirectories = YES;
  if (!save) {
    NSOpenPanel* open = (NSOpenPanel*)panel;
    open.canChooseFiles = YES;
    open.canChooseDirectories = NO;
    open.allowsMultipleSelection = NO;
  }
  NSString* path = [NSString stringWithUTF8String:directory.c_str()];
  NSString* message = [[NSString alloc] initWithBytes:prompt.data()
      length:prompt.size() encoding:NSMacOSRomanStringEncoding];
  NSString* name = [[NSString alloc] initWithBytes:suggested.data()
      length:suggested.size() encoding:NSMacOSRomanStringEncoding];
  if (!path || !message || !name || max_name > 63) {
    result.code = -2;
    return result;
  }
  if (directory.size()) panel.directoryURL = [NSURL fileURLWithPath:path isDirectory:YES];
  if (message.length) panel.message = message;
  if (save && name.length) panel.nameFieldStringValue = name;
  if ([panel runModal] != NSModalResponseOK) return result;
  return ClassixNativeFileSelection(panel.URL, max_name);
}
#endif
