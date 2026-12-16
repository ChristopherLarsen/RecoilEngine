/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/IdBits.h"
#include "Game/KT1/Core/DrawHost/LatestFrame.h"
#include "Game/KT1/Core/DrawHost/VisibilityFrame.h"

#include <atomic>
#include <thread>

using namespace KT1;

KT1_CASE("DRAWHOST-EXCHANGE-DELAY", "a slow reader pins one frame, skips superseded frames and cannot see partial writes") {
	LatestFrame<VisibilityFrame> exchange;
	const auto init = [](auto& f) { f.Init(4); };
	exchange.Reset(init);
	KT1_CHECK(exchange.Acquire() == nullptr);
	exchange.Writing().Begin(1, 10);
	exchange.Writing().Add(1, false, true, 1, 2, 3, 4);
	KT1_CHECK(exchange.Acquire() == nullptr);
	exchange.Publish();
	const auto* first = exchange.Acquire();
	KT1_CHECK(first && first->units.size() == 1);
	KT1_CHECK(exchange.Acquire() == first);
	const auto allocations = Test::AllocationCount();
	for (int i = 2; i <= 100; ++i) {
		auto& next = exchange.Writing();
		next.Begin(i, 10);
		next.Add(2, false, true, float(i), 2, 3, 4);
		exchange.Publish();
	}
	KT1_CHECK(first->drawFrame == 1 && first->units.front().x == 1);
	const auto* last = exchange.Acquire();
	KT1_CHECK(last && last->drawFrame == 100 && last->units.front().x == 100);
	KT1_CHECK(Test::AllocationCount() == allocations);
	exchange.Reset(init);
	KT1_CHECK(exchange.Acquire() == nullptr);
}

KT1_CASE("DRAWHOST-EXCHANGE-LOS", "viewer changes, hidden units, death and id reuse cannot carry visibility forward") {
	VisibilityFrame f;
	f.Init(8);
	IdBits visible;
	visible.Init(8);
	const auto test = [](const auto& u) { return u.x + u.radius >= 0 && u.y == 2 && u.z == 3; };
	f.Begin(1, 20);
	f.Add(0, false, true, -4, 2, 3, 4);
	f.Add(1, true, true, 0, 2, 3, 4);
	f.Add(2, false, false, 0, 2, 3, 4);
	f.Add(3, false, true, -5, 2, 3, 4);
	KT1_CHECK(f.units.size() == 2);
	KT1_CHECK(f.Cull(1, 20, test, visible) && visible.Count() == 1 && visible.Test(0));
	KT1_CHECK(!f.Cull(2, 20, test, visible) && visible.Count() == 0);
	KT1_CHECK(!f.Cull(1, 21, test, visible) && visible.Count() == 0);
	f.Begin(2, 20);
	f.Add(0, false, false, -4, 2, 3, 4);
	f.Add(2, false, true, 0, 2, 3, 4);
	KT1_CHECK(f.Cull(2, 20, test, visible) && visible.Count() == 1 && visible.Test(2));
	f.Begin(3, 21);
	KT1_CHECK(f.Cull(3, 21, test, visible) && visible.Count() == 0);
	f.Begin(4, 22);
	f.Add(2, false, true, -10, 2, 3, 4);
	KT1_CHECK(f.Cull(4, 22, test, visible) && visible.Count() == 0);
}

KT1_CASE("DRAWHOST-EXCHANGE-THREADS", "two threads publish and cull complete, monotonic frames") {
	LatestFrame<VisibilityFrame> exchange;
	constexpr int endFrame = 10000;
	constexpr int count = 256;
	exchange.Reset([](auto& f) { f.Init(count); });
	std::atomic<bool> reading = false;
	std::thread writer([&] {
		for (int i = 1; i <= endFrame; ++i) {
			auto& next = exchange.Writing();
			next.Begin(i, i / 2);
			for (int id = 0; id < count; ++id)
				next.Add(id, false, true, float(i), float(id), 0, 1);
			exchange.Publish();
			if (i == 1) while (!reading.load()) std::this_thread::yield();
		}
	});
	bool valid = true;
	uint32_t last = 0;
	while (last < endFrame) {
		const auto* f = exchange.Acquire();
		if (f == nullptr) { std::this_thread::yield(); continue; }
		reading.store(true);
		valid &= f->drawFrame >= last && f->step == int(f->drawFrame / 2) && f->units.size() == count;
		last = f->drawFrame;
		int id = 0;
		for (const auto& u: f->units) {
			valid &= u.id == id && u.x == float(last) && u.y == float(id);
			++id;
		}
	}
	writer.join();
	KT1_CHECK(valid && last == endFrame);
}
