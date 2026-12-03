/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Formations (version 1), CHECK MODE ONLY. Factory rally, factory guard on a factory, formation hold and
// group guard rings (LUA-FREE S15, family GLUE; game-build docs/engine/families/GLUE.md). The four gadgets keep running
// and keep deciding; at the compare points of GLUE.md section 5 they hand this rule their inputs and their answer, the
// rule recomputes the answer with the Core (Core/Formations, Core/Rally) and counts compares and differences.
//
// Replaces:   nothing yet (no flip): LuaRules/Gadgets/ord_rally.lua, fac_guard.lua, frm_formations.lua and
//             frm_guard_rings.lua run in every mode and never stand down
// Switch:     mod option kt1_formations = "" (default: off) / check. "1" (on) is not offered: there is no native
//             behaviour; set anyway it runs as check (logged)
// Config:     none (no data/kt1/formations.json): every value is handed in by the gadget at the compare point
// Phases:     none; no events, no frame work
// State:      the compare and difference counters only (not sim state: nothing in the sync checksum)
// Writes:     none, in any mode
// Persist:    Stateless: the rule holds no sim state; the counters are a log tally (a loaded game counts from zero), and
//             every compared value comes in with the call
// Check:      each compare also goes to Host/Check (Check::Add "Formations"), so the host's [KT1CHECK] totals carry it
// Lua (synced handles only; each returns true when the native answer equals the Lua's, nothing when the rule is off):
//   Spring.KT1.Formations.GuardAllow(unit, guard, orderedFactory, hasTarget, targetFactory, targetSelf, fromLua, luaCode)
//       fac_guard AllowCommand (section 5 point 1); code 0 pass, 1 refuse, 2 assist
//   Spring.KT1.Formations.Assist(unit, f, startF, at, waiting, n0, def, waitAt, alive, ownGuard, targetQueue,
//       assistantBuilding, assistantHasBuild, targetBuilding, firstWaiting, luaAct)
//       fac_guard GameFrame look (point 5); act 0 none, 1 release, 2 ask remove, 3 give assistant, 4 wait expired
//   Spring.KT1.Formations.RallyAllow(unit, cmdID, numParams, px, pz, hasPos, fx, fz, xsize, zsize, targetValid,
//       targetFactory, fromLua, luaKeep)          ord_rally AllowCommand (point 1)
//   Spring.KT1.Formations.GroundExit(unit, facts, rally, luaOrders)   ord_rally GroundExit's order list (point 3)
//   Spring.KT1.Formations.SidePoint(unit, fx, fz, facing, points, r1x, r1z, luaX, luaZ)   ord_rally R3d (point 3)
//   Spring.KT1.Formations.EngineSteps(unit, queue, fx, fz, luaOnly)   ord_rally GroundExit's engine-steps-only return (point 3)
//   Spring.KT1.Formations.RebuildDrops(unit, queue, rallyCmds, given, fly, side, sideTag, fx, fz, luaOk, luaDrops)
//       ord_rally Rebuild, the pending exit's drop list (point 3)
//   Spring.KT1.Formations.HoldEnds(unit, cmdID, ends, positional, px, pz, mx, mz, mu, player, luaEnds)
//       frm_formations AllowCommand on a held member (point 1)
//   Spring.KT1.Formations.LagWant(unit, mx, mz, ux, uz, dx, dz, mu, sum, n, slowest, ownSpeed, luaLag, luaWant)
//       frm_formations lag boost per member per 0.2 s look (point 5)
//   Spring.KT1.Formations.TurnStep(unit, mfx, mfz, dx, dz, turnRate, luaAngle)   frm_formations rest turn (point 5)
//   Spring.KT1.Formations.GuardPlaces(target, gx, gz, mu, P, units, luaPlaces)   frm_guard_rings places (point 4)
//   Spring.KT1.Formations.Total()     logs "[KT1] Formations check: compares=N diffs=M" (the gadgets' GameOver)
// Determinism: computes only; floats in the Lua's order in Core; trig from the engine (math::cos / sin / atan2, the
//             functions the Lua's math library calls); float compares bit for bit.
// Doc:        game-build docs/engine/rules/formations.md
// KT1 lint: allow-file number-label the bare numbers are Lua argument and table positions of the bridge calls, not game values

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "Game/KT1/Core/Formations/FormationHold.h"
#include "Game/KT1/Core/Formations/GuardRings.h"
#include "Game/KT1/Core/Rally/FactoryGuard.h"
#include "Game/KT1/Core/Rally/RallyCore.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "System/Log/ILog.h"
#include "System/MathConstants.h"
#include "System/SpringMath.h"

