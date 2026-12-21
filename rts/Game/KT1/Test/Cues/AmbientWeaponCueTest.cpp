/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sound cues (port 23-001, 23-007): when the ambient, weapon and ability cues are raised.

#include <string>
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Cues/AbilityCue.h"
#include "Game/KT1/Core/Cues/CueState.h"
#include "Game/KT1/Core/Toggles/ToggleCaps.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Cues;
using KT1::Core::Rate;

namespace {
struct Fixture {
	CueConfig config;
	CueState state;
	CueParams params;
	Fixture() {
		Rate::SetStepsPerSecond(10);
		state.Init(64, 8, config);
		params = MakeParams(config);
		state.AddUnit(5, {true, false, false});
	}
};
std::string S(const char* s) { return s == nullptr ? std::string("<none>") : std::string(s); }
} // namespace

KT1_CASE("CUE-AMBIENT-IDLE", "an idle unit's active lane raises the active_loop once on, once off") {
	Fixture f;
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(!LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK_EQ(S(LaneLoopEvent(static_cast<Lane>(TopLane(LANE_ACTIVE)))), std::string("active_loop"));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, false));
}

KT1_CASE("CUE-AMBIENT-SWITCH", "the active loop stops when the unit's switch goes off and starts again when it goes on") {
	namespace TC = KT1::Core::Toggles;
	for (const TC::Cap cap : {TC::Cap::Shield, TC::Cap::Jamming, TC::Cap::Intel, TC::Cap::Production, TC::Cap::Stealth, TC::Cap::Cloak}) {
		Fixture f;
		const uint32_t caps = TC::Value(cap);
		const uint32_t on = TC::Set(0, cap, !TC::Inverted(cap));
		const uint32_t off = TC::Flip(on, cap);
		const auto step = [&](uint32_t bits) { return LaneStep(f.state, 5, LANE_ACTIVE, ActiveLoopOn(true, true, TC::PausedLook(caps, bits))); };
		KT1_CHECK(step(on));
		KT1_CHECK(!step(on));
		KT1_CHECK(step(off));
		KT1_CHECK(!step(off));
		KT1_CHECK(step(on));
	}
	KT1_CHECK(ActiveLoopOn(true, true, TC::PausedLook(0, 0)));   // no switch: it sounds from the finish on
	KT1_CHECK(ActiveLoopOn(true, true, TC::PausedLook(TC::Value(TC::Cap::Weapon), 0)));   // a mode is not a pause
	KT1_CHECK(!ActiveLoopOn(true, false, false));
	KT1_CHECK(!ActiveLoopOn(false, true, false));
}

KT1_CASE("CUE-AMBIENT-LANES", "each lane has its loop event, the top lane wins over the idle hum") {
	KT1_CHECK_EQ(S(LaneLoopEvent(Lane::Build)), std::string("build_loop"));
	KT1_CHECK_EQ(S(LaneLoopEvent(Lane::Capture)), std::string("capture_loop"));
	KT1_CHECK_EQ(S(LaneLoopEvent(Lane::Reclaim)), std::string("reclaim_loop"));
	KT1_CHECK_EQ(S(LaneLoopEvent(Lane::Enhance)), std::string("enhance_loop"));
	KT1_CHECK_EQ(S(LaneLoopEvent(Lane::Teleport)), std::string("teleport_loop"));
	KT1_CHECK_EQ(S(LaneLoopEvent(Lane::Beam)), std::string("beam_loop"));
	KT1_CHECK_EQ(S(LaneLoopEvent(Lane::None)), std::string("<none>"));
	KT1_CHECK(TopLane(LANE_ACTIVE | LANE_BUILD) != static_cast<uint8_t>(Lane::Active));
}

KT1_CASE("CUE-WEAPON-CHARGE", "weapon_charge once per wind-up episode") {
	Fixture f;
	KT1_CHECK(ChargeStep(f.state, 5, 0.3f) == ChargeCue::Start);
	KT1_CHECK(ChargeStep(f.state, 5, 0.8f) == ChargeCue::None);
	KT1_CHECK(ChargeStep(f.state, 5, 0.0f) == ChargeCue::None);
	KT1_CHECK(ChargeStep(f.state, 5, 0.1f) == ChargeCue::Start);
}

KT1_CASE("CUE-WEAPON-BARREL", "barrel_start on tracking, barrel_stop when it ends, nothing between") {
	Fixture f;
	KT1_CHECK(BarrelStep(f.state, 5, true) == BarrelCue::Start);
	KT1_CHECK(BarrelStep(f.state, 5, true) == BarrelCue::None);
	KT1_CHECK(BarrelStep(f.state, 5, false) == BarrelCue::Stop);
}

KT1_CASE("CUE-ABILITY-FUEL", "fuel_low once on the edge, fuel_empty and refuel on their events") {
	KT1_CHECK_EQ(S(FuelCue(3, false)), std::string("fuel_low"));
	KT1_CHECK_EQ(S(FuelCue(3, true)), std::string("<none>"));
	KT1_CHECK_EQ(S(FuelCue(1, true)), std::string("fuel_empty"));
	KT1_CHECK_EQ(S(FuelCue(2, true)), std::string("refuel"));
	KT1_CHECK_EQ(S(FuelCue(4, false)), std::string("<none>"));   // gauge: silent
}

KT1_CASE("CUE-ABILITY-JAM-LAUNCH", "jam_on/off only on a change; the launch cue by silo kind") {
	KT1_CHECK_EQ(S(JamCue(false, true)), std::string("jam_on"));
	KT1_CHECK_EQ(S(JamCue(true, false)), std::string("jam_off"));
	KT1_CHECK_EQ(S(JamCue(true, true)), std::string("<none>"));
	KT1_CHECK_EQ(S(LaunchCue(true)), std::string("launch_strategic"));
	KT1_CHECK_EQ(S(LaunchCue(false)), std::string("launch_tactical"));
}
