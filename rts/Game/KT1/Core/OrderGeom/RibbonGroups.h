/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the order ribbons' entries, incremental grouper and slots (D13, the port of game-build LuaUI/hud/orderline_geom.lua
// NewGrouper (Add, Remove, Fit), NewSlots, PatrolClosing, ExcludedTarget and hud_orderribbons' Entry legs). Engine-free.
// A group keeps its identity (a handle into the pool) while members come and go, as the Lua's group table does: its slot, its
// fan id and its place in the list (the draw order) stay with it.

#ifndef KT1_CORE_ORDERGEOM_RIBBON_GROUPS_H
#define KT1_CORE_ORDERGEOM_RIBBON_GROUPS_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonGeom.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

// one drawn leg of a unit's queue (hud_orderribbons Entry)
struct RLeg {
	int id = 0;
	Fam fam = Fam::Default;
	LuaNumber x = 0, y = 0, z = 0;
	bool hasTarget = false;      // a one-param order: its unit or feature id
	LuaNumber target = 0;
	int shape = SHAPE_DOT;
	bool build = false;
	bool closing = false;        // PatrolClosing's leg: no marker of its own
	bool centred = false;        // UI-153 R27: a formation leg drawn at its move's centre (FormationCentres)
};

struct REntry {
	int unit = -1;
	LuaNumber x = 0, z = 0;
	std::vector<RLeg> legs;
	bool factory = false;
	bool rally = false;          // the list is its rally: the fading rally line joins its points (RallyRibbon.h), not this one's ribbon
	bool hasAir = false;         // an aircraft: its flight height (capped) in air
	LuaNumber air = 0;
	int defId = 0;
	bool sel = false;            // selected when read (re-keyed on a selection change)
	int group = -1;              // its group's handle
	int skip = 0;                // bug-queue-lines: the group path's legs this member has already passed (its legs are the tail)
};

// GEOM.PatrolClosing (UI-153 v6 R12): a queue ending in two or more patrol points also closes back to the first of them
inline bool PatrolClosing(const std::vector<RLeg>& legs, RLeg& out) {
	constexpr int PATROL = 15;   // CMD.PATROL
	const RLeg* first = nullptr;
	int run = 0;
	for (int i = static_cast<int>(legs.size()) - 1; i >= 0; --i) {
		if (legs[i].id != PATROL || legs[i].closing) break;
		first = &legs[i];
		run += 1;
	}
	if (run < 2) return false;
	const RLeg& last = legs.back();
	out = RLeg{};
	out.id = last.id; out.fam = last.fam; out.x = first->x; out.y = first->y; out.z = first->z; out.shape = first->shape; out.closing = true;
	return true;
}

// UI-153 R27: the queue is a whole patrol loop: two or more patrol points and PatrolClosing's leg, nothing else
inline bool PatrolLoop(const std::vector<RLeg>& legs) {
	constexpr int PATROL = 15;   // CMD.PATROL
	if (legs.size() < 3 || !legs.back().closing) return false;
	for (size_t i = 0; i + 1 < legs.size(); ++i) if (legs[i].id != PATROL || legs[i].closing) return false;
	return true;
}

// UI-153 R27: how far the patrol loop a is turned from loop b (a's point (i + turn) % points lies at b's point i): the turn
// that puts the points nearest; 0 when they are not two loops of the same size
inline size_t LoopTurn(const std::vector<RLeg>& a, const std::vector<RLeg>& b, const Pow& pw) {
	if (a.size() != b.size() || !PatrolLoop(a) || !PatrolLoop(b)) return 0;
	const size_t m = a.size() - 1;
	size_t best = 0;
	LuaNumber bestD = HUGE_VALF;
	for (size_t r = 0; r < m; ++r) {
		LuaNumber d = 0;
		for (size_t i = 0; i < m; ++i) d = d + pw.Sq(a[(i + r) % m].x - b[i].x) + pw.Sq(a[(i + r) % m].z - b[i].z);
		if (d < bestD) { bestD = d; best = r; }
	}
	return best;
}

// bug-queue-lines: where the queue's closing centred patrol loop starts (its first patrol point: two or more patrol points
// and PatrolClosing's leg end the queue), LOOP_NONE: none. A unit walking to the loop and one already on it share it.
constexpr size_t LOOP_NONE = static_cast<size_t>(-1);
inline size_t LoopStart(const std::vector<RLeg>& legs) {
	constexpr int PATROL = 15;   // CMD.PATROL
	if (legs.size() < 3 || !legs.back().closing) return LOOP_NONE;
	size_t i = legs.size() - 1;
	while (i > 0 && legs[i - 1].id == PATROL && !legs[i - 1].closing) --i;
	if (legs.size() - 1 - i < 2 || !legs[i].centred) return LOOP_NONE;
	return i;
}

