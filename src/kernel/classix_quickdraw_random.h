#pragma once

#include <cstdint>

inline int16_t classix_quickdraw_random(uint32_t& seed)
{
	if (seed & 0x80000000u)
		seed = (seed & 0x7fffffffu) + 1;
	seed = static_cast<uint32_t>((static_cast<uint64_t>(seed) * 16807u) %
		0x7fffffffu);
	const int32_t low = static_cast<int32_t>(seed & 0xffffu);
	return static_cast<int16_t>(low >= 0x8000 ? low - 0x10000 : low);
}
