#include "ClassixEventQueue.h"

#include <list>

struct Event {
	unsigned code;
	uint32_t window;
};

static void flush(std::list<unsigned>& events, uint16_t discard, uint16_t stop)
{
	ClassixFlushEvents(events, discard, stop, [](unsigned event) { return event; });
}

int main()
{
	std::list<unsigned> events{6, 1, 8, 3, 7, 15, 23, 2};
	flush(events, 0xffff, 0);
	if (events != std::list<unsigned>{6, 8, 15, 23})
		return 1;

	events = {1, 6, 3, 8, 2, 4};
	flush(events, 0xffff, (1u << 6) | (1u << 8) | (1u << 2));
	if (events != std::list<unsigned>{6, 8, 2, 4})
		return 2;

	events = {3, 1, 5, 2, 7};
	flush(events, (1u << 1) | (1u << 5), 1u << 5);
	if (events != std::list<unsigned>{3, 5, 2, 7})
		return 3;

	std::list<Event> queued{{6, 1}, {6, 2}, {1, 0}};
	auto code = [](const Event& event) { return event.code; };
	auto window = [](const Event& event) { return event.window; };
	auto eligible = [](const Event&) { return true; };
	ClassixDequeueEvent(queued, 0xffff, code, eligible);
	if (queued.size() != 3 || queued.front().window != 2)
		return 4;
	ClassixDequeueEvent(queued, 0xffff, code, eligible);
	if (queued.front().code != 1)
		return 5;
	ClassixDequeueEvent(queued, 0xffff, code, eligible);
	if (queued.size() != 2 || queued.front().window != 1)
		return 6;
	ClassixDequeueEvent(queued, 1u << 1, code, eligible);
	if (queued.size() != 2 || queued.front().window != 1)
		return 7;
	ClassixClearWindowUpdates(queued, 1, code, window);
	if (queued.size() != 1 || queued.front().window != 2)
		return 8;
	queued.push_back({6, 1});
	ClassixClearWindowUpdates(queued, 2, code, window);
	if (queued.size() != 1 || queued.front().window != 1)
		return 9;
	queued.push_back({1, 0});
	auto visible = [](const Event& event) { return event.window != 1; };
	ClassixDequeueEvent(queued, 0xffff, code, visible);
	if (queued.size() != 1 || queued.front().window != 1)
		return 10;
	for (int i = 0; i != 3; ++i)
		ClassixDequeueEvent(queued, 0xffff, code, eligible);
	if (queued.size() != 1 || queued.front().window != 1)
		return 11;
	ClassixClearWindowUpdates(queued, 1, code, window);
	if (!queued.empty())
		return 12;
	return 0;
}
