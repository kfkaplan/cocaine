#include "kernel/classix_window_invalidation.h"

static bool equal(ClassixInvalidRect a, ClassixInvalidRect b)
{
	return a.left == b.left && a.top == b.top &&
		a.right == b.right && a.bottom == b.bottom;
}

int main()
{
	std::unordered_map<uint32_t, ClassixInvalidRegion> pending;
	const ClassixInvalidRect bounds{0, 0, 512, 320};
	if (classix_invalidate_window(pending, 1, bounds, {600, 0, 610, 10}) ||
		!pending.empty())
		return 1;
	if (!classix_invalidate_window(pending, 1, bounds, {-5, 20, 10, 40}) ||
		!equal(pending.at(1).bounds, {0, 20, 10, 40}))
		return 2;
	if (!classix_invalidate_window(pending, 1, bounds, {40, 10, 60, 60}) ||
		!equal(pending.at(1).bounds, {0, 10, 60, 60}) ||
		pending.at(1).rectangles.size() != 2)
		return 3;
	if (!classix_invalidate_window(pending, 2, bounds, {3, 4, 8, 10}) ||
		!equal(pending.at(2).bounds, {3, 4, 8, 10}))
		return 4;
	if (!classix_invalidate_window(pending, 1, bounds, {1, 21, 5, 25}) ||
		pending.at(1).rectangles.size() != 2 ||
		!classix_invalidate_window(pending, 1, bounds, {0, 0, 80, 80}) ||
		pending.at(1).rectangles.size() != 1)
		return 6;
	if (!equal(classix_window_update_bounds(pending, 1, true), {0, 0, 0, 0}) ||
		pending.count(1) != 0 ||
		!equal(classix_window_update_bounds(pending, 2, false), {3, 4, 8, 10}))
		return 7;
	if (!classix_invalidate_window(pending, 1, bounds, {7, 8, 16, 18}) ||
		!equal(classix_window_update_bounds(pending, 1, false), {7, 8, 16, 18}) ||
		!equal(classix_window_update_bounds(pending, 1, true), {0, 0, 0, 0}) ||
		!equal(classix_window_update_bounds(pending, 1, false), {0, 0, 0, 0}))
		return 5;
	return 0;
}
