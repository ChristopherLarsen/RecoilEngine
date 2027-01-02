/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases: the model's clips that run beside its main one (Core/UnitAnim/LayerClips.h). The seconds are the clips'
// own (KardashevUnits pipeline/clips/small_clips.tsv and tables/).

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/Hatches.h"
#include "Game/KT1/Core/UnitAnim/LayerClips.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim::LayerClips;

Clip Make(float seconds, float from, float to) {
	Clip c;
	c.seconds = seconds;
	c.tracks.push_back({3, 0, true, {{0.0f, from}, {seconds, to}}});
	return c;
}
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
} // namespace

KT1_RATE_CASE("ANM-LAYER-TIME", "a clip lasts its own seconds once built, forward and back with a shield, and a pump stands still while off") {
	const float fps = testCase.StepsPerSecond(), step = 1.0f / fps;
	for (const float seconds : {2.0f, 1.667f, 2.4f}) {   // T2-AA-Y, T3-SABM-X, T3-AA-Y
		float t = 0;
		for (int k = 0; k < 10; ++k) t = Next(Drive::ONCE, t, seconds, step, false);
		KT1_CHECK(t == 0.0f);   // under construction
		int steps = 0;
		for (; t < seconds && steps < 1000; ++steps) t = Next(Drive::ONCE, t, seconds, step, true);
		KT1_CHECK_EQ(steps, static_cast<int>(std::lround(seconds * fps)));
		KT1_CHECK(Next(Drive::ONCE, t, seconds, step, false) == seconds);
	}
	float t = 1.5f;   // T2-SHIELD-Z, its shield goes down
	int steps = 0;
	for (; t > 0 && steps < 1000; ++steps) t = Next(Drive::HELD, t, 1.5f, step, false);
	KT1_CHECK_EQ(steps, static_cast<int>(std::lround(1.5f * fps)));
	t = Next(Drive::LOOP, 1.99f, 2.0f, 0.02f, true);   // T1-MEX-Y
	KT1_CHECK(Near(t, 0.01f) && Next(Drive::LOOP, t, 2.0f, step, false) == t);
}

KT1_CASE("ANM-LAYER-REST", "a clip that ends at rest is told from one that ends in another pose") {
	KT1_CHECK(EndsAtRest(Make(4.0f, 30.0f, 0.0f)));    // T4-LAND-MEGA-B-X rises
	KT1_CHECK(!EndsAtRest(Make(1.5f, 0.0f, 90.0f)));   // T2-SHIELD-Z lifts its cap
}

KT1_CASE("ANM-LAYER-UPGRADE", "an upgrade's clip stands at the new unit's fraction, waits while that waits, and runs back when it is cancelled") {
	constexpr float STEP = 1.0f / 30;
	KT1_CHECK(Near(UpgradeTime(0.0f, 10.0f, STEP, true, 0.37f), 3.7f));
	KT1_CHECK(Near(UpgradeTime(3.7f, 10.0f, STEP, true, 0.37f), 3.7f));
	KT1_CHECK(UpgradeTime(9.9f, 10.0f, STEP, true, 1.2f) == 10.0f);
	float t = 10.0f;
	int steps = 0;
	for (; t > 0 && steps < 1000; ++steps) t = UpgradeTime(t, 10.0f, STEP, false, 0.9f);
	KT1_CHECK(t == 0.0f && std::abs(steps - 60) <= 1);   // DESIGN: UPGRADE_BACK_S at 30 a second
}

KT1_CASE("ANM-LAYER-BUILT", "a clip of the build stands at its first pose until four fifths, then goes with the cube of what is left, and is done with the unit") {
	KT1_CHECK(BuiltTime(0.0f, 3.0f) == 0.0f && BuiltTime(0.8f, 3.0f) == 0.0f);   // T4-LAND-MEGA-Y
	KT1_CHECK(Near(BuiltTime(0.9f, 3.0f), 0.375f) && Near(BuiltTime(1.0f, 3.0f), 3.0f));
}

KT1_CASE("ANM-LAYER-SURFACE", "a finished hull opens from its first pose, folds from the start of a dive, stays shut down there, and opens again once it is up") {
	constexpr float STEP = 1.0f / 30;
	float t = 0;   // T4-NAV-MEGA-Y leaves the yard
	for (int k = 0; k < 125; ++k) t = SurfaceTime(t, 4.0f, STEP, false);
	KT1_CHECK(t == 4.0f);
	for (int k = 0; k < 30; ++k) t = SurfaceTime(t, 4.0f, STEP, true);
	KT1_CHECK(Near(t, 3.0f));
	for (int k = 0; k < 600; ++k) {   // the rest of its way down, the time down there and the way up
		t = SurfaceTime(t, 4.0f, STEP, true);
		KT1_CHECK(k < 92 || t == 0.0f);
	}
	KT1_CHECK(SurfaceTime(t, 4.0f, STEP, false) > 0.0f);
}

