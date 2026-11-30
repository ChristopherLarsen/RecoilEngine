/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the order ribbons' book-keeping (D13, the port of game-build hud_orderribbons.lua's Draw without its GL: Regroup,
// Reread, Slot, FanRegister, Emit for the ribbon look, the selection re-key, the sync beat, the totals and the hover pick).
// Engine-free: the engine reads come through RibbonReader; the instances go into a CPU copy of the GPU buffer (inst, with
// each instance's unit in unitOf) and the ranges written are listed in uploads for the draw side to copy.
// Differs from the Lua (named in Draw/OrderLines/RibbonDraw.cpp's header): no wall-clock credit (the per-frame counts bound the
// work), groups and fan cells are visited in ascending order where the Lua walks a hash table, no ferries, no planned paths
// (the path look and the unreachable-goal end), no formation or move preview (they stay Lua).

#ifndef KT1_CORE_ORDERGEOM_RIBBON_BOOK_H
#define KT1_CORE_ORDERGEOM_RIBBON_BOOK_H

#include <algorithm>
#include <cmath>
#include <deque>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonGroups.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

// what the book reads from the engine (the draw side's DrawView, or a test's fake)
class RibbonReader {
public:
	virtual ~RibbonReader() = default;
	virtual LuaNumber Height(LuaNumber x, LuaNumber z) const = 0;                    // Spring.GetGroundHeight
	virtual bool UnitPos(int unit, LuaNumber& x, LuaNumber& z) const = 0;           // Spring.GetUnitPosition
	virtual bool Stop(int unit, LuaNumber& x, LuaNumber& z) const = 0;              // the unit's ord_stop_x, ord_stop_z
	virtual bool Radius(int unit, LuaNumber& r) const = 0;                          // UnitDefs[its def].radius
	virtual void Footprint(int buildDefId, LuaNumber& hx, LuaNumber& hz) const = 0; // the site's half sizes (Emit)
	virtual bool Selected(int unit) const = 0;                                      // Spring.IsUnitSelected
	virtual bool Entry(int unit, int maxCmds, REntry& out) const = 0;               // hud_orderribbons Entry; false: nil
};

struct UploadRange { int first = 0, count = 0; bool units = false; };

class RibbonBook {
public:
	RibbonLook look;
	RibbonGrouper grouper;
	RibbonSlots slots;
	int emitPerFrame = 4;          // PLACEHOLDER (EMIT_PER_FRAME): group slots rebuilt a frame
	int dirtyPerFrame = 8;         // PLACEHOLDER (DIRTY_PER_FRAME): units re-read a frame
	int syncBeat = 30;             // DESIGN (SYNC_BEAT): steps between the shared lines' rebuild   // KT1 lint: allow frame-literal draw side, the Lua's GameFrame beat in steps (LUA-FREE-PER-STEP.md)
	std::vector<Instance> inst;    // the GPU buffer's copy
	std::vector<int> unitOf;       // each instance's unit (its drawPos eats the line)
	std::vector<UploadRange> uploads;
	int high = 0;                  // stats.high: the most instances ever drawn since the last regroup
	int lines = 0, rallies = 0, instances = 0, groups = 0, regroups = 0, reslots = 0;
	bool oldHues = false;
	bool rallyMarkers = false;     // the factory rally marker (only without hud_rally)

	// the slots end under the widget's preview ranges (MAX_INST - PREVIEW_MAX - MOVE_PV_MAX, PLACEHOLDER)
	explicit RibbonBook(const Pow& p) : slots(16384 - 1024 - 256), pw(p) {
		inst.assign(static_cast<size_t>(look.maxInst), Instance{});
		unitOf.assign(static_cast<size_t>(look.maxInst), -1);
	}

