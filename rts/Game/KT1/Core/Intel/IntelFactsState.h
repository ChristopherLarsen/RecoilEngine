/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the state of rule IntelFacts (Rules/Intel/KT1IntelFacts.cpp) and its part of a saved game (LUA-FREE H06 part 2).
// No engine include.
//
// Kept between calls, all of it saved:
//   Cfg       everything Init set: the geometry, steps, cells, switches and the per-def tables (air, lua, cloak, onoff, full).
//             int_coverage remembers it called Init (F.efKey in F.EngInit) and does not call it again after a load, so it is
//             not rebuilt at load: it comes from the save.
//   units     per unit id: fresh, built, nv and its slot
//   freshIds  the units Fresh(u, true) marked since the last Run
//   srcs      per unit id: its source as Source and UnitAnswers set it, its stamps, shot records and placed circles
//   slots     per slot: the unit Lua put there, the unit last read there and its row
//   lastShadow whether the last Run was a shadow (FreeVision reads it)
// Not kept: a Run's lean flag and column stack indices (set at the start of each Run).

#ifndef KT1_CORE_INTEL_FACTS_STATE_H
#define KT1_CORE_INTEL_FACTS_STATE_H

#include <climits>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Intel/IntelFactsCore.h"
#include "Game/KT1/Core/Intel/IntelRecharge.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::IntelFactsCore {

constexpr uint32_t MIN_SAVE_VERSION = 3, SAVE_VERSION = 4;   // DESIGN: bump when what SaveState writes changes (v3: the sonar of walkers, IN3; v4: one wait per unit, IN5)

constexpr int NONE = INT_MIN;          // DESIGN: no ally team
constexpr int NSENS = 4;               // DESIGN: the sensor kinds (the adapter's SENS_NAME order)

struct Placed {                       // a circle placed in a kind's index (VI.PutK's "same" test)
	int a = NONE; int mark = 0;
	float x = 0, z = 0, r2 = -1, ce = 0;
	bool placed = false;
};

struct Sens {                         // one sensor kind's source (int_coverage sources[u][kind])
	bool has = false; float r = 0;
	bool hasDr = false; float dr = 0;
	Stamped st; Shots sh;
	Placed pc;
	bool trail = false; float tlx = 0, tlz = 0, tr2 = 0, tce = 0;   // radar's leaving point (DESIGN)
	bool Emitting(int owner) const { return has && hasDr && dr > 0 && pc.placed && pc.a == owner; }
};

struct Src {
	bool present = false;
	bool hasV = false, hasW = false, nv = false, anySens = false;
	float vr = 0, wr = 0;
	bool hasDr = false; float dr = 0;
	Stamped st; Shots sh;
	bool hasRk = false; float rkx = 0, rkz = 0, rdr = 0; int rda = NONE;
	int landed = -1, under = -1;      // -1: not yet sent
	int slotA = NONE; int mark = 0;   // the ally team its vision circle is placed for, its stamp
	bool trail = false; float tlx = 0, tlz = 0;
	bool calm = false;
	bool upOff = false; float scale = 1.0f;
	float grow = 1.0f;                    // 12-066: share of the vision radius now reached
	bool defDone = false;                 // 12-067: default switch state applied
	Sens sens[NSENS];
};

struct Unit {                         // per unit id
	bool fresh = false, built = false, nv = false;
	int slot = -1;
};

struct SlotRec {                      // per slot (int_coverage's F.slots index)
	int u = -1;                       // the unit Lua put there (Slot), -1: empty
	int readU = -1;                   // the unit last read in this slot (F.ids)
	bool hasRow = false;
	Row row;
};

struct Cfg {
	Rules rules;
	int sensors = 0;                  // the adapter's SENS_LUA
	bool waterSeesSub = false, unfinished = false, ok = false;
	float sensCell[NSENS] = {0, 0, 0, 0};
	std::vector<uint8_t> air, lua, cloak, onoff, full;   // per def
	int reactTicks = 0;                                  // 12-057: frames before re-enabled intel works (0: none)
	std::vector<int> reactDef;                           // 12-015: per def reactivate frames (-1: use reactTicks)
	float growStep = 0, growMin = 1;                     // 12-066: share gained or lost per pass, lowest share
	float growMax = 1;                                   // IN8b: highest share (not saved: the rules are handed again after a load)
	std::vector<uint8_t> grow, defOff, human;            // per def, per def, legacy Lua per ally team
	std::vector<uint8_t> shoreSonar;                     // IN3: per def, its sonar goes off when it leaves the water (not saved, as grow)
	std::vector<uint8_t> freeOmni;                       // per def, its omni stays on when the store is empty (not saved, as grow)
	std::vector<uint8_t> humanTeam;                       // native controller of each owning team, rebuilt on load
	bool HumanOwner(int team, int allyTeam) const {
		const auto& flags = humanTeam.empty() ? human : humanTeam;
		const int index = humanTeam.empty() ? allyTeam : team;
		return index >= 0 && static_cast<std::size_t>(index) < flags.size() && flags[index] != 0;
	}
};

struct State {
	Cfg cfg;
	std::vector<Unit> units;              // per unit id
	std::vector<int> freshIds;            // the units Fresh(u, true) marked since the last Run (cleared there)
	std::vector<Src> srcs;                // per unit id
	std::vector<Core::Intel::UnitWait> waits;   // per unit id: IN5, shared by the rules Intel and IntelCoverage
	std::vector<SlotRec> slots;           // per slot, 1-based as Lua's (slot 0 unused)
	bool lastShadow = false;
};

// the whole state; per unit and per slot only the entries that differ from a new one, ascending: same state, same bytes
void SaveState(const State& s, Core::Registry::Writer& out);
// false, and s left as it was, for a chunk that is cut short or holds what the rule never makes (sizes that disagree, a slot
// out of range, a shot record with columns of different lengths)
// An older save's waits are not kept: what is on works at once, what is off waits when it comes back.
bool LoadState(State& s, Core::Registry::Reader& in, uint32_t version = SAVE_VERSION);

} // namespace KT1::IntelFactsCore

#endif
