#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>

#include "viewer/host_identity.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace {
uint16_t icon_be16(const uint8_t* p) {
  return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

uint32_t icon_be32(const uint8_t* p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

const ClassicResource* icon_resource(std::span<const ClassicResource> resources,
                                     uint32_t type, uint16_t id) {
  for (const auto& resource : resources)
    if (resource.type == type && resource.id == id) return &resource;
  return nullptr;
}

bool read_icon_resource(int fd, const ClassicResource& resource,
                        std::vector<uint8_t>& bytes) {
  if (resource.size > 4 * 1024 * 1024) {
    std::fprintf(stderr, "cocaine: Classic icon resource is too large\n");
    return false;
  }
  bytes.resize(resource.size);
  size_t read = 0;
  while (read < bytes.size()) {
    ssize_t n = pread(fd, bytes.data() + read, bytes.size() - read,
                      (off_t)(resource.offset + read));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      std::fprintf(stderr, "cocaine: cannot read Classic icon resource: %s\n",
                   n < 0 ? std::strerror(errno) : "unexpected end of fork");
      return false;
    }
    read += (size_t)n;
  }
  return true;
}

bool bundle_icon_id(int fd, const ClassicResource& bundle,
                    std::span<const ClassicResource> resources, uint16_t& icon_id) {
  std::vector<uint8_t> data;
  if (!read_icon_resource(fd, bundle, data)) return false;
  if (data.size() < 8) {
    std::fprintf(stderr, "cocaine: truncated Classic icon bundle\n");
    return false;
  }
  std::map<uint16_t, uint16_t> files, icons;
  size_t offset = 8;
  const size_t types = (size_t)icon_be16(data.data() + 6) + 1;
  for (size_t i = 0; i < types; ++i) {
    if (offset > data.size() || data.size() - offset < 6) {
      std::fprintf(stderr, "cocaine: truncated Classic icon bundle type list\n");
      return false;
    }
    uint32_t type = icon_be32(data.data() + offset);
    size_t count = (size_t)icon_be16(data.data() + offset + 4) + 1;
    offset += 6;
    if (count > (data.size() - offset) / 4) {
      std::fprintf(stderr, "cocaine: truncated Classic icon bundle references\n");
      return false;
    }
    for (size_t j = 0; j < count; ++j, offset += 4) {
      uint16_t local = icon_be16(data.data() + offset);
      uint16_t id = icon_be16(data.data() + offset + 2);
      if (type == 0x46524546) files[local] = id;       // FREF
      else if (type == 0x49434e23) icons[local] = id;  // ICN#
    }
  }
  for (const auto& [local, id] : files) {
    (void)local;
    const ClassicResource* fref = icon_resource(resources, 0x46524546, id);
    if (!fref) continue;
    std::vector<uint8_t> file;
    if (!read_icon_resource(fd, *fref, file)) return false;
    if (file.size() < 6) {
      std::fprintf(stderr, "cocaine: truncated Classic file reference\n");
      return false;
    }
    if (icon_be32(file.data()) != 0x4150504c) continue;  // APPL
    auto icon = icons.find(icon_be16(file.data() + 4));
    if (icon != icons.end()) {
      icon_id = icon->second;
      return true;
    }
  }
  return false;
}

}  // namespace

