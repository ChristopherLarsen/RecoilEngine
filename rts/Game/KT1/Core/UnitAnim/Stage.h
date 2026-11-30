/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the build stages of scripts/pm/work.lua (Q36; StageUpdate), stepped where the Lua's Work.Tick ran: inside the
// unit's anim Loop tick (LUA-FREE S36). No engine include.
//
// A structure under construction shows its parts as the work advances: the base mass first (stage 0 below 40 percent), the working
// parts (group 1) from 40 percent, the weapons and the shield (group 2) from 80 percent, everything when finished (stage 3). On a stage
// change every staged piece shows when the stage reaches its group, else hides. Probes: build.stage (0 to 3), build.hidden.

#ifndef KT1_CORE_UNITANIM_STAGE_H
#define KT1_CORE_UNITANIM_STAGE_H

#include <cstdint>
#include <vector>

namespace KT1::Core::UnitAnim {

struct StageCall {
	int32_t piece;   // the engine piece number
	bool show;
};

struct StageState {
	int32_t stage = -1;   // the stage last applied (-1: none yet, the Lua's X.stage nil)
	// probes (work.lua Init sets 3 and 0)
	int32_t probeStage = 3;   // DESIGN: work.lua Init build.stage
	int32_t hidden = 0;
};

namespace Stage {
	constexpr float GROUP_B = 0.4f;   // PARITY: work.lua, the build progress the working parts show from
	constexpr float GROUP_C = 0.8f;   // PARITY: work.lua, the build progress the weapons and shield show from
	constexpr int FINISHED = 3;       // DESIGN: work.lua, the stage of a finished unit
	constexpr int LAST_GROUP = 2;     // DESIGN: work.lua, groups 1 (working parts) and 2 (weapons, shield)

	// work.lua StageUpdate: the stage from the unit's build state
	inline int Of(bool building, float prog) {
		if (!building) return FINISHED;
		return prog < GROUP_B ? 0 : (prog < GROUP_C ? 1 : 2);
	}

	// pieces[i] shows from stage groups[i] (1 or 2); the calls are made only when the stage changes
	inline void Update(StageState& s, int stage, const std::vector<int>& pieces, const std::vector<int>& groups, std::vector<StageCall>& out) {
		if (stage == s.stage) return;
		s.stage = stage;
		int hidden = 0;
		for (size_t i = 0; i < pieces.size(); ++i) {
			const bool show = stage >= groups[i];
			out.push_back({pieces[i], show});
			if (!show) ++hidden;
		}
		s.probeStage = stage;
		s.hidden = hidden;
	}
} // namespace Stage

// what the saved game keeps of one unit's build stages
struct StageSaved {
	std::vector<int> pieces, groups;
	StageState s;
};

} // namespace KT1::Core::UnitAnim

#endif
