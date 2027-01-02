/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the order ribbons' book-keeping (D13, the port of game-build hud_orderribbons.lua's Draw without its GL: Regroup,
// Reread, Slot, FanRegister, Emit for the ribbon look, the selection re-key, the sync beat, the totals and the hover pick).
// Engine-free: the engine reads come through RibbonReader; the instances go into a CPU copy of the GPU buffer (inst, with
// each instance's unit in unitOf) and the ranges written are listed in uploads for the draw side to copy.
// Ferry routes (ORD-007 R5, part 2): ScanFerries, DropFerry, EmitFerry and their slots, keyed by the start beacon.
// Draw work spends the Lua widget's measured wall-clock credit (see Frame). Groups, fan cells and ferries are visited in
// ascending order where the Lua walks a hash table. Queued Path geometry
// and its bounded estimated-path cache are in RibbonPath.h; placement previews are in RibbonPreview.h.

#ifndef KT1_CORE_ORDERGEOM_RIBBON_BOOK_H
#define KT1_CORE_ORDERGEOM_RIBBON_BOOK_H

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <tuple>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonGroups.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/OrderGeom/RibbonPath.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

// a ferry beacon's rules params (ord_orders: ferry_ex, ferry_ez, ferry_transport, ferry_end) and its place
struct RFerryFacts {
	bool hasEnds = false;          // ferry_ex and ferry_ez both set
	LuaNumber ex = 0, ez = 0;
	bool hasT = false, hasEm = false;
	int t = -1, em = -1;           // the transport, the end beacon
	bool hasPos = false;           // Spring.GetUnitPosition answered
	LuaNumber sx = 0, sz = 0;
	std::vector<P3> via;           // ferry_1_x, ferry_1_z, ...: the route's points before its end
	bool single = false;           // ferry_single: the beacon is the route's only point
};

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
	// ferry routes: the viewer's team's start beacons (GetTeamUnitsByDefs(my team, ord_ferry_marker), in its order) and one
	// beacon's facts; a reader without beacons lists none
	virtual void FerryMarkers(std::vector<int>& out) const { out.clear(); }
	virtual bool Ferry(int, RFerryFacts&) const { return false; }
	virtual void EstimatedPath(int, RibbonPath&) const {}                         // GetUnitEstimatedPath unless the unit steers directly
	virtual bool GoalBlocked(int, const P3&) const { return false; }              // TestMoveOrder's terrain test, only in sight
};

struct UploadRange { int first = 0, count = 0; bool units = false; };

// one drawn ferry route (hud_orderribbons ferries[m])
struct RFerry {
	LuaNumber sx = 0, sz = 0, ex = 0, ez = 0;
	std::vector<P3> via;
	int first = -1, cap = 0, nInst = 0;
	bool keySel = false;
	bool single = false;
};

// A capture-only transcript of the actual work. Token boundaries are stable across the Lua and native books.
struct RibbonReplayTrace {
	std::string text;
	bool polling = false;

	void Add(const std::string& item) { text += item + "|"; }
	static std::string Number(double value) {
		char word[40];
		std::snprintf(word, sizeof(word), "%.9g", value == 0 ? 0.0 : value); // round-trip precision of the engine's floats
		return word;
	}
	template <typename U>
	static std::string IDs(const U& units) {
		std::string text;
		for (const int unit : units) text += std::to_string(unit) + ",";
		return text;
	}
};

// PARITY:lua.nx2 lua/ui/game/commandwaypoint.lua ui_MinWaypointSize, ui_MaxWaypointSize (faf-re CWldSession.cpp:821-822): a
// waypoint marker's least and most half size in pixels
constexpr float MARK_PX_LO = 7.0f, MARK_PX_HI = 100.0f;
// PARITY:lua.nx2 lua/ui/game/commandgraphparams.lua waypoint_scale 1, faf-re moho/sim/CWldSession.cpp:4125-4146: half a marker's
// side is one map unit (8 elmos) on the ground, whatever the screen's height, until the limits hold it. In the original a node's
// size also has the root of the units on it, but commandwaypoint.lua ui_CommandGraphMaxNodeUnits counts one a command.
constexpr float MARK_HALF = 8.0f;
// that half side in elmos, at epp elmos a pixel
inline float MarkHalf(float epp, float lo = MARK_PX_LO, float hi = MARK_PX_HI) { return std::clamp(MARK_HALF, lo * epp, hi * epp); }