	void ForceRegroup() { regroup = true; }
	// the widget started again (a reload): its book is new, so is this one
	void Reset() { regroup = true; selDirty = false; nextGid = 0; hoverAt = 0; hoverKey = 0; hoverLeg = 0; }
	void SelectionChanged() { selDirty = true; }
	// hud_orderribbons UnitCommand, UnitCmdDone, UnitIdle (gone = false) and UnitDestroyed (gone = true)
	void Event(int unit, bool gone) {
		if (inSet.count(unit) != 0 && dirty.insert(unit).second) dirtyList.push_back(unit);
		if (gone) inSet.erase(unit);
	}
	// GameFrame: every SYNC_BEAT steps the shared lines are rebuilt (their start moves with their group)
	void Step(int step) {
		if (step % syncBeat != 0) return;
		for (const int h : grouper.list) if (grouper.pool[h].n > 1) Queue(h);
	}

	// hud_orderribbons Draw without its GL: units (the shown ones, in the engine's order), hues; true when there is anything
	// to draw (slots.high > 0)
	bool Frame(const std::vector<int>& units, bool hues, const RibbonReader& rd) {
		if (hues != oldHues) { oldHues = hues; regroup = true; }
		const Key key{static_cast<int>(units.size()), units.empty() ? -1 : units.front(), units.empty() ? -1 : units.back()};
		if (regroup || key != lastKey) { regroup = false; lastKey = key; Regroup(units, rd); }
		if (selDirty) {
			selDirty = false;
			for (const int h : grouper.list) {
				const bool was = GroupSelected(h);
				for (const int u : grouper.pool[h].members) grouper.entries[u].sel = rd.Selected(u);
				if (GroupSelected(h) != was) Queue(h);
			}
		}
		for (int m = 0; m < emitPerFrame && !pending.empty(); ++m) {
			const int h = pending.front();
			pending.pop_front();
			pendingSet.erase(h);
			Slot(h, rd);
		}
		for (int k = 0; k < dirtyPerFrame && !dirtyList.empty(); ++k) {
			const int u = dirtyList.front();
			dirtyList.pop_front();
			dirty.erase(u);
			Reread(u, rd);
		}
		Totals();
		high = std::max(high, slots.high);
		return slots.high > 0;
	}

	// HoverKey (UI-153 hovered intensity, R8): every HOVER_EVERY drawn frames, the slot key of the unit under the pointer, else
	// of the waypoint marker under it (its drawn half size at epp elmos a pixel). hoverUnit -1: none.
	void Hover(int hoverUnit, bool hasGround, LuaNumber gx, LuaNumber gz, LuaNumber epp) {
		hoverAt += 1;
		if (hoverAt < hoverEvery) return;
		hoverAt = 0;
		hoverLeg = 0;
		const auto e = grouper.entries.find(hoverUnit);
		const RGroup* g = (hoverUnit >= 0 && e != grouper.entries.end() && e->second.group >= 0) ? &grouper.pool[e->second.group] : nullptr;
		hoverKey = (g != nullptr && g->first >= 0) ? g->first + 1 : 0;
		if (hoverKey != 0 || !hasGround) return;
		const LuaNumber rMax = PickR(1e9f, epp);
		int bestKey = 0, bestLeg = 0;
		LuaNumber bestD = 0;
		bool found = false;
		for (const int h : grouper.list) {
			const RGroup& c = grouper.pool[h];
			const auto& b = c.box;
			if (c.first < 0 || c.n <= 0 || !c.emitted || !c.hasBox || !(gx >= b[0] - rMax && gx <= b[2] + rMax && gz >= b[1] - rMax && gz <= b[3] + rMax)) continue;
			const LuaNumber r = PickR(c.markW, epp);
			int bi = 0;
			LuaNumber bd = 0;
			for (size_t i = 0; i < c.legs.size(); ++i) {            // GEOM.PickWaypoint
				const RLeg& l = c.legs[i];
				const LuaNumber d = std::sqrt(pw.Sq(l.x - gx) + pw.Sq(l.z - gz));
				if (d <= r && (bi == 0 || d < bd) && !l.closing) { bi = static_cast<int>(i) + 1; bd = d; }
			}
			if (bi > 0 && (!found || bd < bestD)) { found = true; bestKey = c.first + 1; bestLeg = bi; bestD = bd; }
		}
		if (found) { hoverKey = bestKey; hoverLeg = bestLeg; }
	}
	int HoverKey() const { return hoverKey; }
	int HoverLeg() const { return hoverLeg; }
	int GroupKeyOf(int unit) const {   // checks: the unit's group's slot key (+ selected, - normal), 0: none
		const auto e = grouper.entries.find(unit);
		if (e == grouper.entries.end() || e->second.group < 0) return 0;
		const RGroup& g = grouper.pool[e->second.group];
		return g.first < 0 ? 0 : (g.first + 1) * (g.keySel ? 1 : -1);
	}
	LuaNumber markPxLo = 3.5f, markPxHi = 80;   // DESIGN (MARK_PX)
	int hoverEvery = 4;                         // DESIGN (HOVER_EVERY): drawn frames between hover picks

private:
	using Key = std::tuple<int, int, int>;   // hud_orderribbons Key: count, first, last
	const Pow pw;
	Key lastKey{-1, -1, -1};
	bool regroup = true, selDirty = false;
	std::unordered_set<int> inSet, dirty, pendingSet;
	std::deque<int> dirtyList, pending;
	FanUsers fanUsers;
	std::unordered_map<int, int> byGid;   // fan id -> group handle (live groups)
	int nextGid = 0;
	int curMaxCmds = 24;
	int hoverAt = 0, hoverKey = 0, hoverLeg = 0;
	std::vector<Instance> tmp;
	std::vector<int> ids;

