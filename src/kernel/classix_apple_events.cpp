#include "kernel/classix_apple_events.h"

#include "InterfaceLib.h"

#include <cstdio>

namespace {
constexpr int32_t kParamErr = -50;
constexpr int32_t kHandlerNotFound = -1717;

uint64_t handler_key(uint32_t event_class, uint32_t event_id) {
  return (uint64_t(event_class) << 32) | event_id;
}

void write_u32(InterfaceLib::Globals& globals, uint32_t address, uint32_t value) {
  auto* bytes = globals.allocator.ToPointer<uint8_t>(address);
  bytes[0] = static_cast<uint8_t>(value >> 24);
  bytes[1] = static_cast<uint8_t>(value >> 16);
  bytes[2] = static_cast<uint8_t>(value >> 8);
  bytes[3] = static_cast<uint8_t>(value);
}
}

void classix_ae_install_handler(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  if (!state->r5) {
    state->r3 = kParamErr;
    return;
  }
  auto& table = globals->appleEventHandlers[(state->r7 & 0xff) != 0];
  table[handler_key(state->r3, state->r4)] = {state->r5, state->r6};
  if (!globals->appleEventsWarning) {
    std::fprintf(stderr, "cocaine: Classic Apple Event handlers can be registered, "
                         "but event delivery is not implemented\n");
    globals->appleEventsWarning = true;
  }
  state->r3 = 0;
}

void classix_ae_get_handler(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& table = globals->appleEventHandlers[(state->r7 & 0xff) != 0];
  const auto found = table.find(handler_key(state->r3, state->r4));
  if (found == table.end()) {
    state->r3 = kHandlerNotFound;
    return;
  }
  if (!globals->allocator.IsGuestMemoryAccessible(state->r5, 4) ||
      !globals->allocator.IsGuestMemoryAccessible(state->r6, 4)) {
    state->r3 = kParamErr;
    return;
  }
  write_u32(*globals, state->r5, found->second.handler);
  write_u32(*globals, state->r6, found->second.refcon);
  state->r3 = 0;
}

void classix_ae_remove_handler(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& table = globals->appleEventHandlers[(state->r6 & 0xff) != 0];
  const auto found = table.find(handler_key(state->r3, state->r4));
  if (found == table.end() || found->second.handler != state->r5) {
    state->r3 = kHandlerNotFound;
    return;
  }
  table.erase(found);
  state->r3 = 0;
}
