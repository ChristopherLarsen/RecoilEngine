/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: the sim half of the sound cues (LUA-FREE D10): the facts it reads from the engine and the one way a cue
// leaves the sim. Shared by the rule (KT1Cues.cpp), the cue API (CueApi.cpp) and the bridge. Outputs only: nothing here
// is read by the simulation.

#ifndef KT1_RULES_CUE_SIM_H
#define KT1_RULES_CUE_SIM_H

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Cues/CueState.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Host/SimContext.h"
#include "System/float3.h"

class CUnit;

namespace KT1::CueAudio { struct Manager; }

namespace KT1::Cues {

constexpr const char* NAME = "Cues";
// DESIGN: check keys per elmo: fine enough that two impacts of one step do not share a key and pair crosswise. Lua reads it
// (Spring.KT1.Cues.CheckGrid) and answers with the same grid
constexpr float CHECK_GRID = 256.0f;

// what a cue is about
struct Subject {
	int unit = -1;                    // negative: a point
	int def = 0;
	int team = -1;
	int weapon = 0;                   // the weapon def of a fire or impact cue
	float3 pos;
	std::string_view variant;
};

Subject Of(const CUnit* unit);

class CueSim {
public:
	void Init(const Core::Cues::CueConfig& config, int maxUnits, int weaponDefs);
	void Step(const SimContext& c);        // FrameStart: the step's number; movement and build loops are due
	// raises the step's movement cues under the limit, then looks at the build loops when they are due. The gadget calls it
	// (Spring.KT1.Cues.Moves), on and in check mode, where it did both itself: after its ability cues of the step and before
	// the cues of unit scripts. AfterUnits calls it when nothing else did. Without the unit pass's move step the gadget
	// gives the order it walked its units in (`order`), so a step at the limit keeps the ones it kept; nullptr: by id
	void FlushMoves(const std::vector<int>* order = nullptr);
	// a new count under the limit (Spring.KT1.Cues.Refill): the gadget calls it where it resets its own, at the start of its
	// GameFrame, so what earlier GameFrame handlers raised is charged to the count before, as in the gadget
	void Refill();
	void EndStep();                        // FrameEnd: the next step's budget, for a gadget that never calls Refill
	// shots, impacts and destroyed units, heard from the engine's call-ins directly after LuaRules, where the gadget
	// (the last of the gadgets) heard them: the limit is spent in the gadget's order, nested explosions included
	void Listen();
	void Unlisten();
	void Shot(int weaponDef, int owner, const float3& pos);
	void Impact(int weaponDef, const CUnit* owner, const float3& pos, bool hitUnit);
	// a weapon's charge wind (UnitScriptShots' Wind): weapon is 1-based, as the charge rule numbers it; a weapon whose
	// charge is over 0 raises weapon_charge once per charge episode (ChargeStep)
	void ChargeWind(int unit, int weapon, float progress);
	void Created(const CUnit* unit);
	void Builds(const CUnit* builder, int target);   // the builder's own construct sound, as it starts on a target
	void Forget(int unit);
	// check mode: the gadget sent a cue the engine does not hear of (an ability cue); it takes its place under the limit
	void Spend();
	bool Checking() const { return check; }   // check mode: nothing is delivered

	// a cue under the step's limit; false: cut. check: reported to Host/Check instead of sent.
	bool Send(std::string_view cue, const Subject& subject);
	void Deliver(std::string_view cue, const Subject& subject);   // its place is already taken (Core Admitted): logged and sent
	void Emit(std::string_view cue, const Subject& subject);      // outside the limit (shields, as before)
	void Loop(int unit, bool on);                                 // a builder's loop: outside the limit
	void LoopKind(int unit, uint8_t kind, bool on);               // a lane (or the beam's 7) on or off: outside the limit
	// one lane bit of a unit on or off, with its gain/loss one-shots; the loop event goes out when the lane that
	// sounds changes. Outside the limit, like Loop.
	void Lane(int unit, uint8_t laneBit, bool on);
	// DS-000184: every loop that is on, to a sound manager that comes after its start edge. It reads unit and weapon
	// definitions, so never from Load: they are attached only after it
	void ResumeLoops(CueAudio::Manager& manager);
	void Trigger(std::string_view on, const Subject& subject, std::string_view unitClass, std::string_view weapon);

	Core::Cues::CueState& State() { return state; }
	const Core::Cues::CueParams& Params() const { return params; }

	// LUA-FREE H06 part 2 (Core/Cues/CueSave.h lists what is kept): the state and the adapter's values between calls.
	// Load runs after Init on load; false: refused, and nothing loaded stays.
	void Save(Core::Registry::Writer& out) const;
	bool Load(Core::Registry::Reader& in);

private:
	// a movement change, read as it takes its place under the limit
	struct Move {
		Subject subject;   // as read when the movement cues take their place
		bool moving = false;
	};

	void Moves(int step, const std::vector<int>* order);
	void Loops();
	// one lane bit, with its reclaim/capture gain or loss one-shot (the loop event itself is Lane's, or Loops' once
	// the pass has set every bit); true: the bit changed
	bool ApplyLane(const CUnit* unit, uint8_t laneBit, bool on);
	void Barrels();       // the barrel tracking sounds of weapons that opt in (snd_barrel), and opening and closing
	void Airs();          // take-off, landing and landed of the air units
	void Splashes();      // projectiles that opt in (snd_water_cross) entering and leaving the water

	Core::Cues::CueConfig config;
	Core::Cues::CueParams params;
	Core::Cues::CueState state;
	std::string fireVariant;            // scratch: a shot's variant, read by Trigger as it sends
	std::vector<int> ids;             // scratch: the tracked units, ascending
	std::vector<Move> moves;          // this step's movement changes, not yet raised
	struct Splash {
		int projectile = -1;
		int weapon = -1;
		int8_t under = -1;            // WaterStep's: not seen yet
	};
	// DESIGN: not saved, a unit's first look after a load is silent
	static constexpr int32_t UNSEEN = -2, IDLE = -1;
	std::vector<int32_t> buildTarget; // by unit: what its build lane works on
	std::vector<uint8_t> shore;       // by unit: 0 not seen, 1 on land, 2 in the water
	std::vector<uint8_t> defSounds;   // by unit def: its opt-ins (CueSim.cpp SOUND_), read once
	uint8_t SoundsOf(const CUnit* unit);
	std::vector<Splash> splashes;     // DESIGN: not saved; a projectile in flight at a load crosses silently
public:
	void Track(int projectile, int weaponDef);   // a projectile whose weapon opts in to its water crossings
private:
	bool movesDue = false;            // the movement of this step is still to be read
	bool loopsDue = false;            // the build loops are to be looked at in this step
	bool check = false;
	bool refilledByGadget = false;
	bool logSent = false;
	bool movesFromPass = false;       // mod option unitpass_move: the unit pass decides who moves
	int unitLimit = 0;                // Init's sizes, for a fresh state on Load
	int weaponDefCount = 0;
};

CueSim* ActiveSim();                  // the running rule's sim; nullptr: the rule is off
void SetActiveSim(CueSim* sim);

} // namespace KT1::Cues

#endif