	LuaNumber PickR(LuaNumber markW, LuaNumber epp) const {   // GEOM.MarkerPickR
		LuaNumber w = markW;
		if (epp > 0) { const LuaNumber m = (markPxHi * epp < w) ? markPxHi * epp : w; w = (markPxLo * epp > m) ? markPxLo * epp : m; }
		return w;
	}
	bool GroupSelected(int h) const {
		for (const int u : grouper.pool[h].members) if (grouper.entries.at(u).sel) return true;
		return false;
	}
	void Queue(int h) {
		if (h < 0 || !pendingSet.insert(h).second) return;
		pending.push_back(h);
	}
	void Clear(int first, int count) {   // zero-width instances: nothing drawn
		if (count <= 0) return;
		for (int i = first; i < first + count; ++i) inst[i] = Instance{};
		uploads.push_back({first, count, false});
	}
	void FreeSlot(RGroup& g) {
		if (g.first >= 0) {
			Clear(g.first, g.nInst);
			slots.Free(g.first);
			g.first = -1; g.nInst = 0;
		}
	}

	void Regroup(const std::vector<int>& units, const RibbonReader& rd) {
		for (const int h : grouper.list) FreeSlot(grouper.pool[h]);
		grouper.Clear();
		inSet.clear(); dirty.clear(); dirtyList.clear(); pending.clear(); pendingSet.clear();
		fanUsers.clear(); byGid.clear();
		curMaxCmds = LegsPerUnit(static_cast<int>(units.size()), look);
		slots.Reset();
		Clear(0, high);
		high = 0;
		for (const int u : units) {
			inSet.insert(u);
			REntry e;
			if (rd.Entry(u, curMaxCmds, e)) Queue(grouper.Add(std::move(e), pw));
		}
		regroups += 1;
	}

	void Reread(int u, const RibbonReader& rd) {
		if (grouper.entries.count(u) != 0) Queue(grouper.Remove(u, pw));
		REntry e;
		if (inSet.count(u) != 0 && rd.Entry(u, curMaxCmds, e)) Queue(grouper.Add(std::move(e), pw));
	}

	void FanRegister(int h) {
		RGroup& g = grouper.pool[h];
		if (g.gid == 0) { nextGid += 1; g.gid = nextGid; }
		std::set<FanCell> now;
		if (g.n > 0) for (const RLeg& l : g.legs) now.insert(FanCellOf(l.x, l.z, look));
		auto others = [&](const FanCell& cell) {
			const auto it = fanUsers.find(cell);
			if (it == fanUsers.end()) return;
			for (const int gid : it->second) {
				const auto o = byGid.find(gid);
				if (gid != g.gid && o != byGid.end()) Queue(o->second);
			}
		};
		for (const FanCell& cell : g.fanCells) {
			const auto it = fanUsers.find(cell);
			if (now.count(cell) == 0 && it != fanUsers.end()) {
				it->second.erase(g.gid);
				if (it->second.empty()) fanUsers.erase(it); else others(cell);
			}
		}
		for (const FanCell& cell : now) {
			if (g.fanCells.count(cell) == 0) {
				fanUsers[cell].insert(g.gid);
				others(cell);
			}
		}
		g.fanCells = std::move(now);
		if (g.n > 0) byGid[g.gid] = h; else byGid.erase(g.gid);
	}

