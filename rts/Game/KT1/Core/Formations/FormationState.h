/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: formation moves and group guards (frm_formations.lua, frm_guard_rings.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_FORMATIONS_FORMATION_STATE_H
#define KT1_CORE_FORMATIONS_FORMATION_STATE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

#include "FormationHold.h"

namespace KT1::Core::Formations {

constexpr uint32_t SAVE_VERSION = 6;   // DESIGN: the save's format (2: a group's speed values, FRM-001 v8; 3: the back-up, v9 R15; 4: a group's leader and layer, FRM-002 v2; 5: a group's centre, facing, right and kind and a hold's offset, FRM-001 v10; 6: the holds of queued moves, DS-000128)
constexpr uint32_t SAVE_VERSION_NO_NEXT = 5;   // still read: a save without the queued holds

struct Group {                         // the Lua's grp: one formation move's units in slot order, and the route
	std::vector<int32_t> ids;
	Num dx = 0, dz = 0;
	SpeedValues speed;                 // the layout's, when the move was given (FRM-001 v8 R11 to R14, v9 R15)
	int32_t orderFrame = 0;            // the frame the move was given
	bool backedUp = false;             // R15: at most once an order
	UnitId leader = -1;                // FRM-002 v2: the layer's leader (the air group's follows the ground's when merged)
	Layer layer = Layer::Ground;       // FRM-002 v2: this group's layer
	Num cx = 0, cz = 0;                // the centre the slots were laid around, elmos (FRM-001 v10)
	Num fx = 0, fz = 1;                // the facing, normalised
	Num rx = 1, rz = 0;                // right of the facing
	Kind kind = Kind::Line;
	template<class A> void Walk(A& a) {
		int32_t layerInt = static_cast<int32_t>(layer);   // the save walks numbers: the layer as its code (0/1)
		int32_t k = static_cast<int32_t>(kind);           // DESIGN: the save's code for kind
		a(ids, dx, dz, speed.paceFactor, speed.aheadShare, speed.waitingShare, speed.backupPeakShare, speed.backupDistance, speed.backupEndS,
		  orderFrame, backedUp, leader, layerInt, cx, cz, fx, fz, rx, rz, k);
		layer = static_cast<Layer>(layerInt);
		kind = static_cast<Kind>(k);
	}
};
struct Batch {                         // the units that got the same order in one frame
	int32_t team = 0;
	bool shift = false;
	std::vector<float> params;
	std::vector<int32_t> units;        // in the order they came, each once
	template<class A> void Walk(A& a) { a(team, shift, params, units); }
	FormationParams Params() const {
		constexpr size_t P_X = 0, P_Z = 2, P_FX = 3, P_FZ = 4, P_KIND = 5, P_TRAVEL = 6, P_ORDER = 7, P_LAY_X = 8, P_LAY_Z = 9;   // DESIGN: the order's parameters
		const auto at = [this](size_t i) { return i < params.size() ? params[i] : 0.0f; };
		return {at(P_X), at(P_Z), at(P_FX), at(P_FZ), at(P_KIND), at(P_ORDER), params.size() > P_TRAVEL, at(P_TRAVEL),
		        params.size() > P_LAY_Z, at(P_LAY_X), at(P_LAY_Z)};
	}
	BatchKey Key() const { return KeyOf(team, Params(), shift); }
};
struct Guards {                        // one target's guard orders of a frame
	int32_t frame = 0;
	std::vector<int32_t> units;
	template<class A> void Walk(A& a) { a(frame, units); }
};
struct State {
	std::map<int32_t, HoldRecord> held;   // by unit
	std::map<int32_t, Group> groups;
	int32_t lastGroup = 0, served = 0;    // served: formation orders answered
	std::vector<Batch> batches;
	std::map<int32_t, Guards> guards;     // by guarded unit
	std::map<int32_t, std::vector<HoldRecord>> next;   // DS-000128: by unit, the holds of its queued formation moves, in order
	template<class A> void WalkNoNext(A& a) { a(held, groups, lastGroup, served, batches, guards); }
	template<class A> void Walk(A& a) { WalkNoNext(a); a(next); }

	// DS-000128 (each queued command has its own formation in the original): a formation move queued behind a running one
	// waits here, and the running one keeps its slot, group and pace until its order has left the unit's queue.
	// `inQueue(hold)`: the hold's order is still in the unit's queue.
	template<class Q> bool HoldRuns(UnitId id, const Q& inQueue) const {
		const auto it = held.find(id);
		return it != held.end() && inQueue(it->second);
	}
	// The next queued hold due now that the running one is over; the queued ones whose order was taken back go. Null: none.
	template<class Q> const HoldRecord* NextDue(UnitId id, const Q& inQueue) {
		const auto it = next.find(id);
		if (it == next.end() || HoldRuns(id, inQueue)) return nullptr;
		auto& list = it->second;
		list.erase(list.begin(), std::find_if(list.begin(), list.end(), inQueue));
		if (!list.empty()) return &list.front();
		next.erase(it);
		return nullptr;
	}
	void TakeNext(UnitId id) {
		const auto it = next.find(id);
		if (it == next.end()) return;
		held[id] = it->second.front();
		it->second.erase(it->second.begin());
		if (it->second.empty()) next.erase(it);
	}
	void DropHold(UnitId id) {
		held.erase(id);
		next.erase(id);
	}

	// 11-017: a formation order waits for the next frame. A replacement before then
	// supersedes just this member's pending orders, including any queued waypoints.
	void CancelPending(UnitId id) {
		for (Batch& b: batches) std::erase(b.units, id);
		std::erase_if(batches, [](const Batch& b) { return b.units.empty(); });
	}
	void QueueFormation(UnitId id, int32_t team, bool shift, std::vector<float> params) {
		if (!shift) CancelPending(id);
		Batch order{team, shift, std::move(params), {}};
		const BatchKey key = order.Key();
		// A queued return to A after B must follow B, even if A has a batch already.
		auto first = batches.begin();
		if (shift) {
			const auto prev = std::find_if(batches.rbegin(), batches.rend(), [id](const Batch& b) {
				return std::find(b.units.begin(), b.units.end(), id) != b.units.end();
			});
			if (prev != batches.rend() && prev->Key() == key) return;
			first = prev.base();
		}
		auto it = std::find_if(first, batches.end(), [&key](const Batch& b) { return b.Key() == key; });
		if (it == batches.end()) it = batches.insert(it, std::move(order));
		it->units.push_back(id);
	}

	int32_t NewGroup(Num dx, Num dz, const SpeedValues& speed = {}, int32_t frame = 0, UnitId leader = -1, Layer layer = Layer::Ground) {
		groups[++lastGroup] = {{}, dx, dz, speed, frame, false, leader, layer};
		return lastGroup;
	}
	// FRM-001 v10 (CAiFormationInstance::SetCoords): the centre alone moves. False (nothing kept) when the group is
	// missing, the centre is the same (exact) or either coordinate is NaN. The stored offsets and so the
	// unit-to-slot assignment stay; each held member's slot is laid again from its offset round the new centre.
	bool SetGroupCentre(int32_t id, Num x, Num z, Num mu) {
		const auto it = groups.find(id);
		if (it == groups.end()) return false;
		if (std::isnan(x) || std::isnan(z)) return false;
		Group& g = it->second;
		if (x == g.cx && z == g.cz) return false;
		g.cx = x;
		g.cz = z;
		for (auto& kv: held) {
			HoldRecord& m = kv.second;
			if (m.group != id) continue;
			SlotWorld(g.cx, g.cz, g.fx, g.fz, g.rx, g.rz, m.across, m.behind, mu, m.x, m.z);
			m.settledSet = false;   // no longer settled on the slot it just left (CAiFormationInstance::ClearSlotCaches)
			m.retryAt = 0;
		}
		return true;
	}
	// PARITY:MOVE-ATK-2 (CAiFormationInstance::Update): a turn of the facing under 108 degrees (1.8849558 rad) turns
	// the whole template about the centre: the unit-to-slot assignment stays and each slot is laid again from its
	// offset round the new centre and facing. A larger turn lays a new plan. True when the turn is kept this way.
	static bool RigidTurn(Num ofx, Num ofz, Num nfx, Num nfz) {
		const Num dot = ofx * nfx + ofz * nfz;      // both normalised
		return dot > Num(-0.30901699f);              // cos(108 degrees)
	}
	bool SetGroupPose(int32_t id, Num x, Num z, Num fx, Num fz, Num mu) {
		const auto it = groups.find(id);
		if (it == groups.end()) return false;
		if (std::isnan(x) || std::isnan(z) || std::isnan(fx) || std::isnan(fz)) return false;
		Group& g = it->second;
		const bool turned = fx != g.fx || fz != g.fz;
		if (!turned) return SetGroupCentre(id, x, z, mu);
		if (!RigidTurn(g.fx, g.fz, fx, fz)) return false;
		g.cx = x;
		g.cz = z;
		g.fx = fx;
		g.fz = fz;
		g.rx = fz;                                   // across, to the right of the facing (as FormationLayout)
		g.rz = -fx;
		for (auto& kv: held) {
			HoldRecord& m = kv.second;
			if (m.group != id) continue;
			SlotWorld(g.cx, g.cz, g.fx, g.fz, g.rx, g.rz, m.across, m.behind, mu, m.x, m.z);
			m.fx = fx;
			m.fz = fz;
			m.settledSet = false;
			m.retryAt = 0;
		}
		return true;
	}
	// a group that no held unit is of any more goes
	void DropEmptyGroups() {
		for (auto it = groups.begin(); it != groups.end();) {
			bool used = false;
			for (const int32_t id : it->second.ids) {
				const auto h = held.find(id);
				used = used || (h != held.end() && h->second.group == it->first);
				const auto n = next.find(id);
				used = used || (n != next.end() && std::any_of(n->second.begin(), n->second.end(), [&](const HoldRecord& m) { return m.group == it->first; }));
			}
			it = used ? std::next(it) : groups.erase(it);
		}
	}
};

} // namespace KT1::Core::Formations

#endif
