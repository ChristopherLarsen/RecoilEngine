/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "LuaPathFinder.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Core/Move/ReachGrid.h" // KT1 hook: move-order reach (03-091)
#include "Game/KT1/Core/Move/ReachFlood.h" // KT1 hook: the fill, and closed areas shared in a tracking pass
#include "Game/KT1/Core/Move/ReachTiles.h" // KT1 hook: a long fill looks its squares up on all threads
#include "Game/KT1/Core/Move/ReachPockets.h" // KT1 hook: goals surely out of reach
#include "Game/KT1/Core/Move/ReachRows.h" // KT1 hook: the fill over rows of bits
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "LuaInclude.h"
#include "LuaHandle.h"
#include "LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Map/ReadMap.h"
#include "System/SpringMath.h"
#include "System/SupComSimSwitch.h"
#include "System/Log/ILog.h"
#include "System/Threading/ThreadPool.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <vector>


struct NodeCostOverlay {
public:
	NodeCostOverlay() { Clear(); }
	NodeCostOverlay(const NodeCostOverlay& o) = delete;
	NodeCostOverlay(NodeCostOverlay&& o) noexcept {
		costs = std::move(o.costs);
		sizex = o.sizex;
		sizez = o.sizez;
	}

	void Init(unsigned int sx, unsigned int sz) {
		costs.resize(sx * sz, 0.0f);
		sizex = sx;
		sizez = sz;
	}
	void Clear() {
		costs.clear();
		sizex = 0;
		sizez = 0;
	}

	bool Empty() const { return costs.empty(); }
	unsigned int Size() const { return costs.size(); }

public:
	std::vector<float> costs;

	unsigned int sizex;
	unsigned int sizez;
};

// [true] := synced, [false] := unsynced
static std::vector<NodeCostOverlay> costOverlays[2];

static void CreatePathMetatable(lua_State* L);


/******************************************************************************/
/******************************************************************************/

bool LuaPathFinder::PushEntries(lua_State* L)
{
	// safety in case of reload
	costOverlays[ true].clear();
	costOverlays[false].clear();
	costOverlays[ true].resize(4);
	costOverlays[false].resize(4);

	CreatePathMetatable(L);

	REGISTER_LUA_CFUNC(RequestPath);
	REGISTER_LUA_CFUNC(GetUnitReachablePoint);
	REGISTER_LUA_CFUNC(CanUnitPathTo);
	REGISTER_LUA_CFUNC(CanUnitPathToRect);
	REGISTER_LUA_CFUNC(InitPathNodeCostsArray);
	REGISTER_LUA_CFUNC(FreePathNodeCostsArray);
	REGISTER_LUA_CFUNC(SetPathNodeCosts);
	REGISTER_LUA_CFUNC(GetPathNodeCosts);
	REGISTER_LUA_CFUNC(SetPathNodeCost);
	REGISTER_LUA_CFUNC(GetPathNodeCost);

	return true;
}

int LuaPathFinder::PushPathNodes(lua_State* L, const int pathID)
{
	if (pathID == 0)
		return 0;

	vector<float3> points;
	vector<int>    starts;

	pathManager->GetPathWayPoints(pathID, points, starts);

	const int pointCount = points.size();
	const int startCount = starts.size();

	{
		lua_createtable(L, pointCount, 0);

		for (int i = 0; i < pointCount; i++) {
			lua_createtable(L, 3, 0); {
				const float3& p = points[i];
				lua_pushnumber(L, p.x); lua_rawseti(L, -2, 1);
				lua_pushnumber(L, p.y); lua_rawseti(L, -2, 2);
				lua_pushnumber(L, p.z); lua_rawseti(L, -2, 3);
			}
			lua_rawseti(L, -2, i + 1);
		}
	}

	{
		lua_createtable(L, startCount, 0);

		for (int i = 0; i < startCount; i++) {
			lua_pushnumber(L, starts[i] + 1);
			lua_rawseti(L, -2, i + 1);
		}
	}

	return 2;
}


/******************************************************************************/

static int path_next(lua_State* L)
{
	const int* idPtr = (int*)luaL_checkudata(L, 1, "Path");
	const int pathID = *idPtr;

	if (pathID == 0)
		return 0;

	const int args = lua_gettop(L);

	float3 callerPos;
	if (args >= 4) {
		callerPos.x = luaL_checkfloat(L, 2);
		callerPos.y = luaL_checkfloat(L, 3);
		callerPos.z = luaL_checkfloat(L, 4);
	}

	const float minDist = luaL_optfloat(L, 5, 0.0f);

	const bool synced = CLuaHandle::GetHandleSynced(L);
	const float3 point = pathManager->NextWayPoint(nullptr, pathID, 0, callerPos, minDist, synced);

	// Both path managers return -XZVector (-1, 0, -1) when no waypoint remains.
	if (point.x == -1.0f && point.z == -1.0f) {
		return 0;
	}

	lua_pushnumber(L, point.x);
	lua_pushnumber(L, point.y);
	lua_pushnumber(L, point.z);

	return 3;
}


static int path_nodes(lua_State* L)
{
	const int* idPtr = (int*)luaL_checkudata(L, 1, "Path");
	const int pathID = *idPtr;

	return (LuaPathFinder::PushPathNodes(L, pathID));
}

static int path_index(lua_State* L)
{
	const int* idPtr = (int*)luaL_checkudata(L, 1, "Path");
	const int pathID = *idPtr;

	if (pathID == 0)
		return 0;

	const std::string& key = luaL_checkstring(L, 2);
	if (key == "Next") {
		lua_pushcfunction(L, path_next);
		return 1;
	}
	if (key == "GetPathWayPoints") {
		lua_pushcfunction(L, path_nodes);
		return 1;
	}
	return 0;
}