namespace KT1 {
namespace {

namespace F = Core::Formations;
namespace R = Core::Rally;
using Num = F::Num;

constexpr const char* NAME = "Formations";
constexpr int32_t DIFF_LINES = 20;   // DESIGN: differences logged with their values; the rest only counted

enum Point : int32_t { GuardAllowPt, AssistPt, RallyAllowPt, GroundExitPt, SidePointPt, HoldEndsPt, LagWantPt, TurnStepPt, GuardPlacesPt, EngineStepsPt, RebuildDropsPt, POINTS };
constexpr std::array<const char*, POINTS> POINT_NAMES = {
	"guard_allow", "assist", "rally_allow", "ground_exit", "side_point", "hold_ends", "lag_want", "turn_step", "guard_places",
	"engine_steps", "rebuild_drops"};

bool Same(Num a, Num b) { return std::memcmp(&a, &b, sizeof(Num)) == 0; }   // bit for bit (GLUE.md section 5)

// Lua argument readers (nil / missing: the default)
Num Arg(lua_State* L, int i, Num def = 0) { return lua_isnumber(L, i) ? static_cast<Num>(lua_tonumber(L, i)) : def; }
int32_t IntArg(lua_State* L, int i, int32_t def = 0) { return lua_isnumber(L, i) ? static_cast<int32_t>(lua_tonumber(L, i)) : def; }
bool BoolArg(lua_State* L, int i) { return lua_toboolean(L, i) != 0; }
int32_t Len(lua_State* L, int t) { return lua_istable(L, t) ? static_cast<int32_t>(lua_objlen(L, t)) : 0; }
// t[k] of the table at index t (absolute)
Num Field(lua_State* L, int t, int k, Num def = 0) {
	lua_rawgeti(L, t, k);
	const Num v = lua_isnumber(L, -1) ? static_cast<Num>(lua_tonumber(L, -1)) : def;
	lua_pop(L, 1);
	return v;
}
Num Named(lua_State* L, int t, const char* k, Num def = 0) {
	lua_getfield(L, t, k);
	const Num v = lua_isnumber(L, -1) ? static_cast<Num>(lua_tonumber(L, -1)) : def;
	lua_pop(L, 1);
	return v;
}
bool NamedBool(lua_State* L, int t, const char* k) {
	lua_getfield(L, t, k);
	const bool v = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return v;
}
int Abs(lua_State* L, int i) { return (i > 0) ? i : lua_gettop(L) + i + 1; }

R::Kind KindOf(int32_t cmd) {
	switch (cmd) {
		case CMD_MOVE: return R::Kind::Move;
		case CMD_FIGHT: return R::Kind::Fight;
		case CMD_PATROL: return R::Kind::Patrol;
		case CMD_GUARD: return R::Kind::Guard;
		default: return R::Kind::Other;
	}
}
int32_t CmdOf(R::Kind k) {
	switch (k) {
		case R::Kind::Move: return CMD_MOVE;
		case R::Kind::Fight: return CMD_FIGHT;
		case R::Kind::Patrol: return CMD_PATROL;
		case R::Kind::Guard: return CMD_GUARD;
		default: return -1;
	}
}

// exit points { {side, fwd}, ... } at index t
void ReadPoints(lua_State* L, int t, std::vector<R::ExitPoint>& out) {
	out.clear();
	for (int32_t i = 1; i <= Len(L, t); ++i) {
		lua_rawgeti(L, t, i);
		const int p = lua_gettop(L);
		if (lua_istable(L, p)) out.push_back({Field(L, p, 1), Field(L, p, 2)});
		lua_pop(L, 1);
	}
}

// a unit's queue { {cmd, point, x, z, tag}, ... } at index t (Spring.GetUnitCommands, as ord_rally reads it)
void ReadQueue(lua_State* L, int t, std::vector<R::QueueEntry>& out) {
	out.clear();
	for (int32_t i = 1; i <= Len(L, t); ++i) {
		lua_rawgeti(L, t, i);
		const int o = lua_gettop(L);
		if (lua_istable(L, o)) {
			R::QueueEntry e;
			e.cmd = static_cast<int32_t>(Named(L, o, "cmd"));
			e.move = e.cmd == CMD_MOVE;
			e.waypoint = e.cmd == 39401;   // PARITY: ord_rally.lua 39401, the orders gadget's waypoint step
			e.point = NamedBool(L, o, "point");
			e.x = Named(L, o, "x");
			e.z = Named(L, o, "z");
			e.tag = static_cast<int32_t>(Named(L, o, "tag"));
			out.push_back(e);
		}
		lua_pop(L, 1);
	}
}

class Formations : public Rule {
public:
	Formations() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo i{NAME, 1, true, "none (check mode only: ord_rally, fac_guard, frm_formations, frm_guard_rings keep deciding)", false, true};
		// no sim state: see the header (Persist)
		i.persist = Core::Registry::Persist::Stateless;
		return i;
	}

