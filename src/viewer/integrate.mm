// The viewer's macOS-integrated mode for ordinary Leopard guests
// (COCAINE_INTEGRATED=1): each guest window is a native macOS window. Every
// guest program publishes its own windows' backing stores, the pixels
// Leopard's controls were drawn into, as each window is flushed
// (src/kernel/window_bridge.cpp), with a description of its frame from the
// program's menu bridge (src/kernel/menu_bridge.cpp). A titled window gets
// the Mac's own title bar in place of the guest's; others are borderless,
// with their real transparency. Close, move and resize on the Mac are asked
// of the guest, so its idea of each window keeps up. The guest's composed
// desktop is shown only when a fullscreen program captures it. A guest
// Python helper (windows_guest.py) streams the window list: which windows
// are on screen, their order, levels and titles. Input goes back down the
// ordinary input pipe in guest display coordinates worked out from the
// guest window's own position, so the Mac is free to put the native window
// anywhere: when the guest starts dragging a window, its drag is undone and
// the Mac drags the native window instead.

#include "viewer/integrate.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

#include <fcntl.h>
#include <dirent.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "viewer/clipboard.h"
#include "viewer/host_identity.h"
#include "viewer/viewer.h"

extern char** environ;

namespace {
const char kGuestScript[] =
#include "windows_guest.inc"
;

// Starts this same program again to run the window list helper as a guest
// program, the way the clipboard bridge runs its helper. The helper's output
// comes back on the returned descriptor.
int spawn_window_bridge(const std::string& self, const std::string& sysroot,
                        const std::string& session, bool powerpc, pid_t& child) {
  const std::string python = sysroot + "/usr/bin/python2.5";
  if (access(python.c_str(), X_OK) != 0) {
    fprintf(stderr, "cocaine: integrated windows need Leopard's Python 2.5 at %s\n", python.c_str());
    return -1;
  }
  int out[2] = {-1, -1};
  if (pipe(out) != 0) {
    fprintf(stderr, "cocaine: integrated window bridge pipe: %s\n", strerror(errno));
    return -1;
  }
  std::vector<std::string> args = {self, "--sysroot", sysroot, "--arch", powerpc ? "ppc" : "i386",
                                   "--env", "PYTHONDONTWRITEBYTECODE=1"};
  if (!session.empty()) {
    args.push_back("--session");
    args.push_back(session);
  }
  args.insert(args.end(), {"--", python, "-c", kGuestScript});
  std::vector<char*> argv;
  for (std::string& arg : args) argv.push_back(arg.data());
  argv.push_back(nullptr);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
  posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDERR_FILENO);
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_CLOEXEC_DEFAULT);
  const int rc = posix_spawn(&child, self.c_str(), &actions, &attr, argv.data(), environ);
  posix_spawnattr_destroy(&attr);
  posix_spawn_file_actions_destroy(&actions);
  close(out[1]);
  if (rc != 0) {
    fprintf(stderr, "cocaine: cannot start the integrated window bridge: %s\n", strerror(rc));
    close(out[0]);
    child = -1;
    return -1;
  }
  fcntl(out[0], F_SETFD, FD_CLOEXEC);
  fcntl(out[0], F_SETFL, O_NONBLOCK);
  return out[0];
}
}  // namespace

@class CocaineIntegrateController;

// Borderless windows refuse key and main status unless asked to take them.
@interface CocaineIntegratedHostWindow : NSWindow
@end
@implementation CocaineIntegratedHostWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
@end

// A guest utility window (an inspector, a palette) as a Mac panel.
@interface CocaineIntegratedHostPanel : NSPanel
@end
@implementation CocaineIntegratedHostPanel
- (BOOL)canBecomeKeyWindow { return YES; }
@end

// Shows one guest window's own pixels and hands its input to the controller,
// which turns it into guest display coordinates. The pixels are a sublayer
// filling the view: while the Mac resizes the window the last picture is
// scaled to it, as the desktop viewer scales the display, until the guest
// has drawn the new size.
@interface CocaineIntegratedView : NSView {
 @public
  __weak CocaineIntegrateController* controller;
  uint32_t guestWindow;
  CALayer* picture;
  NSSize pictureSize;
}
- (void)placePicture;
@end

namespace {
// The view showing a captured (fullscreen) guest display, not a window.
constexpr uint32_t kCaptureView = UINT32_MAX;

// One guest window shown as a native window.
struct HostWindow {
  NSWindow* window = nil;
  CocaineIntegratedView* view = nil;
  const IntegratedSurfaceHeader* surface = nullptr;  // its published pixels
  size_t mapped = 0;
  uint32_t sequence = 0;      // the surface's, as last shown
  uint32_t displayFrame = 0;  // the display's, as last shown (direct windows)
  pid_t owner = 0;
  int32_t layer = 0;
  int32_t guestX = 0, guestY = 0;      // where the guest has it now, as followed
  int32_t listX = 0, listY = 0;        // where the window list last put it
  int32_t surfaceX = 0, surfaceY = 0;  // where its last published pixels put it
  uint32_t width = 0, height = 0;      // its whole frame, guest pixels
  // Its frame as the guest program describes it (IntegratedWindowFrame).
  bool framed = false;
  uint32_t frame = 0, title = 0, parent = 0;
  bool chrome = false;     // the native window has the Mac's own title bar
  double firstPixels = 0;  // to stop waiting for the description
  // Moves and resizes asked of the guest, and what they should come to.
  int32_t expectX = 0, expectY = 0;
  double expectUntil = 0;
  // Every place asked of it lately, with when: a report of any of them is
  // the guest doing as asked, however late or out of order it comes.
  struct Asked {
    int32_t x, y;
    double at;
  };
  std::vector<Asked> asked;
  // Every place its published pixels have put it lately: the window list,
  // which lags, reporting one of them is old news, not a move back.
  std::vector<Asked> surfaced;
  bool movedUnseen = false;  // the guest moved it before it was first shown
  double userMoved = 0;  // when the person last moved the native window
  uint32_t expectW = 0, expectH = 0;
  double expectSizeUntil = 0;
  bool mirrorMove = false, mirrorSize = false;  // the Mac moved or resized it
  double lastSent = 0;
};

double now_seconds() { return CFAbsoluteTimeGetCurrent(); }

// The guest display lies one to one over the Mac's main (menu bar) screen.
NSRect main_screen_frame() {
  return NSScreen.screens.count ? NSScreen.screens[0].frame : NSMakeRect(0, 0, 1280, 800);
}

void send_record(const std::array<int32_t, 6>& record) {
  const int32_t words[6] = {record[0], record[1], record[2], record[3], record[4], record[5]};
  send_viewer_input(words);
}
}  // namespace

@interface CocaineIntegrateController : NSObject <NSMenuDelegate, NSWindowDelegate> {
 @public
  pid_t writer, helper;
  int helperOutput;
  std::string session;
  std::string pending;                           // helper bytes not yet a whole line
  std::vector<IntegratedGuestWindow> gathering;  // between "S" and "E"
  bool inSnapshot;
  std::vector<IntegratedGuestWindow> shown;      // the last list, front to back
  std::map<uint32_t, HostWindow>* windows;       // by guest window id
  std::vector<uint32_t>* lastOrder;
  bool activated, helperGone;
  std::string menuDirectory, menuPath, menuText;
  IntegratedMenus guestMenus;
  NSString* appName;
  bool trackingMenu;
  int menuSocket;
  int programmatic;  // native windows being moved by this code, not the user
  // The guest's composed display, for windows drawn straight to it and for
  // a display a fullscreen program has captured.
  const DisplayFileHeader* display;
  const uint8_t* displayPixels;
  size_t displayCapacity;
  NSWindow* captureWindow;
  CocaineIntegratedView* captureView;
  uint32_t captureFrame;
  bool captured;
  // The active guest program's system UI mode and options (Leopard's full
  // screen), and the presentation options last set from them.
  uint32_t guestUIMode, guestUIOptions;
  NSApplicationPresentationOptions presented;
  bool holding;  // the Mac's pointer is hidden and held for the guest
  // A mouse button held in a native window.
  uint32_t downWindow;
  int32_t downGuestX, downGuestY, downSurfaceX, downSurfaceY;  // the window then
  int32_t downPointX, downPointY;                              // the click, guest pixels
  NSPoint downScreen;
  bool nativeDrag;
  // Input held back until the guest has brought a window to the front.
  std::vector<std::array<int32_t, 6>>* queued;
  uint32_t waitingWindow;
  int32_t waitingX, waitingY;
  double waitingUntil;
}
- (void)tick:(NSTimer*)timer;
- (void)quit:(id)sender;
- (void)hold:(bool)hold;
- (void)selectGuestMenu:(NSMenuItem*)sender;
- (void)input:(uint32_t)kind event:(NSEvent*)event view:(CocaineIntegratedView*)view;
@end

