#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"
#include "SymbolType.h"

#include <CoreGraphics/CoreGraphics.h>
#include <copyfile.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <libproc.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <set>
#include <string>
#include <vector>

static std::set<pid_t> children() {
  pid_t pids[1024] = {};
  assert(proc_listchildpids(getpid(), pids, sizeof(pids)) >= 0);
  std::set<pid_t> result;
  for (pid_t pid : pids) if (pid > 0) result.insert(pid);
  return result;
}

int main(int argc, char** argv) {
  if (argc != 4) return 1;
  const std::string source = std::string(argv[3]) + "/System/Library/Compositions/Fish.mov";
  if (access(source.c_str(), R_OK)) return 77;
  setenv("COCAINE_SYSROOT", argv[3], 1);
  setenv("COCAINE_NO_VIEWER", "1", 1);
  const std::string root = std::string(argv[3]) + "/.cocaine/classix";
  if (mkdir((std::string(argv[3]) + "/.cocaine").c_str(), 0700) && errno != EEXIST) return 1;
  if (mkdir(root.c_str(), 0700) && errno != EEXIST) return 1;
  const std::string filename = "cocaine-qt-test-" + std::to_string(getpid()) + ".mov";
  const std::string target = root + "/" + filename;
  int input = open(source.c_str(), O_RDONLY);
  int output = open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (input < 0 || output < 0) return 1;
  const int copied = fcopyfile(input, output, nullptr, COPYFILE_DATA);
  close(input);
  close(output);
  struct Remove { std::string path; ~Remove() { unlink(path.c_str()); } } remove{target};
  if (copied) return 1;

  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  assert(library);
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Unload = void (*)(InterfaceLib::Globals*);
  using Configure = void (*)(const char*, const char*);
  using Lookup = SymbolType (*)(const char*, void**);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using DrawFrame = bool (*)(CGContextRef, const uint8_t*, size_t, size_t, size_t,
                             size_t, CGRect);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto configure = reinterpret_cast<Configure>(dlsym(library, "classix_configure_filesystem"));
  auto lookup = reinterpret_cast<Lookup>(dlsym(library, "classix_quicktime_library_lookup"));
  auto release = reinterpret_cast<Unload>(dlsym(library, "classix_quicktime_release"));
  auto make = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSMakeFSSpec"));
  auto draw_frame = reinterpret_cast<DrawFrame>(dlsym(library, "classix_quicktime_draw_frame"));
  assert(load && unload && configure && lookup && release && make && draw_frame);
  configure(argv[2], argv[3]);
  auto get = [&](const char* name) {
    void* result = nullptr;
    assert(lookup(name, &result) == CodeSymbol && result);
    return reinterpret_cast<Call>(result);
  };
  const auto enter = get("EnterMovies"), exit = get("ExitMovies"), error = get("GetMoviesError");
  const auto open_movie = get("OpenMovieFile"), close_movie = get("CloseMovieFile");
  const auto create = get("NewMovieFromFile"), dispose = get("DisposeMovie");
  const auto get_box = get("GetMovieBox"), controller = get("NewMovieController");
  const auto dispose_controller = get("DisposeMovieController");
  const auto start = get("StartMovie"), stop = get("StopMovie"), task = get("MoviesTask");
  const auto preroll = get("PrerollMovie");

  GuestMemory memory;
  std::string memory_error;
  assert(memory.init(true, memory_error));
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  auto* globals = load(&allocator, &managers);
  InterfaceLib::Rect port_bounds{};
  port_bounds.right = 720;
  port_bounds.bottom = 540;
  auto& port = globals->grafPorts.AllocateColorGrafPort(port_bounds);
  globals->grafPorts.SetCurrentPort(port);
  auto* bytes = allocator.Allocate(Common::AllocationDetails("movie test", 512), 512);
  std::memset(bytes, 0, 512);
  const uint32_t base = allocator.ToIntPtr(bytes);
  bytes[0] = static_cast<uint8_t>(filename.size());
  std::memcpy(bytes + 1, filename.data(), filename.size());
  PPCVM::MachineState state{};
  state.r3 = static_cast<uint32_t>(-100); state.r4 = 2;
  state.r5 = base; state.r6 = base + 256;
  make(globals, &state);
  assert(static_cast<int32_t>(state.r3) == 0);

  state = {}; enter(globals, &state); assert(state.r3 == 0);
  state = {}; state.r3 = 0; state.r4 = base + 328; state.r5 = 1;
  open_movie(globals, &state); assert(static_cast<int16_t>(state.r3) == -50);
  state = {}; state.r3 = base + 256; state.r4 = base + 328; state.r5 = 1;
  open_movie(globals, &state); assert(state.r3 == 0);
  const int16_t ref = static_cast<int16_t>(memory.r16(base + 328));
  state = {}; state.r3 = base + 332; state.r4 = static_cast<uint32_t>(ref);
  state.r5 = base + 336; state.r7 = 1;
  create(globals, &state); assert(state.r3 == 0);
  const uint32_t movie = memory.r32(base + 332);
  assert(movie);
  state = {}; state.r3 = static_cast<uint32_t>(ref); close_movie(globals, &state);
  assert(state.r3 == 0);
  state = {}; state.r3 = movie; state.r4 = base + 340;
  get_box(globals, &state);
  assert(memory.r16(base + 340) == 0 && memory.r16(base + 342) == 0);
  assert(memory.r16(base + 344) == 480 && memory.r16(base + 346) == 640);

  // Controller coordinates are deliberately offset within the port.
  memory.w16(base + 348, 30); memory.w16(base + 350, 20);
  memory.w16(base + 352, 510); memory.w16(base + 354, 660);
  state = {}; state.r3 = movie; state.r4 = base + 348;
  controller(globals, &state);
  const uint32_t controller_id = state.r3;
  assert(controller_id);
  state = {}; state.r3 = movie; dispose(globals, &state);
  state = {}; error(globals, &state); assert(static_cast<int16_t>(state.r3) == -47);
  state = {}; state.r3 = movie; state.r4 = 0; state.r5 = 0x10000;
  preroll(globals, &state); assert(state.r3 == 0);
  CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
  assert(context);
  const uint8_t rows[] = {
      0, 255, 0, 0, 0, 255, 0, 0,
      0, 0, 0, 255, 0, 0, 0, 255};
  assert(draw_frame(context, rows, sizeof(rows), 2, 2, 8, CGRectMake(0, 538, 2, 2)));
  CGContextFlush(context);
  const size_t stride = CGBitmapContextGetBytesPerRow(context);
  const auto* data = static_cast<const uint8_t*>(CGBitmapContextGetData(context));
  assert(data);
  assert(data[1] == 255 && data[2] == 0 && data[3] == 0);
  assert(data[stride + 1] == 0 && data[stride + 2] == 0 && data[stride + 3] == 255);
  CGContextSetRGBFillColor(context, 0, 1, 0, 1);
  CGContextFillRect(context, CGRectMake(0, 0, 720, 540));
  CGContextFlush(context);
  std::vector<uint8_t> original(data, data + stride * 540), first;
  state = {}; state.r3 = movie; start(globals, &state);
  InterfaceLib::Rect other_bounds{};
  other_bounds.right = other_bounds.bottom = 8;
  auto& other_port = globals->grafPorts.AllocateColorGrafPort(other_bounds);
  globals->grafPorts.SetCurrentPort(other_port);
  assert(!globals->uiChannel);
  state = {}; state.r3 = movie; task(globals, &state);
  state = {}; error(globals, &state); assert(static_cast<int16_t>(state.r3) == 0);
  CGContextFlush(context);
  assert(!std::equal(original.begin(), original.end(), data));
  assert(&globals->grafPorts.GetCurrentPort() == &other_port);
  bool drawn = false, advanced = false;
  for (int i = 0; i < 50 && !advanced; ++i) {
    usleep(100000);
    globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 720, 540)});
    state = {}; state.r3 = movie; task(globals, &state);
    assert(&globals->grafPorts.GetCurrentPort() == &other_port);
    const CGRect dirty = globals->grafPorts.EndUpdate(port);
    state = {}; error(globals, &state); assert(static_cast<int16_t>(state.r3) == 0);
    assert(!CGRectIsNull(dirty) && !CGRectIsEmpty(dirty));
    CGContextFlush(context);
    std::vector<uint8_t> current(data, data + stride * 540);
    if (!drawn && current != original) { first = current; drawn = true; }
    else if (drawn && current != first) advanced = true;
  }
  assert(drawn && advanced);
  // The frame must not paint the top-left corner outside its destination.
  assert(std::equal(original.begin(), original.begin() + 4, data));

  state = {}; state.r3 = movie; stop(globals, &state);
  state = {}; state.r3 = controller_id; dispose_controller(globals, &state); assert(state.r3 == 0);
  state = {}; state.r3 = movie; dispose(globals, &state);
  state = {}; exit(globals, &state);
  release(globals);

  // A dead QuickTime helper must not strand file-manager references or poison
  // the separate filesystem service or the next movie session.
  const size_t open_files = globals->classixOpenFiles.size();
  const auto before = children();
  state = {}; enter(globals, &state); assert(state.r3 == 0);
  const auto after = children();
  std::vector<pid_t> added;
  std::set_difference(after.begin(), after.end(), before.begin(), before.end(),
                      std::back_inserter(added));
  assert(added.size() == 1);
  const pid_t helper = added.front();
  state = {}; state.r3 = base + 256; state.r4 = base + 328; state.r5 = 1;
  open_movie(globals, &state); assert(state.r3 == 0);
  const int16_t failed_ref = static_cast<int16_t>(memory.r16(base + 328));
  globals->grafPorts.SetCurrentPort(port);
  state = {}; state.r3 = base + 332; state.r4 = static_cast<uint32_t>(failed_ref);
  state.r5 = base + 336; state.r7 = 1;
  create(globals, &state); assert(state.r3 == 0);
  state = {}; state.r3 = memory.r32(base + 332); state.r4 = base + 348;
  controller(globals, &state); assert(state.r3);
  assert(kill(helper, SIGKILL) == 0);
  release(globals);
  int status;
  errno = 0;
  assert(waitpid(helper, &status, WNOHANG) == -1 && errno == ECHILD);
  assert(globals->classixOpenFiles.size() == open_files);
  state = {}; enter(globals, &state); assert(state.r3 == 0);
  state = {}; state.r3 = base + 256; state.r4 = base + 328; state.r5 = 1;
  open_movie(globals, &state); assert(state.r3 == 0);
  state = {}; state.r3 = memory.r16(base + 328); close_movie(globals, &state);
  assert(state.r3 == 0);
  state = {}; exit(globals, &state);
  release(globals);
  allocator.Deallocate(bytes);
  unload(globals);
  dlclose(library);
  std::puts("Classix QuickTime bridge ok");
}
