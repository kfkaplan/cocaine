#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include "viewer/host_identity.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#ifdef COCAINE_CLASSIX_TEST
#include "CommonDefinitions.h"
#endif

extern char** environ;

namespace {
void put16(std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
  bytes[offset] = value >> 8;
  bytes[offset + 1] = value;
}

void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
  put16(bytes, offset, value >> 16);
  put16(bytes, offset + 2, value);
}

bool write_classic_icon(NSString* path) {
  constexpr size_t data_start = 256, data_size = 4 + 256 + 4 + 1024;
  constexpr size_t map_start = data_start + data_size, map_size = 70;
  std::vector<uint8_t> fork(map_start + map_size);
  put32(fork, 0, data_start);
  put32(fork, 4, map_start);
  put32(fork, 8, data_size);
  put32(fork, 12, map_size);
  put32(fork, data_start, 256);
  std::fill(fork.begin() + data_start + 4 + 128,
            fork.begin() + data_start + 4 + 256, 0xff);
  put32(fork, data_start + 260, 1024);
  std::fill(fork.begin() + data_start + 264, fork.begin() + map_start, 3);
  std::memcpy(fork.data() + map_start, fork.data(), 16);
  put16(fork, map_start + 24, 28);
  put16(fork, map_start + 26, map_size);
  put16(fork, map_start + 28, 1);
  put32(fork, map_start + 30, 0x49434e23);
  put16(fork, map_start + 36, 18);
  put32(fork, map_start + 38, 0x69636c38);
  put16(fork, map_start + 44, 30);
  put16(fork, map_start + 46, 128);
  put16(fork, map_start + 48, 0xffff);
  put16(fork, map_start + 58, 128);
  put16(fork, map_start + 60, 0xffff);
  put32(fork, map_start + 62, 260);
  NSString* fork_path = [path stringByAppendingPathComponent:@"..namedfork/rsrc"];
  const int fd = open(fork_path.fileSystemRepresentation, O_WRONLY | O_CREAT, 0600);
  if (fd < 0) return false;
  const bool ok = write(fd, fork.data(), fork.size()) == (ssize_t)fork.size();
  close(fd);
  return ok;
}

bool write_bundle_icon(NSString* app, bool include_icon, bool include_extension) {
  NSDictionary* info = @{@"CFBundleIdentifier": @"cocaine.identity.test",
                         @"CFBundleExecutable": @"Executable",
                         @"CFBundlePackageType": @"APPL",
                         @"CFBundleIconFile": include_extension ? @"GuestIcon.icns" : @"GuestIcon"};
  NSError* error = nil;
  NSData* plist = [NSPropertyListSerialization dataWithPropertyList:info
      format:NSPropertyListXMLFormat_v1_0 options:0 error:&error];
  if (!plist || ![plist writeToFile:[app stringByAppendingPathComponent:@"Contents/Info.plist"]
                            options:NSDataWritingAtomic error:&error]) return false;
  if (!include_icon) return true;
  NSString* resources = [app stringByAppendingPathComponent:@"Contents/Resources"];
  if (![NSFileManager.defaultManager createDirectoryAtPath:resources
      withIntermediateDirectories:YES attributes:nil error:&error]) return false;
  NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:nil pixelsWide:128 pixelsHigh:128 bitsPerSample:8
      samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
      bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:512 bitsPerPixel:32];
  if (!bitmap.bitmapData) return false;
  for (size_t i = 0; i < 128 * 128; ++i) {
    bitmap.bitmapData[4 * i] = 255;
    bitmap.bitmapData[4 * i + 1] = 0;
    bitmap.bitmapData[4 * i + 2] = 0;
    bitmap.bitmapData[4 * i + 3] = 255;
  }
  NSData* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
  if (!png) return false;
  std::vector<uint8_t> icon(16 + png.length);
  put32(icon, 0, 0x69636e73);  // icns
  put32(icon, 4, (uint32_t)icon.size());
  put32(icon, 8, 0x69633037);  // ic07, 128x128
  put32(icon, 12, (uint32_t)png.length + 8);
  std::memcpy(icon.data() + 16, png.bytes, png.length);
  NSData* data = [NSData dataWithBytes:icon.data() length:icon.size()];
  return [data writeToFile:[resources stringByAppendingPathComponent:@"GuestIcon.icns"]
                    options:NSDataWritingAtomic error:&error];
}

