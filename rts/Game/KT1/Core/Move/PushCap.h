/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the limit on a frame's collision push, engine-free and tested in Test/Pathing. Used by
// rts/Sim/MoveTypes/SupComPushCap.h, which adds the mod options. V is any vector with float x and z (float3 in the engine).

#ifndef KT1_CORE_MOVE_PUSH_CAP_H
#define KT1_CORE_MOVE_PUSH_CAP_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace KT1::Core::Move::PushCap {

// PARITY: a pushed unit's own movement and the push together are at most twice its top speed (community patched original: 0.2 of
// the speed per second in a tick of 0.1 s)
constexpr float TOTAL_FRACTION = 2.0f;

// step plus push is cut to `limit` in length, its direction kept. A push that cancels the unit's own step makes the sum smaller, so
// it is never cut (cut, a mover at full speed crept through an idle or enemy unit: pin-next10 PTH-002-B/D/E, PTH-004-F, MOV-018-F).
// A step longer than the limit is the unit's own: only the push is refused.
template <typename V>
inline void CapPush(V& push, const V& step, float limit) {
	if (push.x == 0.0f && push.z == 0.0f)
		return;
	const float stepLen = std::sqrt(step.x * step.x + step.z * step.z);
	const float most = std::max(limit, stepLen);
	const float x = step.x + push.x, z = step.z + push.z;
	const float len = std::sqrt(x * x + z * z);
	if (len <= most)
		return;
	push.x = x * (most / len) - step.x;
	push.z = z * (most / len) - step.z;
}

// A step refused by a structure (M20P in sim-10hz-sites.tsv). Speeds are a step's, times whole ticks of the original.
// PARITY: faf-re unit/CUnitMotion.cpp: in the refused tick the unit stays and its velocity turns back along that step, a hundredth
// of its top speed a second (:71, 2897-2915); each tick after it keeps 0.8 of the velocity (:69), loses at most a tick's braking
// and moves by the rest (:2779); it drives again once it is slower than a hundredth of the blueprint's top speed a second
// (ai/CAiSteeringImpl.cpp:1459). A hundredth of a second's way is a tenth of a tick's.
constexpr int TICKS_A_SECOND = 10;   // PARITY: the original's steps
constexpr float TICK_SHARE = 0.1f, TICK_KEEP = 0.8f;
constexpr float SLACK = 1e-4f;       // DESIGN: a push of just the limit is not under it, whatever the rounding of its direction

constexpr int TickSteps(int stepsPerSecond) { return stepsPerSecond > TICKS_A_SECOND ? stepsPerSecond / TICKS_A_SECOND : 1; }
// the pushed unit drives again
constexpr bool PushOver(float speed, float topSpeed) { return speed < topSpeed * (TICK_SHARE * (1.0f - SLACK)); }
// the speed left for this tick's push; brake: what a step's speed loses in a tick
constexpr float DampedPush(float speed, float brake) {
	const float kept = speed * TICK_KEEP;
	return kept > brake ? kept - brake : 0.0f;
}

// The push goes by whole ticks of the original at any rate. `step` counts from the refused one, 0: the unit stands to the end of
// that tick, then moves by the push in each step.
constexpr bool PushStands(int step, int stepsPerSecond) { return step < TickSteps(stepsPerSecond); }
// the push in this step: it changes in the first step of a tick. brake: the braking a step's speed takes in one step.
constexpr float PushSpeed(int step, float speed, float brake, int stepsPerSecond) {
	const int tick = TickSteps(stepsPerSecond);
	return (step >= tick && step % tick == 0) ? DampedPush(speed, brake * static_cast<float>(tick)) : speed;
}
// the last step of a tick: the unit may drive again in the next one
constexpr bool TickEnds(int step, int stepsPerSecond) { return (step + 1) % TickSteps(stepsPerSecond) == 0; }

// Two touching units push each other once a tick, and the push is the same velocity as above (M21P in sim-10hz-sites.tsv).
// PARITY: faf-re unit/CUnitMotion.cpp: a unit looks for contacts at the start of its own tick (:4341) unless it is being pushed
// (:2356-2358), and what it finds pushes both; the new velocity is the push and half of the whole old one, the unit's own step
// included (:1423-1504), within the limit; then the unit's tick damps it and moves by it, with no step of its own (:2779-2851).
// Units take their tick one after another, here in the order of their ids: a unit whose tick is over moves by the push in the next.
constexpr bool ScanStep(int frame, int stepsPerSecond) { return frame % TickSteps(stepsPerSecond) == 0; }

