/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: see SupComIntIndex.h. Synced handles only (others get nothing).
//   Spring.SupComIntInit(kind, S [, cell])        bucket size S (elmos); cell: the cell rule size (nil: exact distance)
//   Spring.SupComIntPut(kind, a, id, x, z, r2, stamp [, ce])
//       circle of unit id for ally team a; r2: the bucket box radius squared (and the exact test d2 <= r2 when no cell);
//       ce: reach under the cell rule (covered when ce > 0 and d2 < ce * ce at the target cell centre)
//   Spring.SupComIntFree(kind, a, id)
//   Spring.SupComIntSweep(kind, a, stamp [, mod, rem])   drops circles whose last Put stamp differs (stamp -1: all);
//       with mod, only circles whose id % mod == rem (Lua's floored %)
//   Spring.SupComIntClear([kind])                 everything of kind (nil: all kinds)
//   Spring.SupComIntSees(kind, allyList, x, z) -> bool
//   Spring.SupComIntSeesMany(kind, allyList, xs, zs, n [, out]) -> out   out[i] = bool for (xs[i], zs[i])
//   Spring.SupComIntFacts(ids, n, ox, oy, oz, ogh, oflags) -> n   read-only facts of units ids[1..n] into the tables given:
//       position (as GetUnitPosition), ground height at (x, z) (as GetGroundHeight), flags 1 carried, 2 active (activated),
//       4 being built, 8 cloaked (isCloaked), 16 movement layer "sub" (supcomLayer); an invalid id gets nil in every table
// Any-hit answers do not depend on the order circles were stored in, so results equal the Lua index (VSees, height term 0).

#include "SupComIntIndex.h"
#include "SupComIntFacts.h"

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <istream>
#include <ostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "LuaHandle.h"
#include "Game/KT1/Core/Intel/BoxChange.h" // KT1 hook: kt1ruleslight 32
#include "Game/KT1/Host/RulesLightCheck.h" // KT1 hook: kt1ruleslight 8
#include "Game/KT1/Core/Move/SpeedChoices.h" // KT1 hook: match-wide choices between equal results
#include "Sim/Path/HAPFS/PathStateIO.h"   // supcom: the save-game Put/Get helpers (SaveState/LoadState)
#include "LuaUtils.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/SupComLayer.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

namespace {
	struct Circle { double x, z, r2, ce; int stamp; long long gx0, gx1, gz0, gz1; };
	struct Team {
		std::unordered_map<int, Circle> circles;
		std::unordered_map<long long, std::vector<int>> buckets;
	};
	// supcom (perf 2026-12-06): ver, the change numbers of the kind's buckets over the map (SupComIntIndex.h Latest)
	struct Kind {
		double S = 128.0; double cell = 0.0; std::unordered_map<int, Team> teams;
		double gridS = 0.0; long long gridW = -1, gridH = -1, gx0 = -1, gz0 = -1, nx = 0, nz = 0; std::vector<unsigned long long> ver;
	};
	std::unordered_map<std::string, Kind> kinds;
	unsigned long long gen = 0;         // the latest change number
	unsigned long long structGen = 1;   // moves when a kind is made, dropped, cleared or re-initialised, or its grid is made anew

	inline long long Key(long long gx, long long gz) { return gx * 8192 + gz; }

	// the kind's version grid: every bucket a query inside the map (one bucket of margin) can read
	void Grid(Kind& k) {
		const long long w = (long long)mapDims.mapx * SQUARE_SIZE, h = (long long)mapDims.mapy * SQUARE_SIZE;
		if (k.gridS == k.S && k.gridW == w && k.gridH == h) return;
		k.gridS = k.S; k.gridW = w; k.gridH = h;
		k.gx0 = -1; k.gz0 = -1;
		// no grid (Latest false, so no skip; Touch writes nothing) for an S below 1 elmo, not a number, or past MAX_CELLS buckets
		constexpr double MAX_CELLS = 4194304.0;   // 32 MB of change numbers per kind
		const bool ok = k.S >= 1.0 && ((double)w / k.S + 3.0) * ((double)h / k.S + 3.0) <= MAX_CELLS;
		k.nx = ok ? (long long)std::floor((double)w / k.S) + 3 : 0; k.nz = ok ? (long long)std::floor((double)h / k.S) + 3 : 0;
		k.ver.assign((size_t)(k.nx * k.nz), 0);
		++structGen;
	}

