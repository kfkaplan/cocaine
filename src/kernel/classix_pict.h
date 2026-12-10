#pragma once

#include <CoreGraphics/CoreGraphics.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "kernel/classix_indexed_screen.h"

struct ClassixDecodedPICT {
  CGImageRef image = nullptr;
  size_t width = 0;
  size_t height = 0;
  std::vector<uint8_t> indices;
  std::array<uint32_t, 256> colors{};
};

struct ClassixPaletteSurfaceUpdate {
  uint32_t portAddress;
  CGRect dirtyRect;
  size_t pixelCount;
};

ClassixDecodedPICT ClassixDecodePICT(const void* data, size_t length);
void ClassixRemapPictPalette(
    ClassixDecodedPICT& picture, const std::array<uint32_t, 256>& colors,
    const std::array<bool, 256>& present);

size_t ClassixTrackPictPalettePixels(
    CGContextRef context, uint32_t portAddress, CGRect destination,
    const ClassixDecodedPICT& picture);
size_t ClassixCopyPictPalettePixels(
    CGContextRef source, uint32_t sourcePortAddress,
    CGContextRef destination, uint32_t destinationPortAddress,
    CGRect clip, CGRect imageDestination);
size_t ClassixApplyPictPalettePixels(
    int16_t destinationIndex, const uint32_t* colors, size_t count,
    std::vector<ClassixPaletteSurfaceUpdate>* updates = nullptr);
void ClassixForgetPictPalettePixels(CGContextRef context);
bool ClassixGetPictPalettePixels(CGContextRef context,
                                 std::array<uint32_t, 256>& colors,
                                 std::vector<uint16_t>& indices);
// Copies the palette hints of the surface rectangle [left, right) x [top,
// bottom), clamped to the surface, row by row; outside pixels get 0xffff.
bool ClassixGetPictPaletteRect(CGContextRef context,
                               std::array<uint32_t, 256>& colors,
                               std::vector<uint16_t>& indices,
                               int left, int top, int right, int bottom);
void ClassixSetPictPalettePixels(CGContextRef context,
                                 const std::vector<ClassixIndexedChange>& changes);

size_t ClassixApplyPaletteToIndexedPixels(
    uint8_t* pixels, size_t width, size_t height, size_t bytesPerRow,
    uint16_t* indices, std::array<uint32_t, 256>& currentColors,
    int16_t destinationIndex, const uint32_t* newColors, size_t count,
    CGRect* changedBounds = nullptr);

extern "C" CGImageRef ClassixCreateImageFromPICT(const void* data, size_t length);
