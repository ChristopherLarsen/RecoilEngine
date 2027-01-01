/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: the placement rules with no engine calls (game-build gamedata/place_rules.lua; REQ BLD-001 v12,
// BLD-002 v2, BLD-004 v3, BLD-006 v3, BLD-009 v1, MAP-001 v4 R5; owner requests 2026-10-27 section P, DESIGN). The grid
// and deposit half is DepositCells.h. Positions in elmos. Rectangles as the engine gives them (float); spot search
// in double, as the Lua computes it. No engine include.
#ifndef KT1_PLACEMENT_RULES_H
#define KT1_PLACEMENT_RULES_H

#include "DepositCells.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace KT1::Core::Placement {

// BLD-006 v2 R5: a kind's placement half sizes from place_x, place_z (elmos); hasPlace false: its footprint
Half PlaceHalf(int xsize, int zsize, bool hasPlace, float placeX, float placeZ, int facing);

// PARITY (supersedes BLD-006 v3 R6 skirt overlap, owner 2026-12-18): skirts may not overlap; touching edges may
bool SiteClash(const Rect& newBlock, const Rect& newPlace, const Rect& oldBlock, const Rect& oldPlace);

// BLD-005 R1: a new order over an existing frame requires the same snapped cells.
bool SameBuildSite(int def, const Rect& site, int otherDef, const Rect& other);
// BLD-004 R4, BLD-005 B2: an order queued before the frame started may assist on a partial overlap. The overlap is the one that
// would refuse the site (SiteClash): a generator's footprint is one cell and its skirt two, so one cell over only the skirts meet
bool QueuedBuildAssist(int team, int def, const Rect& block, const Rect& place, int otherTeam, int otherDef, const Rect& otherBlock,
	const Rect& otherPlace, bool unfinished);
// Multiple adjacent frames may overlap an offset order. Prefer the closest
// centre, then unit id, independently of quad-field insertion order.
inline bool PreferAssist(float distanceSq, int id, float heldDistanceSq, int heldId) {
	return distanceSq < heldDistanceSq || (distanceSq == heldDistanceSq && id < heldId);
}
// A queued helper must aim at the frame's actual cells. Leave a native assist or a builder already at work alone.
bool RedirectQueuedBuild(int def, const Rect& block, const Rect& place, int frameDef, const Rect& frameBlock, const Rect& framePlace, int building);


// BLD-009 v1 R3, R4: the free width between two footprints along an axis (0 = x, 1 = z), and whether a path passes it
float FreeWidth(const Rect& a, const Rect& b, int axis);
bool Passes(float width, float pathWidth);

// ---------------------------------------------------------------- terrain (BLD-002)
struct Layers {
	bool land = false, seaFloor = false, water = false, sub = false;   // water: "water" or "water surface"
};

enum class Terrain : uint8_t { OK, WRONG_TERRAIN, TOO_STEEP };

// the sample points of a rectangle at `stride` elmos (place_rules Samples), x major
struct Point {
	float x = 0, z = 0;
};
void Samples(const Rect& rect, float stride, std::vector<Point>& out);

// heightAt(x, z): the terrain height. hasSub false: the kind has no min_sub_depth (the Lua's nil)
template<class HeightAt>
Terrain TestTerrain(const Layers& layers, HeightAt&& heightAt, const Rect& rect, float stride, float minSurfaceDepth,
	float variation, bool hasSub, float minSubDepth);
// BLD-002-LOOSE (owner 2027-01-01, a decided difference): a kind that levels its site may stand where the highest point of the ring `ring`
// (its edges, every `stride`) lies at most `variation` and LEVEL_EXTRA map units (`unit` elmos each) above the lowest. True: flat enough.
// The original measures from the lowest point rounded up to a whole unit (faf-re STIMap.cpp 3555 to 3590), so it allows from `variation` to
// one unit more, by where the plateau happens to lie between two whole heights; ours allows its best case everywhere and refuses nothing it takes
inline constexpr float LEVEL_EXTRA = 1.0f;   // DESIGN: map units
template<class HeightAt>
bool TestRing(HeightAt&& heightAt, const Rect& ring, float stride, float variation, float unit);
// The same for a kind that does not level: over every point of `area`, its edges included, highest minus lowest is at most
// `variation` (faf-re STIMap.cpp 3495 to 3527)
template<class HeightAt>
bool TestArea(HeightAt&& heightAt, const Rect& area, float stride, float variation);
// the lowest and the highest of the points TestRing and TestArea read
struct Heights { float lo = 0, hi = 0; };
template<class HeightAt>
Heights RingHeights(HeightAt&& heightAt, const Rect& ring, float stride);
template<class HeightAt>
Heights AreaHeights(HeightAt&& heightAt, const Rect& area, float stride);

// ---------------------------------------------------------------- units on a site (BLD-001 R5; P1, P3)
// PARITY:faf-re sim/Sim.cpp:27072, 27102, 27167, 26893-26925, CUnitMobileBuildTask.cpp:593, 611-629 (read by Windows): the builder's task
// asks the army's own ground units at rest on the site, idle or not, to step aside, at once and every 5 s. A moving one is never asked. Any
// ground unit left on the site, whose and in what state ever, holds the start, and the task gives up after about 55 s.
struct SiteUnit {
	int id = 0, team = 0;
	float x = 0, z = 0;
	Half half;
	float offX = 0, offZ = 0;   // from (x, z) to the middle of the map squares it holds: they, not its box, block a start (RR-13)
	bool airborne = false, idle = false, moving = false, carried = false, building = false;
	bool attacking = false;     // at rest in an attack that ends any other move now (AttackHolds): asking it does nothing
	bool builder = false;       // the site's own builder: it steps off before the work starts, with its order in front (BLD-005 v3 R7)
};
// An attack in range ends any other move of its unit while the gun loads, but rests for 10 ticks of 0.1 s after a shot: a step aside asked
// for in that time walks the unit off. PARITY:faf-re CUnitAttackTargetTask.cpp:1331-1334, 1372-1390 (read by Windows); the original's
// run 20261223-182556: a tank shooting from the site left it and kept its attack order. DESIGN: ours then walks the whole way
inline constexpr float ATTACK_REST_S = 1.0f;
inline bool AttackHolds(int sinceShot, int restFrames) { return sinceShot > restFrames; }
// a unit whose orders go on after the step aside: it steps off by a move ahead of them. That holds for one that guards the builder or has
// the same site in its queue as for any other; an idle unit and the builder get a bare move goal
inline bool KeepsOrders(const SiteUnit& u) { return !u.idle && !u.builder; }
// Marks the site's own builder (-1: none). Playtest 12-31, bug 3: only once the site is its front order (`itsTurn`). A site queued behind other
// work leaves it at that work: it walked off the half-built one at once. PARITY:faf-re CUnitMobileBuildTask.cpp: the task of an order, and
// with it the walk clear of the site, begins when the order does
void MarkBuilder(std::vector<SiteUnit>& units, int builder, bool itsTurn);

// indices into the units given, each list in id order
struct Blockers {
	std::vector<int> move, busy;   // own at rest, asked to step aside: idle, and with orders
	std::vector<int> others;       // another army's
	int own = 0;                   // own on the ground
	int ground = 0;
};
void SortBlockers(const Rect& site, int team, const std::vector<SiteUnit>& units, Blockers& out);

struct Planned {
	int id = 0;
	float x = 0, z = 0;
};

struct Spot {
	double x = 0, z = 0, dist = 0;   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
	int ring = 0, order = 0;
};
void Spots(const Rect& site, const SiteUnit& u, float cell, int rings, float gap, std::vector<Spot>& out);

struct PlanOptions {
	float cell = 16;
	int rings = 4;
	float gap = 8;
	int maxTests = 48;
};
// isFree(x, z, unit): the caller's test of the ground. move: indices into units, in order
template<class IsFree>
void Plan(const Rect& site, const std::vector<SiteUnit>& units, const std::vector<int>& move, const PlanOptions& o,
	IsFree&& isFree, std::vector<Planned>& plan, std::vector<int>& none);

// The original looks at up to 900 cells for a unit's spot (PARITY:faf-re Unit::PrepareMove): the search of a unit that the
// options above find no spot for
inline constexpr int WIDE_RINGS = 16;       // DESIGN: 900 tests reach about this far round a middling site
inline constexpr int WIDE_MAX_TESTS = 900;

// ---------------------------------------------------------------- units on a factory's pad (RR-13)
// A factory whose build spot is not free asks the units there to step aside: its own army's, idle and at rest, on the footprint
// of the unit to come or on the square whose blocking holds the start. Allies' units are never asked. It asks at once and again
// every 5 s while the spot is taken (PARITY:faf-re sim/Sim.cpp:27072, CFactoryBuildTask.cpp:402)
inline constexpr float STEP_ASIDE_S = 5.0f;
Rect Union(const Rect& a, const Rect& b);
void StepAsideUnits(const Rect& pad, int team, const std::vector<SiteUnit>& units, std::vector<int>& move);   // indices, in id order
// Whether a mobile unit on the build square holds the next start. An idle one always does. One with an order, or driven out, is leaving:
// the original does not count it (PARITY:faf-re sim/Sim.cpp:26846-26894, CFactoryBuildTask.cpp:402). Ours holds while it is nearer the build
// point than `clear`, so that a unit stuck on the pad with its orders is not built into
inline bool HoldsPad(bool leaving, float sqDist, float clear) { return !leaving || sqDist < clear * clear; }
// A unit that stands in a factory without having been built there (set down on it, or the factory was replaced under it) is let out as one of
// its own. dx, dz: from the factory's centre; hx, hz: half its footprint. DESIGN: a square in from the edge at least, so that one a crowd presses
// against the wall is not let through the building
inline bool StandsIn(float dx, float dz, float hx, float hz, float square) {
	return (dx < 0 ? -dx : dx) < hx - square && (dz < 0 ? -dz : dz) < hz - square;
}
// The same unit has to be off the footprint of the unit to come, not only off the one map square under its middle: a small one is off that
// square after less than an elmo, and the next unit was made inside it. half: half its own box. An army's own and anyone else's alike.
// DESIGN: the original asks for the factory's whole footprint (sim/Sim.cpp:26846); one walled in at the factory's edge would then stop it for good
bool IdleHolds(const Rect& pad, const SiteUnit& u, float half, bool leaving);
// next: the frame of the next ask, 0 for a new order
inline bool AskNow(int frame, int every, int& next) {
	if (frame < next) return false;
	next = frame + every;
	return true;
}

// A builder whose site is held keeps its order and asks as above; then the order goes and nothing is started, whoever holds the site.
// PARITY: G0-BLDOCC v1 [occupied].enemy_unit_giveup_ticks 540, ten a second; faf-re CUnitMobileBuildTask.cpp:593, 611-629: 11 asks,
// 50 ticks apart (by the source the order goes 55 s after the first; the captured value stands)
inline constexpr float GIVEUP_S = 54.0f;
// since: the frame the site was first found held
inline bool GivesUp(int frame, int since, int giveUp) { return frame - since >= giveUp; }

// ---------------------------------------------------------------- where a mobile builder stands (BLD-005 R7)
// The original's mobile build task walks its builder, before each structure, to the free spot nearest it in the first square
// ring round the site centre that holds one. Clear of the skirt grown by `grow` has to be the first cell of the builder's footprint, its
// low corner, and touching is not clear (faf-re Unit.cpp:2015-2027, 15599-15644); the rest of a builder two cells wide may reach into the
// grown edge. Asked of the whole box, no spot on the near side was left in the first ring for half the directions, and a commander walked
// to the corner of the site. DESIGN: a wider builder's box stays off the skirt itself.
// So a builder never stands where the structure or its skirt goes and is never walled in by its own buildings.
// (cx, cz): the ring centre on the builder's grid (SnapSquareLine, as the original's fistp: a tie to the even line); step: the ring stride; unit: the builder's half box; isFree(x, z): the
// caller's ground test. false: nothing free in maxTests tests
template<class IsFree>
bool StandSpot(const Rect& skirt, float grow, Half unit, float cx, float cz, float bx, float bz, float step, int maxTests,
	IsFree&& isFree, float& outX, float& outZ);

// it has reached that spot: a walker in the spot's own cell (PARITY:faf-re CAiPathNavigator.cpp:1656-1661, and only then does the task go on,
// CUnitRepairTask.cpp:470-508); a flier within a quarter of a map unit (PARITY:faf-re CUnitMotion.cpp:50, 1708). DESIGN: either, where its
// move ended by itself within a square. sqGap: squared, elmos; inCell: Move::InGoalCell
inline bool AtStand(float sqGap, bool inCell, bool flies, bool ended) {
	constexpr float SQUARE = 8.0f, CLOSE = 2.0f;   // elmos
	if (ended) return sqGap <= SQUARE * SQUARE;
	return flies ? sqGap <= CLOSE * CLOSE : inCell;
}

// the nearest a straight step from a to b came to the spot s, squared, elmos
inline float SqGapPassed(float ax, float az, float bx, float bz, float sx, float sz) {
	const float dx = bx - ax, dz = bz - az, len = dx * dx + dz * dz;
	const float t = len > 0.0f ? std::clamp(((sx - ax) * dx + (sz - az) * dz) / len, 0.0f, 1.0f) : 1.0f;
	const float gx = ax + dx * t - sx, gz = az + dz * t - sz;
	return gx * gx + gz * gz;
}
// DESIGN: a builder on its way to its spot gets on as long as it leaves two squares behind it; the original's move task has no time limit
inline constexpr bool GetsOn(float sqMoved) { return sqMoved > 16.0f * 16.0f; }

// PARITY:faf-re Unit.cpp:16018-16040: a spot another builder is on its way to is not free; edges may touch
inline bool SpotHeld(float x, float z, Half unit, const std::vector<Rect>& held) {
	const Rect at = Around(x, z, unit);
	for (const Rect& r: held) {
		if (Overlap(at, r)) return true;
	}
	return false;
}

// ---------------------------------------------------------------- props under a site (BLD-001 R3, R4; MAP-001 R5)
struct Prop {
	int id = 0;
	float x = 0, z = 0, hx = 0, hz = 0;   // half sizes 0: a prop with no footprint counts by its position
	// a cluster's trees, each as wide as the prop itself: a site over any of them is over the cluster, however far from its middle
	struct Tree { float x = 0, z = 0; };
	std::vector<Tree> trees = {};
};
bool Under(const Rect& site, const Prop& f);
// audit-placement-rules: the original's engineer reclaims only props that obstruct building (wrecks, rocks) before it
// starts; a tree is destroyed with the rest when the structure starts, yielding nothing (FAF StructureUnit.lua)
inline constexpr bool ReclaimBeforeBuild(bool isTree) { return !isTree; }
// BP1b: the def's own mark (customParams.blocks_building, the original's OBSTRUCTSBUILDING: rocks, ruins, tree groups) decides; a
// def without it, such as a wreck, is worked off unless it is a tree (faf-re CUnitMobileBuildTask.cpp:345-411)
template<class Params>
bool ObstructsBuilding(const Params& params) {
	const auto mark = params.find("blocks_building");
	if (mark != params.end()) return mark->second == "1";
	const auto tree = params.find("is_tree");
	return ReclaimBeforeBuild(tree != params.end() && tree->second == "1");
}
// a prop that does not obstruct goes unpaid when a building starts on land, if its centre is less than `radius`, the longest side
// of the building's model, from the building's; one that cannot be removed stays (lua/sim/units/StructureUnit.lua:255-307)
inline bool GoesAtStart(bool obstructs, bool fixed, float dx, float dz, float radius) {
	return !obstructs && !fixed && dx * dx + dz * dz < radius * radius;
}
// the props `ids` in the order of their distance from the builder, equal ones by id (CUnitMobileBuildTask.cpp:383-399)
void NearestFirst(std::vector<int>& ids, const std::vector<Prop>& props, float x, float z);
void PropsToClear(const Rect& site, const std::vector<Prop>& props, std::vector<int>& out, int onlyFeature = -1);   // DESIGN: -1 for the whole site, ids ascending

// P2: the front two orders of a builder's queue, as SiteClearing reads them (has*: the order exists)
struct QueueHead {
	bool hasFront = false, hasNext = false;
	int frontId = 0, frontParams = 0;
	float frontParam0 = 0;
	int nextId = 0;
};
// Whether a reclaim of prop f is the clearing of the site of the build order behind it (place_rules SiteClearing): the front
// order is a reclaim of f alone (its one parameter f.id + maxUnits), not one given by hand (ordered), and the next order is a
// build order whose site (nextRect; null: not a structure's site) has f under it.
bool SiteClearing(const QueueHead& q, const Prop& f, int maxUnits, bool ordered, int reclaimID, const Rect* nextRect);

// ---------------------------------------------------------------- map_props.lua (MAP-001 v4 R1, R1b, R2; S28 step 7)
enum class PropOrder : uint8_t { ALLOW, FIXED, ENERGY_ONLY };
// a reclaim order on a prop: a fixed prop (customParams.fixed_prop "1") only as a site's clearing (R1); a prop with energy
// and no mass only once the economy pays feature energy (R2, PLACEHOLDER: lifts itself once paid). siteClearing is read
// only for a fixed prop
PropOrder PropReclaim(bool fixed, float metal, float energy, bool siteClearing, bool paysEnergy);
// a reclaim step (part < 0) on a fixed prop with nothing in it: the prop goes at once and the step is refused (R1b)
bool PropStepDestroys(bool fixed, float metal, float energy, float part);

} // namespace KT1::Core::Placement

#include "PlacementRules.inl"

#endif