class RibbonBook {
public:
	using WorkClock = std::chrono::steady_clock;
	enum class Work { Slot, Reread, Paths };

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
	int lines = 0, rallies = 0, instances = 0, groups = 0, regroups = 0, reslots = 0, ferryCount = 0, pathLegs = 0;
	std::map<int, RFerry> ferries; // start beacon -> its drawn route
	LuaNumber ferryHalf = 4;       // DESIGN (FERRY_W): ferry route half width, elmos
	LuaNumber beaconR = 16;        // DESIGN (BEACON_R): the ring at each ferry beacon, elmos
	bool oldHues = false;
	bool rallyMarkers = false;     // the factory rally marker (only without hud_rally)

	// the slots end under the widget's preview ranges (MAX_INST - PREVIEW_MAX - MOVE_PV_MAX, PLACEHOLDER)
	explicit RibbonBook(const Pow& p) : slots(16384 - 1024 - 256), pw(p) {
		inst.assign(static_cast<size_t>(look.maxInst), Instance{});
		unitOf.assign(static_cast<size_t>(look.maxInst), -1);
	}

	void ForceRegroup() { regroup = true; }
	// the widget started again (a reload): its book is new, so is this one
	void Reset() {
		regroup = true; selDirty = false; nextGid = 0; hoverAt = 0; hoverKey = 0; hoverLeg = 0; ferryScan = true;
		paths.Clear();
		legTrace.reset();
		credit = WorkClock::duration::zero();
	}
	size_t PendingSlots() const { return pending.size(); }
	size_t DirtyReads() const { return dirtyList.size(); }
	bool HasPendingWork() const { return PendingSlots() != 0 || DirtyReads() != 0; }
	// UnitCreated of a ferry beacon: the routes are read again
	void BeaconCreated() { ferryScan = true; }
	void SelectionChanged() { selDirty = true; }
	// hud_orderribbons UnitCommand, UnitCmdDone, UnitIdle (gone = false) and UnitDestroyed (gone = true)
	void Event(int unit, bool gone) {
		if (gone && ferries.count(unit) != 0) ferryScan = true;   // UnitDestroyed of a drawn route's beacon
		if (inSet.count(unit) != 0 && dirty.insert(unit).second) dirtyList.push_back(unit);
		if (gone) { inSet.erase(unit); paths.Forget(unit); if (unit == watchedUnit) legTrace.reset(); }
	}
	// GameFrame: every SYNC_BEAT steps the shared lines are rebuilt (their start moves with their group)
	void Step(int step) {
		if (step % Rate::Of30(syncBeat) != 0) return;
		if (!ferries.empty()) ferryScan = true;   // MO11: a dragged point of a waiting ferry comes with no unit event
		for (const int h : grouper.list) if (grouper.pool[h].n > 1) Queue(h);
	}

	// Engine-free geometry cases retain the upload ranges and use a clock with no elapsed time.
	bool Frame(const std::vector<int>& units, bool hues, const RibbonReader& rd, bool pathStyle = false) {
		return Frame(units, hues, rd, pathStyle, [] { return WorkClock::time_point{}; }, [] {});
	}

	// The shown units are in engine order. Flush sends any ranges written by the current work item before timing ends.
	// Both callbacks are injected so the scheduling policy can be exercised without a wall clock or GL.
	template <typename Now, typename Flush>
	bool Frame(const std::vector<int>& units, bool hues, const RibbonReader& rd, bool pathStyle,
			const Now& now, const Flush& flush) {
		return FrameMeasured(units, hues, rd, pathStyle, [&](Work, const auto& perform) {
			const auto start = now();
			perform();
			return now() - start;
		}, flush);
	}