static int path_newindex(lua_State* L)
{
	return 0;
}

static int path_gc(lua_State* L)
{
	int* idPtr = (int*)luaL_checkudata(L, 1, "Path");
	const int pathID = *idPtr;

	if (pathID == 0)
		return 0;

	pathManager->DeletePath(*idPtr);
	*idPtr = 0;
	return 0;
}


static void CreatePathMetatable(lua_State* L)
{
	luaL_newmetatable(L, "Path");
	LuaPushNamedCFunc(L, "__gc",       path_gc);
	LuaPushNamedCFunc(L, "__index",    path_index);
	LuaPushNamedCFunc(L, "__newindex", path_newindex);
	lua_pop(L, 1);
}


/***
 * supcom: whether a unit can reach a goal over the ground, and the reachable point nearest the goal
 *
 * A flood fill of the squares the unit's move class can stand on (terrain speed above zero, no structure under its
 * footprint), from the unit's square, stopping at the goal's square or after maxSquares squares. Moving units do not
 * block. For PTH-003 R1: an order to an unreachable goal ends at the reachable point nearest the goal.
 * supcom (PERF-REVIEW-F fix 4, 2026-11-26): the fill is best-first, the square nearest the goal (squared distance, then
 * the lower square index) expanded next, so a goal across open ground is reached after about as many squares as it is
 * far, not after the whole disc round the unit (a breadth-first fill of 65536 squares reaches 129.5 squares out: every
 * farther goal was "undecided", at about 4 ms a call). The same squares are reachable (same steps, same corner rule), so
 * "false" (the whole region filled) is unchanged; its nearest point is the nearest square, ties to the one nearest the unit. A
 * capped fill ("nil") stops at other squares than before. Mod option "reachfillbestfirst" (SupComSimSwitch), default on;
 * "0": the breadth-first fill as before.
 *
 * @function Spring.GetUnitReachablePoint
 * @param unitID integer
 * @param goalX number
 * @param goalZ number
 * @param maxSquares integer? (Default: 65536)
 * @return boolean? reachable true when the goal's square was reached; false when the fill ended without it; nil when the limit was hit first
 * @return number nearX centre of the unit's footprint on the visited square nearest the goal
 * @return number nearZ
 * @return integer visited squares visited
 */
// buffers of the reachable-point fill, reused between calls: one generation number per call marks a square as seen
// (seenGen) or as having a known standable() answer (memoGen, memoVal), so nothing is cleared or allocated per call.
// Synced Lua runs on the main thread only.
struct ReachableFillBuffers {
	std::vector<std::uint32_t> seenGen;
	std::vector<std::uint32_t> memo;                  // gen * VALUES + whether the footprint stands on the square
	std::vector<std::uint32_t> squares;               // gen * VALUES + the ReachSquare
	std::vector<int> queue;
	std::vector<std::uint64_t> heap;                  // best-first (ReachHeap)
	KT1::Core::Move::ReachTiles tiles;                // a long fill's squares, looked up on all threads
	std::vector<int> now;                             // the tiles of one go
	KT1::Core::Move::ReachRows rows;                  // kt1listenahead 1024: the squares as rows of bits, in place of seenGen, memo and heap
	static constexpr std::uint32_t VALUES = 4;
	std::uint32_t gen = 0;

	std::uint32_t Next(size_t size) {
		if (seenGen.size() != size || ++gen == ~std::uint32_t(0) / VALUES) {
			seenGen.assign(size, 0);
			memo.assign(size, 0);
			squares.assign(size, 0);
			gen = 1;
		}
		queue.clear();
		heap.clear();
		return gen;
	}
};

static ReachableFillBuffers reachableFill;

// A long fill asks for whole tiles of squares on all threads (ReachTiles.h): the same squares are open, so the fill is the same. 0: one by one
static bool ReachThreads() { static const SupComSimSwitch::Switch on{"SupComReachThreads", true}; return on; }
// a test's: every fill that did is run again on one thread, and a different answer is logged
static bool ReachThreadsCheck() { static const SupComSimSwitch::Switch on{"SupComReachThreadsCheck", false}; return on; }

// how a fill goes about it; the answer is the same
struct ReachWay {
	bool threads;   // whole tiles on all threads
	bool rows;      // over rows of bits (ReachRows.h)
};

struct ReachProbe {
	bool rectangle;
	float x1, z1;
};

static bool FillReach(const CUnit& u, float gx, float gz, int maxSquares, UnitReachPoint& out, bool moveGoal,
	const float3* ordered, const ReachProbe* probe, KT1::Core::Move::ReachRegions* regions = nullptr);
static bool FillReachOn(ReachWay way, const CUnit& u, float gx, float gz, int maxSquares, UnitReachPoint& out, bool moveGoal,
	const float3* ordered, const ReachProbe* probe, KT1::Core::Move::ReachRegions* regions, KT1::Core::Move::ReachPockets* pockets = nullptr);

