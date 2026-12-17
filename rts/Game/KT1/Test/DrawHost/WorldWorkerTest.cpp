/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/WorldWorker.h"

#include <chrono>

namespace {
struct TestLens {
	int side;
	bool operator()(const KT1::VisibilityFrame::Bounds& b) const { return b.x * side > 0; }
};
}

KT1_CASE("DRAWHOST-WORKER", "superseded worlds and two cameras use complete worker results, even across reset") {
	using Worker = KT1::WorldWorker<int, TestLens>;
	using namespace std::chrono;
	bool valid = true;
	for (int round = 0; round < 3; ++round) {
		Worker worker(4000);
		KT1::WorldViewer viewer{1, 0, 0, false, false, false, false};
		valid &= !worker.Acquire(viewer) && !worker.Ready();
		for (int tick = 1; tick <= 128; ++tick) {
			viewer.epoch = tick;
			auto& rows = worker.NewStep(viewer, tick).rows;
			for (int i = 0; i < 4000; ++i)
				rows.push_back({i, uint64_t(tick), i + tick, Worker::Channel::Sphere{float(i), 0, 0, 1}});
			worker.SendStep();
		}
		const auto deadline = steady_clock::now() + seconds(5);
		const Worker::Channel::Frame* frame = nullptr;
		while (!(frame = worker.Acquire(viewer)) && steady_clock::now() < deadline) std::this_thread::yield();
		valid &= frame && frame->Step() == 128;
		for (uint32_t draw = 1; draw <= 2; ++draw) {
			auto& v = worker.NewDraw(viewer, 128, draw, {draw == 1 ? -1 : 1});
			valid &= frame && frame->Cull(viewer, [](auto) { return true; }, [&](KT1::WorldUnit u) {
				int n = 0;
				valid &= frame->Read(viewer, u, n) && n == u.id + 128;
				v.Add(u.id, u.id == 0, true, float(u.id) - 1999.5f, 0, 0, 1);
			});
			worker.SendDraw();
			const Worker::Result* ready = nullptr;
			do {
				ready = worker.Ready();
				if (ready && ready->draw == draw) break;
				std::this_thread::yield();
			} while (steady_clock::now() < deadline);
			valid &= ready && ready->viewer == viewer && ready->tick == 128 && ready->draw == draw
				&& !ready->ids.Test(0) && ready->ids.Count() == (draw == 1 ? 1999 : 2000)
				&& ready->ids.Test(draw == 1 ? 1 : 3999);
		}
		worker.NewStep(viewer, 129);
		worker.SendStep(); // shutdown with a final submission in flight
	}
	KT1_CHECK(valid);
}
