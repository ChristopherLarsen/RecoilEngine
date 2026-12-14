/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the state of rule Intel (Rules/Intel/KT1Intel.cpp), the detection loop, and its part of a saved game
// (LUA-FREE H06 part 2). No engine include.
//
// Kept between frames, all of it saved: the rules, per def data, army groups and turns int_coverage handed it (Rules, Defs,
// Group, Turn, UnitFlags: int_coverage remembers it sent them, F.rk, F.defsSent, F.gk, F.flg, and does not send them again
// after a load), each unit's record (visited since made, its ally team at the last visit, cloak, fake) and each pair's state
// (now, also, set, the frame of the last change). Not kept: a Run's scratch (ids, events, LOS codes), Gaia's ally team (read
// at each Run) and IntelLos's switch (read at Start).

#ifndef KT1_CORE_INTEL_DETECT_STATE_H
#define KT1_CORE_INTEL_DETECT_STATE_H

#include <cstdint>
#include <map>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::IntelDetect {

constexpr uint32_t SAVE_VERSION = 4;   // DESIGN: bump when what Save writes changes

// DESIGN: a pair's detection state (rules/intel.md; int_coverage F.NOW)
constexpr unsigned char ST_NONE = 0, ST_CONTACT = 1, ST_SEEN = 2;   // DESIGN

struct RulesT { bool exact = false, waterSeesSub = false, sonarShips = false, losVerify = false; float cell = 0.0f; int rate = 1; };
struct Def { bool floater = false, jam = false, canMove = false, hover = false, layered = false, radarStealth = false, sonarStealth = false; };   // layered: the def table carried hover (S07g); radarStealth, sonarStealth: the unit hides itself from radar, from sonar (12-027, 12-013)
struct UnitRec { bool seen = false; int ally = -1; bool cloak = false, fake = false; };   // seen: visited since it was made
struct St { unsigned char now = 0; bool also = false, set = false; int frame = -1; };
struct Army { std::vector<int> group; std::vector<St> st; };

struct State {
	RulesT rules;
	bool turns = false;                 // army turns (Turn); turn: the ally team deciding this frame
	int turn = -1;
	std::vector<Def> defs;              // per def id
	std::map<int, Army> armies;         // ascending a: the event order over armies
	std::vector<UnitRec> recs;          // per unit id
};

// every vector's size and its entries that differ from a new one, in id order: the same state gives the same bytes
void Save(const State& s, Registry::Writer& out);
// false, and s left as it was, for a chunk that is cut short or holds a value the rule never makes
bool Load(State& s, Registry::Reader& in);

} // namespace KT1::Core::IntelDetect

#endif
