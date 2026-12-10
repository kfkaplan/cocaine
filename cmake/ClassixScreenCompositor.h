#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

struct ClassixScreenRect {
	int left, top, right, bottom;
};

struct ClassixScreenPixels {
	uint8_t* data;
	int width, height;
	size_t stride;
};

struct ClassixScreenWindow {
	ClassixScreenRect frame;
	ClassixScreenRect content;
	ClassixScreenPixels pixels;
};

inline ClassixScreenRect ClassixScreenIntersection(
		ClassixScreenRect a, ClassixScreenRect b)
{
	return {std::max(a.left, b.left), std::max(a.top, b.top),
		std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
}

inline bool ClassixScreenEmpty(ClassixScreenRect rect)
{
	return rect.right <= rect.left || rect.bottom <= rect.top;
}

inline bool ClassixScreenValidPixels(ClassixScreenPixels pixels)
{
	return pixels.data && pixels.width > 0 && pixels.height > 0 &&
		pixels.stride >= static_cast<size_t>(pixels.width) * 4;
}

inline void ClassixScreenSubtract(std::vector<ClassixScreenRect>& regions,
		ClassixScreenRect obstruction)
{
	std::vector<ClassixScreenRect> remaining;
	for (const auto rect : regions) {
		const auto overlap = ClassixScreenIntersection(rect, obstruction);
		if (ClassixScreenEmpty(overlap)) {
			remaining.push_back(rect);
			continue;
		}
		const ClassixScreenRect pieces[] = {
			{rect.left, rect.top, rect.right, overlap.top},
			{rect.left, overlap.bottom, rect.right, rect.bottom},
			{rect.left, overlap.top, overlap.left, overlap.bottom},
			{overlap.right, overlap.top, rect.right, overlap.bottom},
		};
		for (const auto piece : pieces)
			if (!ClassixScreenEmpty(piece))
				remaining.push_back(piece);
	}
	regions.swap(remaining);
}

// Windows are ordered front to back. Pixel buffers use top-to-bottom rows.
inline bool ClassixCompositeScreen(ClassixScreenPixels screen,
		const std::vector<ClassixScreenWindow>& windows,
		ClassixScreenRect dirty, bool screenToWindows)
{
	if (!ClassixScreenValidPixels(screen))
		return false;
	dirty = ClassixScreenIntersection(dirty, {0, 0, screen.width, screen.height});
	if (ClassixScreenEmpty(dirty))
		return true;
	for (size_t i = 0; i < windows.size(); ++i) {
		const auto& window = windows[i];
		if (!window.pixels.data)
			continue;
		if (!ClassixScreenValidPixels(window.pixels) ||
			window.content.right - window.content.left != window.pixels.width ||
			window.content.bottom - window.content.top != window.pixels.height)
			return false;
		const auto intersection = ClassixScreenIntersection(dirty, window.content);
		if (ClassixScreenEmpty(intersection))
			continue;
		std::vector<ClassixScreenRect> visible{intersection};
		for (size_t front = 0; front < i && !visible.empty(); ++front)
			ClassixScreenSubtract(visible, windows[front].frame);
		for (const auto rect : visible) {
			for (int y = rect.top; y < rect.bottom; ++y) {
				uint8_t* screenRow = screen.data + static_cast<size_t>(y) *
					screen.stride + static_cast<size_t>(rect.left) * 4;
				uint8_t* windowRow = window.pixels.data +
					static_cast<size_t>(y - window.content.top) * window.pixels.stride +
					static_cast<size_t>(rect.left - window.content.left) * 4;
				const size_t bytes = static_cast<size_t>(rect.right - rect.left) * 4;
				if (screenToWindows)
					std::memcpy(windowRow, screenRow, bytes);
				else
					std::memcpy(screenRow, windowRow, bytes);
			}
		}
	}
	return true;
}
