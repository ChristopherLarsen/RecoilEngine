/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 entity loops (port 23-001): the lane bitmask, which lane sounds, and a beam weapon's loop lifetime.

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Cues/CueSave.h"
#include "Game/KT1/Core/Cues/CueState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Cues;
using KT1::Core::Rate;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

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

KT1_CASE("SND-ENTITY-LANE", "the active lane changes once on and off, repeats change nothing, an unknown unit or a non-lane bit is a no-op, a lane on stops with its unit") {
	Fixture f(30);
	KT1_CHECK_EQ(f.state.active[f.Slot(5)], uint8_t(1));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(!LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, false));
	KT1_CHECK(!LaneStep(f.state, 5, LANE_ACTIVE, false));
	KT1_CHECK(!LaneStep(f.state, 6, LANE_ACTIVE, true));
	KT1_CHECK(!LaneStep(f.state, 5, 0, true));
	KT1_CHECK(!LaneStep(f.state, 5, LANE_ACTIVE | LANE_BUILD, true));
	KT1_CHECK(!LaneStep(f.state, 5, 0x80, true));
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(f.state.RemoveUnit(5));
	KT1_CHECK(!f.state.RemoveUnit(5));
	Fixture beam(30);
	KT1_CHECK(LaneStep(beam.state, 5, LANE_BEAM, true));
	KT1_CHECK(beam.state.RemoveUnit(5));   // a beam lane on is a lane on too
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

KT1_CASE("SND-ENTITY-SAVE", "a lane and its beam loop come back; a chunk that splits loopOn from the build bit or a beam loop from its impact or unit is refused") {
	Fixture f(30);
	BeginStep(f.state, f.params, 5);
	KT1_CHECK(LaneStep(f.state, 5, LANE_ACTIVE, true));
	KT1_CHECK(LaneStep(f.state, 5, LANE_BUILD, true));
	KT1_CHECK(LaneStep(f.state, 5, LANE_CAPTURE, true));
	f.state.beamUnit[1] = 5;
	KT1_CHECK(BeamAdmit(f.state, f.params, 1));
	KT1_CHECK(BeamLaneStep(f.state, f.params, 1) == BeamCue::Start);

	Writer saved;
	SaveAll(f.state, SimSave{}, saved);
	CueState loaded;
	loaded.Init(64, 8, f.config);
	SimSave sim;
	Reader in(saved.Bytes());
	KT1_CHECK(LoadAll(loaded, sim, in, {64, f.params.cuesPerStep}));
	KT1_CHECK_EQ(loaded.lane[loaded.units.SlotOf(5)], uint8_t(LANE_ACTIVE | LANE_BUILD | LANE_CAPTURE));
	KT1_CHECK_EQ(loaded.active[loaded.units.SlotOf(5)], uint8_t(1));
	KT1_CHECK_EQ(loaded.beamOn[1], uint8_t(1));
	KT1_CHECK_EQ(loaded.beamUnit[1], 5);

	const auto refused = [](const CueState& state, const CueParams& params) {
		Writer w;
		SaveAll(state, SimSave{}, w);
		CueState fresh;
		fresh.Init(64, 8, CueConfig{});
		SimSave s;
		Reader r(w.Bytes());
		return !LoadAll(fresh, s, r, {64, params.cuesPerStep});
	};
	CueState split = f.state;   // loopOn says off, the lane says build
	split.loopOn[split.units.SlotOf(5)] = 0;
	KT1_CHECK(refused(split, f.params));
	CueState stale = f.state;   // beam loop on with no admitted impact
	stale.beamStep[1] = -1;
	KT1_CHECK(refused(stale, f.params));
	CueState ownerless = f.state;   // beam loop on with no unit to sound it
	ownerless.beamUnit[1] = -1;
	KT1_CHECK(refused(ownerless, f.params));
}

KT1_CASE("SND-ENTITY-RESUME", "DS-000184: after a save and load every loop that was on is listed once for the new sound manager, though its start edge never comes again; nothing is listed at rest") {
	Fixture f(30);
	f.state.AddUnit(9, {true, false, true, true});
	f.state.AddUnit(2, {true, false, false, false});
	KT1_CHECK(LoopsOn(f.state).empty());
	BeginStep(f.state, f.params, 5);
	KT1_CHECK(MoveChanged(f.state, 9, true));
	KT1_CHECK(LaneStep(f.state, 9, LANE_ACTIVE, true));
	KT1_CHECK(LaneStep(f.state, 9, LANE_BUILD, true));
	KT1_CHECK(BarrelStep(f.state, 5, true) == BarrelCue::Start);
	for (const int32_t wd : {1, 3}) {   // two beams of one unit are two loops
		KT1_CHECK(BeamAdmit(f.state, f.params, wd));
		KT1_CHECK(BeamLaneStep(f.state, f.params, wd) == BeamCue::Start);
		f.state.beamUnit[wd] = 5;
	}

	Writer saved;
	SaveAll(f.state, SimSave{}, saved);
	CueState loaded;
	loaded.Init(64, 8, f.config);
	SimSave sim;
	Reader in(saved.Bytes());
	KT1_CHECK(LoadAll(loaded, sim, in, {64, f.params.cuesPerStep}));
	KT1_CHECK(!MoveChanged(loaded, 9, true));   // the fault: no start edge after the load
	KT1_CHECK(!LaneStep(loaded, 9, LANE_BUILD, true));
	KT1_CHECK(BarrelStep(loaded, 5, true) == BarrelCue::None);

	using Kind = LoopOn::Kind;
	const auto on = LoopsOn(loaded);
	KT1_CHECK_EQ(on.size(), size_t(5));
	if (on.size() == 5) {
		KT1_CHECK(on[0].unit == 5 && on[0].kind == Kind::Barrel);
		KT1_CHECK(on[1].unit == 9 && on[1].kind == Kind::Move);
		KT1_CHECK(on[2].unit == 9 && on[2].kind == Kind::Lane && on[2].lane == static_cast<uint8_t>(Lane::Build));
		KT1_CHECK(on[3].unit == 5 && on[3].kind == Kind::Beam && on[3].weapon == 1);
		KT1_CHECK(on[4].unit == 5 && on[4].kind == Kind::Beam && on[4].weapon == 3);
	}

	KT1_CHECK(MoveChanged(loaded, 9, false));   // the stops still come, and nothing resumes after them
	KT1_CHECK(LaneStep(loaded, 9, LANE_BUILD, false));
	KT1_CHECK(LaneStep(loaded, 9, LANE_ACTIVE, false));
	KT1_CHECK(BarrelStep(loaded, 5, false) == BarrelCue::Stop);
	KT1_CHECK_EQ(LoopsOn(loaded).size(), size_t(2));
}
