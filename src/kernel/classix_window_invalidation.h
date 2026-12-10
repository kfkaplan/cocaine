#pragma once

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <vector>

struct ClassixInvalidRect {
	int16_t left, top, right, bottom;
};

struct ClassixInvalidRegion {
	ClassixInvalidRect bounds;
	std::vector<ClassixInvalidRect> rectangles;
};

inline ClassixInvalidRect classix_window_update_bounds(
		std::unordered_map<uint32_t, ClassixInvalidRegion>& pending,
		uint32_t window, bool begin)
{
	if (begin)
		pending.erase(window);
	const auto it = pending.find(window);
	return it == pending.end() ? ClassixInvalidRect{0, 0, 0, 0}
		: it->second.bounds;
}

inline bool classix_invalidate_window(
		std::unordered_map<uint32_t, ClassixInvalidRegion>& pending, uint32_t window,
		ClassixInvalidRect bounds, ClassixInvalidRect rect)
{
	rect.left = std::max(rect.left, bounds.left);
	rect.top = std::max(rect.top, bounds.top);
	rect.right = std::min(rect.right, bounds.right);
	rect.bottom = std::min(rect.bottom, bounds.bottom);
	if (rect.left >= rect.right || rect.top >= rect.bottom)
		return false;
	auto result = pending.try_emplace(window, ClassixInvalidRegion{rect, {}});
	auto& region = result.first->second;
	if (!result.second) {
		auto& old = region.bounds;
		old.left = std::min(old.left, rect.left);
		old.top = std::min(old.top, rect.top);
		old.right = std::max(old.right, rect.right);
		old.bottom = std::max(old.bottom, rect.bottom);
	}
	for (const auto& old : region.rectangles)
		if (old.left <= rect.left && old.top <= rect.top &&
				old.right >= rect.right && old.bottom >= rect.bottom)
			return true;
	region.rectangles.erase(std::remove_if(region.rectangles.begin(),
		region.rectangles.end(), [&](const ClassixInvalidRect& old) {
			return rect.left <= old.left && rect.top <= old.top &&
				rect.right >= old.right && rect.bottom >= old.bottom;
		}), region.rectangles.end());
	region.rectangles.push_back(rect);
	return true;
}
