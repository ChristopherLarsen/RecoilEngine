/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <cmath>

namespace KT1::Core::Move {

// DS-000151 (MOV-016 R12): an aircraft, parked or not, never blocks or pushes a ground unit. A landed one has lost its
// flying state and stands on the blocking map, so the unit's kind decides, not its state
inline bool AircraftIgnoredByGround(bool groundMover, bool otherIsAircraft) { return groundMover && otherIsAircraft; }

// A crossing outside the existing time window cannot contribute. The
// distances retain their original order and strict comparisons, including
// the boundary where a goal lies exactly at the crossing.
template<class OwnDistance, class OtherDistance>
inline bool ReachableCrossing(float room, float look, float need, float a, float b,
	OwnDistance own, OtherDistance other)
{
	if (room <= 0.0f || room > look || b <= -need)
		return false;
	return !(own() < a || other() < b);
}

// PARITY: faf-re CAiSteeringImpl.cpp:568-582, 376-398, 600-735. Two movers that come at each other: of one army only the lower one steps
// aside, and the one that outranks it brakes while the other swings out. It does not brake for a mate of its formation, nor as a
// ship or giant for a smaller unit. A mover of any other army, allied ones too, is given way to by whoever sees it.
// DESIGN `atGoal`: one of the two is about to arrive (a patrol turning at its point). The arriving one goes on and the leaving one steps
// aside, whatever the rank: with the braking rule the two stood nose to nose on the point (ORD-004-R, L21325, L21328).
enum class HeadOn { Aside, Brake, Keep };
inline constexpr HeadOn HeadOnPart(bool sameArmy, bool outranks, bool sameFormation, bool bigAgainstSmall, bool atGoal = false)
{
	if (sameArmy && atGoal)
		return HeadOn::Aside;
	if (!sameArmy || !outranks)
		return HeadOn::Aside;
	return (sameFormation || bigAgainstSmall)? HeadOn::Keep: HeadOn::Brake;
}

// How far the step aside goes. Wide: to a point beside the other (PARITY: faf-re CAiSteeringImpl.cpp:327-335, 700-735). The original takes
// that point only where the footprint fits, and does nothing where it does not. DESIGN `room` false (a corridor, PTH-002-E): both step one
// footprint aside and neither brakes, or five against five stand nose to nose in a lane three wide (L21346).
enum class HeadOnStep { None, Wide, Short };
inline constexpr HeadOnStep HeadOnStepOf(HeadOn part, bool room)
{
	if (part == HeadOn::Keep || (part == HeadOn::Brake && room))
		return HeadOnStep::None;
	return room? HeadOnStep::Wide: HeadOnStep::Short;
}

// Two that come at each other see it as early as the original does. PARITY: faf-re CAiSteeringImpl.cpp:279-295, 420-520: both paths are walked
// tick by tick together, and a path is worked out 20 ticks ahead (CAiPathSpline.cpp:1184, 1287), 2 s of each one's way. Ours looked five footprints
// ahead: two tanks were still a tenth of their width in each other's way when they met, and the push stopped both (PROBE-MOVE2-COLUMNS-OWN).
// along: the way between them; own, other: their top speeds a second; ownWay, otherWay: what each has left. One that stops first is not met.
inline constexpr float MEET_SECONDS = 2.0f;
inline constexpr float MEET_BESIDE = 4.0f;   // DESIGN: elmos off the other's line beyond the two halves, so that they do not brush past
inline constexpr bool MeetsAhead(float along, float own, float other, float ownWay, float otherWay)
{
	const float closing = own + other;
	return along > 0.0f && closing > 0.0f && along < closing * MEET_SECONDS && ownWay * closing > along * own && otherWay * closing > along * other;
}

// When a standing unit on the way is planned round again: each unit once, then no sooner than `again` frames later, since a way with no other
// route leads through it every time (DESIGN: the original plans again at each look, CAiPathNavigator.cpp:1705-1718)
inline constexpr bool PlansAgain(int stander, int lastStander, int frame, int lastFrame, int again)
{
	return stander >= 0 && (stander != lastStander || frame >= lastFrame + again);
}

// PARITY: faf-re CAiPathFinder.cpp:897-945, CAiPathNavigator.cpp:1684-1718. The first search does not look at units; on the way the unit looks
// ahead 4 x the larger of its footprint and its top speed (map squares, squares a second) and plans round what stands there. So a
// standing unit makes a square dear only that near to where the search starts. dx, dz: squares from the start.
inline constexpr bool PlansRound(int dx, int dz, float footprint, float speedPerSecond)
{
	const float look = 4.0f * (footprint > speedPerSecond ? footprint : speedPerSecond);
	return static_cast<float>(dx * dx + dz * dz) <= look * look;
}

// A unit that is not moving stands in the way of the path search, at work or not: one that builds, shoots or waits with orders counts as an
// idle one. Only one that is under way and held up for a moment (`driving`: its navigator is active) does not.
// PARITY: faf-re ai/CAiPathFinder.cpp:935-939, CAiPathNavigator.cpp:1539-1554, sim/COGrid.cpp:1264-1352: the test reads no state of work.
inline constexpr bool StandsInWay(bool idle, bool driving) { return idle || !driving; }

// The max-res search steps two squares at a time and tests the footprint at each node. A footprint narrower than the step leaves the squares
// between two nodes untested: what stands there is looked at apart, a structure refuses the step and a standing unit makes it dear. Without
// the second, a tank that started an odd number of columns from a standing unit planned straight through it (PTH-009-B, seeds 1 and 2).
// PARITY: faf-re CAiPathFinder.cpp:897-945: the original enters every cell on the way and tests each.
inline constexpr bool StepLeavesGap(int dx, int dz, int xsize, int zsize)
{
	return (dx < 0 ? -dx : dx) > xsize || (dz < 0 ? -dz : dz) > zsize;
}

// PTH-008-E3. A unit stands on every square its footprint really covers. The ground map holds whole squares, so a tank in the middle of a gap two
// squares wide is on one of them only, and the search led the next tank through the other. at: its middle along one axis, half: half its
// footprint, first..last: the squares asked about, all in squares; less than a tenth of a square over an edge does not count (DESIGN).
// PARITY: faf-re COGrid.cpp:1264-1352: a cell is closed by any standing unit whose own box, where it really is, meets the cell.
inline constexpr bool StandsOnSquares(float at, float half, int first, int last)
{
	return at + half > first + 0.1f && at - half < last + 0.9f;
}

// PTH-002-A, B, PTH-004-A, B. The queue at a gap as wide as one unit: the one with less way left goes first, the lower id on a tie, so of any two
// exactly one waits. By arrival, one that came later but nearer went on, and the first one as well.
inline constexpr bool NearerInQueue(float theirs, int theirId, float mine, int myId)
{
	return theirs < mine || (theirs == mine && theirId < myId);
}

// PTH-002-G. The max-res search steps two squares at a time, so it only reaches every second row and column, counted from the start. A gap just
// as wide as the unit can lie on the rows it never tests. OtherStart gives the three starts beside the unit's square that reach the rest: the
// next row, the next column, both; each on the side the unit is nearer to. x, z: the unit's place in squares.
// PARITY: the original's search steps one cell of its grid at a time (faf-re PathTables.cpp:242-280 AddAdjacentCells), so no gap depends on where a unit starts.
struct OtherSquare { int x, z; };
inline constexpr OtherSquare OtherStart(float x, float z, int which)
{
	const int sx = static_cast<int>(x), sz = static_cast<int>(z);
	const int nx = sx + ((x - sx) < 0.5f && sx > 0? -1: 1);
	const int nz = sz + ((z - sz) < 0.5f && sz > 0? -1: 1);
	return {which == 0? sx: nx, which == 1? sz: nz};
}

// Another start is only worth a search when this one ran out of squares to test: not when it hit its node limit, nor when the unit is at its goal
inline constexpr bool TriesOtherStart(bool reached, bool startAtGoal, unsigned tested, unsigned limit)
{
	return !reached && !startAtGoal && tested < limit;
}

// MO3a. A square a unit stands on costs 1 / idle steps (idle: the class's speed factor there), far more than any way round within the search's
// reach. So a way that costs as much leads through a unit: another start is worth a search then too, and its way is taken when it saves at
// least half of one such square. PARITY: in the original such a cell is closed to the search (CAiPathFinder.cpp:932-939).
inline constexpr bool ThroughStander(float cost, float idle) { return idle < 1.0f && cost * idle >= 1.0f; }
inline constexpr bool WayRoundStander(float other, float cost, float idle) { return (cost - other) * idle >= 0.5f; }

// PTH-008-E2. The free square beside a tank parked in a gap can lie on the rows the search steps over too; then the way does not lead through the
// tank but round the end of the wall. So a way longer than `other` by DETOUR_STEPS is worth another start as well: than the straight line, to look
// for one, and than what the other start found, to take it. Costs are in steps of two squares. PARITY: as OtherStart, no row is stepped over.
// DESIGN: two steps, more than another start (at most one square off) can change the length of the same way.
inline constexpr float DETOUR_STEPS = 2.0f;
inline constexpr bool LongerWay(float cost, float other) { return cost - other >= DETOUR_STEPS; }

// PTH-004-F. Two standing units with room for the mover between them are two obstacles, each passed on its own side (PTH-008 R2 keeps the side for
// the one it passes). With one side for the whole order, a tank that went right round the first was refused every step left round the second.
// dx, dz: between their middles; halves: half of each footprint together; width: the mover's. PARITY: the original keeps no side at all, it
// follows its planned cells (faf-re CAiPathNavigator.cpp:612-677).
inline constexpr bool NextObstacle(float dx, float dz, float halves, float width)
{
	const float x = (dx < 0.0f)? -dx: dx, z = (dz < 0.0f)? -dz: dz;
	return ((x > z)? x: z) - halves >= width;
}

// PTH-009-D. Where a unit steers that a structure has just refused a step. A unit moves only where it faces, so one pressed against the corner of a
// gap's mouth, aimed past that corner, is refused every step and stands there until its order ends. Its aim is kept while the way there is
// open; else it goes straight across to the gap's line (`gap`, when it is at one), else along the axis that is open and leads on to the aim.
// PARITY: the original's navigator moves its target on only to a cell the footprint can sweep to, corners included (faf-re
// CAiPathNavigator.cpp:612-677, 1496-1531), so its units are never aimed through a corner.
// `keep` is the aim to go on with when none of these is open (the gap queue's or the traffic rule's, not the plain waypoint).
// fits(from, to): the footprint can go there in a straight line.
struct AimPoint { float x, z; };
template<typename Fits> AimPoint OffWallAim(AimPoint pos, AimPoint aim, AimPoint keep, const AimPoint* gap, const Fits& fits)
{
	const auto apart = [](AimPoint a, AimPoint b) { return (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z) >= 1.0f; };
	if (fits(pos, aim))
		return aim;
	if (gap != nullptr && apart(pos, *gap) && fits(pos, *gap))
		return *gap;

	const AimPoint corners[2] = {{pos.x, aim.z}, {aim.x, pos.z}};
	for (const AimPoint& c: corners) {
		if (apart(pos, c) && fits(pos, c) && fits(c, aim))
			return c;
	}
	return keep;
}

// Count all opposite registrations, including those outside the turn selector's
// range. The adjacent-key check and the recently cleared exit are separate vetoes.
inline constexpr bool LastGapDirection(int served, bool reverseQueued, bool opposed, bool exiting)
{
	return served >= 0 && !reverseQueued && !opposed && !exiting;
}

// L24680, seed 4: the released head approached a one-wide opening diagonally
// from the wall. A clear approach needs no correction. Change the aim only
// when the footprint can traverse both legs of the turn.
template<typename Point, typename Fits>
inline bool AlignAtMouth(const Point& pos, const Point& aligned, const Point& center, const Fits& fits)
{
	return !fits(pos, center) && fits(pos, aligned) && fits(aligned, center);
}

// PTH-009-B, C. The places `step` apart along the way from `pos` over the points of a route, up to `look` elmos of it, until `at` says yes. True: it did.
template<typename Point, typename At> bool AlongRoute(int count, AimPoint pos, const Point& point, float step, float look, const At& at)
{
	float left = look;   // of the way
	float next = step;   // to the next place
	for (int i = 0; i < count && left > 0.0f; i++) {
		const AimPoint to = point(i);
		const float dx = to.x - pos.x, dz = to.z - pos.z;
		const float len = std::sqrt(dx * dx + dz * dz);
		const float end = (len < left)? len: left;
		for (; next <= end; next += step) {
			if (at(AimPoint{pos.x + dx / len * next, pos.z + dz / len * next}))
				return true;
		}
		next -= len;
		left -= len;
		pos = to;
	}
	return false;
}

// PTH-002-A. The play in a gap along one axis: from a place inside it, a step of 1 at a time both ways while `inside(offset)` holds, up to `most`.
struct GapPlay { float lo = 0.0f, hi = 0.0f; };
template<typename Inside> GapPlay PlayInGap(float most, const Inside& inside)
{
	GapPlay play;
	while (play.hi + 1.0f <= most && inside(play.hi + 1.0f)) play.hi += 1.0f;
	while (play.lo - 1.0f >= -most && inside(play.lo - 1.0f)) play.lo -= 1.0f;
	return play;
}
// The gap's middle. Rounded to 4 elmos (half a square, where the middle between two square edges lies), so all who find the gap find the same place.
inline float GapMiddle(float at, const GapPlay& play) { return std::floor((at + (play.lo + play.hi) * 0.5f) / 4.0f + 0.5f) * 4.0f; }
template<typename Inside> float GapMiddle(float at, float most, const Inside& inside) { return GapMiddle(at, PlayInGap(most, inside)); }

// PTH-CORNER. Whether two units of `width` fit side by side: no gap to queue at. With a wall within a unit's width on either side of a place on
// the way, an opening up to three units wide passed for one, and a lone tank left the corner it rounded for the opening's middle (L22630). The
// play is a whole number of squares, measured up to 2 elmos short.
inline bool FitsTwoAbreast(const GapPlay& play, float width) { return (play.hi - play.lo) > width - 4.0f; }

// PTH-002 R4. An opening for two units of `width` side by side, not three. play: how far the unit's middle can go across it.
inline bool FitsTwoOnly(const GapPlay& play, float width) { return FitsTwoAbreast(play, width) && (play.hi - play.lo) <= width * 2.0f - 4.0f; }
// Such an opening is one to take turns at only while a group comes the other way: with nobody or one against one they pass beside each other.
// Units of each side near it, the asking one among its own.
inline constexpr bool TurnsAbreast(int own, int others) { return others > 0 && own + others >= 3; }

// PTH-002-E. The line a unit judges the traffic by (x, z in, x, z out): one at rest by its way, not by its body. By its body, one that turned on
// the spot to pass an oncoming unit no longer had that one before it, turned back to its way, had it before it again, and so stood turning to and
// fro until its order ended (ca6e981220 on the Mac, seed 3). wayX, wayZ: to the point it steers at. False: it stands on that point, its body counts.
// PARITY: faf-re ai/CAiSteeringImpl.cpp:403-470: a collision is looked for along the nodes of the unit's path.
inline bool RestLine(bool moves, float wayX, float wayZ, float& x, float& z)
{
	const float sq = wayX * wayX + wayZ * wayZ;
	if (moves || sq < 1.0f)
		return false;
	const float inv = 1.0f / std::sqrt(sq);
	x = wayX * inv;
	z = wayZ * inv;
	return true;
}

// PTH-002-A. The way to a point behind a wall's corner, for a unit that cannot drive at it in a straight line: straight on, along x (way 0) or z (1),
// by the open line nearest the unit's own, m of `sides` over to the point's; and the last place on that line, k of `steps` back from beside the
// point, that the unit can turn in at. `first`: the way looked at first, the longer one: across it a line short of the wall is open too. Each keeps to its own side of the opening: all by the point's own line, 40 tanks came through a wide gap
// in single file and the last one late (PTH-004-B, 50060e2ca0 on the Mac). lineOpen(way, m), reached(way, k, m). True: way, k, m.
// PARITY: faf-re ai/CAiPathNavigator.cpp:1684-1718: the way ahead is looked at for the unit's whole footprint. The place is DESIGN.
template<typename Open, typename Reached> bool WayIn(int steps, int sides, int first, const Open& lineOpen, const Reached& reached, int& way, int& k, int& m)
{
	for (int i = 0; i < 2; i++) {
		way = (i == 0)? first: 1 - first;
		for (m = 1; m <= sides; m++) {
			if (!lineOpen(way, m))
				continue;
			for (k = 1; k <= steps; k++) {
				if (reached(way, k, m))
					return true;
			}
		}
	}
	return false;
}

// PTH-002-A. A path's point that lies further before the gap than the unit itself (both along the gap's axis) is behind it.
inline constexpr bool LagsBehind(float pointBefore, float unitBefore) { return pointBefore > unitBefore; }

// PTH-002-B. A unit that waits at a gap in the terrain for a mover coming the other way through it is not stuck. `along` is the product of the two
// ways through the gap, `apartSq` how far apart the two units' gap points lie, squared (each finds its own, from its own waypoint), `width` the
// mover's width. The other one must be on its way through: held in a queue that moves, or nearer the gap within the last `stall` frames. Two
// that stand nose to nose in it excuse neither, and a standing unit never does.
inline constexpr bool GapOpposed(bool active, float along, float apartSq, float width, bool heldInQueue, int sinceNearer, int stall)
{
	return active && along < 0.0f && apartSq < width * width && (heldInQueue || sinceNearer <= stall);
}

// PTH-002-B, PTH-004-A. DESIGN: how far before a gap in the terrain its queue starts. At five squares the tanks behind had not joined yet and shoved
// those that waited into its mouth, where two side by side plugged it for good (L22276). `square` is the size of a map square, all in elmos.
inline constexpr float GapQueueReach(float width, float square)
{
	const float least = square * 5.0f, most = square * 32.0f, wanted = width * 8.0f;
	return wanted < least? least: (wanted > most? most: wanted);
}

// PTH-002-G. Whether a unit does not queue yet at a gap in the terrain that a standing unit keeps shut: until it is `least` from it, as before the
// queue started further out. It waited for good behind the others, too far off to see who stood there and plan another way (L22499)
inline constexpr bool TooFarForShutGap(bool shut, float along, float least) { return shut && along > least; }

// PTH-002-B. DESIGN: two groups that meet at a gap one of them fits through take turns. One side at the gap: the frame its first unit joined the
// queue, and that unit's id. `inside`: one of the side is in the gap or its mouth, or has just come out of it.
struct GapSide {
	bool inside = false;
	bool waits = false;
	int since = 0;
	int id = 0;
	int served = -1; // start of the last contested passage in this direction
};

// PTH-002-B, L24612. Both queues can be older than a turn before the first crossing.
// Start the service clock at the mouth, not on joining the back of the queue. Followers
// share the same start even when the closest mover changes. Never renew while draining.
inline constexpr int PassageStart(const GapSide& own, const GapSide& other, int frame)
{
	if (own.inside && !other.inside && other.waits && own.served <= other.served)
		return frame;
	return own.served;
}

// L24638: changing direction took twice as long as following. Allow one more
// service interval for followers only while their direction still occupies the
// gap. An empty lane has no reservation and a new leader cannot renew the clock.
inline constexpr int PassageWindow(const GapSide& own, const GapSide& other, int turn)
{
	return (own.inside && own.served >= 0 && other.waits && !other.inside)? 2 * turn: turn;
}

// Whether a unit still before the mouth waits for the other side: while that is inside; else, with its own side inside, once the other's first has
// waited longer than a turn; else the side whose first unit came first goes.
inline constexpr bool WaitsItsTurn(const GapSide& own, const GapSide& other, int frame, int turn)
{
	if (other.inside)
		return true;
	if (!other.waits)
		return false;
	if (own.inside)
		return (frame - (own.served >= 0? own.served: other.since)) > turn;
	// The lane has emptied. Give the less recently served side the next opening.
	// With no service history use the original arrival order and id tie-break.
	if (own.served != other.served)
		return own.served > other.served;
	return other.since < own.since || (other.since == own.since && other.id < own.id);
}

// PTH-002-B. DESIGN: where a unit waits for the other side at a gap one unit wide: beside the lane that side comes out by, not on it. On it the first
// two stood nose to nose with the last one out, for good (L22878). `along`: before the gap's middle, `across`: off its line, `hold`: how far
// before it the first one waits, `room`: how far this one may close up, all in elmos.
// PARITY: faf-re CAiSteeringImpl.cpp:690-735: of two that come at each other the lower one goes to a point beside the other's line, not on it.
inline constexpr float GAPT_LANE = 1.25f;      // DESIGN: widths off the line: a quarter of one between the two
inline constexpr float GAPT_FAR = 2.0f;        // DESIGN: widths off the line, no further
inline constexpr float GAPT_COMMITTED = 1.25f; // DESIGN: widths before the middle from which a unit goes on whoever comes
struct GapStand { float along = 0.0f, across = 0.0f; };
inline constexpr GapStand StandBeside(float along, float across, float width, float hold, float room)
{
	const float side = (across < 0.0f)? -1.0f: 1.0f, off = across * side, lane = width * GAPT_LANE;
	const bool onLane = off < lane - width * 0.05f;
	float forward = (along - hold < room)? along - hold: room;
	if (onLane && forward > lane * 2.0f)
		forward = lane * 2.0f;                 // off the lane first
	if (forward < 0.0f)
		forward = 0.0f;
	const float most = width * GAPT_FAR;
	return {along - forward, side * (onLane? lane: (off < most? off: most))};
}
// PTH-002-B. DESIGN: that place, or the nearest free one further back or further out beside the lane, on either side, when another waits there.
// Those who came later found the first places taken, stayed on the lane and shut in the ones that had come through (L23362, seed 6).
// taken(along, across) and fits(along, across) ask for a unit's room there; false: no place, it waits where it is
inline constexpr int STAND_ROWS = 6, STAND_LINES = 4;
inline constexpr float STAND_APART = 1.15f;    // DESIGN: widths between two that wait
template<class Taken, class Fits>
inline bool FreeStand(const GapStand& first, float along, float across, float width, const Taken& taken, const Fits& fits, GapStand& found)
{
	const float side = (first.across < 0.0f)? -1.0f: 1.0f, off = first.across * side;
	bool any = false;
	float least = 0.0f;
	for (int turn = 0; turn < 2; ++turn) {
		// over the lane only from on it: one beside it would cross in front of those that come out
		if (turn == 1 && across * side >= width * GAPT_LANE * 0.5f)
			break;
		for (int line = 0; line < STAND_LINES; ++line) {
			for (int row = 0; row < STAND_ROWS; ++row) {
				const float s = first.along + width * STAND_APART * float(row);
				const float c = (turn == 0? side: -side) * (off + width * STAND_APART * float(line));
				const float way = (s - along) * (s - along) + (c - across) * (c - across);
				if ((any && way >= least) || taken(s, c) || !fits(s, c))
					continue;
				any = true;
				least = way;
				found = {s, c};
				if (turn == 0 && line == 0 && row == 0)
					return true;
			}
		}
	}
	return any;
}
// A unit in the gap or lined up right before it: it goes on whoever comes. `across`: off the gap's line, either way
inline constexpr bool Committed(float before, float across, float width)
{
	return before <= width * GAPT_COMMITTED && across <= width * 0.5f && across >= width * -0.5f;
}
// Whether a unit counts as inside the gap for the other side: on the lane and within `inside` widths, or, if it `rests` (beside the lane, or held
// behind another one), once it is committed. One held on the lane behind one beside it, whose turn was over, kept both sides waiting for good.
// One against the wall beside the gap counted as inside it: the other side waited for it, and it for its own side, for good (L22903)
inline constexpr bool CountsInside(float before, float across, float width, float inside, bool rests)
{
	const float lane = width * GAPT_LANE * 0.95f;
	return rests? Committed(before, across, width): (before <= width * inside && across < lane && across > -lane);
}
// The way left to the gap's middle within its mouth: along to it and half as much again across. The straight distance put one flush with the wall
// beside the gap before one on the lane, which it then could not pass
inline constexpr float MouthWay(float before, float across) { return before + (across < 0.0f? -across: across) * 1.5f; }
// Whether a unit waits for the other side. One on its way in, on the lane and not told to wait before, waits only while the other side is inside:
// told to wait once its side's turn was over, it went on and stopped by turns
inline constexpr bool WaitsBeside(const GapSide& own, const GapSide& other, bool committed, bool onItsWay, int frame, int turn)
{
	return !committed && (onItsWay? other.inside: WaitsItsTurn(own, other, frame, turn));
}

// PTH-002-E. DESIGN: two groups that meet in a corridor with room for two abreast and no more take a side each, chosen for the whole group before
// they meet. Chosen by each unit against the nearest one, at five footprints, they stood in each other's lane for four seconds (L22878).
// PARITY: faf-re CAiSteeringImpl.cpp:279-295, 420-520: the original looks for collisions along both planned ways, far ahead of a contact.
// span: how far the unit's middle can go from wall to wall
inline constexpr float LANE_LOOK = 12.0f;      // DESIGN: widths
inline constexpr bool LanesFit(float span, float width) { return span >= width && span < width * 2.25f; }
// The point of its lane a unit steers at, moved off the wall: how far to the side of the lane, whole elmos up to `most`, the nearest free one to
// either side. The lane runs along the middle of both groups' headings, a few degrees off the corridor, so that two widths ahead its point lay in
// the wall; it was given up, and the unit drove straight on, half in the others' lane (PTH-002-E, KardashevMac's lines of 06aad79f12).
template<typename Free> bool LanePoint(float most, const Free& free, float& off)
{
	// counted in whole numbers: with a float counter mingw g++ 13 at -O2 -frounding-math gave back 512 for 5 (case MOVE-LANE-POINT)
	for (int i = 0; i <= static_cast<int>(most); i++) {
		const float d = static_cast<float>(i);
		if (free(d)) {
			off = d;
			return true;
		}
		if (free(-d)) {
			off = -d;
			return true;
		}
	}
	return false;
}
// The side, 1 right and -1 left of the group's way: away from the other group, right when they are in line. diff: how far the others' middle lies
// to the right of this group's. Both groups find the same number, each seen along its own way, so they take opposite walls.
inline constexpr int LaneSide(float diff) { return diff > 1.0f? -1: 1; }

// PTH-008 R5: a standing unit is in a gap when its footprint reaches into the passage (half as long as `depth`) and
// within the mover's own half width of its centre line. `along` and `across` are its offsets from the gap's centre
inline bool StandsInGap(float along, float across, float depth, float half, float otherHalf)
{
	const float a = (along < 0.0f)? -along: along;
	const float c = (across < 0.0f)? -across: across;
	return a < depth + otherHalf && c < half + otherHalf;
}

} // namespace KT1::Core::Move