KT1_CASE("ANM-LAYER-GEAR", "landing plays Land, an aborted landing plays it back, and a landed transport goes up with TakeOff") {
	constexpr float STEP = 1.0f / 30;
	Gear g;
	for (int k = 0; k < 15; ++k) g = GearStep(g, 1.5f, 1.467f, STEP, true);
	KT1_CHECK(Near(g.land, 0.5f) && !g.rising);
	for (int k = 0; k < 5; ++k) g = GearStep(g, 1.5f, 1.467f, STEP, false);
	KT1_CHECK(!g.rising && g.land < 0.34f);
	for (int k = 0; k < 60; ++k) g = GearStep(g, 1.5f, 1.467f, STEP, true);
	KT1_CHECK(g.land == 1.5f);
	g = GearStep(g, 1.5f, 1.467f, STEP, false);
	KT1_CHECK(g.rising && g.takeOff > 0);
	g.takeOff = 1.467f / 2;
	const Gear back = GearStep(g, 1.5f, 1.467f, STEP, true);   // down again half way up: on from the same height
	KT1_CHECK(!back.rising && Near(back.land, 0.75f + STEP) && back.takeOff == 0.0f);
	for (int k = 0; k < 60; ++k) g = GearStep(g, 1.5f, 1.467f, STEP, false);
	KT1_CHECK(!g.rising && g.land == 0.0f && g.takeOff == 0.0f);
	Gear one{3.0f, 0.0f, false};   // T1-AIR-TRANS-A has Land alone: the take-off is it backward
	for (int k = 0; k < 90; ++k) one = GearStep(one, 3.0f, 0.0f, STEP, false);
	KT1_CHECK(one.land == 0.0f && !one.rising);
}

KT1_RATE_CASE("ANM-LAYER-FOLD", "cargo folds half a second after it is picked up, stays folded, and unfolds half a second after it is down") {
	const float fps = testCase.StepsPerSecond(), step = 1.0f / fps;
	constexpr float FOLD_S = 0.8f, UNFOLD_S = 0.667f;   // T3-LAND-AA-X
	const int wait = static_cast<int>(std::lround(FOLD_WAIT_S * fps));
	struct Cargo { bool folds = false; float wait = 0; Gear g; };
	const auto play = [&](Cargo& c, float unfoldS, bool carried) {
		c.folds = FoldTurns(c.folds, c.wait, step, carried);
		c.g = CargoStep(c.g, FOLD_S, unfoldS, step, c.folds);
	};
	const auto steps = [](float seconds, float rate) { return static_cast<int>(std::lround(seconds * rate)); };
	for (const float unfoldS : {UNFOLD_S, 0.0f}) {   // 0: SRL0310 and DEL0204 have no clip of their own for the way back
		Cargo c;
		for (int k = 0; k < 10; ++k) play(c, unfoldS, false);
		KT1_CHECK(!c.folds && c.g.land == 0.0f && c.g.takeOff == 0.0f);
		for (int k = 0; k < wait - 1; ++k) play(c, unfoldS, true);
		KT1_CHECK(!c.folds && c.g.land == 0.0f);
		int n = 0;
		for (; c.g.land < FOLD_S && n < 1000; ++n) play(c, unfoldS, true);
		KT1_CHECK_EQ(n, steps(FOLD_S, fps));
		for (int k = 0; k < 300; ++k) play(c, unfoldS, true);
		KT1_CHECK(c.g.land == FOLD_S && !c.g.rising);   // for as long as it is carried
		for (int k = 0; k < wait - 1; ++k) play(c, unfoldS, false);
		KT1_CHECK(c.g.land == FOLD_S && !c.g.rising);
		play(c, unfoldS, false);
		KT1_CHECK(c.g.rising == (unfoldS > 0));
		for (n = 1; (c.g.land > 0 || c.g.takeOff > 0) && n < 1000; ++n) play(c, unfoldS, false);
		KT1_CHECK_EQ(n, unfoldS > 0 ? steps(unfoldS, fps) : 1);   // no clip for the way back: open at once
	}
	Cargo brief;   // down again within the wait: it never folds, and the next wait is a whole one
	for (int k = 0; k < wait - 1; ++k) play(brief, UNFOLD_S, true);
	play(brief, UNFOLD_S, false);
	for (int k = 0; k < wait - 1; ++k) play(brief, UNFOLD_S, true);
	KT1_CHECK(!brief.folds && brief.g.land == 0.0f);
}

KT1_CASE("ANM-LAYER-CARRIED", "two missiles stand for a salvo of six: the first is gone after three shots, the second after the last") {
	const int32_t want[] = {0, 0, 0, 1, 1, 1, 3};   // T3-AIR-TORP-Y; PARITY: XAA0306, a salvo of 6 from one muzzle
	for (int gone = 0; gone <= 6; ++gone) KT1_CHECK_EQ(Fired(gone, 6, 2), want[gone]);
	KT1_CHECK_EQ(Fired(1, 1, 0), 0);
}

