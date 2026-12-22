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
	KT1_CHECK(!death.Owns(3));   // so its walk, aim and work go on
}

KT1_CASE("ANM-CLIP-SAVE", "a saved clip goes on as one that was never saved") {
	const Clip clip = Make(1.667f);
	constexpr float STEP = 1.0f / 30;
	Head live;
	Start(live, BUILD_OPEN);
	for (int i = 0; i < 11; ++i) StepOnce(live, clip, STEP, true);
	live.posed = true;
	KT1::Core::Registry::Writer w;
	Out out{w};
	Walk(out, live);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	In in{r};
	Head loaded;
	Walk(in, loaded);
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(loaded.role == BUILD_OPEN && loaded.posed && loaded.time == live.time);
	for (int i = 0; i < 100; ++i) {
		StepOnce(live, clip, STEP, i < 60);
		StepOnce(loaded, clip, STEP, i < 60);
		KT1_CHECK(live.time == loaded.time);
	}
}