// bug-queue-lines: LoopTurn for the closing loops of a (from ha) and b (from hb): a's loop point (i + turn) % points lies
// at b's loop point i; 0 when the loops differ in size
inline size_t LoopTurnFrom(const std::vector<RLeg>& a, size_t ha, const std::vector<RLeg>& b, size_t hb, const Pow& pw) {
	if (ha == LOOP_NONE || hb == LOOP_NONE || a.size() - ha != b.size() - hb) return 0;
	const size_t m = a.size() - 1 - ha;
	size_t best = 0;
	LuaNumber bestD = HUGE_VALF;
	for (size_t r = 0; r < m; ++r) {
		LuaNumber d = 0;
		for (size_t i = 0; i < m; ++i) d = d + pw.Sq(a[ha + (i + r) % m].x - b[hb + i].x) + pw.Sq(a[ha + (i + r) % m].z - b[hb + i].z);
		if (d < bestD) { bestD = d; best = r; }
	}
	return best;
}

// bug-queue-lines: a patrolling unit walks to its patrol point as an internal fight (MobileCAI and BuilderCAI
// ExecutePatrol move the point to the back of the queue and put the fight to it at the front): that point is its next
// leg, so the queue's patrol run is turned to start there. legs is the drawn queue before PatrolClosing.
inline void PatrolNext(std::vector<RLeg>& legs) {
	constexpr int PATROL = 15;   // CMD.PATROL
	if (legs.size() < 2 || legs.back().id != PATROL) return;
	size_t i = legs.size() - 1;
	while (i > 0 && legs[i - 1].id == PATROL) --i;
	if (legs.size() - i >= 2) std::rotate(legs.begin() + static_cast<std::ptrdiff_t>(i), legs.end() - 1, legs.end());
}

// GEOM.ExcludedTarget (path-decals item 8): a build of a factory or a stockpiling def, a guard on a commander ("_cmd_" in its
// name, DESIGN) draw nothing
inline bool ExcludedTarget(int id, bool hasDef, bool defFactory, bool defStockpile, bool defCommander) {
	constexpr int GUARD = 25;    // CMD.GUARD
	if (!hasDef) return false;
	if (id < 0) return defFactory || defStockpile;
	if (id == GUARD) return defCommander;
	return false;
}

struct RGroup {
	struct Waypoint { LuaNumber x, z; int leg, command; };
	std::vector<int> members;    // units, in join order
	int n = 0;
	LuaNumber x = 0, z = 0;
	std::vector<RLeg> legs;      // members[0]'s legs at the mean points
	int leader = -1;             // the member nearest the centre (unit); after Add only once Settle ran
	bool leaderStale = false;    // on the grouper's list for Settle
	struct Sums {                // what the means are made of, in the members' order
		int lead = -1;           // the longest member (unit), the first of them
		LuaNumber x = 0, z = 0;
		int head = 0;            // members at the path's head
		std::vector<std::array<LuaNumber, 3>> leg;
		std::vector<int> count;
		void Add(size_t at, const RLeg& l) {
			while (at >= leg.size()) { leg.push_back({0, 0, 0}); count.push_back(0); }
			leg[at][0] = leg[at][0] + l.x; leg[at][1] = leg[at][1] + l.y; leg[at][2] = leg[at][2] + l.z;
			++count[at];
		}
	} sums;
	bool live = true;
	bool keyed = false;          // in the cell lookup
	bool released = false;       // dead and on the spare list
	std::tuple<bool, std::vector<int>, LuaNumber, LuaNumber> cell;
	// the draw side's book (hud_orderribbons Slot)
	int first = -1, cap = 0, nInst = 0;
	int gid = 0;                 // fan id, 0: none yet
	std::set<FanCell> fanCells;
	bool keySel = false;
	bool hasBox = false;
	std::vector<Waypoint> waypoints;  // centres and leg indices in the uploaded slot
	std::array<LuaNumber, 4> box{};   // waypoints' x0, z0, x1, z1
	int lines = 0, rallies = 0, pathLegs = 0;
	LuaNumber markW = 0;         // info.markW (the hover pick's radius)
	bool emitted = false;        // g.info is set
};

