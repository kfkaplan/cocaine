#include "kernel/classix_allocator.h"
#include "kernel/classix_control_record.h"
#include "kernel/classix_window_record.h"
#include "InterfaceLib.h"
#include "ResourceTypes.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <fcntl.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void put16(uint8_t* bytes, size_t offset, uint16_t value) {
  bytes[offset] = value >> 8;
  bytes[offset + 1] = value;
}
void put32(uint8_t* bytes, size_t offset, uint32_t value) {
  put16(bytes, offset, value >> 16);
  put16(bytes, offset + 2, value);
}
std::vector<uint8_t> picture() {
  std::vector<uint8_t> bytes;
  auto shortValue = [&](uint16_t value) {
    bytes.push_back(value >> 8);
    bytes.push_back(value);
  };
  auto longValue = [&](uint32_t value) {
    shortValue(value >> 16);
    shortValue(value);
  };
  auto rect = [&] { shortValue(0); shortValue(0); shortValue(1); shortValue(1); };
  shortValue(0);
  rect();
  shortValue(0x98);
  shortValue(0x8001);
  rect();
  shortValue(0); shortValue(0);
  longValue(0); longValue(72u << 16); longValue(72u << 16);
  shortValue(0); shortValue(8); shortValue(1); shortValue(8);
  longValue(0); longValue(0); longValue(0);
  longValue(0); shortValue(0); shortValue(0);
  shortValue(0); shortValue(0xffff); shortValue(0); shortValue(0);
  rect(); rect(); shortValue(0);
  bytes.insert(bytes.end(), {2, 0, 0});
  put16(bytes.data(), 0, static_cast<uint16_t>(bytes.size()));
  return bytes;
}
}