	// a change to circle c: every bucket of its box gets a new change number
	void Touch(Kind& k, const Circle& c) {
		Grid(k);
		++gen;
		const long long x0 = std::max(c.gx0, k.gx0), x1 = std::min(c.gx1, k.gx0 + k.nx - 1);
		const long long z0 = std::max(c.gz0, k.gz0), z1 = std::min(c.gz1, k.gz0 + k.nz - 1);
		for (long long gx = x0; gx <= x1; ++gx)
			for (long long gz = z0; gz <= z1; ++gz) k.ver[(size_t)((gx - k.gx0) * k.nz + (gz - k.gz0))] = gen;
	}

	Kind& Make(const std::string& name) {
		auto it = kinds.find(name);
		if (it != kinds.end()) return it->second;
		++structGen;
		return kinds[name];
	}

	void UnhookAt(Team& t, int id, long long gx, long long gz) {
		auto it = t.buckets.find(Key(gx, gz));
		if (it == t.buckets.end()) return;
		auto& v = it->second;
		for (size_t i = 0; i < v.size(); ++i) if (v[i] == id) { v[i] = v.back(); v.pop_back(); break; }
		if (v.empty()) t.buckets.erase(it);
	}

	void Unhook(Team& t, int id, const Circle& c) {
		for (long long gx = c.gx0; gx <= c.gx1; ++gx)
			for (long long gz = c.gz0; gz <= c.gz1; ++gz) UnhookAt(t, id, gx, gz);
	}

	KT1::Core::Intel::SquareSpan Span(const Circle& c) { return {c.gx0, c.gx1, c.gz0, c.gz1}; }

	// kt1ruleslight 8 with 32: id stands once in every square of c, and in none that only o has
	void CheckMoved(const Team& t, int id, const Circle& o, const Circle& c) {
		namespace Check = KT1::RulesLightCheck;
		++Check::counts.moves;
		const auto times = [&](long long gx, long long gz) {
			const auto it = t.buckets.find(Key(gx, gz));
			return it == t.buckets.end() ? 0 : (int)std::count(it->second.begin(), it->second.end(), id);
		};
		bool good = true;
		for (long long gx = c.gx0; gx <= c.gx1; ++gx)
			for (long long gz = c.gz0; gz <= c.gz1; ++gz) good = good && times(gx, gz) == 1;
		for (long long gx = o.gx0; gx <= o.gx1; ++gx)
			for (long long gz = o.gz0; gz <= o.gz1; ++gz)
				if (gx < c.gx0 || gx > c.gx1 || gz < c.gz0 || gz > c.gz1) good = good && times(gx, gz) == 0;
		if (!good && Check::Say()) LOG_L(L_ERROR, "[KT1Light] MISMATCH circle of %d moved", id);
	}

	Kind* GetKind(lua_State* L, int idx, bool create) {
		const std::string k = luaL_checkstring(L, idx);
		auto it = kinds.find(k);
		if (it != kinds.end()) return &it->second;
		return create ? &Make(k) : nullptr;
	}

	bool Synced(lua_State* L) { return CLuaHandle::GetHandleSynced(L); }

	int Init(lua_State* L) {
		if (!Synced(L)) return 0;
		Kind* k = GetKind(L, 1, true);
		const double S = luaL_checknumber(L, 2);
		const double cell = lua_isnumber(L, 3) ? lua_tonumber(L, 3) : 0.0;
		if (S != k->S) for (auto& p : k->teams) { p.second.circles.clear(); p.second.buckets.clear(); }   // boxes depend on S
		if (S != k->S || cell != k->cell) ++structGen;
		k->S = S;
		k->cell = cell;
		return 0;
	}

