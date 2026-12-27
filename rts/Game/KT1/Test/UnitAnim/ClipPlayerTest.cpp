/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases: the model's own clips for a job (Core/UnitAnim/ClipPlayer.h). The seconds are the original's: a clip's
// length over the rate its script plays it at (game repo tools/art/model3d/build_clips.json).

#include <cmath>
#include <string>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim::ClipPlayer;

Clip Make(float seconds) {
	Clip c;
	c.seconds = seconds;
	c.tracks.push_back({3, 0, true, {{0.0f, 0.0f}, {seconds, 90.0f}}});
	return c;
}
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

struct Out {
	KT1::Core::Registry::Writer& w;
	void I(int32_t v) { w.I32(v); }
	void F(float v) { w.F32(v); }
	void B(bool v) { w.Bool(v); }
};
struct In {
	KT1::Core::Registry::Reader& r;
	void I(int32_t& v) { v = r.I32(); }
	void F(float& v) { v = r.F32(); }
	void B(bool& v) { v = r.Bool(); }
};
} // namespace

KT1_RATE_CASE("ANM-CLIP-OPEN-TIME", "a fold-out clip takes its seconds in play, forward and back, to the nearest step, and holds both ends") {
	const float fps = testCase.StepsPerSecond();
	// PARITY: UAL0105/0208/0309 1.667 s at rate 1; UEL0105 1.667 s and UEL0208/0309 2.0 s at rate 5; UEL0401 14.367 s at rate 5
	for (const float seconds : {1.667f, 0.333f, 0.4f, 2.873f}) {
		const Clip clip = Make(seconds);
		const float step = Pace(clip, 0.0f) / fps;
		Head h;
		Start(h, BUILD_OPEN);
		int steps = 0;
		for (; !AtEnd(h, clip) && steps < 1000; ++steps) StepOnce(h, clip, step, true);
		KT1_CHECK_EQ(steps, static_cast<int>(std::lround(seconds * fps)));
		StepOnce(h, clip, step, true);
		KT1_CHECK(h.time == seconds);
		for (steps = 0; h.time > 0 && steps < 1000; ++steps) StepOnce(h, clip, step, false);
		KT1_CHECK_EQ(steps, static_cast<int>(std::lround(seconds * fps)));
		StepOnce(h, clip, step, false);
		KT1_CHECK(h.time == 0.0f);
	}
}

KT1_CASE("ANM-CLIP-SAME-TURN", "a pose held in the other set of angles for the same turn is no jump: the death ashore takes over from the standing legs") {
	Clip clip;
	clip.seconds = 3.0f;
	const float first[] = {-97.377f, 36.91f, -32.693f}, held[] = {-82.624f, -143.09f, 147.307f};   // T2-NAV-DEST-X ankle5: DeathLand's first key, Transform's last
	for (int axis = 0; axis < 3; ++axis) clip.tracks.push_back({7, axis, true, {{0.0f, first[axis]}, {3.0f, first[axis]}}});
	Head h;
	StartFrom(h, DEATH_LAND, clip, {held[0], held[1], held[2]});
	for (int axis = 0; axis < 3; ++axis) KT1_CHECK(std::fabs(h.from[axis]) < 0.01f && std::fabs(Shown(h, clip, axis, 0.0f) - first[axis]) < 0.01f);
	StartFrom(h, DEATH_LAND, clip, {-90.0f, 40.0f, -30.0f});   // near already: its own angles stand
	KT1_CHECK(Near(h.from[0], 7.377f) && Near(h.from[1], 3.09f));
}

KT1_CASE("ANM-CLIP-OPEN-REVERSE", "work that ends halfway folds from where the clip is, and new work unfolds from there again") {
	const Clip clip = Make(1.0f);
	constexpr float STEP = 1.0f / 30;
	Head h;
	Start(h, BUILD_OPEN);
	for (int i = 0; i < 15; ++i) StepOnce(h, clip, STEP, true);
	KT1_CHECK(Near(h.time, 0.5f));
	for (int i = 0; i < 6; ++i) StepOnce(h, clip, STEP, false);
	KT1_CHECK(Near(h.time, 0.3f));
	StepOnce(h, clip, STEP, true);
	KT1_CHECK(Near(h.time, 0.3f + STEP));
}

