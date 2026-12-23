/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sound cues (LUA-FREE D10): the rules snd_events held, at 30 and 10 sim steps per second.

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Cues/CueEvents.h"
#include "Game/KT1/Core/Cues/CueState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Cues;
using KT1::Core::Rate;
using KT1::Core::TeamRelation;

KT1_CASE("CUES-ORIGIN", "ownerless points, unit zero and map-edge alerts keep distinct playback identities") {
	CueEvent event;
	KT1_CHECK(!event.HasUnit() && event.team < 0 && LogUnit(event.unit) == 0);
	event.unit = 0;
	event.team = 0;
	KT1_CHECK(event.HasUnit() && LogUnit(event.unit) == 0 && LogUnit(42) == 42);
	CueAlertEvent alert;
	KT1_CHECK(!alert.HasPosition());
	alert.z = 80.0f;
	KT1_CHECK(alert.HasPosition());
}

KT1_CASE("CUES-PAUSE-BUILD-LOOP", "a paused builder or factory sounds no build loop; unpaused it resumes; other lanes unchanged") {
	KT1_CHECK(PausedWork(LANE_BUILD, true) == 0);
	KT1_CHECK(PausedWork(LANE_BUILD, false) == LANE_BUILD);
	KT1_CHECK(PausedWork(LANE_CAPTURE, true) == LANE_CAPTURE);
	KT1_CHECK(PausedWork(0, true) == 0 && PausedWork(0, false) == 0);
}

KT1_CASE("CUES-PAUSE-BUILD-START", "Unit.lua:592-596: a builder that goes on after a pause makes no new start; another site does") {
	int32_t seen = -2;
	KT1_CHECK(!BuildStarts(seen, 7, false) && seen == 7);   // first look: no sound
	KT1_CHECK(!BuildStarts(seen, -1, true) && seen == 7);
	KT1_CHECK(!BuildStarts(seen, 7, false));
	KT1_CHECK(!BuildStarts(seen, -1, true) && BuildStarts(seen, 8, false));
	KT1_CHECK(!BuildStarts(seen, -1, false) && BuildStarts(seen, 8, false));
}

KT1_CASE("CUES-PAUSE-RECLAIM-LOOP", "DS-000017: a paused reclaim sounds no reclaim loop, as FAF OnPaused stops ReclaimLoop; unpaused it resumes") {
	KT1_CHECK(PausedWork(LANE_RECLAIM, true) == 0);
	KT1_CHECK(PausedWork(LANE_RECLAIM, false) == LANE_RECLAIM);
}

KT1_CASE("CUES-DS106-CAPTURE-DEAD", "DS-000106: a capture of an already dead target ends before it starts; one under way and a live target go on") {
	KT1_CHECK(CaptureEnds(true, false));
	KT1_CHECK(!CaptureEnds(true, true));
	KT1_CHECK(!CaptureEnds(false, false) && !CaptureEnds(false, true));
}

namespace {

struct Fixture {
	CueConfig config;
	CueState state;
	CueParams params;
	explicit Fixture(int32_t sps) {
		Rate::SetStepsPerSecond(sps);
		state.Init(64, 8, config);
		params = MakeParams(config);
		state.AddUnit(5, {true, true, false});
	}
	int Admitted(int32_t steps, int32_t asked) {
		int n = 0;
		for (int32_t s = 0; s < steps; ++s) {
			BeginStep(state, params, s);
			for (int32_t k = 0; k < asked; ++k) n += Admit(state) ? 1 : 0;
		}
		return n;
	}
};

FuelFacts Fuel(float fuel, bool pad = false, float health = 100.0f) { return {fuel, 100.0f, -1.0f, pad, health, 100.0f}; }

} // namespace

