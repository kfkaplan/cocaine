#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }

struct ClassixPixPatResource {
  std::vector<uint8_t> pattern, map, pixels, table;
};

ClassixPixPatResource classix_decode_pixpat_resource(const uint8_t*, size_t);
void classix_get_pixpat(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_dispose_pixpat(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_pen_pixpat(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_back_pixpat(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_fill_c_rect(InterfaceLib::Globals*, PPCVM::MachineState*);
bool classix_paint_pixpat_rect(InterfaceLib::Globals*, uint32_t, uint32_t);
void classix_require_pixpat_shape_support(InterfaceLib::Globals*, bool);