KT1_CASE("ANM-LAYER-FADE", "a clip fades in from the pose it finds, the short way round; one a unit is born with starts in its own pose") {
	const Clip clip = Make(2.0f, 10.0f, 10.0f);
	Layer born;
	Take(born, clip, {});
	KT1_CHECK(born.live && !Fading(born) && Shown(born, clip, 0) == 10.0f);
	Layer l;
	l.posed = true;
	Take(l, clip, {350.0f});
	KT1_CHECK(Fading(l) && Near(Shown(l, clip, 0), 0.0f));
	l.age = 0.15f;
	KT1_CHECK(Near(Shown(l, clip, 0), 5.0f));
	l.age = 0.3f;
	KT1_CHECK(!Fading(l) && Near(Shown(l, clip, 0), 10.0f));
}

KT1_CASE("ANM-LAYER-LEGS", "a walking ship's legs are folded afloat, on their way for the clip's length, and stand at its end") {
	KT1_CHECK(LegsOf(0.0f, 4.0f) == Legs::FOLDED && LegsOf(2.0f, 4.0f) == Legs::MOVING && LegsOf(4.0f, 4.0f) == Legs::STANDING);
	KT1_CHECK(std::string(NAMES[TRANSFORM]) == "Transform");
}

KT1_CASE("ANM-LAYER-OWNS", "the generic motion leaves the pieces of a door, pump or gear clip alone, and has a gun that rose once") {
	Set set;
	set.clips[LAND] = Make(3.0f, 0.0f, 90.0f);
	KT1_CHECK(!set.Any() && !set.Owns(3));
	set.drives[LAND] = Drive::OWN;
	KT1_CHECK(set.Any() && set.Owns(3) && !set.Owns(4) && !set.Owns(-1) && set.Moves(LAND, 3));
	set.drives[LAND] = Drive::NONE;
	set.clips[RELOAD] = set.clips[LAND];
	set.drives[RELOAD] = Drive::OWN;
	KT1_CHECK(!set.Owns(3));
}

KT1_CASE("ANM-HATCH-READ", "the descriptor names the hatch over each tube of a weapon; two tubes may share one, and a name the clip does not move is no hatch") {
	namespace HA = KT1::Core::UnitAnim::Hatches;
	const std::map<std::string, int> model = {{"door_a", 3}, {"door_b", 4}, {"hull", 1}};
	const auto piece = [&](const std::string& n) { const auto at = model.find(n); return at != model.end() ? at->second : -1; };
	HA::Rig rig;
	rig.clip = Make(1.0f, 0.0f, 90.0f);
	rig.clip.tracks.push_back({4, 0, true, {{0.0f, 0.0f}, {1.0f, 90.0f}}});
	HA::Read(rig, "1:door_b:door_a:door_b:hull:gone,3:door_a,4:door_a,0:door_a", 3, piece);
	KT1_CHECK(rig.Active() && rig.doors == std::vector<int>({4, 3}) && rig.tubes[0] == std::vector<int>({0, 1, 0, -1, -1}));
	KT1_CHECK(rig.Over(0, 1) == 1 && rig.Over(0, 5) == 0 && rig.Over(0, 3) == -1 && rig.Over(2, 9) == 1);
	KT1_CHECK(rig.Over(1, 0) == -1 && rig.Over(3, 0) == -1 && rig.Over(-1, 0) == -1);
}

KT1_RATE_CASE("ANM-HATCH-TIME", "a hatch is open when its shot is due, stays a second for it to clear, and shuts; a shot that nothing announced finds it open") {
	namespace HA = KT1::Core::UnitAnim::Hatches;
	const int rate = testCase.StepsPerSecond();
	const float step = 1.0f / rate;
	HA::Hatch h;
	KT1_CHECK(!HA::Step(h, 1.0f, step, false) && h.time == 0);
	for (int i = 0; i < rate; ++i) KT1_CHECK(HA::Step(h, 1.0f, step, true));
	KT1_CHECK(h.time == 1.0f && !HA::Step(h, 1.0f, step, true));
	KT1_CHECK(!HA::Left(h, 1.0f));   // it stood open: nothing to move
	for (int i = 0; i < rate - 1; ++i) KT1_CHECK(!HA::Step(h, 1.0f, step, false) && h.time == 1.0f);
	for (int i = 0; i < rate + 2; ++i) HA::Step(h, 1.0f, step, false);
	KT1_CHECK(h.time == 0 && h.clear == 0);
	KT1_CHECK(HA::Left(h, 1.0f) && h.time == 1.0f);   // shut, and open in the step of the shot
	for (int i = 0; i < rate - 1; ++i) KT1_CHECK(!HA::Step(h, 1.0f, step, false) && h.time == 1.0f);
	for (int i = 0; i < rate + 2; ++i) HA::Step(h, 1.0f, step, false);
	KT1_CHECK(h.time == 0 && h.clear == 0);
}

KT1_CASE("ANM-LAYER-CARGO-DECK", "the cargo and deck clips have their names, and the generic door leaves their pieces alone") {
	Set set;
	for (const int role : {CARGO, DECK}) {
		set.clips[role] = Make(1.2f, 0.0f, 46.0f);
		KT1_CHECK(!set.Owns(3));
		set.drives[role] = Drive::HELD;
		KT1_CHECK(set.Owns(3));
		set.drives[role] = Drive::NONE;
	}
	KT1_CHECK(std::string(NAMES[CARGO]) == "CargoOpen" && std::string(NAMES[DECK]) == "DeckLift");
}