KT1_CASE("SND-PARAMS", "seconds become steps of the rate; counts the gadget made in frames are a step's at any rate") {
	const Fixture a(30);
	KT1_CHECK_EQ(a.params.moveCheckSteps, 10);
	KT1_CHECK_EQ(a.params.beamGapSteps, 6);
	KT1_CHECK_EQ(a.params.movingSpeed, 0.3f);
	KT1_CHECK_EQ(a.params.captureStallSteps, 30);
	KT1_CHECK_EQ(a.params.shieldHitGapSteps, 8);
	const Fixture b(10);
	KT1_CHECK_EQ(b.params.moveCheckSteps, 3);
	KT1_CHECK_EQ(b.params.beamGapSteps, 6);
	KT1_CHECK_EQ(b.params.movingSpeed, 0.3f);
	KT1_CHECK_EQ(b.params.captureStallSteps, 30);
	KT1_CHECK_EQ(b.params.buildCheckSteps, 10);
	CueConfig zero;
	zero.build_check_steps = 0;
	zero.capture_stall_steps = 0;
	KT1_CHECK_EQ(MakeParams(zero).buildCheckSteps, 1);
	KT1_CHECK_EQ(MakeParams(zero).captureStallSteps, 1);
}

KT1_CASE("SND-LIMIT-30", "16 a step; the rest is counted as cut; unused ones are not saved") {
	Fixture f(30);
	KT1_CHECK_EQ(f.Admitted(30, 20), 480);
	KT1_CHECK_EQ(f.state.cut, 120u);
	BeginStep(f.state, f.params, 30);
	BeginStep(f.state, f.params, 31);
	int n = 0;
	for (int k = 0; k < 40; ++k) n += Admit(f.state) ? 1 : 0;
	KT1_CHECK_EQ(n, 16);
}

KT1_CASE("SND-LIMIT-10", "16 a step at 10 steps too: the limit is a step's, whatever the rate") {
	Fixture f(10);
	KT1_CHECK_EQ(f.Admitted(10, 100), 160);
	f.config.max_per_step = 2;
	f.state.Init(64, 8, f.config);
	f.params = MakeParams(f.config);
	KT1_CHECK_EQ(f.Admitted(20, 3), 40);
}

KT1_CASE("SND-ROWS", "a row matches its event and filters; gap and per-second limits") {
	Fixture f(10);
	CueRow row = PlainRow("Explosion", "impact");
	KT1_CHECK(RowMatches(row, "Explosion", "tank", "gun", TeamRelation::Enemy));
	KT1_CHECK(!RowMatches(row, "UnitDestroyed", "tank", "gun", TeamRelation::Enemy));
	row.map.weapon = "gun";
	row.map.relation = "allied";
	KT1_CHECK(RowMatches(row, "Explosion", "", "gun", TeamRelation::Own));
	KT1_CHECK(!RowMatches(row, "Explosion", "", "gun", TeamRelation::Enemy));
	KT1_CHECK(!RowMatches(row, "Explosion", "", "laser", TeamRelation::Own));
	f.config.rows[0].max_per_s = 2.0f;
	f.config.rows[1].min_gap_s = 0.5f;
	BeginStep(f.state, f.params, 0);
	KT1_CHECK(RowAdmit(f.state, f.config, 0));
	KT1_CHECK(RowAdmit(f.state, f.config, 0));
	KT1_CHECK(!RowAdmit(f.state, f.config, 0));
	KT1_CHECK(RowAdmit(f.state, f.config, 1));
	BeginStep(f.state, f.params, 4);
	KT1_CHECK(!RowAdmit(f.state, f.config, 1));
	BeginStep(f.state, f.params, 5);
	KT1_CHECK(RowAdmit(f.state, f.config, 1));
	BeginStep(f.state, f.params, 10);
	KT1_CHECK(RowAdmit(f.state, f.config, 0));
	KT1_CHECK(!RowAdmit(f.state, f.config, 99));
}

KT1_CASE("SND-IDS-LOG", "config rows name the first cue ids; the log keeps step, unit, cue and place") {
	Fixture f(30);
	KT1_CHECK_EQ(CueId(f.state, "fire"), 0);
	KT1_CHECK_EQ(CueId(f.state, "move_stop"), 3);
	KT1_CHECK_EQ(CueId(f.state, "dive"), 4);     // DS-000062 rows come after the first four
	KT1_CHECK_EQ(CueId(f.state, "surface"), 5);
	KT1_CHECK_EQ(CueId(f.state, "dock"), 6);     // the first cue no row names
	KT1_CHECK_EQ(CueId(f.state, "dock"), 6);
	BeginStep(f.state, f.params, 7);
	Log(f.state, 5, 4, {1.0f, 2.0f, 3.0f});
	KT1_CHECK_EQ(f.state.log.size(), size_t(1));
	KT1_CHECK_EQ(f.state.log[0].step, 7);
	KT1_CHECK_EQ(f.state.log[0].unit, 5);
}

