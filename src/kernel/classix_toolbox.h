#pragma once

#include <cstdint>
#include <initializer_list>
#include <string>

namespace InterfaceLib {
struct Globals;
}
namespace PPCVM {
struct MachineState;
}

// Every InterfaceLib export that Classix left as a stub is routed here by
// cmake/ClassixToolbox.cmake. Implementations register themselves by name
// with CLASSIX_TOOLBOX; anything still unregistered answers as a Mac without
// that manager would (unimpErr, or nil/false/0 for calls returning values).
using ClassixToolboxHandler = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);

bool classix_toolbox_register(const char* name, ClassixToolboxHandler handler);
ClassixToolboxHandler classix_toolbox_handler(const char* function);
void classix_toolbox_unavailable(InterfaceLib::Globals*, PPCVM::MachineState*,
                                 const char* function);
bool classix_toolbox_returns_value(const char* name);

#define CLASSIX_TOOLBOX(name)                                                        \
  static void classix_toolbox_##name(InterfaceLib::Globals*, PPCVM::MachineState*); \
  [[maybe_unused]] static const bool classix_toolbox_registered_##name =            \
      classix_toolbox_register(#name, classix_toolbox_##name);                       \
  static void classix_toolbox_##name([[maybe_unused]] InterfaceLib::Globals* globals, \
                                     [[maybe_unused]] PPCVM::MachineState* state)

// Calls a guest procedure (a transition vector or routine descriptor) through
// Mixed Mode with up to six arguments and returns its r3.
uint32_t classix_toolbox_call_guest(InterfaceLib::Globals*, PPCVM::MachineState*,
                                    uint32_t procedure, uint32_t proc_info,
                                    std::initializer_list<uint32_t> arguments);

// A native transition vector for a registered or InterfaceLib function, so
// tables the guest calls through (SetStdProcs, trap addresses) reach it.
uint32_t classix_toolbox_vector(InterfaceLib::Globals*, const char* name);

// Answers Gestalt for selectors installed with NewGestalt/ReplaceGestalt;
// returns false for the built-in table.
bool classix_toolbox_gestalt(InterfaceLib::Globals*, PPCVM::MachineState*);

// Runs due Time Manager tasks, deferred tasks and notification responses;
// called from the VBL pump.
void classix_toolbox_service_timers(InterfaceLib::Globals*, PPCVM::MachineState*);
bool classix_toolbox_timers_pending(InterfaceLib::Globals*);

std::string classix_pascal_string(InterfaceLib::Globals*, uint32_t address);
void classix_write_pascal_string(InterfaceLib::Globals*, uint32_t address,
                                 const std::string& text, size_t capacity = 255);
std::string classix_c_string(InterfaceLib::Globals*, uint32_t address);
