/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitCap Core (LUA-FREE S27 M3; game-build docs/engine/families/MATCH.md): the unit cap of mch_cap.lua (MCH-003 v3
// as the Lua cites it), the cap share of mch_logic.lua L.CapShare and the score totals of mch_score.lua (SCO-001 v1).
// Engine-free: the rule hands in what the engine knows through World. Numbers as the Lua's: lua_Number is float, a cap
// of math.huge is +inf, counts are whole numbers far below float's exact range.

#ifndef KT1_UNIT_CAP_CORE_H
#define KT1_UNIT_CAP_CORE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"

namespace KT1::Core::UnitCap {

using N = DetMath::LuaNumber;
constexpr int32_t NO_GAIA = -1;   // DESIGN: Lua returns nil when Gaia is disabled
inline N Huge() { return std::numeric_limits<N>::infinity(); }
// Cap cost (port leaf 15-092, PARITY:GetArmyUnitCostTotal): each unit counts by its kind's cap cost, 1 unless the def says
// otherwise (walls 0.1 in the original). Sums are kept in thousandths so ten walls make exactly one unit.
constexpr int32_t MILLI = 1000;          // DESIGN: fixed point of the cap cost sums
constexpr int32_t UNIT_COST = MILLI;     // PARITY:CapCost: the blueprint default, one unit
inline int32_t ToMilli(N v) { return static_cast<int32_t>(std::lround(double(v) * MILLI)); }

// What only the engine knows, asked when the Lua asks it.
struct World {
	std::function<std::vector<int32_t>(int32_t team)> allyTeams;   // Spring.GetTeamList(allyTeam of team), in its order
	std::function<int32_t(int32_t team)> recount;                  // the team's counted, living units' cap cost in MILLI (R1, exact)
};

// A producer refused at the cap (R3): an order it was asked to start, put back when the count falls. A producer has one row for
// each different order, in the order of their first refusal.
struct Wait {
	int32_t def = 0;
	bool hasPos = false;
	N x = 0, y = 0, z = 0;
	int32_t facing = 0;
	int32_t n = 0;
	bool restored = false;
	int32_t since = -1;
	int32_t restoredAt = -1;

	bool SameOrder(const Wait& o) const {
		return def == o.def && hasPos == o.hasPos && (!hasPos || (x == o.x && z == o.z && facing == o.facing));
	}
};

class Cap {
public:
	int32_t gaia = NO_GAIA;
	int32_t lastRestoreUnit = -1, lastRestoreFrame = -1;
	bool enforced = false;
	bool strict = true;          // script spawns refused over the cap (mch_spawn_free=1 clears it)
	bool commonMode = false;     // army_control = common: one cap for the allyteam, kept at its first team
	bool bypass = false;         // the game's own handovers
	std::set<int32_t> exempt;    // defIDs with customParams.cap_exempt = "1"
	std::map<int32_t, int32_t> costMilli;   // [defID] cap cost in MILLI where it is not UNIT_COST (customParams.cap_cost)
	std::map<int32_t, N> cap;    // [team] (the leader's in common mode)
	std::map<int32_t, int32_t> counted;   // [unitID] = team counted for
	std::map<int32_t, int32_t> unitMilli; // [unitID] = cap cost it was counted with
	std::map<int32_t, int32_t> count;     // [team] cap cost sum in MILLI
	std::map<int32_t, std::vector<Wait>> waiting;   // [producer unitID]; no empty row lists

	int32_t CostMilli(int32_t def) const {
		if (exempt.count(def) != 0) return 0;
		const auto it = costMilli.find(def);
		return it == costMilli.end() ? UNIT_COST : it->second;
	}
	bool IsCounted(int32_t def) const { return CostMilli(def) > 0; }
	void SetCost(int32_t def, N cost) {
		const int32_t m = std::max(0, ToMilli(cost));
		if (m == UNIT_COST) costMilli.erase(def); else costMilli[def] = m;
	}

	std::vector<int32_t> Group(const World& w, int32_t team) const {
		if (!commonMode) return {team};
		return w.allyTeams(team);
	}
	int32_t Leader(const World& w, int32_t team) const {
		const std::vector<int32_t> g = Group(w, team);
		return g.empty() ? -1 : g[0];   // the Lua: nil, then cap[nil] is nil -> huge
	}
	N Count(const World& w, int32_t team) const { return N(CountMilli(w, team)) / N(MILLI); }
	int32_t CountMilli(const World& w, int32_t team) const {
		int32_t n = 0;
		for (const int32_t t : Group(w, team)) {
			const auto it = count.find(t);
			if (it != count.end()) n += it->second;
		}
		return n;
	}
	N CapOf(const World& w, int32_t team) const {
		const auto it = cap.find(Leader(w, team));
		return it == cap.end() ? Huge() : it->second;
	}
	// PARITY:CanBuild: refused when the cost total plus the new unit's cap cost would pass the cap. `extra` more whole
	// units on top (the Lua's AtCap(team, extra)); need = the new unit's cost in MILLI, one unit by default.
	bool AtCap(const World& w, int32_t team, int32_t extra = 0, int64_t need = UNIT_COST) {
		if (!enforced || team == gaia) return false;
		const N c = CapOf(w, team);
		if (std::isinf(c) && c > 0) return false;
		const int64_t limit = std::llround(double(c) * MILLI);
		const auto over = [&] { return int64_t(CountMilli(w, team)) + int64_t(extra) * MILLI + need > limit; };
		if (!over()) return false;
		for (const int32_t t : Group(w, team)) count[t] = w.recount(t);   // near the cap: count exactly
		return over();
	}
	// What an army has used of its cap, by cap cost, and that cap; false when it has none (PARITY:DS-000216).
	bool Use(const World& w, int32_t team, N& used, N& limit) const {
		if (!enforced || team == gaia) return false;
		const N c = CapOf(w, team);
		if (std::isinf(c)) return false;
		used = Count(w, team);
		limit = c;
		return true;
	}
	void SetCap(const World& w, int32_t team, N n) { cap[Leader(w, team)] = n; }

	// Initialize: caps of every non-gaia team, and the units already in the world.
	void Start(const std::vector<int32_t>& teams, bool hasCap, N c) {
		enforced = hasCap;
		for (const int32_t t : teams) if (t != gaia) cap[t] = hasCap ? c : Huge();
	}
	// 15-007: the lobby has already collapsed human teammates onto one engine team.
	// Each additional starting player brings their own cap to that army.
	void MergePlayerCaps(const World& w, const std::vector<int32_t>& players, N perPlayer) {
		if (!commonMode || !enforced) return;
		std::set<int32_t> credited;
		for (const int32_t team : players) {
			if (team == gaia || !cap.contains(team)) continue;
			const int32_t leader = Leader(w, team);
			if (!credited.insert(leader).second) cap.at(leader) += perPlayer;
		}
	}
	void Created(int32_t u, int32_t def, int32_t team) {
		if (IsCounted(def) && team != gaia) Count1(u, def, team);
	}
	void Destroyed(int32_t u) {
		Uncount(u);
		waiting.erase(u);
	}
	void Given(int32_t u, int32_t def, int32_t newTeam) {
		Uncount(u);
		if (IsCounted(def) && newTeam != gaia) Count1(u, def, newTeam);
	}

	// AllowUnitCreation. flagged: the producer's mch_cap_wait param goes to 1 (true) or back to 0 (cleared).
	// keep (BLD-004 v6 J, MCH-003 R3): a mobile builder's order stays in its queue and the builder waits; no row is kept for it
	struct CreateAnswer { bool allow = true; bool flagWait = false; bool clearWait = false; bool keep = false; };
	CreateAnswer AllowCreation(const World& w, int32_t def, int32_t builder, int32_t team, bool hasPos, N x, N y, N z,
		int32_t facing, int32_t frame, bool keep = false) {
		CreateAnswer a;
		if (!enforced || !IsCounted(def) || team == gaia) return a;
		if (AtCap(w, team, 0, CostMilli(def))) {
			if (builder >= 0 && keep) {   // the order stays where it is: the builder asks again until the cap frees
				a.allow = false;
				a.keep = true;
				return a;
			}
			if (builder >= 0) {
				Wait asked;
				asked.def = def; asked.hasPos = hasPos; asked.x = x; asked.y = y; asked.z = z; asked.facing = facing;
				a.flagWait = Pending(builder) == 0;
				std::vector<Wait>& rows = waiting[builder];
				auto row = std::find_if(rows.begin(), rows.end(), [&](const Wait& r) { return r.SameOrder(asked); });
				if (row == rows.end()) row = rows.insert(rows.end(), asked);
				Wait& wt = *row;
				wt.y = y;
				++wt.n; wt.restored = false;
				if (wt.since < 0) wt.since = frame;
			}
			a.allow = false;
			return a;
		}
		if (builder >= 0) {
			const auto it = waiting.find(builder);
			if (it != waiting.end()) {
				std::vector<Wait>& rows = it->second;
				Wait asked;
				asked.def = def; asked.hasPos = hasPos; asked.x = x; asked.z = z; asked.facing = facing;
				auto row = std::find_if(rows.begin(), rows.end(), [&](const Wait& r) { return r.restored && r.SameOrder(asked); });
				if (row == rows.end()) row = std::find_if(rows.begin(), rows.end(), [](const Wait& r) { return r.restored; });
				if (row != rows.end()) rows.erase(row);
				if (rows.empty()) { waiting.erase(it); a.clearWait = true; }
			}
		}
		return a;
	}
	// the producer's orders not put back yet
	int Pending(int32_t producer) const {
		const auto it = waiting.find(producer);
		return it == waiting.end() ? 0 : static_cast<int>(std::count_if(it->second.begin(), it->second.end(), [](const Wait& r) { return !r.restored; }));
	}
	// Moving within a shared army doesn't change its total. A gift and all its cargo must fit
	// together. Defeat uses the same check before bypassing the normal transfer callback.
	bool SamePool(const World& w, int32_t from, int32_t to) const {
		return commonMode && from >= 0 && Leader(w, from) == Leader(w, to);
	}
	bool FitsTransfer(const World& w, int32_t from, int32_t to, const std::vector<int32_t>& defs) {
		if (!enforced || to == gaia || SamePool(w, from, to)) return true;
		int64_t need = 0;
		for (const int32_t def : defs) need += CostMilli(def);
		return need == 0 || !AtCap(w, to, 0, need);
	}
	bool AllowTransfer(const World& w, int32_t def, int32_t newTeam, int32_t oldTeam = -1) {
		if (bypass || !enforced || !IsCounted(def) || newTeam == gaia || SamePool(w, oldTeam, newTeam)) return true;
		return !AtCap(w, newTeam, 0, CostMilli(def));
	}
	// AllowCommand CMD.CAPTURE of one unit: targetDef < 0 when the target is not valid.
	// KT1-NEXT-1317: always true, as in the original: a capture order at the cap is accepted, runs to the end and spends its
	// cost; only the transfer is refused (AllowTransfer). The original's capture task never checks the cap.
	bool AllowCapture(const World&, int32_t, int32_t) { return true; }
	// 10-078: an in-place upgrade releases its source's cap cost in the
	// same operation. Refuse a larger target before destroying the source.
	bool AllowReplacement(const World& w, int32_t from, int32_t to, int32_t team) {
		if (!enforced || !strict || bypass || team == gaia || !IsCounted(to)) return true;
		return !AtCap(w, team, 0, int64_t(CostMilli(to)) - CostMilli(from));
	}
	// Spring.CreateUnit wrapper: refused (false) over the cap.
	bool AllowSpawn(const World& w, int32_t def, int32_t team) {
		if (!(enforced && strict && !bypass && team != gaia)) return true;
		return !(def >= 0 && IsCounted(def) && AtCap(w, team, 0, CostMilli(def)));
	}

	// GameFrame: producers, in unit id order (SortedPairs), whose team is below the cap again. valid(p) is
	// Spring.ValidUnitID, teamOf(p) its team; restore(p, wait) gives the orders, before the producer is marked restored
	// (as the Lua: an AllowUnitCreation during those orders still sees it waiting). One order of a producer at a time, the first
	// refused first: the next when that one has started (its row is gone) or had `settle` frames to. Returns the producers restored.
	// PARITY:MCH-003-B a held producer asks again only every `retry` frames, counted from its order's first refusal
	std::vector<int32_t> Restores(const World& w, int32_t frame, int32_t settle, const std::function<bool(int32_t)>& valid,
		const std::function<int32_t(int32_t)>& teamOf, const std::function<void(int32_t, const Wait&)>& restore, int32_t retry = 1) {
		std::vector<int32_t> out;
		std::vector<int32_t> keys;
		for (const auto& kv : waiting) keys.push_back(kv.first);
		for (const int32_t p : keys) {
			const auto it = waiting.find(p);
			if (it == waiting.end()) continue;
			if (!valid(p)) { waiting.erase(it); continue; }
			const std::vector<Wait>& rows = it->second;
			const auto next = std::find_if(rows.begin(), rows.end(), [](const Wait& r) { return !r.restored; });
			if (next == rows.end() || (retry > 1 && (frame - next->since) % retry != 0)) continue;
			const bool held = std::any_of(rows.begin(), rows.end(), [&](const Wait& r) { return r.restored && frame - r.restoredAt < settle; });
			if (!held && !AtCap(w, teamOf(p), 0, CostMilli(next->def))) {
				const Wait copy = *next;
				restore(p, copy);
				MarkRestored(p, copy, frame);
				out.push_back(p);
			}
		}
		return out;
	}

	void MarkRestored(int32_t producer, const Wait& order, int32_t frame) {
		const auto it = waiting.find(producer);
		if (it != waiting.end()) {
			for (Wait& r : it->second) {
				if (!r.SameOrder(order)) continue;
				r.restored = true;
				r.restoredAt = frame;
			}
		}
		// An order can re-enter a gadget and destroy the producer. Do not recreate its waiting row.
		lastRestoreUnit = producer;
		lastRestoreFrame = frame;
	}

private:
	void Count1(int32_t u, int32_t def, int32_t team) {
		const int32_t m = CostMilli(def);
		counted[u] = team; unitMilli[u] = m; count[team] += m;
	}
	void Uncount(int32_t u) {
		const auto it = counted.find(u);
		if (it == counted.end()) return;
		const auto mi = unitMilli.find(u);
		const int32_t m = mi == unitMilli.end() ? UNIT_COST : mi->second;
		int32_t& c = count[it->second];
		c = std::max(0, c - m);
		counted.erase(it);
		if (mi != unitMilli.end()) unitMilli.erase(mi);
	}
};

// mch_logic L.CapShare (MCH-003 R6): remaining = { id, allied } in the Lua's order.
struct Remaining { int32_t id; bool allied; };
inline std::map<int32_t, N> CapShare(const std::string& mode, N defeatedCap, const std::vector<Remaining>& remaining) {
	std::map<int32_t, N> out;
	if (mode == "none") return out;
	std::vector<int32_t> gets;
	for (const Remaining& r : remaining) if (mode == "all" || r.allied) gets.push_back(r.id);
	if (gets.empty()) return out;
	const N each = defeatedCap / N(gets.size());   // PARITY:15-095 fractional capacity is retained by each army
	for (const int32_t id : gets) out[id] = each;
	return out;
}

// mch_score Tally (SCO-001): the additions to the team rules params, in the Lua's order. A zero is not written.
struct ScoreAdd { int32_t team; const char* key; N value; };
inline std::vector<ScoreAdd> Tally(N metalCost, N energyCost, bool commandUnit, int32_t team, bool hasAttacker,
	int32_t attackerTeam, bool enemy, N progress) {
	std::vector<ScoreAdd> out;
	const N m = metalCost * progress, e = energyCost * progress;
	auto Add = [&](int32_t t, const char* k, N v) { if (v != 0) out.push_back({t, k, v}); };
	Add(team, "mch_score_ml", m);
	Add(team, "mch_score_el", e);
	if (hasAttacker && attackerTeam != team && enemy) {
		Add(attackerTeam, "mch_score_md", m);
		Add(attackerTeam, "mch_score_ed", e);
		if (commandUnit) Add(attackerTeam, "mch_score_kills", 1);
	}
	return out;
}

} // namespace KT1::Core::UnitCap

#endif