@implementation CocaineIntegratedView
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
// Never a place to drag the window from: AppKit's default says yes for a
// view that isn't opaque, and the Mac then moved a borderless window (iMovie
// HD's) by any press, before the guest saw a drag. A guest's own move of
// its window is handed to the Mac where it starts (input:).
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)placePicture {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  picture.frame = self.bounds;
  if (guestWindow != kCaptureView)
    picture.magnificationFilter = NSEqualSizes(self.bounds.size, pictureSize) ? kCAFilterNearest
                                                                              : kCAFilterLinear;
  [CATransaction commit];
}
- (void)setFrameSize:(NSSize)size {
  [super setFrameSize:size];
  [self placePicture];
}
- (void)keyDown:(NSEvent*)event { [controller input:10 event:event view:self]; }
- (void)keyUp:(NSEvent*)event { [controller input:11 event:event view:self]; }
- (void)flagsChanged:(NSEvent*)event { [controller input:12 event:event view:self]; }
- (void)mouseDown:(NSEvent*)event { [controller input:1 event:event view:self]; }
- (void)mouseUp:(NSEvent*)event { [controller input:2 event:event view:self]; }
- (void)rightMouseDown:(NSEvent*)event { [controller input:3 event:event view:self]; }
- (void)rightMouseUp:(NSEvent*)event { [controller input:4 event:event view:self]; }
- (void)mouseMoved:(NSEvent*)event { [controller input:5 event:event view:self]; }
- (void)mouseDragged:(NSEvent*)event { [controller input:6 event:event view:self]; }
- (void)rightMouseDragged:(NSEvent*)event { [controller input:7 event:event view:self]; }
- (void)scrollWheel:(NSEvent*)event { [controller input:22 event:event view:self]; }
@end

@implementation CocaineIntegrateController {
  double scrollRestX, scrollRestY;  // saved-up fine scrolling (whole lines go)
  double moveRestX, moveRestY;      // saved-up fractions of pointer movement
}
- (instancetype)init {
  if ((self = [super init])) {
    windows = new std::map<uint32_t, HostWindow>();
    lastOrder = new std::vector<uint32_t>();
    queued = new std::vector<std::array<int32_t, 6>>();
    menuSocket = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (menuSocket < 0) fprintf(stderr, "cocaine: menu input socket: %s\n", strerror(errno));
    else fcntl(menuSocket, F_SETFD, FD_CLOEXEC);
  }
  return self;
}
- (void)dealloc {
  for (auto& entry : *windows)
    if (entry.second.surface) munmap((void*)entry.second.surface, entry.second.mapped);
  delete windows;
  delete lastOrder;
  delete queued;
  if (menuSocket >= 0) close(menuSocket);
}
- (void)quit:(id)sender {
  // The user quit the guest program from the Mac: end the whole run, the way
  // closing the desktop viewer's window does (a kind-0 record).
  [self hold:false];
  const int32_t closed[6] = {0, 0, 0, 0, 0, 0};
  (void)write(STDOUT_FILENO, closed, sizeof closed);
  [NSApp terminate:nil];
}

// Sends a datagram to a guest program's menu input socket.
- (bool)sendToGuest:(const std::string&)path bytes:(const void*)bytes length:(size_t)length {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (menuSocket < 0 || path.size() >= sizeof address.sun_path) {
    fprintf(stderr, "cocaine: integrated input channel is unavailable\n");
    return false;
  }
  memcpy(address.sun_path, path.c_str(), path.size() + 1);
  if (sendto(menuSocket, bytes, length, 0, (sockaddr*)&address, sizeof address) != (ssize_t)length) {
    fprintf(stderr, "cocaine: integrated input request: %s\n", strerror(errno));
    return false;
  }
  return true;
}

// Asks the program owning a window to do something with it (integrate.h).
- (bool)request:(uint32_t)request window:(uint32_t)wid argument:(uint32_t)argument {
  const auto found = windows->find(wid);
  if (found == windows->end() || found->second.owner <= 0) return false;
  const uint32_t words[3] = {request, wid, argument};
  return [self sendToGuest:integrated_menu_path(session, found->second.owner) + ".input"
                     bytes:words length:sizeof words];
}

- (void)selectGuestMenu:(NSMenuItem*)sender {
  const uint32_t request[2] = {guestMenus.revision, (uint32_t)sender.tag};
  [self sendToGuest:menuPath + ".input" bytes:request length:sizeof request];
}

- (void)menuWillOpen:(NSMenu*)menu { trackingMenu = true; }
- (void)menuDidClose:(NSMenu*)menu { trackingMenu = false; }

- (void)refreshMenus {
  if (menuDirectory.empty() || trackingMenu) return;
  DIR* directory = opendir(menuDirectory.c_str());
  if (!directory) {
    if (errno != ENOENT) fprintf(stderr, "cocaine: cannot read menu directory: %s\n", strerror(errno));
    return;
  }
  std::string chosenPath, chosenText;
  IntegratedMenus chosen;
  timespec newest{};
  while (dirent* entry = readdir(directory)) {
    int pid = 0, consumed = 0;
    if (sscanf(entry->d_name, "menus-%d%n", &pid, &consumed) != 1 ||
        entry->d_name[consumed] || pid <= 0 || kill(pid, 0) != 0) continue;
    const std::string path = menuDirectory + "/" + entry->d_name;
    const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0) continue;
    struct stat info{};
    std::string text;
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0 &&
        info.st_size <= 1024 * 1024) {
      text.resize((size_t)info.st_size);
      size_t have = 0;
      while (have < text.size()) {
        const ssize_t count = read(fd, text.data() + have, text.size() - have);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        have += (size_t)count;
      }
      if (have != text.size()) text.clear();
    }
    close(fd);
    IntegratedMenus menus;
    if (!parse_integrated_menus(text, menus)) {
      fprintf(stderr, "cocaine: invalid integrated menu snapshot\n");
      continue;
    }
    if (!menus.active || menus.items.empty()) continue;
    if (!chosenPath.empty() &&
        (info.st_mtimespec.tv_sec < newest.tv_sec ||
         (info.st_mtimespec.tv_sec == newest.tv_sec && info.st_mtimespec.tv_nsec <= newest.tv_nsec)))
      continue;
    newest = info.st_mtimespec;
    chosenPath = path;
    chosenText = std::move(text);
    chosen = std::move(menus);
  }
  closedir(directory);
  guestUIMode = chosenPath.empty() ? 0 : chosen.ui_mode;
  guestUIOptions = chosenPath.empty() ? 0 : chosen.ui_options;
  [self updatePresentation];
  if (chosenPath.empty() || (chosenPath == menuPath && chosenText == menuText)) return;
  menuPath = std::move(chosenPath);
  menuText = std::move(chosenText);
  guestMenus = std::move(chosen);
  NSMenu* bar = [[NSMenu alloc] initWithTitle:@""];
  bar.autoenablesItems = NO;
  std::map<uint32_t, NSMenuItem*> items;
  for (const auto& record : guestMenus.items) {
    NSMenu* parent = bar;
    if (record.parent) {
      NSMenuItem* owner = items[record.parent];
      if (!owner.submenu) {
        owner.submenu = [[NSMenu alloc] initWithTitle:owner.title];
        owner.submenu.autoenablesItems = NO;
        owner.submenu.delegate = self;
      }
      parent = owner.submenu;
    }
    NSString* title = [[NSString alloc] initWithBytes:record.title.data()
                                               length:record.title.size()
                                             encoding:NSUTF8StringEncoding];
    if (!title) {
      fprintf(stderr, "cocaine: invalid UTF-8 in integrated menu title\n");
      return;
    }
    // The first root is the guest application menu, including Carbon's Apple menu.
    if (!record.parent && !bar.numberOfItems) title = appName;
    NSMenuItem* item = nil;
    if (record.flags & kIntegratedMenuSeparator) item = NSMenuItem.separatorItem;
    else {
      const unichar key = (unichar)record.key;
      NSString* equivalent = key ? [NSString stringWithCharacters:&key length:1] : @"";
      item = [[NSMenuItem alloc] initWithTitle:title action:@selector(selectGuestMenu:)
                                keyEquivalent:equivalent];
      item.target = self;
      item.tag = record.id;
      item.enabled = (record.flags & kIntegratedMenuEnabled) != 0;
      item.state = (record.flags & kIntegratedMenuChecked) ? NSControlStateValueOn
                                                         : NSControlStateValueOff;
      item.keyEquivalentModifierMask =
          ((record.modifiers & 1) ? NSEventModifierFlagCommand : 0) |
          ((record.modifiers & 2) ? NSEventModifierFlagShift : 0) |
          ((record.modifiers & 4) ? NSEventModifierFlagOption : 0) |
          ((record.modifiers & 8) ? NSEventModifierFlagControl : 0);
    }
    [parent addItem:item];
    items[record.id] = item;
  }
  NSApp.mainMenu = bar;
  [self layoutWindows];
}