bool run_classix_head(const char* executable, const char* probe, NSString* app) {
  int input[2], output[2], report[2];
  if (pipe(input) != 0) return false;
  if (pipe(output) != 0) {
    close(input[0]);
    close(input[1]);
    return false;
  }
  if (pipe(report) != 0) {
    close(input[0]); close(input[1]); close(output[0]); close(output[1]);
    return false;
  }
  std::string read_fd = std::to_string(input[0]), write_fd = std::to_string(output[1]);
  std::string head = executable, guest = app.fileSystemRepresentation;
  char* args[] = {head.data(), read_fd.data(), write_fd.data(), guest.data(), nullptr};
  std::vector<std::string> environment;
  for (char** entry = environ; *entry; ++entry)
    if (std::strncmp(*entry, "DYLD_INSERT_LIBRARIES=", 22) != 0 &&
        std::strncmp(*entry, "COCAINE_TEST_MENU_FD=", 21) != 0)
      environment.emplace_back(*entry);
  environment.emplace_back(std::string("DYLD_INSERT_LIBRARIES=") + probe);
  environment.emplace_back("COCAINE_TEST_MENU_FD=" + std::to_string(report[1]));
  std::vector<char*> envp;
  for (std::string& entry : environment) envp.push_back(entry.data());
  envp.push_back(nullptr);
  pid_t pid = 0;
  int result = posix_spawn(&pid, head.c_str(), nullptr, nullptr, args, envp.data());
  close(input[0]);
  close(output[1]);
  close(report[1]);
  bool ok = false;
  if (result == 0) {
    for (int i = 0; i < 100; ++i) {
      NSRunningApplication* running = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
      if ([running.localizedName isEqualToString:@"Classic Sample"] &&
          [running.bundleURL.path.stringByResolvingSymlinksInPath
              isEqualToString:app.stringByResolvingSymlinksInPath]) {
        auto read_menu = [&](const char* event) {
          pollfd ready{report[0], POLLIN, 0};
          if (poll(&ready, 1, 5000) <= 0) return false;
          char buffer[1024] = {};
          const ssize_t count = read(report[0], buffer, sizeof buffer - 1);
          const std::string expected = std::string(event) +
              "\tClassic Sample\tClassic Sample\tClassic Sample\tClassic Sample"
              "\tClassic Sample\tClassic Sample\n";
          if (count <= 0 || std::string(buffer, count) != expected) {
            std::fprintf(stderr, "incorrect Classix menu after %s: %s\n", event, buffer);
            return false;
          }
          return true;
        };
        ok = read_menu("finish");
#ifdef COCAINE_CLASSIX_TEST
        if (ok) {
          const auto message = InterfaceLib::IPCMessage::ClearMenus;
          if (write(input[1], &message, sizeof message) != sizeof message ||
              write(input[1], "DONE", 4) != 4) {
            ok = false;
          } else {
            pollfd ready{output[0], POLLIN, 0};
            char response[4];
            ok = poll(&ready, 1, 5000) > 0 && read(output[0], response, sizeof response) == 4 &&
                 std::memcmp(response, "DONE", 4) == 0 && read_menu("clear");
          }
        }
        auto set_menu_hidden = [&](bool hidden) {
          const auto message = InterfaceLib::IPCMessage::SetMenuBarHidden;
          if (write(input[1], &message, sizeof message) != sizeof message ||
              write(input[1], &hidden, sizeof hidden) != sizeof hidden ||
              write(input[1], "DONE", 4) != 4)
            return false;
          pollfd output_ready{output[0], POLLIN, 0};
          char response[4];
          if (poll(&output_ready, 1, 5000) <= 0 ||
              read(output[0], response, sizeof response) != 4 ||
              std::memcmp(response, "DONE", 4) != 0)
            return false;
          pollfd report_ready{report[0], POLLIN, 0};
          char line[64] = {};
          if (poll(&report_ready, 1, 5000) <= 0 ||
              read(report[0], line, sizeof line - 1) <= 0)
            return false;
          unsigned long long value = 0;
          if (std::sscanf(line, "presentation\t%llu", &value) != 1)
            return false;
          const auto options = static_cast<NSApplicationPresentationOptions>(value);
          const bool menu_hidden = (options & NSApplicationPresentationHideMenuBar) != 0;
          const bool dock_hidden = (options & NSApplicationPresentationHideDock) != 0;
          return menu_hidden == hidden && dock_hidden == hidden;
        };
        if (ok)
          ok = set_menu_hidden(true) && set_menu_hidden(false);
#endif
        break;
      }
      if (waitpid(pid, nullptr, WNOHANG) == pid) {
        pid = 0;
        break;
      }
      usleep(50000);
    }
    if (pid) {
      kill(pid, SIGTERM);
      while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
    }
  } else {
    std::fprintf(stderr, "cannot start Classix UI head: %s\n", std::strerror(result));
  }
  close(input[1]);
  close(output[0]);
  close(report[0]);
  return ok;
}
}