// 04-009: synced terrain-only feasibility probes. Return the same four values
// as GetUnitReachablePoint. Orders still account for structures.
static int LuaReach(lua_State* L, bool probe, bool rectangle)
{
	if (probe && !CLuaHandle::GetHandleSynced(L)) return 0;
	const CUnit* unit = unitHandler.GetUnit(luaL_checkint(L, 1));

	if (unit == nullptr) return 0;
	const bool air = probe && unit->unitDef->canfly;
	if (!air && unit->moveDef == nullptr) return 0;

	const bool unitTarget = probe && !rectangle && lua_gettop(L) == 2;
	const CUnit* target = unitTarget ? unitHandler.GetUnit(luaL_checkint(L, 2)) : nullptr;
	if (unitTarget && (target == nullptr || target->isDead)) return 0;
	const float gx = unitTarget ? target->pos.x : luaL_checkfloat(L, 2);
	const float gz = unitTarget ? target->pos.z : luaL_checkfloat(L, 3);
	const ReachProbe query{rectangle, rectangle ? luaL_checkfloat(L, 4) : gx, rectangle ? luaL_checkfloat(L, 5) : gz};
	if (probe && (!std::isfinite(gx) || !std::isfinite(gz) || !std::isfinite(query.x1) || !std::isfinite(query.z1))) return 0;
	const int maxSquares = std::max(1, luaL_optint(L, rectangle ? 6 : 4, UnitReachPoint::DEFAULT_SQUARES));
	UnitReachPoint answer;

	if (air) {
		// 04-008: no terrain search or visit budget for air navigation.
		answer = {true, false, gx, gz, 0};
		if (rectangle) {
			const auto area = KT1::Core::Move::ReachGoal::Rectangle(gx, gz, query.x1, query.z1,
				0, 0, mapDims.mapx, mapDims.mapy, SQUARE_SIZE);
			const float hx = unit->xsize * 0.5f, hz = unit->zsize * 0.5f;
			const auto [x, z] = area.NearestPerimeter(int(std::lrintf(unit->pos.x / SQUARE_SIZE - hx)),
				int(std::lrintf(unit->pos.z / SQUARE_SIZE - hz)));
			answer.x = (x + hx) * SQUARE_SIZE;
			answer.z = (z + hz) * SQUARE_SIZE;
		}
	} else if (!FillReach(*unit, gx, gz, maxSquares, answer, true, nullptr, probe ? &query : nullptr)) {
		if (!probe) return 0;
		// No standable stop, even at the seed. The direct probe reports failure at the current position.
		answer = {false, false, unit->pos.x, unit->pos.z, 0};
	}

	if (answer.reached)
		lua_pushboolean(L, true);
	else if (answer.limited)
		lua_pushnil(L);
	else
		lua_pushboolean(L, false);

	lua_pushnumber(L, answer.x);
	lua_pushnumber(L, answer.z);
	lua_pushnumber(L, answer.visited);
	return 4;
}

int LuaPathFinder::GetUnitReachablePoint(lua_State* L) { return LuaReach(L, false, false); }
// Spring.CanUnitPathTo(unitID, x, z [, maxSquares]) or (unitID, targetUnitID)
int LuaPathFinder::CanUnitPathTo(lua_State* L) { return LuaReach(L, true, false); }
// Spring.CanUnitPathToRect(unitID, x0, z0, x1, z1 [, maxSquares])
int LuaPathFinder::CanUnitPathToRect(lua_State* L) { return LuaReach(L, true, true); }

std::uint8_t GetUnitReachShape(const CUnit& u)
{
	const auto* mt = dynamic_cast<const CSupComGroundMoveType*>(u.moveType);
	if (mt == nullptr)
		return 0;
	const float3& dir = mt->GetFlatFrontDir();
	const bool alongX = math::fabs(dir.x) > math::fabs(dir.z);
	const auto grid = KT1::Core::Move::ReachGrid::Oriented(mt->GetFootprintX(), mt->GetFootprintZ(),
		u.unitDef->xsize, u.unitDef->zsize, SQUARE_SIZE, alongX);
	if (grid.x.span == grid.z.span && grid.x.margin == grid.z.margin)
		return 0;
	return alongX ? 2 : 1;
}

bool GetUnitReach(const CUnit& u, float gx, float gz, int maxSquares, UnitReachPoint& out, bool moveGoal, const float3* ordered,
	KT1::Core::Move::ReachRegions* regions)
{
	return FillReach(u, gx, gz, maxSquares, out, moveGoal, ordered, nullptr, regions);
}

bool GetUnitReachShut(const CUnit& u, float gx, float gz, int maxSquares, bool fresh)
{
	static KT1::Core::Move::ReachPockets pockets;   // synced code is one thread
	if (fresh)
		pockets.Clear();
	UnitReachPoint out;
	const ReachWay way{ReachThreads() && ThreadPool::GetNumThreads() > 1, KT1::Core::Move::ReachesInRows()};
	return FillReachOn(way, u, gx, gz, maxSquares, out, true, nullptr, nullptr, nullptr, &pockets) && !out.reached && !out.limited;
}

static bool FillReach(const CUnit& u, float gx, float gz, int maxSquares, UnitReachPoint& out, bool moveGoal,
	const float3* ordered, const ReachProbe* probe, KT1::Core::Move::ReachRegions* regions)
{
	const bool threads = ReachThreads() && ThreadPool::GetNumThreads() > 1;
	const ReachWay way{threads, KT1::Core::Move::ReachesInRows()};
	const bool checkRows = way.rows && KT1::Core::Move::ListenChecks();
	if (!checkRows && (!threads || !ReachThreadsCheck()))
		return FillReachOn(way, u, gx, gz, maxSquares, out, moveGoal, ordered, probe, regions);

	using KT1::Core::Move::ReachRegions;
	ReachRegions before = (regions != nullptr) ? *regions : ReachRegions{};
	const bool found = FillReachOn(way, u, gx, gz, maxSquares, out, moveGoal, ordered, probe, regions);
	if (!checkRows && !reachableFill.tiles.Looked())
		return found;

	UnitReachPoint one;
	const bool foundOne = FillReachOn({false, false}, u, gx, gz, maxSquares, one, moveGoal, ordered, probe, (regions != nullptr) ? &before : nullptr);
	bool same = found == foundOne && (!found || (out.reached == one.reached && out.limited == one.limited && out.x == one.x && out.z == one.z
		&& out.visited == one.visited && out.cost == one.cost));
	if (regions != nullptr)
		same = same && regions->last.fits == before.last.fits && regions->last.margin == before.last.margin && regions->last.region == before.last.region
			&& regions->Size() == before.Size() && regions->LastSquares() == before.LastSquares();

	const char* name = checkRows ? "[ReachRows]" : "[ReachThreads]";
	static int checked = 0, wrong = 0, reached = 0, limited = 0;   // over the process; a log line only
	checked++;
	wrong += !same;
	reached += found && out.reached;
	limited += found && out.limited;
	if (!same)
		LOG("%s DIFFERENT f=%d unit %d goal (%.0f, %.0f): %d squares, the plain fill %d", name, gs->frameNum, u.id, gx, gz, out.visited, one.visited);
	const int reportEvery = checkRows ? 200 : 10;   // DESIGN: fills a line; the rows' check runs every fill again, the threads' only the long ones
	if (checked % reportEvery == 0)
		LOG("%s f=%d %s: %d of %d fills differ (%d reached the goal, %d hit the limit)", name, gs->frameNum,
			(wrong == 0) ? "all the same" : "DIFFERENT", wrong, checked, reached, limited);
	return found;
}

