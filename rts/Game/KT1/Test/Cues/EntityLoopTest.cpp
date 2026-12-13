/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 entity loops (port 23-001): the lane bitmask, which lane sounds, and a beam weapon's loop lifetime.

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
	explicit Fixture(int32_t sps) {
		Rate::SetStepsPerSecond(sps);
		state.Init(64, 8, config);
		params = MakeParams(config);
		state.AddUnit(5, {true, false, false, true});
	}
	int32_t Slot(int32_t id) const { return state.units.SlotOf(id); }
};

} // namespace

KT1_CASE("SND-ENTITY-LANE", "the active lane changes once on and off, repeats change nothing, an unknown unit is a no-op, a lane on stops with its unit") {
	Fixture f(30);
	KT1_CHECK_EQ(f.state.active[f.Slot(5)], uint8_t(1));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(!LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, false));
	KT1_CHECK(!LaneStep(f.state, 5, LANE_ACTIVE, false));
	KT1_CHECK(!LaneStep(f.state, 6, LANE_ACTIVE, true));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(f.state.RemoveUnit(5));
	KT1_CHECK(!f.state.RemoveUnit(5));
}

KT1_CASE("SND-ENTITY-TOP", "a work lane over build over active; clearing the work lane falls back to active; the beam bit never suppresses") {
	Fixture f(30);
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ENHANCE, true));
	uint8_t bits = f.state.lane[f.Slot(5)];
	KT1_CHECK(TopLane(bits) == static_cast<uint8_t>(Lane::Enhance));
	KT1_CHECK(TopLane(bits | LANE_BEAM) == static_cast<uint8_t>(Lane::Enhance));
	KT1_CHECK(TopLane(LANE_BEAM) == static_cast<uint8_t>(Lane::None));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ENHANCE, false));
	bits = f.state.lane[f.Slot(5)];
	KT1_CHECK(TopLane(bits) == static_cast<uint8_t>(Lane::Active));
	KT1_CHECK(LaneStep(f.state, 5, LANE_BUILD, true));
	KT1_CHECK(TopLane(f.state.lane[f.Slot(5)]) == static_cast<uint8_t>(Lane::Build));
	KT1_CHECK(TopLane(LANE_CAPTURE | LANE_BUILD | LANE_ACTIVE) == static_cast<uint8_t>(Lane::Capture));
	KT1_CHECK(TopLane(0) == static_cast<uint8_t>(Lane::None));
}

KT1_CASE("SND-ENTITY-BEAM", "the first admitted beam impact starts the loop, hits inside 12 steps change nothing, it stops once at expiry, another weapon def is its own") {
	Fixture f(30);
	KT1_CHECK_EQ(f.params.beamLoopStopSteps, 12);
	BeginStep(f.state, f.params, 0);
	KT1_CHECK(BeamAdmit(f.state, f.params, 2));
	KT1_CHECK(BeamLaneStep(f.state, f.params, 2) == BeamCue::Start);
	KT1_CHECK(BeamLaneStep(f.state, f.params, 99) == BeamCue::None);
	BeginStep(f.state, f.params, 6);
	KT1_CHECK(BeamAdmit(f.state, f.params, 2));
	KT1_CHECK(BeamLaneStep(f.state, f.params, 2) == BeamCue::None);
	BeginStep(f.state, f.params, 17);
	KT1_CHECK(BeamLaneStep(f.state, f.params, 2) == BeamCue::None);
	BeginStep(f.state, f.params, 18);
	KT1_CHECK(BeamLaneStep(f.state, f.params, 2) == BeamCue::Stop);
	BeginStep(f.state, f.params, 19);
	KT1_CHECK(BeamLaneStep(f.state, f.params, 2) == BeamCue::None);
	KT1_CHECK(BeamAdmit(f.state, f.params, 3));
	KT1_CHECK(BeamLaneStep(f.state, f.params, 3) == BeamCue::Start);
	KT1_CHECK(BeamLaneStep(f.state, f.params, 2) == BeamCue::None);
}