struct RibbonGroupLook {
	LuaNumber groupR = 64;          // DESIGN (GROUP_R)
	LuaNumber shareR = 8;           // DESIGN (SHARE_R)
	LuaNumber groupSpread = 800;    // DESIGN (GROUP_SPREAD)
	// DESIGN (PARITY): the original gives a group order one shared command and draws one node per waypoint; its units hold
	// formation offsets around that node. A member whose every leg lies within formR of the group's (mean) leg joins it, so
	// a formation's queue draws as one chain with one ring per waypoint at the formation's centre.
	LuaNumber formR = 192;
};

// GEOM.NewGrouper over entries kept by unit
class RibbonGrouper {
public:
	RibbonGroupLook look;
	std::vector<RGroup> pool;                       // handles
	std::vector<int> list;                          // live groups in the Lua list's order
	std::unordered_map<int, REntry> entries;        // unit -> its entry

	void Clear() { pool.clear(); list.clear(); entries.clear(); cells.clear(); spare.clear(); unsettled.clear(); }
	// a dead group's handle, once nothing refers to it (its queued rebuild ran): Add takes it again
	void Release(int h) { if (h >= 0 && !pool[h].live && pool[h].n == 0 && !pool[h].released) { pool[h].released = true; spare.push_back(h); } }

	// Fit: sums, the mean legs from the longest member's (bug-queue-lines: a member further along holds the path's tail and
	// adds to those legs only; one on the closing patrol loop adds its turn of the loop in the lead's order), the centre of
	// the members still at the path's head, the leader
	void Fit(RGroup& g, const Pow& pw) {
		g.n = static_cast<int>(g.members.size());
		if (g.n == 0) return;
		g.sums = {};
		const REntry* ref = &entries.at(g.members[0]);
		for (const int u : g.members) { const REntry& m = entries.at(u); if (m.legs.size() > ref->legs.size()) ref = &m; }
		g.sums.lead = ref->unit;
		const size_t ll = LoopStart(ref->legs);
		for (const int u : g.members) Sum(g, entries.at(u), *ref, ll, pw);
		Means(g, *ref);
		FindLeader(g, pw);
	}

	// the leaders of the groups that grew since: once for all the units added, not once for each
	void Settle(const Pow& pw) {
		for (const int h : unsettled) {
			RGroup& g = pool[h];
			if (g.leaderStale && g.n > 0) FindLeader(g, pw);
			g.leaderStale = false;
		}
		unsettled.clear();
	}

	// R:Add: the entry (moved in) joins a near group of its signature or starts one; returns the group's handle
	int Add(REntry e, const Pow& pw) {
		const int unit = e.unit;
		entries[unit] = std::move(e);
		REntry& en = entries[unit];
		int found = -1;
		const bool keyed = !en.legs.empty() && !en.factory;
		Key key;
		if (keyed) {
			// UI-153 R27, bug-queue-lines: a queue closing in a centred patrol loop is keyed at the loop's lowest point, the
			// same for every turn of the loop and for a unit still walking to it; any other queue at its last point, which a
			// member further along the path shares
			const RLeg* at = &en.legs.back();
			if (const size_t ls = LoopStart(en.legs); ls != LOOP_NONE) {
				at = &en.legs[ls];
				for (size_t i = ls + 1; i + 1 < en.legs.size(); ++i) {
					const RLeg& l = en.legs[i];
					if (l.x < at->x || (l.x == at->x && l.z < at->z)) at = &l;
				}
			}
			key = KeyOf(en, at->x, at->z);
			const int r = std::max(1, static_cast<int>(std::ceil(look.formR / look.groupR)));
			for (int dx = -r; dx <= r && found < 0; ++dx) {
				for (int dz = -r; dz <= r && found < 0; ++dz) {
					Key k = key;
					std::get<2>(k) = std::get<2>(key) + static_cast<LuaNumber>(dx);
					std::get<3>(k) = std::get<3>(key) + static_cast<LuaNumber>(dz);
					const auto it = cells.find(k);
					if (it == cells.end()) continue;
					for (const int h : it->second) if (pool[h].n > 0 && Near(pool[h], en, pw)) { found = h; break; }
				}
			}
		}
		if (found >= 0) {
			pool[found].members.push_back(unit);
		} else {
			if (!spare.empty()) { found = spare.back(); spare.pop_back(); pool[found] = RGroup{}; }
			else { found = static_cast<int>(pool.size()); pool.push_back(RGroup{}); }
			pool[found].members.push_back(unit);
			list.push_back(found);
			if (keyed) {
				pool[found].keyed = true;
				pool[found].cell = key;
				cells[key].push_back(found);
			}
		}
		en.group = found;
		Grow(found, en, pw);
		return found;
	}