// The guest display's size now.
- (void)displayWidth:(int32_t&)width height:(int32_t&)height {
  width = display ? (int32_t)__atomic_load_n(&display->width, __ATOMIC_RELAXED) : 0;
  height = display ? (int32_t)__atomic_load_n(&display->height, __ATOMIC_RELAXED) : 0;
}

// The guest menu bar's height: native windows are kept from going under it
// in the guest, as the Mac keeps them from going under its own.
- (int32_t)guestMenuBottom {
  int32_t bottom = 0;
  for (const auto& guest : shown)
    if (guest.layer == 24 && guest.y == 0) bottom = std::max(bottom, guest.height);
  return bottom;
}

// The Mac screen point where a native window has its guest window's top left
// (for a window with the Mac's title bar, its content's top left, less the
// guest title bar's height).
- (NSPoint)anchorOf:(const HostWindow&)hw {
  const NSRect frame = hw.window.frame;
  if (!hw.chrome) return NSMakePoint(NSMinX(frame), NSMaxY(frame));
  const NSRect content = [hw.window contentRectForFrameRect:frame];
  return NSMakePoint(NSMinX(content), NSMaxY(content) + hw.title);
}

// Where on the Mac a new window at guest (x, y) goes: in the same place
// relative to a window of the same program it overlaps (a pop-up menu, a
// dialog over its document) wherever the Mac has that one, else at the
// guest display's own place on the main screen.
- (NSPoint)hostPointFor:(uint32_t)wid x:(int32_t)x y:(int32_t)y {
  const HostWindow& hw = (*windows)[wid];
  for (const IntegratedGuestWindow& guest : shown) {
    if (guest.id == wid) continue;
    const auto other = windows->find(guest.id);
    if (other == windows->end() || !other->second.window || !other->second.window.visible ||
        other->second.owner != hw.owner || other->second.window.miniaturized)
      continue;
    const HostWindow& o = other->second;
    if (x < o.guestX + (int32_t)o.width && o.guestX < x + (int32_t)hw.width &&
        y < o.guestY + (int32_t)o.height && o.guestY < y + (int32_t)hw.height) {
      const NSPoint anchor = [self anchorOf:o];
      return NSMakePoint(anchor.x + (x - o.guestX), anchor.y - (y - o.guestY));
    }
  }
  const NSRect screen = main_screen_frame();
  return NSMakePoint(NSMinX(screen) + x, NSMaxY(screen) - y);
}

// Puts a native window's guest top left at a Mac screen point.
- (void)place:(HostWindow&)hw at:(NSPoint)anchor {
  NSRect content = [hw.window contentRectForFrameRect:hw.window.frame];
  content.origin.x = anchor.x;
  content.origin.y = anchor.y - hw.title * hw.chrome - NSHeight(content);
  const NSRect frame = [hw.window frameRectForContentRect:content];
  if (fabs(NSMinX(frame) - NSMinX(hw.window.frame)) < 0.5 &&
      fabs(NSMinY(frame) - NSMinY(hw.window.frame)) < 0.5)
    return;
  ++programmatic;
  [hw.window setFrameOrigin:frame.origin];
  --programmatic;
}

- (HostWindow*)hostWindowFor:(NSWindow*)window id:(uint32_t*)wid {
  for (auto& entry : *windows)
    if (entry.second.window == window) {
      if (wid) *wid = entry.first;
      return &entry.second;
    }
  return nullptr;
}

- (void)unmapSurface:(HostWindow&)hw {
  if (hw.surface) munmap((void*)hw.surface, hw.mapped);
  hw.surface = nullptr;
  hw.mapped = 0;
  hw.sequence = 0;
}

// Opens the file a guest program publishes this window's pixels in, if it
// has made one yet.
- (void)mapSurface:(HostWindow&)hw window:(uint32_t)wid {
  [self unmapSurface:hw];
  const std::string path = integrated_surface_path(session, wid);
  if (path.empty()) return;
  const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) {
    if (errno != ENOENT) fprintf(stderr, "cocaine: cannot open a guest window's pixels: %s\n", strerror(errno));
    return;
  }
  struct stat info{};
  void* map = MAP_FAILED;
  if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) &&
      info.st_size >= (off_t)sizeof(IntegratedSurfaceHeader))
    map = mmap(nullptr, (size_t)info.st_size, PROT_READ, MAP_SHARED, fd, 0);
  close(fd);
  if (map == MAP_FAILED) return;
  const auto* header = (const IntegratedSurfaceHeader*)map;
  if (header->magic != kIntegratedSurfaceMagic || header->window != wid) {
    munmap(map, (size_t)info.st_size);
    fprintf(stderr, "cocaine: invalid guest window pixels for window %u\n", wid);
    return;
  }
  hw.surface = header;
  hw.mapped = (size_t)info.st_size;
  hw.owner = (pid_t)header->owner;
  hw.surfaceX = __atomic_load_n(&header->x, __ATOMIC_RELAXED);
  hw.surfaceY = __atomic_load_n(&header->y, __ATOMIC_RELAXED);
}

