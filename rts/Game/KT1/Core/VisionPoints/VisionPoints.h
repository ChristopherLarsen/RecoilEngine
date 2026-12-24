/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionPoints core (port leaves 12-060, 12-061; the point of 12-049..051): timed vision at a map point. No engine include.
//
// A point is an army's sight (and optionally omni) of one radius at x, z, gone at its end frame (no end: until removed).
// A unit whose def gives death vision leaves one where it dies.

#ifndef KT1_CORE_VISION_POINTS_H
#define KT1_CORE_VISION_POINTS_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Economy/TickPay.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::VisionPoints {

constexpr uint32_t SAVE_VERSION = 5;       // DESIGN: bump when what State::Save writes changes (5: a viewer's cost, rest and pending)
constexpr uint32_t OLD_SAVE_VERSION = 1;   // DESIGN: its viewers are another state machine's and start anew; no played unit had one
constexpr uint32_t STEADY_SAVE_VERSION = 2;   // DESIGN: its points all keep their radius
constexpr uint32_t LEFT_SAVE_VERSION = 4;     // DESIGN: the first that holds the sights still to be made
constexpr uint32_t TICK_SAVE_VERSION = 5;     // DESIGN: the first that counts a charge in ticks
constexpr int32_t FOREVER = -1;        // DESIGN: an end frame that never comes
constexpr int32_t NEVER = -1;          // DESIGN: a viewer waits for nothing

// the marker's def. It is sight, not a unit: no statistic and no score counts it (the original's vision markers are no units)
constexpr std::string_view MARKER = "spc_vision_point";

struct Config {
	float elmos_per_mu = 8.0f;   // DESIGN: as IntelCoverage (1 map unit = 1 map square)
	template<class S> void Describe(S& s) { s.Field("elmos_per_mu", elmos_per_mu); }
};

// PARITY:IN8c (units.nx2 XSA0101_Script.lua:15-25, lua.nx2 AirUnit.lua:174-243): the sight is left at the impact, so only by a
// finished aircraft that was shot down in the air: not by a landed, unfinished, stored, reclaimed or removed one.
constexpr bool LeavesSight(bool unfinished, bool stored, bool removed, bool inAir) { return !unfinished && !stored && !removed && inAir; }

// PARITY:MR1 (lua/sim/ScenarioUtilities.lua:538-583, 686-694): a second in, each army sees half the sight of every civilian
// unit round the place it then stands at, for ten seconds; five map units for a unit without sight.
constexpr float REVEAL_S = 10.0f, REVEAL_BLIND = 5.0f;
constexpr float RevealRadius(float vision) { return vision > 0 ? vision / 2 : REVEAL_BLIND; }

struct Point {
	int32_t unit = -1;      // the marker unit that carries the sight
	int32_t end = FOREVER;  // frame it goes
	float from = 0;         // map units: it shrinks from this radius until its end; 0: it keeps its radius
};

// PARITY:IN8b (units.nx2 XRB3301_script.lua:40-72): the sight a growing viewer leaves when it is killed. It lives 30 ticks and
// loses one map unit each tick, the first at once, until one is left.
constexpr int32_t SHRINK_TICKS = 30, TICKS_PER_S = 10;
inline float ShrunkRadius(float from, int32_t age, int32_t fps) {
	const int32_t tick = age * TICKS_PER_S / fps;
	return std::max(std::min(from, 1.0f), from - static_cast<float>(tick + 1));
}

// a remote viewer (12-049..051): a structure that pays a charge for each place it is told to look at, then upkeep while it looks.
// PARITY:IN8a (lua.nx2 lua/RemoteViewing.lua:76-201, lua/sim/Unit.lua:491-548)
// PARITY:IN8a lua RemoteViewing.lua:78: the charge is an economy event of 1 s, its price set when it starts
constexpr float CHARGE_S = 1.0f;
struct Times { int32_t check = 1, wait = 0; };   // steps: between two looks at the paid share, to come back
struct Viewer {
	bool charging = false;
	int32_t paid = 0;               // ticks of the running charge that were paid in full
	float cost = 0;                 // its energy; 0: not priced yet
	float rest = 0, pending = 0;    // of the running tick (Economy/TickPay.h)
	float x = 0, z = 0;             // the place the running charge is for
	bool placed = false;            // it has paid for a place: vx, vz
	float vx = 0, vz = 0;
	bool button = true;             // its sensor switch, as last seen
	bool sensing = true;            // the switch on and the army's store not run empty, as last seen
	bool drain = false;             // it asks for its upkeep
	bool show = false;              // its point stands at vx, vz
	int32_t backAt = NEVER;         // its sensors are back after a switch-off or an empty store
	int32_t retryAt = NEVER;        // it tries again after a shortage
	int32_t checkAt = NEVER;        // the next look at the paid share
	int32_t point = -1;             // its point's marker unit
	float px = 0, pz = 0;           // where that marker was put
	bool drawn = false;             // its upkeep stands in the economy

