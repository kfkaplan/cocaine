#pragma once

#include "Allocator.h"
#include "CommonDefinitions.h"

#include <cstddef>
#include <cstring>
#include <new>
#include <string>

#pragma pack(push, 2)
struct ClassixWindowRecord {
  InterfaceLib::UGrafPort port;
  Common::SInt16 windowKind;
  uint8_t visible;
  uint8_t hilited;
  uint8_t goAwayFlag;
  uint8_t spareFlag;
  Common::UInt32 strucRgn;
  Common::UInt32 contRgn;
  Common::UInt32 updateRgn;
  Common::UInt32 windowDefProc;
  Common::UInt32 dataHandle;
  Common::UInt32 titleHandle;
  Common::SInt16 titleWidth;
  Common::UInt32 controlList;
  Common::UInt32 nextWindow;
  Common::UInt32 windowPic;
  Common::UInt32 refCon;
};
#pragma pack(pop)

static_assert(sizeof(InterfaceLib::UGrafPort) == 108);
static_assert(offsetof(ClassixWindowRecord, strucRgn) == 114);
static_assert(offsetof(ClassixWindowRecord, contRgn) == 118);
static_assert(offsetof(ClassixWindowRecord, updateRgn) == 122);
static_assert(offsetof(ClassixWindowRecord, dataHandle) == 130);
static_assert(offsetof(ClassixWindowRecord, titleHandle) == 134);
static_assert(offsetof(ClassixWindowRecord, nextWindow) == 144);
static_assert(offsetof(ClassixWindowRecord, refCon) == 152);
static_assert(sizeof(ClassixWindowRecord) == 156);

inline InterfaceLib::UGrafPort* classix_allocate_window_record(
    Common::Allocator& allocator, const InterfaceLib::Rect& rect,
    const std::string& title, size_t extraRecordBytes = 0) {
  const size_t stateHandleOffset = sizeof(ClassixWindowRecord) + extraRecordBytes;
  const size_t stateDataOffset = stateHandleOffset + sizeof(Common::UInt32);
  const size_t allocationSize = stateDataOffset + 2 * sizeof(InterfaceLib::Rect);
  uint8_t* storage = allocator.Allocate("Window: \"" + title + "\"", allocationSize);
  std::memset(storage + sizeof(InterfaceLib::UGrafPort), 0,
              allocationSize - sizeof(InterfaceLib::UGrafPort));
  auto* port = new (storage) InterfaceLib::UGrafPort();
  std::memcpy(storage + stateDataOffset, &rect, sizeof(rect));
  std::memcpy(storage + stateDataOffset + sizeof(rect), &rect, sizeof(rect));
  Common::UInt32 stateDataAddress(allocator.ToIntPtr(storage + stateDataOffset));
  Common::UInt32 stateHandleAddress(allocator.ToIntPtr(storage + stateHandleOffset));
  std::memcpy(storage + stateHandleOffset, &stateDataAddress, sizeof(stateDataAddress));
  std::memcpy(storage + offsetof(ClassixWindowRecord, dataHandle),
              &stateHandleAddress, sizeof(stateHandleAddress));
  return port;
}
