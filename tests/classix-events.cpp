#include "kernel/classix_events.h"

#include <cstdint>
#include <deque>

struct EventCode {
	uint16_t value;
	uint16_t Get() const { return value; }
};

struct Event {
	EventCode what;
	uint32_t message;
};

int main()
{
	uint32_t timeout = 99;
	int dequeues = 0;
	auto no_event = [&](uint32_t ticks) {
		timeout = ticks;
		return Event{{0}, 0};
	};
	auto dequeue = [&] { ++dequeues; };
	const Event empty = classix_get_next_event(no_event, dequeue);
	if (timeout != 0 || empty.what.Get() != 0 || dequeues != 0)
		return 1;

	auto update = [&](uint32_t ticks) {
		timeout = ticks;
		return Event{{6}, 0x1234};
	};
	const Event found = classix_get_next_event(update, dequeue);
	if (timeout != 0 || found.what.Get() != 6 ||
			found.message != 0x1234 || dequeues != 1)
		return 2;

	classix_poll_event(no_event, dequeue, 12);
	if (timeout != 12 || dequeues != 1)
		return 3;
	classix_poll_event(update, dequeue, 8);
	if (timeout != 8 || dequeues != 2)
		return 4;

	std::deque<Event> queue;
	auto null_then_arrival = [&](uint32_t) {
		queue.push_back({{6}, 0x5678});
		return Event{{0}, 0};
	};
	auto remove_first = [&] { queue.pop_front(); };
	classix_get_next_event(null_then_arrival, remove_first);
	if (queue.size() != 1 || queue.front().message != 0x5678)
		return 5;
	return 0;
}
