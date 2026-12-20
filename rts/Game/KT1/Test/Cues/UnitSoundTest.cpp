/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sound cues (audit-unit-sounds-fix): when the unit sounds fire — air take-off, landing and landed, opening and
// closing, footfalls, build stop, the capture target's own sounds, water deaths and projectile water crossings.

#include <string>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Cues/CueState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Cues;
using KT1::Core::Rate;

namespace {

struct Fixture {
	CueConfig config;
	CueState state;
	Fixture() {
		Rate::SetStepsPerSecond(10);
		state.Init(64, 8, config);
		state.AddUnit(1, {true, false, false, false, true, false, 0.0f});   // an aircraft
		state.AddUnit(2, {false, false, false, false, false, true, 0.0f});  // a unit that opens
		state.AddUnit(3, {true, false, false, false, false, false, 10.0f}); // a walker, stride 10
		state.AddUnit(4, {true, false, false});                             // none of these
	}
};

std::string S(std::string_view v) { return std::string(v); }

} // namespace

KT1_CASE("SND-UNIT-AIR", "climbing from the ground takes off, starting down lands, reaching the ground has landed") {
	Fixture f;
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Bottom) == AirCue::None);   // first look: silent
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Bottom) == AirCue::None);
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Up) == AirCue::TakeOff);
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Top) == AirCue::None);      // climb done: no second take-off
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Down) == AirCue::Landing);
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Down) == AirCue::None);
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Bottom) == AirCue::Landed);
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Top) == AirCue::TakeOff);   // straight to flying from the ground
	KT1_CHECK(AirStep(f.state, 4, AirMotion::Up) == AirCue::None);       // not an aircraft
	KT1_CHECK(AirStep(f.state, 99, AirMotion::Up) == AirCue::None);      // unknown unit
}

KT1_CASE("SND-UNIT-AIR-FIRST", "an aircraft first seen flying is silent until it lands") {
	Fixture f;
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Top) == AirCue::None);
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Down) == AirCue::Landing);
}

KT1_CASE("SND-UNIT-OPEN", "a unit that opts in opens with a target and closes without one, once each") {
	Fixture f;
	KT1_CHECK(OpenStep(f.state, 2, false) == OpenCue::None);
	KT1_CHECK(OpenStep(f.state, 2, true) == OpenCue::Open);
	KT1_CHECK(OpenStep(f.state, 2, true) == OpenCue::None);
	KT1_CHECK(OpenStep(f.state, 2, false) == OpenCue::Close);
	KT1_CHECK(OpenStep(f.state, 2, false) == OpenCue::None);
	KT1_CHECK(OpenStep(f.state, 4, true) == OpenCue::None);   // no opt-in
}

KT1_CASE("SND-UNIT-FOOT", "one footfall per stride walked, left first, alternating; none standing") {
	Fixture f;
	KT1_CHECK(FootStep(f.state, 3, 0.0f) == FootCue::None);
	KT1_CHECK(FootStep(f.state, 3, 6.0f) == FootCue::None);
	KT1_CHECK(FootStep(f.state, 3, 6.0f) == FootCue::Left);    // 12 walked: one stride, 2 left over
	KT1_CHECK(FootStep(f.state, 3, 7.0f) == FootCue::None);    // 9
	KT1_CHECK(FootStep(f.state, 3, 1.0f) == FootCue::Right);   // 10
	KT1_CHECK(FootStep(f.state, 3, 35.0f) == FootCue::Left);   // a long look: one footfall only
	KT1_CHECK(FootStep(f.state, 4, 50.0f) == FootCue::None);   // no stride
}

KT1_CASE("SND-UNIT-BUILD-STOP", "losing the build lane raises build stop; gaining it raises nothing") {
	Fixture f;
	KT1_CHECK_EQ(S(LaneChangeCue(LANE_BUILD, false)), std::string("build_stop"));
	KT1_CHECK(LaneChangeCue(LANE_BUILD, true).empty());
	KT1_CHECK_EQ(S(LaneChangeCue(LANE_RECLAIM, true)), std::string("reclaim_start"));
	KT1_CHECK_EQ(S(LaneChangeCue(LANE_RECLAIM, false)), std::string("reclaim_stop"));
	KT1_CHECK_EQ(S(LaneChangeCue(LANE_CAPTURE, false)), std::string("capture_stop"));
	KT1_CHECK(LaneChangeCue(LANE_ACTIVE, false).empty());
	KT1_CHECK(LaneStep(f.state, 4, LANE_BUILD, true));
	KT1_CHECK(LaneStep(f.state, 4, LANE_BUILD, false));          // the change ApplyLane sends build_stop on
	KT1_CHECK(!LaneStep(f.state, 4, LANE_BUILD, false));         // held off: no second stop
}

KT1_CASE("SND-UNIT-CAPTURED", "the capture target hears its own start, stop and fail") {
	KT1_CHECK_EQ(S(TargetCaptureCue(CaptureCue::Start, 0.1f)), std::string("being_captured_start"));
	KT1_CHECK_EQ(S(TargetCaptureCue(CaptureCue::Stall, 0.4f)), std::string("being_captured_stop"));
	KT1_CHECK_EQ(S(TargetCaptureCue(CaptureCue::Stall, 0.0f)), std::string("being_captured_fail"));
	KT1_CHECK(TargetCaptureCue(CaptureCue::None, 0.5f).empty());
}

KT1_CASE("SND-UNIT-DEATH-WATER", "an aircraft over the sea crashes into water, a hover unit dies on water") {
	DeathFacts air{true, false, true, false};
	KT1_CHECK_EQ(S(DeathWaterCue(air)), std::string("air_water_impact"));
	DeathFacts hover{false, true, true, false};
	KT1_CHECK_EQ(S(DeathWaterCue(hover)), std::string("death_water"));
	DeathFacts land{true, true, false, false};
	KT1_CHECK(DeathWaterCue(land).empty());              // over land
	DeathFacts tank{false, false, true, false};
	KT1_CHECK(DeathWaterCue(tank).empty());              // neither
	DeathFacts captured{false, true, true, true};
	KT1_CHECK(DeathWaterCue(captured).empty());          // a capture is no death
}

KT1_CASE("SND-UNIT-PROJ-WATER", "a projectile crossing the water line enters or leaves it once; the first look is silent") {
	int8_t under = -1;
	KT1_CHECK(WaterStep(under, false) == WaterCross::None);
	KT1_CHECK(WaterStep(under, false) == WaterCross::None);
	KT1_CHECK(WaterStep(under, true) == WaterCross::Enter);
	KT1_CHECK(WaterStep(under, true) == WaterCross::None);
	KT1_CHECK(WaterStep(under, false) == WaterCross::Exit);
	int8_t fired = -1;
	KT1_CHECK(WaterStep(fired, true) == WaterCross::None);   // fired underwater: no entry
	KT1_CHECK(WaterStep(fired, false) == WaterCross::Exit);
}

KT1_CASE("SND-UNIT-REMOVE", "a unit's episodes go with it: a new unit in its slot starts unseen") {
	Fixture f;
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Bottom) == AirCue::None);
	KT1_CHECK(OpenStep(f.state, 2, true) == OpenCue::Open);
	f.state.RemoveUnit(1);
	f.state.RemoveUnit(2);
	f.state.AddUnit(1, {true, false, false, false, true, false, 0.0f});
	f.state.AddUnit(2, {false, false, false, false, false, true, 0.0f});
	KT1_CHECK(AirStep(f.state, 1, AirMotion::Up) == AirCue::None);   // unseen again
	KT1_CHECK(OpenStep(f.state, 2, true) == OpenCue::Open);
}