KT1_RATE_CASE("ANM-CLIP-LOOP", "a factory's loop lasts its seconds a round, stands still while it does not run and goes on from there") {
	const float fps = testCase.StepsPerSecond();
	// PARITY: URB0101 1.5 s at rate 1; URB0203 1.5 s and URB0103 3.333 s at rate 0.5
	for (const float seconds : {1.5f, 3.0f, 6.667f}) {
		const Clip clip = Make(seconds);
		const float step = Pace(clip, 0.0f) / fps;
		Head h;
		Start(h, BUILD_LOOP);
		int rounds = 0;
		constexpr int ROUNDS = 20;
		const int steps = static_cast<int>(std::ceil(seconds * fps * ROUNDS)) + 1;
		for (int i = 0; i < steps; ++i) {
			const float before = h.time;
			StepLoop(h, clip, step, true);
			if (h.time < before) ++rounds;
			KT1_CHECK(h.time >= 0.0f && h.time < seconds);
		}
		KT1_CHECK_EQ(rounds, ROUNDS);
		for (int i = 0; i < 7; ++i) StepLoop(h, clip, step, true);
		const float stopped = h.time;
		for (int i = 0; i < 50; ++i) StepLoop(h, clip, step, false);
		KT1_CHECK(h.time == stopped);
		StepLoop(h, clip, step, true);
		KT1_CHECK(Near(h.time, stopped + step));
	}
}

KT1_RATE_CASE("ANM-CLIP-BERTH", "idle naval arms park at the nearest loop end and new work resumes from the current pose") {
	const float fps = testCase.StepsPerSecond();
	const float dt = 1.0f / fps;
	for (const float seconds : {3.0f, 3.2f, 3.6f, 6.667f}) {
		const Clip clip = Make(seconds);
		for (const float fraction : {0.25f, 0.5f, 0.75f}) {
			Head h;
			Start(h, BUILD_LOOP);
			h.time = seconds * fraction;
			const float stopped = h.time;
			StepLoop(h, clip, dt, false);
			KT1_CHECK(h.time == stopped);
			h.held = true;
			ParkLoop(h, clip, dt, dt);
			KT1_CHECK(h.time == stopped);
			h.held = false;
			ParkLoop(h, clip, dt, dt);
			KT1_CHECK(fraction < 0.5f ? h.time < stopped : h.time > stopped);
			const float resume = h.time;
			StepLoop(h, clip, dt, true);
			KT1_CHECK(Near(h.time, resume + dt));
			for (int i = 0; i < static_cast<int>(std::ceil(1.5f * fps)); ++i)
				ParkLoop(h, clip, dt, dt);
			KT1_CHECK(h.time == 0.0f);
			ParkLoop(h, clip, dt, dt);
			KT1_CHECK(h.time == 0.0f);
			StepLoop(h, clip, dt, true);
			KT1_CHECK(Near(h.time, dt));
		}
	}
}

KT1_CASE("ANM-CLIP-PACE", "a play length in the unit's data stretches the clip; none plays it as authored") {
	const Clip clip = Make(4.0f);
	KT1_CHECK(Pace(clip, 0.0f) == 1.0f);
	KT1_CHECK(Pace(clip, 2.0f) == 2.0f);
	Head h;
	Start(h, BUILD_OPEN);
	int steps = 0;
	for (; !AtEnd(h, clip) && steps < 1000; ++steps) StepOnce(h, clip, Pace(clip, 2.0f) / 30, true);
	KT1_CHECK_EQ(steps, 60);
}

KT1_CASE("ANM-CLIP-PROGRESS", "a clip that follows a build stands at the fraction complete, inside its ends") {
	const Clip clip = Make(1.0f);
	Head h;
	Start(h, BUILD_PROGRESS);
	for (const float share : {0.0f, 0.25f, 0.5f, 1.0f}) {
		Follow(h, clip, share);
		KT1_CHECK(Near(KT1::Core::UnitAnim::AraCommander::Sample(clip.tracks[0].keys, h.time), 90.0f * share));
	}
	Follow(h, clip, 1.2f);
	KT1_CHECK(h.time == 1.0f);
	Follow(h, clip, -0.1f);
	KT1_CHECK(h.time == 0.0f);
}