static bool FillReachOn(ReachWay way, const CUnit& u, float gx, float gz, int maxSquares, UnitReachPoint& out, bool moveGoal,
	const float3* ordered, const ReachProbe* probe, KT1::Core::Move::ReachRegions* regions, KT1::Core::Move::ReachPockets* pockets)
{
	const bool threads = way.threads;
	const CUnit* unit = &u;

	if (unit->moveDef == nullptr)
		return false;

	const MoveDef& md = *unit->moveDef;

	const int W = mapDims.mapx;
	const int H = mapDims.mapy;
	// the goal comes from Lua and may be anything: clamp before converting (an out-of-range float-to-int conversion
	// differs between x86 and arm64); same squares as before for every finite goal, NaN counts as 0
	const auto goalSquare = [](float v, int maxSquare) {
		return (v == v)? int(std::clamp(v / SQUARE_SIZE, 0.0f, float(maxSquare))): 0;
	};
	// the footprint in squares: the fork's ground move type's own (exact, possibly even; it drives through a gap that
	// wide), else the move class's (the engine makes it odd, a square wider than an even unit footprint)
	int fx = md.xsize;
	int fz = md.zsize;

	const auto* mt = dynamic_cast<const CSupComGroundMoveType*>(unit->moveType);
	const bool oriented = moveGoal && mt != nullptr;
	KT1::Core::Move::ReachGrid grid{};
	if (oriented) {
		const float3& dir = mt->GetFlatFrontDir();
		grid = KT1::Core::Move::ReachGrid::Oriented(mt->GetFootprintX(), mt->GetFootprintZ(),
			unit->unitDef->xsize, unit->unitDef->zsize, SQUARE_SIZE, math::fabs(dir.x) > math::fabs(dir.z));
		fx = grid.x.span;
		fz = grid.z.span;
	} else if (mt != nullptr) {
		fx = std::max(1, int(std::lround(mt->GetFootprintX() / SQUARE_SIZE)));
		fz = std::max(1, int(std::lround(mt->GetFootprintZ() / SQUARE_SIZE)));
	}
	const int gsx = oriented ? grid.x.Nearest(gx, W, SQUARE_SIZE) : goalSquare(gx, W - 1);
	const int gsz = oriented ? grid.z.Nearest(gz, H, SQUARE_SIZE) : goalSquare(gz, H - 1);
	const int ssx = oriented ? grid.x.Start(unit->pos.x, W, SQUARE_SIZE) : goalSquare(unit->pos.x, W - 1);
	const int ssz = oriented ? grid.z.Start(unit->pos.z, H, SQUARE_SIZE) : goalSquare(unit->pos.z, H - 1);

	using KT1::Core::Move::ReachGoal;
	const bool rectangle = probe != nullptr && probe->rectangle;
	const auto goal = rectangle ? ReachGoal::Rectangle(gx, gz, probe->x1, probe->z1, fx, fz, W, H, SQUARE_SIZE)
		: ReachGoal{gsx, gsz, gsx, gsz};
	const auto& bounds = KT1::Core::TerrainTypes::PathBounds();
	const float span = std::max(md.xsize, md.zsize) * SQUARE_SIZE;
	const bool bounded = bounds.Applies(unit->pos.x, unit->pos.z, span);
	MoveTypes::CheckCollisionQuery collisionQuery(unit);

	ReachableFillBuffers& fb = reachableFill;
	const std::uint32_t gen = fb.Next(size_t(W) * H);
	fb.tiles.Begin(W, H, gen);

	// whether the move class can go on this square's ground, and whether something there may block it, computed once a call: footprints
	// next to each other share most squares, and most of a map has no structure near
	using KT1::Core::Move::ReachSquare;
	constexpr std::uint32_t VALUES = ReachableFillBuffers::VALUES;
	// (atomic: tiles next to each other share squares, and any thread writes the same value)
	const auto square = [&](int x, int z) {
		const size_t i = size_t(z) * W + x;
		const std::atomic_ref<std::uint32_t> known(fb.squares[i]);
		std::uint32_t s = known.load(std::memory_order_relaxed);
		if (s / VALUES != gen) {
			const ReachSquare v = CMoveMath::GetPosSpeedMod(md, x, z) <= 0.0f ? ReachSquare::Closed
				: (probe == nullptr && CMoveMath::SquareMayHoldStructure(int(i), &collisionQuery)) ? ReachSquare::Ask : ReachSquare::Open;
			s = gen * VALUES + std::uint32_t(v);
			known.store(s, std::memory_order_relaxed);
		}
		return ReachSquare(s % VALUES);
	};
	// a square the unit can stand on: every square of its footprint passable, no structure there
	const auto standableBy = [&](int sx, int sz, MoveTypes::CheckCollisionQuery& query, int thread) {
		if (oriented && (!grid.x.Fits(sx, W, SQUARE_SIZE) || !grid.z.Fits(sz, H, SQUARE_SIZE)))
			return false;
		const int x0 = sx - (fx >> 1);
		const int z0 = sz - (fz >> 1);
		if (bounded && !bounds.Fits((x0 + fx * 0.5f) * SQUARE_SIZE, (z0 + fz * 0.5f) * SQUARE_SIZE, span))
			return false;

		return KT1::Core::Move::FootprintStands(W, H, x0, z0, fx, fz, square, [&] {
			query.UpdateElevationForPos(int2{sx, sz});
			return ((CMoveMath::RangeIsBlocked(x0, x0 + fx - 1, z0, z0 + fz - 1, &query, thread) & CMoveMath::BLOCK_STRUCTURE) == 0);
		});
	};
	const auto standableUncached = [&](int sx, int sz) { return standableBy(sx, sz, collisionQuery, 0); };
	// a square of a long fill is not known yet: its tile and those round it, on all threads. They only read, and each writes its own tiles
	const auto lookAhead = [&](int sx, int sz) {
		fb.tiles.Take(sx, sz, ThreadPool::GetNumThreads() * KT1::Core::Move::ReachTiles::PER_THREAD, fb.now);
		for_mt_chunk(0, static_cast<int>(fb.now.size()), [&](const int i) {
			MoveTypes::CheckCollisionQuery query(unit);
			const int thread = ThreadPool::GetThreadNum();
			fb.tiles.Squares(fb.now[i], W, H, [&](int x, int z) {
				std::uint32_t& s = fb.memo[size_t(z) * W + x];
				if (s / VALUES != gen)
					s = gen * VALUES + std::uint32_t(standableBy(x, z, query, thread));
			});
		}, 1, 1);
	};
	const bool bestFirst = SupComSimSwitch::Get("ReachFillBestFirst", true);
	const bool inRows = way.rows && bestFirst;
	if (inRows)
		fb.rows.Begin(W, H);
	// as lookAhead, a tile's squares row by row (KT1::Core::Move::LearnTile); the tests of standableBy, those on each axis apart
	const auto rowsAhead = [&](int sx, int sz) {
		using KT1::Core::Move::ReachTiles;
		static_assert(ReachTiles::SIDE == KT1::Core::Move::ReachRows::SIDE);
		fb.tiles.Take(sx, sz, ThreadPool::GetNumThreads() * ReachTiles::PER_THREAD, fb.now);
		const int across = (W + ReachTiles::SIDE - 1) / ReachTiles::SIDE;
		for (const int t: fb.now)
			fb.rows.Touch(t / across * ReachTiles::SIDE, std::min((t / across + 1) * ReachTiles::SIDE, H) - 1);
		const auto fitsX = [&](int x) {
			const float centre = (x - (fx >> 1) + fx * 0.5f) * SQUARE_SIZE;
			return (!oriented || grid.x.Fits(x, W, SQUARE_SIZE)) && (!bounded || (centre - span >= bounds.x0 && centre + span <= bounds.x1));
		};
		const auto fitsZ = [&](int z) {
			const float centre = (z - (fz >> 1) + fz * 0.5f) * SQUARE_SIZE;
			return (!oriented || grid.z.Fits(z, H, SQUARE_SIZE)) && (!bounded || (centre - span >= bounds.z0 && centre + span <= bounds.z1));
		};
		for_mt_chunk(0, static_cast<int>(fb.now.size()), [&](const int i) {
			MoveTypes::CheckCollisionQuery query(unit);
			const int thread = ThreadPool::GetThreadNum();
			KT1::Core::Move::LearnTile(fb.rows, W, H, fb.now[i] % across * ReachTiles::SIDE, fb.now[i] / across * ReachTiles::SIDE, fx, fz, square, fitsX, fitsZ,
				[&](int x, int z) { return standableBy(x, z, query, thread); });
		}, 1, 1);
	};
	const auto know = [&](int sx, int sz) {
		if (threads && fb.tiles.Due())
			rowsAhead(sx, sz);
		if (!fb.rows.Known(sx, sz))
			fb.rows.Learn(sx, sz, standableUncached(sx, sz));
	};
	// the same answer, computed once per square and call (the diagonal test asks for a square's neighbours again)
	const auto standable = [&](int sx, int sz) {
		if (sx < 0 || sz < 0 || sx >= W || sz >= H)
			return standableUncached(sx, sz);
		if (inRows) {
			if (!fb.rows.Known(sx, sz))
				know(sx, sz);
			return fb.rows.Open(sx, sz);
		}

		std::uint32_t& s = fb.memo[size_t(sz) * W + sx];

		if (s / VALUES != gen && threads && fb.tiles.Due())
			lookAhead(sx, sz);
		if (s / VALUES != gen)
			s = gen * VALUES + std::uint32_t(standableUncached(sx, sz));
		return (s % VALUES != 0);
	};

	// A unit pushed onto a blocked start can still leave it. Never advertise the seed as a legal stop.
	const bool seedFits = standable(ssx, ssz);
	if (probe != nullptr && !rectangle && (gx < 0 || gz < 0 || gx >= W * SQUARE_SIZE || gz >= H * SQUARE_SIZE || !standable(gsx, gsz))) {
		out = {false, false, unit->pos.x, unit->pos.z, 0};
		return true;
	}
	if (pockets != nullptr) {   // the fill turned round: from the goal toward the unit
		const auto fill = [&](const auto& visit) {
			const ReachGoal back{ssx, ssz, ssx, ssz};
			const auto enter = [&](int, int, int i, std::int64_t) { visit(i); };
			if (!inRows)
				return KT1::Core::Move::BestFirstFlood(W, H, maxSquares, gsx, gsz, true, back, gen, fb.seenGen, fb.heap, standable, enter);
			fb.rows.rings.Begin(back.FarthestSq(W, H));
			return KT1::Core::Move::BestFirstRows(W, maxSquares, gsx, gsz, true, back, fb.rows, know, enter);
		};
		out = {false, !pockets->Shut(W, H, ssx, ssz, gsx, gsz, standable, fill), unit->pos.x, unit->pos.z};
		return true;
	}
	// PTH-003: keep searching for the commanded rest square. Its approach
	// offset must not break a tie between otherwise equidistant shores.
	const float clickX = ordered ? ordered->x : gx;
	const float clickZ = ordered ? ordered->z : gz;
	const float aimX = (clickX == clickX) ? std::clamp(clickX, 0.0f, float(W * SQUARE_SIZE)) : 0.0f;
	const float aimZ = (clickZ == clickZ) ? std::clamp(clickZ, 0.0f, float(H * SQUARE_SIZE)) : 0.0f;
	const auto rank = [&](int x, int z) {
		return KT1::Core::Move::ReachRank::At(grid.x.Centre(x, SQUARE_SIZE), grid.z.Centre(z, SQUARE_SIZE),
			z * W + x, aimX, aimZ, unit->pos.x, unit->pos.z);
	};
	// The open squares are the same for every unit of this key, except for one that is let through something for itself: the factory
	// it leaves, the raised deck it stands at (CMoveMath::IsNonBlocking; the query keeps the unit's own x and z), or its own
	// push-resistant body. Those fill for themselves. Synced mod option "reachfillshared" (default on; "0": every unit fills)
	const KT1::Core::Move::ReachKey key{int(md.pathType), fx, fz, oriented ? grid.x.margin : 0.0f, oriented ? grid.z.margin : 0.0f, bounded};
	const bool shares = regions != nullptr && oriented && probe == nullptr && seedFits && bestFirst && unit->exitFactoryId < 0
		&& !unit->moveType->IsPushResistant() && SupComSimSwitch::Get("ReachFillShared", true)
		&& CMoveMath::SupComRaisedPlatformAt(unit, unit->pos, std::max(mt->GetFootprintX(), mt->GetFootprintZ()) * 1.01f + SQUARE_SIZE * 1.02f) == nullptr;
	if (regions != nullptr) {
		regions->last = {};
		regions->last.fits = seedFits;
		regions->last.margin = std::max(fx, fz) / 2 + 2;   // the neighbour square, and half of its footprint rounded up
	}
	if (shares) {
		if (const auto* area = regions->ShutIn(key, ssx, ssz, gsx, gsz, maxSquares)) {
			const int nearest = KT1::Core::Move::ReachRegions::Nearest(*area, W, rank);
			const int squares = int(area->squares.size());
			regions->last.region = regions->IndexOf(area);
			out = {false, false, ((nearest % W) - (fx >> 1) + fx * 0.5f) * SQUARE_SIZE, ((nearest / W) - (fz >> 1) + fz * 0.5f) * SQUARE_SIZE,
				squares, 1 + squares / KT1::Core::Move::ReachRegions::SCAN_SHARE};
			return true;
		}
	}
	if (regions != nullptr && regions->knownOnly)
		return false;
	auto closest = rank(ssx, ssz);
	const auto consider = [&](int x, int z, int& best) {
		const auto candidate = rank(x, z);
		if (rectangle) {
			if (best < 0 || goal.DistanceSq(x, z) < goal.DistanceSq(best % W, best / W))
				best = candidate.index;
			return;
		}
		if (((ordered || probe) && x == gsx && z == gsz) || best < 0 || candidate.Before(closest)) {
			closest = candidate;
			best = candidate.index;
		}
	};

	if (bestFirst) {
		const auto distSq = [&](int x, int z) { return goal.DistanceSq(x, z); };
		const int start = ssz * W + ssx;

		// ties (squares as near the goal): the one nearest the unit, as the breadth-first fill found it first (its rings
		// grow from the unit: steps, then the straight distance, then the lower index). PTH-003-B: round a square lake
		// the lower index alone took the far shore, and the unit drove round to it (5.51 cells off, order 3 s late)
		const auto stepsFromStart = [&](int x, int z) { return std::max(std::abs(x - ssx), std::abs(z - ssz)); };
		const auto sqFromStart = [&](int x, int z) { return std::int64_t(x - ssx) * (x - ssx) + std::int64_t(z - ssz) * (z - ssz); };
		int best = seedFits ? start : -1;
		std::int64_t bestSq = distSq(ssx, ssz);
		int bestSteps = 0;
		std::int64_t bestStartSq = 0;
		if (regions != nullptr)
			fb.queue.push_back(start);

		const auto enter = [&](int nx, int nz, int ni, std::int64_t dSq) {
			if (regions != nullptr)
				fb.queue.push_back(ni);
			if (oriented) {
				consider(nx, nz, best);
			} else if (best < 0 || dSq <= bestSq) {
				const int st = stepsFromStart(nx, nz);
				const std::int64_t ss = sqFromStart(nx, nz);

				if (best < 0 || dSq < bestSq || st < bestSteps || (st == bestSteps && (ss < bestStartSq || (ss == bestStartSq && ni < best)))) {
					bestSq = dSq;
					best = ni;
					bestSteps = st;
					bestStartSq = ss;
				}
			}
		};
		KT1::Core::Move::FloodResult flood;
		if (inRows) {
			fb.rows.rings.Begin(goal.FarthestSq(W, H));
			flood = KT1::Core::Move::BestFirstRows(W, maxSquares, ssx, ssz, seedFits, goal, fb.rows, know, enter);
		} else {
			flood = KT1::Core::Move::BestFirstFlood(W, H, maxSquares, ssx, ssz, seedFits, goal, gen, fb.seenGen, fb.heap, standable, enter);
		}

		if (best < 0) return false;
		if (regions != nullptr && !flood.reached && !flood.limited) {
			if (shares) {
				regions->Add(key, W, fb.queue);
				regions->last.region = int(regions->Size()) - 1;
			} else {
				regions->last.squares = fb.queue;
			}
		}
		out = {flood.reached, flood.limited, ((best % W) - (fx >> 1) + fx * 0.5f) * SQUARE_SIZE,
			((best / W) - (fz >> 1) + fz * 0.5f) * SQUARE_SIZE, flood.pushed, flood.pushed};
		return true;
	}

	std::vector<int>& queue = fb.queue;
	queue.push_back(ssz * W + ssx);
	fb.seenGen[ssz * W + ssx] = gen;

	int best = seedFits ? ssz * W + ssx : -1;
	auto bestSq = goal.DistanceSq(ssx, ssz);
	bool reached = seedFits && goal.Contains(ssx, ssz);
	bool limited = false;

	for (size_t head = 0; head < queue.size() && !reached; head++) {
		if (int(head) >= maxSquares) {
			limited = true;
			break;
		}

		const int cx = queue[head] % W;
		const int cz = queue[head] / W;

		for (int dz = -1; dz <= 1 && !reached; dz++) {
			for (int dx = -1; dx <= 1; dx++) {
				if (dx == 0 && dz == 0)
					continue;

				const int nx = cx + dx;
				const int nz = cz + dz;

				if (nx < 0 || nz < 0 || nx >= W || nz >= H)
					continue;

				const int ni = nz * W + nx;

				if (fb.seenGen[ni] == gen)
					continue;

				// diagonal steps only past two open orthogonal neighbours (no corner cutting). A refused diagonal does not
				// mark the square seen: it may still be entered orthogonally from another square (PTH-004-A: the first
				// visit to a square of a gap exactly one footprint wide was a corner-cut diagonal from beside the gap,
				// which closed the gap to the fill while the planner and the move type drove through it)
				if (dx != 0 && dz != 0 && (!standable(cx + dx, cz) || !standable(cx, cz + dz)))
					continue;

				fb.seenGen[ni] = gen;

				if (!standable(nx, nz))
					continue;

				queue.push_back(ni);

				const auto dSq = goal.DistanceSq(nx, nz);

				if (oriented) {
					consider(nx, nz, best);
				} else if (best < 0 || dSq < bestSq) {
					bestSq = dSq;
					best = ni;
				}
				if (goal.Contains(nx, nz)) {
					reached = true;
					break;
				}
			}
		}
	}

	// the centre of the footprint standing on the square (an even footprint's centre is the square's corner): the
	// point a move order can reach (PTH-001-F; half a square off, the order to it stopped short)
	if (best < 0) return false;
	if (regions != nullptr && !reached && !limited)
		regions->last.squares = queue;
	out = {reached, limited, ((best % W) - (fx >> 1) + fx * 0.5f) * SQUARE_SIZE,
		((best / W) - (fz >> 1) + fz * 0.5f) * SQUARE_SIZE, int(queue.size()), int(queue.size())};
	return true;
}