// The pushes of one scan add up to one: the velocity becomes push + keep x the old one, keep 1 being no push at all.
template <typename V>
inline void AddPush(V& push, float& keep, const V& more, float limit) {
	push.x = more.x + push.x * 0.5f;
	push.z = more.z + push.z * 0.5f;
	keep *= 0.5f;
	CapPush(push, V{}, limit);
}
template <typename V>
inline V Pushed(const V& push, float keep, const V& old, float limit) {
	V v{};
	v.x = push.x + old.x * keep;
	v.z = push.z + old.z * keep;
	CapPush(v, V{}, limit);
	return v;
}

// The push `target` takes if `scanner`, itself or the unit it touches (`other`: the second of the pair), is the one that looks.
// mate: the two carry out one order, so there is no push.
// PARITY: faf-re sim/Sim.cpp:26745-26750: such a contact ends the look, and what comes after it is not pushed.
// at: where the look meets `other` (MeetAt); left at its default the look goes by id.
struct Meet { int z = 0, x = 0, since = 0; };
template <typename V>
struct Found { int scanner, other, target; V push; bool mate = false; Meet at = {}; };

// The cells of the original's unit grid that a box covers, and the frame in which that last changed.
// PARITY: faf-re sim/COGrid.cpp:1615-1618: cells of 4 map units, from the box's start to its end rounded up, one at least
// (int(x0) >> 2 to (int(x1) + 3) >> 2). DESIGN: by the body box; the original's is the larger of it and the skirt (unit/core/Unit.cpp:14246-14263).
constexpr float CELL_MAP_UNITS = 4.0f;
struct GridCells {
#if defined(USING_CREG)
	CR_DECLARE_STRUCT(GridCells)   // engine builds only: bound in GroundMoveType.cpp
#endif
	short x0 = 0, z0 = 0, x1 = -1, z1 = -1;   // the last cell is inside; short: a move type has little room (MoveTypeStorage.h)
	int since = 0;
	// PARITY: COGrid.cpp UpdateRect: only a changed set of cells is entered anew, and then all of them
	void Enter(float minX, float minZ, float maxX, float maxZ, int frame) {   // in map units
		const auto first = [](float v) { return static_cast<int>(std::floor(std::floor(v) / CELL_MAP_UNITS)); };
		const auto last = [&first](float v, int from) { return std::max(from, first(std::floor(v) + CELL_MAP_UNITS - 1.0f) - 1); };
		const int ax = first(minX), az = first(minZ), bx = last(maxX, ax), bz = last(maxZ, az);
		if (ax == x0 && az == z0 && bx == x1 && bz == z1)
			return;
		x0 = static_cast<short>(ax), z0 = static_cast<short>(az), x1 = static_cast<short>(bx), z1 = static_cast<short>(bz), since = frame;
	}
};
// PARITY: COGrid.cpp GatherUnmarkedUnitsInRect: the look walks its cells row by row, z then x, both rising, and meets a unit in the
// first cell they share; in one cell the unit that entered last comes first (:594)
constexpr Meet MeetAt(const GridCells& scanner, const GridCells& other) {
	return {std::max<int>(scanner.z0, other.z0), std::max<int>(scanner.x0, other.x0), other.since};
}

// The units look one after another, by id, and a look pushes both units of every pair it finds. A unit pushed before its turn does not
// look. pushed(id): it is being pushed, by this scan too; take(id, after, push): after: its own tick was over.
// (The original's second unit also looks if the first one's push is refused it; the first has moved off by then, so not here.)
template <typename V, typename IsPushed, typename Take>
void TakeTurns(std::vector<Found<V>>& found, const IsPushed& pushed, const Take& take) {
	std::sort(found.begin(), found.end(), [](const Found<V>& a, const Found<V>& b) {
		if (a.scanner != b.scanner) return a.scanner < b.scanner;
		if (a.at.z != b.at.z) return a.at.z < b.at.z;
		if (a.at.x != b.at.x) return a.at.x < b.at.x;
		if (a.at.since != b.at.since) return a.at.since > b.at.since;
		// units take their tick by id, so of two that entered in one tick the higher id is the later
		if (a.other != b.other) return a.at.since > 0 ? a.other > b.other : a.other < b.other;
		return a.target < b.target;
	});
	std::vector<int> looked;   // rising ids
	for (std::size_t i = 0; i < found.size();) {
		const int scanner = found[i].scanner;
		const bool looks = !pushed(scanner);
		bool ended = false;
		for (; i < found.size() && found[i].scanner == scanner; ++i) {
			const Found<V>& f = found[i];
			ended = ended || f.mate;
			if (looks && !ended && !std::binary_search(looked.begin(), looked.end(), f.target))
				take(f.target, scanner > f.target, f.push);
		}
		if (looks) looked.push_back(scanner);
	}
}

} // namespace KT1::Core::Move::PushCap

#endif
