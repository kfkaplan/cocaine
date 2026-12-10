#pragma once

#include <memory>

namespace InterfaceLib { struct Globals; struct Rect; struct Pattern; }
namespace PPCVM { struct MachineState; }

void classix_copy_bits(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_copy_mask(InterfaceLib::Globals*, PPCVM::MachineState*);

// Where a drawing call's pixels can land, so only that part of a guest-owned
// bitmap is converted and written back.
enum class ClassixDrawingArea { RectInR3, PolygonInR3, TextAtPen };

class ClassixPortDrawing {
 public:
  explicit ClassixPortDrawing(InterfaceLib::Globals*);
  ClassixPortDrawing(InterfaceLib::Globals*, PPCVM::MachineState*, bool relative);
  ClassixPortDrawing(InterfaceLib::Globals*, PPCVM::MachineState*, ClassixDrawingArea);
  ~ClassixPortDrawing() noexcept(false);
  void paintPatternXor(const InterfaceLib::Rect&, const InterfaceLib::Pattern&,
                       void (*color_to_index)(InterfaceLib::Globals*, PPCVM::MachineState*));
  ClassixPortDrawing(const ClassixPortDrawing&) = delete;
  ClassixPortDrawing& operator=(const ClassixPortDrawing&) = delete;

 private:
  struct Impl;
  InterfaceLib::Globals* globals_ = nullptr;
  void init(InterfaceLib::Globals*, const InterfaceLib::Rect*);
  std::unique_ptr<Impl> impl;
};