	// an order: during a charge it only changes the place, else a new charge starts, whatever is shown now
	void Order(float toX, float toZ) {
		x = toX; z = toZ;
		if (charging) return;
		charging = true;
		paid = 0;
		cost = rest = pending = 0;
	}
	// the running charge's price: the first one said stands
	void Price(float energy) { if (!(cost > 0)) cost = energy; }
	// what this step asks of the running charge, `fps` steps a second
	float Ask(float fps) {
		const float tick = Tick();
		const float want = Economy::PayAsk(rest, tick, pending, Economy::PayStep(tick, fps));
		pending += want;
		return want;
	}
	// the economy's answer to one ask, the oldest waiting. False: nothing was waiting
	bool Grant(int32_t f, float share, float fps, const Times& t) {
		if (!charging || !(pending > 0)) return false;
		const float want = Economy::PayWant(pending, Economy::PayStep(Tick(), fps));
		if (Economy::PayGrant(rest, Tick(), pending, want, share) && ++paid >= Economy::WholeTicks(CHARGE_S)) Complete(f, t);
		return true;
	}
	// a step of a charge that costs nothing: it takes its second all the same. `rest` counts the tick's steps
	void Free(int32_t f, float fps, const Times& t) {
		if (!charging || ++rest < fps / static_cast<float>(Economy::PAY_TICKS)) return;
		rest = 0;
		if (++paid >= Economy::WholeTicks(CHARGE_S)) Complete(f, t);
	}
	void Complete(int32_t f, const Times& t) {
		if (!charging) return;
		charging = false;
		placed = true;
		vx = x; vz = z;
		Reveal(f, t);
	}
	// before each step. on: its switch. stored: the army's store has not run empty. share: of its upkeep, last paid
	void Step(int32_t f, bool on, bool stored, float share, const Times& t) {
		if (on != button) { button = on; drain = on; }              // switched on it draws at once, and sees after the wait
		if (const bool now = on && stored; now != sensing) {
			sensing = now;
			show = show && now;
			backAt = now ? f + t.wait : NEVER;
		}
		if (backAt != NEVER && f >= backAt) { backAt = NEVER; Reveal(f, t); }
		if (retryAt != NEVER && f >= retryAt) { retryAt = NEVER; Reveal(f, t); }
		if (!show || f < checkAt) return;
		if (share < 1.0f) {                                          // half paid is not paid
			show = false;
			retryAt = f + t.wait;
		} else checkAt = f + t.check;
	}

private:
	float Tick() const { return cost / static_cast<float>(Economy::WholeTicks(CHARGE_S)); }
	void Reveal(int32_t f, const Times& t) {
		if (!placed) { drain = false; return; }
		if (!sensing || backAt != NEVER || retryAt != NEVER) return;
		drain = show = true;
		checkAt = f + t.check;
	}
};

// a viewer whose unit changed hands: as new, but what stands for it in the world stays known until it is taken away
inline Viewer Handed(const Viewer& was) {
	Viewer v;
	v.point = was.point;
	v.drawn = was.drawn;
	return v;
}

constexpr uint32_t VIEWER_BYTES = 67, STEPS_VIEWER_BYTES = 55, OLD_VIEWER_BYTES = 21;   // DESIGN: one saved viewer

// a sight a dead unit leaves, map units and seconds. Units die after the rule's step, so it is made at the next one: a save between
// the two holds it
struct Left { int32_t team = -1; float x = 0, z = 0, r = 0, s = 0; };
constexpr uint32_t LEFT_BYTES = 20;   // DESIGN: one saved one

struct State {
	std::map<int32_t, Point> points;    // by marker unit id; ordered: determinism
	std::map<int32_t, Viewer> viewers;  // by viewer unit id
	std::vector<Left> deaths;           // to be made at the next step
	std::vector<Left> shrinks;          // the same, of a growing viewer: r is the sight it had

