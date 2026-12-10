// The LMGet/LMSet accessors. Classix maps real low memory at guest 0..0x1000,
// so each global lives at its Inside Macintosh (SysEqu) address, where the 68k
// runtime and guest code reading it directly see the same value. Globals whose
// owner keeps live state (zones, MemErr, ResErr, CurMap, the mouse, timing,
// the window list, the screen) are read from that owner instead.
#include "kernel/classix_toolbox_internal.h"

#include <algorithm>
#include <cstring>
#include <mutex>

using namespace classix_tb;

namespace {
constexpr uint32_t kLowMemoryEnd = 0x1000;

bool low_valid(Globals* g, uint32_t address, unsigned size) {
  return address && address + size <= kLowMemoryEnd && valid(g, address, size);
}

// Values a Mac sets while booting; written only where memory is still zero so
// anything Classix already put there stays.
void seed(Globals* g) {
  struct Default { uint32_t address; unsigned size; uint32_t value; };
  static constexpr Default kDefaults[] = {
      {0x12F, 1, 4},           // CPUFlag: 68040-class
      {0x28E, 2, 0x3FFF},      // ROM85: Color QuickDraw present
      {0xCB2, 1, 1},           // MMU32Bit
      {0xA02, 4, 0x00010001},  // OneOne
      {0xA06, 4, 0xFFFFFFFF},  // MinusOne
      {0x31A, 4, 0x00FFFFFF},  // Lo3Bytes
      {0x2F0, 4, 30},          // DoubleTime
      {0x2F4, 4, 32},          // CaretTime
      {0x8EC, 2, 4},           // CrsrThresh
      {0xBA8, 2, 12},          // SysFontSize
      {0x984, 2, 1},           // ApFontID: Geneva
      {0xA5E, 1, 0xFF},        // ResLoad
      {0x172, 1, 0x80},        // MBState: button up
      {0xA24, 2, 3},           // MenuFlash
      {0x204, 2, 2},           // SPFont: ApFontID - 1
      {0x208, 1, 3},           // SPVolCtl
      {0x209, 1, 0x22},        // SPClikCaret
      {0x1F8, 1, 0xA8},        // SPValid
      {0x260, 1, 3},           // SdVolume
      {0x27F, 1, 3},           // SoundLevel
      {0x210, 2, 0xFFFF},      // BootDrive
      {0x214, 2, 0xFFFF},      // SFSaveDisk
      {0x398, 4, 2},           // CurDirStore: Classic documents
      {0x3F6, 2, 94},          // FSFCBLen
      {0x156, 4, 1},           // RndSeed
      {0x102, 2, 72},          // ScrVRes
      {0x104, 2, 72},          // ScrHRes
      {0x21E, 1, 2},           // KbdType: Apple Extended
      {0x18E, 2, 16},          // KeyThresh
      {0x190, 2, 4},           // KeyRepThresh
      {0x938, 1, 0xFF},        // HiliteMode: no highlight pending
      {0x144, 2, 0xFFEF},      // SysEvtMask: everything but key-up
  };
  for (const auto& entry : kDefaults) {
    if (!low_valid(g, entry.address, entry.size)) continue;
    if (!low_memory_get(g, entry.address, entry.size))
      low_memory_set(g, entry.address, entry.value, entry.size);
  }
  // HiliteRGB: the classic light blue-grey selection colour.
  if (low_valid(g, 0xDA0, 6) && !r32(g, 0xDA0) && !r16(g, 0xDA4)) {
    w16(g, 0xDA0, 0xCCCC);
    w16(g, 0xDA2, 0xCCCC);
    w16(g, 0xDA4, 0xFFFF);
  }
  if (low_valid(g, 0x2E0, 16) && !r8(g, 0x2E0)) write_pascal(g, 0x2E0, "Finder", 15);
  if (low_valid(g, 0xAD8, 20) && !r8(g, 0xAD8)) write_pascal(g, 0xAD8, "System", 19);
}

void seed_once(Globals* g) {
  static std::once_flag once;
  std::call_once(once, [g] { seed(g); });
}

uint32_t sign(uint32_t value, unsigned size) {
  if (size == 1) return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(value)));
  if (size == 2) return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(value)));
  return value;
}