KT1_CASE("SND-BEAM", "one impact cue of a beam weapon per gap") {
	Fixture f(30);
	BeginStep(f.state, f.params, 0);
	KT1_CHECK(BeamAdmit(f.state, f.params, 2));
	BeginStep(f.state, f.params, 5);
	KT1_CHECK(!BeamAdmit(f.state, f.params, 2));
	KT1_CHECK(BeamAdmit(f.state, f.params, 3));
	BeginStep(f.state, f.params, 6);
	KT1_CHECK(BeamAdmit(f.state, f.params, 2));
}

KT1_CASE("SND-MOVE-LOOP", "each unit once per share; start and stop only on a change; a removed unit ends its loop") {
	Fixture f(30);
	int due = 0;
	for (int32_t s = 0; s < 10; ++s) due += MoveDue(f.params, 5, s) ? 1 : 0;
	KT1_CHECK_EQ(due, 1);
	KT1_CHECK(!MoveChanged(f.state, 5, false));
	KT1_CHECK(MoveChanged(f.state, 5, true));
	KT1_CHECK(!MoveChanged(f.state, 5, true));
	KT1_CHECK(MoveChanged(f.state, 5, false));
	KT1_CHECK(!MoveChanged(f.state, 6, true));            // unknown unit
	f.state.AddUnit(9, {false, false, true});
	KT1_CHECK(LoopChanged(f.state, 9, true));
	KT1_CHECK(MoveChanged(f.state, 5, true));
	KT1_CHECK(!f.state.RemoveUnit(5));
	KT1_CHECK(!LoopChanged(f.state, 9, true));            // moved into the hole, state kept
	KT1_CHECK(f.state.RemoveUnit(9));
	f.state.AddUnit(9, {false, false, true});
	KT1_CHECK(LoopChanged(f.state, 9, true));             // the id again starts blank
}

KT1_CASE("SND-FUEL", "low, empty, refuel and repair once per episode") {
	Fixture f(30);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(50)), 0);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(18)), FUEL_LOW);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(17)), 0);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(0)), FUEL_EMPTY);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(5, true, 50)), FUEL_REFUEL);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(30, true, 60)), FUEL_REPAIR);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(60, true, 70)), 0);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(100, true, 100)), 0);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(10)), FUEL_LOW);
	FuelForget(f.state, 5);
	KT1_CHECK_EQ(FuelStep(f.state, f.params, 5, Fuel(10)), FUEL_LOW);   // seen anew: low and not rising
}

KT1_CASE("SND-CAPTURE", "start at the first progress, one stall after 30 steps without growth or when the work is lost") {
	Fixture f(10);
	BeginStep(f.state, f.params, 1);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.0f) == CaptureCue::None);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.1f) == CaptureCue::Start);
	BeginStep(f.state, f.params, 30);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.1f) == CaptureCue::None);
	BeginStep(f.state, f.params, 31);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.1f) == CaptureCue::Stall);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.1f) == CaptureCue::None);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.2f) == CaptureCue::None);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.0f) == CaptureCue::Stall);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.3f) == CaptureCue::Start);
	CaptureEnd(f.state, 5);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.0f) == CaptureCue::None);
}

KT1_CASE("SND-CAPTURE-SWITCH", "DS-000015: an abandoned target keeps no captor; a new captor starts clean") {
	Fixture f(10);
	f.state.AddUnit(6, {true, true, false});
	BeginStep(f.state, f.params, 1);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 9, 0.5f) == CaptureCue::Start);   // E=9 on A=5
	KT1_CHECK(CaptureStep(f.state, f.params, 6, 9, 0.5f) == CaptureCue::Start);   // E switches to B=6
	KT1_CHECK_EQ(CaptureLeaver(f.state, 5, 6), -1);   // A dies while E captures B: E keeps its lane
	KT1_CHECK_EQ(CaptureLeaver(f.state, 6, 6), 9);    // control: B dies under E
	KT1_CHECK_EQ(CaptureLeaver(f.state, 5, -1), -1);
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 8, 0.0f) == CaptureCue::None);   // fresh F=8 on A: no stall
	KT1_CHECK(CaptureStep(f.state, f.params, 5, 8, 0.1f) == CaptureCue::Start);
	KT1_CHECK_EQ(CaptureLeaver(f.state, 5, 5), 8);
}

