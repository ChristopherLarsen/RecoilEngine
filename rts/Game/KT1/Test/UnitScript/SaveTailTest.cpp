/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core cases: the end of a saved unit script, read by the version it was written with.

#include <string>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitAnim/RadarClip.h"
#include "Game/KT1/Core/UnitScript/SaveTail.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core;
using Registry::Reader;
using Registry::Writer;
struct Out {
	Writer& w;
	void I(int32_t v) { w.I32(v); }
	void F(float v) { w.F32(v); }
	void B(bool v) { w.Bool(v); }
};
struct In {
	Reader& r;
	void I(int32_t& v) { v = r.I32(); }
	void F(float& v) { v = r.F32(); }
	void B(bool& v) { v = r.Bool(); }
};
}

KT1_RATE_CASE("ANM-RADAR-CLIP", "the saved activation stroke reverses, releases yaw only when deployed and retakes Upgrade at its open pose") {
	namespace LC = UnitAnim::LayerClips;
	namespace R = UnitAnim::RadarClip;
	using R::Action;
	constexpr float END = 5.7f;   // DESIGN: T1-RADAR-A RadarDeploy, the reverse of RadarRetract
	const int rate = testCase.StepsPerSecond();
	const float dt = 1.0f / rate;
	LC::State state;
	state.layers.resize(LC::N_ROLE);
	LC::Layer& start = state.layers[LC::ACTIVATE];
	start.posed = true;
	KT1_CHECK(R::Step(start, END, dt, false, false, false, false) == Action::Pose && start.time == 0);
	for (int i = 0; i < rate; ++i) KT1_CHECK(R::Step(start, END, dt, true, false, false, false) == Action::Pose);
	Writer w;
	Out out{w};
	LC::Walk(out, state);
	const std::string bytes = w.Bytes();
	Reader r(bytes);
	In in{r};
	LC::State restored;
	LC::Walk(in, restored);
	KT1_CHECK(r.Ok() && r.AtEnd() && restored.layers.size() == LC::N_ROLE);
	if (restored.layers.size() != LC::N_ROLE) return;
	LC::Layer& l = restored.layers[LC::ACTIVATE];
	KT1_CHECK(l.time == start.time && l.posed);
	auto tick = [&](bool on, bool spin = false, bool turn = false, bool resumed = false) {
		return R::Step(l, END, dt, on, spin, turn, resumed);
	};
	KT1_CHECK(tick(false) == Action::Pose && l.time < start.time);
	KT1_CHECK(tick(true) == Action::Pose && l.time == start.time);
	const int steps = static_cast<int>(std::lround(END * rate));
	for (int i = rate; i < steps; ++i) KT1_CHECK(tick(true) == Action::Pose);
	KT1_CHECK(l.time == END && tick(true) == Action::Sweep);
	KT1_CHECK(tick(false, true) == Action::Home && tick(false, false, true) == Action::Wait && l.time == END);
	KT1_CHECK(tick(true, false, true) == Action::Sweep);
	KT1_CHECK(tick(false, true) == Action::Home);
	for (int i = 0; i < steps; ++i) KT1_CHECK(tick(false) == Action::Pose);
	KT1_CHECK(l.time == 0);
	KT1_CHECK(tick(true, false, false, true) == Action::Pose && l.time == END);
	l.from = {12.0f};   // a quick cancel left some of the old pose
	KT1_CHECK(tick(true) == Action::Pose);
	l.age = UnitAnim::ClipPlayer::BLEND_S;
	KT1_CHECK(tick(true) == Action::Sweep);
}