	void Start() override {
		if (SwitchMode() == Mode::On) LOG("[KT1] Formations: kt1_formations=1 runs as check (no native behaviour before the flip)");
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "GuardAllow", LGuardAllow);
		LuaPushRawNamedCFunc(L, "Assist", LAssist);
		LuaPushRawNamedCFunc(L, "RallyAllow", LRallyAllow);
		LuaPushRawNamedCFunc(L, "GroundExit", LGroundExit);
		LuaPushRawNamedCFunc(L, "SidePoint", LSidePoint);
		LuaPushRawNamedCFunc(L, "EngineSteps", LEngineSteps);
		LuaPushRawNamedCFunc(L, "RebuildDrops", LRebuildDrops);
		LuaPushRawNamedCFunc(L, "HoldEnds", LHoldEnds);
		LuaPushRawNamedCFunc(L, "LagWant", LLagWant);
		LuaPushRawNamedCFunc(L, "TurnStep", LTurnStep);
		LuaPushRawNamedCFunc(L, "GuardPlaces", LGuardPlaces);
		LuaPushRawNamedCFunc(L, "Total", LTotal);
	}

private:
	long long compares[POINTS] = {};
	long long diffs[POINTS] = {};
	int32_t logged = 0;

	bool Count(int32_t point, int32_t unit, bool same, const std::string& detail) {
		++compares[point];
		if (!same) ++diffs[point];
		const std::string line = std::string(POINT_NAMES[point]) + " unit " + std::to_string(unit) + ": " + detail;
		Check::Add(NAME, 1, same ? 0 : 1, same ? nullptr : line.c_str());
		if (!same && logged < DIFF_LINES) {
			++logged;
			LOG("[KT1] Formations check diff frame %d %s", gs->GetLuaSimFrame(), line.c_str());
		}
		return same;
	}

	void LogTotal() const {
		long long n = 0, d = 0;
		std::string per;
		for (int32_t p = 0; p < POINTS; ++p) {
			n += compares[p];
			d += diffs[p];
			per += " " + std::string(POINT_NAMES[p]) + "=" + std::to_string(compares[p]) + "/" + std::to_string(diffs[p]);
		}
		LOG("[KT1] Formations check: compares=%lld diffs=%lld (point=compares/diffs:%s)", n, d, per.c_str());
	}

	static std::string Fmt(const char* f, double a = 0, double b = 0, double c = 0, double d = 0) {   // KT1 lint: allow double (printf)
		char buf[160];
		std::snprintf(buf, sizeof(buf), f, a, b, c, d);
		return buf;
	}