	void PutK(Kind* k, int a, int id, double x, double z, double r2, int stamp, double ce) {
		Team& t = k->teams[a];
		Circle c;
		c.x = x; c.z = z; c.r2 = r2; c.stamp = stamp; c.ce = ce;
		const double r = std::sqrt(c.r2), S = k->S;
		c.gx0 = (long long)std::floor((c.x - r) / S); c.gx1 = (long long)std::floor((c.x + r) / S);
		c.gz0 = (long long)std::floor((c.z - r) / S); c.gz1 = (long long)std::floor((c.z + r) / S);
		auto it = t.circles.find(id);
		if (it != t.circles.end()) {
			const Circle o = it->second;
			if (o.gx0 == c.gx0 && o.gx1 == c.gx1 && o.gz0 == c.gz0 && o.gz1 == c.gz1) {
				if (!(o.x == c.x && o.z == c.z && o.r2 == c.r2 && o.ce == c.ce)) Touch(*k, c);   // a new stamp alone answers the same
				it->second = c;
				return;
			}
			if (KT1::Core::Move::Lighter(KT1::Core::Move::RULES_CIRCLES)) {
				// the squares both boxes have keep it; the change numbers are given as below, for both whole boxes
				KT1::Core::Intel::OnlyIn(Span(o), Span(c), [&](long long gx, long long gz) { UnhookAt(t, id, gx, gz); });
				Touch(*k, o);
				it->second = c;
				KT1::Core::Intel::OnlyIn(Span(c), Span(o), [&](long long gx, long long gz) { t.buckets[Key(gx, gz)].push_back(id); });
				Touch(*k, c);
				if (KT1::Core::Move::Lighter(KT1::Core::Move::RULES_CHECK)) CheckMoved(t, id, o, c);
				return;
			}
			Unhook(t, id, o);
			Touch(*k, o);
		}
		t.circles[id] = c;
		for (long long gx = c.gx0; gx <= c.gx1; ++gx)
			for (long long gz = c.gz0; gz <= c.gz1; ++gz) t.buckets[Key(gx, gz)].push_back(id);
		Touch(*k, c);
	}

	int Put(lua_State* L) {
		if (!Synced(L)) return 0;
		Kind* k = GetKind(L, 1, true);
		const int a = luaL_checkint(L, 2), id = luaL_checkint(L, 3);
		const double x = luaL_checknumber(L, 4), z = luaL_checknumber(L, 5), r2 = luaL_checknumber(L, 6);
		const int stamp = luaL_checkint(L, 7);
		const double ce = lua_isnumber(L, 8) ? lua_tonumber(L, 8) : 0.0;
		PutK(k, a, id, x, z, r2, stamp, ce);
		return 0;
	}

	void FreeK(Kind* k, int a, int id) {
		auto ti = k->teams.find(a);
		if (ti == k->teams.end()) return;
		auto it = ti->second.circles.find(id);
		if (it == ti->second.circles.end()) return;
		Unhook(ti->second, id, it->second);
		Touch(*k, it->second);
		ti->second.circles.erase(it);
	}

	int Free(lua_State* L) {
		if (!Synced(L)) return 0;
		Kind* k = GetKind(L, 1, false);
		if (k == nullptr) return 0;
		FreeK(k, luaL_checkint(L, 2), luaL_checkint(L, 3));
		return 0;
	}