void get(Globals* g, State* s, uint32_t address, unsigned size, bool is_signed) {
  seed_once(g);
  const uint32_t value = low_memory_get(g, address, size);
  s->r3 = is_signed ? sign(value, size) : value;
}

void set(Globals* g, State* s, uint32_t address, unsigned size) {
  seed_once(g);
  low_memory_set(g, address, s->r3, size);
}

// Copies between guest memory and a low-memory global, for the accessors
// that take a pointer (patterns, rects, queue headers, scratch).
void copy_out(Globals* g, uint32_t address, uint32_t destination, unsigned size) {
  seed_once(g);
  if (low_valid(g, address, size) && valid(g, destination, size))
    std::memmove(ptr(g, destination), ptr(g, address), size);
}
void copy_in(Globals* g, uint32_t address, uint32_t source, unsigned size) {
  seed_once(g);
  if (low_valid(g, address, size) && valid(g, source, size))
    std::memmove(ptr(g, address), ptr(g, source), size);
}

void set_string(Globals* g, uint32_t address, uint32_t source, unsigned capacity) {
  seed_once(g);
  if (!low_valid(g, address, capacity + 1)) return;
  write_pascal(g, address, source ? pstring(g, source) : std::string(), capacity);
}
}  // namespace

namespace classix_tb {
uint32_t low_memory_get(Globals* g, uint32_t address, unsigned size) {
  if (!low_valid(g, address, size)) return 0;
  return size == 1 ? r8(g, address) : size == 2 ? r16(g, address) : r32(g, address);
}

void low_memory_set(Globals* g, uint32_t address, uint32_t value, unsigned size) {
  if (!low_valid(g, address, size)) return;
  if (size == 1) w8(g, address, static_cast<uint8_t>(value));
  else if (size == 2) w16(g, address, static_cast<uint16_t>(value));
  else w32(g, address, value);
}
}  // namespace classix_tb

// Called when the application starts: CurApName and the boot-time defaults.
void classix_low_memory_initialize(InterfaceLib::Globals* g, const std::string& application) {
  seed_once(g);
  const auto slash = application.find_last_of('/');
  std::string name = application.substr(slash == std::string::npos ? 0 : slash + 1);
  if (name.size() > 4 && name.compare(name.size() - 4, 4, ".app") == 0) name.resize(name.size() - 4);
  std::replace(name.begin(), name.end(), ':', '/');
  if (low_valid(g, 0x910, 32)) write_pascal(g, 0x910, name, 31);
}