KT1_CASE("ANM-SCRIPT-SAVE-OLD", "records of versions 5 to 14 read to their end; what one lacks starts as in a new unit") {
	for (const uint32_t version : {5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u}) {   // DESIGN: 5 is the 1226 and 1227 releases'; 6 only a trial's; 7 the 1228 release's; 8 and 9 only trials'
		Writer w;                                    // the fields each version wrote, by hand
		if (version >= 6) { w.F32(0.75f); w.F32(1.5f); }
		if (version >= 7) { w.I32(UnitAnim::ClipPlayer::BUILD_OPEN); w.F32(0.5f); w.Bool(true); }
		if (version >= 8) {
			w.Bool(true); w.I32(2); w.F32(4.0f); w.F32(5.0f);
			w.F32(0.1f); w.F32(0.2f); w.F32(0.3f); w.F32(0.4f); w.I32(77); w.Bool(true);
		}
		if (version >= 9) { w.F32(24.0f); w.F32(3.3f); w.F32(8.2f); }
		if (version >= 10) {
			const int roles = version >= 14 ? 15 : version >= 13 ? 13 : 11;   // DESIGN: the Fold and Unfold clips came with 13, CargoOpen and DeckLift with 14
			w.I32(roles);
			for (int k = 0; k < roles; ++k) { w.F32(0.5f * k); w.Bool(true); w.Bool(false); w.F32(0.1f); w.I32(1); w.F32(6.0f); }
			w.I32(41); w.Bool(true); w.Bool(false); w.I32(1); w.I32(2); w.Bool(true); w.Bool(true);
			if (version >= 13) { w.Bool(true); w.F32(0.3f); }
			if (version >= 14) w.Bool(true);
		}
		if (version >= 11) w.F32(-4.0f);
		if (version >= 12) { w.Bool(false); w.Bool(true); }
		if (version >= 14) { w.I32(2); w.F32(0.4f); w.F32(0.0f); w.F32(1.0f); w.F32(0.7f); }
		const std::string bytes = w.Bytes();
		Reader r(bytes);
		In in{r};
		UnitAnim::FoldArm::Track arm{0.25f, 2.0f};   // not what a new unit has: an old record must not leave it
		UnitAnim::ClipPlayer::Head clip;
		clip.role = UnitAnim::ClipPlayer::DEATH;
		clip.time = 3.0f;
		clip.posed = clip.held = true;
		clip.from = {1.0f};
		UnitAnim::AraCommander::Gait gait;
		gait.walkPhase = 9.0f;
		UnitAnim::DeathClip::Fall fall{1.0f, 1.0f, 1.0f, 1.0f};
		UnitAnim::LayerClips::State layers;
		layers.layers.resize(2);
		layers.leaving = 7;
		SubDive::HullDive hull{true, false};
		layers.deck = true;
		std::vector<UnitAnim::Hatches::Hatch> hatches(3);
		UnitScript::SaveTail::Walk(in, version, arm, clip, gait, fall, layers, hull, hatches);
		KT1_CHECK(layers.deck == (version >= 14));
		KT1_CHECK(hatches.size() == (version >= 14 ? 2u : 0u) && (version < 14 || (hatches[0].time == 0.4f && hatches[1].clear == 0.7f)));
		KT1_CHECK(!hull.following && hull.spent == (version >= 12));
		KT1_CHECK(r.Ok() && r.AtEnd());
		KT1_CHECK(arm.open == (version >= 6 ? 0.75f : 0.0f) && arm.phase == (version >= 6 ? 1.5f : 0.0f));
		KT1_CHECK(clip.role == (version >= 7 ? UnitAnim::ClipPlayer::BUILD_OPEN : UnitAnim::ClipPlayer::NONE));
		KT1_CHECK(clip.time == (version >= 7 ? 0.5f : 0.0f) && clip.posed == (version >= 7));
		KT1_CHECK(clip.held == (version >= 8) && clip.from.size() == (version >= 8 ? 2u : 0u));
		KT1_CHECK(gait.walkPhase == (version >= 8 ? 0.1f : 0.0f) && gait.lastHeading == (version >= 8 ? 77 : 0) && gait.haveHeading == (version >= 8));
		KT1_CHECK(fall.depth == (version >= 9 ? 24.0f : 0.0f) && fall.start == (version >= 9 ? 3.3f : 0.0f) && fall.seconds == (version >= 9 ? 8.2f : 0.0f));
		KT1_CHECK(fall.shift == (version >= 11 ? -4.0f : 0.0f));
		KT1_CHECK(layers.layers.size() == (version >= 10 ? size_t(UnitAnim::LayerClips::N_ROLE) : 0u) && layers.leaving == (version >= 10 ? 41 : -1));
		KT1_CHECK(version < 10 || (layers.layers[3].time == 1.5f && layers.layers[3].from.size() == 1 && layers.salvo && layers.hidden == 1 && layers.still == 2 && layers.bay && layers.aimed));
		KT1_CHECK(layers.folds == (version >= 13) && layers.foldWait == (version >= 13 ? 0.3f : 0.0f));
		KT1_CHECK(version < 10 || version > 12 || (layers.layers[11].time == 0.0f && layers.layers[11].posed && layers.layers[12].time == 0.0f && layers.layers[12].posed));
		KT1_CHECK(version < 13 || (layers.layers[11].time == 5.5f && layers.layers[12].time == 6.0f));
		Writer again;
		Out out{again};
		UnitScript::SaveTail::Walk(out, version, arm, clip, gait, fall, layers, hull, hatches);
		KT1_CHECK(again.Bytes() == bytes);
	}
}

namespace {
struct Store final : UnitScript::ShotWorld {
	bool rich = false;
	bool HasCharge() override { return false; }
	void Wind(float) override {}
	bool Ready() override { return rich; }
	bool Fire() override { return rich; }
	bool Pay(float) override { return rich; }
};
}

KT1_CASE("ANM-SCRIPT-SAVE-SHOT", "a refused shot waits its turn of the clock, and a pulsed beam its period, over a save as without one") {
	UnitScript::ShotDef d;
	d.cost = 100;
	d.clock = 2;     // seconds: the next asking is 60 frames after the refusal
	d.period = 4;
	d.pulse = 1;
	Store store;
	UnitScript::ShotState s;
	KT1_CHECK(UnitScript::Block(d, s, 7, 100, 30, store) && s.waitUntil == 160);
	store.rich = true;
	const auto saved = [&testCase](UnitScript::ShotState& from) {
		Writer w;
		Out out{w};
		UnitScript::SaveTail::Walk(out, from);
		const std::string bytes = w.Bytes();
		Reader r(bytes);
		In in{r};
		UnitScript::ShotState to;
		UnitScript::SaveTail::Walk(in, to);
		KT1_CHECK(r.Ok() && r.AtEnd() && bytes.size() == 41);   // SHOT_BYTES in UnitScriptSave.cpp
		return to;
	};
	UnitScript::ShotState t = saved(s);
	for (int f = 101; f <= 170; ++f) {      // refused until 160, then the beam burns
		KT1_CHECK_EQ(UnitScript::Block(d, t, 7, f, 30, store), f < 160);
		KT1_CHECK_EQ(UnitScript::Block(d, s, 7, f, 30, store), f < 160);
	}
	UnitScript::ShotState u = saved(t);     // in the pulse: it left at 160, is off from 190 and leaves again at 280
	KT1_CHECK(u.cycle == 160);
	for (int f = 171; f <= 300; ++f) {
		KT1_CHECK_EQ(UnitScript::Block(d, u, 7, f, 30, store), f >= 190 && f < 280);
		KT1_CHECK_EQ(UnitScript::Block(d, t, 7, f, 30, store), f >= 190 && f < 280);
	}
}
