#pragma once

#include "macho/classic.h"

#import <Cocoa/Cocoa.h>

NSImage* classic_application_icon(NSString* path, int fd,
                                  std::span<const ClassicResource> resources);
NSDictionary* integrated_application_registration(NSString* name, NSString* guest_path,
                                                    NSString* __strong& directory);
bool set_application_display_name(NSString* name, NSDictionary* registration = nil);
NSString* host_identity_name(void* identity);

extern "C" {
void* cocaine_host_identity_prepare(const char* executable_path);
void cocaine_host_identity_apply(void* identity);
void cocaine_host_identity_dispose(void* identity);
}