	int Sweep(lua_State* L) {
		if (!Synced(L)) return 0;
		Kind* k = GetKind(L, 1, false);
		if (k == nullptr) return 0;
		auto ti = k->teams.find(luaL_checkint(L, 2));
		if (ti == k->teams.end()) return 0;
		const int stamp = luaL_checkint(L, 3);
		Team& t = ti->second;
		const bool slice = lua_isnumber(L, 4);
		const long long mod = slice ? (long long)lua_tonumber(L, 4) : 0, rem = slice ? (long long)lua_tonumber(L, 5) : 0;
		if (stamp == -1 && !slice) { t.circles.clear(); t.buckets.clear(); ++structGen; return 0; }
		for (auto it = t.circles.begin(); it != t.circles.end(); ) {
			const bool inSlice = !slice || mod == 0 || ((((long long)it->first % mod) + mod) % mod) == rem;   // Lua's % (floored)
			if (inSlice && (stamp == -1 || it->second.stamp != stamp)) { Unhook(t, it->first, it->second); Touch(*k, it->second); it = t.circles.erase(it); }
			else ++it;
		}
		return 0;
	}

	int Clear(lua_State* L) {
		if (!Synced(L)) return 0;
		if (lua_isstring(L, 1)) kinds.erase(lua_tostring(L, 1)); else kinds.clear();
		++structGen;
		return 0;
	}

	bool SeesOne(const Kind& k, const std::vector<const Team*>& teams, double x, double z) {
		const double c = k.cell;
		if (c > 0.0) { x = (std::floor(x / c) + 0.5) * c; z = (std::floor(z / c) + 0.5) * c; }
		const long long key = Key((long long)std::floor(x / k.S), (long long)std::floor(z / k.S));
		for (const Team* t : teams) {
			auto bi = t->buckets.find(key);
			if (bi == t->buckets.end()) continue;
			for (int id : bi->second) {
				const Circle& cc = t->circles.at(id);
				const double dx = x - cc.x, dz = z - cc.z, d2 = dx * dx + dz * dz;
				if (c > 0.0) { if (cc.ce > 0.0 && d2 < cc.ce * cc.ce) return true; }
				else if (d2 <= cc.r2) return true;
			}
		}
		return false;
	}

	// SeesOne, but the circle that last showed a place near here is tried first (kt1steplight 16). Any circle that covers the point
	// gives the same yes, and one is asked only where SeesOne would have met it, so a stale or foreign hint costs time, never the answer.
	constexpr size_t HINTS = 4096;            // DESIGN: a power of two
	int* ThreadHints() {
		static thread_local std::array<int, HINTS> hints = [] { std::array<int, HINTS> a; a.fill(-1); return a; }();
		return hints.data();
	}
	template<class T> bool SeesHinted(const Kind& k, const std::vector<T>& teams, int* hints, double x, double z) {
		constexpr double NEAR = 32.0;             // DESIGN: elmos that share a hint where the kind has no cell
		const double c = k.cell, part = c > 0.0 ? c : NEAR;
		const auto px = (unsigned long long)(long long)std::floor(x / part), pz = (unsigned long long)(long long)std::floor(z / part);
		if (c > 0.0) { x = (std::floor(x / c) + 0.5) * c; z = (std::floor(z / c) + 0.5) * c; }
		const long long gx = (long long)std::floor(x / k.S), gz = (long long)std::floor(z / k.S);
		const auto covers = [&](const Circle& cc) {
			const double dx = x - cc.x, dz = z - cc.z, d2 = dx * dx + dz * dz;
			return c > 0.0 ? cc.ce > 0.0 && d2 < cc.ce * cc.ce : d2 <= cc.r2;
		};
		const unsigned long long who = teams.empty() ? 0 : (unsigned long long)(reinterpret_cast<uintptr_t>(teams.front()) >> 4);
		int& hint = hints[(size_t)((px * 73856093ull) ^ (pz * 19349663ull) ^ who) & (HINTS - 1)];
		if (hint >= 0) for (const T at : teams) {
			const Team* t = static_cast<const Team*>(at);
			const auto it = t->circles.find(hint);
			if (it == t->circles.end()) continue;
			const Circle& cc = it->second;
			if (gx >= cc.gx0 && gx <= cc.gx1 && gz >= cc.gz0 && gz <= cc.gz1 && covers(cc)) return true;
		}
		const long long key = Key(gx, gz);
		for (const T at : teams) {
			const Team* t = static_cast<const Team*>(at);
			const auto bi = t->buckets.find(key);
			if (bi == t->buckets.end()) continue;
			for (const int id : bi->second)
				if (covers(t->circles.at(id))) { hint = id; return true; }
		}
		return false;
	}

