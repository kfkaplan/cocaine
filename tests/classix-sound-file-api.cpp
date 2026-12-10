#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"
#include "Interpreter.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {
bool check(bool value, const char* message) {
  if (!value) std::fprintf(stderr, "FAIL %s\n", message);
  return value;
}
struct Fixture {
  std::string root, cocaine, volume, file;
  bool create() {
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd))) return false;
    root = std::string(cwd) + "/.classix-sound-api-" + std::to_string(getpid());
    if (mkdir(root.c_str(), 0700)) { root.clear(); return false; }
    cocaine = root + "/.cocaine";
    volume = cocaine + "/classix";
    file = volume + "/NotAIFF";
    if (mkdir(cocaine.c_str(), 0700) || mkdir(volume.c_str(), 0700)) return false;
    const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return false;
    const char bytes[12] = {};
    const bool written = write(fd, bytes, sizeof(bytes)) == sizeof(bytes);
    close(fd);
    return written && setenv("COCAINE_SYSROOT", root.c_str(), 1) == 0;
  }
  ~Fixture() {
    if (!file.empty()) unlink(file.c_str());
    if (!volume.empty()) rmdir(volume.c_str());
    if (!cocaine.empty()) rmdir(cocaine.c_str());
    if (!root.empty()) rmdir(root.c_str());
  }
};
struct NestedPollFixture {
  const Common::UInt32* loop = nullptr;
  const uint8_t* first = nullptr;
  uint32_t callbacks_during_native = 0;
  void (*status)(InterfaceLib::Globals*, PPCVM::MachineState*) = nullptr;
  uint32_t channel = 0, status_address = 0;
} nested_poll;
void nested_status(void* context, PPCVM::MachineState*) {
  PPCVM::MachineState probe{};
  probe.r3 = nested_poll.channel;
  probe.r4 = 16;
  probe.r5 = nested_poll.status_address;
  nested_poll.status(static_cast<InterfaceLib::Globals*>(context), &probe);
}
void slow_native(void*, PPCVM::MachineState*) {
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
}
bool read_all(int fd, void* data, size_t size) {
  auto* p = static_cast<uint8_t*>(data);
  while (size) {
    const ssize_t count = read(fd, p, size);
    if (count <= 0) return false;
    p += count;
    size -= count;
  }
  return true;
}
int color_helper() {
  uint8_t header[7];
  if (!read_all(STDIN_FILENO, header, sizeof(header)) || header[0] != 'I') return 1;
  const size_t size = uint32_t(header[1]) << 24 | uint32_t(header[2]) << 16 |
                      uint32_t(header[3]) << 8 | header[4];
  if (size < 8 || size > 2056 || header[5] != 0 || header[6] != 3) return 1;
  std::vector<uint8_t> table(size);
  if (!read_all(STDIN_FILENO, table.data(), size)) return 1;
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  std::vector<uint8_t> response(6 + 512 + 518);
  std::memcpy(response.data(), table.data(), 4);
  response[5] = 3;
  size_t sent = 0;
  while (sent < response.size()) {
    const ssize_t count = write(STDOUT_FILENO, response.data() + sent, response.size() - sent);
    if (count <= 0) return 1;
    sent += count;
  }
  return 0;
}
void run_nested_guest(void* context, PPCVM::MachineState*) {
  auto* globals = static_cast<InterfaceLib::Globals*>(context);
  PPCVM::MachineState state{};
  state.r2 = globals->allocator.ToIntPtr(globals);
  PPCVM::Execution::Interpreter nested(globals->allocator, state);
  std::thread stop([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    nested.Interrupt();
  });
  try {
    nested.Execute(nested_poll.loop);
  } catch (const std::exception&) {
  }
  stop.join();
  const auto* p = nested_poll.first + 12;
  nested_poll.callbacks_during_native =
      uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
}