/******************************************************************************/
/******************************************************************************/

/***
 * @function Spring.RequestPath
 * @param moveID integer|string
 * @param startX number
 * @param startY number
 * @param startZ number
 * @param endX number
 * @param endY number
 * @param endZ number
 * @param radius number?
 * @return userdata? path
 */
int LuaPathFinder::RequestPath(lua_State* L)
{
	const MoveDef* moveDef = nullptr;

	if (lua_israwstring(L, 1)) {
		moveDef = moveDefHandler.GetMoveDefByName(lua_tostring(L, 1));
	} else {
		const unsigned int pathType = luaL_checkint(L, 1);

		if (pathType >= moveDefHandler.GetNumMoveDefs())
			luaL_error(L, "Invalid moveID passed to RequestPath");

		moveDef = moveDefHandler.GetMoveDefByPathType(pathType);
	}

	if (moveDef == nullptr)
		return 0;

	const float3 start(luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), luaL_checkfloat(L, 4));
	const float3   end(luaL_checkfloat(L, 5), luaL_checkfloat(L, 6), luaL_checkfloat(L, 7));

	const float radius = luaL_optfloat(L, 8, 8.0f);

	const bool synced = CLuaHandle::GetHandleSynced(L);
	const int pathID = pathManager->RequestPath(nullptr, moveDef, start, end, radius, synced, true);

	if (pathID == 0)
		return 0;

	int* idPtr = (int*)lua_newuserdata(L, sizeof(int));
	luaL_getmetatable(L, "Path");
	lua_setmetatable(L, -2);

	*idPtr = pathID;
	return 1;
}