NSImage* classic_application_icon(NSString* path, int fd,
                                  std::span<const ClassicResource> resources) {
  if (fd < 0 || resources.empty()) return nil;
  std::array<uint8_t, 32> finder_info{};
  const ssize_t info_size = getxattr(path.fileSystemRepresentation, "com.apple.FinderInfo",
                                     finder_info.data(), finder_info.size(), 0, 0);
  const bool has_creator = info_size == (ssize_t)finder_info.size() &&
                           icon_be32(finder_info.data()) == 0x4150504c;
  const uint32_t creator = has_creator ? icon_be32(finder_info.data() + 4) : 0;
  std::vector<uint16_t> candidates;
  for (const auto& bundle : resources) {
    if (bundle.type != 0x424e444c) continue;  // BNDL
    if (has_creator) {
      std::vector<uint8_t> data;
      if (!read_icon_resource(fd, bundle, data)) continue;
      if (data.size() < 4 || icon_be32(data.data()) != creator) continue;
    }
    uint16_t id;
    if (bundle_icon_id(fd, bundle, resources, id)) candidates.push_back(id);
  }
  if (candidates.empty()) {
    for (const auto& resource : resources)
      if (resource.type == 0x49434e23 || resource.type == 0x69637323 ||
          resource.type == 0x69636e73)
        candidates.push_back(resource.id);
  }
  std::sort(candidates.begin(), candidates.end());
  candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
  if (candidates.size() != 1) {
    if (candidates.size() > 1)
      std::fprintf(stderr, "cocaine: ambiguous Classic application icon\n");
    return nil;
  }
  const uint16_t id = candidates[0];
  if (const auto* icon = icon_resource(resources, 0x69636e73, id)) {  // icns
    std::vector<uint8_t> bytes;
    if (!read_icon_resource(fd, *icon, bytes)) return nil;
    bool modern = false;
    if (bytes.size() >= 8 && icon_be32(bytes.data()) == 0x69636e73 &&
        icon_be32(bytes.data() + 4) == bytes.size()) {
      for (size_t pos = 8; pos + 8 <= bytes.size();) {
        uint32_t type = icon_be32(bytes.data() + pos);
        uint32_t size = icon_be32(bytes.data() + pos + 4);
        if (size < 8 || size > bytes.size() - pos) break;
        if (type == 0x69733332 || type == 0x696c3332 ||
            type == 0x69683332 || type == 0x69743332 ||
            type == 0x69633034 || type == 0x69633035 ||
            (type >= 0x69633037 && type <= 0x69633134) ||
            (type >= 0x69637034 && type <= 0x69637036))
          modern = true;
        pos += size;
      }
    }
    // AppKit no longer decodes the indexed representations in legacy icns.
    if (modern) {
      NSImage* image = [[NSImage alloc] initWithData:
          [NSData dataWithBytes:bytes.data() length:bytes.size()]];
      if (image && image.isValid) return image;
      std::fprintf(stderr, "cocaine: cannot decode Classic icns resource\n");
    }
  }
  const ClassicResource* mask = icon_resource(resources, 0x49434e23, id);
  const bool large = mask != nullptr;
  if (!mask) mask = icon_resource(resources, 0x69637323, id);
  if (!mask) return nil;
  const size_t side = large ? 32 : 16;
  const size_t pixels = side * side;
  std::vector<uint8_t> bits;
  if (!read_icon_resource(fd, *mask, bits)) return nil;
  if (bits.size() != pixels / 4) {
    std::fprintf(stderr, "cocaine: invalid Classic icon mask size\n");
    return nil;
  }
  const ClassicResource* color = icon_resource(resources, large ? 0x69636c38 : 0x69637338, id);
  unsigned depth = 8;
  if (!color) {
    color = icon_resource(resources, large ? 0x69636c34 : 0x69637334, id);
    depth = 4;
  }
  std::vector<uint8_t> indices;
  if (color && (!read_icon_resource(fd, *color, indices) ||
                indices.size() != pixels * depth / 8)) {
    std::fprintf(stderr, "cocaine: invalid Classic color icon size\n");
    return nil;
  }
  constexpr std::array<std::array<uint8_t, 3>, 16> palette4{{
      {255,255,255}, {252,243,5}, {255,100,2}, {221,8,6},
      {242,8,132}, {70,0,165}, {0,0,212}, {2,171,234},
      {31,183,20}, {0,100,17}, {86,44,5}, {144,113,58},
      {192,192,192}, {128,128,128}, {64,64,64}, {0,0,0}}};
  constexpr std::array<uint8_t, 10> ramps{238,221,187,170,136,119,85,68,34,17};
  NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:nil pixelsWide:(NSInteger)side pixelsHigh:(NSInteger)side
      bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
      colorSpaceName:NSDeviceRGBColorSpace bitmapFormat:NSBitmapFormatAlphaNonpremultiplied
      bytesPerRow:(NSInteger)(side * 4) bitsPerPixel:32];
  if (!bitmap.bitmapData) {
    std::fprintf(stderr, "cocaine: cannot allocate Classic application icon\n");
    return nil;
  }
  uint8_t* rgba = bitmap.bitmapData;
  for (size_t i = 0; i < pixels; ++i) {
    std::array<uint8_t, 3> rgb{};
    if (!color) {
      uint8_t value = bits[i / 8] & (0x80 >> (i % 8)) ? 0 : 255;
      rgb = {value, value, value};
    } else if (depth == 4) {
      uint8_t index = i % 2 ? indices[i / 2] & 15 : indices[i / 2] >> 4;
      rgb = palette4[index];
    } else {
      unsigned index = indices[i];
      if (index < 215) {
        rgb = {(uint8_t)(255 - 51 * (index / 36)),
               (uint8_t)(255 - 51 * ((index / 6) % 6)),
               (uint8_t)(255 - 51 * (index % 6))};
      } else if (index < 255) {
        unsigned ramp = (index - 215) / 10;
        uint8_t value = ramps[(index - 215) % 10];
        if (ramp == 3) rgb = {value, value, value};
        else rgb[ramp] = value;
      }
    }
    rgba[4 * i] = rgb[0]; rgba[4 * i + 1] = rgb[1]; rgba[4 * i + 2] = rgb[2];
    rgba[4 * i + 3] = bits[pixels / 8 + i / 8] & (0x80 >> (i % 8)) ? 255 : 0;
  }
  NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(side, side)];
  [image addRepresentation:bitmap];
  return image;
}

