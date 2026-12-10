#pragma once

#include <cstdint>
#include <utility>

template<typename Peek, typename Dequeue>
auto classix_poll_event(Peek&& peek, Dequeue&& dequeue, uint32_t timeout)
{
	auto event = std::forward<Peek>(peek)(timeout);
	if (event.what.Get() != 0)
		std::forward<Dequeue>(dequeue)();
	return event;
}

template<typename Peek, typename Dequeue>
auto classix_get_next_event(Peek&& peek, Dequeue&& dequeue)
{
	return classix_poll_event(std::forward<Peek>(peek),
		std::forward<Dequeue>(dequeue), 0);
}