/***
 * @function Spring.InitPathNodeCostsArray
 * @param overlayIndex integer
 * @param sizeX integer
 * @param sizeZ integer
 * @return boolean success
 */
int LuaPathFinder::InitPathNodeCostsArray(lua_State* L)
{
	const unsigned int overlayIndex = luaL_checkint(L, 1);
	const unsigned int overlaySizeX = luaL_checkint(L, 2);
	const unsigned int overlaySizeZ = luaL_checkint(L, 3);
	const unsigned int syncedOverlay = CLuaHandle::GetHandleSynced(L);

	std::vector<NodeCostOverlay>& overlays = costOverlays[syncedOverlay];

	// disallow creating empty overlays
	if (overlaySizeX == 0 || overlaySizeZ == 0) {
		lua_pushboolean(L, false);
		return 1;
	}

	if (overlayIndex >= overlays.size())
		overlays.resize(std::max(overlays.size() * 2, size_t(overlayIndex)));

	NodeCostOverlay& overlay = overlays[overlayIndex];

	// disallow resizing existing overlays
	if (!overlay.Empty()) {
		lua_pushboolean(L, false);
		return 1;
	}

	overlay.Init(overlaySizeX, overlaySizeZ);

	lua_pushboolean(L, true);
	return 1;
}

/***
 * @function Spring.FreePathNodeCostsArray
 * @param overlayIndex integer
 * @return boolean success
 */