NSDictionary* integrated_application_registration(NSString* name, NSString* guest_path,
                                                          NSString* __strong& directory) {
  NSFileManager* files = NSFileManager.defaultManager;
  NSString* absolute_path = guest_path.isAbsolutePath ? guest_path :
      [files.currentDirectoryPath stringByAppendingPathComponent:guest_path];
  absolute_path = absolute_path.stringByStandardizingPath;
  if ([files fileExistsAtPath:absolute_path])
    return @{@"LSBundlePath": absolute_path, @"LSDisplayName": name,
             @"CFBundleName": name, @"CFBundleDisplayName": name,
             @"CFBundlePackageType": @"APPL"};
  std::fprintf(stderr, "cocaine: integrated application path is unavailable; using a temporary Dock bundle\n");
  directory = [NSTemporaryDirectory() stringByAppendingPathComponent:
      [@"cocaine-integrated-" stringByAppendingString:NSUUID.UUID.UUIDString]];
  NSString* component = [[name stringByReplacingOccurrencesOfString:@"/" withString:@"-"]
      stringByReplacingOccurrencesOfString:@":" withString:@"-"];
  while ([component lengthOfBytesUsingEncoding:NSUTF8StringEncoding] > 240) {
    NSRange last = [component rangeOfComposedCharacterSequenceAtIndex:component.length - 1];
    component = [component substringToIndex:last.location];
  }
  NSString* bundle = [directory stringByAppendingPathComponent:
      [component stringByAppendingPathExtension:@"app"]];
  NSString* contents = [bundle stringByAppendingPathComponent:@"Contents"];
  NSString* macos = [contents stringByAppendingPathComponent:@"MacOS"];
  NSError* error = nil;
  if (![files createDirectoryAtPath:macos withIntermediateDirectories:YES
                        attributes:@{NSFilePosixPermissions: @0700} error:&error]) {
    std::fprintf(stderr, "cocaine: cannot create integrated application bundle: %s\n",
                 error.localizedDescription.UTF8String);
    return nil;
  }
  NSString* executable = NSBundle.mainBundle.executablePath;
  if (!executable || ![files createSymbolicLinkAtPath:
          [macos stringByAppendingPathComponent:@"cocaine"]
          withDestinationPath:executable error:&error]) {
    std::fprintf(stderr, "cocaine: cannot link integrated application executable: %s\n",
                 executable ? error.localizedDescription.UTF8String : "unknown executable path");
    return nil;
  }
  NSDictionary* info = @{@"CFBundleExecutable": @"cocaine",
                         @"CFBundleName": name, @"CFBundleDisplayName": name,
                         @"CFBundlePackageType": @"APPL"};
  NSData* plist = [NSPropertyListSerialization dataWithPropertyList:info
      format:NSPropertyListXMLFormat_v1_0 options:0 error:&error];
  if (!plist || ![plist writeToFile:[contents stringByAppendingPathComponent:@"Info.plist"]
                            options:NSDataWritingAtomic error:&error]) {
    std::fprintf(stderr, "cocaine: cannot write integrated application metadata: %s\n",
                 error.localizedDescription.UTF8String);
    return nil;
  }
  NSMutableDictionary* registration = [info mutableCopy];
  registration[@"LSBundlePath"] = bundle;
  registration[@"LSDisplayName"] = name;
  return registration;
}