	void Add(int32_t unit, int32_t frame, float seconds, int32_t fps) {
		points[unit] = {unit, seconds > 0 ? frame + std::max<int32_t>(1, static_cast<int32_t>(seconds * fps + 0.5f)) : FOREVER};
	}
	void AddShrinking(int32_t unit, int32_t frame, float from, int32_t fps) {
		points[unit] = {unit, frame + SHRINK_TICKS * fps / TICKS_PER_S, from};
	}
	// a shrinking point's radius at frame, map units
	static float RadiusAt(const Point& p, int32_t frame, int32_t fps) {
		return ShrunkRadius(p.from, frame - (p.end - SHRINK_TICKS * fps / TICKS_PER_S), fps);
	}
	// the markers whose time is up at frame, ascending; they leave the state
	std::vector<int32_t> Expire(int32_t frame) {
		std::vector<int32_t> out;
		for (auto it = points.begin(); it != points.end();) {
			if (it->second.end != FOREVER && frame >= it->second.end) { out.push_back(it->first); it = points.erase(it); }
			else ++it;
		}
		return out;
	}
	// every point's marker unit, ascending
	std::vector<int32_t> Markers() const {
		std::vector<int32_t> out;
		for (const auto& [id, p] : points) out.push_back(id);
		return out;
	}
	bool Remove(int32_t unit) { return points.erase(unit) != 0; }
	// External removals detach the viewer before the unit id can be reused. Its next step makes a new marker.
	bool Destroyed(int32_t unit) {
		if (!Remove(unit)) return false;
		for (auto& [id, v] : viewers)
			if (v.point == unit) v.point = -1;
		return true;
	}

	void Save(Registry::Writer& w) const {
		w.U32(static_cast<uint32_t>(points.size()));
		for (const auto& [id, p] : points) { w.I32(id); w.I32(p.end); w.F32(p.from); }
		w.U32(static_cast<uint32_t>(viewers.size()));
		for (const auto& [id, v] : viewers) {
			w.I32(id);
			w.Bool(v.charging); w.I32(v.paid); w.F32(v.x); w.F32(v.z);
			w.Bool(v.placed); w.F32(v.vx); w.F32(v.vz);
			w.Bool(v.button); w.Bool(v.sensing); w.Bool(v.drain); w.Bool(v.show);
			w.I32(v.backAt); w.I32(v.retryAt); w.I32(v.checkAt);
			w.I32(v.point); w.F32(v.px); w.F32(v.pz); w.Bool(v.drawn);
			w.F32(v.cost); w.F32(v.rest); w.F32(v.pending);
		}
		for (const std::vector<Left>* list : {&deaths, &shrinks}) {
			w.U32(static_cast<uint32_t>(list->size()));
			for (const Left& p : *list) { w.I32(p.team); w.F32(p.x); w.F32(p.z); w.F32(p.r); w.F32(p.s); }
		}
	}
	bool Load(Registry::Reader& r, uint32_t version = SAVE_VERSION) {
		points.clear();
		const uint32_t n = r.U32();
		const bool steady = version <= STEADY_SAVE_VERSION;
		if (!r.Ok() || !r.Fits(n, steady ? 8 : 12)) return false;   // DESIGN: one point's bytes
		for (uint32_t i = 0; i < n; ++i) {
			const int32_t id = r.I32(), end = r.I32();
			const float from = steady ? 0.0f : r.F32();
			if (!r.Ok() || points.count(id) != 0) return false;
			points[id] = {id, end, from};
		}
		viewers.clear();
		const uint32_t m = r.U32();
		const bool old = version == OLD_SAVE_VERSION;
		const bool steps = version < TICK_SAVE_VERSION;   // counted in steps: the charge starts over
		if (!r.Ok() || !r.Fits(m, old ? OLD_VIEWER_BYTES : steps ? STEPS_VIEWER_BYTES : VIEWER_BYTES)) return false;
		for (uint32_t i = 0; i < m; ++i) {
			const int32_t id = r.I32();
			Viewer v;
			if (old) {
				r.U8(); r.F32(); r.F32(); r.I32(); r.I32();
				if (!r.Ok()) return false;
				continue;
			}
			v.charging = r.Bool(); v.paid = r.I32(); v.x = r.F32(); v.z = r.F32();
			v.placed = r.Bool(); v.vx = r.F32(); v.vz = r.F32();
			v.button = r.Bool(); v.sensing = r.Bool(); v.drain = r.Bool(); v.show = r.Bool();
			v.backAt = r.I32(); v.retryAt = r.I32(); v.checkAt = r.I32();
			v.point = r.I32(); v.px = r.F32(); v.pz = r.F32(); v.drawn = r.Bool();
			if (steps) v.paid = 0;
			else { v.cost = r.F32(); v.rest = r.F32(); v.pending = r.F32(); }
			if (!r.Ok() || viewers.count(id) != 0) return false;
			viewers[id] = v;
		}
		for (std::vector<Left>* list : {&deaths, &shrinks}) {
			list->clear();
			if (version < LEFT_SAVE_VERSION) continue;
			const uint32_t k = r.U32();
			if (!r.Ok() || !r.Fits(k, LEFT_BYTES)) return false;
			list->resize(k);
			for (Left& p : *list) { p.team = r.I32(); p.x = r.F32(); p.z = r.F32(); p.r = r.F32(); p.s = r.F32(); }
		}
		return r.Ok();
	}
};

} // namespace KT1::Core::VisionPoints

#endif