	// Capture diagnostics feed the same per-operation costs to both original work loops.
	template <typename Measure, typename Flush>
	bool FrameMeasured(const std::vector<int>& units, bool hues, const RibbonReader& rd, bool pathStyle,
			const Measure& measure, const Flush& flush, RibbonReplayTrace* trace = nullptr) {
		replayTrace = trace;
		if (trace != nullptr) trace->Add("units=" + RibbonReplayTrace::IDs(units));
		if (pathStyle != pathLook) { pathLook = pathStyle; regroup = true; }
		if (hues != oldHues) { oldHues = hues; regroup = true; }
		// A transfer can replace an interior member without changing either end or the count.
		if (regroup || units != lastUnits) {
			if (regroup || !Joined(units)) Regroup(units, rd);
			regroup = false;
			lastUnits = units;
		}
		if (selDirty) {
			selDirty = false;
			for (const int h : grouper.list) {
				const bool was = GroupSelected(h);
				for (const int u : grouper.pool[h].members) grouper.entries[u].sel = rd.Selected(u);
				if (GroupSelected(h) != was) Queue(h);
			}
			for (const auto& f : ferries) if (FerrySelected(f.first, rd) != f.second.keySel) QueueFerry(f.first);
		}
		if (ferryScan) ScanFerries(rd);
		flush();  // Regroup and ferry scan sit outside the work budget in hud_orderribbons.lua.

		if (trace != nullptr) TraceQueues(*trace, "before");
		const auto limit = workPerFrame * 2;  // PLACEHOLDER (WORK_MS): carry at most two draws of credit or debt
		credit = std::min(credit + workPerFrame, limit);
		for (int m = 0; m < emitPerFrame && credit > WorkClock::duration::zero() && !pending.empty(); ++m) {
			if (trace != nullptr) TraceSlot(*trace, pending.front());
			credit -= measure(Work::Slot, [&] {
				const int h = pending.front();
				// A ferry has a negative work identity. A normal slot uses the live group leader.
				const int key = h < 0 ? h : grouper.pool[h].leader;
				pending.pop_front();
				pendingSet.erase(h);
				if (h >= 0) Slot(h, rd); else SlotFerry(-2 - h, rd);
				flush();
				return key;
			});
		}
		for (int k = 0; k < dirtyPerFrame && credit > WorkClock::duration::zero() && !dirtyList.empty(); ++k) {
			credit -= measure(Work::Reread, [&] {
				const int u = dirtyList.front();
				dirtyList.pop_front();
				dirty.erase(u);
				Reread(u, rd);
				flush();
				return u;
			});
		}
		RefreshPathLeaders();
		credit = std::max(credit - measure(Work::Paths, [&] {
			const bool poll = credit > WorkClock::duration::zero();
			if (trace != nullptr) trace->polling = true;
			if (poll) PollPaths(rd);
			if (trace != nullptr) trace->polling = false;
			return static_cast<int>(poll);
		}), -limit);
		if (trace != nullptr) TraceQueues(*trace, "after");
		replayTrace = nullptr;
		Totals();
		high = std::max(high, slots.high);
		return slots.high > 0;
	}