	// R:Remove: the unit's entry leaves its group (refitted; gone from the list and the cells when empty); returns the group's
	// handle (-1: it had none). The entry itself is dropped.
	int Remove(int unit, const Pow& pw) {
		const auto it = entries.find(unit);
		if (it == entries.end()) return -1;
		const int h = it->second.group;
		if (h < 0) { entries.erase(it); return -1; }
		RGroup& g = pool[h];
		const auto m = std::find(g.members.begin(), g.members.end(), unit);
		if (m != g.members.end()) g.members.erase(m);
		it->second.group = -1;
		Fit(g, pw);                      // with the entry still readable: Fit reads only the members
		entries.erase(it);
		if (g.n == 0) {
			g.live = false;
			list.erase(std::find(list.begin(), list.end(), h));
			if (g.keyed) {
				auto& c = cells[g.cell];
				const auto ci = std::find(c.begin(), c.end(), h);
				if (ci != c.end()) c.erase(ci);
			}
		}
		return h;
	}

private:
	// the last member has just joined: its share on top of the sums, the same figures as a whole Fit gives, as long as the
	// longest member stays the same
	void Grow(int h, REntry& e, const Pow& pw) {
		RGroup& g = pool[h];
		const auto lead = g.members.size() > 1 ? entries.find(g.sums.lead) : entries.end();
		if (lead == entries.end() || e.legs.size() > lead->second.legs.size()) return Fit(g, pw);
		g.n = static_cast<int>(g.members.size());
		Sum(g, e, lead->second, LoopStart(lead->second.legs), pw);
		Means(g, lead->second);
		if (!g.leaderStale) unsettled.push_back(h);
		g.leaderStale = true;
	}

	static void Sum(RGroup& g, REntry& m, const REntry& lead, size_t ll, const Pow& pw) {
		RGroup::Sums& sums = g.sums;
		const size_t ml = ll == LOOP_NONE ? LOOP_NONE : LoopStart(m.legs);
		const bool looped = ml != LOOP_NONE && m.legs.size() - ml == lead.legs.size() - ll && ml <= ll;
		if (!looped) {
			m.skip = static_cast<int>(lead.legs.size() - std::min(lead.legs.size(), m.legs.size()));
			for (size_t i = 0; i < m.legs.size(); ++i) sums.Add(i + static_cast<size_t>(m.skip), m.legs[i]);
		} else {
			// UI-153 R27: a member's turn of the formation's patrol loop is read in the lead's order
			const size_t turn = LoopTurnFrom(m.legs, ml, lead.legs, ll, pw);
			const size_t pts = m.legs.size() - 1 - ml;
			// on the loop: its next point is the lead's loop point it walks to (none for a lead that is all the loop)
			m.skip = static_cast<int>(ml > 0 ? ll - ml : (ll == 0 ? 0 : ll + (pts - turn) % pts));
			for (size_t i = 0; i < ml; ++i) sums.Add(i + (ll - ml), m.legs[i]);
			for (size_t k = 0; k < pts; ++k) sums.Add(ll + k, m.legs[ml + (k + turn) % pts]);
			sums.Add(ll + pts, m.legs[ml + turn % pts]);   // the closing leg: back to the lead's first loop point
		}
		if (m.skip == 0) { sums.x = sums.x + m.x; sums.z = sums.z + m.z; ++sums.head; }
	}

	static void Means(RGroup& g, const REntry& lead) {
		const RGroup::Sums& sums = g.sums;
		const LuaNumber fh = static_cast<LuaNumber>(std::max(1, sums.head));
		g.x = sums.x / fh; g.z = sums.z / fh;
		g.legs.clear();
		for (size_t i = 0; i < sums.leg.size() && i < lead.legs.size(); ++i) {
			RLeg l = lead.legs[i];
			const LuaNumber fn = static_cast<LuaNumber>(std::max(1, sums.count[i]));
			l.x = sums.leg[i][0] / fn; l.y = sums.leg[i][1] / fn; l.z = sums.leg[i][2] / fn;
			g.legs.push_back(l);
		}
	}