KT1_CASE("SND-LAYER", "dive and surface on a change; the first sight plays nothing") {
	Fixture f(30);
	KT1_CHECK(LayerStep(f.state, 5, true) == LayerCue::None);
	KT1_CHECK(LayerStep(f.state, 5, true) == LayerCue::None);
	KT1_CHECK(LayerStep(f.state, 5, false) == LayerCue::Surface);
	KT1_CHECK(LayerStep(f.state, 5, true) == LayerCue::Dive);
}

KT1_CASE("SOUND-SHIELD", "hit sounds at most once per gap; state changes: up, break, fall; gone forgets") {
	Fixture f(30);
	BeginStep(f.state, f.params, 0);
	KT1_CHECK(ShieldHitAdmit(f.state, f.params, 5));
	BeginStep(f.state, f.params, 7);
	KT1_CHECK(!ShieldHitAdmit(f.state, f.params, 5));
	BeginStep(f.state, f.params, 8);
	KT1_CHECK(ShieldHitAdmit(f.state, f.params, 5));
	KT1_CHECK(ShieldStateStep(f.state, 5, 1, false) == ShieldCue::None);
	KT1_CHECK(ShieldStateStep(f.state, 5, 0, true) == ShieldCue::Break);
	KT1_CHECK(ShieldStateStep(f.state, 5, 0, true) == ShieldCue::None);
	KT1_CHECK(ShieldStateStep(f.state, 5, 1, false) == ShieldCue::Up);
	KT1_CHECK(ShieldStateStep(f.state, 5, 0, false) == ShieldCue::Fall);
	KT1_CHECK(ShieldStateStep(f.state, 5, -1, false) == ShieldCue::None);
	KT1_CHECK(ShieldStateStep(f.state, 5, 0, false) == ShieldCue::None);
}

KT1_CASE("SOUND-ZOOM", "a cue is held back above its cut; cut 0 never holds") {
	KT1_CHECK(!ZoomHeld(5000.0f, 0.0f));
	KT1_CHECK(!ZoomHeld(1000.0f, 1000.0f));
	KT1_CHECK(ZoomHeld(1000.5f, 1000.0f));
}

KT1_CASE("SND-LIMIT-FIRST", "a cue raised before the first step passes, under that step's limit") {
	Fixture f(30);
	int n = 0;
	for (int k = 0; k < 20; ++k) n += Admit(f.state) ? 1 : 0;
	KT1_CHECK_EQ(n, 16);
	BeginStep(f.state, f.params, 0);
	n = 0;
	for (int k = 0; k < 20; ++k) n += Admit(f.state) ? 1 : 0;
	KT1_CHECK_EQ(n, 16);
}

KT1_CASE("CUES-DS97-LOOP-EDGE", "a movement loop's start and stop pass a full step and their rows' limits; other cues do not") {
	Fixture f(30);
	f.config.rows = {PlainRow("move_stop", "move_stop"), PlainRow("Explosion", "impact")};
	f.config.rows[0].max_per_s = 1.0f;
	f.config.rows[0].min_gap_s = 1.0f;
	f.state.Init(64, 8, f.config);
	BeginStep(f.state, f.params, 0);
	while (Admit(f.state)) {}
	const uint32_t sent = f.state.sent;
	for (int k = 0; k < 40; ++k) KT1_CHECK(Admitted(f.state, f.config, 0, "move_stop"));
	KT1_CHECK_EQ(f.state.sent, sent + 40u);
	KT1_CHECK(!Admitted(f.state, f.config, 1, "Explosion"));
	BeginStep(f.state, f.params, 1);
	KT1_CHECK(Admitted(f.state, f.config, 0, "move_start"));
	KT1_CHECK_EQ(f.state.budget, f.params.cuesPerStep);   // a loop edge takes no other cue's place
	KT1_CHECK(Admitted(f.state, f.config, 1, "Explosion"));
	KT1_CHECK(LoopEdge("move_start") && LoopEdge("move_stop") && !LoopEdge("move_loop") && !LoopEdge("fire"));
}