	// HoverKey (UI-153 hovered intensity, R8): every HOVER_EVERY drawn frames, the slot key of the unit under the pointer, else
	// of the waypoint marker under it (its drawn half size at epp elmos a pixel). hoverUnit -1: none.
	void Hover(int hoverUnit, bool hasGround, LuaNumber gx, LuaNumber gz, LuaNumber epp, LuaNumber width) {
		hoverAt += 1;
		if (hoverAt < hoverEvery) return;
		hoverAt = 0;
		hoverLeg = 0;
		const auto e = grouper.entries.find(hoverUnit);
		const RGroup* g = (hoverUnit >= 0 && e != grouper.entries.end() && e->second.group >= 0) ? &grouper.pool[e->second.group] : nullptr;
		hoverKey = (g != nullptr && g->first >= 0 && g->nInst > 0) ? g->first + 1 : 0;
		if (hoverKey != 0 || !hasGround) return;
		const LuaNumber radius = epp > 0 ? MarkHalf(epp, markPxLo, markPxHi) : 0;   // RibbonShader's marker quad at the centre scale
		int bestKey = 0, bestLeg = 0;
		LuaNumber bestD = 0;
		bool found = false;
		for (const int h : grouper.list) {
			const RGroup& c = grouper.pool[h];
			const auto& b = c.box;
			const LuaNumber r = epp > 0 ? radius : c.markW * width;
			if (c.first < 0 || c.n <= 0 || !c.emitted || !c.hasBox || !(gx >= b[0] - r && gx <= b[2] + r && gz >= b[1] - r && gz <= b[3] + r)) continue;
			int bi = 0;
			LuaNumber bd = 0;
			for (const auto& l : c.waypoints) {
				const LuaNumber d = std::sqrt(pw.Sq(l.x - gx) + pw.Sq(l.z - gz));
				if (d <= r && (bi == 0 || d < bd)) { bi = l.leg; bd = d; }
			}
			if (bi > 0 && (!found || bd < bestD)) { found = true; bestKey = c.first + 1; bestLeg = bi; bestD = bd; }
		}
		if (found) { hoverKey = bestKey; hoverLeg = bestLeg; }
	}
	int HoverKey() const { return hoverKey; }
	int HoverLeg() const { return hoverLeg; }
	void WatchFirstLeg(int unit, int step, uint32_t draw) {
		if (unit != watchedUnit) {
			paths.ClearSampleStamp(watchedUnit);
			legTrace.reset();
			watchedUnit = unit;
		}
		watchStep = unit >= 0 ? step : -1;
		watchDraw = unit >= 0 ? draw : 0;
	}
	const std::optional<RibbonLegTrace>& FirstLegTrace() const { return legTrace; }
	int GroupKeyOf(int unit) const {   // checks: the unit's group's slot key (+ selected, - normal), 0: none
		const auto e = grouper.entries.find(unit);
		if (e == grouper.entries.end() || e->second.group < 0) return 0;
		const RGroup& g = grouper.pool[e->second.group];
		return g.first < 0 ? 0 : (g.first + 1) * (g.keySel ? 1 : -1);
	}
	LuaNumber markPxLo = MARK_PX_LO, markPxHi = MARK_PX_HI;
	int hoverEvery = 4;                         // DESIGN (HOVER_EVERY): drawn frames between hover picks
	unsigned waypointRevision = 0;

private:
	// PLACEHOLDER (hud_orderribbons WORK_MS): 0.16 ms of measured draw work per frame.
	static constexpr auto workPerFrame = std::chrono::duration_cast<WorkClock::duration>(std::chrono::microseconds{160});
	WorkClock::duration credit{};
	const Pow pw;
	std::vector<int> lastUnits;
	bool regroup = true, selDirty = false, ferryScan = true, pathLook = false, leadersStale = true;
	RibbonPathCache paths;
	int watchedUnit = -1, watchStep = -1;
	uint32_t watchDraw = 0;
	std::optional<RibbonLegTrace> legTrace;
	std::vector<int> leaders;
	std::unordered_set<int> inSet, dirty, pendingSet;
	std::deque<int> dirtyList, pending;
	FanUsers fanUsers;
	std::unordered_map<int, int> byGid;   // fan id -> group handle (live groups)
	// ORD shared legs (owner 2026-12-19, the original's shared command graph): a leg between two waypoints is drawn once
	// for every group whose queue has it; each group draws only its own line to its first waypoint
	using LegKey = std::tuple<int, int, int, int, int>;   // order id, the two ends in SHARE_Q cells
	std::map<LegKey, std::set<int>> legUsers;              // leg -> the fan ids whose queues have it
	std::map<LegKey, int> legOwner;                        // leg -> the fan id that draws it
	std::unordered_map<int, std::vector<LegKey>> gidLegs;  // fan id -> its keyed legs
	static constexpr LuaNumber SHARE_Q = 8;                // DESIGN: elmos a cell; ends nearer than this are one waypoint
	LegKey KeyOfLeg(int id, LuaNumber x0, LuaNumber z0, LuaNumber x1, LuaNumber z1) const {
		auto q = [](LuaNumber v) { return static_cast<int>(std::floor(v / SHARE_Q)); };
		return LegKey{id, q(x0), q(z0), q(x1), q(z1)};
	}
	// takes the group off its legs' users but keeps it as the drawer, so a redraw that claims the leg again keeps it
	// (ribbon-shared-fix: handing a leg on at every redraw passed it back and forth and left no one drawing it)
	std::vector<LegKey> DropLegs(int gid) {
		const auto it = gidLegs.find(gid);
		if (it == gidLegs.end()) return {};
		std::vector<LegKey> old = std::move(it->second);
		gidLegs.erase(it);
		for (const LegKey& k : old) {
			const auto u = legUsers.find(k);
			if (u != legUsers.end()) u->second.erase(gid);
		}
		return old;
	}
	// a leg the group drew and no longer claims goes to another user, which is rebuilt to draw it
	void PassLegs(int gid, const std::vector<LegKey>& old) {
		const auto mine = gidLegs.find(gid);
		for (const LegKey& k : old) {
			if (mine != gidLegs.end() && std::find(mine->second.begin(), mine->second.end(), k) != mine->second.end()) continue;
			const auto u = legUsers.find(k);
			const auto o = legOwner.find(k);
			if (o != legOwner.end() && o->second == gid) {
				legOwner.erase(o);
				if (u != legUsers.end() && !u->second.empty()) {
					const int next = *u->second.begin();
					legOwner[k] = next;
					const auto h = byGid.find(next);
					if (h != byGid.end()) Queue(h->second);
				}
			}
			if (u != legUsers.end() && u->second.empty()) legUsers.erase(u);
		}
	}
	// true: this group draws the leg
	bool ClaimLeg(int gid, const LegKey& k) {
		legUsers[k].insert(gid);
		gidLegs[gid].push_back(k);
		const auto o = legOwner.emplace(k, gid).first;
		return o->second == gid;
	}
	int nextGid = 0;
	int curMaxCmds = 24;
	int hoverAt = 0, hoverKey = 0, hoverLeg = 0;
	std::vector<Instance> tmp;
	std::vector<int> ids;
	std::vector<int> markers;

