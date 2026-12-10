#pragma once

#include <cstdint>

enum class ClassixDialogTextAction : uint16_t { Select, Key, Read, Focus };

struct ClassixDialogTextResult {
  uint32_t handle = 0;
  uint16_t length = 0;
  uint16_t start = 0;
  uint16_t end = 0;
  uint8_t success = 0;
  char text[255]{};
};
