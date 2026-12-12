/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: formation moves and group guards (frm_formations.lua, frm_guard_rings.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_FORMATIONS_FORMATION_STATE_H
#define KT1_CORE_FORMATIONS_FORMATION_STATE_H

#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

#include "FormationHold.h"

namespace KT1::Core::Formations {

constexpr uint32_t SAVE_VERSION = 4;   // DESIGN: the save's format (2: a group's speed values, FRM-001 v8; 3: the back-up, v9 R15; 4: a group's leader and layer, FRM-002 v2)

struct Group {                         // the Lua's grp: one formation move's units in slot order, and the route
	std::vector<int32_t> ids;
	Num dx = 0, dz = 0;
	SpeedValues speed;                 // the layout's, when the move was given (FRM-001 v8 R11 to R14, v9 R15)
	int32_t orderFrame = 0;            // the frame the move was given
	bool backedUp = false;             // R15: at most once an order
	UnitId leader = -1;                // FRM-002 v2: the layer's leader (the air group's follows the ground's when merged)
	Layer layer = Layer::Ground;       // FRM-002 v2: this group's layer
	template<class A> void Walk(A& a) {
		int32_t layerInt = static_cast<int32_t>(layer);   // the save walks numbers: the layer as its code (0/1)
		a(ids, dx, dz, speed.paceFactor, speed.aheadShare, speed.waitingShare, speed.backupPeakShare, speed.backupDistance, speed.backupEndS,
		  orderFrame, backedUp, leader, layerInt);
		layer = static_cast<Layer>(layerInt);
	}
};
struct Batch {                         // the units that got the same order in one frame
	int32_t team = 0;
	bool shift = false;
	std::vector<float> params;
	std::vector<int32_t> units;        // in the order they came, each once
	template<class A> void Walk(A& a) { a(team, shift, params, units); }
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
	template<class A> void Walk(A& a) { a(held, groups, lastGroup, served, batches, guards); }

	int32_t NewGroup(Num dx, Num dz, const SpeedValues& speed = {}, int32_t frame = 0, UnitId leader = -1, Layer layer = Layer::Ground) {
		groups[++lastGroup] = {{}, dx, dz, speed, frame, false, leader, layer};
		return lastGroup;
	}
	// a group that no held unit is of any more goes
	void DropEmptyGroups() {
		for (auto it = groups.begin(); it != groups.end();) {
			bool used = false;
			for (const int32_t id : it->second.ids) {
				const auto h = held.find(id);
				used = used || (h != held.end() && h->second.group == it->first);
			}
			it = used ? std::next(it) : groups.erase(it);
		}
	}
};

} // namespace KT1::Core::Formations

#endif