	static Formations* Self(lua_State* L) {
		Formations* r = static_cast<Formations*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	static int Push(lua_State* L, bool same) {
		lua_pushboolean(L, same);
		return 1;
	}

	// fac_guard AllowCommand
	static int LGuardAllow(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		R::GuardFacts f;
		f.guard = BoolArg(L, 2);
		f.orderedFactory = BoolArg(L, 3);
		f.hasTarget = BoolArg(L, 4);
		f.targetFactory = BoolArg(L, 5);
		f.targetSelf = BoolArg(L, 6);
		f.fromLua = BoolArg(L, 7);
		const int32_t lua = IntArg(L, 8);
		const int32_t native = static_cast<int32_t>(R::AllowGuard(f));
		return Push(L, r->Count(GuardAllowPt, IntArg(L, 1), native == lua, Fmt("native %.0f lua %.0f", native, lua)));
	}

	// fac_guard GameFrame, one look at one assistant (the record as it was before the look)
	static int LAssist(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		const int32_t f = IntArg(L, 2), startF = IntArg(L, 3);
		R::AssistRecord rec;
		rec.at = IntArg(L, 4);
		rec.waiting = BoolArg(L, 5);
		rec.n0 = IntArg(L, 6);
		rec.def = IntArg(L, 7);
		rec.waitAt = IntArg(L, 8);
		R::AssistFacts a;
		a.alive = BoolArg(L, 9);
		a.ownGuard = BoolArg(L, 10);
		a.targetQueue = IntArg(L, 11);
		a.assistantBuilding = BoolArg(L, 12);
		a.assistantHasBuild = BoolArg(L, 13);
		a.targetBuilding = BoolArg(L, 14);
		a.firstWaiting = IntArg(L, 15);
		const int32_t lua = IntArg(L, 16);
		const int32_t native = static_cast<int32_t>(R::AssistStep(rec, a, f, startF));
		return Push(L, r->Count(AssistPt, IntArg(L, 1), native == lua, Fmt("frame %.0f native %.0f lua %.0f", f, native, lua)));
	}

	// ord_rally AllowCommand on a factory
	static int LRallyAllow(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		R::AllowFacts a;
		a.factory = true;   // the gadget asks for factories only
		a.kind = KindOf(IntArg(L, 2));
		a.numParams = IntArg(L, 3, -1);
		a.px = Arg(L, 4);
		a.pz = Arg(L, 5);
		a.hasPosition = BoolArg(L, 6);
		a.fx = Arg(L, 7);
		a.fz = Arg(L, 8);
		a.xsize = IntArg(L, 9);
		a.zsize = IntArg(L, 10);
		a.targetValid = BoolArg(L, 11);
		a.targetFactory = BoolArg(L, 12);
		a.fromLua = BoolArg(L, 13);
		const bool lua = BoolArg(L, 14);
		const bool native = R::AllowRally(a) == R::Allow::Keep;
		return Push(L, r->Count(RallyAllowPt, IntArg(L, 1), native == lua, Fmt("cmd %.0f keep native %.0f lua %.0f", IntArg(L, 2), native, lua)));
	}

	// ord_rally GroundExit: facts { fx, fz, facing, facX, facZ, unitX, unitZ, points, rest, restX, restZ, restFacing,
	// exitSide, exitFwd }, rally { {cmd, x, y, z, target, valid}, ... } or nil, luaOrders { {cmd, x, z, target, shift, internal}, ... }
	static int LGroundExit(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr || !lua_istable(L, 2)) return 0;
		const int t = Abs(L, 2);
		std::vector<R::ExitPoint> points;
		lua_getfield(L, t, "points");
		ReadPoints(L, Abs(L, -1), points);
		lua_pop(L, 1);
		std::vector<R::RallyOrder> rally;
		std::vector<uint8_t> valid;
		const int rt = Abs(L, 3);
		for (int32_t i = 1; i <= Len(L, rt); ++i) {
			lua_rawgeti(L, rt, i);
			const int o = lua_gettop(L);
			R::RallyOrder ro;
			ro.kind = KindOf(static_cast<int32_t>(Named(L, o, "cmd")));
			ro.point = NamedBool(L, o, "point");
			ro.x = Named(L, o, "x");
			ro.y = Named(L, o, "y");
			ro.z = Named(L, o, "z");
			ro.target = static_cast<R::UnitId>(Named(L, o, "target", -1));
			rally.push_back(ro);
			valid.push_back(NamedBool(L, o, "valid") ? 1 : 0);
			lua_pop(L, 1);
		}
		std::unique_ptr<bool[]> gvb(new bool[valid.size() + 1]);   // std::span<const bool> needs contiguous bools
		for (size_t i = 0; i < valid.size(); ++i) gvb[i] = valid[i] != 0;
		R::GroundExitFacts f;
		f.fx = Named(L, t, "fx");
		f.fz = Named(L, t, "fz");
		f.facing = static_cast<int32_t>(Named(L, t, "facing"));
		f.facXsize = static_cast<int32_t>(Named(L, t, "facX"));
		f.facZsize = static_cast<int32_t>(Named(L, t, "facZ"));
		f.unitXsize = static_cast<int32_t>(Named(L, t, "unitX"));
		f.unitZsize = static_cast<int32_t>(Named(L, t, "unitZ"));
		f.points = points;
		f.rally = rally;
		f.guardValid = std::span<const bool>(gvb.get(), valid.size());
		f.rest = NamedBool(L, t, "rest");
		f.restX = Named(L, t, "restX");
		f.restZ = Named(L, t, "restZ");
		f.restFacing = static_cast<int32_t>(Named(L, t, "restFacing"));
		f.exitSide = Named(L, t, "exitSide", 4);   // DESIGN: ord_rally.lua `GV.EXIT_SIDE or 4`, map units
		f.exitFwd = Named(L, t, "exitFwd", 4);     // DESIGN: ord_rally.lua `GV.EXIT_FWD or 4`, map units
		std::vector<R::ExitOrder> out;
		R::GroundExit(f, out);
		const int lt = Abs(L, 4);
		const int32_t n = Len(L, lt);
		const int32_t unit = IntArg(L, 1);
		bool same = n == static_cast<int32_t>(out.size());
		std::string detail = Fmt("orders native %.0f lua %.0f", static_cast<double>(out.size()), n);   // KT1 lint: allow double (printf)
		for (int32_t i = 1; same && i <= n; ++i) {
			lua_rawgeti(L, lt, i);
			const int o = lua_gettop(L);
			const R::ExitOrder& e = out[static_cast<size_t>(i - 1)];
			const int32_t cmd = static_cast<int32_t>(Named(L, o, "cmd"));
			bool ok = cmd == CmdOf(e.order.kind) && NamedBool(L, o, "shift") == e.shift && NamedBool(L, o, "internal") == e.internal;
			if (e.order.point) ok = ok && Same(Named(L, o, "x"), e.order.x) && Same(Named(L, o, "z"), e.order.z);
			else ok = ok && static_cast<int32_t>(Named(L, o, "target", -1)) == e.order.target;
			if (!ok) {
				same = false;
				detail = Fmt("order %.0f: native cmd %.0f x %.9g z %.9g", i, CmdOf(e.order.kind), e.order.x, e.order.z)
					+ Fmt(" lua cmd %.0f x %.9g z %.9g", cmd, Named(L, o, "x"), Named(L, o, "z"));
			}
			lua_pop(L, 1);
		}
		return Push(L, r->Count(GroundExitPt, unit, same, detail));
	}

