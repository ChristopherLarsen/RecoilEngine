/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// One completed world per acquisition. Status and camera bounds cannot advance
// independently. This is replaceable state only. Never enqueue input or events.
// The host must supply a fresh epoch on reset/load and every perspective change,
// and invalidate any held frame before applying that change on the draw thread.
#ifndef KT1_DRAWHOST_WORLDCHANNEL_H
#define KT1_DRAWHOST_WORLDCHANNEL_H

#include <cstdint>
#include <optional>
#include <vector>

#include "LatestFrame.h"
#include "StatusFrame.h"

namespace KT1 {

struct WorldViewer {
	uint64_t epoch;
	int team;
	int allyTeam;
	bool spectator;
	bool fullView;
	bool fullSelect;
	bool globalLos;
	bool operator==(const WorldViewer&) const = default;
};

struct WorldUnit {
	uint64_t epoch;
	int id;
	uint64_t incarnation;
};

// Value must be an owned, viewer-filtered sim value. The host attaches draw
// positions and GPU slots locally. A sphere is optional: a direct id query
// (radar, fake, hidden) need not be eligible for camera enumeration.
template<typename Value>
class WorldChannel {
public:
	struct Sphere { float x, y, z, radius; };

	class Frame {
		friend class WorldChannel;
		struct Record { int id; uint64_t incarnation; Value value; };
		struct Bound { WorldUnit unit; Sphere sphere; };

		void Init(int capacity) {
			records.Init(capacity);
			bounds.clear();
			if (capacity > 0) bounds.reserve(capacity);
			valid = false;
		}

		void Begin(WorldViewer v, int tick) {
			viewer = v;
			// This table belongs to the world, before there is a draw number.
			key = {0, tick, v.team, v.allyTeam, v.spectator, v.fullView, v.fullSelect, v.globalLos};
			records.Begin(key);
			bounds.clear();
			valid = v.epoch != 0;
		}

		bool Matches(WorldViewer v) const { return valid && viewer == v; }

		WorldViewer viewer{};
		StatusKey key{};
		StatusFrame<Record> records;
		std::vector<Bound> bounds;
		bool valid = false;

	public:
		int Step() const { return key.step; }

		bool Read(WorldViewer v, WorldUnit unit, Value& out) const {
			if (!Matches(v) || unit.epoch != v.epoch) return false;
			Record row{};
			if (!records.Read(key, unit.id, row) || row.incarnation != unit.incarnation) return false;
			out = row.value;
			return true;
		}

		// Run again with a different camera on the same immutable frame.
		template<typename InView, typename Visit>
		bool Cull(WorldViewer v, InView inView, Visit visit) const {
			if (!Matches(v)) return false;
			for (const auto& b: bounds) {
				if (inView(b.sphere)) visit(b.unit);
			}
			return true;
		}
	};

	// Quiescent setup only, after joining both sides.
	void Init(int capacity) {
		frames.Reset([capacity](Frame& f) { f.Init(capacity); });
	}

	// Producer only. The callback may call add only during this invocation.
	// A bad record publishes an invalidation instead of a partial or stale view.
	template<typename Fill>
	bool Publish(WorldViewer v, int tick, Fill fill) {
		Frame& f = frames.Writing();
		f.Begin(v, tick);
		fill([&f](int id, uint64_t incarnation, const Value& value, std::optional<Sphere> sphere) {
			if (!f.valid) return;
			if (!incarnation || !f.records.Add({id, incarnation, value})) {
				f.valid = false;
				return;
			}
			if (sphere) f.bounds.push_back({{f.viewer.epoch, id, incarnation}, *sphere});
		});
		const bool ok = f.valid;
		frames.Publish();
		return ok;
	}

	// Consumer only, once at draw start. The result expires at the next Acquire.
	const Frame* Acquire(WorldViewer v) {
		const Frame* f = frames.Acquire();
		return f && f->Matches(v) ? f : nullptr;
	}

private:
	LatestFrame<Frame> frames;
};

} // namespace KT1
#endif
