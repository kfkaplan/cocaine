#include "InterfaceLib.h"
#include "kernel/classic_region.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

bool valid_range(Common::Allocator& allocator, uint32_t address, size_t size) {
  const auto details = allocator.GetDetails(address);
  if (!details) return false;
  const size_t offset = allocator.GetAllocationOffset(address);
  return offset <= details->Size() && size <= details->Size() - offset &&
         allocator.IsGuestMemoryAccessible(address, size);
}

InterfaceLib::Rect shifted_rect(const InterfaceLib::Rect& rect, int dh, int dv) {
  const int top = rect.top.Get() + dv;
  const int left = rect.left.Get() + dh;
  const int bottom = rect.bottom.Get() + dv;
  const int right = rect.right.Get() + dh;
  for (int value : {top, left, bottom, right})
    if (value < INT16_MIN || value > INT16_MAX)
      throw std::overflow_error("SetOrigin would overflow port bounds");
  InterfaceLib::Rect result = rect;
  result.top = static_cast<int16_t>(top);
  result.left = static_cast<int16_t>(left);
  result.bottom = static_cast<int16_t>(bottom);
  result.right = static_cast<int16_t>(right);
  return result;
}

}  // namespace

void classix_set_origin(InterfaceLib::Globals* globals, int16_t h, int16_t v) {
  auto& allocator = globals->allocator;
  auto& port = globals->grafPorts.GetCurrentPort();
  auto& port_rect = port.IsColor() ? port.color.portRect : port.gray.portRect;
  const int dh = static_cast<int>(h) - port_rect.left.Get();
  const int dv = static_cast<int>(v) - port_rect.top.Get();
  if (dh == 0 && dv == 0) return;
  if (dh < INT16_MIN || dh > INT16_MAX || dv < INT16_MIN || dv > INT16_MAX)
    throw std::overflow_error("SetOrigin displacement is not representable");

  InterfaceLib::Rect* pixels = &port.gray.portBits.bounds;
  if (port.IsColor()) {
    const uint32_t handle = port.color.portPixMap.Get();
    if (!valid_range(allocator, handle, sizeof(Common::UInt32)))
      throw std::invalid_argument("SetOrigin requires a valid PixMap handle");
    const uint32_t address = allocator.ToPointer<Common::UInt32>(handle)->Get();
    const auto details = allocator.GetDetails(address);
    if (!details)
      throw std::invalid_argument("SetOrigin requires a valid PixMap");
    const size_t offset = (details->GetAllocationName() == "GWorld PixMap and pixels" ||
                           details->GetAllocationName() == "OpenCPort PixMap")
        ? offsetof(InterfaceLib::BitMap, bounds)
        : offsetof(InterfaceLib::PixMap, bounds);
    if (address > UINT32_MAX - offset ||
        !valid_range(allocator, address + offset, sizeof(InterfaceLib::Rect)))
      throw std::invalid_argument("SetOrigin requires writable PixMap bounds");
    pixels = allocator.ToPointer<InterfaceLib::Rect>(address + offset);
  }
  const InterfaceLib::Rect new_port = shifted_rect(port_rect, dh, dv);
  const InterfaceLib::Rect new_pixels = shifted_rect(*pixels, dh, dv);

  const auto pending = globals->windowInvalidations.find(allocator.ToIntPtr(&port));
  ClassixInvalidRegion shifted_pending;
  if (pending != globals->windowInvalidations.end()) {
    shifted_pending = pending->second;
    auto shift = [dh, dv](ClassixInvalidRect& rect) {
      for (int value : {rect.left + dh, rect.right + dh,
                        rect.top + dv, rect.bottom + dv})
        if (value < INT16_MIN || value > INT16_MAX)
          throw std::overflow_error("SetOrigin would overflow a window update region");
      rect.left += dh;
      rect.right += dh;
      rect.top += dv;
      rect.bottom += dv;
    };
    shift(shifted_pending.bounds);
    for (auto& rect : shifted_pending.rectangles) shift(rect);
  }

  const uint32_t visible_handle =
      port.IsColor() ? port.color.visRgn.Get() : port.gray.visRgn.Get();
  uint32_t visible_address = 0;
  std::vector<uint8_t> encoded;
  if (visible_handle) {
    if (!valid_range(allocator, visible_handle, sizeof(Common::UInt32)))
      throw std::invalid_argument("SetOrigin received an invalid visible region handle");
    visible_address = allocator.ToPointer<Common::UInt32>(visible_handle)->Get();
    if (!valid_range(allocator, visible_address, sizeof(InterfaceLib::MacRegion)))
      throw std::invalid_argument("SetOrigin received an invalid visible region");
    auto* region = allocator.ToPointer<InterfaceLib::MacRegion>(visible_address);
    const int size = region->rgnSize.Get();
    if (size < static_cast<int>(sizeof(InterfaceLib::MacRegion)) ||
        !valid_range(allocator, visible_address, static_cast<size_t>(size)))
      throw std::invalid_argument("SetOrigin received a truncated visible region");
    classic_region::Region decoded, shifted;
    std::string error;
    const auto* bytes = allocator.ToPointer<const uint8_t>(visible_address);
    if (!classic_region::decode({bytes, static_cast<size_t>(size)}, decoded, &error) ||
        !classic_region::offset(decoded, static_cast<int16_t>(dh),
                                static_cast<int16_t>(dv), shifted, &error) ||
        !classic_region::encode(shifted, encoded, &error))
      throw std::runtime_error("SetOrigin cannot offset visible region: " + error);
    if (!valid_range(allocator, visible_address, encoded.size()))
      throw std::length_error("SetOrigin visible region exceeds its allocation");
  }

  globals->grafPorts.OffsetOrigin(port, dh, dv);
  port_rect = new_port;
  *pixels = new_pixels;
  if (visible_address)
    std::memcpy(allocator.ToPointer<uint8_t>(visible_address), encoded.data(), encoded.size());
  if (pending != globals->windowInvalidations.end())
    pending->second = std::move(shifted_pending);
}