int main(int argc, char** argv) {
  if (argc > 1 && std::strcmp(argv[1], "--sysroot") == 0) return color_helper();
  if (argc != 2 && argc != 4) return 1;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    std::fprintf(stderr, "%s\n", dlerror());
    return 1;
  }
  if (argc == 4) {
    using Configure = void (*)(const char*, const char*);
    auto configure = reinterpret_cast<Configure>(dlsym(library, "classix_configure_filesystem"));
    if (!configure) return 1;
    configure(argv[2], argv[3]);
  }
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Unload = void (*)(InterfaceLib::Globals*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto create = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SndNewChannel"));
  auto start = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SndStartFilePlay"));
  auto gestalt = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Gestalt"));
  auto double_buffer = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SndPlayDoubleBuffer"));
  auto pause = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SndPauseFilePlay"));
  auto stop = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SndStopFilePlay"));
  auto dispose = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SndDisposeChannel"));
  auto open_file = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSpOpenDF"));
  auto close_file = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSClose"));
  if (!load || !unload || !create || !start || !gestalt || !double_buffer || !pause || !stop || !dispose ||
      !open_file || !close_file) return 1;
  Fixture fixture;
  if (!fixture.create()) return 1;
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) return 1;
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  auto* globals = load(&allocator, &managers);
  auto& alloc = static_cast<Common::Allocator&>(allocator);
  auto* output = alloc.Allocate("sound channel output", 4);
  std::memset(output, 0, 4);
  PPCVM::MachineState state{};
  state.r3 = 0x736e6420;
  state.r4 = allocator.ToIntPtr(output);
  gestalt(globals, &state);
  const uint32_t sound_attributes = reinterpret_cast<Common::UInt32*>(output)->Get();
  bool ok = check(state.r3 == 0 && (sound_attributes & 0x1001) == 0x1001 &&
                      (sound_attributes & 0xc00) == 0,
                  "sound Gestalt reports PCM capabilities without claiming interrupt support");
  std::memset(output, 0, 4);
  state.r3 = allocator.ToIntPtr(output);
  state.r4 = 5;
  state.r5 = 0x80;
  create(globals, &state);
  ok &= check(state.r3 == 0, "create a sampled sound channel");
  uint32_t channel = reinterpret_cast<Common::UInt32*>(output)->Get();
  state.r3 = channel;
  state.r4 = 0x1234;
  double_buffer(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == -50,
              "double-buffer playback rejects an invalid header");
  state.r3 = 0x1234;
  double_buffer(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == -205,
              "double-buffer playback rejects invalid channels");
  auto* header = alloc.Allocate("double buffer header", 24);
  auto* first = alloc.Allocate("double buffer first", 16 + 2205);
  auto* second = alloc.Allocate("double buffer second", 16 + 44100);
  auto* callback = alloc.Allocate("Instantiable section doubleback test", 48);
  std::memset(header, 0, 24);
  std::memset(first, 0x80, 16 + 2205);
  std::memset(second, 0x80, 16 + 44100);
  auto put16 = [](uint8_t* p, uint16_t x) {
    p[0] = x >> 8; p[1] = x;
  };
  auto put32 = [&](uint8_t* p, uint32_t x) {
    put16(p, x >> 16); put16(p + 2, x);
  };
  auto get32 = [](const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
  };
  put16(header, 1);
  put16(header + 2, 8);
  put32(header + 8, 44100u << 16);
  put32(header + 12, allocator.ToIntPtr(first));
  put32(header + 16, allocator.ToIntPtr(second));
  put32(header + 20, allocator.ToIntPtr(callback));
  put32(first, 2205);
  put32(first + 4, 1);
  put32(second, 4410);
  put32(second + 4, 5);
  put32(second + 8, 0);
  // Store the channel and callback stack in dbUserInfo, then refill.
  put32(callback, 0x90640008);       // stw r3,8(r4)
  put32(callback + 4, 0x9024000c);   // stw r1,12(r4)
  put32(callback + 8, 0x38000005);   // li r0,5
  put32(callback + 12, 0x90040004);  // stw r0,4(r4)
  put32(callback + 16, 0x4e800020);  // blr
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  state.r1 = 0x12345000;
  double_buffer(globals, &state);
  ok &= check(state.r3 == 0, "double-buffer playback starts");
  const auto status = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SndChannelStatus"));
  auto* channel_status = alloc.Allocate("double buffer status", 16);
  if (!status) return 1;
  for (int i = 0; i < 100 && get32(first + 8) != channel; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    PPCVM::MachineState probe{};
    probe.r3 = channel;
    probe.r4 = 16;
    probe.r5 = allocator.ToIntPtr(channel_status);
    status(globals, &probe);
  }
  ok &= check(get32(first + 8) == channel && get32(first + 12) != 0x12345000 &&
                  get32(first + 12) != 0 && get32(first + 4) == 5,
              "safe-point PPC doubleback gets channel, buffer and a dedicated stack");
  for (int i = 0; i < 100 && get32(second + 8) != channel; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    PPCVM::MachineState probe{};
    probe.r3 = channel;
    probe.r4 = 16;
    probe.r5 = allocator.ToIntPtr(channel_status);
    status(globals, &probe);
  }
  ok &= check(get32(second + 8) == channel,
              "last exhausted buffer gets its callback");
  put32(header + 8, 0x2b7745d1);
  put32(first, 1024); put32(second, 1024);
  put32(first + 4, 1); put32(second + 4, 1);
  put32(first + 8, 0); put32(second + 8, 0);
  put32(first + 12, 0); put32(second + 12, 0);
  put32(callback, 0x90640008);       // stw r3,8(r4)
  put32(callback + 4, 0x80a4000c);   // lwz r5,12(r4)
  put32(callback + 8, 0x38a50001);   // addi r5,r5,1
  put32(callback + 12, 0x90a4000c);  // stw r5,12(r4)
  put32(callback + 16, 0x38000001);  // li r0,1
  put32(callback + 20, 0x90040004);  // stw r0,4(r4)
  put32(callback + 24, 0x4e800020);  // blr
  auto* transition = alloc.Allocate("Transition Vector [doubleback test]", 8);
  put32(transition, allocator.ToIntPtr(callback));
  put32(transition + 4, allocator.ToIntPtr(globals));
  const auto new_descriptor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewRoutineDescriptor"));
  const auto dispose_descriptor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeRoutineDescriptor"));
  if (!new_descriptor || !dispose_descriptor) return 1;
  PPCVM::MachineState descriptor_state{};
  descriptor_state.r3 = allocator.ToIntPtr(transition);
  descriptor_state.r4 = 0x3c0;
  descriptor_state.r5 = 1;
  new_descriptor(globals, &descriptor_state);
  const uint32_t ppc_descriptor = descriptor_state.r3;
  put32(header + 20, ppc_descriptor);
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  ok &= check(state.r3 == 0, "continuous double-buffer playback starts");
  std::this_thread::sleep_for(std::chrono::milliseconds(120));
  ok &= check(get32(first + 12) == 0 && get32(first + 4) == 1,
              "audio worker does not access guest buffers or run callbacks");
  auto* loop = alloc.Allocate("pure guest loop", 4);
  put32(loop, 0x48000000);            // b .
  PPCVM::MachineState loop_state{};
  loop_state.r1 = 0x12345000;
  loop_state.r17 = 0x13579bdf;
  loop_state.ctr = 0x2468ace0;
  loop_state.fpr[1] = 3.25;
  PPCVM::Execution::Interpreter interpreter(allocator, loop_state);
  const auto saved_state = loop_state;
  std::thread stop_loop([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(450));
    interpreter.Interrupt();
  });
  try {
    interpreter.Execute(reinterpret_cast<const Common::UInt32*>(loop));
  } catch (const std::exception&) {
  }
  stop_loop.join();
  ok &= check(get32(first + 12) >= 2 && get32(second + 12) >= 1 &&
                  get32(first + 8) == channel && get32(second + 8) == channel,
              "pure PPC computation services repeated EV-sized doublebacks");
  ok &= check(std::memcmp(&loop_state, &saved_state, sizeof(loop_state)) == 0,
              "interpreter polling preserves the interrupted PPC state");
  alloc.Deallocate(loop);
  const auto command = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SndDoImmediate"));
  const auto tick = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TickCount"));
  if (!command || !tick) return 1;
  auto* quiet = alloc.Allocate("quiet command", 8);
  std::memset(quiet, 0, 8);
  put16(quiet, 3);
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(quiet);
  command(globals, &state);
  ok &= check(state.r3 == 0, "quiet cancels streaming");
  put32(first + 4, 1); put32(second + 4, 1);
  put32(first + 12, 0); put32(second + 12, 0);
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  ok &= check(state.r3 == 0, "restart streaming for TickCount loop");
  auto* native_tick = alloc.Allocate<PPCVM::Execution::NativeCall>(
      "TickCount poll test", *reinterpret_cast<PPCVM::Execution::NativeCallback*>(tick));
  auto* tick_loop = alloc.Allocate("TickCount guest loop", 8);
  const uint32_t tick_loop_address = allocator.ToIntPtr(tick_loop);
  const int32_t tick_delta = int32_t(allocator.ToIntPtr(native_tick) - tick_loop_address);
  if (tick_delta < -0x2000000 || tick_delta >= 0x2000000) return 1;
  put32(tick_loop, 0x48000001 | (uint32_t(tick_delta) & 0x03fffffc));
  put32(tick_loop + 4, 0x4bfffffc);  // b tick_loop
  PPCVM::MachineState tick_loop_state{};
  tick_loop_state.r1 = 0x12345000;
  tick_loop_state.r2 = allocator.ToIntPtr(globals);
  tick_loop_state.r17 = 0x13579bdf;
  tick_loop_state.fpr[1] = 3.25;
  PPCVM::Execution::Interpreter tick_interpreter(allocator, tick_loop_state);
  std::thread stop_tick_loop([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(450));
    tick_interpreter.Interrupt();
  });
  try {
    tick_interpreter.Execute(reinterpret_cast<const Common::UInt32*>(tick_loop));
  } catch (const std::exception&) {
  }
  stop_tick_loop.join();
  ok &= check(get32(first + 12) >= 2 && get32(second + 12) >= 1 &&
                  tick_loop_state.r1 == 0x12345000 && tick_loop_state.r17 == 0x13579bdf &&
                  tick_loop_state.fpr[1] == 3.25,
              "TickCount-heavy guest loop refills without corrupting guest state");
  alloc.Deallocate(tick_loop);
  alloc.Deallocate(static_cast<void*>(native_tick));
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(quiet);
  command(globals, &state);
  put32(first + 4, 1); put32(second + 4, 1);
  put32(first + 12, 0); put32(second + 12, 0);
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  auto* native_slow = alloc.Allocate<PPCVM::Execution::NativeCall>(
      "slow native poll test", *reinterpret_cast<PPCVM::Execution::NativeCallback*>(slow_native));
  auto* slow_loop = alloc.Allocate("slow native guest loop", 8);
  const int32_t slow_delta = int32_t(allocator.ToIntPtr(native_slow) - allocator.ToIntPtr(slow_loop));
  if (slow_delta < -0x2000000 || slow_delta >= 0x2000000) return 1;
  put32(slow_loop, 0x48000001 | (uint32_t(slow_delta) & 0x03fffffc));
  put32(slow_loop + 4, 0x4bfffffc);
  PPCVM::MachineState slow_state{};
  slow_state.r2 = allocator.ToIntPtr(globals);
  PPCVM::Execution::Interpreter slow_interpreter(allocator, slow_state);
  std::thread stop_slow([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(450));
    slow_interpreter.Interrupt();
  });
  try {
    slow_interpreter.Execute(reinterpret_cast<const Common::UInt32*>(slow_loop));
  } catch (const std::exception&) {
  }
  stop_slow.join();
  ok &= check(get32(first + 12) >= 2 && get32(second + 12) >= 1,
              "slow native-call loops service doublebacks after returning to guest code");
  alloc.Deallocate(slow_loop);
  alloc.Deallocate(static_cast<void*>(native_slow));
  const auto configure_color = reinterpret_cast<void (*)(const char*, const char*)>(
      dlsym(library, "classix_configure_color_manager"));
  const auto make_itable = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_MakeITable"));
  if (!configure_color || !make_itable) return 1;
  char executable[PATH_MAX];
  if (!realpath(argv[0], executable)) return 1;
  configure_color(executable, fixture.root.c_str());
  auto* color_table = alloc.Allocate("audio wait color table", 16);
  auto* color_handle = alloc.Allocate<Common::UInt32>("audio wait color handle");
  auto* inverse_handle = alloc.Allocate<Common::UInt32>("audio wait inverse handle");
  std::memset(color_table, 0, 16);
  color_handle->Set(allocator.ToIntPtr(color_table));
  inverse_handle->Set(0);
  for (unsigned depth : {1u, 2u}) {
    state.r3 = channel;
    state.r4 = allocator.ToIntPtr(quiet);
    command(globals, &state);
    put32(first + 4, 1); put32(second + 4, 1);
    put32(first + 12, 0); put32(second + 12, 0);
    state = {};
    state.r3 = channel;
    state.r4 = allocator.ToIntPtr(header);
    double_buffer(globals, &state);
    PPCVM::MachineState color_state{};
    color_state.r3 = allocator.ToIntPtr(color_handle);
    color_state.r4 = allocator.ToIntPtr(inverse_handle);
    color_state.r5 = 3;
    for (unsigned i = 0; i < depth; ++i) allocator.EnterGuestNative();
    make_itable(globals, &color_state);
    for (unsigned i = 0; i < depth; ++i) allocator.LeaveGuestNative();
    const uint32_t callbacks = get32(first + 12) + get32(second + 12);
    ok &= check(depth == 1 ? callbacks >= 3 : callbacks == 0,
                depth == 1 ? "long color-helper wait services sound doublebacks" :
                             "nested native color-helper wait cannot service doublebacks");
  }
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(quiet);
  command(globals, &state);
  put32(first + 4, 1); put32(second + 4, 1);
  // A new seed misses MakeITable's answer cache, so the helper wait happens.
  put32(color_table, 1);
  const uint32_t color_address = allocator.ToIntPtr(color_table);
  put32(callback + 24, 0x3cc00000 | (color_address >> 16));       // lis r6,high(table)
  put32(callback + 28, 0x60c60000 | (color_address & 0xffff));     // ori r6,r6,low(table)
  put32(callback + 32, 0x38000007);                                // li r0,7
  put32(callback + 36, 0x90060000);                                // stw r0,0(r6)
  put32(callback + 40, 0x4e800020);                                // blr
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  PPCVM::MachineState color_state{};
  color_state.r3 = allocator.ToIntPtr(color_handle);
  color_state.r4 = allocator.ToIntPtr(inverse_handle);
  color_state.r5 = 3;
  bool rejected_mutation = false;
  allocator.EnterGuestNative();
  try {
    make_itable(globals, &color_state);
  } catch (const std::exception&) {
    rejected_mutation = true;
  }
  allocator.LeaveGuestNative();
  ok &= check(rejected_mutation && get32(color_table) == 7,
              "color-helper wait rejects a callback-mutated input table");
  put32(callback + 24, 0x4e800020);
  alloc.Deallocate(color_table);
  alloc.Deallocate(static_cast<void*>(color_handle));
  const auto dispose_handle = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeHandle"));
  if (!dispose_handle) return 1;
  PPCVM::MachineState dispose_inverse{};
  dispose_inverse.r3 = allocator.ToIntPtr(inverse_handle);
  dispose_handle(globals, &dispose_inverse);
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(quiet);
  command(globals, &state);
  const uint32_t count_after_quiet = get32(first + 12) + get32(second + 12);
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  PPCVM::MachineState quiet_probe{};
  quiet_probe.r3 = channel;
  quiet_probe.r4 = 16;
  quiet_probe.r5 = allocator.ToIntPtr(channel_status);
  status(globals, &quiet_probe);
  ok &= check(get32(first + 12) + get32(second + 12) == count_after_quiet,
              "quiet discards pending callbacks");
  put32(first + 4, 1); put32(second + 4, 1);
  put32(first + 12, 0); put32(second + 12, 0);
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  auto* nested_status_call = alloc.Allocate<PPCVM::Execution::NativeCall>(
      "nested channel status", *reinterpret_cast<PPCVM::Execution::NativeCallback*>(nested_status));
  auto* inner_loop = alloc.Allocate("nested guest loop", 8);
  const int32_t status_delta =
      int32_t(allocator.ToIntPtr(nested_status_call) - allocator.ToIntPtr(inner_loop));
  if (status_delta < -0x2000000 || status_delta >= 0x2000000) return 1;
  put32(inner_loop, 0x48000001 | (uint32_t(status_delta) & 0x03fffffc));
  put32(inner_loop + 4, 0x48000000);
  nested_poll = {reinterpret_cast<const Common::UInt32*>(inner_loop), first, 0,
                 status, channel, allocator.ToIntPtr(channel_status)};
  std::this_thread::sleep_for(std::chrono::milliseconds(120));
  auto* nested_native = alloc.Allocate<PPCVM::Execution::NativeCall>(
      "nested native test", *reinterpret_cast<PPCVM::Execution::NativeCallback*>(run_nested_guest));
  auto* outer_loop = alloc.Allocate("outer guest loop", 8);
  const uint32_t outer_address = allocator.ToIntPtr(outer_loop);
  const int32_t nested_delta = int32_t(allocator.ToIntPtr(nested_native) - outer_address);
  if (nested_delta < -0x2000000 || nested_delta >= 0x2000000) return 1;
  put32(outer_loop, 0x48000001 | (uint32_t(nested_delta) & 0x03fffffc));
  put32(outer_loop + 4, 0x48000000);
  PPCVM::MachineState outer_state{};
  outer_state.r2 = allocator.ToIntPtr(globals);
  PPCVM::Execution::Interpreter outer(allocator, outer_state);
  std::thread stop_outer([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(450));
    outer.Interrupt();
  });
  try {
    outer.Execute(reinterpret_cast<const Common::UInt32*>(outer_loop));
  } catch (const std::exception&) {
  }
  stop_outer.join();
  ok &= check(nested_poll.callbacks_during_native == 0 &&
                  get32(first + 12) >= 1 && get32(second + 12) >= 1,
              "nested guest execution cannot reenter an active native call");
  alloc.Deallocate(outer_loop);
  alloc.Deallocate(static_cast<void*>(nested_native));
  alloc.Deallocate(inner_loop);
  alloc.Deallocate(static_cast<void*>(nested_status_call));
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(quiet);
  command(globals, &state);
  put32(first + 4, 1); put32(second + 4, 1);
  put32(first + 12, 0); put32(second + 12, 0);
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  const auto delay = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Delay"));
  if (!delay) return 1;
  PPCVM::MachineState delay_state{};
  delay_state.r3 = 18;
  delay_state.r4 = allocator.ToIntPtr(channel_status);
  delay_state.r17 = 0x13579bdf;
  delay(globals, &delay_state);
  ok &= check(get32(first + 12) >= 1 && get32(second + 12) >= 1 &&
                  delay_state.r17 == 0x13579bdf,
              "Delay services streaming at its explicit native safe points");
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(quiet);
  command(globals, &state);
  alloc.Deallocate(quiet);
  descriptor_state.r3 = ppc_descriptor;
  dispose_descriptor(globals, &descriptor_state);
  alloc.Deallocate(transition);
  state.r3 = channel;
  state.r4 = 1;
  dispose(globals, &state);
  std::memset(output, 0, 4);
  state = {};
  state.r3 = allocator.ToIntPtr(output);
  state.r4 = 5;
  state.r5 = 0x80;
  create(globals, &state);
  channel = reinterpret_cast<Common::UInt32*>(output)->Get();
  auto* code68 = alloc.Allocate("68k doubleback", 20);
  auto* descriptor = alloc.Allocate("68k doubleback descriptor",
      sizeof(InterfaceLib::RoutineDescriptor) + sizeof(InterfaceLib::RoutineRecord));
  std::memset(descriptor, 0, sizeof(InterfaceLib::RoutineDescriptor) +
                                  sizeof(InterfaceLib::RoutineRecord));
  auto* rd = reinterpret_cast<InterfaceLib::RoutineDescriptor*>(descriptor);
  rd->goMixedModeTrap.Set(0xaafe);
  rd->routineRecords[0].procInfo.Set(0x3c0);
  rd->routineRecords[0].procDescriptor.Set(allocator.ToIntPtr(code68));
  put16(code68, 0x206f); put16(code68 + 2, 4);     // movea.l 4(sp),a0
  put16(code68 + 4, 0x216f); put16(code68 + 6, 8);
  put16(code68 + 8, 8);                            // move.l 8(sp),8(a0)
  put16(code68 + 10, 0x217c); put32(code68 + 12, 5);
  put16(code68 + 16, 4);                           // move.l #5,4(a0)
  put16(code68 + 18, 0x4e75);                    // rts
  put32(first + 4, 1);
  put32(first + 8, 0);
  put32(second + 4, 5);
  put32(second + 8, 0);
  put32(header + 8, 44100u << 16);
  put32(header + 20, allocator.ToIntPtr(descriptor));
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  ok &= check(state.r3 == 0, "68k doubleback playback starts");
  for (int i = 0; i < 100 && get32(first + 8) != channel; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    PPCVM::MachineState probe{};
    probe.r3 = channel;
    probe.r4 = 16;
    probe.r5 = allocator.ToIntPtr(channel_status);
    status(globals, &probe);
  }
  ok &= check(get32(first + 8) == channel && get32(first + 4) == 5,
              "safe-point 68k Pascal doubleback receives channel and buffer");
  for (int i = 0; i < 100 && get32(second + 8) != channel; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    PPCVM::MachineState probe{};
    probe.r3 = channel;
    probe.r4 = 16;
    probe.r5 = allocator.ToIntPtr(channel_status);
    status(globals, &probe);
  }
  ok &= check(get32(second + 8) == channel,
              "status can deliver the last 68k doubleback before disposal");
  state.r3 = channel;
  state.r4 = 1;
  dispose(globals, &state);

  std::memset(output, 0, 4);
  state = {};
  state.r3 = allocator.ToIntPtr(output);
  state.r4 = 5;
  state.r5 = 0x80;
  create(globals, &state);
  channel = reinterpret_cast<Common::UInt32*>(output)->Get();
  put32(first, 1024); put32(second, 1024);
  put32(first + 4, 1); put32(second + 4, 1);
  put32(first + 8, 0); put32(second + 8, 0);
  state = {};
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  ok &= check(state.r3 == 0, "cancellation test starts streaming");
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  ok &= check(get32(first + 8) == 0 && get32(second + 8) == 0,
              "audio worker leaves exhausted guest buffers untouched");
  state.r3 = channel;
  state.r4 = 1;
  dispose(globals, &state);
  PPCVM::MachineState after_dispose{};
  after_dispose.r3 = channel;
  after_dispose.r4 = 16;
  after_dispose.r5 = allocator.ToIntPtr(channel_status);
  status(globals, &after_dispose);
  ok &= check(state.r3 == 0 && get32(first + 8) == 0 && get32(second + 8) == 0,
              "disposing the channel cancels pending doublebacks");
  alloc.Deallocate(descriptor);
  alloc.Deallocate(code68);
  std::memset(output, 0, 4);
  state = {};
  state.r3 = allocator.ToIntPtr(output);
  state.r4 = 5;
  state.r5 = 0x80;
  create(globals, &state);
  channel = reinterpret_cast<Common::UInt32*>(output)->Get();
  auto* native_dispose = alloc.Allocate<PPCVM::Execution::NativeCall>(
      "reentrant sound dispose", *reinterpret_cast<PPCVM::Execution::NativeCallback*>(dispose));
  put32(callback, 0x90640008);       // stw r3,8(r4)
  put32(callback + 4, 0x7c0802a6);   // mflr r0
  put32(callback + 8, 0x90010008);   // stw r0,8(r1)
  put32(callback + 12, 0x38800001);  // li r4,1
  const int32_t dispose_delta =
      int32_t(allocator.ToIntPtr(native_dispose) - (allocator.ToIntPtr(callback) + 16));
  if (dispose_delta < -0x2000000 || dispose_delta >= 0x2000000) return 1;
  put32(callback + 16, 0x48000001 | (uint32_t(dispose_delta) & 0x03fffffc));
  put32(callback + 20, 0x80010008);  // lwz r0,8(r1)
  put32(callback + 24, 0x7c0803a6);  // mtlr r0
  put32(callback + 28, 0x4e800020);  // blr
  put32(first + 4, 1); put32(first + 8, 0);
  put32(second + 4, 1); put32(second + 8, 0);
  put32(header + 20, allocator.ToIntPtr(callback));
  state = {};
  state.r2 = allocator.ToIntPtr(globals);
  state.r3 = channel;
  state.r4 = allocator.ToIntPtr(header);
  double_buffer(globals, &state);
  ok &= check(state.r3 == 0, "reentrant disposal stream starts");
  for (int i = 0; i < 100 && get32(first + 8) != channel; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    PPCVM::MachineState probe{};
    probe.r3 = channel;
    probe.r4 = 16;
    probe.r5 = allocator.ToIntPtr(channel_status);
    status(globals, &probe);
  }
  PPCVM::MachineState disposed_status{};
  disposed_status.r3 = channel;
  disposed_status.r4 = 16;
  disposed_status.r5 = allocator.ToIntPtr(channel_status);
  status(globals, &disposed_status);
  ok &= check(get32(first + 8) == channel && int32_t(disposed_status.r3) == -50,
              "doubleback can dispose its own channel safely");
  alloc.Deallocate(static_cast<void*>(native_dispose));
  alloc.Deallocate(header);
  alloc.Deallocate(first);
  alloc.Deallocate(second);
  alloc.Deallocate(callback);
  alloc.Deallocate(channel_status);
  std::memset(output, 0, 4);
  state = {};
  state.r3 = allocator.ToIntPtr(output);
  state.r4 = 5;
  state.r5 = 0x80;
  create(globals, &state);
  channel = reinterpret_cast<Common::UInt32*>(output)->Get();
  auto invoke = [&](uint32_t chan, int16_t reference, uint16_t resource,
                    uint32_t size, uint32_t buffer, bool async, uint32_t completion = 0) {
    state = {};
    state.r3 = chan;
    state.r4 = static_cast<uint32_t>(static_cast<int32_t>(reference));
    state.r5 = resource;
    state.r6 = size;
    state.r7 = buffer;
    state.r9 = completion;
    state.r10 = async;
    start(globals, &state);
    return static_cast<int32_t>(state.r3);
  };
  ok &= check(invoke(channel, 0, 30000, 0x12000, 0, true) == -192,
              "fileRefNum zero resolves the resNum argument; a missing snd is resNotFound");
  auto* completion = alloc.Allocate("file-play completion fixture", 12);
  std::memset(completion, 0, 12);
  ok &= check(invoke(channel, 0, 30000, 0x12000, 0, true,
                     allocator.ToIntPtr(completion)) == -4 &&
                  invoke(channel, 0, 30000, 0x12000, 0, true, 0x1234) == -4,
              "nonnull async completion is unimpErr before resource lookup or callback dereference");
  ok &= check(invoke(channel, 0, 30000, 0x12000, 0, false, 0x1234) == -192,
              "synchronous play continues to ignore the async-only completion argument");
  alloc.Deallocate(completion);
  ok &= check(invoke(channel, 123, 0, 0, 0, true) == -51,
              "unknown file reference is rfNumErr, never a host descriptor");
  ok &= check(invoke(0, 0, 30000, 0, 0, true) == -205 &&
                  invoke(0x1234, 0, 30000, 0, 0, true) == -205,
              "asynchronous play requires an allocated valid channel");
  ok &= check(invoke(channel, 123, 12, 0, 0, true) == -50 &&
                  invoke(channel, 0, 30000, UINT32_MAX, 0, true) == -50 &&
                  invoke(channel, 0, 30000, 32, 0x1234, true) == -50,
              "invalid source and buffer parameters fail without starting playback");
  ok &= check(invoke(channel, 0, 30000, 32, allocator.ToIntPtr(globals), true) == -50,
              "host InterfaceLib globals cannot be used as an audio buffer");
  auto* buffer = alloc.Allocate("file-play buffer", 32);
  const uint32_t buffer_address = allocator.ToIntPtr(buffer);
  ok &= check(invoke(channel, 0, 30000, 32, buffer_address, true) == -192 &&
                  invoke(channel, 0, 30000, 16, buffer_address + 16, true) == -192 &&
                  invoke(channel, 0, 30000, 17, buffer_address + 16, true) == -50,
              "allocated buffers must fit in their guest allocation");
  alloc.Deallocate(buffer);
  constexpr uint32_t stack_buffer = 0x400000;
  const bool stack_mapped = memory.map(stack_buffer, 32, GuestMemory::kRead | GuestMemory::kWrite);
  ok &= check(stack_mapped && invoke(channel, 0, 30000, 32, stack_buffer, true) == -192,
              "mapped guest stack buffers remain valid");
  if (stack_mapped) memory.unmap(stack_buffer, 32);
  state.r3 = channel;
  pause(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == -211,
              "failed starts do not leave a busy file-play channel");
  state.r3 = channel;
  state.r4 = 1;
  stop(globals, &state);
  ok &= check(state.r3 == 0, "stopping an idle valid channel is harmless");
  auto* spec = alloc.Allocate("sound file FSSpec", 40);
  std::memset(spec, 0, 40);
  spec[5] = 2;
  spec[6] = 7;
  std::memcpy(spec + 7, "NotAIFF", 7);
  state.r3 = allocator.ToIntPtr(spec);
  state.r4 = 1;
  state.r5 = allocator.ToIntPtr(output);
  open_file(globals, &state);
  ok &= check(state.r3 == 0, "open a data fork through the shared File Manager");
  if (state.r3 == 0) {
    const int16_t reference = reinterpret_cast<Common::SInt16*>(output)->Get();
    const auto& file = globals->classixOpenFiles.back();
    if (argc == 4)
      ok &= check(file.remote != nullptr, "sound data fork uses filesystem service");
    const int fd = *file.descriptor;
    ok &= check(lseek(fd, 3, SEEK_SET) == 3, "set sound file mark");
    ok &= check(invoke(channel, reference, 0, 0, 0, true) == -208,
                "an open non-AIFF data fork returns badFileFormat");
    ok &= check(lseek(fd, 0, SEEK_CUR) == 3, "sound file read preserves file mark");
    state.r3 = static_cast<uint32_t>(static_cast<int32_t>(reference));
    close_file(globals, &state);
    ok &= check(state.r3 == 0 && invoke(channel, reference, 0, 0, 0, true) == -51,
                "closed guest references are not reused as host file descriptors");
  }
  alloc.Deallocate(spec);
  state.r3 = channel;
  state.r4 = 1;
  dispose(globals, &state);
  ok &= check(invoke(channel, 0, 30000, 0, 0, true) == -205,
              "disposed channels cannot start playback");
  auto* supplied_channel = alloc.Allocate("caller-owned sound channel", 36 + 3 * 8);
  std::memset(supplied_channel, 0, 36 + 3 * 8);
  reinterpret_cast<Common::UInt16*>(supplied_channel + 30)->Set(3);
  reinterpret_cast<Common::UInt32*>(supplied_channel + 12)->Set(0x12345678);
  const uint32_t supplied_address = allocator.ToIntPtr(supplied_channel);
  reinterpret_cast<Common::UInt32*>(output)->Set(supplied_address);
  state = {};
  state.r3 = allocator.ToIntPtr(output);
  state.r4 = 5;
  state.r5 = 0x80;
  create(globals, &state);
  ok &= check(state.r3 == 0 &&
                  reinterpret_cast<Common::UInt32*>(output)->Get() == supplied_address &&
                  reinterpret_cast<Common::UInt16*>(supplied_channel + 30)->Get() == 3 &&
                  reinterpret_cast<Common::UInt32*>(supplied_channel + 12)->Get() == 0x12345678 &&
                  invoke(supplied_address, 0, 30000, 0, 0, true) == -192,
              "caller-owned channel and queue length are retained");
  state.r3 = allocator.ToIntPtr(output);
  state.r4 = 5;
  state.r5 = 0x80;
  create(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == -205 &&
                  invoke(supplied_address, 0, 30000, 0, 0, true) == -192,
              "a channel cannot be initialized twice");
  state.r3 = supplied_address;
  state.r4 = 1;
  dispose(globals, &state);
  ok &= check(state.r3 == 0 && allocator.GetDetails(supplied_address) &&
                  invoke(supplied_address, 0, 30000, 0, 0, true) == -205,
              "disposing a channel leaves caller-owned storage intact");
  reinterpret_cast<Common::UInt16*>(supplied_channel + 30)->Set(4);
  reinterpret_cast<Common::UInt32*>(output)->Set(supplied_address);
  state.r3 = allocator.ToIntPtr(output);
  state.r4 = 5;
  state.r5 = 0x80;
  create(globals, &state);
  ok &= check(static_cast<int32_t>(state.r3) == -205,
              "caller-owned channel queue must fit its allocation");
  alloc.Deallocate(supplied_channel);
  alloc.Deallocate(output);
  unload(globals);
  dlclose(library);
  return ok ? 0 : 1;
}