bool set_application_display_name(NSString* display_name,
                                  NSDictionary* registration) {
  if (!display_name.length) {
    std::fprintf(stderr, "cocaine: cannot set an empty integrated application name\n");
    return false;
  }
  CFBundleRef bundle = CFBundleGetBundleWithIdentifier(CFSTR("com.apple.LaunchServices"));
  if (!bundle) {
    std::fprintf(stderr, "cocaine: cannot find Launch Services for the integrated application name\n");
    return false;
  }
  using GetASN = CFTypeRef (*)();
  using SetInfo = OSStatus (*)(int, CFTypeRef, CFStringRef, CFStringRef, CFDictionaryRef*);
  // AppKit's processName does not change the menu bar's Launch Services name.
  auto get_asn = reinterpret_cast<GetASN>(
      CFBundleGetFunctionPointerForName(bundle, CFSTR("_LSGetCurrentApplicationASN")));
  auto set_info = reinterpret_cast<SetInfo>(
      CFBundleGetFunctionPointerForName(bundle, CFSTR("_LSSetApplicationInformationItem")));
  auto key = static_cast<CFStringRef*>(
      CFBundleGetDataPointerForName(bundle, CFSTR("_kLSDisplayNameKey")));
  if (registration) {
    CFBundleRef services = CFBundleGetBundleWithIdentifier(CFSTR("com.apple.HIServices"));
    using Register = OSStatus (*)(CFDictionaryRef, ProcessSerialNumber*);
    auto register_app = services ? reinterpret_cast<Register>(
        CFBundleGetFunctionPointerForName(services, CFSTR("_RegisterApplication"))) : nullptr;
    if (!register_app || !key || !*key) {
      std::fprintf(stderr, "cocaine: integrated application name registration is unavailable\n");
      return false;
    }
    OSStatus status = register_app((__bridge CFDictionaryRef)registration, nullptr);
    if (status != noErr) {
      std::fprintf(stderr, "cocaine: cannot register the integrated application name (status %d)\n",
                   (int)status);
      return false;
    }
    return true;
  }

  if (!get_asn || !set_info || !key || !*key) {
    std::fprintf(stderr, "cocaine: Launch Services display-name support is unavailable\n");
    return false;
  }
  CFTypeRef asn = get_asn();
  OSStatus status = asn ? set_info(-2, asn, *key, (__bridge CFStringRef)display_name, nullptr) : -1;
  if (status != noErr) {
    std::fprintf(stderr, "cocaine: cannot set the integrated application name (status %d)\n",
                 (int)status);
    return false;
  }
  return true;
}


namespace {
struct HostIdentity {
  __strong NSString* name = nil;
  __strong NSString* temporary_directory = nil;
  __strong NSImage* icon = nil;
  __strong id launch_observer = nil;
};

NSImage* bundle_application_icon(NSString* path) {
  NSBundle* bundle = [NSBundle bundleWithPath:path];
  id value = [bundle objectForInfoDictionaryKey:@"CFBundleIconFile"];
  if (!value) return nil;
  if (![value isKindOfClass:NSString.class] || ![value length]) {
    std::fprintf(stderr, "cocaine: invalid guest bundle icon name\n");
    return nil;
  }
  NSString* icon_name = value;
  NSString* icon_path = [bundle pathForResource:icon_name ofType:nil];
  if (!icon_path && !icon_name.pathExtension.length)
    icon_path = [bundle pathForResource:icon_name ofType:@"icns"];
  NSImage* image = icon_path ? [[NSImage alloc] initWithContentsOfFile:icon_path] : nil;
  if (!image || !image.isValid) {
    std::fprintf(stderr, "cocaine: cannot load guest bundle icon %s\n", icon_name.UTF8String);
    return nil;
  }
  return image;
}
}

NSString* host_identity_name(void* handle) {
  auto* identity = static_cast<HostIdentity*>(handle);
  return identity ? identity->name : nil;
}