int main(int argc, char** argv) {
  alignas(2) std::array<uint8_t, 48> itemList{};
  put16(itemList.data(), 0, 1);
  itemList[14] = 0x84;
  itemList[15] = 1;
  itemList[16] = 'A';
  itemList[30] = 8;
  itemList[31] = 2;
  itemList[32] = 'O';
  itemList[33] = 'K';
  const auto* ditl = reinterpret_cast<const InterfaceLib::Resources::DITL*>(itemList.data());
  auto items = ditl->EnumerateControls();
  if (!items.HasItem()) return 2;
  const auto first = items.GetControl();
  if (first.type != InterfaceLib::Control::Button || first.enabled || first.label != "A")
    return 3;
  items.MoveNext();
  if (!items.HasItem()) return 4;
  const auto second = items.GetControl();
  if (second.type != InterfaceLib::Control::StaticText || !second.enabled || second.label != "OK")
    return 5;
  items.MoveNext();
  if (items.HasItem()) return 6;

  if (argc != 2) return 1;
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    std::fprintf(stderr, "cannot load InterfaceLib: %s\n", dlerror());
    return 1;
  }
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using Unload = void (*)(InterfaceLib::Globals*);
  const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  const auto get = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetResource"));
  const auto get1 = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Get1Resource"));
  const auto getResInfo = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetResInfo"));
  const auto detachResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DetachResource"));
  const auto releaseResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ReleaseResource"));
  const auto callUniversalProc = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CallUniversalProc"));
  const auto countResources = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CountResources"));
  const auto count1Resources = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Count1Resources"));
  const auto getIndResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetIndResource"));
  const auto get1IndResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Get1IndResource"));
  const auto useResFile = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_UseResFile"));
  const auto closeResFile = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CloseResFile"));
  const auto resError = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ResError"));
  const auto setResLoad = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetResLoad"));
  const auto loadResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LoadResource"));
  const auto readPartialResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ReadPartialResource"));
  const auto setPalette = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetPalette"));
  const auto getMenuBar = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetMenuBar"));
  const auto setMenuBar = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetMenuBar"));
  const auto checkItem = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CheckItem"));
  const auto setItemMark = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetItemMark"));
  const auto getItemMark = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetItemMark"));
  const auto disposeHandle = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeHandle"));
  const auto getCTable = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetCTable"));
  const auto disposeCTable = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeCTable"));
  const auto getNewDialog = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetNewDialog"));
  const auto newDialog = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewDialog"));
  const auto newColorDialog = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewColorDialog"));
  const auto newHandleClear = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewHandleClear"));
  const auto disposeDialog = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeDialog"));
  const auto drawDialog = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DrawDialog"));
  const auto updateDialog = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_UpdateDialog"));
  const auto countDITL = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CountDITL"));
  const auto findDialogItem = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FindDialogItem"));
  const auto getDialogItem = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetDialogItem"));
  const auto setDialogItem = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetDialogItem"));
  const auto getDialogItemText = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetDialogItemText"));
  const auto setDialogItemText = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetDialogItemText"));
  const auto selectDialogItemText = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SelectDialogItemText"));
  const auto setDialogDefaultItem = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetDialogDefaultItem"));
  const auto setDialogCancelItem = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetDialogCancelItem"));
  const auto stdFilter = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_StdFilterProc"));
  const auto modalDialog = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ModalDialog"));
  const auto alert = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Alert"));
  const auto paramText = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ParamText"));
  const auto getAlertStage = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetAlertStage"));
  const auto resetAlertStage = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ResetAlertStage"));
  const auto postEvent = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PostEvent"));
  const auto flushEvents = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FlushEvents"));
  const auto getNextEvent = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetNextEvent"));
  const auto getKeys = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetKeys"));
  const auto showWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ShowWindow"));
  const auto hideWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_HideWindow"));
  const auto moveWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_MoveWindow"));
  const auto sizeWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SizeWindow"));
  const auto drawGrowIcon = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DrawGrowIcon"));
  const auto newControl = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewControl"));
  const auto drawControls = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DrawControls"));
  const auto findControl = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FindControl"));
  const auto testControl = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TestControl"));
  const auto setControlValue = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetControlValue"));
  const auto hiliteControl = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_HiliteControl"));
  const auto moveControl = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_MoveControl"));
  const auto sizeControl = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SizeControl"));
  const auto frontWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FrontWindow"));
  const auto selectWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SelectWindow"));
  const auto initialize = reinterpret_cast<Call>(dlsym(library, "InterfaceLib___LibraryInit"));
  const auto initGraf = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_InitGraf"));
  const auto initWindows = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_InitWindows"));
  const auto newCWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewCWindow"));
  const auto disposeWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeWindow"));
  const auto calcVisBehind = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CalcVisBehind"));
  const auto paintBehind = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PaintBehind"));
  const auto newRgn = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewRgn"));
  const auto setRectRgn = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetRectRgn"));
  const auto ptInRgn = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PtInRgn"));
  const auto disposeRgn = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeRgn"));
  const auto rectRgn = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_RectRgn"));
  const auto openPort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_OpenPort"));
  const auto closePort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ClosePort"));
  const auto setPort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetPort"));
  const auto openCPort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_OpenCPort"));
  const auto closeCPort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CloseCPort"));
  const auto drawPicture = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DrawPicture"));
  const auto setEntries = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetEntries"));
  const auto animatePalette = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_AnimatePalette"));
  const auto localToGlobal = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LocalToGlobal"));
  const auto getGrayRgn = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetGrayRgn"));
  const auto setMenuHeight = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LMSetMBarHeight"));
  const auto setOrigin = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetOrigin"));
  const auto closeWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CloseWindow"));
  const auto sendBehind = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SendBehind"));
  const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  if (!load || !get || !get1 || !getResInfo || !detachResource || !releaseResource || !callUniversalProc ||
      !countResources || !count1Resources ||
      !getIndResource || !get1IndResource || !useResFile || !closeResFile ||
      !resError || !setResLoad || !loadResource || !readPartialResource || !setPalette ||
      !getMenuBar || !setMenuBar || !checkItem || !setItemMark || !getItemMark || !disposeHandle ||
      !getCTable || !disposeCTable || !getNewDialog || !newDialog || !newColorDialog || !newHandleClear ||
      !disposeDialog || !drawDialog || !updateDialog || !countDITL || !findDialogItem ||
      !getDialogItem || !setDialogItem || !getDialogItemText || !setDialogItemText || !selectDialogItemText || !setDialogDefaultItem ||
      !setDialogCancelItem || !stdFilter || !modalDialog || !alert || !paramText ||
      !getAlertStage || !resetAlertStage || !postEvent || !flushEvents ||
      !getNextEvent || !getKeys || !showWindow || !hideWindow || !moveWindow || !sizeWindow || !drawGrowIcon ||
      !newControl || !drawControls || !findControl || !testControl || !setControlValue || !hiliteControl ||
      !moveControl || !sizeControl || !frontWindow || !selectWindow ||
      !initialize || !initGraf || !initWindows ||
      !newCWindow || !disposeWindow || !calcVisBehind || !paintBehind || !newRgn || !setRectRgn ||
      !ptInRgn || !disposeRgn || !rectRgn || !openPort || !closePort ||
      !setPort || !openCPort || !closeCPort || !drawPicture || !setEntries || !animatePalette ||
      !localToGlobal || !getGrayRgn || !setMenuHeight ||
      !setOrigin || !closeWindow || !sendBehind || !unload) {
    std::fprintf(stderr, "InterfaceLib is missing a resource entry point\n");
    return 1;
  }

  std::array<uint8_t, 326> fork{};
  put32(fork.data(), 0, 256);
  put32(fork.data(), 4, 264);
  put32(fork.data(), 8, 8);
  put32(fork.data(), 12, 62);
  put32(fork.data(), 256, 4);
  std::memcpy(fork.data() + 260, "MThd", 4);
  put16(fork.data(), 264 + 24, 28);
  put16(fork.data(), 264 + 26, 62);
  put16(fork.data(), 264 + 28, 0);
  std::memcpy(fork.data() + 264 + 30, "MIDI", 4);
  put16(fork.data(), 264 + 34, 1);
  put16(fork.data(), 264 + 36, 10);
  put16(fork.data(), 264 + 38, 7);
  put16(fork.data(), 264 + 40, 0xffff);
  put16(fork.data(), 264 + 50, 2);
  put16(fork.data(), 264 + 52, 0xffff);
  char path[80];
  std::snprintf(path, sizeof(path), "cocaine-resource-lookup-%ld", static_cast<long>(getpid()));
  const int fd = open(path, O_CREAT | O_EXCL | O_RDWR, 0600);
  if (fd < 0) return 1;
  if (fsetxattr(fd, "com.apple.ResourceFork", fork.data(), fork.size(), 0, 0) != 0) {
    std::perror("cannot create test resource fork");
    close(fd);
    unlink(path);
    return 1;
  }
  close(fd);

  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
    unlink(path);
    return 1;
  }
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  unsetenv("COCAINE_SYSROOT");
  managers.ResourceManager().LoadFileResources(path);
  auto* globals = load(&allocator, &managers);

  auto& colorAllocator = static_cast<Common::Allocator&>(allocator);
  {
    auto resource = [&] {
      PPCVM::MachineState state{};
      state.r3 = 0x4d494449;
      state.r4 = 7;
      get(globals, &state);
      return state.r3;
    };
    auto errorCode = [&] {
      PPCVM::MachineState state{};
      resError(globals, &state);
      return static_cast<int16_t>(state.r3);
    };
    const uint32_t first = resource();
    auto* entry = managers.ResourceManager().ResourceForHandle(first);
    if (!entry || entry->savedResourceData.size() != 4) return 168;
    entry->resourceChanged = true;
    PPCVM::MachineState state{};
    state.r3 = first;
    releaseResource(globals, &state);
    if (errorCode() != -198 || !allocator.GetDetails(first)) return 169;
    entry->resourceChanged = false;
    entry->begin()[0] = 'X';
    const auto original = allocator.GetDetails(first);
    state.r3 = first;
    releaseResource(globals, &state);
    if (errorCode() || allocator.GetDetails(first) == original ||
        managers.ResourceManager().ResourceForHandle(first)) return 170;
    state.r3 = first;
    releaseResource(globals, &state);
    if (errorCode() != -192) return 171;
    const uint32_t reloaded = resource();
    entry = managers.ResourceManager().ResourceForHandle(reloaded);
    if (!entry || std::memcmp(entry->begin(), "MThd", 4) ||
        allocator.GetDetails(reloaded) == original) return 172;

    auto code = colorAllocator.AllocateAuto("ReleaseResource callback", 32);
    auto* bytes = code.ToPointer<uint8_t>();
    auto descriptor = colorAllocator.AllocateAuto("ReleaseResource routine descriptor",
        sizeof(InterfaceLib::RoutineDescriptor) + sizeof(InterfaceLib::RoutineRecord));
    std::memset(descriptor.ToPointer<void>(), 0,
        sizeof(InterfaceLib::RoutineDescriptor) + sizeof(InterfaceLib::RoutineRecord));
    auto* routine = descriptor.ToPointer<InterfaceLib::RoutineDescriptor>();
    routine->goMixedModeTrap = 0xaafe;
    routine->routineRecords[0].procInfo = 0x3f1;
    routine->routineRecords[0].procDescriptor = allocator.ToIntPtr(bytes);
    for (bool stub : {false, true}) {
      const uint32_t handle = resource();
      const auto allocation = allocator.GetDetails(handle);
      put16(bytes, 0, 0x2f3c); // move.l #handle,-(sp)
      put32(bytes, 2, handle);
      size_t offset = 6;
      if (stub) {
        put16(bytes, offset, 0x4eb9); // jsr synthetic toolbox entry
        put32(bytes, offset + 2, 0xff00a9a3);
        offset += 6;
      } else {
        put16(bytes, offset, 0xa9a3);
        offset += 2;
      }
      put16(bytes, offset, 0x3038); // move.w ResErr,d0
      put16(bytes, offset + 2, 0x0a60);
      put16(bytes, offset + 4, 0x48c0); // ext.l d0
      put16(bytes, offset + 6, 0x4e75);
      state = {};
      state.r3 = allocator.ToIntPtr(routine);
      state.r4 = 0x3f1;
      callUniversalProc(globals, &state);
      if (state.r3 || allocator.GetDetails(handle) == allocation ||
          managers.ResourceManager().ResourceForHandle(handle)) return 173;
    }
    if (!resource()) return 174;
    state = {};
    releaseResource(globals, &state);
    if (errorCode() != -192) return 175;
  }
  {
    auto storage = colorAllocator.AllocateAuto("menu mark test handle", 32);
    auto* bytes = storage.ToPointer<uint8_t>();
    std::memset(bytes, 0, 32);
    const uint32_t handle = allocator.ToIntPtr(bytes);
    reinterpret_cast<Common::UInt32*>(bytes)->Set(handle + 4);
    uint8_t* menu = bytes + 4;
    menu[15] = 1; menu[16] = 'A';
    menu[21] = 1; menu[22] = 'B';
    auto output = colorAllocator.AllocateAuto("menu mark output", 2);
    PPCVM::MachineState item{};
    item.r3 = handle; item.r4 = 1; item.r5 = 1;
    checkItem(globals, &item);
    item.r5 = allocator.ToIntPtr(output.ToPointer<void>());
    getItemMark(globals, &item);
    if (output.ToPointer<Common::UInt16>()->Get() != 0x12) {
      std::fprintf(stderr, "CheckItem did not persist the Classic check mark\n");
      return 164;
    }
    item.r4 = 2; item.r5 = 0x2a;
    setItemMark(globals, &item);
    item.r4 = 1; item.r5 = allocator.ToIntPtr(output.ToPointer<void>());
    getItemMark(globals, &item);
    if (output.ToPointer<Common::UInt16>()->Get() != 0x12) return 165;
    item.r5 = 0x100;
    checkItem(globals, &item);
    item.r5 = allocator.ToIntPtr(output.ToPointer<void>());
    getItemMark(globals, &item);
    if (output.ToPointer<Common::UInt16>()->Get() != 0) return 166;
    item.r4 = 2;
    getItemMark(globals, &item);
    if (output.ToPointer<Common::UInt16>()->Get() != 0x2a) return 167;
  }
  {
    auto stack = colorAllocator.AllocateAuto("NewControl stack", 60);
    auto bounds = colorAllocator.AllocateAuto("NewControl bounds", sizeof(InterfaceLib::Rect));
    std::memset(stack.ToPointer<void>(), 0, 60);
    std::memset(bounds.ToPointer<void>(), 0, sizeof(InterfaceLib::Rect));
    const uint32_t stackAddress = allocator.ToIntPtr(stack.ToPointer<void>());
    auto* reference = allocator.ToPointer<Common::UInt32>(stackAddress + 56);
    for (uint32_t expected : {0u, 0x12345678u}) {
      reference->Set(expected);
      PPCVM::MachineState control{};
      control.r1 = stackAddress;
      control.r4 = allocator.ToIntPtr(bounds.ToPointer<void>());
      control.r10 = 16;
      control.r11 = 0x87654321;
      newControl(globals, &control);
      auto* handle = allocator.ToPointer<Common::UInt32>(control.r3);
      auto* record = allocator.ToPointer<ClassixControlRecord>(handle->Get());
      if (static_cast<uint32_t>(record->reference.Get()) != expected ||
          handle->Get() == control.r3) {
        std::fprintf(stderr, "NewControl returned an invalid handle or refCon\n");
        return 161;
      }
      control.r4 = 73;
      setControlValue(globals, &control);
      if (record->value.Get() != 73 ||
          allocator.ToPointer<Common::SInt16>(handle->Get() + 18)->Get() != 73) {
        std::fprintf(stderr, "Control value was not visible through the guest handle\n");
        return 162;
      }
      allocator.Deallocate(handle);
    }
  }
  {
    auto storage = colorAllocator.AllocateAuto("invalid dialog", 160);
    auto* kind = reinterpret_cast<Common::SInt16*>(storage.ToPointer<uint8_t>() + 108);
    kind->Set(42);
    PPCVM::MachineState dialog{};
    dialog.r3 = allocator.ToIntPtr(storage.ToPointer<void>());
    bool invalidDialogReported = false;
    try {
      countDITL(globals, &dialog);
    } catch (const std::invalid_argument& error) {
      const std::string message = error.what();
      invalidDialogReported = message.find("classix_count_ditl") != std::string::npos &&
          message.find("window kind 42") != std::string::npos;
      if (!invalidDialogReported)
        std::fprintf(stderr, "Unexpected dialog diagnostic: %s\n", message.c_str());
    }
    if (!invalidDialogReported) return 123;
    dialog.r3 = 0;
    dialog.r4 = 0;
    setDialogItemText(globals, &dialog);
    dialog.r3 = 1;
    dialog.lr = 0x1234;
    bool invalidTextReported = false;
    try {
      setDialogItemText(globals, &dialog);
    } catch (const std::invalid_argument& error) {
      const std::string message = error.what();
      invalidTextReported = message.find("handle=0x1") != std::string::npos &&
          message.find("caller=0x1234") != std::string::npos;
      if (!invalidTextReported)
        std::fprintf(stderr, "Unexpected dialog text diagnostic: %s\n", message.c_str());
    }
    if (!invalidTextReported) return 124;
  }
  {
    auto& defaultPalette = globals->grafPorts.GetDefaultPalette();
    const size_t size = sizeof(InterfaceLib::Palette) +
        defaultPalette.pmEntries.Get() * sizeof(InterfaceLib::ColorInfo);
    std::vector<uint8_t> saved(size);
    std::memcpy(saved.data(), &defaultPalette, size);
    auto* palette = reinterpret_cast<InterfaceLib::Palette*>(
        colorAllocator.Allocate("default palette test", size));
    std::memcpy(palette, saved.data(), size);
    palette->pmInfo[138].ciRGB.red = 0x3456;
    auto* handle = colorAllocator.Allocate<Common::UInt32>("default palette test handle");
    handle->Set(allocator.ToIntPtr(palette));
    InterfaceLib::Rect bounds{};
    bounds.right = 2;
    bounds.bottom = 2;
    auto& existing = globals->grafPorts.AllocateColorGrafPort(bounds);
    globals->grafPorts.SetScreenPort(existing);
    const auto oldColor = globals->grafPorts.PaletteOfGrafPort(existing)->pmInfo[138].ciRGB.red.Get();
    PPCVM::MachineState paletteState{};
    paletteState.r3 = 0xffffffff;
    paletteState.r4 = allocator.ToIntPtr(handle);
    palette->pmEntries = 2;
    setPalette(globals, &paletteState);
    if (defaultPalette.pmEntries.Get() != 2 || globals->mainDeviceHandle == 0) {
      std::fprintf(stderr, "short default palette prevented main device initialization\n");
      return 138;
    }
    palette->pmEntries = 256;
    setPalette(globals, &paletteState);
    auto& created = globals->grafPorts.AllocateColorGrafPort(bounds);
    if (defaultPalette.pmInfo[138].ciRGB.red.Get() != 0x3456 ||
        globals->grafPorts.PaletteOfGrafPort(created)->pmInfo[138].ciRGB.red.Get() != 0x3456 ||
        globals->grafPorts.PaletteOfGrafPort(existing)->pmInfo[138].ciRGB.red.Get() != oldColor) {
      std::fprintf(stderr, "SetPalette default did not propagate to new ports independently\n");
      return 137;
    }
    globals->grafPorts.DestroyGrafPort(created);
    allocator.Deallocate(&created);
    globals->grafPorts.DestroyGrafPort(existing);
    allocator.Deallocate(&existing);
    std::memcpy(&defaultPalette, saved.data(), size);
    allocator.Deallocate(handle);
    allocator.Deallocate(palette);
  }
  auto* menuBar = colorAllocator.AllocateVariableSize<Common::UInt32, uint8_t>(
      "menu bar ownership fixture", 12);
  menuBar->Set(allocator.ToIntPtr(menuBar + 1));
  std::memset(menuBar + 1, 0, 12);
  globals->menuBarHandle = allocator.ToIntPtr(menuBar);
  PPCVM::MachineState menuState{};
  getMenuBar(globals, &menuState);
  const uint32_t firstMenuBar = menuState.r3;
  if (firstMenuBar == globals->menuBarHandle) {
    std::fprintf(stderr, "GetMenuBar exposed the active menu list instead of a copy\n");
    return 100;
  }
  auto* firstMenuData = allocator.ToPointer<uint8_t>(
      allocator.ToPointer<Common::UInt32>(firstMenuBar)->Get());
  firstMenuData[4] = 0x12;
  disposeHandle(globals, &menuState);
  getMenuBar(globals, &menuState);
  const auto* secondMenuData = allocator.ToPointer<uint8_t>(
      allocator.ToPointer<Common::UInt32>(menuState.r3)->Get());
  if (secondMenuData[4] != 0) {
    std::fprintf(stderr, "disposing or editing a menu snapshot changed the active list\n");
    return 101;
  }
  disposeHandle(globals, &menuState);

  auto addResource = [&](uint32_t type, uint16_t id, const uint8_t* bytes, size_t size,
                         const std::string& name = "") {
    auto* handle = colorAllocator.AllocateVariableSize<Common::UInt32, uint8_t>(
        "test dialog resource", size);
    auto* data = reinterpret_cast<uint8_t*>(handle + 1);
    std::memcpy(data, bytes, size);
    handle->Set(allocator.ToIntPtr(data));
    managers.ResourceManager().AddResource(
        allocator.ToIntPtr(handle), Common::FourCharCode(type), id, name);
  };
  {
    constexpr uint32_t type = 0x54455354; // TEST
    const uint8_t firstData[] = {1};
    const uint8_t secondData[] = {2};
    const std::string resourceName("\x8e\0X", 3);
    addResource(type, 20, firstData, sizeof firstData, resourceName);
    addResource(type, 10, secondData, sizeof secondData, std::string(255, '\x8e'));
    auto& resources = managers.ResourceManager();
    const int16_t application = resources.CurrentResourceFile();
    const int16_t middle = resources.LoadFileResources(path);
    addResource(type, 20, secondData, sizeof secondData);
    const int16_t newest = resources.LoadFileResources(path);
    addResource(type, 20, firstData, sizeof firstData);

    PPCVM::MachineState resourceState{};
    auto invoke = [&](Call call, uint32_t a, uint32_t b = 0) {
      resourceState.r3 = a;
      resourceState.r4 = b;
      call(globals, &resourceState);
      return static_cast<uint32_t>(resourceState.r3);
    };
    auto errorCode = [&] { return static_cast<int32_t>(invoke(resError, 0)); };
    auto check = [&](bool condition, const char* message) {
      if (!condition) std::fprintf(stderr, "resource enumeration: %s\n", message);
      return condition;
    };
    const uint32_t outputs = memory.map_alone(512, GuestMemory::kRead | GuestMemory::kWrite,
                                              0x1000, GuestMemory::kSpan);
    if (!outputs) return 124;
    auto metadata = [&](uint32_t handle, uint32_t id, uint32_t resourceType,
                         uint32_t name) {
      PPCVM::MachineState info{};
      info.r3 = handle;
      info.r4 = id;
      info.r5 = resourceType;
      info.r6 = name;
      getResInfo(globals, &info);
      return errorCode();
    };
    auto expectMetadata = [&](uint32_t handle, uint16_t id, uint32_t resourceType,
                               const std::string& name) {
      std::memset(memory.host(outputs), 0xa5, 512);
      if (metadata(handle, outputs + 1, outputs + 5, outputs + 10) != 0) return false;
      const auto* bytes = static_cast<const uint8_t*>(memory.host(outputs));
      return bytes[0] == 0xa5 && bytes[1] == (id >> 8) &&
          bytes[2] == (id & 0xff) && bytes[3] == 0xa5 &&
          bytes[5] == (resourceType >> 24) && bytes[6] == ((resourceType >> 16) & 0xff) &&
          bytes[7] == ((resourceType >> 8) & 0xff) && bytes[8] == (resourceType & 0xff) &&
          bytes[9] == 0xa5 && bytes[10] == name.size() &&
          std::memcmp(bytes + 11, name.data(), name.size()) == 0 &&
          bytes[11 + name.size()] == 0xa5;
    };
    if (!check(invoke(countResources, type) == 4 && errorCode() == 0,
               "chain count includes duplicate IDs")) return 110;
    const uint32_t newestHandle = invoke(get1IndResource, type, 1);
    if (!check(newestHandle != 0 && errorCode() == 0, "current indexed resource"))
      return 111;
    invoke(useResFile, static_cast<uint16_t>(application));
    if (!check(errorCode() == 0 && invoke(count1Resources, type) == 2 &&
               invoke(countResources, type) == 4,
               "UseResFile only changes current-file count")) return 112;
    if (!check(invoke(getIndResource, type, 1) == newestHandle &&
               invoke(get1IndResource, type, 1) ==
                 allocator.ToIntPtr(&resources.CurrentResource(Common::FourCharCode(type), 20)->handle()) &&
               invoke(get1IndResource, type, 2) ==
                 allocator.ToIntPtr(&resources.CurrentResource(Common::FourCharCode(type), 10)->handle()),
               "index order and current file")) return 113;
    if (!check(invoke(get, type, 20) != newestHandle &&
               invoke(get1, type, 999) == 0 && errorCode() == -192,
               "ID lookup respects current search boundary")) return 114;
    const uint32_t appHandle = invoke(get1, type, 20);
    if (!check(expectMetadata(newestHandle, 20, type, "") &&
               expectMetadata(appHandle, 20, type, resourceName) &&
               expectMetadata(invoke(get1, type, 10), 10, type, std::string(255, '\x8e')),
               "GetResInfo uses handle identity, raw Pascal names and guest byte order"))
      return 125;
    for (uint32_t invalid : {0u, 0xfffffffdu, outputs, appHandle + 1}) {
      std::memset(memory.host(outputs), 0xa5, 512);
      if (!check(metadata(invalid, outputs + 1, outputs + 5, outputs + 10) == -192 &&
                 memory.r32(outputs) == 0xa5a5a5a5 &&
                 memory.r32(outputs + 8) == 0xa5a5a5a5,
                 "GetResInfo invalid handle leaves outputs unchanged")) return 126;
    }
    for (unsigned output = 0; output < 3; ++output) {
      for (uint32_t invalid : {0u, 0xffffffffu}) {
        std::memset(memory.host(outputs), 0xa5, 512);
        uint32_t pointers[] = {outputs + 1, outputs + 5, outputs + 10};
        pointers[output] = invalid;
        if (!check(metadata(appHandle, pointers[0], pointers[1], pointers[2]) == -50 &&
                   memory.r32(outputs) == 0xa5a5a5a5 &&
                   memory.r32(outputs + 8) == 0xa5a5a5a5,
                   "GetResInfo validates every output before writing")) return 127;
      }
    }
    if (!memory.protect(outputs, 512, GuestMemory::kRead)) return 128;
    const int32_t protectedError = metadata(appHandle, outputs + 1, outputs + 5, outputs + 10);
    if (!memory.protect(outputs, 512, GuestMemory::kRead | GuestMemory::kWrite)) return 128;
    if (!check(protectedError == -50 && expectMetadata(appHandle, 20, type, resourceName),
               "GetResInfo rejects protected outputs and clears errors on success")) return 128;
    invoke(detachResource, newestHandle);
    if (!check(errorCode() == 0 &&
               metadata(newestHandle, outputs + 1, outputs + 5, outputs + 10) == -192,
               "GetResInfo rejects detached handles")) return 129;
    const uint32_t reopenedHandle = invoke(getIndResource, type, 1);
    if (!check(reopenedHandle != newestHandle && expectMetadata(reopenedHandle, 20, type, ""),
               "detached resource metadata survives on a new resource handle")) return 130;
    invoke(useResFile, static_cast<uint16_t>(middle));
    const uint32_t middleHandle = invoke(get1IndResource, type, 1);
    if (!check(middleHandle && middleHandle != newestHandle &&
               invoke(getIndResource, type, 2) == middleHandle,
               "duplicate IDs remain distinct across files")) return 115;
    for (uint32_t index : {0u, 5u, 0xffffu, 0x8000u}) {
      if (!check(invoke(getIndResource, type, index) == 0 && errorCode() == -192,
                 "invalid signed index")) return 116;
    }
    if (!check(invoke(count1Resources, 0x4e4f4e45) == 0 && errorCode() == 0,
               "empty count clears errors")) return 117;
    invoke(useResFile, 12345);
    if (!check(errorCode() == -193 && invoke(count1Resources, type) == 1,
               "invalid current file preserves selection")) return 118;

    invoke(setResLoad, 0);
    const uint32_t lazy = invoke(get1IndResource, 0x4d494449, 1);
    if (!check(lazy && allocator.ToPointer<Common::UInt32>(lazy)->Get() == 0,
               "SetResLoad false gives an empty handle")) return 119;
    if (!check(expectMetadata(lazy, 7, 0x4d494449, "") &&
               allocator.ToPointer<Common::UInt32>(lazy)->Get() == 0,
               "GetResInfo works without loading resource data")) return 131;
    auto* partialBuffer = colorAllocator.Allocate<std::array<uint8_t, 4>>("partial resource test");
    PPCVM::MachineState partial{};
    partial.r3 = lazy;
    partial.r4 = 1;
    partial.r5 = allocator.ToIntPtr(partialBuffer);
    partial.r6 = 2;
    readPartialResource(globals, &partial);
    if (!check(errorCode() == 0 && (*partialBuffer)[0] == 'T' &&
               (*partialBuffer)[1] == 'h' &&
               allocator.ToPointer<Common::UInt32>(lazy)->Get() == 0,
               "ReadPartialResource reads an unloaded resource without loading it")) return 134;
    partial.r4 = 3;
    partial.r6 = 2;
    readPartialResource(globals, &partial);
    if (!check(errorCode() == -50 && (*partialBuffer)[0] == 'd' &&
               allocator.ToPointer<Common::UInt32>(lazy)->Get() == 0,
               "partial resource read past end preserves unloaded handle")) return 135;
    auto* emptyHandle = colorAllocator.Allocate<Common::UInt32>("empty non-resource handle");
    emptyHandle->Set(0);
    partial.r3 = allocator.ToIntPtr(emptyHandle);
    partial.r4 = 0;
    partial.r6 = 1;
    bool rejected = false;
    try {
      readPartialResource(globals, &partial);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    if (!check(rejected, "ReadPartialResource rejects an unknown empty handle")) return 136;
    invoke(loadResource, lazy);
    if (!check(errorCode() == 0 && allocator.ToPointer<Common::UInt32>(lazy)->Get() != 0,
               "LoadResource fills the same handle")) return 120;
    if (!check(invoke(count1Resources, 0x4d494449) == 2 &&
               invoke(get1, 0x4d494449, 7) == lazy &&
               invoke(get1IndResource, 0x4d494449, 2) ==
                 invoke(get1, 0x4d494449, 2),
               "on-disk reference-list order")) return 123;
    invoke(setResLoad, 1);
    invoke(closeResFile, static_cast<uint16_t>(middle));
    if (!check(errorCode() == 0 && invoke(countResources, type) == 3 &&
               invoke(getIndResource, type, 1) == reopenedHandle,
               "closed maps leave the enumeration chain")) return 121;
    if (!check(metadata(middleHandle, outputs + 1, outputs + 5, outputs + 10) == -192 &&
               expectMetadata(appHandle, 20, type, resourceName),
               "GetResInfo excludes closed files but searches every other open map")) return 132;
    invoke(closeResFile, static_cast<uint16_t>(newest));
    invoke(useResFile, static_cast<uint16_t>(application));
    if (!check(invoke(countResources, type) == 2, "closing newest file")) return 122;
    addResource(0x4d455441, 0xff80, firstData, sizeof firstData, resourceName);
    if (!check(expectMetadata(invoke(get1, 0x4d455441, 0xff80), 0xff80, 0x4d455441, resourceName),
               "GetResInfo preserves signed resource IDs")) return 133;
    memory.unmap(outputs, 512);
  }
  PPCVM::MachineState dialogState{};
  dialogState.r3 = 300;
  getNewDialog(globals, &dialogState);
  if (dialogState.r3 != 0) return 7;
  uint8_t dialogResource[21]{};
  put16(dialogResource, 4, 100);
  put16(dialogResource, 6, 200);
  put16(dialogResource, 18, 301);
  addResource(0x444c4f47, 300, dialogResource, sizeof dialogResource);
  dialogState.r3 = 300;
  getNewDialog(globals, &dialogState);
  if (dialogState.r3 != 0) return 8;
  const uint8_t truncatedList[] = {0, 0, 0, 0};
  addResource(0x4449544c, 301, truncatedList, sizeof truncatedList);
  dialogState.r3 = 300;
  bool rejectedList = false;
  try {
    getNewDialog(globals, &dialogState);
  } catch (const std::runtime_error&) {
    rejectedList = true;
  }
  if (!rejectedList) return 9;
  dialogState.r3 = 300;
  dialogState.r4 = 123;
  bool rejectedStorage = false;
  try {
    getNewDialog(globals, &dialogState);
  } catch (const std::runtime_error&) {
    rejectedStorage = true;
  }
  if (!rejectedStorage) return 10;
  uint8_t invalidDialog[21]{};
  put16(invalidDialog, 4, 100);
  put16(invalidDialog, 6, 200);
  put16(invalidDialog, 18, 306);
  uint8_t invalidPictureItem[18]{};
  invalidPictureItem[14] = 64;
  invalidPictureItem[15] = 1;
  addResource(0x444c4f47, 305, invalidDialog, sizeof invalidDialog);
  addResource(0x4449544c, 306, invalidPictureItem, sizeof invalidPictureItem);
  dialogState = {};
  dialogState.r3 = 305;
  bool rejectedPicture = false;
  try {
    getNewDialog(globals, &dialogState);
  } catch (const std::runtime_error&) {
    rejectedPicture = true;
  }
  if (!rejectedPicture) return 86;

  if (std::getenv("COCAINE_TEST_DIALOG_UI")) {
    const std::string executable(argv[1]);
    const size_t bundleEnd = executable.find("/Contents/MacOS/");
    if (bundleEnd == std::string::npos) return 11;
    const std::string bundlePath = executable.substr(0, bundleEnd);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(
        nullptr, reinterpret_cast<const UInt8*>(bundlePath.data()), bundlePath.size(), true);
    CFBundleRef bundle = CFBundleCreate(nullptr, url);
    CFRelease(url);
    if (!bundle || !CFBundleLoadExecutable(bundle)) return 12;
    auto* program = colorAllocator.Allocate("dialog test program", std::strlen(path) + 1);
    std::strcpy(reinterpret_cast<char*>(program), path);
    auto* arguments = colorAllocator.Allocate<Common::UInt32>("dialog test arguments");
    arguments->Set(allocator.ToIntPtr(program));
    PPCVM::MachineState init{};
    init.r3 = 1;
    init.r4 = allocator.ToIntPtr(arguments);
    initialize(globals, &init);
    auto* keyMap = colorAllocator.Allocate("KeyMap test", 16);
    std::memset(keyMap, 0xff, 16);
    PPCVM::MachineState keyState{};
    keyState.r3 = allocator.ToIntPtr(keyMap);
    getKeys(globals, &keyState);
    for (size_t i = 0; i < 16; ++i) if (keyMap[i] != 0) return 126;
    colorAllocator.Deallocate(keyMap);
    getMenuBar(globals, &menuState);
    const uint32_t suppliedMenuBar = menuState.r3;
    setMenuBar(globals, &menuState);
    if (globals->menuBarHandle == suppliedMenuBar) {
      std::fprintf(stderr, "SetMenuBar retained a caller-owned menu snapshot\n");
      return 102;
    }
    disposeHandle(globals, &menuState);
    getMenuBar(globals, &menuState);
    const uint32_t savedMenuBar = menuState.r3;
    if (!allocator.GetDetails(savedMenuBar) ||
        allocator.ToPointer<Common::UInt16>(
            allocator.ToPointer<Common::UInt32>(savedMenuBar)->Get())->Get() != 0)
      return 103;
    menuState.r3 = 0;
    setMenuBar(globals, &menuState);
    menuState.r3 = savedMenuBar;
    setMenuBar(globals, &menuState);
    disposeHandle(globals, &menuState);
    allocator.Deallocate(arguments);
    allocator.Deallocate(program);
    auto* qd = colorAllocator.Allocate<InterfaceLib::QDGlobals>("dialog test QuickDraw");
    init.r3 = allocator.ToIntPtr(&qd->thePort);
    initGraf(globals, &init);
    const uint32_t previousPort = qd->thePort.Get();
    auto* portStorage = colorAllocator.Allocate("OpenPort test", sizeof(InterfaceLib::GrafPort) + 4);
    std::memset(portStorage + sizeof(InterfaceLib::GrafPort), 0x5a, 4);
    const uint32_t portAddress = allocator.ToIntPtr(portStorage);
    PPCVM::MachineState portState{};
    portState.r3 = portAddress;
    openPort(globals, &portState);
    auto* grayPort = allocator.ToPointer<InterfaceLib::GrafPort>(portAddress);
    const uint32_t visible = grayPort->visRgn.Get();
    const uint32_t clip = grayPort->clipRgn.Get();
    if (!visible || !clip || visible == clip || qd->thePort.Get() != portAddress)
      return 80;
    auto* visibleData = allocator.ToPointer<InterfaceLib::MacRegion>(
        allocator.ToPointer<Common::UInt32>(visible)->Get());
    auto* clipData = allocator.ToPointer<InterfaceLib::MacRegion>(
        allocator.ToPointer<Common::UInt32>(clip)->Get());
    if (visibleData->rgnBBox.right.Get() != grayPort->portRect.right.Get() ||
        visibleData->rgnBBox.bottom.Get() != grayPort->portRect.bottom.Get() ||
        clipData->rgnBBox.left.Get() != INT16_MIN ||
        clipData->rgnBBox.right.Get() != INT16_MAX)
      return 81;
    for (uint32_t duplicate : {portAddress, portAddress + 2}) {
      portState.r3 = duplicate;
      bool rejected = false;
      try {
        openPort(globals, &portState);
      } catch (const std::invalid_argument&) {
        rejected = true;
      }
      if (!rejected || grayPort->visRgn.Get() != visible || grayPort->clipRgn.Get() != clip)
        return 85;
    }
    auto* rectangle = colorAllocator.Allocate<InterfaceLib::Rect>("OpenPort test rectangle");
    rectangle->top = 2; rectangle->left = 3; rectangle->bottom = 12; rectangle->right = 13;
    portState.r3 = visible;
    portState.r4 = allocator.ToIntPtr(rectangle);
    rectRgn(globals, &portState);
    portState.r3 = clip;
    portState.r4 = 4; portState.r5 = 5; portState.r6 = 9; portState.r7 = 10;
    setRectRgn(globals, &portState);
    const auto ownedRegions = globals->grayPortAllocations.at(portAddress);
    portState.r3 = portAddress;
    closePort(globals, &portState);
    if (qd->thePort.Get() != previousPort || globals->grayPortAllocations.count(portAddress))
      return 82;
    for (uint32_t allocation : ownedRegions)
      if (allocator.GetDetails(allocation)) return 83;
    for (size_t i = 0; i < 4; ++i)
      if (portStorage[sizeof(InterfaceLib::GrafPort) + i] != 0x5a) return 84;
    allocator.Deallocate(rectangle);
    allocator.Deallocate(portStorage);
    initWindows(globals, &init);
    PPCVM::MachineState menuHeightState{};
    menuHeightState.r3 = 0;
    setMenuHeight(globals, &menuHeightState);
    if (memory.r16(0x0baa) != 0) return 132;
    menuHeightState.r3 = 20;
    setMenuHeight(globals, &menuHeightState);
    if (memory.r16(0x0baa) != 20) return 133;
    auto scratchWindow = colorAllocator.AllocateAuto("visibility test arguments", 264);
    auto* testBounds = scratchWindow.ToPointer<InterfaceLib::Rect>();
    testBounds->top = 10; testBounds->left = 60;
    testBounds->bottom = 110; testBounds->right = 160;
    auto* testTitle = scratchWindow.ToPointer<uint8_t>() + sizeof(InterfaceLib::Rect);
    *testTitle = 0;
    PPCVM::MachineState untitled{};
    untitled.r4 = allocator.ToIntPtr(testBounds);
    untitled.r7 = 2;
    untitled.r8 = 0xffffffff;
    untitled.r10 = static_cast<uint32_t>(-100);
    newCWindow(globals, &untitled);
    const uint32_t untitledWindow = untitled.r3;
    const auto* untitledRecord = allocator.ToPointer<ClassixWindowRecord>(untitledWindow);
    const auto untitledDetails = allocator.GetDetails(untitledWindow);
    if (!untitledWindow || !untitledDetails ||
        untitledDetails->GetAllocationName() != "Window: \"\"" ||
        untitledRecord->visible || untitledRecord->refCon.Get() != static_cast<uint32_t>(-100))
      return 134;
    untitled.r3 = untitledWindow;
    disposeWindow(globals, &untitled);
    std::memcpy(testTitle, "\4Test", 5);
    PPCVM::MachineState titled{};
    titled.r4 = allocator.ToIntPtr(testBounds);
    titled.r5 = allocator.ToIntPtr(testTitle);
    titled.r7 = 2;
    titled.r8 = 0xffffffff;
    newCWindow(globals, &titled);
    const auto titledDetails = allocator.GetDetails(titled.r3);
    if (!titled.r3 || !titledDetails ||
        titledDetails->GetAllocationName() != "Window: \"Test\"") return 136;
    disposeWindow(globals, &titled);
    *testTitle = 0;
    PPCVM::MachineState invalidTitle{};
    invalidTitle.r4 = allocator.ToIntPtr(testBounds);
    invalidTitle.r5 = 0xffffffff;
    bool titleRejected = false;
    try {
      newCWindow(globals, &invalidTitle);
    } catch (const std::invalid_argument&) {
      titleRejected = true;
    }
    if (!titleRejected) return 135;
    auto createWindowAt = [&](int left, uint16_t proc) {
      testBounds->left = left; testBounds->top = 50;
      testBounds->right = left + 100; testBounds->bottom = 150;
      PPCVM::MachineState create{};
      create.r4 = allocator.ToIntPtr(testBounds);
      create.r5 = allocator.ToIntPtr(testTitle);
      create.r6 = 1; create.r7 = proc; create.r8 = 0xffffffff;
      newCWindow(globals, &create);
      return create.r3;
    };
    const uint32_t back = createWindowAt(60, 2);
    const uint32_t front = createWindowAt(110, 0);
    auto visibleAt = [&](uint32_t window, int x, int y) {
      PPCVM::MachineState point{};
      point.r3 = (uint32_t(uint16_t(y)) << 16) | uint16_t(x);
      point.r4 = allocator.ToPointer<ClassixWindowRecord>(window)->port.color.visRgn.Get();
      ptInRgn(globals, &point);
      return point.r3 != 0;
    };
    if (visibleAt(back, 60, 30) || !visibleAt(back, 10, 30)) return 140;
    const uint32_t backUpdate = allocator.ToPointer<ClassixWindowRecord>(back)->updateRgn.Get();
    PPCVM::MachineState clear{};
    clear.r3 = backUpdate;
    setRectRgn(globals, &clear);
    PPCVM::MachineState move{};
    move.r3 = front; move.r4 = 230; move.r5 = 50;
    moveWindow(globals, &move);
    if (!visibleAt(back, 60, 30) || !visibleAt(front, 10, 30)) return 141;
    PPCVM::MachineState updated{};
    updated.r3 = (30u << 16) | 60;
    updated.r4 = backUpdate;
    ptInRgn(globals, &updated);
    if (!updated.r3) return 144;
    move.r4 = static_cast<uint16_t>(-50);
    moveWindow(globals, &move);
    if (visibleAt(front, 10, 30) || !visibleAt(front, 80, 30)) return 142;
    const uint32_t frontUpdate = allocator.ToPointer<ClassixWindowRecord>(front)->updateRgn.Get();
    clear.r3 = frontUpdate;
    setRectRgn(globals, &clear);
    move.r4 = 230;
    moveWindow(globals, &move);
    if (!visibleAt(front, 10, 30)) return 143;
    updated.r3 = (30u << 16) | 10;
    updated.r4 = frontUpdate;
    ptInRgn(globals, &updated);
    if (!updated.r3) return 145;
    const uint32_t frontClip =
        allocator.ToPointer<ClassixWindowRecord>(front)->port.color.clipRgn.Get();
    updated.r3 = (200u << 16) | 140;
    updated.r4 = frontClip;
    ptInRgn(globals, &updated);
    if (!updated.r3) return 146;
    clear.r3 = frontUpdate;
    setRectRgn(globals, &clear);
    PPCVM::MachineState resize{};
    resize.r3 = front; resize.r4 = 150; resize.r5 = 230; resize.r6 = 1;
    sizeWindow(globals, &resize);
    if (!visibleAt(front, 140, 200)) return 147;
    updated.r3 = (200u << 16) | 140;
    updated.r4 = frontUpdate;
    ptInRgn(globals, &updated);
    if (!updated.r3) return 148;
    auto& resizedPort = allocator.ToPointer<ClassixWindowRecord>(front)->port;
    CGContextRef resizedContext = globals->grafPorts.ContextOfGrafPort(resizedPort);
    CGContextSetRGBFillColor(resizedContext, 1, 0, 0, 1);
    CGContextFillRect(resizedContext, CGRectMake(140, 29, 1, 1));
    CGContextFlush(resizedContext);
    const auto* resizedPixel = static_cast<const uint8_t*>(
        CGBitmapContextGetData(resizedContext)) +
        200 * CGBitmapContextGetBytesPerRow(resizedContext) + 140 * 4;
    if (resizedPixel[1] != 255 || resizedPixel[2] != 0 || resizedPixel[3] != 0)
      return 149;
    clear.r3 = frontUpdate;
    setRectRgn(globals, &clear);
    resize.r4 = 160; resize.r5 = 240; resize.r6 = 0;
    sizeWindow(globals, &resize);
    if (!visibleAt(front, 155, 235)) return 150;
    updated.r3 = (235u << 16) | 155;
    updated.r4 = frontUpdate;
    ptInRgn(globals, &updated);
    if (updated.r3) return 151;
    auto& growPort = allocator.ToPointer<ClassixWindowRecord>(front)->port;
    CGContextRef growContext = globals->grafPorts.ContextOfGrafPort(growPort);
    CGContextSetRGBFillColor(growContext, 1, 0, 0, 1);
    CGContextFillRect(growContext, CGRectMake(140, 0, 20, 20));
    const uint32_t oldPort = qd->thePort.Get();
    PPCVM::MachineState grow{};
    grow.r3 = front;
    drawGrowIcon(globals, &grow);
    CGContextFlush(growContext);
    const auto* growPixels = static_cast<const uint8_t*>(CGBitmapContextGetData(growContext));
    const size_t row = CGBitmapContextGetBytesPerRow(growContext);
    const auto* border = growPixels + 225 * row + 145 * 4;
    const auto* interior = growPixels + 226 * row + 146 * 4;
    const auto* outside = growPixels + 226 * row + 144 * 4;
    if (qd->thePort.Get() != oldPort || border[1] != 0 || border[2] != 0 ||
        border[3] != 0 || interior[1] != 255 || interior[2] != 255 ||
        interior[3] != 255 || outside[1] != 255 || outside[2] != 0 || outside[3] != 0) {
      std::fprintf(stderr, "DrawGrowIcon failed to draw within its window or preserved port\n");
      return 152;
    }
    auto& fixedPort = allocator.ToPointer<ClassixWindowRecord>(back)->port;
    CGContextRef fixedContext = globals->grafPorts.ContextOfGrafPort(fixedPort);
    CGContextSetRGBFillColor(fixedContext, 1, 0, 0, 1);
    CGContextFillRect(fixedContext, CGRectMake(85, 0, 15, 15));
    grow.r3 = back;
    drawGrowIcon(globals, &grow);
    CGContextFlush(fixedContext);
    const auto* fixedPixel = static_cast<const uint8_t*>(CGBitmapContextGetData(fixedContext)) +
        90 * CGBitmapContextGetBytesPerRow(fixedContext) + 90 * 4;
    if (fixedPixel[1] != 255 || fixedPixel[2] != 0 || fixedPixel[3] != 0) {
      std::fprintf(stderr, "DrawGrowIcon changed a non-growable window\n");
      return 153;
    }
    testBounds->left = 20; testBounds->top = 0;
    testBounds->right = 36; testBounds->bottom = 100;
    PPCVM::MachineState controlState{};
    auto controlStack = colorAllocator.AllocateAuto("NewControl stack", 60);
    std::memset(controlStack.ToPointer<void>(), 0, 60);
    controlState.r1 = allocator.ToIntPtr(controlStack.ToPointer<void>());
    controlState.r3 = front; controlState.r4 = allocator.ToIntPtr(testBounds);
    controlState.r6 = 1; controlState.r7 = 50; controlState.r8 = 0;
    controlState.r9 = 100; controlState.r10 = 16;
    newControl(globals, &controlState);
    const uint32_t scrollbar = controlState.r3;
    if (!scrollbar) return 154;
    CGContextSetRGBFillColor(growContext, 1, 0, 0, 1);
    CGContextFillRect(growContext, CGRectMake(20, 140, 16, 100));
    controlState.r3 = front;
    drawControls(globals, &controlState);
    CGContextFlush(growContext);
    const auto* scrollPixel = growPixels + 10 * row + 22 * 4;
    if (scrollPixel[1] == 255 && scrollPixel[2] == 0 && scrollPixel[3] == 0) {
      std::fprintf(stderr, "DrawControls did not paint the scrollbar\n");
      return 155;
    }
    auto* foundControl = reinterpret_cast<Common::UInt32*>(scratchWindow.ToPointer<uint8_t>() + 256);
    for (const auto& test : {std::pair<int, uint32_t>{5, 20}, {95, 21}, {20, 22},
                             {70, 23}, {50, 129}}) {
      const uint32_t point = (uint32_t(test.first) << 16) | 25;
      controlState.r3 = point; controlState.r4 = front; controlState.r5 = allocator.ToIntPtr(foundControl);
      findControl(globals, &controlState);
      if (controlState.r3 != test.second || foundControl->Get() != scrollbar) return 156;
      controlState.r3 = scrollbar; controlState.r4 = point;
      testControl(globals, &controlState);
      if (controlState.r3 != test.second) return 157;
    }
    controlState.r3 = scrollbar; controlState.r4 = 100;
    setControlValue(globals, &controlState);
    controlState.r3 = scrollbar; controlState.r4 = (50u << 16) | 25;
    testControl(globals, &controlState);
    if (controlState.r3 != 22) return 158;
    controlState.r3 = scrollbar; controlState.r4 = 255;
    hiliteControl(globals, &controlState);
    controlState.r3 = scrollbar; controlState.r4 = (5u << 16) | 25;
    testControl(globals, &controlState);
    if (controlState.r3 != 0) return 159;
    controlState.r3 = scrollbar; controlState.r4 = 0;
    hiliteControl(globals, &controlState);
    controlState.r3 = scrollbar; controlState.r4 = 40; controlState.r5 = 120;
    moveControl(globals, &controlState);
    controlState.r3 = scrollbar; controlState.r4 = 100; controlState.r5 = 16;
    sizeControl(globals, &controlState);
    controlState.r3 = scrollbar; controlState.r4 = 50;
    setControlValue(globals, &controlState);
    for (const auto& test : {std::pair<int, uint32_t>{45, 20}, {135, 21},
                             {60, 22}, {110, 23}, {90, 129}}) {
      controlState.r3 = scrollbar; controlState.r4 = (125u << 16) | uint32_t(test.first);
      testControl(globals, &controlState);
      if (controlState.r3 != test.second) return 160;
    }
    testBounds->left = 20; testBounds->top = 0;
    testBounds->right = 36; testBounds->bottom = 100;
    allocator.ToPointer<Common::UInt32>(controlState.r1 + 56)->Set(1);
    controlState.r3 = front; controlState.r4 = allocator.ToIntPtr(testBounds);
    controlState.r6 = 1; controlState.r7 = 23; controlState.r8 = 0;
    controlState.r9 = 100; controlState.r10 = 16;
    newControl(globals, &controlState);
    const uint32_t secondScrollbar = controlState.r3;
    const uint32_t firstControlRecord = allocator.ToPointer<Common::UInt32>(scrollbar)->Get();
    const uint32_t secondControlRecord = allocator.ToPointer<Common::UInt32>(secondScrollbar)->Get();
    if (firstControlRecord == secondControlRecord ||
        allocator.ToPointer<Common::UInt32>(secondControlRecord)->Get() != scrollbar ||
        allocator.ToPointer<Common::SInt16>(firstControlRecord + 18)->Get() != 50 ||
        allocator.ToPointer<Common::SInt16>(secondControlRecord + 18)->Get() != 23 ||
        allocator.ToPointer<ClassixControlRecord>(secondControlRecord)->reference.Get() != 1) {
      std::fprintf(stderr, "Linked controls did not retain independent handle records\n");
      return 163;
    }
    PPCVM::MachineState dispose{};
    dispose.r3 = front; disposeWindow(globals, &dispose);
    dispose.r3 = back; disposeWindow(globals, &dispose);
    {
      const uint32_t exposedBack = createWindowAt(60, 2);
      const uint32_t coveringFront = createWindowAt(110, 0);
      const uint32_t update = allocator.ToPointer<ClassixWindowRecord>(exposedBack)->updateRgn.Get();
      auto checkExposed = [&] {
        PPCVM::MachineState point{};
        point.r3 = (30u << 16) | 60;
        point.r4 = update;
        ptInRgn(globals, &point);
        if (!point.r3) return false;
        point.r3 = (30u << 16) | 10;
        point.r4 = update;
        ptInRgn(globals, &point);
        return point.r3 == 0;
      };
      clear = {};
      clear.r3 = update;
      setRectRgn(globals, &clear);
      PPCVM::MachineState cover{};
      cover.r3 = coveringFront;
      hideWindow(globals, &cover);
      if (!checkExposed()) {
        std::fprintf(stderr, "Hiding a window did not invalidate exposed content\n");
        return 164;
      }
      cover.r3 = coveringFront;
      showWindow(globals, &cover);
      clear.r3 = update;
      setRectRgn(globals, &clear);
      cover.r3 = coveringFront;
      closeWindow(globals, &cover);
      if (!checkExposed()) {
        std::fprintf(stderr, "Closing a window did not invalidate exposed content\n");
        return 166;
      }
      cover.r3 = coveringFront;
      showWindow(globals, &cover);
      clear.r3 = update;
      setRectRgn(globals, &clear);
      cover.r3 = coveringFront;
      disposeWindow(globals, &cover);
      if (!checkExposed()) {
        std::fprintf(stderr, "Disposing a window did not invalidate exposed content\n");
        return 165;
      }
      cover.r3 = exposedBack;
      disposeWindow(globals, &cover);
    }
    testBounds->top = 10; testBounds->left = 60;
    testBounds->bottom = 110; testBounds->right = 160;
    PPCVM::MachineState windowState{};
    windowState.r4 = allocator.ToIntPtr(testBounds);
    windowState.r5 = allocator.ToIntPtr(testTitle);
    windowState.r6 = 1;
    windowState.r7 = 4;
    windowState.r8 = 0xffffffff;
    newCWindow(globals, &windowState);
    const uint32_t testWindow = windowState.r3;
    windowState.r3 = testWindow;
    setPort(globals, &windowState);
    auto* testPoint = reinterpret_cast<InterfaceLib::Point*>(testTitle + 4);
    testPoint->h = 0;
    testPoint->v = 0;
    windowState.r3 = allocator.ToIntPtr(testPoint);
    localToGlobal(globals, &windowState);
    PPCVM::MachineState regionState{};
    getGrayRgn(globals, &regionState);
    regionState.r4 = testPoint->h.Get();
    regionState.r5 = testPoint->v.Get() + 10;
    regionState.r6 = testPoint->h.Get() + 200;
    regionState.r7 = testPoint->v.Get() + 100;
    setRectRgn(globals, &regionState);
    newRgn(globals, &regionState);
    const uint32_t damage = regionState.r3;
    regionState.r4 = testPoint->h.Get(); regionState.r5 = testPoint->v.Get();
    regionState.r6 = testPoint->h.Get() + 100; regionState.r7 = testPoint->v.Get() + 100;
    setRectRgn(globals, &regionState);
    windowState.r3 = testWindow;
    windowState.r4 = damage;
    calcVisBehind(globals, &windowState);
    const auto* testPort = allocator.ToPointer<InterfaceLib::UGrafPort>(testWindow);
    const uint32_t visibleRegion = testPort->color.visRgn.Get();
    regionState.r3 = (9u << 16);
    regionState.r4 = visibleRegion;
    ptInRgn(globals, &regionState);
    if (regionState.r3) return 32;
    regionState.r3 = (10u << 16);
    ptInRgn(globals, &regionState);
    if (!regionState.r3) return 33;
    windowState.r3 = 5;
    windowState.r4 = 7;
    setOrigin(globals, &windowState);
    windowState.r3 = testWindow;
    windowState.r4 = damage;
    calcVisBehind(globals, &windowState);
    regionState.r3 = (16u << 16) | 5;
    ptInRgn(globals, &regionState);
    if (regionState.r3) return 34;
    regionState.r3 = (17u << 16) | 5;
    ptInRgn(globals, &regionState);
    if (!regionState.r3) return 35;
    testBounds->left = testBounds->left.Get() + 50;
    testBounds->right = testBounds->right.Get() + 50;
    windowState = {};
    windowState.r4 = allocator.ToIntPtr(testBounds);
    windowState.r5 = allocator.ToIntPtr(testTitle);
    windowState.r6 = 1;
    windowState.r7 = 4;
    windowState.r8 = 0xffffffff;
    newCWindow(globals, &windowState);
    const uint32_t secondWindow = windowState.r3;
    windowState.r3 = testWindow;
    windowState.r4 = damage;
    calcVisBehind(globals, &windowState);
    regionState.r3 = (17u << 16) | 5;
    regionState.r4 = visibleRegion;
    ptInRgn(globals, &regionState);
    if (!regionState.r3) return 36;
    regionState.r3 = (17u << 16) | 55;
    ptInRgn(globals, &regionState);
    if (regionState.r3) return 39;
    paintBehind(globals, &windowState);
    const uint32_t updateRegion =
        allocator.ToPointer<ClassixWindowRecord>(testWindow)->updateRgn.Get();
    regionState.r3 = (17u << 16) | 5;
    regionState.r4 = updateRegion;
    ptInRgn(globals, &regionState);
    if (!regionState.r3) return 37;
    regionState.r3 = (17u << 16) | 55;
    ptInRgn(globals, &regionState);
    if (regionState.r3) return 40;
    windowState.r3 = secondWindow;
    windowState.r4 = damage;
    calcVisBehind(globals, &windowState);
    const uint32_t secondUpdate =
        allocator.ToPointer<ClassixWindowRecord>(secondWindow)->updateRgn.Get();
    windowState.r3 = 0;
    paintBehind(globals, &windowState);
    regionState.r3 = (17u << 16) | 5;
    regionState.r4 = secondUpdate;
    ptInRgn(globals, &regionState);
    if (regionState.r3) return 41;
    windowState.r3 = secondWindow;
    windowState.r4 = 0;
    sendBehind(globals, &windowState);
    windowState.r3 = testWindow;
    windowState.r4 = damage;
    calcVisBehind(globals, &windowState);
    regionState.r3 = (17u << 16) | 55;
    regionState.r4 = visibleRegion;
    ptInRgn(globals, &regionState);
    if (!regionState.r3) return 42;
    const uint32_t secondVisible =
        allocator.ToPointer<ClassixWindowRecord>(secondWindow)->port.color.visRgn.Get();
    regionState.r3 = (10u << 16) | 5;
    regionState.r4 = secondVisible;
    ptInRgn(globals, &regionState);
    if (regionState.r3) return 43;
    regionState.r3 = (10u << 16) | 90;
    ptInRgn(globals, &regionState);
    if (!regionState.r3) return 44;
    regionState.r3 = damage;
    regionState.r4 = testPoint->h.Get();
    regionState.r5 = testPoint->v.Get();
    regionState.r6 = testPoint->h.Get() + 200;
    regionState.r7 = testPoint->v.Get() + 100;
    setRectRgn(globals, &regionState);
    allocator.ToPointer<Common::UInt16>(0x09da)->Set(0);
    windowState.r3 = secondWindow;
    windowState.r4 = damage;
    paintBehind(globals, &windowState);
    regionState.r3 = (10u << 16) | 90;
    regionState.r4 = secondUpdate;
    ptInRgn(globals, &regionState);
    if (regionState.r3 || allocator.ToPointer<Common::UInt16>(0x09da)->Get() != 0xffff)
      return 45;
    paintBehind(globals, &windowState);
    regionState.r3 = (10u << 16) | 90;
    ptInRgn(globals, &regionState);
    if (!regionState.r3) return 46;
    // Hidden windows retain their position, but neither occlude nor receive paint.
    windowState = {};
    windowState.r4 = allocator.ToIntPtr(testBounds);
    windowState.r5 = allocator.ToIntPtr(testTitle);
    windowState.r7 = 4;
    windowState.r8 = testWindow;
    newCWindow(globals, &windowState);
    const uint32_t hiddenWindow = windowState.r3;
    const auto* hiddenRecord = allocator.ToPointer<ClassixWindowRecord>(hiddenWindow);
    auto emptyRegion = [&](uint32_t handle) {
      PPCVM::MachineState empty{};
      empty.r3 = handle;
      setRectRgn(globals, &empty);
    };
    auto contains = [&](uint32_t handle, int x, int y) {
      PPCVM::MachineState point{};
      point.r3 = (uint32_t(uint16_t(y)) << 16) | uint16_t(x);
      point.r4 = handle;
      ptInRgn(globals, &point);
      return point.r3 != 0;
    };
    auto hiddenStart = [&] {
      emptyRegion(visibleRegion);
      emptyRegion(secondVisible);
      emptyRegion(updateRegion);
      emptyRegion(secondUpdate);
      emptyRegion(hiddenRecord->updateRgn.Get());
      windowState.r3 = hiddenWindow;
      windowState.r4 = damage;
      calcVisBehind(globals, &windowState);
      paintBehind(globals, &windowState);
      return !hiddenRecord->visible &&
          !contains(hiddenRecord->port.color.visRgn.Get(), 90, 10) &&
          !contains(hiddenRecord->updateRgn.Get(), 90, 10);
    };
    if (!hiddenStart() || contains(visibleRegion, 5, 17) ||
        contains(updateRegion, 5, 17) ||
        !contains(secondVisible, 90, 10) || !contains(secondUpdate, 90, 10))
      return 110;
    windowState.r3 = hiddenWindow;
    showWindow(globals, &windowState);
    if (!hiddenRecord->visible || contains(secondVisible, 90, 10))
      return 114;
    if (!contains(hiddenRecord->updateRgn.Get(), 5, 5) ||
        !contains(hiddenRecord->updateRgn.Get(), 90, 90))
      return 124;
    auto* secondRecord = allocator.ToPointer<ClassixWindowRecord>(secondWindow);
    CGContextRef secondContext = globals->grafPorts.ContextOfGrafPort(secondRecord->port);
    if (!secondContext) return 116;
    auto pixel_at = [&](size_t x, size_t y) {
      const auto* pixels = static_cast<const uint8_t*>(
          CGBitmapContextGetData(secondContext));
      // Bitmap rows are top-down, matching the QuickDraw coordinates here.
      return pixels + y * CGBitmapContextGetBytesPerRow(secondContext) + x * 4;
    };
    CGContextSetRGBFillColor(secondContext, 1, 0, 0, 1);
    CGContextFillRect(secondContext, CGRectMake(90, 89, 1, 1));
    CGContextFlush(secondContext);
    const uint8_t* occludedPixel = pixel_at(90, 10);
    if (occludedPixel[1] != 255 || occludedPixel[2] != 255 ||
        occludedPixel[3] != 255)
      return 117;
    windowState.r3 = hiddenWindow;
    hideWindow(globals, &windowState);
    if (hiddenRecord->visible || !contains(secondVisible, 90, 10) ||
        contains(hiddenRecord->port.color.visRgn.Get(), 5, 17))
      return 115;
    CGContextSetRGBFillColor(secondContext, 0, 0, 1, 1);
    const CGRect restoredClip = CGContextGetClipBoundingBox(secondContext);
    CGContextFillRect(secondContext, CGRectMake(90, 89, 1, 1));
    CGContextFlush(secondContext);
    const uint8_t* restoredPixel = pixel_at(90, 10);
    if (restoredPixel[1] != 0 || restoredPixel[2] != 0 ||
        restoredPixel[3] != 255) {
      std::fprintf(stderr, "Exposed window pixel=%u,%u,%u clip=(%g,%g %gx%g) height=%zu\n",
                   restoredPixel[1], restoredPixel[2], restoredPixel[3],
                   restoredClip.origin.x, restoredClip.origin.y,
                   restoredClip.size.width, restoredClip.size.height,
                   CGBitmapContextGetHeight(secondContext));
      return 118;
    }
    if (!hiddenStart() || contains(visibleRegion, 5, 17) ||
        contains(updateRegion, 5, 17) ||
        !contains(secondVisible, 90, 10) || !contains(secondUpdate, 90, 10))
      return 113;
    windowState.r3 = hiddenWindow;
    windowState.r4 = 0;
    sendBehind(globals, &windowState);
    if (!hiddenStart() || contains(visibleRegion, 5, 17) ||
        contains(secondVisible, 90, 10) || contains(secondUpdate, 90, 10))
      return 111;
    // Sending a visible window behind a hidden reference uses its list position.
    windowState.r3 = secondWindow;
    windowState.r4 = hiddenWindow;
    sendBehind(globals, &windowState);
    if (!hiddenStart() || !contains(secondVisible, 90, 10) ||
        !contains(secondUpdate, 90, 10))
      return 112;
    windowState.r3 = hiddenWindow;
    disposeWindow(globals, &windowState);
    windowState.r3 = secondWindow;
    closeWindow(globals, &windowState);
    windowState.r3 = testWindow;
    windowState.r4 = damage;
    calcVisBehind(globals, &windowState);
    paintBehind(globals, &windowState);
    regionState.r3 = (17u << 16) | 55;
    regionState.r4 = updateRegion;
    ptInRgn(globals, &regionState);
    if (!regionState.r3) return 38;
    windowState.r3 = secondWindow;
    disposeWindow(globals, &windowState);
    windowState.r3 = previousPort;
    setPort(globals, &windowState);
    windowState.r3 = testWindow;
    disposeWindow(globals, &windowState);
    regionState.r3 = damage;
    disposeRgn(globals, &regionState);
    initWindows(globals, &init);
    uint8_t dlog[21]{};
    put16(dlog, 0, 40);
    put16(dlog, 2, 60);
    put16(dlog, 4, 140);
    put16(dlog, 6, 260);
    put16(dlog, 8, 1);
    put32(dlog, 14, 0x12345678);
    put16(dlog, 18, 303);
    uint8_t ditl[128]{};
    put16(ditl, 0, 7);
    put16(ditl, 2 + 8, 20);
    put16(ditl, 2 + 10, 70);
    ditl[14] = 0x84;
    ditl[15] = 1;
    ditl[16] = 'A';
    put16(ditl, 18 + 8, 40);
    put16(ditl, 18 + 10, 100);
    ditl[30] = 8;
    ditl[31] = 2;
    ditl[32] = 'O';
    ditl[33] = 'K';
    put16(ditl, 34 + 4, 43);
    put16(ditl, 34 + 6, 60);
    put16(ditl, 34 + 8, 53);
    put16(ditl, 34 + 10, 70);
    ditl[46] = 0xc0;
    ditl[47] = 2;
    put16(ditl, 48, 304);
    put16(ditl, 50 + 4, 60);
    put16(ditl, 50 + 6, 10);
    put16(ditl, 50 + 8, 92);
    put16(ditl, 50 + 10, 42);
    ditl[62] = 0xa0;
    ditl[63] = 2;
    put16(ditl, 64, 305);
    ditl[78] = 0xc0;
    ditl[79] = 2;
    put16(ditl, 80, 999);
    put16(ditl, 82 + 4, 70);
    put16(ditl, 82 + 6, 100);
    put16(ditl, 82 + 8, 90);
    put16(ditl, 82 + 10, 170);
    ditl[94] = 4;
    ditl[95] = 1;
    ditl[96] = 'B';
    put16(ditl, 98 + 4, 45);
    put16(ditl, 98 + 6, 100);
    put16(ditl, 98 + 8, 65);
    put16(ditl, 98 + 10, 170);
    ditl[110] = 16;
    ditl[111] = 1;
    ditl[112] = 'E';
    put32(ditl, 114, 0x12345678);
    put16(ditl, 114 + 4, 5);
    put16(ditl, 114 + 6, 105);
    put16(ditl, 114 + 8, 15);
    put16(ditl, 114 + 10, 125);
    ditl[126] = 0x80;
    const auto pict = picture();
    std::array<uint8_t, 128> icon{};
    icon[0] = 0x80;
    addResource(0x50494354, 304, pict.data(), pict.size());
    addResource(0x49434f4e, 305, icon.data(), icon.size());
    addResource(0x444c4f47, 302, dlog, sizeof dlog);
    addResource(0x4449544c, 303, ditl, sizeof ditl);
    auto* palettePort = colorAllocator.Allocate<InterfaceLib::UGrafPort>("palette screen port");
    const uint32_t palettePortAddress = allocator.ToIntPtr(palettePort);
    PPCVM::MachineState paletteCall{};
    paletteCall.r3 = palettePortAddress;
    openCPort(globals, &paletteCall);
    auto* paletteRect = colorAllocator.Allocate<InterfaceLib::Rect>("palette picture bounds");
    *paletteRect = {};
    paletteRect->right = 1;
    paletteRect->bottom = 1;
    paletteCall.r3 = 0x50494354;
    paletteCall.r4 = 304;
    get(globals, &paletteCall);
    paletteCall.r4 = allocator.ToIntPtr(paletteRect);
    drawPicture(globals, &paletteCall);
    auto* entry = colorAllocator.Allocate<InterfaceLib::ColorSpec>("screen palette change");
    *entry = {};
    entry->rgb.green = 0xffff;
    paletteCall.r3 = 0;
    paletteCall.r4 = 0;
    paletteCall.r5 = allocator.ToIntPtr(entry);
    setEntries(globals, &paletteCall);
    CGContextRef paletteContext = globals->grafPorts.ContextOfGrafPort(*palettePort);
    const auto* palettePixels = static_cast<const uint8_t*>(CGBitmapContextGetData(paletteContext));
    const auto* changedPixel = palettePixels;
    if (changedPixel[1] != 0 || changedPixel[2] != 255 || changedPixel[3] != 0) {
      std::fprintf(stderr, "palette regression pixel=%u,%u,%u main=0x%x\n",
          changedPixel[1], changedPixel[2], changedPixel[3], globals->mainDeviceHandle);
      return 120;
    }
    auto* animatedTableData = colorAllocator.AllocateVariableSize<Common::UInt32, uint8_t>(
        "screen palette animation", sizeof(InterfaceLib::ColorTable) + sizeof(InterfaceLib::ColorSpec));
    std::memset(animatedTableData + 1, 0,
        sizeof(InterfaceLib::ColorTable) + sizeof(InterfaceLib::ColorSpec));
    animatedTableData->Set(allocator.ToIntPtr(animatedTableData + 1));
    const uint32_t animatedTable = allocator.ToIntPtr(animatedTableData);
    paletteCall.r3 = palettePortAddress;
    paletteCall.r4 = animatedTable;
    paletteCall.r5 = 0;
    paletteCall.r6 = 0;
    paletteCall.r7 = 1;
    animatePalette(globals, &paletteCall);
    allocator.Deallocate(animatedTableData);
    auto pendingEvent = colorAllocator.AllocateAuto("palette event check", sizeof(InterfaceLib::EventRecord));
    paletteCall = {};
    paletteCall.r3 = static_cast<uint16_t>(InterfaceLib::EventMask::updateMask);
    paletteCall.r4 = allocator.ToIntPtr(pendingEvent.ToPointer<void>());
    getNextEvent(globals, &paletteCall);
    if (paletteCall.r3 &&
        pendingEvent.ToPointer<InterfaceLib::EventRecord>()->message.Get() == palettePortAddress)
      return 121;
    paletteCall.r3 = palettePortAddress;
    closeCPort(globals, &paletteCall);
    allocator.Deallocate(palettePort);
    allocator.Deallocate(paletteRect);
    allocator.Deallocate(entry);
    paletteCall.r3 = previousPort;
    setPort(globals, &paletteCall);
    auto* emptyBounds = colorAllocator.Allocate<InterfaceLib::Rect>("empty dialog bounds");
    emptyBounds->top = 50; emptyBounds->left = 60;
    emptyBounds->bottom = 150; emptyBounds->right = 260;
    auto* dialogStack = colorAllocator.Allocate("NewDialog argument stack", 60);
    std::memset(dialogStack, 0, 60);
    put32(dialogStack, 24, 0xdeadbeef);
    PPCVM::MachineState emptyList{};
    emptyList.r3 = 2;
    newHandleClear(globals, &emptyList);
    const uint32_t emptyHandle = emptyList.r3;
    if (!emptyHandle) return 122;
    const uint32_t emptyData = allocator.ToPointer<Common::UInt32>(emptyHandle)->Get();
    put16(allocator.ToPointer<uint8_t>(emptyData), 0, 0xffff);
    for (Call create : {newDialog, newColorDialog}) {
      for (uint32_t items : {0u, emptyHandle}) {
        put32(dialogStack, 56, items);
        PPCVM::MachineState empty{};
        empty.r1 = allocator.ToIntPtr(dialogStack);
        empty.r4 = allocator.ToIntPtr(emptyBounds);
        empty.r7 = 2;
        empty.r8 = 0xffffffff;
        empty.r10 = 0x76543210;
        create(globals, &empty);
        const uint32_t window = empty.r3;
        Common::UInt32 list, refcon;
        if (!window ||
            !allocator.ReadGuestMemory(window + 156, &list, sizeof(list)) ||
            (items ? !list.Get() : list.Get() != 0) ||
            !allocator.ReadGuestMemory(window + 152, &refcon, sizeof(refcon)) ||
            refcon.Get() != 0x76543210) return 123;
        countDITL(globals, &empty);
        if (empty.r3 != 0) return 124;
        empty.r3 = window;
        drawDialog(globals, &empty);
        empty.r3 = window;
        disposeDialog(globals, &empty);
      }
    }
    emptyList.r3 = emptyHandle;
    disposeHandle(globals, &emptyList);
    allocator.Deallocate(dialogStack);
    allocator.Deallocate(emptyBounds);
    dialogState = {};
    dialogState.r3 = 302;
    dialogState.r5 = 0xffffffff;
    getNewDialog(globals, &dialogState);
    const uint32_t dialog = dialogState.r3;
    Common::SInt16 kind;
    Common::UInt32 refcon, itemList, itemData, button, text;
    if (!dialog ||
        !allocator.ReadGuestMemory(dialog + 108, &kind, sizeof kind) || kind.Get() != 2 ||
        !allocator.ReadGuestMemory(dialog + 152, &refcon, sizeof refcon) ||
        refcon.Get() != 0x12345678 ||
        !allocator.ReadGuestMemory(dialog + 156, &itemList, sizeof itemList) ||
        !allocator.ReadGuestMemory(itemList.Get(), &itemData, sizeof itemData) ||
        !allocator.ReadGuestMemory(itemData.Get() + 2, &button, sizeof button) ||
        !allocator.ReadGuestMemory(itemData.Get() + 18, &text, sizeof text) ||
        !allocator.GetDetails(button.Get()) || !allocator.GetDetails(text.Get()) ||
        allocator.ToPointer<ClassixControlRecord>(
            allocator.ToPointer<Common::UInt32>(button.Get())->Get())->hilite != -1 ||
        managers.ResourceManager().GetRawResource("DITL", 303)->begin()[14] != 0x84)
      return 13;
    auto scratch = colorAllocator.AllocateAuto("dialog item outputs", 280);
    const uint32_t output = allocator.ToIntPtr(scratch.ToPointer<uint8_t>());
    dialogState = {};
    dialogState.r3 = dialog;
    countDITL(globals, &dialogState);
    if (dialogState.r3 != 8) return 15;
    for (uint32_t item : {1u, 6u}) {
      dialogState.r3 = dialog;
      dialogState.r4 = item;
      setDialogDefaultItem(globals, &dialogState);
      if (dialogState.r3 != 0 || globals->dialogDefaultItems.at(dialog) != item)
        return 93;
    }
    for (uint32_t item : {0u, 2u, 9u, 0xffffu}) {
      dialogState.r3 = dialog;
      dialogState.r4 = item;
      setDialogDefaultItem(globals, &dialogState);
      if (static_cast<int32_t>(dialogState.r3) != -50 ||
          globals->dialogDefaultItems.at(dialog) != 6)
        return 94;
    }
    dialogState.r3 = dialog;
    dialogState.r4 = 6;
    setDialogCancelItem(globals, &dialogState);
    if (dialogState.r3 != 0 || globals->dialogCancelItems.at(dialog) != 6) return 99;
    dialogState.r3 = dialog;
    dialogState.r4 = 2;
    setDialogCancelItem(globals, &dialogState);
    if (static_cast<int32_t>(dialogState.r3) != -50 ||
        globals->dialogCancelItems.at(dialog) != 6) return 100;
    auto* event = allocator.ToPointer<InterfaceLib::EventRecord>(output + 32);
    *event = {};
    event->what = static_cast<uint16_t>(InterfaceLib::EventCode::keyDown);
    auto checkFilter = [&](uint32_t message, uint16_t modifiers, int16_t expected) {
      event->message = message;
      event->modifiers = modifiers;
      PPCVM::MachineState call{};
      call.r3 = dialog;
      call.r4 = output + 32;
      call.r5 = output;
      *allocator.ToPointer<Common::SInt16>(output) = -1;
      stdFilter(globals, &call);
      return static_cast<bool>(call.r3) == (expected != -1) &&
          allocator.ToPointer<Common::SInt16>(output)->Get() == expected;
    };
    if (!checkFilter('\r', 0, 6) || !checkFilter(0x1b, 0, 6) ||
        !checkFilter('.', 0x100, 6) || !checkFilter('.', 0, -1)) return 101;
    dialogState.r3 = dialog;
    dialogState.r4 = 1;
    setDialogDefaultItem(globals, &dialogState);
    if (!checkFilter('\r', 0, -1)) return 102;
    dialogState.r3 = dialog;
    dialogState.r4 = 6;
    setDialogDefaultItem(globals, &dialogState);
    windowState = {};
    windowState.r4 = allocator.ToIntPtr(testBounds);
    windowState.r5 = allocator.ToIntPtr(testTitle);
    windowState.r6 = 1;
    windowState.r7 = 4;
    windowState.r8 = 0xffffffff;
    newCWindow(globals, &windowState);
    const uint32_t otherWindow = windowState.r3;
    dialogState = {};
    dialogState.r3 = 0;
    dialogState.r4 = output;
    dialogState.lr = 0x12345678;
    bool invalidModalReported = false;
    try {
      modalDialog(globals, &dialogState);
    } catch (const std::invalid_argument& error) {
      const std::string message = error.what();
      char expectedWindow[40];
      std::snprintf(expectedWindow, sizeof expectedWindow, "window=0x%x kind=0 visible=1",
                    otherWindow);
      invalidModalReported = message.find("caller=0x12345678") != std::string::npos &&
          message.find("current-port=0x") != std::string::npos &&
          message.find(expectedWindow) != std::string::npos;
      if (!invalidModalReported)
        std::fprintf(stderr, "Unexpected modal dialog diagnostic: %s\n", message.c_str());
    }
    if (!invalidModalReported) return 134;
    auto frontIs = [&](uint32_t expected) {
      PPCVM::MachineState front{};
      frontWindow(globals, &front);
      return front.r3 == expected;
    };
    dialogState.r3 = dialog;
    showWindow(globals, &dialogState);
    if (!frontIs(otherWindow)) return 135;
    dialogState.r3 = dialog;
    hideWindow(globals, &dialogState);
    dialogState.r3 = dialog;
    showWindow(globals, &dialogState);
    if (!frontIs(otherWindow)) return 136;
    dialogState.r3 = dialog;
    selectWindow(globals, &dialogState);
    if (!frontIs(dialog)) return 137;
    dialogState.r3 = otherWindow;
    showWindow(globals, &dialogState);
    if (!frontIs(dialog)) return 138;
    PPCVM::MachineState post{};
    post.r3 = static_cast<uint16_t>(InterfaceLib::EventMask::updateMask);
    post.r4 = 0;
    flushEvents(globals, &post);
    post.r3 = static_cast<uint16_t>(InterfaceLib::EventCode::updateEvent);
    post.r4 = otherWindow;
    postEvent(globals, &post);
    if (post.r3 != 0) return 105;
    post.r3 = static_cast<uint16_t>(InterfaceLib::EventCode::keyDown);
    post.r4 = '\r';
    postEvent(globals, &post);
    if (post.r3 != 0) return 103;
    dialogState.r3 = 0;
    dialogState.r4 = output;
    modalDialog(globals, &dialogState);
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 6) return 104;
    post.r3 = static_cast<uint16_t>(InterfaceLib::EventMask::updateMask);
    post.r4 = output + 32;
    getNextEvent(globals, &post);
    if (!post.r3 || event->what.Get() != static_cast<uint16_t>(InterfaceLib::EventCode::updateEvent) ||
        event->message.Get() != otherWindow) return 106;
    auto* filterCode = colorAllocator.Allocate("Instantiable section modal filter", 16);
    put32(filterCode, 0, 0x38c0002a);
    put32(filterCode, 4, 0xb0c50000);
    put32(filterCode, 8, 0x38600001);
    put32(filterCode, 12, 0x4e800020);
    dialogState = {};
    dialogState.r3 = allocator.ToIntPtr(filterCode);
    dialogState.r4 = output;
    modalDialog(globals, &dialogState);
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 42) return 107;
    allocator.Deallocate(filterCode);
    auto* conditionalFilter = colorAllocator.Allocate("Instantiable section modal filter", 44);
    const uint32_t filterInstructions[] = {
        0x88c40005, 0x2c060062, 0x41820014, 0x38e00000, 0xb0e40000,
        0x38600100, 0x4e800020, 0x38c0002b, 0xb0c50000, 0x38600001,
        0x4e800020};
    for (size_t i = 0; i < std::size(filterInstructions); ++i)
      put32(conditionalFilter, i * 4, filterInstructions[i]);
    for (uint32_t character : {'a', 'b'}) {
      post.r3 = static_cast<uint16_t>(InterfaceLib::EventCode::keyDown);
      post.r4 = character;
      postEvent(globals, &post);
      if (post.r3 != 0) return 108;
    }
    dialogState = {};
    dialogState.r3 = allocator.ToIntPtr(conditionalFilter);
    dialogState.r4 = output;
    modalDialog(globals, &dialogState);
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 43) return 109;
    allocator.Deallocate(conditionalFilter);
    windowState.r3 = otherWindow;
    disposeWindow(globals, &windowState);
    dialogState.r3 = dialog;
    dialogState.r4 = (10u << 16) | 10u;
    findDialogItem(globals, &dialogState);
    if (dialogState.r3 != 0) return 16;
    dialogState.r3 = dialog;
    dialogState.r4 = (95u << 16) | 190u;
    findDialogItem(globals, &dialogState);
    if (dialogState.r3 != UINT32_MAX) return 17;
    dialogState.r3 = dialog;
    dialogState.r4 = 2;
    dialogState.r5 = output;
    dialogState.r6 = output + 2;
    dialogState.r7 = output + 6;
    getDialogItem(globals, &dialogState);
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 8 ||
        allocator.ToPointer<Common::UInt32>(output + 2)->Get() != text.Get() ||
        allocator.ToPointer<InterfaceLib::Rect>(output + 6)->right.Get() != 100)
      return 18;
    dialogState.r3 = text.Get();
    dialogState.r4 = output + 16;
    getDialogItemText(globals, &dialogState);
    const auto* result = allocator.ToPointer<const uint8_t>(output + 16);
    if (result[0] != 2 || result[1] != 'O' || result[2] != 'K') return 19;
    dialogState.r3 = dialog;
    dialogState.r4 = 7;
    getDialogItem(globals, &dialogState);
    const uint32_t editHandle = allocator.ToPointer<Common::UInt32>(output + 2)->Get();
    auto* input = allocator.ToPointer<uint8_t>(output + 16);
    auto setText = [&](uint32_t handle, const std::string& value) {
      input[0] = static_cast<uint8_t>(value.size());
      std::memcpy(input + 1, value.data(), value.size());
      PPCVM::MachineState call{};
      call.r3 = handle;
      call.r4 = output + 16;
      setDialogItemText(globals, &call);
      call.r3 = handle;
      call.r4 = output + 16;
      getDialogItemText(globals, &call);
      return input[0] == value.size() &&
          std::memcmp(input + 1, value.data(), value.size()) == 0;
    };
    if (!setText(text.Get(), "longer text") ||
        !setText(editHandle, std::string("A\0B", 3)))
      return 95;
    const uint32_t firstReplacement = allocator.ToPointer<Common::UInt32>(text.Get())->Get();
    if (!setText(text.Get(), std::string(255, 'X')) || allocator.GetDetails(firstReplacement) ||
        !setText(text.Get(), "") || !setText(text.Get(), "OK"))
      return 95;
    dialogState.r3 = editHandle;
    dialogState.r4 = output + 16;
    getDialogItemText(globals, &dialogState);
    if (input[0] != 3 || input[1] != 'A' || input[2] != 0 || input[3] != 'B') return 98;
    auto selectText = [&](int16_t item, int16_t first, int16_t last) {
      PPCVM::MachineState call{};
      call.r3 = dialog;
      call.r4 = item;
      call.r5 = first;
      call.r6 = last;
      selectDialogItemText(globals, &call);
    };
    auto typeText = [&](std::initializer_list<uint32_t> keys, const std::string& expected) {
      for (uint32_t key : keys) {
        PPCVM::MachineState call{};
        call.r3 = static_cast<uint16_t>(InterfaceLib::EventCode::keyDown);
        call.r4 = key;
        postEvent(globals, &call);
      }
      PPCVM::MachineState call{};
      call.r4 = output;
      modalDialog(globals, &call);
      if (allocator.ToPointer<Common::SInt16>(output)->Get() != 6) return false;
      call.r3 = editHandle;
      call.r4 = output + 16;
      getDialogItemText(globals, &call);
      return input[0] == expected.size() &&
          std::memcmp(input + 1, expected.data(), expected.size()) == 0;
    };
    selectText(7, 0, 32767);
    if (!typeText({'P', 'Q', (123u << 8) | 0x1c, 8, 'R', '\r'}, "RQ")) return 122;
    selectText(7, 1, 1);
    if (!setText(editHandle, "NEW") || !typeText({'X', '\r'}, "NXEW")) return 123;
    selectText(2, 0, 32767); // static text does not steal edit focus
    if (!typeText({'Y', '\r'}, "NXYEW")) return 124;
    bool rejectedSelection = false;
    try {
      selectText(0, 0, 1);
    } catch (const std::out_of_range&) {
      rejectedSelection = true;
    }
    if (!rejectedSelection) return 125;
    const uint32_t replacement = allocator.ToPointer<Common::UInt32>(text.Get())->Get();
    const uint32_t editReplacement = allocator.ToPointer<Common::UInt32>(editHandle)->Get();
    bool rejectedText = false;
    try {
      dialogState.r3 = text.Get();
      dialogState.r4 = 0;
      setDialogItemText(globals, &dialogState);
    } catch (const std::invalid_argument&) {
      rejectedText = true;
    }
    if (!rejectedText || allocator.ToPointer<Common::UInt32>(text.Get())->Get() != replacement)
      return 96;
    rejectedText = false;
    try {
      dialogState.r3 = button.Get();
      dialogState.r4 = output + 16;
      setDialogItemText(globals, &dialogState);
    } catch (const std::invalid_argument&) {
      rejectedText = true;
    }
    if (!rejectedText) return 97;
    dialogState.r3 = dialog;
    dialogState.r4 = 3;
    dialogState.r5 = output;
    dialogState.r6 = output + 2;
    dialogState.r7 = output + 6;
    getDialogItem(globals, &dialogState);
    const uint32_t pictureHandle = allocator.ToPointer<Common::UInt32>(output + 2)->Get();
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 0xc0 ||
        pictureHandle != allocator.ToIntPtr(&managers.ResourceManager().GetRawResource("PICT", 304)->handle()))
      return 87;
    dialogState.r3 = dialog;
    dialogState.r4 = 4;
    getDialogItem(globals, &dialogState);
    const uint32_t iconHandle = allocator.ToPointer<Common::UInt32>(output + 2)->Get();
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 0xa0 ||
        iconHandle != allocator.ToIntPtr(&managers.ResourceManager().GetRawResource("ICON", 305)->handle()))
      return 88;
    dialogState.r3 = dialog;
    dialogState.r4 = 5;
    getDialogItem(globals, &dialogState);
    if (allocator.ToPointer<Common::UInt32>(output + 2)->Get() != 0) return 91;
    dialogState.r3 = dialog;
    dialogState.r4 = 8;
    getDialogItem(globals, &dialogState);
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 0x80 ||
        allocator.ToPointer<Common::UInt32>(output + 2)->Get() != 0)
      return 126;
    auto* userCode = colorAllocator.Allocate("Instantiable section user item", 20);
    const uint32_t callbackOutput = output + 256;
    put32(userCode, 0, 0x3ca00000 | (callbackOutput >> 16));
    put32(userCode, 4, 0x60a50000 | (callbackOutput & 0xffff));
    put32(userCode, 8, 0x90650000);
    put32(userCode, 12, 0x90850004);
    put32(userCode, 16, 0x4e800020);
    dialogState.r3 = dialog;
    dialogState.r4 = 8;
    dialogState.r5 = 0x80;
    dialogState.r6 = allocator.ToIntPtr(userCode);
    dialogState.r7 = output + 6;
    setDialogItem(globals, &dialogState);
    dialogState.r3 = dialog;
    dialogState.r4 = 8;
    dialogState.r5 = output;
    dialogState.r6 = output + 2;
    dialogState.r7 = output + 6;
    getDialogItem(globals, &dialogState);
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 0x80 ||
        allocator.ToPointer<Common::UInt32>(output + 2)->Get() != allocator.ToIntPtr(userCode) ||
        allocator.ToPointer<InterfaceLib::Rect>(output + 6)->left.Get() != 105)
      return 127;
    dialogState.r3 = dialog;
    drawDialog(globals, &dialogState);
    if (allocator.ToPointer<Common::UInt32>(callbackOutput)->Get() != dialog ||
        allocator.ToPointer<Common::UInt32>(callbackOutput + 4)->Get() != 8)
      return 128;
    dialogState.r3 = dialog;
    dialogState.r4 = 8;
    dialogState.r5 = 0;
    dialogState.r6 = 0;
    dialogState.r7 = output + 6;
    setDialogItem(globals, &dialogState);
    allocator.Deallocate(userCode);
    dialogState.r5 = output;
    dialogState.r6 = output + 2;
    auto& dialogPort = *allocator.ToPointer<InterfaceLib::UGrafPort>(dialog);
    CGContextRef dialogContext = globals->grafPorts.ContextOfGrafPort(dialogPort);
    const auto* pixels = static_cast<const uint8_t*>(CGBitmapContextGetData(dialogContext));
    const size_t stride = CGBitmapContextGetBytesPerRow(dialogContext);
    const auto* picturePixel = pixels + 45 * stride + 65 * 4;
    const auto* iconPixel = pixels + 60 * stride + 10 * 4;
    const auto* iconWhite = pixels + 60 * stride + 11 * 4;
    if (picturePixel[1] != 255 || picturePixel[2] != 0 || picturePixel[3] != 0 ||
        iconPixel[1] != 0 || iconPixel[2] != 0 || iconPixel[3] != 0 ||
        iconWhite[1] != 255 || iconWhite[2] != 255 || iconWhite[3] != 255)
      return 89;
    auto* emptyText = colorAllocator.Allocate<Common::UInt32>("empty dialog text");
    emptyText->Set(allocator.ToIntPtr(emptyText) + sizeof(Common::UInt32));
    dialogState.r3 = allocator.ToIntPtr(emptyText);
    dialogState.r4 = output + 16;
    getDialogItemText(globals, &dialogState);
    if (result[0] != 0) return 20;
    allocator.Deallocate(emptyText);
    dialogState.r3 = dialog;
    dialogState.r4 = 1;
    getDialogItem(globals, &dialogState);
    if (allocator.ToPointer<Common::SInt16>(output)->Get() != 0x84 ||
        allocator.ToPointer<Common::UInt32>(output + 2)->Get() != button.Get())
      return 21;
    dialogState.r4 = 0;
    bool rejectedItem = false;
    try {
      getDialogItem(globals, &dialogState);
    } catch (const std::out_of_range&) {
      rejectedItem = true;
    }
    if (!rejectedItem) return 22;
    CGContextSetRGBFillColor(dialogContext, 1, 1, 1, 1);
    CGContextFillRect(dialogContext, CGRectMake(60,
        CGBitmapContextGetHeight(dialogContext) - 53, 10, 10));
    CGContextFlush(dialogContext);
    dialogState.r3 = dialog;
    drawDialog(globals, &dialogState);
    CGContextFlush(dialogContext);
    if (picturePixel[1] != 255 || picturePixel[2] != 0 || picturePixel[3] != 0)
      return 92;
    dialogState.r3 = dialog;
    dialogState.r4 = 0;
    updateDialog(globals, &dialogState);
    dialogState.r3 = dialog;
    disposeDialog(globals, &dialogState);
    if (allocator.GetDetails(dialog) || allocator.GetDetails(button.Get()) ||
        allocator.GetDetails(text.Get()) || allocator.GetDetails(itemList.Get()) ||
        allocator.GetDetails(editHandle) || allocator.GetDetails(replacement) ||
        allocator.GetDetails(editReplacement) ||
        globals->dialogTextItems.count(text.Get()) || globals->dialogTextItems.count(editHandle) ||
        globals->dialogDefaultItems.count(dialog))
      return 14;
    if (!allocator.GetDetails(pictureHandle) || !allocator.GetDetails(iconHandle)) return 90;

    uint8_t alertItems[74]{};
    put16(alertItems, 0, 3);
    for (size_t offset : {2u, 18u}) {
      put16(alertItems, offset + 8, 20);
      put16(alertItems, offset + 10, 70);
      alertItems[offset + 12] = 4;
      alertItems[offset + 13] = 1;
      alertItems[offset + 14] = 'O';
    }
    put16(alertItems, 34 + 8, 40);
    put16(alertItems, 34 + 10, 150);
    alertItems[46] = 0x88;
    alertItems[47] = 9;
    std::memcpy(alertItems + 48, "^0 ^1 ^0!", 9);
    put16(alertItems, 58 + 8, 10);
    put16(alertItems, 58 + 10, 10);
    alertItems[70] = 0xc0;
    alertItems[71] = 2;
    put16(alertItems, 72, 304);
    uint8_t alertResource[12]{};
    put16(alertResource, 4, 100);
    put16(alertResource, 6, 200);
    put16(alertResource, 8, 311);
    put16(alertResource, 10, 0x00c4); // first: item 1; second: item 2; third: no box
    addResource(0x414c5254, 310, alertResource, sizeof alertResource);
    addResource(0x4449544c, 311, alertItems, sizeof alertItems);
    uint8_t alertDlog[21]{};
    put16(alertDlog, 4, 100);
    put16(alertDlog, 6, 200);
    put16(alertDlog, 18, 311);
    addResource(0x444c4f47, 312, alertDlog, sizeof alertDlog);
    auto params = colorAllocator.AllocateAuto("alert parameters", 20);
    auto* paramBytes = params.ToPointer<uint8_t>();
    std::memcpy(paramBytes, "\003one\003^2!\0", 9);
    PPCVM::MachineState alertCall{};
    alertCall.r3 = allocator.ToIntPtr(paramBytes);
    alertCall.r4 = alertCall.r3 + 4;
    alertCall.r5 = alertCall.r3 + 8;
    alertCall.r6 = alertCall.r5;
    paramText(globals, &alertCall);
    alertCall = {};
    alertCall.r3 = 312;
    alertCall.r5 = UINT32_MAX;
    getNewDialog(globals, &alertCall);
    const uint32_t parameterDialog = alertCall.r3;
    alertCall.r4 = 3;
    alertCall.r5 = output;
    alertCall.r6 = output + 2;
    alertCall.r7 = output + 6;
    getDialogItem(globals, &alertCall);
    alertCall.r3 = allocator.ToPointer<Common::UInt32>(output + 2)->Get();
    alertCall.r4 = output + 16;
    getDialogItemText(globals, &alertCall);
    const auto* expanded = allocator.ToPointer<const uint8_t>(output + 16);
    if (expanded[0] != 12 || std::memcmp(expanded + 1, "one ^2! one!", 12)) return 110;
    alertCall.r3 = parameterDialog;
    disposeDialog(globals, &alertCall);
    resetAlertStage(globals, &alertCall);
    for (int expected : {1, 2}) {
      post = {};
      post.r3 = static_cast<uint16_t>(InterfaceLib::EventCode::keyDown);
      post.r4 = '\r';
      postEvent(globals, &post);
      alertCall = {};
      alertCall.r3 = 310;
      alert(globals, &alertCall);
      if (alertCall.r3 != expected) return 111;
    }
    alertCall.r3 = 310;
    alert(globals, &alertCall);
    if (static_cast<int32_t>(alertCall.r3) != -1) return 112;
    getAlertStage(globals, &alertCall);
    if (alertCall.r3 != 2) return 113;
    resetAlertStage(globals, &alertCall);
    getAlertStage(globals, &alertCall);
    if (alertCall.r3 != 0) return 114;
    auto* alertFilter = colorAllocator.Allocate("Instantiable section alert filter", 16);
    put32(alertFilter, 0, 0x38c0002a);
    put32(alertFilter, 4, 0xb0c50000);
    put32(alertFilter, 8, 0x38600001);
    put32(alertFilter, 12, 0x4e800020);
    alertCall = {};
    alertCall.r3 = 310;
    alertCall.r4 = allocator.ToIntPtr(alertFilter);
    alert(globals, &alertCall);
    if (alertCall.r3 != 42) return 116;
    allocator.Deallocate(alertFilter);
    uint8_t shortAlert[11]{};
    addResource(0x414c5254, 313, shortAlert, sizeof shortAlert);
    alertCall = {};
    alertCall.r3 = 313;
    bool truncatedAlert = false;
    try {
      alert(globals, &alertCall);
    } catch (const std::runtime_error&) {
      truncatedAlert = true;
    }
    if (!truncatedAlert) return 117;
    put16(alertResource, 8, 9999);
    addResource(0x414c5254, 314, alertResource, sizeof alertResource);
    alertCall = {};
    alertCall.r3 = 314;
    alert(globals, &alertCall);
    if (static_cast<int32_t>(alertCall.r3) != -1) return 118;
    getAlertStage(globals, &alertCall);
    if (alertCall.r3 != 0) return 119;
    alertCall.r3 = 9999;
    alert(globals, &alertCall);
    if (static_cast<int32_t>(alertCall.r3) != -1) return 115;
    CFRelease(bundle);
  }
  unlink(path);

  auto addColorResource = [&](uint16_t id, int16_t last) {
    auto* handle = colorAllocator.AllocateVariableSize<Common::UInt32, uint8_t>(
        "test color resource", 8);
    auto* bytes = reinterpret_cast<uint8_t*>(handle + 1);
    std::memset(bytes, 0, 8);
    put16(bytes, 6, static_cast<uint16_t>(last));
    handle->Set(allocator.ToIntPtr(bytes));
    managers.ResourceManager().AddResource(
        allocator.ToIntPtr(handle), Common::FourCharCode("clut"), id, "");
  };
  addColorResource(128, -1);
  addColorResource(129, -2);
  addColorResource(130, 0);
  PPCVM::MachineState colorState{};
  colorState.r3 = 128;
  getCTable(globals, &colorState);
  const uint32_t firstTable = colorState.r3;
  colorState.r3 = 128;
  getCTable(globals, &colorState);
  const uint32_t secondTable = colorState.r3;
  if (!firstTable || !secondTable || firstTable == secondTable) return 1;
  const uint32_t firstData = allocator.ToPointer<Common::UInt32>(firstTable)->Get();
  const uint32_t secondData = allocator.ToPointer<Common::UInt32>(secondTable)->Get();
  if (firstData == secondData ||
      allocator.ToPointer<Common::SInt16>(firstData + 6)->Get() != -1 ||
      allocator.GetDetails(firstData)->Size() - allocator.GetAllocationOffset(firstData) <
          8 + 256 * 8)
    return 1;
  colorState.r3 = firstTable;
  disposeCTable(globals, &colorState);
  colorState.r3 = secondTable;
  disposeCTable(globals, &colorState);
  for (uint32_t id : {129u, 130u}) {
    bool rejected = false;
    colorState.r3 = id;
    try {
      getCTable(globals, &colorState);
    } catch (const std::runtime_error&) {
      rejected = true;
    }
    if (!rejected) return 1;
  }

  setenv("COCAINE_CLASSIX_TRACE_SOUND", "1", 1);
  FILE* trace = tmpfile();
  const int savedStderr = dup(STDERR_FILENO);
  if (!trace || savedStderr < 0 || dup2(fileno(trace), STDERR_FILENO) < 0) {
    std::perror("cannot capture resource lookup trace");
    return 1;
  }
  PPCVM::MachineState state{};
  state.r3 = 0x4d494449;
  state.r4 = 7;
  get(globals, &state);
  const uint32_t handle = state.r3;
  state.r3 = 0x4d494449;
  state.r4 = 7;
  get1(globals, &state);
  const bool sameHandle = state.r3 == handle;
  state.r3 = 0x4d494449;
  state.r4 = 8;
  get(globals, &state);
  const bool missing = state.r3 == 0;
  std::fflush(stderr);
  dup2(savedStderr, STDERR_FILENO);
  close(savedStderr);
  std::rewind(trace);
  std::array<char, 4096> output{};
  const size_t length = std::fread(output.data(), 1, output.size() - 1, trace);
  fclose(trace);

  bool ok = handle != 0 && sameHandle && missing;
  if (handle) {
    const uint32_t data = allocator.ToPointer<Common::UInt32>(handle)->Get();
    std::array<char, 4> bytes{};
    ok &= allocator.ReadGuestMemory(data, bytes.data(), bytes.size()) &&
          std::memcmp(bytes.data(), "MThd", bytes.size()) == 0;
  }
  const std::string log(output.data(), length);
  ok &= log.find("GetResource type=0x4d494449") != std::string::npos;
  ok &= log.find("MDRV VBL task active") == std::string::npos;
  ok &= log.find("sample renderer") == std::string::npos;
  unload(globals);
  dlclose(library);
  if (!ok) std::fprintf(stderr, "MIDI resource lookup had unexpected behavior\n");
  return ok ? 0 : 1;
}