	std::vector<const Team*> listTeams;
	void Teams(lua_State* L, const Kind* k, int idx) {
		listTeams.clear();
		luaL_checktype(L, idx, LUA_TTABLE);
		if (k == nullptr) return;
		const int n = (int)lua_objlen(L, idx);
		for (int i = 1; i <= n; ++i) {
			lua_rawgeti(L, idx, i);
			const int a = lua_toint(L, -1);
			lua_pop(L, 1);
			auto ti = k->teams.find(a);
			if (ti != k->teams.end()) listTeams.push_back(&ti->second);
		}
	}

	int Sees(lua_State* L) {
		if (!Synced(L)) return 0;
		const Kind* k = GetKind(L, 1, false);
		Teams(L, k, 2);
		const double x = luaL_checknumber(L, 3), z = luaL_checknumber(L, 4);
		lua_pushboolean(L, k != nullptr && SeesOne(*k, listTeams, x, z));
		return 1;
	}

	int SeesMany(lua_State* L) {
		if (!Synced(L)) return 0;
		const Kind* k = GetKind(L, 1, false);
		Teams(L, k, 2);
		luaL_checktype(L, 3, LUA_TTABLE);
		luaL_checktype(L, 4, LUA_TTABLE);
		const int n = luaL_checkint(L, 5);
		if (!lua_istable(L, 6)) { lua_settop(L, 5); lua_createtable(L, n, 0); }
		for (int i = 1; i <= n; ++i) {
			lua_rawgeti(L, 3, i); const double x = lua_tonumber(L, -1);
			lua_rawgeti(L, 4, i); const double z = lua_tonumber(L, -1);
			lua_pop(L, 2);
			lua_pushboolean(L, k != nullptr && SeesOne(*k, listTeams, x, z));
			lua_rawseti(L, 6, i);
		}
		lua_pushvalue(L, 6);
		return 1;
	}
}

namespace {
	int Facts(lua_State* L) {
		if (!Synced(L)) return 0;
		luaL_checktype(L, 1, LUA_TTABLE);
		const int n = luaL_checkint(L, 2);
		for (int t = 3; t <= 7; ++t) luaL_checktype(L, t, LUA_TTABLE);
		for (int i = 1; i <= n; ++i) {
			lua_rawgeti(L, 1, i);
			const int id = lua_toint(L, -1);
			lua_pop(L, 1);
			const CUnit* u = unitHandler.GetUnit(id);
			if (u == nullptr) {
				for (int t = 3; t <= 7; ++t) { lua_pushnil(L); lua_rawseti(L, t, i); }
				continue;
			}
			const float3& p = u->pos;
			int flags = 0;
			if (u->GetTransporter() != nullptr) flags |= 1;
			if (u->activated) flags |= 2;
			if (u->beingBuilt) flags |= 4;
			if (u->isCloaked) flags |= 8;
			if (std::string_view(SupComLayer::Name(*u)) == "sub") flags |= 16;
			lua_pushnumber(L, p.x); lua_rawseti(L, 3, i);
			lua_pushnumber(L, p.y); lua_rawseti(L, 4, i);
			lua_pushnumber(L, p.z); lua_rawseti(L, 5, i);
			lua_pushnumber(L, CGround::GetHeightReal(p.x, p.z, true)); lua_rawseti(L, 6, i);
			lua_pushnumber(L, flags); lua_rawseti(L, 7, i);
		}
		lua_pushnumber(L, n);
		return 1;
	}
}