extern "C" void* cocaine_host_identity_prepare(const char* executable_path) {
  if (!executable_path || !*executable_path) return nullptr;
  NSString* path = [NSFileManager.defaultManager
      stringWithFileSystemRepresentation:executable_path length:std::strlen(executable_path)];
  if (!path) {
    std::fprintf(stderr, "cocaine: cannot decode guest application path\n");
    return nullptr;
  }
  NSRange app = [path rangeOfString:@".app/"
                           options:NSBackwardsSearch | NSCaseInsensitiveSearch];
  NSString* guest_path = app.location == NSNotFound
      ? path : [path substringToIndex:app.location + app.length - 1];
  NSString* name = guest_path.lastPathComponent;
  if ([name.pathExtension.lowercaseString isEqualToString:@"app"])
    name = name.stringByDeletingPathExtension;
  if (!name.length) {
    std::fprintf(stderr, "cocaine: cannot determine guest application name\n");
    return nullptr;
  }

  auto* identity = new HostIdentity;
  identity->name = name;
  if (NSApp) {
    std::fprintf(stderr, "cocaine: guest Dock identity was requested after AppKit initialization\n");
  } else {
    NSDictionary* registration =
        integrated_application_registration(name, guest_path, identity->temporary_directory);
    if (registration) set_application_display_name(name, registration);
  }
  BOOL is_directory = NO;
  NSString* fork_owner = path;
  if ([NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&is_directory] && is_directory)
    fork_owner = [NSBundle bundleWithPath:path].executablePath ?: path;
  BOOL guest_is_directory = NO;
  if ([NSFileManager.defaultManager fileExistsAtPath:guest_path isDirectory:&guest_is_directory] &&
      guest_is_directory)
    identity->icon = bundle_application_icon(guest_path);
  const std::string fork_path = std::string(fork_owner.fileSystemRepresentation) + "/..namedfork/rsrc";
  int fd = identity->icon ? -1 : open(fork_path.c_str(), O_RDONLY);
  if (fd >= 0) {
    std::string error;
    std::vector<ClassicResource> resources;
    if (inspect_classic_fork(fd, error, &resources) != ClassicForkKind::Invalid)
      identity->icon = classic_application_icon(fork_owner, fd, resources);
    else
      std::fprintf(stderr, "cocaine: cannot inspect guest icon resources: %s\n", error.c_str());
    close(fd);
  } else if (!identity->icon && errno != ENOENT && errno != ENOATTR &&
             errno != ENOTSUP && errno != ENOTDIR) {
    std::fprintf(stderr, "cocaine: cannot open guest icon resources: %s\n", std::strerror(errno));
  }
  if (!identity->icon && [NSFileManager.defaultManager fileExistsAtPath:guest_path])
    identity->icon = [NSWorkspace.sharedWorkspace iconForFile:guest_path];
  return identity;
}

extern "C" void cocaine_host_identity_apply(void* handle) {
  auto* identity = static_cast<HostIdentity*>(handle);
  if (!identity) return;
  if (!NSApp) {
    std::fprintf(stderr, "cocaine: cannot apply guest Dock identity before AppKit initialization\n");
    return;
  }
  set_application_display_name(identity->name);
  if (identity->icon) {
    NSApp.applicationIconImage = identity->icon;
    if (!identity->launch_observer) {
      NSImage* icon = identity->icon;
      identity->launch_observer = [NSNotificationCenter.defaultCenter
          addObserverForName:NSApplicationDidFinishLaunchingNotification object:NSApp queue:nil
          usingBlock:^(NSNotification* notification) {
            NSApp.applicationIconImage = icon;
            [NSApp.dockTile display];
          }];
    }
  }
}

extern "C" void cocaine_host_identity_dispose(void* handle) {
  auto* identity = static_cast<HostIdentity*>(handle);
  if (!identity) return;
  if (identity->launch_observer)
    [NSNotificationCenter.defaultCenter removeObserver:identity->launch_observer];
  if (identity->temporary_directory) {
    NSError* error = nil;
    if (![NSFileManager.defaultManager removeItemAtPath:identity->temporary_directory error:&error] &&
        !([error.domain isEqualToString:NSCocoaErrorDomain] && error.code == NSFileNoSuchFileError))
      std::fprintf(stderr, "cocaine: cannot remove guest Dock bundle: %s\n",
                   error.localizedDescription.UTF8String);
  }
  delete identity;
}