int LuaPathFinder::FreePathNodeCostsArray(lua_State* L)
{
	const unsigned int overlayIndex = luaL_checkint(L, 1);
	const unsigned int syncedOverlay = CLuaHandle::GetHandleSynced(L);

	std::vector<NodeCostOverlay>& overlays = costOverlays[syncedOverlay];

	// not an existing overlay
	if (overlayIndex >= overlays.size()) {
		lua_pushboolean(L, false);
		return 1;
	}

	NodeCostOverlay& overlay = overlays[overlayIndex];

	// not an initialized overlay, i.e. freed before
	if (overlay.Empty()) {
		lua_pushboolean(L, false);
		return 1;
	}

	// nullify the active cost-overlay if we are freeing it
	if (pathManager->GetNodeExtraCosts(syncedOverlay) == &overlay.costs[0])
		pathManager->SetNodeExtraCosts(nullptr, 1, 1, syncedOverlay);

	overlay.Clear();

	lua_pushboolean(L, true);
	return 1;
}



/***
 * @function Spring.SetPathNodeCosts
 * @param overlayIndex integer
 * @return boolean success
 */
int LuaPathFinder::SetPathNodeCosts(lua_State* L)
{
	const unsigned int overlayIndex = luaL_checkint(L, 1);
	const unsigned int syncedOverlay = CLuaHandle::GetHandleSynced(L);

	std::vector<NodeCostOverlay>& overlays = costOverlays[syncedOverlay];

	if (overlayIndex >= overlays.size()) {
		lua_pushboolean(L, false);
		return 1;
	}

	NodeCostOverlay& overlay = overlays[overlayIndex];

	if (overlay.Empty()) {
		lua_pushboolean(L, false);
		return 1;
	}

	// set the active cost-overlay to <overlay>
	lua_pushboolean(L, pathManager->SetNodeExtraCosts(&overlay.costs[0], overlay.sizex, overlay.sizez, syncedOverlay));
	return 1;
}

