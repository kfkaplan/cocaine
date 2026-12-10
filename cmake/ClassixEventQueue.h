#pragma once

#include <cstdint>

template<typename Queue, typename EventCode>
void ClassixFlushEvents(Queue& events, uint16_t discardMask, uint16_t stopMask,
		EventCode eventCode)
{
	for (auto it = events.begin(); it != events.end();) {
		const uint16_t code = eventCode(*it);
		if (!((code >= 1 && code <= 5) || code == 7)) {
			++it;
			continue;
		}
		const uint16_t mask = static_cast<uint16_t>(1u << code);
		if (mask & stopMask)
			break;
		if (mask & discardMask)
			it = events.erase(it);
		else
			++it;
	}
}

template<typename Queue, typename EventCode, typename Eligible>
void ClassixDequeueEvent(Queue& events, uint16_t mask, EventCode eventCode,
		Eligible eligible)
{
	for (auto it = events.begin(); it != events.end(); ++it) {
		const uint16_t code = eventCode(*it);
		if (code >= 16 || !(mask & (1u << code)) || !eligible(*it))
			continue;
		if (code == 6)
			events.splice(events.end(), events, it);
		else
			events.erase(it);
		return;
	}
}

template<typename Queue, typename EventCode, typename WindowKey>
void ClassixClearWindowUpdates(Queue& events, uint32_t window,
		EventCode eventCode, WindowKey windowKey)
{
	events.remove_if([&](const typename Queue::value_type& event) {
		return eventCode(event) == 6 && windowKey(event) == window;
	});
}