// A copy of part of the guest's composed display, or NULL while it is being
// redrawn (the next tick tries again). `used` gets the frame it shows.
- (CGImageRef)copyDisplayX:(int32_t)x y:(int32_t)y width:(int32_t)w height:(int32_t)h
                     frame:(uint32_t*)used CF_RETURNS_RETAINED {
  if (!display) return NULL;
  const uint32_t before = __atomic_load_n(&display->frame, __ATOMIC_ACQUIRE);
  if (before & 1) return NULL;
  int32_t dw, dh;
  [self displayWidth:dw height:dh];
  if (dw <= 0 || dh <= 0 || (uint64_t)dw * dh * 4 > displayCapacity) return NULL;
  const int32_t x0 = std::max(x, 0), y0 = std::max(y, 0);
  const int32_t x1 = std::min(x + w, dw), y1 = std::min(y + h, dh);
  if (x1 <= x0 || y1 <= y0) return NULL;
  const size_t row = (size_t)(x1 - x0) * 4;
  CFMutableDataRef copy = CFDataCreateMutable(NULL, (CFIndex)(row * (y1 - y0)));
  if (!copy) return NULL;
  CFDataSetLength(copy, (CFIndex)(row * (y1 - y0)));
  UInt8* to = CFDataGetMutableBytePtr(copy);
  for (int32_t r = y0; r < y1; ++r)
    copy_guest_pixels(to + row * (r - y0), displayPixels + ((size_t)r * dw + x0) * 4, row,
                      display->big_endian);
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  if (__atomic_load_n(&display->frame, __ATOMIC_RELAXED) != before) {
    CFRelease(copy);
    return NULL;
  }
  *used = before;
  CGDataProviderRef data = CGDataProviderCreateWithCFData(copy);
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  CGImageRef image = CGImageCreate(x1 - x0, y1 - y0, 8, 32, row, space,
                                   (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little,
                                   data, NULL, false, kCGRenderingIntentDefault);
  CGColorSpaceRelease(space);
  CGDataProviderRelease(data);
  CFRelease(copy);
  return image;
}

// Whether a window is shown with the Mac's own title bar in place of its
// guest one: a titled window that is not a sheet, described by its program.
- (bool)wantsChrome:(const HostWindow&)hw {
  return hw.framed && (hw.frame & kIntegratedFrameTitled) && !(hw.frame & kIntegratedFrameSheet) &&
         hw.title > 0 && hw.title < hw.height;
}

- (void)dropWindow:(HostWindow&)hw {
  if (!hw.window) return;
  if (hw.window.parentWindow) [hw.window.parentWindow removeChildWindow:hw.window];
  for (NSWindow* child in [hw.window.childWindows copy]) [hw.window removeChildWindow:child];
  hw.window.delegate = nil;
  [hw.window orderOut:nil];
  hw.window.contentView = nil;
  hw.window = nil;
  hw.view = nil;
  lastOrder->clear();
}

- (CocaineIntegratedView*)makeView:(uint32_t)wid size:(NSSize)size {
  CocaineIntegratedView* view =
      [[CocaineIntegratedView alloc] initWithFrame:NSMakeRect(0, 0, size.width, size.height)];
  view->controller = self;
  view->guestWindow = wid;
  view.wantsLayer = YES;
  view.layer.masksToBounds = YES;
  view.layer.opaque = NO;
  view->picture = [CALayer layer];
  view->picture.magnificationFilter = kCAFilterNearest;
  view->picture.contentsGravity =
      wid == kCaptureView ? kCAGravityResizeAspect : kCAGravityResize;
  view->picture.opaque = NO;
  [view.layer addSublayer:view->picture];
  return view;
}

// Makes the native window for a guest window that has pixels to show.
- (void)createWindow:(HostWindow&)hw window:(uint32_t)wid {
  hw.chrome = [self wantsChrome:hw];
  const uint32_t title = hw.chrome ? hw.title : 0;
  const NSSize size = NSMakeSize(hw.width, hw.height - title);
  const NSPoint anchor = [self hostPointFor:wid x:hw.guestX y:hw.guestY];
  const NSRect content = NSMakeRect(anchor.x, anchor.y - title - size.height, size.width, size.height);
  NSWindow* window = nil;
  if (hw.chrome) {
    NSWindowStyleMask style = NSWindowStyleMaskTitled;
    if (hw.frame & kIntegratedFrameClosable) style |= NSWindowStyleMaskClosable;
    if (hw.frame & kIntegratedFrameMiniaturizable) style |= NSWindowStyleMaskMiniaturizable;
    if (hw.frame & kIntegratedFrameResizable) style |= NSWindowStyleMaskResizable;
    if (hw.frame & kIntegratedFrameUtility) {
      NSPanel* panel = [[CocaineIntegratedHostPanel alloc]
          initWithContentRect:content styleMask:style | NSWindowStyleMaskUtilityWindow
                      backing:NSBackingStoreBuffered defer:NO];
      panel.floatingPanel = NO;
      panel.becomesKeyOnlyIfNeeded = NO;
      window = panel;
    } else {
      window = [[CocaineIntegratedHostWindow alloc] initWithContentRect:content styleMask:style
                                                                backing:NSBackingStoreBuffered
                                                                  defer:NO];
    }
    window.opaque = YES;
    window.backgroundColor = NSColor.windowBackgroundColor;
  } else {
    window = [[CocaineIntegratedHostWindow alloc] initWithContentRect:content
                                                            styleMask:NSWindowStyleMaskBorderless
                                                              backing:NSBackingStoreBuffered
                                                                defer:NO];
    window.opaque = NO;
    window.backgroundColor = NSColor.clearColor;
  }
  if (!window) {
    fprintf(stderr, "cocaine: cannot create an integrated guest window\n");
    return;
  }
  window.releasedWhenClosed = NO;
  window.movableByWindowBackground = NO;
  window.acceptsMouseMovedEvents = YES;
  window.hidesOnDeactivate = NO;
  window.hasShadow = YES;
  // Guest pictures are sRGB: in an sRGB window Core Animation shows them as
  // they are and the Mac matches them to the display on the GPU; in the
  // display's own space it matched every pixel on the CPU (see
  // copy_guest_pixels).
  window.colorSpace = NSColorSpace.sRGBColorSpace;
  hw.view = [self makeView:wid size:size];
  window.contentView = hw.view;
  [window makeFirstResponder:hw.view];
  window.delegate = self;
  hw.window = window;
}

// Shows a window's newly published pixels, if there are any: its backing
// store, or for a window drawn straight to the display, that part of the
// display. The native window takes the guest window's size unless the user
// is resizing it from the Mac.
- (void)refreshSurface:(HostWindow&)hw window:(uint32_t)wid {
  if (!hw.surface) return;
  uint32_t sequence = __atomic_load_n(&hw.surface->sequence, __ATOMIC_ACQUIRE);
  if (sequence & 1) return;
  if (__atomic_load_n(&hw.surface->flags, __ATOMIC_RELAXED) & kIntegratedSurfaceRetired) {
    [self mapSurface:hw window:wid];  // outgrown and replaced under the same name
    if (!hw.surface) return;
    sequence = __atomic_load_n(&hw.surface->sequence, __ATOMIC_ACQUIRE);
    if (sequence & 1) return;
  }
  const IntegratedSurfaceHeader* s = hw.surface;
  const uint32_t flags = s->flags, width = s->width, height = s->height;
  const int32_t x = s->x, y = s->y;
  const uint32_t frame = s->frame, title = s->title_height, parent = s->parent;
  const bool direct = (flags & kIntegratedSurfaceDirect) != 0;
  const uint32_t displayFrame = display ? __atomic_load_n(&display->frame, __ATOMIC_ACQUIRE) : 0;
  if (sequence == hw.sequence && (!direct || displayFrame == hw.displayFrame)) return;
  const uint64_t bytes = (uint64_t)width * height * 4;
  if (!width || !height || (!direct && bytes > hw.mapped - sizeof(IntegratedSurfaceHeader))) return;
  CGImageRef image = NULL;
  if (direct) {
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&s->sequence, __ATOMIC_RELAXED) != sequence) return;
    uint32_t used = 0;
    image = [self copyDisplayX:x y:y width:(int32_t)width height:(int32_t)height frame:&used];
    if (!image) return;
    hw.displayFrame = used;
  } else {
    const bool big = (flags & kIntegratedSurfaceBigEndian) != 0;
    CFMutableDataRef copy = CFDataCreateMutable(NULL, (CFIndex)bytes);
    if (copy) {
      CFDataSetLength(copy, (CFIndex)bytes);
      copy_guest_pixels(CFDataGetMutableBytePtr(copy), s + 1, (size_t)bytes, big);
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (!copy || __atomic_load_n(&s->sequence, __ATOMIC_RELAXED) != sequence) {
      if (copy) CFRelease(copy);
      return;
    }
    CGDataProviderRef data = CGDataProviderCreateWithCFData(copy);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    // Leopard's window backing stores carry real, premultiplied alpha: rounded
    // corners and translucent panels show the Mac's desktop through them.
    image = CGImageCreate(width, height, 8, 32, (size_t)width * 4, space,
                          (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little,
                          data, NULL, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(data);
    CFRelease(copy);
    if (!image) return;
  }
  const double now = now_seconds();
  if (!hw.firstPixels) hw.firstPixels = now;
  hw.framed = (flags & kIntegratedSurfaceFramed) != 0;
  if (hw.framed) {
    hw.frame = frame;
    hw.title = title;
    hw.parent = parent;
  }
  hw.width = width;
  hw.height = height;
  // A titled window's program describes it just after first drawing it:
  // wait a moment for that rather than showing it with the wrong frame.
  // Menus and a drag's picture (above the normal levels), and a window the
  // guest is already moving, have no title bar and are shown at once.
  if (!hw.window && !hw.framed && hw.layer < 100 && !hw.movedUnseen && now - hw.firstPixels < 0.25) {
    CGImageRelease(image);
    return;
  }
  hw.sequence = sequence;
  if (x != hw.surfaceX || y != hw.surfaceY) {
    hw.surfaceX = x;
    hw.surfaceY = y;
    std::erase_if(hw.surfaced, [&](const HostWindow::Asked& a) { return now - a.at > 2.0; });
    hw.surfaced.push_back({x, y, now});
    [self guestMoved:hw window:wid x:x y:y];
  }
  if (hw.window && [self wantsChrome:hw] != hw.chrome) [self dropWindow:hw];
  if (!hw.window) {
    [self createWindow:hw window:wid];
    if (!hw.window) {
      CGImageRelease(image);
      return;
    }
  }
  CGImageRef shownImage = image;
  const uint32_t cut = hw.chrome ? hw.title : 0;
  if (cut) {
    // The guest's own title bar is the Mac's now.
    shownImage = CGImageCreateWithImageInRect(
        image, CGRectMake(0, cut, CGImageGetWidth(image), CGImageGetHeight(image) - cut));
    CGImageRelease(image);
    if (!shownImage) return;
  }
  hw.view->pictureSize = NSMakeSize(CGImageGetWidth(shownImage), CGImageGetHeight(shownImage));
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  hw.view->picture.contents = (__bridge id)shownImage;
  [CATransaction commit];
  CGImageRelease(shownImage);
  if (width == hw.expectW && height == hw.expectH) hw.expectSizeUntil = 0;
  [self followSize:hw];
  [hw.view placePicture];
  if (!hw.chrome) [hw.window invalidateShadow];
}

// The native window follows the guest window's size, except while the Mac
// is resizing it and until the guest has taken (or refused) the size asked
// of it.
- (void)followSize:(HostWindow&)hw {
  if (!hw.window || hw.window.inLiveResize || hw.mirrorSize || now_seconds() < hw.expectSizeUntil)
    return;
  const NSSize want = NSMakeSize(hw.width, hw.height - (hw.chrome ? hw.title : 0));
  NSRect content = [hw.window contentRectForFrameRect:hw.window.frame];
  if (NSEqualSizes(content.size, want)) return;
  content.origin.y = NSMaxY(content) - want.height;
  content.size = want;
  ++programmatic;
  [hw.window setFrame:[hw.window frameRectForContentRect:content] display:NO];
  --programmatic;
}

// The guest put a window somewhere new. A move asked of it from here is
// already shown; one the guest made itself (centring a dialog, say) moves
// the native window as far.
//
// Two sources report the guest's position: the published pixels, at once,
// and the window list, from a guest helper that can lag a tenth of a second
// or more behind a busy program. While the person drags a native window it is
// asked to follow up to 30 times a second, so the list kept reporting places
// the pixels had already passed; each looked like the guest moving its window
// back, and the native window jumped back and forth (QuickTime Player while
// playing). So a report of any place recently asked is only noted, and the
// guest is taken to be where it was last asked to go; and while the person
// is moving the native window, it is where they put it.
- (void)guestMoved:(HostWindow&)hw window:(uint32_t)wid x:(int32_t)x y:(int32_t)y {
  if (x == hw.guestX && y == hw.guestY) return;
  const double now = now_seconds();
  std::erase_if(hw.asked, [&](const HostWindow::Asked& a) { return now - a.at > 2.0; });
  for (const HostWindow::Asked& a : hw.asked) {
    if (a.x == x && a.y == y) {
      hw.guestX = hw.asked.back().x;
      hw.guestY = hw.asked.back().y;
      if (hw.expectUntil && x == hw.expectX && y == hw.expectY) hw.expectUntil = 0;
      return;
    }
  }
  const int32_t dx = x - hw.guestX, dy = y - hw.guestY;
  hw.guestX = x;
  hw.guestY = y;
  if (now - hw.userMoved < 0.5) return;
  if (hw.expectUntil) {
    if ((x == hw.expectX && y == hw.expectY) || now > hw.expectUntil) hw.expectUntil = 0;
    return;
  }
  if (!hw.window) hw.movedUnseen = true;
  if (!hw.window || downWindow == wid || hw.window.parentWindow) return;
  NSRect frame = hw.window.frame;
  frame.origin.x += dx;
  frame.origin.y -= dy;
  ++programmatic;
  [hw.window setFrameOrigin:frame.origin];
  --programmatic;
}

// Tells the guest where and how big the user made a native window, so the
// guest's own idea of it, where it opens dialogs and pop-up menus over it,
// matches. Positions are kept inside the guest display.
- (void)mirror:(HostWindow&)hw window:(uint32_t)wid {
  if (!hw.window || hw.window.miniaturized) return;
  const double now = now_seconds();
  if (now - hw.lastSent < 1.0 / 30) return;
  int32_t dw, dh;
  [self displayWidth:dw height:dh];
  if (hw.mirrorMove && dw > 0 && dh > 0) {
    hw.mirrorMove = false;
    const NSPoint anchor = [self anchorOf:hw];
    const NSRect screen = main_screen_frame();
    const int32_t x = std::clamp((int32_t)lround(anchor.x - NSMinX(screen)), 40 - (int32_t)hw.width,
                                 std::max(0, dw - 40));
    const int32_t y = std::clamp((int32_t)lround(NSMaxY(screen) - anchor.y),
                                 [self guestMenuBottom], std::max(0, dh - 40));
    if ((x != hw.guestX || y != hw.guestY) &&
        [self request:kIntegratedMove window:wid argument:integrated_pack(x, y)]) {
      hw.expectX = x;
      hw.expectY = y;
      hw.expectUntil = now + 1.5;
      hw.lastSent = now;
      hw.asked.push_back({x, y, now});
    }
  }
  if (hw.mirrorSize) {
    hw.mirrorSize = false;
    const NSRect content = [hw.window contentRectForFrameRect:hw.window.frame];
    const uint32_t w = (uint32_t)std::clamp(lround(NSWidth(content)), 1l, 4096l);
    const uint32_t h = (uint32_t)std::clamp(lround(NSHeight(content)) + (hw.chrome ? hw.title : 0), 1l, 4096l);
    if ((w != hw.width || h != hw.height) &&
        [self request:kIntegratedResize window:wid argument:(w << 16) | h]) {
      hw.expectW = w;
      hw.expectH = h;
      hw.expectSizeUntil = now + 1.5;
      hw.lastSent = now;
    }
  }
}

// Native window events. The guest closes, moves and resizes its own window
// when asked; the window list then shows what it did.
- (BOOL)windowShouldClose:(NSWindow*)window {
  uint32_t wid = 0;
  if ([self hostWindowFor:window id:&wid]) [self request:kIntegratedClose window:wid argument:0];
  return NO;
}
- (void)windowDidMove:(NSNotification*)note {
  if (programmatic) return;
  if (HostWindow* hw = [self hostWindowFor:note.object id:nullptr]) {
    hw->mirrorMove = true;
    hw->userMoved = now_seconds();
  }
}
- (void)windowDidResize:(NSNotification*)note {
  if (programmatic) return;
  if (HostWindow* hw = [self hostWindowFor:note.object id:nullptr]) {
    // A live resize only scales the picture; the guest is asked for the
    // new size once the user lets go, so a program redrawing continuously
    // (an OpenGL game) isn't made to rebuild its window at every step.
    if (!((NSWindow*)note.object).inLiveResize) hw->mirrorSize = true;
    hw->mirrorMove = true;
  }
}
- (void)windowDidEndLiveResize:(NSNotification*)note {
  if (HostWindow* hw = [self hostWindowFor:note.object id:nullptr]) hw->mirrorSize = true;
}
- (void)windowDidDeminiaturize:(NSNotification*)note { lastOrder->clear(); }

// Applies the window list and published pixels to the native windows: makes,
// follows the guest's own moves of, retitles, reorders and removes them.
- (void)layoutWindows {
  std::vector<uint32_t> order, listed;
  for (const IntegratedGuestWindow& guest : shown) {
    if (!integrated_window_presented(guest)) continue;
    listed.push_back(guest.id);
    HostWindow& hw = (*windows)[guest.id];
    hw.layer = guest.layer;
    if (!hw.width) {
      hw.width = (uint32_t)guest.width;
      hw.height = (uint32_t)guest.height;
    }
    if (!hw.window && !hw.firstPixels) {
      hw.guestX = hw.listX = guest.x;
      hw.guestY = hw.listY = guest.y;
    } else if (guest.x != hw.listX || guest.y != hw.listY) {
      hw.listX = guest.x;
      hw.listY = guest.y;
      // While a picture is dragged, its window's moves reach its published
      // pixels at once and the list a tenth of a second or more later:
      // following both, the native window jumped back and forth.
      const bool stale = std::any_of(hw.surfaced.begin(), hw.surfaced.end(), [&](const HostWindow::Asked& a) {
        return a.x == guest.x && a.y == guest.y;
      });
      if (!stale) [self guestMoved:hw window:guest.id x:guest.x y:guest.y];
    }
    if (!hw.surface) [self mapSurface:hw window:guest.id];
    [self refreshSurface:hw window:guest.id];
    if (!hw.window) continue;  // nothing drawn yet
    [self followSize:hw];
    hw.window.level = guest.layer;
    hw.window.alphaValue = std::clamp(guest.alpha_milli, 0, 1000) / 1000.0;
    NSString* title = [NSString stringWithUTF8String:guest.title.c_str()] ?: @"";
    if (![hw.window.title isEqualToString:title]) hw.window.title = title;
    order.push_back(guest.id);
  }
  // Windows the guest no longer lists, or no longer shows.
  for (auto it = windows->begin(); it != windows->end();) {
    if (std::find(listed.begin(), listed.end(), it->first) == listed.end()) {
      [self dropWindow:it->second];
      [self unmapSurface:it->second];
      if (downWindow == it->first) downWindow = 0;
      it = windows->erase(it);
    } else {
      ++it;
    }
  }
  // A sheet, or another window its program says belongs to one, rides on
  // that window, where the guest has it relative to it.
  for (uint32_t id : order) {
    HostWindow& hw = (*windows)[id];
    const auto parent = hw.parent ? windows->find(hw.parent) : windows->end();
    NSWindow* owner = parent != windows->end() ? parent->second.window : nil;
    if (owner && owner != hw.window && !owner.miniaturized) {
      const NSPoint anchor = [self anchorOf:parent->second];
      if (hw.window.parentWindow != owner) {
        if (hw.window.parentWindow) [hw.window.parentWindow removeChildWindow:hw.window];
        [owner addChildWindow:hw.window ordered:NSWindowAbove];
      }
      [self place:hw at:NSMakePoint(anchor.x + (hw.guestX - parent->second.guestX),
                                    anchor.y - (hw.guestY - parent->second.guestY))];
    } else if (hw.window.parentWindow) {
      [hw.window.parentWindow removeChildWindow:hw.window];
    }
  }
  if (captured) return;  // the display itself is shown
  // Order as the guest does, front to back, each below the one before.
  if (order != *lastOrder) {
    NSWindow* above = nil;
    for (uint32_t id : order) {
      NSWindow* window = (*windows)[id].window;
      if (window.miniaturized || window.parentWindow) continue;
      if (!above) {
        if (NSApp.active || !window.visible) [window orderFront:nil];
      } else {
        [window orderWindow:NSWindowBelow relativeTo:above.windowNumber];
      }
      above = window;
    }
    *lastOrder = order;
    if (NSApp.active) {
      for (uint32_t id : order) {
        const HostWindow& hw = (*windows)[id];
        if (hw.layer == 0 && !hw.window.miniaturized) {
          if (!hw.window.keyWindow) [hw.window makeKeyWindow];
          break;
        }
      }
    }
  }
  if (!activated && !order.empty()) {
    activated = true;
    for (uint32_t id : order) {
      const HostWindow& hw = (*windows)[id];
      if (hw.layer == 0) {
        [hw.window makeKeyAndOrderFront:nil];
        break;
      }
    }
    [NSApp activateIgnoringOtherApps:YES];
  }
}

// The Dock and menu bar as Leopard would have them: hidden while a program
// has captured the display, else as the active program's system UI mode
// says (SetSystemUIMode, which full screen in Carbon and Cocoa calls).
// "Suppressed" modes show them again when the pointer goes to them, as the
// Mac's auto-hide does. Only what is shown changes: process switching and
// force quit stay the Mac's.
- (void)updatePresentation {
  enum : uint32_t {
    kUIModeContentSuppressed = 1, kUIModeContentHidden = 2, kUIModeAllHidden = 3,
    kUIModeAllSuppressed = 4, kUIOptionAutoShowMenuBar = 1,
  };
  NSApplicationPresentationOptions want = NSApplicationPresentationDefault;
  if (captured) {
    want = NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar;
  } else {
    switch (guestUIMode) {
      case kUIModeContentSuppressed: want = NSApplicationPresentationAutoHideDock; break;
      case kUIModeContentHidden: want = NSApplicationPresentationHideDock; break;
      case kUIModeAllHidden:
        want = NSApplicationPresentationHideDock |
               ((guestUIOptions & kUIOptionAutoShowMenuBar) ? NSApplicationPresentationAutoHideMenuBar
                                                           : NSApplicationPresentationHideMenuBar);
        break;
      case kUIModeAllSuppressed:
        want = NSApplicationPresentationAutoHideDock | NSApplicationPresentationAutoHideMenuBar;
        break;
      default: break;
    }
  }
  if (want == presented) return;
  presented = want;
  NSApp.presentationOptions = want;
}

// A program that captures the display (a fullscreen game) has it shown
// whole, filling the Mac's main screen, with the Dock and menu bar hidden;
// its windows come back when it lets go.
- (void)updateCapture {
  int32_t dw, dh;
  [self displayWidth:dw height:dh];
  const bool want = dw > 0 && dh > 0 && integrated_display_captured(shown, dw, dh);
  if (want != captured) {
    captured = want;
    lastOrder->clear();
    if (want) {
      if (!captureWindow) {
        captureWindow = [[CocaineIntegratedHostWindow alloc] initWithContentRect:main_screen_frame()
                                                                       styleMask:NSWindowStyleMaskBorderless
                                                                         backing:NSBackingStoreBuffered
                                                                           defer:NO];
        captureWindow.releasedWhenClosed = NO;
        captureWindow.acceptsMouseMovedEvents = YES;
        captureWindow.hidesOnDeactivate = NO;
        captureWindow.backgroundColor = NSColor.blackColor;
        captureWindow.colorSpace = NSColorSpace.sRGBColorSpace;  // as createWindow's
        captureView = [self makeView:kCaptureView size:main_screen_frame().size];
        captureWindow.contentView = captureView;
      }
      [captureWindow setFrame:main_screen_frame() display:NO];
      captureFrame = 0;
      for (auto& entry : *windows) [entry.second.window orderOut:nil];
      [self updatePresentation];
      [captureWindow makeKeyAndOrderFront:nil];
      [captureWindow makeFirstResponder:captureView];
    } else {
      [captureWindow orderOut:nil];
      [self updatePresentation];
    }
  }
  if (!captured || !display) return;
  const uint32_t frame = __atomic_load_n(&display->frame, __ATOMIC_ACQUIRE);
  if (frame == captureFrame) return;
  uint32_t used = 0;
  CGImageRef image = [self copyDisplayX:0 y:0 width:dw height:dh frame:&used];
  if (!image) return;
  captureFrame = used;
  const NSSize room = captureView.bounds.size;
  const double scale = std::min(room.width / dw, room.height / dh);
  captureView->picture.magnificationFilter =
      scale == floor(scale) ? kCAFilterNearest : kCAFilterLinear;
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  captureView->picture.contents = (__bridge id)image;
  [CATransaction commit];
  [captureView placePicture];
  CGImageRelease(image);
}

// While a program in the guest holds the pointer, as a game looking around
// with the mouse does, the Mac's pointer is hidden and kept still over the
// key window, so it can't wander off and click another app; the mouse's
// movement still comes through. It comes back once the guest has let go
// for a second and a half, or this app isn't the one in front.
- (void)hold:(bool)hold {
  if (hold == holding) return;
  holding = hold;
  moveRestX = moveRestY = 0;
  const int32_t record[6] = {(int32_t)kViewerCaptureChanged, hold ? 1 : 0, 0, 0, 0, 0};
  send_viewer_input(record);
  if (hold) {
    const NSRect r = NSApp.keyWindow.frame;
    const CGFloat top = NSMaxY(main_screen_frame());
    CGWarpMouseCursorPosition(CGPointMake(NSMidX(r), top - NSMidY(r)));
    CGAssociateMouseAndMouseCursorPosition(false);
    [NSCursor hide];
  } else {
    CGAssociateMouseAndMouseCursorPosition(true);
    [NSCursor unhide];
  }
}

// Whether a click at guest (x, y) meant for window `id` would land in another
// window the guest has in front of it there: native windows the user has
// arranged on the Mac can overlap differently from the guest's own.
- (bool)covered:(uint32_t)wid x:(int32_t)x y:(int32_t)y {
  const auto target = windows->find(wid);
  if (target == windows->end()) return false;
  for (const IntegratedGuestWindow& guest : shown) {
    if (guest.id == wid) return false;
    // A window on a higher level stays in front whatever is asked.
    if (!integrated_window_presented(guest) || guest.layer > target->second.layer) continue;
    if (x >= guest.x && y >= guest.y && x < guest.x + guest.width && y < guest.y + guest.height)
      return true;
  }
  return false;
}

- (void)deliver:(const std::array<int32_t, 6>&)record {
  if (waitingWindow) queued->push_back(record);
  else send_record(record);
}

- (void)releaseQueued {
  waitingWindow = 0;
  for (const auto& record : *queued) send_record(record);
  queued->clear();
}

- (void)input:(uint32_t)kind event:(NSEvent*)event view:(CocaineIntegratedView*)view {
  const uint32_t id = view->guestWindow;
  const NSPoint p = [view convertPoint:event.locationInWindow fromView:nil];
  const NSSize size = view.bounds.size;
  HostWindow* hw = nullptr;
  int32_t gx = 0, gy = 0;
  if (id == kCaptureView) {
    // The display fills the screen as large as it fits, centred.
    int32_t dw, dh;
    [self displayWidth:dw height:dh];
    if (dw <= 0 || dh <= 0) return;
    const double scale = std::min(size.width / dw, size.height / dh);
    const double left = (size.width - dw * scale) / 2, bottom = (size.height - dh * scale) / 2;
    gx = std::clamp((int32_t)floor((p.x - left) / scale), 0, dw - 1);
    gy = std::clamp((int32_t)floor((size.height - bottom - p.y) / scale), 0, dh - 1);
  } else {
    const auto found = windows->find(id);
    if (found == windows->end()) return;
    hw = &found->second;
    // The view is not flipped; the guest counts from the top, below its
    // title bar if the Mac's has replaced it. While the picture is scaled
    // (the Mac is resizing the window) points are scaled back to it. A
    // drag carries on past the window's edge, as it does on the guest's
    // own screen: its grow box or a slider follows the mouse there.
    const NSSize shown = view->pictureSize;
    const double sx = shown.width > 0 && size.width > 0 ? shown.width / size.width : 1;
    const double sy = shown.height > 0 && size.height > 0 ? shown.height / size.height : 1;
    gx = hw->guestX + (int32_t)floor(p.x * sx);
    gy = hw->guestY + (int32_t)(hw->chrome ? hw->title : 0) + (int32_t)floor((size.height - p.y) * sy);
    int32_t dw, dh;
    [self displayWidth:dw height:dh];
    if (dw > 0 && dh > 0) {
      gx = std::clamp(gx, 0, dw - 1);
      gy = std::clamp(gy, 0, dh - 1);
    }
  }
  int32_t key = 0, extra = 0, more = 0;
  if (kind >= 10 && kind <= 12) {
    key = event.keyCode;
    extra = (int32_t)(event.modifierFlags & 0xFFFF0000u);
    if (kind != 12) {
      if (event.charactersIgnoringModifiers.length)
        extra |= [event.charactersIgnoringModifiers characterAtIndex:0] & 0xFFFF;
      more = event.isARepeat;
    }
  } else if (kind >= 1 && kind <= 4) {
    more = (int32_t)event.clickCount;
  } else if (kind >= 5 && kind <= 7) {
    // Movement carries the mouse's own distance too (more = 1): while the
    // guest holds the pointer that is all it uses.
    moveRestX += event.deltaX;
    moveRestY += event.deltaY;
    key = (int32_t)moveRestX;
    extra = (int32_t)moveRestY;
    moveRestX -= key;
    moveRestY -= extra;
    more = 1;
  } else if (kind == 22) {
    const BOOL fine = event.hasPreciseScrollingDeltas;
    scrollRestY += fine ? event.scrollingDeltaY / 10 : event.scrollingDeltaY;
    scrollRestX += fine ? event.scrollingDeltaX / 10 : event.scrollingDeltaX;
    key = (int32_t)scrollRestY;
    more = (int32_t)scrollRestX;
    if (!key && !more) return;
    scrollRestY -= key;
    scrollRestX -= more;
  }
  if (!hw) {
    send_record({(int32_t)kind, gx, gy, key, extra, more});
    return;
  }

  if (kind == 1 || kind == 3) {
    downWindow = id;
    downGuestX = hw->guestX;
    downGuestY = hw->guestY;
    downSurfaceX = hw->surfaceX;
    downSurfaceY = hw->surfaceY;
    downPointX = gx;
    downPointY = gy;
    downScreen = NSEvent.mouseLocation;
    nativeDrag = false;
    if (!waitingWindow && [self covered:id x:gx y:gy] &&
        [self request:kIntegratedOrderFront window:id argument:0]) {
      waitingWindow = id;
      waitingX = gx;
      waitingY = gy;
      waitingUntil = now_seconds() + 0.35;
    }
  } else if (kind == 6 && downWindow == id && !nativeDrag && !waitingWindow && !holding) {
    // The guest began moving its window by this drag (a window without a
    // title bar, or one moved by its background): the Mac moves the native
    // window instead, beyond the guest display's edges. The guest's own drag
    // is ended where it began, putting its window back; the native window's
    // new place is then told to it.
    const bool listMoved = hw->listX != downGuestX || hw->listY != downGuestY;
    // The published pixels can lag behind a move asked from here, and catch
    // up when the guest next draws (iMovie HD, as a click in its clips
    // redraws them): that is no move of the guest's, only one to somewhere
    // other than where the guest had its window is.
    const bool surfaceMoved = (hw->surfaceX != downSurfaceX || hw->surfaceY != downSurfaceY) &&
                              (hw->surfaceX != downGuestX || hw->surfaceY != downGuestY);
    if (hw->guestX != downGuestX || hw->guestY != downGuestY || listMoved || surfaceMoved) {
      nativeDrag = true;
      const std::array<int32_t, 6> up = {2, downPointX, downPointY, 0, 0, 1};
      send_record(up);
      hw->expectX = downGuestX;
      hw->expectY = downGuestY;
      hw->expectUntil = now_seconds() + 1.5;
      const NSPoint mouse = NSEvent.mouseLocation;
      NSRect frame = hw->window.frame;
      frame.origin.x += mouse.x - downScreen.x;
      frame.origin.y += mouse.y - downScreen.y;
      [hw->window setFrameOrigin:frame.origin];  // where the guest had dragged it
      [hw->window performWindowDragWithEvent:event];
      return;
    }
  } else if ((kind == 2 || kind == 4) && nativeDrag) {
    nativeDrag = false;
    downWindow = 0;
    return;
  } else if ((kind == 6 || kind == 7) && nativeDrag) {
    return;
  }
  [self deliver:{(int32_t)kind, gx, gy, key, extra, more}];
  if (kind == 2 || kind == 4) downWindow = 0;
}

// Reads what the helper has sent and applies each whole snapshot.
- (void)readHelper {
  if (helperOutput < 0) return;
  char buf[16384];
  for (;;) {
    const ssize_t n = read(helperOutput, buf, sizeof buf);
    if (n > 0) {
      pending.append(buf, (size_t)n);
      continue;
    }
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && errno == EAGAIN) break;
    // The helper ended; keep showing the windows it last described.
    close(helperOutput);
    helperOutput = -1;
    if (!helperGone) {
      helperGone = true;
      fprintf(stderr, "cocaine: the integrated window bridge ended\n");
    }
    break;
  }
  size_t start = 0;
  for (;;) {
    const size_t end = pending.find('\n', start);
    if (end == std::string::npos) break;
    const std::string line = pending.substr(start, end - start);
    start = end + 1;
    if (line.compare(0, 2, "S ") == 0) {
      inSnapshot = true;
      gathering.clear();
    } else if (line == "E") {
      if (inSnapshot) shown = gathering;
      inSnapshot = false;
    } else if (inSnapshot) {
      IntegratedGuestWindow window;
      if (parse_integrated_window(line, window)) {
        gathering.push_back(window);
      } else {
        fprintf(stderr, "cocaine: malformed integrated window record\n");
        inSnapshot = false;
      }
    }
  }
  pending.erase(0, start);
}

- (void)tick:(NSTimer*)timer {
  [self readHelper];
  [self layoutWindows];
  [self updateCapture];
  for (auto& entry : *windows)
    if (entry.second.mirrorMove || entry.second.mirrorSize) [self mirror:entry.second window:entry.first];
  if (waitingWindow &&
      (![self covered:waitingWindow x:waitingX y:waitingY] || now_seconds() > waitingUntil))
    [self releaseQueued];
  // The pointer is held while the guest keeps putting it back, and one of
  // its windows is the Mac's key window.
  const uint32_t at = display ? __atomic_load_n(&display->pointer_held, __ATOMIC_ACQUIRE) : 0;
  const uint32_t ms = (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000);
  NSWindow* key = NSApp.keyWindow;
  const bool ours = key && [key.contentView isKindOfClass:CocaineIntegratedView.class];
  [self hold:NSApp.active && ours && at != 0 && ms - at < 1500];
  static int ticks;
  if (ticks % 12 == 0) [self refreshMenus];
  if (++ticks % 60 == 0 && kill(writer, 0) != 0) {
    [self hold:false];
    [NSApp terminate:nil];
  }
}
@end

int run_integrated_viewer(const char* path, const std::string& session,
                          const std::string& self, const std::string& sysroot,
                          const std::string& host_app_path) {
  const int fd = open(path, O_RDONLY);
  struct stat st;
  if (fd < 0 || fstat(fd, &st) != 0 || st.st_size < (off_t)sizeof(DisplayFileHeader)) return 1;
  const uint8_t* map = (const uint8_t*)mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, fd, 0);
  close(fd);
  if (map == MAP_FAILED) return 1;
  const DisplayFileHeader* head = (const DisplayFileHeader*)map;
  if (head->magic != kDisplayFileMagic || !head->width || !head->height ||
      head->width > 4096 || head->height > 4096 ||
      (off_t)(sizeof *head + (size_t)head->width * head->height * 4) > st.st_size) {
    fprintf(stderr, "invalid viewer display file\n");
    return 1;
  }
  unlink(path);

  @autoreleasepool {
    void* identity = cocaine_host_identity_prepare(host_app_path.c_str());
    [NSApplication sharedApplication];
    cocaine_host_identity_apply(identity);
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

    CocaineIntegrateController* controller = [[CocaineIntegrateController alloc] init];
    controller->session = session;
    controller->writer = (pid_t)head->writer;
    controller->display = head;
    controller->displayPixels = map + sizeof *head;
    controller->displayCapacity = (size_t)st.st_size - sizeof *head;
    controller->helper = -1;
    const std::string menuPath = integrated_menu_path(session, (int)head->writer);
    if (!menuPath.empty())
      controller->menuDirectory = menuPath.substr(0, menuPath.rfind('/'));
    controller->helperOutput =
        spawn_window_bridge(self, sysroot, session, head->big_endian != 0, controller->helper);
    if (controller->helperOutput < 0)
      fprintf(stderr, "cocaine: integrated windows have no window list; nothing will be shown\n");

    NSString* appName = host_identity_name(identity);
    if (!appName.length) appName = @"cocaine";
    controller->appName = appName;
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@""];
    NSMenuItem* appItem = [menu addItemWithTitle:appName action:nil keyEquivalent:@""];
    NSMenu* appMenu = [[NSMenu alloc] initWithTitle:appName];
    NSMenuItem* quit = [appMenu addItemWithTitle:[@"Quit " stringByAppendingString:appName]
                                          action:@selector(quit:) keyEquivalent:@"q"];
    quit.target = controller;
    appItem.submenu = appMenu;
    NSApp.mainMenu = menu;

    signal(SIGPIPE, SIG_IGN);
    start_clipboard_bridge(self, sysroot, session, head->big_endian != 0);
    [[NSNotificationCenter defaultCenter]
        addObserverForName:NSApplicationWillTerminateNotification
                    object:NSApp queue:nil
                usingBlock:^(NSNotification* note) {
                  [controller hold:false];
                  stop_clipboard_bridge();
                  if (controller->helper > 0) {
                    int status;
                    if (waitpid(controller->helper, &status, WNOHANG) == 0) {
                      kill(controller->helper, SIGKILL);
                      while (waitpid(controller->helper, &status, 0) < 0 && errno == EINTR) {}
                    }
                  }
                  cocaine_host_identity_dispose(identity);
                }];
    NSTimer* timer = [NSTimer timerWithTimeInterval:1.0 / 120 target:controller
                                           selector:@selector(tick:) userInfo:nil repeats:YES];
    [[NSRunLoop currentRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
    [NSApp run];
  }
  return 0;
}
