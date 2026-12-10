#pragma once

// Shared by the classix_toolbox_*.cpp implementations: guest memory access
// and calls into other InterfaceLib functions.
#include "kernel/classix_toolbox.h"

#include "InterfaceLib.h"
#include "Prototypes.h"

#include <cstring>
#include <initializer_list>
#include <string>

namespace classix_tb {
using Globals = InterfaceLib::Globals;
using State = PPCVM::MachineState;
using Native = void (*)(Globals*, State*);

constexpr uint32_t kNoErr = 0;
constexpr uint32_t err(int16_t code) { return static_cast<uint32_t>(static_cast<int32_t>(code)); }
constexpr int16_t kParamErr = -50;
constexpr int16_t kMemFullErr = -108;
constexpr int16_t kNilHandleErr = -109;
constexpr int16_t kResNotFound = -192;
constexpr int16_t kUnimpErr = -4;

inline bool valid(Globals* g, uint32_t address, size_t size = 1) {
  return address && g->allocator.IsGuestMemoryAccessible(address, size);
}
inline uint8_t* ptr(Globals* g, uint32_t address) {
  return g->allocator.ToPointer<uint8_t>(address);
}
inline uint32_t addr(Globals* g, const void* pointer) { return g->allocator.ToIntPtr(pointer); }
inline uint8_t r8(Globals* g, uint32_t a) { return *ptr(g, a); }
inline uint16_t r16(Globals* g, uint32_t a) {
  const uint8_t* p = ptr(g, a);
  return static_cast<uint16_t>(p[0] << 8 | p[1]);
}
inline int16_t s16(Globals* g, uint32_t a) { return static_cast<int16_t>(r16(g, a)); }
inline uint32_t r32(Globals* g, uint32_t a) {
  const uint8_t* p = ptr(g, a);
  return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3];
}
inline void w8(Globals* g, uint32_t a, uint8_t v) { *ptr(g, a) = v; }
inline void w16(Globals* g, uint32_t a, uint16_t v) {
  uint8_t* p = ptr(g, a);
  p[0] = static_cast<uint8_t>(v >> 8);
  p[1] = static_cast<uint8_t>(v);
}
inline void w32(Globals* g, uint32_t a, uint32_t v) {
  uint8_t* p = ptr(g, a);
  p[0] = static_cast<uint8_t>(v >> 24);
  p[1] = static_cast<uint8_t>(v >> 16);
  p[2] = static_cast<uint8_t>(v >> 8);
  p[3] = static_cast<uint8_t>(v);
}
// Writes through an optional output pointer.
inline void out16(Globals* g, uint32_t a, uint16_t v) { if (a) w16(g, a, v); }
inline void out32(Globals* g, uint32_t a, uint32_t v) { if (a) w32(g, a, v); }

// Calls another InterfaceLib function with arguments in r3 onwards and
// returns its r3. The caller's state is copied so lr and r1 stay meaningful.
inline uint32_t call(Native function, Globals* g, State* state,
                     std::initializer_list<uint32_t> arguments = {}) {
  State call = *state;
  uint32_t* registers[] = {&call.r3, &call.r4, &call.r5, &call.r6, &call.r7,
                           &call.r8, &call.r9, &call.r10};
  size_t index = 0;
  for (uint32_t argument : arguments)
    if (index < 8) *registers[index++] = argument;
  function(g, &call);
  return call.r3;
}

// A guest block freed on scope exit, for arguments passed by address.
class Scratch {
 public:
  Scratch(Globals* g, size_t size) : g_(g) {
    data_ = g->allocator.Allocate("Classix toolbox scratch", size ? size : 1);
    std::memset(data_, 0, size ? size : 1);
    address_ = g->allocator.ToIntPtr(data_);
  }
  ~Scratch() { g_->allocator.Deallocate(data_); }
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
  uint32_t address() const { return address_; }
  uint8_t* data() const { return data_; }

 private:
  Globals* g_;
  uint8_t* data_;
  uint32_t address_;
};

struct QRect {
  int16_t top = 0, left = 0, bottom = 0, right = 0;
  bool empty() const { return bottom <= top || right <= left; }
};
inline QRect read_rect(Globals* g, uint32_t a) {
  return {s16(g, a), s16(g, a + 2), s16(g, a + 4), s16(g, a + 6)};
}
inline void write_rect(Globals* g, uint32_t a, const QRect& r) {
  w16(g, a, static_cast<uint16_t>(r.top));
  w16(g, a + 2, static_cast<uint16_t>(r.left));
  w16(g, a + 4, static_cast<uint16_t>(r.bottom));
  w16(g, a + 6, static_cast<uint16_t>(r.right));
}

// A Point passed by value arrives as one word: v in the high half.
inline int16_t point_v(uint32_t word) { return static_cast<int16_t>(word >> 16); }
inline int16_t point_h(uint32_t word) { return static_cast<int16_t>(word); }
inline uint32_t make_point(int v, int h) {
  return static_cast<uint32_t>(static_cast<uint16_t>(v)) << 16 | static_cast<uint16_t>(h);
}

// Handles: the master pointer, the size, a new (optionally cleared) handle.
inline uint32_t deref(Globals* g, uint32_t handle) { return valid(g, handle, 4) ? r32(g, handle) : 0; }
uint32_t handle_size(Globals* g, State* state, uint32_t handle);
uint32_t new_handle(Globals* g, State* state, uint32_t size, bool clear = true);
uint32_t new_ptr(Globals* g, State* state, uint32_t size, bool clear = true);
// Sets a handle's size, relocating it if needed; returns a Memory Manager error.
int16_t set_handle_size(Globals* g, State* state, uint32_t handle, uint32_t size);
uint32_t handle_from_bytes(Globals* g, State* state, const void* bytes, uint32_t size);

std::string pstring(Globals* g, uint32_t address);
void write_pascal(Globals* g, uint32_t address, const std::string& text, size_t capacity = 255);
std::string c_string(Globals* g, uint32_t address);

// The current port and its pen.
InterfaceLib::UGrafPort& current_port(Globals* g);
uint32_t current_port_address(Globals* g);

uint32_t low_memory_get(Globals* g, uint32_t address, unsigned size);
void low_memory_set(Globals* g, uint32_t address, uint32_t value, unsigned size);
}  // namespace classix_tb