	void Slot(int h, const RibbonReader& rd) {
		FanRegister(h);
		RGroup& g = grouper.pool[h];
		if (g.n == 0) { FreeSlot(g); grouper.Release(h); return; }   // a dead group: its handle may be used again
		Emit(g, rd);
		const int n = static_cast<int>(tmp.size());
		g.hasBox = true;
		g.box = {HUGE_VALF, HUGE_VALF, -HUGE_VALF, -HUGE_VALF};
		for (const RLeg& l : g.legs) {
			if (l.x < g.box[0]) g.box[0] = l.x;
			if (l.x > g.box[2]) g.box[2] = l.x;
			if (l.z < g.box[1]) g.box[1] = l.z;
			if (l.z > g.box[3]) g.box[3] = l.z;
		}
		if (g.first >= 0 && n > g.cap) FreeSlot(g);
		if (g.first < 0) {
			if (!slots.Alloc(std::max(n, 1), g.first, g.cap)) { g.first = -1; return; }   // the buffer is full: not drawn
			g.nInst = 0;
		}
		if (n < g.nInst) Clear(g.first + n, g.nInst - n);
		g.nInst = n;
		if (n == 0) return;
		g.keySel = GroupSelected(h);
		const float key = static_cast<float>((g.first + 1) * (g.keySel ? 1 : -1));
		for (int i = 0; i < n; ++i) {
			tmp[i][19] = key;   // ext.w
			inst[g.first + i] = tmp[i];
			unitOf[g.first + i] = ids[i];
		}
		uploads.push_back({g.first, n, true});
		reslots += 1;
	}

	void Totals() {
		lines = 0; rallies = 0; instances = 0;
		for (const int h : grouper.list) {
			const RGroup& g = grouper.pool[h];
			lines += g.lines; rallies += g.rallies; instances += g.nInst;
		}
		groups = static_cast<int>(grouper.list.size());
	}