	bool GroupSelected(int h) const {
		for (const int u : grouper.pool[h].members) if (grouper.entries.at(u).sel) return true;
		return false;
	}
	RibbonReplayTrace* replayTrace = nullptr; // only set during a measured capture draw

	std::string TraceGroup(int h) const {
		if (h < 0) return "f" + std::to_string(-2 - h);
		const RGroup& g = grouper.pool[h];
		return "g" + std::to_string(g.leader) + ":" + RibbonReplayTrace::IDs(g.members);
	}

	void TraceQueues(RibbonReplayTrace& trace, const char* phase) const {
		trace.Add(phase);
		for (const int group : pending) trace.Add("q=" + TraceGroup(group));
		trace.Add("dirty=" + RibbonReplayTrace::IDs(dirtyList));
	}

	void TraceSlot(RibbonReplayTrace& trace, int handle) const {
		trace.Add("slot=" + TraceGroup(handle));
		if (handle < 0) {
			const auto found = ferries.find(-2 - handle);
			if (found == ferries.end()) return;
			const RFerry& f = found->second;
			trace.Add("route=" + RibbonReplayTrace::Number(f.sx) + "," + RibbonReplayTrace::Number(f.sz)
				+ "," + RibbonReplayTrace::Number(f.ex) + "," + RibbonReplayTrace::Number(f.ez));
			return;
		}
		const RGroup& g = grouper.pool[handle];
		if (g.n == 0) return;
		for (const RLeg& leg : g.legs) {
			trace.Add("leg=" + std::to_string(leg.id) + "," + RibbonReplayTrace::Number(leg.x)
				+ "," + RibbonReplayTrace::Number(leg.y) + "," + RibbonReplayTrace::Number(leg.z)
				+ "," + (leg.hasTarget ? RibbonReplayTrace::Number(leg.target) : "-") + "," + std::to_string(leg.closing));
		}
	}

	bool Queue(int h) {
		if (h < 0 || !pendingSet.insert(h).second) return false;
		pending.push_back(h);
		return true;
	}
	// a ferry route in the same queue as the groups (as the Lua's Queue(fr)): beacon m as -2 - m
	void QueueFerry(int m) {
		if (!pendingSet.insert(-2 - m).second) return;
		pending.push_back(-2 - m);
	}
	void Clear(int first, int count) {   // zero-width instances: nothing drawn
		if (count <= 0) return;
		for (int i = first; i < first + count; ++i) inst[i] = Instance{};
		uploads.push_back({first, count, false});
	}
	void FreeSlot(RGroup& g) {
		if (g.first >= 0) {
			++waypointRevision;
			if (hoverKey == g.first + 1) hoverKey = hoverLeg = 0;
			Clear(g.first, g.nInst);
			slots.Free(g.first);
			g.first = -1; g.nInst = 0;
		}
	}

	// A few units born or lost: only their own lines are read again and the others stay. False: too much changed, build anew.
	bool Joined(const std::vector<int>& units) {
		constexpr size_t FEW = 4;             // DESIGN: at most one unit in so many came or went
		if (units.empty() || lastUnits.empty()) return false;
		const int legs = LegsPerUnit(static_cast<int>(units.size()), look);
		if (legs * 4 < curMaxCmds * 3 || legs * 3 > curMaxCmds * 4) return false;   // DESIGN: the legs budget may drift by a quarter
		const std::unordered_set<int> now(units.begin(), units.end());
		std::vector<int> changed;
		for (const int u : lastUnits) if (now.count(u) == 0) changed.push_back(u);
		const size_t gone = changed.size();
		for (const int u : units) if (inSet.count(u) == 0) changed.push_back(u);
		if (changed.size() * FEW > units.size()) return false;
		for (size_t i = 0; i < changed.size(); ++i) {
			const int u = changed[i];
			if (i < gone) inSet.erase(u); else inSet.insert(u);
			if (dirty.insert(u).second) dirtyList.push_back(u);
		}
		ferryScan = true;
		return true;
	}

	void Regroup(const std::vector<int>& units, const RibbonReader& rd) {
		for (const int h : grouper.list) FreeSlot(grouper.pool[h]);
		for (auto& f : ferries) FreeFerry(f.second);   // DropFerry of each
		ferries.clear();
		ferryScan = true;
		grouper.Clear();
		inSet.clear(); dirty.clear(); dirtyList.clear(); pending.clear(); pendingSet.clear();
		fanUsers.clear(); byGid.clear();
		legUsers.clear(); legOwner.clear(); gidLegs.clear();
		curMaxCmds = LegsPerUnit(static_cast<int>(units.size()), look);
		slots.Reset();
		Clear(0, high);
		high = 0;
		for (const int u : units) {
			inSet.insert(u);
			REntry e;
			if (rd.Entry(u, curMaxCmds, e)) Queue(grouper.Add(std::move(e), pw));
		}
		grouper.Settle(pw);
		leadersStale = true;
		regroups += 1;
	}