bool SupComIntIndex::SeesAny(const char* kind, const int* allyTeams, int n, double x, double z)
{
	const auto ki = kinds.find(kind);
	if (ki == kinds.end()) return false;
	static thread_local std::vector<const Team*> ts;   // the projectile drawer asks from several threads (DS-000265)
	ts.clear();
	for (int i = 0; i < n; ++i) {
		const auto ti = ki->second.teams.find(allyTeams[i]);
		if (ti != ki->second.teams.end()) ts.push_back(&ti->second);
	}
	if (ts.empty()) return false;
	namespace Move = KT1::Core::Move;
	if (!Move::Light(Move::LIGHT_SIGHT)) return SeesOne(ki->second, ts, x, z);
	const bool seen = SeesHinted(ki->second, ts, ThreadHints(), x, z);
	if (Move::Light(Move::LIGHT_CHECK) && seen != SeesOne(ki->second, ts, x, z)) LOG_L(L_ERROR, "[KT1Light] MISMATCH sight %s at %.2f %.2f: %d", kind, x, z, int(seen));
	return seen;
}

void SupComIntIndex::Resolve(Look& look, const char* kind, const int* allyTeams, int n)
{
	look.kind = nullptr;
	look.teams.clear();
	const auto ki = kinds.find(kind);
	if (ki == kinds.end()) return;
	look.kind = &ki->second;
	for (int i = 0; i < n; ++i) {
		const auto ti = ki->second.teams.find(allyTeams[i]);
		if (ti != ki->second.teams.end() && !ti->second.circles.empty()) look.teams.push_back(&ti->second);
	}
}

bool SupComIntIndex::SeesLook(const Look& look, Hints* hints, double x, double z)
{
	if (look.teams.empty()) return false;
	if (hints != nullptr && hints->ids.empty()) hints->ids.assign(HINTS, -1);
	return SeesHinted(*static_cast<const Kind*>(look.kind), look.teams, hints != nullptr ? hints->ids.data() : ThreadHints(), x, z);
}

void SupComIntIndex::InitC(const char* kind, double S, double cell)
{
	Kind& k = Make(kind);
	if (S != k.S) for (auto& p : k.teams) { p.second.circles.clear(); p.second.buckets.clear(); }   // boxes depend on S
	if (S != k.S || cell != k.cell) ++structGen;
	k.S = S;
	k.cell = cell;
}

void SupComIntIndex::ClearC(const char* kind) { kinds.erase(kind); ++structGen; }

void SupComIntIndex::PutC(const char* kind, int a, int id, double x, double z, double r2, int stamp, double ce)
{
	PutK(&Make(kind), a, id, x, z, r2, stamp, ce);   // a kind not yet initialised takes the defaults, as SupComIntPut
}

unsigned long long SupComIntIndex::Gen() { return gen; }
unsigned long long SupComIntIndex::StructGen() { return structGen; }

bool SupComIntIndex::Latest(Probe& p, double x, double z, unsigned long long& out)
{
	if (p.sg != structGen) {                    // the kinds again (a pointer stays good until its kind is dropped: StructGen moves)
		p.ks.assign((size_t)p.n, nullptr);
		for (int i = 0; i < p.n; ++i) {
			const auto it = kinds.find(p.names[i]);
			if (it == kinds.end()) continue;
			Grid(it->second);
			p.ks[(size_t)i] = &it->second;
		}
		p.sg = structGen;
	}
	unsigned long long best = 0;
	for (int i = 0; i < p.n; ++i) {
		const Kind* k = static_cast<const Kind*>(p.ks[(size_t)i]);
		if (k == nullptr) continue;
		double qx = x, qz = z;                   // the point and bucket SeesOne reads
		const double c = k->cell;
		if (c > 0.0) { qx = (std::floor(qx / c) + 0.5) * c; qz = (std::floor(qz / c) + 0.5) * c; }
		const long long gx = (long long)std::floor(qx / k->S) - k->gx0, gz = (long long)std::floor(qz / k->S) - k->gz0;
		if (gx < 0 || gz < 0 || gx >= k->nx || gz >= k->nz) return false;
		best = std::max(best, k->ver[(size_t)(gx * k->nz + gz)]);
	}
	out = best;
	return true;
}

