/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// One background CPU worker for detached display data. The engine thread owns
// submission and reads both results. No simulation object or GL handle crosses.
// Superseded work is replaceable. Each input and output has its own triple buffer.
#ifndef KT1_DRAWHOST_WORLDWORKER_H
#define KT1_DRAWHOST_WORLDWORKER_H

#include <condition_variable>
#include <mutex>
#include <thread>

#include "WorldChannel.h"
#include "IdBits.h"
#include "VisibilityFrame.h"

namespace KT1 {

template<typename Value, typename Lens>
class WorldWorker {
public:
	using Channel = WorldChannel<Value>;
	struct Row {
		int id;
		uint64_t generation;
		Value value;
		std::optional<typename Channel::Sphere> sphere;
	};
	struct Step {
		WorldViewer viewer;
		int tick;
		std::vector<Row> rows;
	};
	struct View {
		WorldViewer viewer;
		Lens lens;
		VisibilityFrame positions;
	};
	struct Result {
		WorldViewer viewer;
		Lens lens;
		int tick;
		uint32_t draw;
		IdBits ids;
	};

	explicit WorldWorker(int capacity) {
		steps.Reset([capacity](Step& s) { s.rows.reserve(capacity); });
		views.Reset([capacity](View& v) { v.positions.Init(capacity); });
		results.Reset([capacity](Result& r) { r.ids.Init(capacity); });
		world.Init(capacity);
		worker = std::thread([this] { Run(); });
	}

	~WorldWorker() {
		Signal(Stop);
		worker.join();
	}

	Step& NewStep(WorldViewer viewer, int tick) {
		auto& s = steps.Writing();
		s.viewer = viewer;
		s.tick = tick;
		s.rows.clear();
		return s;
	}
	void SendStep() { steps.Publish(); Signal(Pack); }
	const typename Channel::Frame* Acquire(WorldViewer viewer) { return world.Acquire(viewer); }

	VisibilityFrame& NewDraw(WorldViewer viewer, int tick, uint32_t draw, const Lens& lens) {
		auto& v = views.Writing();
		v.viewer = viewer;
		v.lens = lens;
		v.positions.Begin(draw, tick);
		return v.positions;
	}
	void SendDraw() { views.Publish(); Signal(Cull); }
	const Result* Ready() { return results.Acquire(); }

private:
	enum { Pack = 1, Cull = 2, Stop = 4 };
	void Signal(int bit) {
		{
			std::lock_guard lock(mutex);
			pending |= bit;
		}
		wake.notify_one();
	}

	void Run() {
		for (;;) {
			int work;
			{
				std::unique_lock lock(mutex);
				wake.wait(lock, [this] { return pending != 0; });
				work = pending;
				pending = 0;
			}
			if (work & Stop) return;
			if (work & Pack) {
				const auto& s = *steps.Acquire();
				world.Publish(s.viewer, s.tick, [&](auto add) {
					for (const auto& r: s.rows) add(r.id, r.generation, r.value, r.sphere);
				});
			}
			if (work & Cull) {
				const auto& v = *views.Acquire();
				auto& r = results.Writing();
				r.viewer = v.viewer;
				r.tick = v.positions.step;
				r.draw = v.positions.drawFrame;
				r.lens = v.lens;
				v.positions.Cull(r.draw, r.tick, v.lens, r.ids);
				results.Publish();
			}
		}
	}

	std::thread worker;
	std::mutex mutex;
	std::condition_variable wake;
	int pending = 0;
	LatestFrame<Step> steps;
	Channel world;
	LatestFrame<View> views;
	LatestFrame<Result> results;
};

} // namespace KT1
#endif