	// ord_rally GroundExit's early return: queue { {cmd, point, x, z, tag}, ... }, fx, fz, luaOnly (true: the engine's steps only)
	static int LEngineSteps(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		std::vector<R::QueueEntry> q;
		ReadQueue(L, Abs(L, 2), q);
		std::vector<R::QueuedView> v;
		for (const R::QueueEntry& c: q) v.push_back({c.move, c.point, c.x, c.z});
		const bool native = R::EngineStepsOnly(v, Arg(L, 3), Arg(L, 4));
		const bool lua = BoolArg(L, 5);
		return Push(L, r->Count(EngineStepsPt, IntArg(L, 1), native == lua,
			Fmt("queue %.0f only native %.0f lua %.0f", static_cast<double>(q.size()), native, lua)));   // KT1 lint: allow double (printf)
	}

	// ord_rally Rebuild (the pending exit's drops): queue as EngineSteps, rallyCmds { cmd, ... }, given, fly, side,
	// sideTag (nil: none), fx, fz, luaOk, luaDrops { tag, ... }
	static int LRebuildDrops(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		std::vector<R::QueueEntry> q;
		ReadQueue(L, Abs(L, 2), q);
		std::vector<int32_t> cmds;
		const int ct = Abs(L, 3);
		for (int32_t i = 1; i <= Len(L, ct); ++i) cmds.push_back(static_cast<int32_t>(Field(L, ct, i)));
		std::vector<int32_t> drop;
		const bool ok = R::RebuildDrops(q, cmds, IntArg(L, 4), BoolArg(L, 5), BoolArg(L, 6), lua_isnumber(L, 7) != 0, IntArg(L, 7),
			Arg(L, 8), Arg(L, 9), drop);
		const bool luaOk = BoolArg(L, 10);
		const int dt = Abs(L, 11);
		const int32_t n = Len(L, dt);
		bool same = ok == luaOk && n == static_cast<int32_t>(drop.size());
		std::string detail = Fmt("ok native %.0f lua %.0f drops native %.0f lua %.0f", ok, luaOk, static_cast<double>(drop.size()), n);   // KT1 lint: allow double (printf)
		for (int32_t i = 1; same && i <= n; ++i) {
			const int32_t lt = static_cast<int32_t>(Field(L, dt, i));
			if (lt != drop[static_cast<size_t>(i - 1)]) {
				same = false;
				detail = Fmt("drop %.0f: native tag %.0f lua tag %.0f", i, drop[static_cast<size_t>(i - 1)], lt);
			}
		}
		return Push(L, r->Count(RebuildDropsPt, IntArg(L, 1), same, detail));
	}