	// Emit, the ribbon look: connectors from the queue head (the unit, or the group's middle) to each waypoint in turn, laid on
	// the ground; the queue-head node, the legs, a build site's footprint, each waypoint's marker; all the leader's
	void Emit(RGroup& g, const RibbonReader& rd) {
		tmp.clear();
		const REntry& lead = grouper.entries.at(g.leader);
		auto H = [&rd](LuaNumber x, LuaNumber z) { return rd.Height(x, z); };
		auto ground = [&](LuaNumber x, LuaNumber z) { const LuaNumber h = rd.Height(x, z); return ((h > 0) ? h : 0) + look.lift; };
		LuaNumber radius = 16;   // ThinHalf(nil): 16
		rd.Radius(lead.unit, radius);
		const LuaNumber w = LineHalf(ThinHalf(radius, look), g.n, look);
		const LuaNumber markW = look.markW;   // MarkerHalf: never with the unit count
		g.markW = markW;
		g.emitted = true;
		auto marker = [&](LuaNumber x, LuaNumber z, const std::array<float, 4>& col, LuaNumber mw, int shape, int leg, LuaNumber hx, LuaNumber hz) {
			const LuaNumber y = ground(x, z);
			Put(tmp, look, x, y, z, 0, x + hx, y, z + hz, 0, col[0], col[1], col[2], 1, mw, 1, false, false, static_cast<LuaNumber>(leg),
			    MarkerShape(shape), 0);
		};
		LuaNumber sx = lead.x, sz = lead.z;
		if (g.n > 1) { sx = g.x; sz = g.z; }                         // GEOM.SharedLine: the group's centre
		else { LuaNumber x = 0, z = 0; if (rd.UnitPos(lead.unit, x, z)) { sx = x; sz = z; } }
		const LuaNumber headX = sx, headZ = sz;
		// connectors: only the first leg's end may move (PTH-003 R1: the published stop point)
		std::vector<P3> cp{P3{sx, 0, sz}};
		for (size_t i = 0; i < g.legs.size(); ++i) {
			const RLeg& l = g.legs[i];
			LuaNumber ex = l.x, ez = l.z;
			if (i == 0 && Pathed(l.id) && !lead.hasAir && !l.build) {
				LuaNumber x = 0, z = 0;
				if (rd.Stop(lead.unit, x, z) && OrdStop(l.x, l.z, x, z, look, pw)) { ex = x; ez = z; }
			}
			cp.push_back(P3{ex, l.y, ez});
		}
		std::vector<std::vector<P3>> legPts;
		for (size_t i = 0; i + 1 < cp.size(); ++i) legPts.push_back({cp[i], cp[i + 1]});
		// item 6: lanes where other groups' lines meet this one at a waypoint
		LuaNumber prevOff = 0;
		for (size_t i = 0; i < g.legs.size(); ++i) {
			const RLeg& leg = g.legs[i];
			const LuaNumber off = FanLane(fanUsers, FanCellOf(leg.x, leg.z, look), g.gid) * look.fanGap * w;
			if (off != 0 || prevOff != 0) legPts[i] = FanOffset(legPts[i], i > 0 ? prevOff : 0, off, pw);
			prevOff = off;
		}
		LuaNumber u = 0;
		for (size_t i = 0; i < g.legs.size(); ++i) {
			const RLeg& leg = g.legs[i];
			const int li = static_cast<int>(i) + 1;
			std::vector<FPt> f = Follow(legPts[i], H, u, look.lift, look, pw);
			LuaNumber wl = w;
			if (i == 0 && lead.hasAir) { f = AirFirstLeg(f, lead.air, look); wl = w * look.airFirstW; }
			const std::array<float, 4> col = RibbonColour(leg.fam, oldHues);
			std::array<float, 4> lcol = col;
			if (leg.build) lcol[3] = 0.5f;                            // UI-153 v7 R16: the translucent build leg (the shader reads 0.5)
			const FPt e = f.back();
			if (i == 0) {                                             // item 4: the chain's start node in the first order's colour
				const LuaNumber hy = lead.hasAir ? f.front().y : ground(headX, headZ);
				EmitNode(tmp, look, headX, hy, headZ, col, markW, g.n == 1);
			}
			EmitRibbon(tmp, look, f, lcol, static_cast<LuaNumber>(li), wl, false, 0, i == 0, 0);
			if (leg.build && !leg.closing) {                          // UI-153 v6 R13: the site's footprint outlined
				LuaNumber hx = 0, hz = 0;
				rd.Footprint(-leg.id, hx, hz);
				for (const auto& side : FootprintSides(leg.x, leg.z, hx, hz)) {
					LuaNumber u0 = 0;
					const std::vector<FPt> sf = Follow({side[0], side[1]}, H, u0, look.lift, look, pw);
					EmitRibbon(tmp, look, sf, col, static_cast<LuaNumber>(li), w * look.footW, false, 0, false, 0);
				}
			}
			LuaNumber hx = leg.x - (i > 0 ? g.legs[i - 1].x : headX), hz = leg.z - (i > 0 ? g.legs[i - 1].z : headZ);
			const LuaNumber hl = std::sqrt(hx * hx + hz * hz);
			if (hl > look.headingMin) { hx = hx / hl; hz = hz / hl; }
			if (!leg.closing && !leg.build) marker(e.x, e.z, col, markW, leg.shape, li, hx, hz);
		}
		g.lines = static_cast<int>(g.legs.size());
		g.rallies = 0;
		if (lead.factory && rallyMarkers && !g.legs.empty()) {       // INT-53 without hud_rally: the rally marker at the last order
			const RLeg& l = g.legs.back();
			marker(l.x, l.z, RibbonColour(l.fam, oldHues), look.rallyMarkW, 1, 0, 0, 0);
			g.rallies = 1;
		}
		ids.assign(tmp.size(), lead.unit);
	}
};

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
