#include "ClassixScreenCompositor.h"

#include <array>
#include <cstdio>

int main()
{
	std::array<uint32_t, 48> screen{};
	std::array<uint32_t, 16> back{};
	std::array<uint32_t, 9> front{};
	back.fill(0x11111111);
	front.fill(0x22222222);
	ClassixScreenPixels screenPixels{
		reinterpret_cast<uint8_t*>(screen.data()), 8, 6, 8 * 4};
	std::vector<ClassixScreenWindow> windows{
		{{3, 0, 7, 4}, {3, 1, 6, 4},
			{reinterpret_cast<uint8_t*>(front.data()), 3, 3, 3 * 4}},
		{{1, 1, 5, 5}, {1, 1, 5, 5},
			{reinterpret_cast<uint8_t*>(back.data()), 4, 4, 4 * 4}},
	};
	if (!ClassixCompositeScreen(screenPixels, windows, {0, 0, 8, 6}, false) ||
		screen[1 * 8 + 1] != 0x11111111 ||
		screen[1 * 8 + 3] != 0x22222222 ||
		screen[0 * 8 + 3] != 0)
		return 1;
	screen.fill(0x33333333);
	if (!ClassixCompositeScreen(screenPixels, windows, {2, 1, 5, 4}, true) ||
		back[0] != 0x11111111 || back[1] != 0x33333333 ||
		back[2] != 0x11111111 || front[0] != 0x33333333 ||
		front[2] != 0x22222222 || back[12] != 0x11111111)
		return 2;
	const auto unchanged = back;
	if (!ClassixCompositeScreen(screenPixels, windows, {-5, -5, 0, 0}, true) ||
		back != unchanged)
		return 3;
	windows[0].pixels.stride = 1;
	if (ClassixCompositeScreen(screenPixels, windows, {0, 0, 8, 6}, true)) {
		std::fprintf(stderr, "accepted an invalid window surface\n");
		return 4;
	}
	return 0;
}