	void Reread(int u, const RibbonReader& rd) {
		if (grouper.entries.count(u) != 0) Queue(grouper.Remove(u, pw));
		REntry e;
		if (inSet.count(u) != 0 && rd.Entry(u, curMaxCmds, e)) Queue(grouper.Add(std::move(e), pw));
		grouper.Settle(pw);
		ferryScan = true;                 // a guard order on a beacon shows its route
		leadersStale = true;
	}

	void FreeFerry(RFerry& fr) {
		if (fr.first < 0) return;
		Clear(fr.first, fr.nInst);
		slots.Free(fr.first);
		fr.first = -1; fr.nInst = 0;
	}
	// FerrySelected: the beacon, its transport or its end beacon selected (the params read now, as the Lua does)
	bool FerrySelected(int m, const RibbonReader& rd) const {
		RFerryFacts f;
		const bool has = rd.Ferry(m, f);
		return rd.Selected(m) || (has && f.hasT && rd.Selected(f.t)) || (has && f.hasEm && rd.Selected(f.em));
	}
	// ScanFerries (ORD-007 R5): a beacon's route is drawn while the beacon, its transport or its end beacon is shown, or a shown
	// unit's leg targets the beacon; a route is rebuilt only when it appears or its ends move
	void ScanFerries(const RibbonReader& rd) {
		ferryScan = false;
		rd.FerryMarkers(markers);
		if (markers.empty() && ferries.empty()) return;
		std::unordered_set<int> guarded;
		for (const auto& e : grouper.entries)
			for (const RLeg& l : e.second.legs) if (l.hasTarget) guarded.insert(static_cast<int>(l.target));
		std::unordered_set<int> live;
		for (const int m : markers) {
			RFerryFacts f;
			if (!rd.Ferry(m, f) || !f.hasEnds) continue;
			if (!(inSet.count(m) != 0 || (f.hasT && inSet.count(f.t) != 0) || (f.hasEm && inSet.count(f.em) != 0) || guarded.count(m) != 0)) continue;
			live.insert(m);
			const auto it = ferries.find(m);
			if (f.hasPos && !(it != ferries.end() && it->second.sx == f.sx && it->second.sz == f.sz && it->second.ex == f.ex && it->second.ez == f.ez && it->second.single == f.single
					&& std::equal(f.via.begin(), f.via.end(), it->second.via.begin(), it->second.via.end(), [](const P3& a, const P3& b) { return a.x == b.x && a.z == b.z; }))) {
				RFerry& fr = ferries[m];
				fr.sx = f.sx; fr.sz = f.sz; fr.ex = f.ex; fr.ez = f.ez; fr.via = f.via; fr.single = f.single;
				QueueFerry(m);
			}
		}
		for (auto it = ferries.begin(); it != ferries.end();) {
			if (live.count(it->first) != 0) { ++it; continue; }
			FreeFerry(it->second);                                  // DropFerry: a queued rebuild then finds nothing
			it = ferries.erase(it);
		}
	}
	// EmitFerry: start beacon to end through the route's points, straight on the ground (the transport flies it), in the ferry
	// style; a ring at each of them. A route of the beacon alone (MO11) is its ring
	void EmitFerry(const RFerry& fr, const RibbonReader& rd) {
		tmp.clear();
		auto H = [&rd](LuaNumber x, LuaNumber z) { return rd.Height(x, z); };
		const std::array<float, 4> col = FerryColour(oldHues);
		const auto ring = [&](const FPt& p) {
			Put(tmp, look, p.x, p.y, p.z, 0, p.x, p.y, p.z, 0, col[0], col[1], col[2], 1, beaconR, 1, false, false, 0, MarkerShape(112), 0);
		};
		const auto at = [&](const P3& v) { return FPt{v.x, std::max(rd.Height(v.x, v.z), LuaNumber(0)) + look.lift, v.z, 0}; };
		if (fr.single) return ring(at(P3{fr.sx, 0, fr.sz}));
		LuaNumber u = 0;
		std::vector<P3> points{P3{fr.sx, 0, fr.sz}};
		points.insert(points.end(), fr.via.begin(), fr.via.end());
		points.push_back(P3{fr.ex, 0, fr.ez});
		const std::vector<FPt> f = Follow(points, H, u, look.lift, look, pw);
		const LuaNumber fw = LineHalf(ferryHalf, 1, look);       // fr.units is never set: one unit
		EmitRibbon(tmp, look, f, col, 0, fw, false, 0, false, 1);
		std::vector<FPt> marks{f.front(), f.back()};
		for (const P3& v : fr.via) marks.push_back(at(v));
		for (const FPt& p : marks) ring(p);
	}
	void SlotFerry(int m, const RibbonReader& rd) {
		const auto it = ferries.find(m);
		if (it == ferries.end()) return;                          // dropped since it was queued (the Lua: n = 0, nothing to free)
		RFerry& fr = it->second;
		EmitFerry(fr, rd);
		const int n = static_cast<int>(tmp.size());
		if (fr.first >= 0 && n > fr.cap) FreeFerry(fr);
		if (fr.first < 0) {
			if (!slots.Alloc(std::max(n, 1), fr.first, fr.cap)) { fr.first = -1; return; }
			fr.nInst = 0;
		}
		if (n < fr.nInst) Clear(fr.first + n, fr.nInst - n);
		fr.nInst = n;
		if (n == 0) return;
		fr.keySel = FerrySelected(m, rd);
		const float key = static_cast<float>((fr.first + 1) * (fr.keySel ? 1 : -1));
		for (int i = 0; i < n; ++i) {
			tmp[i][19] = key;
			inst[fr.first + i] = tmp[i];
			unitOf[fr.first + i] = -1;                               // nothing follows a unit: no unit data
		}
		uploads.push_back({fr.first, n, false});
		reslots += 1;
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
		const std::vector<LegKey> oldLegs = DropLegs(g.gid);
		if (g.n == 0) { PassLegs(g.gid, oldLegs); FreeSlot(g); grouper.Release(h); return; }   // a dead group: its handle may be used again
		++waypointRevision;
		Emit(g, rd);
		PassLegs(g.gid, oldLegs);   // only the legs this redraw no longer has go to another group
		const int n = static_cast<int>(tmp.size());
		g.hasBox = !g.waypoints.empty();
		g.box = {HUGE_VALF, HUGE_VALF, -HUGE_VALF, -HUGE_VALF};
		for (const auto& l : g.waypoints) {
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
		if (g.leader == watchedUnit && legTrace) legTrace->slot = g.first;
		uploads.push_back({g.first, n, true});
		reslots += 1;
	}

	void Totals() {
		lines = 0; rallies = 0; instances = 0; pathLegs = 0;
		for (const int h : grouper.list) {
			const RGroup& g = grouper.pool[h];
			lines += g.lines; rallies += g.rallies; instances += g.nInst;
			if (g.first >= 0 && g.nInst > 0) pathLegs += g.pathLegs;
		}
		groups = static_cast<int>(grouper.list.size());
		ferryCount = 0;
		for (const auto& f : ferries) {
			if (f.second.first < 0 || f.second.nInst == 0) continue;
			++ferryCount;
			instances += f.second.nInst;
		}
	}

	size_t ReadPath(int unit, RibbonPath& path, const RibbonReader& rd) const {
		if (replayTrace != nullptr) replayTrace->Add(std::string(replayTrace->polling ? "poll=" : "lazy=") + std::to_string(unit));
		rd.EstimatedPath(unit, path);
		if (unit == watchedUnit) {
			path.sampleDraw = watchDraw;
			path.sampleStep = watchStep;
		}
		LuaNumber x = 0, z = 0;
		return rd.UnitPos(unit, x, z) ? NearestPathNode(path, x, z, pw) : 0;
	}

	static bool HasEstimatedLeg(const RGroup& g, const REntry& lead) {
		return !g.legs.empty() && Pathed(g.legs.front().id) && !lead.hasAir && !g.legs.front().build;
	}

	void RefreshPathLeaders() {
		if (!leadersStale) return;
		leaders.clear();
		for (const int h : grouper.list) {
			const RGroup& g = grouper.pool[h];
			if (g.n > 0 && HasEstimatedLeg(g, grouper.entries.at(g.leader))) leaders.push_back(g.leader);
		}
		leadersStale = false;
	}

	void PollPaths(const RibbonReader& rd) {
		paths.Frame(leaders, [&](int unit, RibbonPath& path) { return ReadPath(unit, path, rd); },
			[&](int unit) {
				const auto entry = grouper.entries.find(unit);
				if (entry != grouper.entries.end() && Queue(entry->second.group) && replayTrace != nullptr)
					replayTrace->Add("requeue=" + std::to_string(unit) + ":" + TraceGroup(entry->second.group));
			});
	}

	std::vector<std::vector<P3>> MakeLegs(RGroup& g, const REntry& lead, P3 start, const RibbonReader& rd);

	// Emit both looks at their original call site. Path follows the first estimated route; ribbon connects its waypoints.
	void Emit(RGroup& g, const RibbonReader& rd) {
		tmp.clear();
		g.waypoints.clear();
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
		std::vector<std::vector<P3>> legPts = MakeLegs(g, lead, P3{sx, 0, sz}, rd);
		// item 6: lanes where other groups' lines meet this one at a waypoint
		LuaNumber prevOff = 0;
		for (size_t i = 0; i < g.legs.size(); ++i) {
			const RLeg& leg = g.legs[i];
			// shared legs: one line per leg, so no fan lane past the first waypoint
			const LuaNumber off = 0;   // was FanLane(...): lanes split one shared order into parallel lines
			if (off != 0 || prevOff != 0) legPts[i] = FanOffset(legPts[i], i > 0 ? prevOff : 0, off, pw);
			prevOff = off;
		}
		LuaNumber u = 0;
		for (size_t i = 0; i < g.legs.size(); ++i) {
			const RLeg& leg = g.legs[i];
			const int li = static_cast<int>(i) + 1;
			if (i > 0 && !leg.build && !ClaimLeg(g.gid, KeyOfLeg(leg.id, g.legs[i - 1].x, g.legs[i - 1].z, leg.x, leg.z))) {
				if (!leg.closing) g.waypoints.push_back({leg.x, leg.z, li, leg.id});   // another group draws it: still hoverable
				continue;
			}
			std::vector<FPt> f = Follow(legPts[i], H, u, look.lift, look, pw);
			LuaNumber wl = w;
			if (i == 0 && lead.hasAir) { f = AirFirstLeg(f, lead.air, look); wl = w * look.airFirstW; }
			const std::array<float, 4> col = RibbonColour(leg.fam, oldHues);
			std::array<float, 4> lcol = col;
			if (leg.build) lcol[3] = 0.5f;                            // UI-153 v7 R16: the translucent build leg (the shader reads 0.5)
			const FPt e = f.back();
			if (i == 0 && lead.unit == watchedUnit && legTrace) legTrace->drawnEnd = {e.x, e.y, e.z};
			// UI-153 v11 R23: no start node at the unit (the line starts at the unit with nothing drawn there)
			const size_t pieces = tmp.size();
			if (!lead.rally) EmitRibbon(tmp, look, f, lcol, static_cast<LuaNumber>(li), wl, false, 0, i == 0, 0);
			if (leg.id == CMD_MOVE) for (size_t k = pieces; k < tmp.size(); ++k) tmp[k][17] = SHAPE_MOVE_LINE;   // UI-153 v10 R18: ext.y marks the move line
			// bug 29 (owner 2026-12-26): no outline round a build site; the ghost model shows it (HudBuildSites)
			LuaNumber hx = leg.x - (i > 0 ? g.legs[i - 1].x : headX), hz = leg.z - (i > 0 ? g.legs[i - 1].z : headZ);
			const LuaNumber hl = std::sqrt(hx * hx + hz * hz);
			if (hl > look.headingMin) { hx = hx / hl; hz = hz / hl; }
			// UI-153 R8: a short path or a fan lane can move the drawn marker
			// away from the requested point. The build footprint stays at the site.
			if (!leg.closing && leg.build && tmp.size() > pieces) g.waypoints.push_back({leg.x, leg.z, li, leg.id});
			if (!leg.closing && !leg.build && static_cast<int>(tmp.size()) < look.maxInst) {
				marker(e.x, e.z, col, markW, leg.shape, li, hx, hz);
				g.waypoints.push_back({e.x, e.z, li, leg.id});
			}
		}
		// bug-queue-lines (PARITY): a member further along the shared path draws only its own short leg to its next point
		if (g.n > 1) for (const int m : g.members) {
			const REntry& me = grouper.entries.at(m);
			const size_t at = static_cast<size_t>(std::max(0, me.skip));
			if (at == 0 || at >= g.legs.size() || static_cast<int>(tmp.size()) >= look.maxInst) continue;
			LuaNumber mx = me.x, mz = me.z;
			rd.UnitPos(m, mx, mz);
			const RLeg& to = g.legs[at];
			LuaNumber u0 = 0;
			const std::vector<FPt> mf = Follow({P3{mx, 0, mz}, P3{to.x, 0, to.z}}, H, u0, look.lift, look, pw);
			EmitRibbon(tmp, look, mf, RibbonColour(to.fam, oldHues), static_cast<LuaNumber>(at + 1), ThinHalf(radius, look), false, 0, true, 0);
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