int main(int argc, char** argv) {
  @autoreleasepool {
    const bool head = argc == 4 && std::strcmp(argv[1], "head") == 0;
    const bool classic = head || (argc == 2 && std::strcmp(argv[1], "classic") == 0);
    const bool bundle_icon = argc == 2 &&
        (std::strcmp(argv[1], "bundle-icon") == 0 ||
         std::strcmp(argv[1], "bundle-executable-icon") == 0);
    const bool missing_icon = argc == 2 && std::strcmp(argv[1], "bundle-missing-icon") == 0;
    NSFileManager* files = NSFileManager.defaultManager;
    NSString* directory = [NSTemporaryDirectory() stringByAppendingPathComponent:
        [@"cocaine-identity-test-" stringByAppendingString:NSUUID.UUID.UUIDString]];
    NSError* error = nil;
    NSString* app = [directory stringByAppendingPathComponent:
        classic ? @"Classic Sample" : @"Leopard Sample.app"];
    NSString* executable = classic ? app : [app stringByAppendingPathComponent:@"Contents/MacOS/Executable"];
    if (![files createDirectoryAtPath:executable.stringByDeletingLastPathComponent
          withIntermediateDirectories:YES attributes:nil error:&error] ||
        ![files createFileAtPath:executable contents:[NSData data] attributes:nil]) return 1;
    if (classic && !write_classic_icon(executable)) {
      const int error_code = errno;
      std::fprintf(stderr, "cannot create Classic resource fork: %s\n", std::strerror(error_code));
      [files removeItemAtPath:directory error:nil];
      return error_code == ENOTSUP ? 77 : 1;
    }
    if ((bundle_icon || missing_icon) &&
        !write_bundle_icon(app, bundle_icon,
                           std::strcmp(argv[1], "bundle-executable-icon") == 0)) {
      std::fprintf(stderr, "cannot create guest bundle icon fixture\n");
      [files removeItemAtPath:directory error:nil];
      return 1;
    }

    if (head) {
      bool ok = run_classix_head(argv[2], argv[3], executable);
      if (!ok) std::fprintf(stderr, "Classix UI head did not register the guest identity\n");
      if (![files removeItemAtPath:directory error:&error]) return 1;
      return ok ? 0 : 1;
    }

    __block NSString* name_at_init = nil;
    __block NSURL* path_at_init = nil;
    Method init = class_getInstanceMethod(NSApplication.class, @selector(init));
    IMP original = method_getImplementation(init);
    IMP observed = imp_implementationWithBlock(^id(id application) {
      name_at_init = NSRunningApplication.currentApplication.localizedName;
      path_at_init = NSRunningApplication.currentApplication.bundleURL;
      return reinterpret_cast<id (*)(id, SEL)>(original)(application, @selector(init));
    });
    method_setImplementation(init, observed);
    __block NSString* requested_icon_path = nil;
    __block NSImage* assigned_icon = nil;
    __block unsigned icon_assignments = 0;
    NSImage* expected_icon = [[NSImage alloc] initWithSize:NSMakeSize(16, 16)];
    Method workspace_icon = class_getInstanceMethod(NSWorkspace.class, @selector(iconForFile:));
    IMP workspace_original = method_getImplementation(workspace_icon);
    IMP workspace_observed = imp_implementationWithBlock(^NSImage*(id workspace, NSString* file) {
      requested_icon_path = file;
      return expected_icon;
    });
    __block NSString* name_at_icon_lookup = nil;
    __block NSURL* path_at_icon_lookup = nil;
    Method bundle_resource = class_getInstanceMethod(NSBundle.class, @selector(pathForResource:ofType:));
    IMP bundle_resource_original = method_getImplementation(bundle_resource);
    IMP bundle_resource_observed = imp_implementationWithBlock(
        ^NSString*(NSBundle* bundle, NSString* resource, NSString* type) {
          if ([bundle.bundlePath isEqualToString:app] && [resource hasPrefix:@"GuestIcon"]) {
            name_at_icon_lookup = NSRunningApplication.currentApplication.localizedName;
            path_at_icon_lookup = NSRunningApplication.currentApplication.bundleURL;
          }
          return reinterpret_cast<NSString* (*)(id, SEL, NSString*, NSString*)>(
              bundle_resource_original)(bundle, @selector(pathForResource:ofType:), resource, type);
        });
    Method set_icon = class_getInstanceMethod(NSApplication.class, @selector(setApplicationIconImage:));
    IMP set_icon_original = method_getImplementation(set_icon);
    IMP set_icon_observed = imp_implementationWithBlock(^(id application, NSImage* icon) {
      assigned_icon = icon;
      ++icon_assignments;
      reinterpret_cast<void (*)(id, SEL, NSImage*)>(set_icon_original)(
          application, @selector(setApplicationIconImage:), icon);
    });
    if (!classic) {
      method_setImplementation(workspace_icon, workspace_observed);
      method_setImplementation(set_icon, set_icon_observed);
    }
    if (bundle_icon) method_setImplementation(bundle_resource, bundle_resource_observed);
    NSString* selected = argc == 2 &&
        (std::strcmp(argv[1], "bundle") == 0 || std::strcmp(argv[1], "bundle-icon") == 0 ||
         std::strcmp(argv[1], "bundle-missing-icon") == 0) ? app : executable;
    void* identity = cocaine_host_identity_prepare(selected.fileSystemRepresentation);
    if (bundle_icon) method_setImplementation(bundle_resource, bundle_resource_original);
    if (!classic) method_setImplementation(workspace_icon, workspace_original);
    [NSApplication sharedApplication];
    cocaine_host_identity_apply(identity);
    if (bundle_icon) {
      [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
      [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:NO block:^(NSTimer* timer) {
        [NSApp stop:nil];
        [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
            location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil
            subtype:0 data1:0 data2:0] atStart:NO];
      }];
      [NSApp run];
    }
    if (!classic) method_setImplementation(set_icon, set_icon_original);
    method_setImplementation(init, original);
    imp_removeBlock(observed);
    imp_removeBlock(workspace_observed);
    imp_removeBlock(set_icon_observed);
    imp_removeBlock(bundle_resource_observed);

    NSString* expected_name = classic ? @"Classic Sample" : @"Leopard Sample";
    bool ok = identity && [name_at_init isEqualToString:expected_name] &&
        [path_at_init.path.stringByResolvingSymlinksInPath
            isEqualToString:app.stringByResolvingSymlinksInPath];
    if (classic) {
      CGImageRef image = [NSApp.applicationIconImage CGImageForProposedRect:nil context:nil hints:nil];
      NSBitmapImageRep* bitmap = image ? [[NSBitmapImageRep alloc] initWithCGImage:image] : nil;
      NSColor* color = [[bitmap colorAtX:0 y:0] colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
      if (!color || color.redComponent < 0.9 || color.greenComponent < 0.9 ||
          color.blueComponent < 0.25 || color.blueComponent > 0.7 || color.alphaComponent < 0.9)
        std::fprintf(stderr, "incorrect Classic icon color: %s\n", color.description.UTF8String ?: "(null)");
      ok = ok && color && color.redComponent >= 0.9 && color.greenComponent >= 0.9 &&
          color.blueComponent >= 0.25 && color.blueComponent <= 0.7 && color.alphaComponent >= 0.9;
    } else if (bundle_icon) {
      CGImageRef image = [assigned_icon CGImageForProposedRect:nil context:nil hints:nil];
      NSBitmapImageRep* bitmap = image ? [[NSBitmapImageRep alloc] initWithCGImage:image] : nil;
      NSColor* color = [[bitmap colorAtX:bitmap.pixelsWide / 2 y:bitmap.pixelsHigh / 2]
          colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace];
      ok = ok && icon_assignments >= 2 && !requested_icon_path && color && color.redComponent > 0.9 &&
          color.greenComponent < 0.25 && color.blueComponent < 0.1 && color.alphaComponent > 0.9 &&
          [name_at_icon_lookup isEqualToString:expected_name] &&
          [path_at_icon_lookup.path.stringByResolvingSymlinksInPath
              isEqualToString:app.stringByResolvingSymlinksInPath];
      if (!color || !ok)
        std::fprintf(stderr, "incorrect unbadged guest icon: %s assignments=%u lookup=%s path=%s\n",
                     color.description.UTF8String ?: "(null)", icon_assignments,
                     name_at_icon_lookup.UTF8String ?: "(null)",
                     path_at_icon_lookup.path.UTF8String ?: "(null)");
    } else {
      ok = ok && expected_icon && assigned_icon == expected_icon &&
          [requested_icon_path isEqualToString:app];
    }
    if (!ok)
      std::fprintf(stderr, "incorrect guest identity: name=%s path=%s\n",
                   name_at_init.UTF8String ?: "(null)", path_at_init.path.UTF8String ?: "(null)");
    cocaine_host_identity_dispose(identity);
    if (![files removeItemAtPath:directory error:&error]) {
      std::fprintf(stderr, "cannot remove test directory: %s\n", error.localizedDescription.UTF8String);
      return 1;
    }
    return ok ? 0 : 1;
  }
}