KT1_CASE("ANM-CLIP-PICK", "the role that has the pieces: its own build first, then the work clip; a set without clips has none") {
	Set set;
	KT1_CHECK(!set.Any() && set.Pick(true) == NONE && set.Pick(false) == NONE && !set.Has(NONE));
	set.clips[BUILD_PROGRESS] = Make(1.0f);
	KT1_CHECK(set.Any() && set.Pick(true) == BUILD_PROGRESS && set.Pick(false) == NONE);
	set.clips[BUILD_LOOP] = Make(1.5f);
	KT1_CHECK(set.Pick(true) == BUILD_PROGRESS && set.Pick(false) == BUILD_LOOP);
	set.clips[BUILD_PROGRESS] = {};
	KT1_CHECK(set.Pick(true) == BUILD_LOOP);
	KT1_CHECK(set.Owns(3) && !set.Owns(4) && !set.Owns(-1));
	KT1_CHECK(Find(set.clips[BUILD_LOOP], 3, 0, true) != nullptr);
	KT1_CHECK(Find(set.clips[BUILD_LOOP], 3, 1, true) == nullptr && Find(set.clips[BUILD_LOOP], 3, 0, false) == nullptr);
	Set death;   // the death rule starts it: a living unit never picks it
	death.clips[DEATH] = Make(2.0f);
	KT1_CHECK(death.Has(DEATH) && death.Pick(false) == NONE && death.Pick(true) == NONE);
	KT1_CHECK(!death.Owns(3));   // and its pieces keep the living unit's motion
}

KT1_CASE("ANM-CLIP-TRACKS", "one piece may turn about several axes and move, each by a track of its own") {
	Clip clip = Make(1.0f);
	clip.tracks.push_back({3, 1, true, {{0.0f, 0.0f}, {1.0f, -20.0f}}});
	clip.tracks.push_back({3, 0, false, {{0.0f, 0.0f}, {1.0f, 5.0f}}});
	const Track *pitch = Find(clip, 3, 0, true), *yaw = Find(clip, 3, 1, true), *move = Find(clip, 3, 0, false);
	KT1_CHECK(pitch != nullptr && yaw != nullptr && move != nullptr && Find(clip, 3, 2, true) == nullptr);
	using KT1::Core::UnitAnim::AraCommander::Sample;
	KT1_CHECK(Near(Sample(pitch->keys, 0.5f), 45.0f) && Near(Sample(yaw->keys, 0.5f), -10.0f) && Near(Sample(move->keys, 0.5f), 2.5f));
}

KT1_RATE_CASE("ANM-CLIP-UNPACK", "an unpack clip follows the weapon a frame at a time: packed first, ready within one longer step of it, back the same way") {
	const float fps = testCase.StepsPerSecond();
	Set set;
	set.clips[UNPACK] = Make(2.0f);
	KT1_CHECK(set.Pick(false) == UNPACK && set.Pick(true) == UNPACK && set.Owns(3) && !set.Owns(4));
	set.clips[BUILD_OPEN] = Make(1.0f);
	KT1_CHECK(set.Pick(false) == BUILD_OPEN);
	const Clip& clip = set.clips[UNPACK];
	constexpr int TICK = 3;
	// PARITY: UEL0304 2 s as authored; URL0304 1.875 s, the clip a little faster; XRL0403 6.667 s, slower
	for (const float unpackS : {2.0f, 1.875f, 6.667f}) {
		const float step = clip.seconds / (unpackS * fps);
		Head h;
		Start(h, UNPACK);
		Approach(h, clip, 0.0f, step);
		KT1_CHECK(h.time == 0.0f);
		for (const bool want : {true, false}) {
			float deploy = want ? 0.0f : 1.0f, before = h.time;
			int done = -1, shown = -1;
			for (int f = 0; f < 1000 && shown < 0; ++f) {
				if (f % TICK == 0) deploy = std::clamp(deploy + (want ? 1.0f : -1.0f) * TICK / (fps * unpackS), 0.0f, 1.0f);
				Approach(h, clip, deploy, step);
				KT1_CHECK(std::fabs(h.time - before) <= step + 1e-5f);
				before = h.time;
				if (done < 0 && deploy == (want ? 1.0f : 0.0f)) done = f;
				if (h.time == (want ? clip.seconds : 0.0f)) shown = f;
			}
			KT1_CHECK(done >= 0 && shown >= done && shown - done <= TICK);
		}
	}
}