	void FindLeader(RGroup& g, const Pow& pw) const {
		LuaNumber best = HUGE_VALF;
		for (const int u : g.members) {
			const REntry& m = entries.at(u);
			const LuaNumber d = pw.Sq(m.x - g.x) + pw.Sq(m.z - g.z);
			if (d < best) { best = d; g.leader = u; }
		}
	}

	using Key = std::tuple<bool, std::vector<int>, LuaNumber, LuaNumber>;   // (air, the order ids), floor(x / R), floor(z / R)
	std::map<Key, std::vector<int>> cells;
	std::vector<int> spare;                         // released handles
	std::vector<int> unsettled;                     // groups whose leader Settle has yet to find

	Key KeyOf(const REntry& e, LuaNumber x, LuaNumber z) const {
		std::vector<int> sig{e.legs.back().id};   // bug-queue-lines: the last order only, which a member further along shares
		return Key{e.hasAir, std::move(sig), std::floor(x / look.groupR), std::floor(z / look.groupR)};
	}

	bool Near(const RGroup& g, const REntry& e, const Pow& pw) const {
		// UI-153 R27: one formation move is one line however far its members spread
		const bool formation = !e.legs.empty() && !g.legs.empty() && e.legs[0].centred && g.legs[0].centred;
		if (!formation && pw.Sq(e.x - g.x) + pw.Sq(e.z - g.z) > pw.Sq(look.groupSpread)) return false;
		const auto same = [&](const RLeg& a, const RLeg& l) {
			if (pw.Sq(a.x - l.x) + pw.Sq(a.z - l.z) > pw.Sq(std::max(look.shareR, look.formR))) return false;
			return a.hasTarget == l.hasTarget && (!l.hasTarget || a.target == l.target);
		};
		// UI-153 R27: a formation patrol is one loop whichever point each member walks to now (the patrol moves a reached
		// point to the back of the queue, so the members' queues are the same loop turned). bug-queue-lines: a member still
		// walking to the loop shares it too; the legs before the loop are matched from the loop back.
		const size_t el = LoopStart(e.legs), gl = LoopStart(g.legs);
		if (formation && el != LOOP_NONE && gl != LOOP_NONE && e.legs.size() - el == g.legs.size() - gl) {
			const size_t m = e.legs.size() - 1 - el;   // the loop's points, without the closing leg
			bool loop = false;
			for (size_t r = 0; r < m && !loop; ++r) {
				size_t i = 0;
				while (i < m && same(e.legs[el + (i + r) % m], g.legs[gl + i])) ++i;
				loop = i == m;
			}
			if (!loop) return false;
			const size_t n = std::min(el, gl);
			for (size_t k = 0; k < n; ++k) {
				const RLeg& a = e.legs[el - n + k];
				const RLeg& l = g.legs[gl - n + k];
				if (a.id != l.id || a.closing != l.closing || !same(a, l)) return false;
			}
			return true;
		}
		// bug-queue-lines (PARITY: the original draws a group's shared queue once): members part way along one path hold its
		// tail, so the queues are matched from their last points back
		const size_t n = std::min(e.legs.size(), g.legs.size());
		if (n == 0) return e.legs.empty() && g.legs.empty();
		const size_t ea = e.legs.size() - n, ga = g.legs.size() - n;
		for (size_t k = 0; k < n; ++k) {
			const RLeg& a = e.legs[ea + k];
			const RLeg& l = g.legs[ga + k];
			if (a.id != l.id || a.closing != l.closing || !same(a, l)) return false;
		}
		return true;
	}
};

// GEOM.NewSlots: power-of-two slots over [0, max); a freed slot goes on its size's free list (taken last in, first out)
class RibbonSlots {
public:
	explicit RibbonSlots(int max = 16384) : max(max) {}
	int high = 0;
	// first instance and the capacity; false when full
	bool Alloc(int n, int& first, int& cap) {
		cap = 8;
		while (cap < n) cap *= 2;
		auto& list = free[cap];
		if (!list.empty()) {
			first = list.back();
			list.pop_back();
		} else if (high + cap <= max) {
			first = high;
			high += cap;
		} else {
			return false;
		}
		size[first] = cap;
		return true;
	}
	void Free(int first) {
		const auto it = size.find(first);
		if (it == size.end()) return;
		free[it->second].push_back(first);
		size.erase(it);
	}
	void Reset() { free.clear(); size.clear(); high = 0; }
	void SetMax(int m) { max = m; }

private:
	int max;
	std::map<int, std::vector<int>> free;
	std::map<int, int> size;
};

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
