#include "kernel/classix_allocator.h"
#include "InterfaceLib.h"

#include <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  assert(argc == 2);
  void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  assert(library);
  using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
  using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
  using Unload = void (*)(InterfaceLib::Globals*);
  auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
  auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
  auto textbox = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TETextBox"));
  auto invertRect = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_InvertRect"));
  auto teNew = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TENew"));
  auto teSetText = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TESetText"));
  auto teUpdate = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TEUpdate"));
  auto teDispose = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TEDispose"));
  assert(load && unload && textbox && invertRect && teNew && teSetText && teUpdate && teDispose);
  GuestMemory memory;
  std::string error;
  assert(memory.init(true, error));
  ClassixGuestAllocator allocator(memory);
  OSEnvironment::NativeThreadManager threads;
  OSEnvironment::Managers managers(allocator, threads);
  auto* globals = load(&allocator, &managers);
  InterfaceLib::Rect portBounds{};
  portBounds.right = 160;
  portBounds.bottom = 100;
  auto& port = globals->grafPorts.AllocateColorGrafPort(portBounds);
  globals->grafPorts.SetCurrentPort(port);
  CGContextRef ctx = globals->grafPorts.ContextOfGrafPort(port);
  auto* box = static_cast<Common::Allocator&>(allocator).Allocate<InterfaceLib::Rect>("textbox rect");
  auto* text = static_cast<Common::Allocator&>(allocator).Allocate("textbox bytes", 128);
  *box = portBounds;
  box->left = 10; box->top = 10; box->right = 130; box->bottom = 90;
  const uint32_t boxAddress = allocator.ToIntPtr(box);
  const uint32_t textAddress = allocator.ToIntPtr(text);
  auto clear = [&] {
    CGContextSaveGState(ctx);
    CGContextResetClip(ctx);
    CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, 160, 100));
    CGContextRestoreGState(ctx);
  };
  auto call = [&](uint32_t addr, int32_t len, uint32_t rect, int16_t alignment) {
    PPCVM::MachineState state{};
    state.r3 = addr; state.r4 = static_cast<uint32_t>(len);
    state.r5 = rect; state.r6 = static_cast<uint16_t>(alignment);
    textbox(globals, &state);
  };
  auto image = [&] {
    CGContextFlush(ctx);
    auto* data = static_cast<const uint8_t*>(CGBitmapContextGetData(ctx));
    return std::vector<uint8_t>(data, data + CGBitmapContextGetBytesPerRow(ctx) * 100);
  };
  auto draw = [&](const char* bytes, size_t length, int alignment) {
    clear();
    std::memcpy(text, bytes, length);
    globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 160, 100)});
    call(textAddress, length, boxAddress, alignment);
    globals->grafPorts.EndUpdate(port);
    return image();
  };
  const size_t stride = CGBitmapContextGetBytesPerRow(ctx);
  auto extent = [&](const std::vector<uint8_t>& pixels) {
    int lo = 160, hi = -1;
    for (int y = 0; y < 100; ++y)
      for (int x = 0; x < 160; ++x)
        if (pixels[y * stride + 4 * x + 1] < 250) {
          lo = std::min(lo, x); hi = std::max(hi, x);
        }
    return std::pair<int, int>(lo, hi);
  };
  const auto left = draw("Hello", 5, -2);
  const auto center = draw("Hello", 5, 1);
  const auto right = draw("Hello", 5, -1);
  assert(left == draw("Hello", 5, 0));
  assert(extent(left).first < extent(center).first &&
         extent(center).first < extent(right).first);
  assert(extent(right).second < 130);

  box->right = 42;
  const auto wrapped = draw("Hello World", 11, -2);
  const auto explicitLines = draw("Hello \rWorld", 12, -2);
  assert(wrapped == explicitLines);
  clear();
  std::memcpy(text, "Hello World", 11);
  PPCVM::MachineState te{};
  te.r3 = boxAddress; te.r4 = boxAddress; teNew(globals, &te);
  const uint32_t handle = te.r3;
  te.r3 = textAddress; te.r4 = 11; te.r5 = handle; teSetText(globals, &te);
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 160, 100)});
  te.r3 = boxAddress; te.r4 = handle; teUpdate(globals, &te);
  globals->grafPorts.EndUpdate(port);
  assert(image() == wrapped);
  te.r3 = handle; teDispose(globals, &te);
  box->bottom = 25;
  const auto smallBox = draw("Hello World", 11, -2);
  assert(smallBox != wrapped);
  assert(extent(smallBox).second < 42);
  box->bottom = 90;
  box->right = 130;
  const char roman[] = {'A', static_cast<char>(0x8e), 'B', 'X'};
  const auto threeBytes = draw(roman, 3, -2);
  assert(threeBytes != draw(roman, 4, -2));

  CGContextSaveGState(ctx);
  CGContextSetRGBFillColor(ctx, 0, 1, 0, 1);
  CGContextFillRect(ctx, CGRectMake(0, 0, 160, 100));
  CGContextRestoreGState(ctx);
  std::memcpy(text, "Hello", 5);
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 160, 100)});
  call(textAddress, 5, boxAddress, -2);
  globals->grafPorts.EndUpdate(port);
  const auto colored = image();
  // TETextBox erases its box to the background colour, but nothing outside.
  const size_t background = 50 * stride + 100 * 4;
  assert(colored[background + 1] == 255 && colored[background + 2] == 255 &&
         colored[background + 3] == 255);
  const size_t outside = 95 * stride + 150 * 4;
  assert(colored[outside + 1] == 0 && colored[outside + 2] == 255 &&
         colored[outside + 3] == 0);

  CGContextSaveGState(ctx);
  CGContextSetRGBFillColor(ctx, 0, 0, 0, 1);
  CGContextFillRect(ctx, CGRectMake(0, 0, 160, 100));
  CGContextRestoreGState(ctx);
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 160, 100)});
  call(0, 0, boxAddress, 0);
  const auto emptyText = image();
  assert(emptyText[background + 1] == 255 && emptyText[background + 2] == 255 &&
         emptyText[background + 3] == 255);
  assert(emptyText[outside + 1] == 0 && emptyText[outside + 2] == 0 &&
         emptyText[outside + 3] == 0);
  PPCVM::MachineState invert{};
  invert.r3 = boxAddress;
  invertRect(globals, &invert);
  globals->grafPorts.EndUpdate(port);
  const auto inverted = image();
  assert(inverted[background + 1] == 0 && inverted[background + 2] == 0 &&
         inverted[background + 3] == 0);

  clear();
  const auto blank = image();
  box->right = 10;
  call(textAddress, 3, boxAddress, 0);
  assert(image() == blank);
  box->right = 130; box->bottom = 10;
  call(textAddress, 3, boxAddress, 0);
  assert(image() == blank);
  box->bottom = 90;
  auto rejects = [&](uint32_t addr, int32_t len, uint32_t rect) {
    try { call(addr, len, rect, 0); }
    catch (const std::invalid_argument&) { return true; }
    return false;
  };
  assert(rejects(0, 1, boxAddress) && rejects(textAddress, -1, boxAddress) &&
         rejects(textAddress, 32768, boxAddress) && rejects(textAddress, 1, 0) &&
         rejects(0, 0, 0));

  constexpr uint32_t page = 0x700000;
  assert(memory.map(page, GuestMemory::kPageSize, GuestMemory::kRead | GuestMemory::kWrite));
  const uint32_t tail = page + GuestMemory::kPageSize - 5;
  assert(memory.copy_out(tail, "Hello", 5));
  assert(memory.copy_out(page, box, sizeof(*box)));
  assert(memory.protect(page, GuestMemory::kPageSize, GuestMemory::kRead));
  clear();
  globals->grafPorts.BeginUpdate(port, {CGRectMake(0, 0, 160, 100)});
  call(tail, 5, page, -2);
  globals->grafPorts.EndUpdate(port);
  assert(image() == left);
  assert(rejects(tail, 6, page) && rejects(textAddress, 1, tail));
  memory.unmap(page, GuestMemory::kPageSize);

  globals->grafPorts.SetClipRect(port, CGRectMake(20, 0, 15, 100));
  CGContextSetTextPosition(ctx, 7, 9);
  const CGRect oldClip = CGContextGetClipBoundingBox(ctx);
  std::vector<uint8_t> oldPort(sizeof(port));
  std::memcpy(oldPort.data(), &port, sizeof(port));
  const auto clipped = draw("Hello World", 11, -2);
  assert(CGRectEqualToRect(oldClip, CGContextGetClipBoundingBox(ctx)));
  assert(CGPointEqualToPoint(CGContextGetTextPosition(ctx), CGPointMake(7, 9)));
  assert(std::memcmp(oldPort.data(), &port, sizeof(port)) == 0);
  const auto clipExtent = extent(clipped);
  assert(clipExtent.first >= 20 && clipExtent.second < 35 && clipExtent.second >= 20);
  globals->grafPorts.SetClipRect(port, CGRectMake(0, 0, 160, 100));

  globals->grafPorts.SetScreenPort(port);
  globals->grafPorts.DestroyGrafPort(port);
  allocator.Deallocate(&port);
  allocator.Deallocate(box);
  allocator.Deallocate(text);
  unload(globals);
  dlclose(library);
}
