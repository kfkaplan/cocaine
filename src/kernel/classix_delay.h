#pragma once

#include <cstdint>

// Accumulate unsigned tick differences so crossing the 32-bit counter wrap,
// including waits of more than half its range, does not shorten the delay.
template<typename ReadTicks, typename Service, typename Yield>
uint32_t classix_delay_ticks(uint32_t requested, ReadTicks read_ticks,
                            Service service, Yield yield)
{
  uint32_t previous = read_ticks();
  uint64_t elapsed = 0;
  while (elapsed < requested) {
    service();
    const uint32_t current = read_ticks();
    elapsed += static_cast<uint32_t>(current - previous);
    previous = current;
    if (elapsed < requested) yield();
  }
  return previous;
}
