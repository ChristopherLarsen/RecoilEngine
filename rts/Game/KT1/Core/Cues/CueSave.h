/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: what a saved game keeps of system Cues (LUA-FREE H06 part 2). No engine include.
//
// A loaded game's units are not announced again (UnitCreated does not run for them), so the unit set comes from the save
// with every value the rules keep per unit. Kept, in this order:
//   CueState (CueState.h)  the unit index in slot order (so every unit keeps its slot) with every column of each slot;
//                          the step, the budget left in it and the totals sent and cut; by weapon def the last beam
//                          impact step, whether its beam loop is on and the unit it sounds on; by row the last raise
//                          and the raises in its second; the cue names in the order first seen (the ids the log uses);
//                          the step's log.
//   SimSave                what the sim adapter (Rules/Cues/CueSim.h) keeps between calls: movement and build loops still
//                          due this step, the movement changes not yet raised, whether the gadget restarts the count
//                          itself (Spring.KT1.Cues.Refill was called: the one fact the saved Lua handed over and will not
//                          hand again before the first step after a load), and a started beam's last impact subject,
//                          where its beam_stop is sent.
// Not kept (made again at Start from the same config and mod options): the config, the params, check, logSent,
// movesFromPass; the scratch id list. Load needs a state made by Init with the same unit limit, weapon def count and
// config, and refuses another, a value out of range, and a cut chunk.

#ifndef KT1_CORE_CUE_SAVE_H
#define KT1_CORE_CUE_SAVE_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Cues/CueState.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Cues {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: bump when what CueSave writes changes (2: lane/active columns, beam loop state; 3: barrel and charge columns)

// a movement change read and not yet raised (CueSim's Move)
struct MoveSave {
	int32_t unit = 0;
	int32_t def = 0;
	int32_t team = 0;
	int32_t weapon = 0;
	float pos[3] = {0.0f, 0.0f, 0.0f};
	bool moving = false;
};

struct SimSave {
	bool movesDue = false;
	bool loopsDue = false;
	bool refilledByGadget = false;
	std::vector<MoveSave> moves;
};

// what a load accepts
struct SaveLimits {
	int32_t maxUnits = 0;
	int32_t cuesPerStep = 0;   // CueParams::cuesPerStep: the most budget a step holds
};

void SaveState(const CueState& state, Registry::Writer& out);
bool LoadState(CueState& state, Registry::Reader& in, const SaveLimits& limits);   // state: fresh from Init
void SaveSim(const SimSave& sim, Registry::Writer& out);
bool LoadSim(SimSave& sim, Registry::Reader& in, const SaveLimits& limits);

// the whole chunk: state, then the adapter's part; the load reads to the chunk's end
void SaveAll(const CueState& state, const SimSave& sim, Registry::Writer& out);
bool LoadAll(CueState& state, SimSave& sim, Registry::Reader& in, const SaveLimits& limits);

} // namespace KT1::Core::Cues

#endif
