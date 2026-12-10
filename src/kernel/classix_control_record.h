#pragma once

#include "CommonDefinitions.h"

struct __attribute__((packed)) ClassixControlRecord {
  Common::UInt32 nextControl;
  Common::UInt32 owner;
  InterfaceLib::Rect bounds;
  uint8_t visible;
  int8_t hilite;
  Common::SInt16 value;
  Common::SInt16 minimum;
  Common::SInt16 maximum;
  Common::UInt32 definition;
  Common::UInt32 data;
  Common::UInt32 action;
  Common::SInt32 reference;
};
static_assert(sizeof(ClassixControlRecord) == 40);

namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }
ClassixControlRecord* classix_control_record(InterfaceLib::Globals*, uint32_t handle);
void classix_new_control(InterfaceLib::Globals*, PPCVM::MachineState*, uint32_t reference);