// Plain values: (name, address, size, signed).
#define CLASSIX_LM_VALUE(name, address, size, is_signed)                          \
  CLASSIX_TOOLBOX(LMGet##name) { get(globals, state, address, size, is_signed); } \
  CLASSIX_TOOLBOX(LMSet##name) { set(globals, state, address, size); }

CLASSIX_LM_VALUE(ABusDCE, 0x2DC, 4, false)
CLASSIX_LM_VALUE(ABusGlobals, 0x2D8, 4, false)
CLASSIX_LM_VALUE(ACount, 0xA9A, 2, true)
CLASSIX_LM_VALUE(ANumber, 0xA98, 2, true)
CLASSIX_LM_VALUE(ATalkHk2, 0xB18, 4, false)
CLASSIX_LM_VALUE(ApFontID, 0x984, 2, true)
CLASSIX_LM_VALUE(AppParmHandle, 0xAEC, 4, false)
CLASSIX_LM_VALUE(ApplLimit, 0x130, 4, false)
CLASSIX_LM_VALUE(AtMenuBottom, 0xA0C, 2, true)
CLASSIX_LM_VALUE(AuxWinHead, 0xCD0, 4, false)
CLASSIX_LM_VALUE(BootDrive, 0x210, 2, true)
CLASSIX_LM_VALUE(BufPtr, 0x10C, 4, false)
CLASSIX_LM_VALUE(BufTgDate, 0x304, 4, false)
CLASSIX_LM_VALUE(BufTgFBkNum, 0x302, 2, true)
CLASSIX_LM_VALUE(BufTgFFlg, 0x300, 2, true)
CLASSIX_LM_VALUE(BufTgFNum, 0x2FC, 4, false)
CLASSIX_LM_VALUE(CPUFlag, 0x12F, 1, false)
CLASSIX_LM_VALUE(CrsrBusy, 0x8CD, 1, false)
CLASSIX_LM_VALUE(CrsrThresh, 0x8EC, 2, true)
CLASSIX_LM_VALUE(CurApRefNum, 0x900, 2, true)
CLASSIX_LM_VALUE(CurDirStore, 0x398, 4, false)
CLASSIX_LM_VALUE(CurJTOffset, 0x934, 2, true)
CLASSIX_LM_VALUE(CurPageOption, 0x936, 2, true)
CLASSIX_LM_VALUE(CurPitch, 0x280, 2, true)
CLASSIX_LM_VALUE(CurStackBase, 0x908, 4, false)
CLASSIX_LM_VALUE(CurrentA5, 0x904, 4, false)
CLASSIX_LM_VALUE(DABeeper, 0xA9C, 4, false)
CLASSIX_LM_VALUE(DSAlertTab, 0x2BA, 4, false)
CLASSIX_LM_VALUE(DSErrCode, 0xAF0, 2, true)
CLASSIX_LM_VALUE(DefVCBPtr, 0x352, 4, false)
CLASSIX_LM_VALUE(DefltStack, 0x322, 4, false)
CLASSIX_LM_VALUE(DeskCPat, 0xCD8, 4, false)
CLASSIX_LM_VALUE(DeskHook, 0xA6C, 4, false)
CLASSIX_LM_VALUE(DiskFormatingHFSDefaults, 0x39E, 4, false)
CLASSIX_LM_VALUE(DlgFont, 0xAFA, 2, true)
CLASSIX_LM_VALUE(DragHook, 0x9F6, 4, false)
CLASSIX_LM_VALUE(FCBSPtr, 0x34E, 4, false)
CLASSIX_LM_VALUE(FSFCBLen, 0x3F6, 2, true)
CLASSIX_LM_VALUE(FScaleDisable, 0xA63, 1, false)
CLASSIX_LM_VALUE(GNEFilter, 0x29A, 4, false)
CLASSIX_LM_VALUE(GZMoveHnd, 0x330, 4, false)
CLASSIX_LM_VALUE(GZRootHnd, 0x328, 4, false)
CLASSIX_LM_VALUE(GhostWindow, 0xA84, 4, false)
CLASSIX_LM_VALUE(HWCfgFlags, 0xB22, 2, true)
CLASSIX_LM_VALUE(HeapEnd, 0x114, 4, false)
CLASSIX_LM_VALUE(HighHeapMark, 0xBAE, 4, false)
CLASSIX_LM_VALUE(IntlSpec, 0xBA0, 4, false)
CLASSIX_LM_VALUE(JDTInstall, 0xD9C, 4, false)
CLASSIX_LM_VALUE(JFetch, 0x8F4, 4, false)
CLASSIX_LM_VALUE(JIODone, 0x8FC, 4, false)
CLASSIX_LM_VALUE(JStash, 0x8F8, 4, false)
CLASSIX_LM_VALUE(JVBLTask, 0xD28, 4, false)
CLASSIX_LM_VALUE(JournalRef, 0x8E8, 2, true)
CLASSIX_LM_VALUE(KeyTime, 0x186, 4, false)
CLASSIX_LM_VALUE(Lo3Bytes, 0x31A, 4, false)
CLASSIX_LM_VALUE(MBTicks, 0x16E, 4, false)
CLASSIX_LM_VALUE(MBarEnable, 0xA20, 2, true)
CLASSIX_LM_VALUE(MBarHook, 0xA2C, 4, false)
CLASSIX_LM_VALUE(MMU32Bit, 0xCB2, 1, false)
CLASSIX_LM_VALUE(MemTop, 0x108, 4, false)
CLASSIX_LM_VALUE(MenuCInfo, 0xD50, 4, false)
CLASSIX_LM_VALUE(MenuDisable, 0xB54, 4, false)
CLASSIX_LM_VALUE(MenuFlash, 0xA24, 2, true)
CLASSIX_LM_VALUE(MenuHook, 0xA30, 4, false)
CLASSIX_LM_VALUE(MenuList, 0xA1C, 4, false)
CLASSIX_LM_VALUE(MinStack, 0x31E, 4, false)
CLASSIX_LM_VALUE(MinusOne, 0xA06, 4, false)
CLASSIX_LM_VALUE(MouseTemp, 0x828, 4, false)
CLASSIX_LM_VALUE(OldContent, 0x9EA, 4, false)
CLASSIX_LM_VALUE(OldStructure, 0x9E6, 4, false)
CLASSIX_LM_VALUE(OneOne, 0xA02, 4, false)
CLASSIX_LM_VALUE(PaintWhite, 0x9DC, 2, true)
CLASSIX_LM_VALUE(PortAInfo, 0x290, 1, false)
CLASSIX_LM_VALUE(PortBUse, 0x291, 1, false)
CLASSIX_LM_VALUE(PrintErr, 0x944, 2, true)
CLASSIX_LM_VALUE(RAMBase, 0x2B2, 4, false)
CLASSIX_LM_VALUE(ROM85, 0x28E, 2, true)
CLASSIX_LM_VALUE(ROMBase, 0x2AE, 4, false)
CLASSIX_LM_VALUE(ROMFont0, 0x980, 4, false)
CLASSIX_LM_VALUE(ROMMapHandle, 0xB06, 4, false)
CLASSIX_LM_VALUE(ROMMapInsert, 0xB9E, 1, false)
CLASSIX_LM_VALUE(RawMouseLocation, 0x82C, 4, false)
CLASSIX_LM_VALUE(ResErrProc, 0xAF2, 4, false)
CLASSIX_LM_VALUE(ResLoad, 0xA5E, 1, false)
CLASSIX_LM_VALUE(ResumeProc, 0xA8C, 4, false)
CLASSIX_LM_VALUE(RndSeed, 0x156, 4, false)
CLASSIX_LM_VALUE(SCCRd, 0x1D8, 4, false)
CLASSIX_LM_VALUE(SCCWr, 0x1DC, 4, false)
CLASSIX_LM_VALUE(SEvtEnb, 0x15C, 1, false)
CLASSIX_LM_VALUE(SFSaveDisk, 0x214, 2, true)
CLASSIX_LM_VALUE(SPATalkA, 0x1F9, 1, false)
CLASSIX_LM_VALUE(SPATalkB, 0x1FA, 1, false)
CLASSIX_LM_VALUE(SPAlarm, 0x200, 4, false)
CLASSIX_LM_VALUE(SPClikCaret, 0x209, 1, false)
CLASSIX_LM_VALUE(SPConfig, 0x1FB, 1, false)
CLASSIX_LM_VALUE(SPFont, 0x204, 2, true)
CLASSIX_LM_VALUE(SPKbd, 0x206, 1, false)
CLASSIX_LM_VALUE(SPMisc2, 0x20B, 1, false)
CLASSIX_LM_VALUE(SPPortA, 0x1FC, 2, true)
CLASSIX_LM_VALUE(SPPortB, 0x1FE, 2, true)
CLASSIX_LM_VALUE(SPPrint, 0x207, 1, false)
CLASSIX_LM_VALUE(SPValid, 0x1F8, 1, false)
CLASSIX_LM_VALUE(SPVolCtl, 0x208, 1, false)
CLASSIX_LM_VALUE(SaveUpdate, 0x9DA, 2, true)
CLASSIX_LM_VALUE(SaveVisRgn, 0x9F2, 4, false)
CLASSIX_LM_VALUE(ScrDmpEnb, 0x2F8, 1, false)
CLASSIX_LM_VALUE(ScrapCount, 0x968, 2, true)
CLASSIX_LM_VALUE(ScrapHandle, 0x964, 4, false)
CLASSIX_LM_VALUE(ScrapName, 0x96C, 4, false)
CLASSIX_LM_VALUE(ScrapSize, 0x960, 4, false)
CLASSIX_LM_VALUE(ScrapState, 0x96A, 2, true)
CLASSIX_LM_VALUE(SdVolume, 0x260, 1, false)
CLASSIX_LM_VALUE(SoundBase, 0x266, 4, false)
CLASSIX_LM_VALUE(SoundLevel, 0x27F, 1, false)
CLASSIX_LM_VALUE(SoundPtr, 0x262, 4, false)
CLASSIX_LM_VALUE(StackLowPoint, 0x110, 4, false)
CLASSIX_LM_VALUE(SynListHandle, 0xD32, 4, false)
CLASSIX_LM_VALUE(SysEvtMask, 0x144, 2, true)
CLASSIX_LM_VALUE(SysFontFam, 0xBA6, 2, true)
CLASSIX_LM_VALUE(SysFontSize, 0xBA8, 2, true)
CLASSIX_LM_VALUE(SysMap, 0xA58, 2, true)
CLASSIX_LM_VALUE(SysMapHndl, 0xA54, 4, false)
CLASSIX_LM_VALUE(TEDoText, 0xA70, 4, false)
CLASSIX_LM_VALUE(TERecal, 0xA74, 4, false)
CLASSIX_LM_VALUE(TEScrpHandle, 0xAB4, 4, false)
CLASSIX_LM_VALUE(TEScrpLength, 0xAB0, 2, false)
CLASSIX_LM_VALUE(TESysJust, 0xBAC, 2, true)
CLASSIX_LM_VALUE(TimeDBRA, 0xD00, 2, true)
CLASSIX_LM_VALUE(TimeSCCDB, 0xD02, 2, true)
CLASSIX_LM_VALUE(TimeSCSIDB, 0xB24, 2, true)
CLASSIX_LM_VALUE(TmpResLoad, 0xB9F, 1, false)
CLASSIX_LM_VALUE(ToExtFS, 0x3F2, 4, false)
CLASSIX_LM_VALUE(TopMapHndl, 0xA50, 4, false)
CLASSIX_LM_VALUE(TopMenuItem, 0xA0A, 2, true)
CLASSIX_LM_VALUE(UTableBase, 0x11C, 4, false)
CLASSIX_LM_VALUE(UnitTableEntryCount, 0x1D2, 2, true)
CLASSIX_LM_VALUE(VIA, 0x1D4, 4, false)
CLASSIX_LM_VALUE(WMgrPort, 0x9DE, 4, false)
CLASSIX_LM_VALUE(KbdLast, 0x218, 1, false)
CLASSIX_LM_VALUE(KbdType, 0x21E, 1, false)
CLASSIX_LM_VALUE(KeyRepThresh, 0x190, 2, true)
CLASSIX_LM_VALUE(KeyThresh, 0x18E, 2, true)
CLASSIX_LM_VALUE(TheMenu, 0xA26, 2, true)
CLASSIX_LM_VALUE(WordRedraw, 0xBA5, 1, false)
CLASSIX_LM_VALUE(CursorNew, 0x8CE, 1, false)
CLASSIX_LM_VALUE(FractEnable, 0xBF4, 1, false)
CLASSIX_LM_VALUE(HiliteMode, 0x938, 1, false)
CLASSIX_LM_VALUE(LastFOND, 0xBC2, 4, false)
CLASSIX_LM_VALUE(LastSPExtra, 0xB4C, 4, true)
CLASSIX_LM_VALUE(QDColors, 0x8B0, 4, false)
CLASSIX_LM_VALUE(ScrHRes, 0x104, 2, true)
CLASSIX_LM_VALUE(ScrVRes, 0x102, 2, true)
CLASSIX_LM_VALUE(WidthListHand, 0x8E4, 4, false)
CLASSIX_LM_VALUE(WidthPtr, 0xB10, 4, false)
CLASSIX_LM_VALUE(WidthTabHandle, 0xB2A, 4, false)
#undef CLASSIX_LM_VALUE

// Globals whose owner keeps the live value: the getter asks the owner, the
// setter stores to low memory for code that reads it directly.
#define CLASSIX_LM_LIVE(name, address, size, function)                       \
  CLASSIX_TOOLBOX(LMGet##name) {                                             \
    seed_once(globals);                                                      \
    state->r3 = call(function, globals, state);                              \
  }                                                                          \
  CLASSIX_TOOLBOX(LMSet##name) { set(globals, state, address, size); }

CLASSIX_LM_LIVE(ApplZone, 0x2AA, 4, InterfaceLib_ApplicationZone)
CLASSIX_LM_LIVE(SysZone, 0x2A6, 4, InterfaceLib_SystemZone)
CLASSIX_LM_LIVE(TheZone, 0x118, 4, InterfaceLib_GetZone)
CLASSIX_LM_LIVE(DoubleTime, 0x2F0, 4, InterfaceLib_GetDblTime)
CLASSIX_LM_LIVE(CaretTime, 0x2F4, 4, InterfaceLib_GetCaretTime)
CLASSIX_LM_LIVE(WindowList, 0x9D6, 4, InterfaceLib_FrontWindow)
CLASSIX_LM_LIVE(MainDevice, 0x8A4, 4, InterfaceLib_GetMainDevice)
CLASSIX_LM_LIVE(DeviceList, 0x8A8, 4, InterfaceLib_GetDeviceList)
CLASSIX_LM_LIVE(TheGDevice, 0xCC8, 4, InterfaceLib_GetGDevice)
#undef CLASSIX_LM_LIVE

CLASSIX_TOOLBOX(LMGetMemErr) { state->r3 = sign(call(InterfaceLib_MemError, globals, state), 2); }
CLASSIX_TOOLBOX(LMSetMemErr) { set(globals, state, 0x220, 2); }
CLASSIX_TOOLBOX(LMGetResErr) { state->r3 = sign(call(InterfaceLib_ResError, globals, state), 2); }
CLASSIX_TOOLBOX(LMSetResErr) { set(globals, state, 0xA60, 2); }
CLASSIX_TOOLBOX(LMGetCurMap) { state->r3 = sign(call(InterfaceLib_CurResFile, globals, state), 2); }
CLASSIX_TOOLBOX(LMSetCurMap) {
  set(globals, state, 0xA5A, 2);
  call(InterfaceLib_UseResFile, globals, state, {state->r3});
}

// The mouse in global coordinates.
CLASSIX_TOOLBOX(LMGetMouseLocation) {
  Scratch point(globals, 4);
  call(InterfaceLib_GetMouse, globals, state, {point.address()});
  call(InterfaceLib_LocalToGlobal, globals, state, {point.address()});
  state->r3 = r32(globals, point.address());
}
CLASSIX_TOOLBOX(LMSetMouseLocation) { set(globals, state, 0x830, 4); }
// MBState: 0 while the button is down, 0x80 when it is up.
CLASSIX_TOOLBOX(LMGetMouseButtonState) {
  state->r3 = (call(InterfaceLib_Button, globals, state) & 0xFF) ? 0 : 0x80;
}
CLASSIX_TOOLBOX(LMSetMouseButtonState) { set(globals, state, 0x172, 1); }

// The main screen's pixels: the main device's PixMap baseAddr.
CLASSIX_TOOLBOX(LMGetScrnBase) {
  const uint32_t device = deref(globals, call(InterfaceLib_GetMainDevice, globals, state));
  const uint32_t pixmap = device && valid(globals, device + 22, 4) ?
      deref(globals, r32(globals, device + 22)) : 0;
  state->r3 = pixmap && valid(globals, pixmap, 4) ? r32(globals, pixmap) :
      low_memory_get(globals, 0x824, 4);
}
CLASSIX_TOOLBOX(LMSetScrnBase) { set(globals, state, 0x824, 4); }

CLASSIX_TOOLBOX(LMSetTicks) { set(globals, state, 0x16A, 4); }
CLASSIX_TOOLBOX(LMSetTime) { set(globals, state, 0x20C, 4); }
CLASSIX_TOOLBOX(LMSetGrayRgn) { set(globals, state, 0x9EE, 4); }

// Globals returned by address; the setter copies into them.
#define CLASSIX_LM_BLOCK(name, address, size)                                  \
  CLASSIX_TOOLBOX(LMGet##name) { seed_once(globals); state->r3 = address; }    \
  CLASSIX_TOOLBOX(LMSet##name) { copy_in(globals, address, state->r3, size); }

CLASSIX_LM_BLOCK(ApplScratch, 0xA78, 12)
CLASSIX_LM_BLOCK(Scratch20, 0x1E4, 20)
CLASSIX_LM_BLOCK(ToolScratch, 0x9CE, 8)
CLASSIX_LM_BLOCK(EventQueue, 0x14A, 10)
CLASSIX_LM_BLOCK(VBLQueue, 0x160, 10)
CLASSIX_LM_BLOCK(DrvQHdr, 0x308, 10)
CLASSIX_LM_BLOCK(VCBQHdr, 0x356, 10)
CLASSIX_LM_BLOCK(DTQueue, 0xD92, 10)
CLASSIX_LM_BLOCK(ExtStsDT, 0x2BE, 16)
CLASSIX_LM_BLOCK(Lvl2DT, 0x1B2, 32)
#undef CLASSIX_LM_BLOCK
CLASSIX_TOOLBOX(LMGetFSQHdr) { seed_once(globals); state->r3 = 0x360; }

// Pascal strings stored in place.
#define CLASSIX_LM_STRING(name, address, capacity)                                     \
  CLASSIX_TOOLBOX(LMGet##name) { seed_once(globals); state->r3 = address; }            \
  CLASSIX_TOOLBOX(LMSet##name) { set_string(globals, address, state->r3, capacity); }

CLASSIX_LM_STRING(CurApName, 0x910, 31)
CLASSIX_LM_STRING(FinderName, 0x2E0, 15)
CLASSIX_LM_STRING(SysResName, 0xAD8, 19)
#undef CLASSIX_LM_STRING

// Globals copied through a pointer argument.
#define CLASSIX_LM_COPY(name, address, size)                                     \
  CLASSIX_TOOLBOX(LMGet##name) { copy_out(globals, address, state->r3, size); } \
  CLASSIX_TOOLBOX(LMSet##name) { copy_in(globals, address, state->r3, size); }

CLASSIX_LM_COPY(DeskPattern, 0xA3C, 8)
CLASSIX_LM_COPY(DragPattern, 0xA34, 8)
CLASSIX_LM_COPY(DSAlertRect, 0x3F8, 8)
CLASSIX_LM_COPY(HiliteRGB, 0xDA0, 6)
CLASSIX_LM_COPY(TheCursor, 0x844, 68)
#undef CLASSIX_LM_COPY

// DAStrings: the four ParamText handles.
CLASSIX_TOOLBOX(LMGetDAStrings) {
  const uint32_t which = state->r3 & 0xFFFF;
  state->r3 = which < 4 ? low_memory_get(globals, 0xAA0 + which * 4, 4) : 0;
}
CLASSIX_TOOLBOX(LMSetDAStrings) {
  const uint32_t which = state->r4 & 0xFFFF;
  if (which < 4) low_memory_set(globals, 0xAA0 + which * 4, state->r3, 4);
}
