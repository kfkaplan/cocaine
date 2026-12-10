#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace {
using MethodImpl = void (*)(id, SEL);
MethodImpl original_finish;
MethodImpl original_clear;
MethodImpl original_set_menu_hidden;

void report_menu(id application, const char* event) {
  const char* fd_value = std::getenv("COCAINE_TEST_MENU_FD");
  if (!fd_value) return;
  NSMenuItem* item = [[application mainMenu] itemAtIndex:0];
  NSString* display = NSRunningApplication.currentApplication.localizedName;
  NSString* bundle_name = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleName"];
  NSString* bundle_display_name =
      [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleDisplayName"];
  char line[1024];
  const int count = std::snprintf(line, sizeof line, "%s\t%s\t%s\t%s\t%s\t%s\t%s\n", event,
                                  item.title.UTF8String ?: "",
                                  item.submenu.title.UTF8String ?: "",
                                  display.UTF8String ?: "",
                                  NSProcessInfo.processInfo.processName.UTF8String ?: "",
                                  bundle_name.UTF8String ?: "",
                                  bundle_display_name.UTF8String ?: "");
  if (count > 0 && count < (int)sizeof line)
    (void)write(std::atoi(fd_value), line, count);
}

void finish(id application, SEL selector) {
  original_finish(application, selector);
  report_menu(application, "finish");
}

void clear(id application, SEL selector) {
  original_clear(application, selector);
  report_menu(application, "clear");
}

void set_menu_hidden(id application, SEL selector) {
  original_set_menu_hidden(application, selector);
  const char* fd_value = std::getenv("COCAINE_TEST_MENU_FD");
  if (!fd_value) return;
  char line[64];
  const int count = std::snprintf(line, sizeof line, "presentation\t%llu\n",
      static_cast<unsigned long long>([application presentationOptions]));
  if (count > 0 && count < (int)sizeof line)
    (void)write(std::atoi(fd_value), line, count);
}
}

@interface CocaineClassixMenuProbe : NSObject
@end

@implementation CocaineClassixMenuProbe
+ (void)load {
  Class application = objc_getClass("CXILApplication");
  Method finish_method = class_getInstanceMethod(application, @selector(finishLaunching));
  Method clear_method = class_getInstanceMethod(application, NSSelectorFromString(@"clearMenus"));
  Method hidden_method = class_getInstanceMethod(application, NSSelectorFromString(@"setMenuBarHidden"));
  if (!finish_method || !clear_method || !hidden_method) return;
  original_finish = reinterpret_cast<MethodImpl>(method_setImplementation(finish_method, (IMP)finish));
  original_clear = reinterpret_cast<MethodImpl>(method_setImplementation(clear_method, (IMP)clear));
  original_set_menu_hidden =
      reinterpret_cast<MethodImpl>(method_setImplementation(hidden_method, (IMP)set_menu_hidden));
}
@end