	// ord_rally UnitFromFactory (air and naval): R3d's side point
	static int LSidePoint(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		std::vector<R::ExitPoint> points;
		ReadPoints(L, Abs(L, 5), points);
		R::RallyOrder first;
		first.point = true;
		first.x = Arg(L, 6);
		first.z = Arg(L, 7);
		Num x = 0, z = 0;
		const bool has = R::SidePoint(Arg(L, 2), Arg(L, 3), IntArg(L, 4), points, first, x, z);
		const Num lx = Arg(L, 8), lz = Arg(L, 9);
		const bool same = has && Same(x, lx) && Same(z, lz);
		return Push(L, r->Count(SidePointPt, IntArg(L, 1), same, Fmt("native %.9g,%.9g lua %.9g,%.9g", x, z, lx, lz)));
	}

	// frm_formations AllowCommand on a held member
	static int LHoldEnds(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		F::HoldRecord m;
		m.x = Arg(L, 7);
		m.z = Arg(L, 8);
		const bool native = F::OrderEndsHold(BoolArg(L, 3), BoolArg(L, 4), Arg(L, 5), Arg(L, 6), m, Arg(L, 9, 8), BoolArg(L, 10));
		const bool lua = BoolArg(L, 11);
		return Push(L, r->Count(HoldEndsPt, IntArg(L, 1), native == lua, Fmt("cmd %.0f ends native %.0f lua %.0f", IntArg(L, 2), native, lua)));
	}

	// frm_formations lag boost: the member's lag (from its slot and position) and the speed it wants
	static int LLagWant(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		F::HoldRecord m;
		m.x = Arg(L, 2);
		m.z = Arg(L, 3);
		const Num lag = F::Lag(m, Arg(L, 4), Arg(L, 5), Arg(L, 6), Arg(L, 7), Arg(L, 8, 8));
		const int32_t n = IntArg(L, 10);
		const Num luaLag = Arg(L, 13), luaWant = Arg(L, 14);
		// the want from the Lua's own lag and sum, so one difference in a lag is not counted again in every want
		const Num want = (n > 0) ? F::LagWant(luaLag, Arg(L, 9), n, Arg(L, 11), Arg(L, 12)) : Arg(L, 11);
		const bool same = Same(lag, luaLag) && Same(want, luaWant);
		return Push(L, r->Count(LagWantPt, IntArg(L, 1), same, Fmt("lag native %.9g lua %.9g want native %.9g lua %.9g", lag, luaLag, want, luaWant)));
	}

