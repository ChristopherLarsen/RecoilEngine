/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sound cues (port 23-007): the weapon sounds' episodes — barrel tracking, the charge wind — and the water fire's variant, at 10 sim steps per second.

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Cues/CueState.h"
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

} // namespace

KT1_CASE("SND-WEAPON-BARREL", "tracking on starts once, on again is silent, off stops once") {
	Fixture f;
	KT1_CHECK(BarrelStep(f.state, 5, false) == BarrelCue::None);
	KT1_CHECK(BarrelStep(f.state, 5, true) == BarrelCue::Start);
	KT1_CHECK(BarrelStep(f.state, 5, true) == BarrelCue::None);
	KT1_CHECK(BarrelStep(f.state, 5, false) == BarrelCue::Stop);
	KT1_CHECK(BarrelStep(f.state, 5, false) == BarrelCue::None);
	KT1_CHECK(BarrelStep(f.state, 5, true) == BarrelCue::Start);
	KT1_CHECK(BarrelStep(f.state, 99, true) == BarrelCue::None);   // unknown unit
}

KT1_CASE("SND-WEAPON-CHARGE", "the first progress over 0 after a reset starts once, complete at the first look included") {
	Fixture f;
	KT1_CHECK(ChargeStep(f.state, 5, 0.0f) == ChargeCue::None);
	KT1_CHECK(ChargeStep(f.state, 5, 1.0f) == ChargeCue::Start);   // a one-frame charge: complete at its first look still cues
	KT1_CHECK(ChargeStep(f.state, 5, 1.0f) == ChargeCue::None);   // held complete: still none
	KT1_CHECK(ChargeStep(f.state, 5, 0.0f) == ChargeCue::None);   // the reset
	KT1_CHECK(ChargeStep(f.state, 5, 0.4f) == ChargeCue::Start);
	KT1_CHECK(ChargeStep(f.state, 5, 0.2f) == ChargeCue::None);   // a fall without a reset (another weapon winding) is no new episode
	KT1_CHECK(ChargeStep(f.state, 5, 0.9f) == ChargeCue::None);
	KT1_CHECK(ChargeStep(f.state, 5, 1.0f) == ChargeCue::None);   // complete after the start: no new cue
	KT1_CHECK(ChargeStep(f.state, 5, 0.1f) == ChargeCue::None);   // still raised: no reset since the completion
	KT1_CHECK(ChargeStep(f.state, 5, 0.0f) == ChargeCue::None);   // the reset
	KT1_CHECK(ChargeStep(f.state, 5, 0.1f) == ChargeCue::Start);  // the next salvo winds again
	KT1_CHECK(ChargeStep(f.state, 99, 0.5f) == ChargeCue::None);  // unknown unit
}

KT1_CASE("SND-WEAPON-WATER", "the water variant needs water and the opt-in") {
	KT1_CHECK_EQ(WaterVariant("heavy", true, true), std::string("heavy_water"));
	KT1_CHECK_EQ(WaterVariant("heavy", true, false), std::string("heavy"));
	KT1_CHECK_EQ(WaterVariant("heavy", false, true), std::string("heavy"));
	KT1_CHECK_EQ(WaterVariant("heavy", false, false), std::string("heavy"));
	KT1_CHECK_EQ(WaterVariant("medium", true, true), std::string("medium_water"));
	// DS-000105: a ship or an aircraft over water (not in the water layer) keeps its own fire, opt-in or not
	KT1_CHECK(!FiresUnderwater(false, false));
	KT1_CHECK(!FiresUnderwater(false, true));
	KT1_CHECK(!FiresUnderwater(true, false));
	KT1_CHECK(FiresUnderwater(true, true));
}

KT1_CASE("SND-WEAPON-SILENT", "a shot whose weapon is marked silent raises no cue; an unmarked one does") {
	// PARITY: projectiles CIFNeutronClusterBomb02 has no Audio table: the bomblets are not heard, only the bomb that threw them
	KT1_CHECK(SilentShot("1"));
	KT1_CHECK(SilentShot("true"));
	KT1_CHECK(!SilentShot(""));
	KT1_CHECK(!SilentShot("0"));
	KT1_CHECK(!SilentShot("false"));
}