KT1_CASE("ANM-CLIP-HOLD", "a clip played once keeps its last pose, and one that is stopped early keeps the pose it had") {
	const Clip clip = Make(1.0f);
	constexpr float STEP = 1.0f / 30;
	Head h;
	Start(h, DEATH);
	for (int i = 0; i < 90; ++i) StepOnce(h, clip, STEP, true);
	KT1_CHECK(h.time == 1.0f);
	Start(h, DEATH);
	for (int i = 0; i < 12; ++i) StepOnce(h, clip, STEP, true);
	const float stopped = h.time;
	Hold(h);
	for (int i = 0; i < 90; ++i) StepOnce(h, clip, STEP, true);
	KT1_CHECK(h.time == stopped);
	Start(h, DEATH);   // a new start is not held
	StepOnce(h, clip, STEP, true);
	KT1_CHECK(h.time > 0.0f);
}

KT1_CASE("ANM-CLIP-BLEND", "a clip that takes over starts at the pose it finds: that pose fades, a turn about the upright axis stays") {
	Clip clip = Make(2.0f);   // piece 3 pitches to 90 degrees
	clip.tracks.push_back({4, 1, false, {{0.0f, 0.0f}, {2.0f, -10.0f}}});
	clip.tracks.push_back({5, 1, true, {{0.0f, 0.0f}, {2.0f, 40.0f}}});
	Head h;
	StartFrom(h, DEATH, clip, {350.0f, 6.0f, 120.0f});
	KT1_CHECK(Near(Shown(h, clip, 0, 0.0f), -10.0f));   // 350 degrees is 10 back, not a whole turn away
	KT1_CHECK(Near(Shown(h, clip, 1, 0.0f), 6.0f) && Near(Shown(h, clip, 2, 0.0f), 120.0f));
	KT1_CHECK(Near(Shown(h, clip, 0, BLEND_S / 2), 90.0f * BLEND_S / 4 - 5.0f));
	KT1_CHECK(Near(Shown(h, clip, 0, BLEND_S), 90.0f * BLEND_S / 2));
	KT1_CHECK(Near(Shown(h, clip, 0, 9.0f), 90.0f) && Near(Shown(h, clip, 1, 9.0f), -10.0f));   // the clip's own end, held
	KT1_CHECK(Near(Shown(h, clip, 2, 2.0f), 160.0f));   // a turret aimed to the side falls that way
	Start(h, BUILD_OPEN);
	KT1_CHECK(Near(Shown(h, clip, 0, 0.0f), 0.0f));   // a clip that is not a takeover shows its own keys from the start
}

KT1_CASE("ANM-CLIP-SAVE", "a saved clip goes on as one that was never saved") {
	const Clip clip = Make(1.667f);
	constexpr float STEP = 1.0f / 30;
	Head live;
	Start(live, BUILD_OPEN);
	for (int i = 0; i < 11; ++i) StepOnce(live, clip, STEP, true);
	live.posed = true;
	live.from = {1.5f, -2.0f};
	KT1::Core::Registry::Writer w;
	Out out{w};
	Walk(out, live);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	In in{r};
	Head loaded;
	Walk(in, loaded);
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(loaded.role == BUILD_OPEN && loaded.posed && loaded.time == live.time && !loaded.held && loaded.from == live.from);
	for (int i = 0; i < 100; ++i) {
		StepOnce(live, clip, STEP, i < 60);
		StepOnce(loaded, clip, STEP, i < 60);
		KT1_CHECK(live.time == loaded.time);
	}
}