void SupComIntIndex::FreeC(const char* kind, int a, int id)
{
	const auto ki = kinds.find(kind);
	if (ki != kinds.end()) FreeK(&ki->second, a, id);
}

// supcom: save games (SaveGameFullState). Kinds by name, teams and circles by id, so the bytes do not depend on hash order.
namespace {
	constexpr std::uint32_t INT_INDEX_STATE_VERSION = 1;
}

void SupComIntIndex::SaveState(std::ostream& os)
{
	using namespace HAPFS::StateIO;
	Put(os, INT_INDEX_STATE_VERSION);
	std::vector<std::string> names;
	for (const auto& p : kinds) names.push_back(p.first);
	std::sort(names.begin(), names.end());
	Put(os, std::uint64_t(names.size()));
	for (const std::string& name : names) {
		const Kind& k = kinds.at(name);
		PutVec(os, std::vector<char>(name.begin(), name.end()));
		Put(os, k.S);
		Put(os, k.cell);
		std::vector<int> teamIds;
		for (const auto& t : k.teams) teamIds.push_back(t.first);
		std::sort(teamIds.begin(), teamIds.end());
		Put(os, std::uint64_t(teamIds.size()));
		for (const int a : teamIds) {
			const Team& t = k.teams.at(a);
			std::vector<int> ids;
			for (const auto& c : t.circles) ids.push_back(c.first);
			std::sort(ids.begin(), ids.end());
			Put(os, a);
			Put(os, std::uint64_t(ids.size()));
			for (const int id : ids) {
				const Circle& c = t.circles.at(id);
				Put(os, id);
				Put(os, c.x); Put(os, c.z); Put(os, c.r2); Put(os, c.ce); Put(os, c.stamp);
			}
		}
	}
}

void SupComIntIndex::LoadState(std::istream& is)
{
	using namespace HAPFS::StateIO;
	std::uint32_t version = 0;
	Get(is, version);
	if (version != INT_INDEX_STATE_VERSION)
		throw content_error("[SupComIntIndex] save game has intel index state version " + std::to_string(version));
	kinds.clear();
	++structGen;
	std::uint64_t nk = 0;
	Get(is, nk);
	for (std::uint64_t i = 0; i < nk; ++i) {
		std::vector<char> nameChars;
		GetVec(is, nameChars);
		Kind& k = kinds[std::string(nameChars.begin(), nameChars.end())];
		Get(is, k.S);
		Get(is, k.cell);
		std::uint64_t nt = 0;
		Get(is, nt);
		for (std::uint64_t j = 0; j < nt; ++j) {
			int a = 0;
			std::uint64_t nc = 0;
			Get(is, a);
			Get(is, nc);
			k.teams[a];   // a team with no circles is kept as it was
			for (std::uint64_t n = 0; n < nc; ++n) {
				int id = 0, stamp = 0;
				double x = 0, z = 0, r2 = 0, ce = 0;
				Get(is, id);
				Get(is, x); Get(is, z); Get(is, r2); Get(is, ce); Get(is, stamp);
				PutK(&k, a, id, x, z, r2, stamp, ce);   // the same boxes as when it was put (they depend only on x, z, r2 and S)
			}
		}
	}
}

void SupComIntIndex::PushSyncedCtrl(lua_State* L)
{
	SupComIntFacts::PushSyncedCtrl(L);   // SupComIntFacts*, SupComIntSource (SupComIntFacts.cpp)
	LuaPushRawNamedCFunc(L, "SupComIntFacts", Facts);
	LuaPushRawNamedCFunc(L, "SupComIntInit", Init);
	LuaPushRawNamedCFunc(L, "SupComIntPut", Put);
	LuaPushRawNamedCFunc(L, "SupComIntFree", Free);
	LuaPushRawNamedCFunc(L, "SupComIntSweep", Sweep);
	LuaPushRawNamedCFunc(L, "SupComIntClear", Clear);
	LuaPushRawNamedCFunc(L, "SupComIntSees", Sees);
	LuaPushRawNamedCFunc(L, "SupComIntSeesMany", SeesMany);
}