/***
 * @function Spring.GetPathNodeCosts
 * @param overlayIndex integer
 * @return boolean|table costs
 */
int LuaPathFinder::GetPathNodeCosts(lua_State* L)
{
	const unsigned int overlayIndex = luaL_checkint(L, 1);
	const unsigned int syncedOverlay = CLuaHandle::GetHandleSynced(L);

	std::vector<NodeCostOverlay>& overlays = costOverlays[syncedOverlay];

	if (overlayIndex >= overlays.size()) {
		lua_pushboolean(L, false);
		return 1;
	}

	NodeCostOverlay& overlay = overlays[overlayIndex];

	if (overlay.Empty()) {
		lua_pushboolean(L, false);
		return 1;
	}

	lua_createtable(L, overlay.Size(), 0);

	for (unsigned int n = 0; n < overlay.Size(); n++) {
		lua_pushnumber(L, overlay.costs[n]);
		lua_rawseti(L, -2, n + 1);
	}

	return 1;
}



/***
 * @function Spring.SetPathNodeCost
 * @param overlayIndex integer
 * @param costIndex integer 0-based index in the overlay
 * @param cost number
 * @return boolean success
 */
int LuaPathFinder::SetPathNodeCost(lua_State* L)
{
	const unsigned int overlayIndex = luaL_checkint(L, 1);
	const unsigned int costValIndex = luaL_checkint(L, 2);
	const unsigned int syncedOverlay = CLuaHandle::GetHandleSynced(L);

	std::vector<NodeCostOverlay>& overlays = costOverlays[syncedOverlay];

	if (overlayIndex >= overlays.size()) {
		lua_pushboolean(L, false);
		return 1;
	}

	NodeCostOverlay& overlay = overlays[overlayIndex];

	// non-initialized array
	if (overlay.Empty()) {
		lua_pushboolean(L, false);
		return 1;
	}

	// modify only the cost-overlay (whether it is active or not), not the PFS
	// pathManager->SetNodeExtraCost(hmx, hmz, luaL_checkfloat(L, 3), syncedOverlay);
	if (costValIndex < overlay.Size())
		overlay.costs[costValIndex] = luaL_checkfloat(L, 3);

	lua_pushboolean(L, (costValIndex < overlay.Size()));
	return 1;
}

/***
 * @function Spring.GetPathNodeCost
 * @param nodeX integer Heightmap node X coordinate
 * @param nodeZ integer Heightmap node Z coordinate
 * @return number cost
 */
int LuaPathFinder::GetPathNodeCost(lua_State* L)
{
	const unsigned int hmx = luaL_checkint(L, 1);
	const unsigned int hmz = luaL_checkint(L, 2);

	// reads from the active overlay if PathNodeStateBuffer::extraCosts != NULL
	lua_pushnumber(L, pathManager->GetNodeExtraCost(hmx, hmz, CLuaHandle::GetHandleSynced(L)));
	return 1;
}

/******************************************************************************/
/******************************************************************************/