	// frm_formations rest turn: the heading set this frame
	static int LTurnStep(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr) return 0;
		const Num want = math::atan2(Arg(L, 2), Arg(L, 3));   // the Lua's math.atan2(m.fx, m.fz)
		const Num have = math::atan2(Arg(L, 4), Arg(L, 5));   // math.atan2(dx, dz)
		const Num a = F::TurnStep(want, have, Arg(L, 6));
		const Num lua = Arg(L, 7);
		return Push(L, r->Count(TurnStepPt, IntArg(L, 1), Same(a, lua), Fmt("angle native %.9g lua %.9g", a, lua)));
	}

	// frm_guard_rings GameFrame: P { first_ring, ring_places, squeeze, spacing_extra }; units { {id, x, z, fp}, ... } in
	// ascending id; luaPlaces { [i] = {dx, dz} or false }
	static int LGuardPlaces(lua_State* L) {
		Formations* r = Self(L);
		if (r == nullptr || !lua_istable(L, 5) || !lua_istable(L, 6) || !lua_istable(L, 7)) return 0;
		const int target = IntArg(L, 1);
		const Num gx = Arg(L, 2), gz = Arg(L, 3), mu = Arg(L, 4, 8);
		const int pt = Abs(L, 5), ut = Abs(L, 6), lt = Abs(L, 7);
		F::GuardValues P;
		P.firstRing = static_cast<int32_t>(Named(L, pt, "first_ring", 1));
		P.ringPlaces = static_cast<int32_t>(Named(L, pt, "ring_places", 6));
		P.squeeze = Named(L, pt, "squeeze");
		P.spacingExtra = Named(L, pt, "spacing_extra");
		std::vector<F::GuardUnit> units;
		std::vector<Num> fps;
		for (int32_t i = 1; i <= Len(L, ut); ++i) {
			lua_rawgeti(L, ut, i);
			const int o = lua_gettop(L);
			units.push_back({static_cast<F::UnitId>(Field(L, o, 1)), Field(L, o, 2), Field(L, o, 3)});
			fps.push_back(Field(L, o, 4));
			lua_pop(L, 1);
		}
		std::vector<F::RingPlace> places;
		F::Places(fps, P, places);
		std::vector<Num> cosA(places.size()), sinA(places.size());
		for (size_t i = 0; i < places.size(); ++i) {
			const Num a = places[i].angle * math::DEG_TO_RAD;   // the Lua's math.rad
			cosA[i] = math::cos(a);
			sinA[i] = math::sin(a);
		}
		std::vector<F::GuardPlace> out;
		F::ChoosePlaces(places, cosA, sinA, gx, gz, units, mu, out);
		bool all = true;
		for (size_t i = 0; i < out.size(); ++i) {
			lua_rawgeti(L, lt, static_cast<int>(i + 1));
			const int o = lua_gettop(L);
			const bool luaHas = lua_istable(L, o);
			const Num ldx = luaHas ? Field(L, o, 1) : 0, ldz = luaHas ? Field(L, o, 2) : 0;
			lua_pop(L, 1);
			const F::GuardPlace& g = out[i];
			const bool has = g.place >= 0;
			const bool same = has == luaHas && (!has || (Same(g.dx, ldx) && Same(g.dz, ldz)));
			all = r->Count(GuardPlacesPt, g.unit, same,
				Fmt("target %.0f place native %.9g,%.9g", target, g.dx, g.dz) + Fmt(" lua %.9g,%.9g", ldx, ldz) + (has == luaHas ? "" : " (one side has none)")) && all;
		}
		return Push(L, all);
	}

	static int LTotal(lua_State* L) {
		Formations* r = Self(L);
		if (r != nullptr) r->LogTotal();
		return 0;
	}
};

} // namespace

// ORDER: 4700, no phase (Lua calls only); DESIGN: a free order after EconomyRules (4640)
KT1_REGISTER_SYSTEM(Formations, 4700, Formations)

} // namespace KT1
