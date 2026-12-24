/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases: a model's own death clip (Core/UnitAnim/DeathClip.h).

#include <cmath>
#include <string>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitAnim/DeathClip.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim::ClipPlayer;
namespace DC = KT1::Core::UnitAnim::DeathClip;
namespace WT = KT1::Core::Wrecks::Timing;

constexpr int PX = 0;
Track Make(int axis, bool turn, float seconds, float to) { return {3, axis, turn, {{0.0f, 0.0f}, {seconds, to}}}; }
Set Both() {
	Set s;
	for (const Role role : {DEATH, DEATH_LAND}) {
		s.clips[role].seconds = 2.0f;
		s.clips[role].tracks.push_back(Make(PX, true, 2.0f, 90.0f));
	}
	return s;
}
bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

struct Out {
	KT1::Core::Registry::Writer& w;
	void F(float v) { w.F32(v); }
};
struct In {
	KT1::Core::Registry::Reader& r;
	void F(float& v) { v = r.F32(); }
};
} // namespace

KT1_CASE("ANM-DEATHCLIP-PICK", "which deaths play a clip: built more than half, not in flight, a naval unit's own only while it sinks") {
	const Set set = Both();
	DC::Facts f;
	KT1_CHECK_EQ(static_cast<int>(DC::Pick(set, f)), static_cast<int>(DEATH));
	f.built = 0.5f;                       // PARITY: Unit.lua OnKilled, more than half
	KT1_CHECK_EQ(static_cast<int>(DC::Pick(set, f)), static_cast<int>(NONE));
	f.built = 0.51f;
	KT1_CHECK_EQ(static_cast<int>(DC::Pick(set, f)), static_cast<int>(DEATH));
	f.minBuilt = 0.99f;                   // PARITY: URL0402 and XRL0403
	KT1_CHECK(DC::Pick(set, f) == NONE && !DC::Whole(f));
	f.built = 1.0f;
	KT1_CHECK(DC::Pick(set, f) == DEATH);
	f.minBuilt = 1.0f;
	KT1_CHECK(DC::Whole(f));              // a finished unit is whole whatever the share
	f.airborne = true;                    // PARITY: AirUnit.lua OnKilled
	KT1_CHECK(DC::Pick(set, f) == NONE);
	f = {};
	f.overWater = true;                   // a walker on the sea floor falls as on land
	KT1_CHECK(DC::Pick(set, f) == DEATH);
	f.sinks = true;                       // PARITY: Unit.lua:1725, ShallSink() or not NAVAL: a hover plays it while it sinks
	KT1_CHECK(DC::Pick(set, f) == DEATH);
	f.naval = true;                       // PARITY: Unit.lua PlayAnimationThread
	KT1_CHECK(DC::Pick(set, f) == DEATH);
	f = {};
	f.naval = true;
	KT1_CHECK(DC::Pick(set, f) == DEATH_LAND);
	Set sea = Both();
	sea.clips[DEATH_LAND] = {};
	KT1_CHECK(DC::Pick(sea, f) == NONE && DC::Pick(Set{}, {}) == NONE);
}

KT1_CASE("ANM-DEATHCLIP-VARIANT", "the death drawn has its own clip; a model without it dies by its first, and ashore a ship keeps its land clip") {
	Set set = Both();
	set.clips[DEATH2] = set.clips[DEATH];
	for (const Role role : {DEATH3, DEATH4, DEATH5}) set.clips[role] = set.clips[DEATH];
	KT1_CHECK(std::string(NAMES[DEATH2]) == "Death2" && std::string(NAMES[DEATH3]) == "Death3");
	KT1_CHECK(std::string(NAMES[DEATH4]) == "Death4" && std::string(NAMES[DEATH5]) == "Death5");
	KT1_CHECK(DEATH == 3 && DEATH_LAND == 4 && UNPACK == 5 && DEATH2 == 6 && DEATH3 == 7 && DEATH4 == 8 && DEATH5 == 9);   // saved numbers: the new ones come after
	DC::Facts f;
	const Role wanted[] = {DEATH, DEATH2, DEATH3, DEATH4, DEATH5};
	for (int clip = 1; clip <= 5; ++clip) {
		f.clip = clip;
		KT1_CHECK(DC::Pick(set, f) == wanted[clip - 1] && DC::Is(wanted[clip - 1]));
	}
	KT1_CHECK(DC::Is(DEATH_LAND) && !DC::Is(UNPACK) && !DC::Is(NONE));
	KT1_CHECK(set.Pick(false) == NONE && !set.Owns(3));        // a living unit plays none of them
	f.naval = true;
	KT1_CHECK(DC::Pick(set, f) == DEATH_LAND);
	f = {};
	f.clip = 2;
	f.built = 0.4f;
	KT1_CHECK(DC::Pick(set, f) == NONE);
	KT1_CHECK(DC::Pick(Both(), DC::Facts{.clip = 3}) == DEATH);
	KT1_CHECK(DC::Pick(Both(), DC::Facts{.clip = 5}) == DEATH);
	KT1_CHECK(DC::Pick(Set{}, DC::Facts{.clip = 3}) == NONE);
}

KT1_RATE_CASE("ANM-DEATHCLIP-PACE", "the clip lasts as long as the death drawn, and a loaded game finds the same step of the kill") {
	const float fps = testCase.StepsPerSecond();
	const Set set = Both();                                    // 2 s as authored
	for (const float seconds : {1.0f, 2.0f, 4.0f}) {
		Head h;
		Start(h, DEATH);
		const float step = DC::Pace(set.clips[DEATH], DEATH, seconds) / fps;
		const int all = static_cast<int>(seconds * fps + 0.5f);
		for (int i = 0; i < all - 1; ++i) StepOnce(h, set.clips[DEATH], step, true);
		KT1_CHECK(!AtEnd(h, set.clips[DEATH]));
		StepOnce(h, set.clips[DEATH], step, true);
		KT1_CHECK(AtEnd(h, set.clips[DEATH]));
	}
	KT1_CHECK_EQ(DC::Pace(set.clips[DEATH], DEATH, 0.0f), 1.0f);            // no variants
	KT1_CHECK_EQ(DC::Pace(set.clips[DEATH_LAND], DEATH_LAND, 8.0f), 1.0f);  // the land clip has a time of its own
	for (const int steps : {1, 7, 52, 1000, 2358}) {
		DC::Fall fall;
		fall.seconds = static_cast<float>(steps) / fps;
		KT1_CHECK_EQ(DC::KilledAt(fall, 900 + steps, fps), 900);
	}
}

KT1_RATE_CASE("ANM-DEATHCLIP-HOLD", "a clip shorter than the hold keeps its last pose; one longer than the hold is cut") {
	const float fps = testCase.StepsPerSecond();
	const Set set = Both();
	Head h;
	Start(h, DEATH);
	for (int i = 0; i < static_cast<int>(3 * fps); ++i) StepOnce(h, set.clips[DEATH], 1.0f / fps, true);
	KT1_CHECK(AtEnd(h, set.clips[DEATH]) && h.time == 2.0f);
	Start(h, DEATH);
	for (int i = 0; i < static_cast<int>(1 * fps); ++i) StepOnce(h, set.clips[DEATH], 1.0f / fps, true);
	KT1_CHECK(Near(h.time, 1.0f));
}

KT1_CASE("ANM-DEATHCLIP-LOWER", "the engine lowers the hull: each depth is passed when the wreck timing says so, and the floor is reached as the wreck comes") {
	// PARITY: UES0401 (T4-NAV-MEGA-A), docs/parity/mac-reads/death-anim-floor.tsv
	const WT::FloorTouch line{3.3f, 1.62f};
	constexpr float ANIM_S = 28.889f, MU = WT::ELMOS_PER_MU;
	for (const float depth : {3.0f, 6.0f, 10.0f}) {
		DC::Fall f;
		f.depth = depth * MU;
		f.start = line.start;
		f.seconds = WT::ClipSeconds(ANIM_S, line, depth);
		KT1_CHECK_EQ(DC::Lowered(f, 0.0f), 0.0f);
		KT1_CHECK_EQ(DC::Lowered(f, line.start), 0.0f);
		for (const float at : {1.0f, 2.0f, 3.0f}) KT1_CHECK(Near(DC::Lowered(f, line.start + line.perMu * at), at * MU));
		KT1_CHECK(Near(DC::Lowered(f, f.seconds), f.depth) && Near(DC::Lowered(f, f.seconds + 5), f.depth));
	}
	DC::Fall deep;                        // the clip ends before the floor: the hull is there all the same when the wreck comes
	deep.depth = 40 * MU;
	deep.start = line.start;
	deep.seconds = WT::ClipSeconds(ANIM_S, line, 40.0f);
	KT1_CHECK(Near(deep.seconds, ANIM_S) && Near(DC::Lowered(deep, ANIM_S), deep.depth));
	DC::Fall none;                        // on land, or a unit with no floor line
	none.seconds = 4.0f;
	KT1_CHECK_EQ(DC::Lowered(none, 2.0f), 0.0f);
	none.depth = 8.0f;
	KT1_CHECK(Near(DC::Lowered(none, 2.0f), 4.0f));
	none.start = 9.0f;                    // a start after the end is no start
	KT1_CHECK(Near(DC::Lowered(none, 2.0f), 4.0f));
}

KT1_CASE("ANM-DEATHCLIP-HULL", "row MO6: a giant killed with its hull below or above the unit falls from there and lands on the same floor") {
	for (const float shift : {-4.0f, 7.6f}) {   // DESIGN: elmos
		DC::Fall f;
		f.depth = 80.0f; f.start = 3.0f; f.seconds = 13.0f; f.shift = shift;
		KT1_CHECK(Near(DC::Lowered(f, 0.0f), -shift) && Near(DC::Lowered(f, 3.0f), -shift));
		KT1_CHECK(Near(DC::Lowered(f, 8.0f), 40.0f - 0.5f * shift));
		KT1_CHECK(Near(DC::Lowered(f, 13.0f), 80.0f));
	}
}

KT1_CASE("ANM-DEATHCLIP-HOVER", "a hover killed over water waits, then falls from rest, and is on the floor as its wreck comes") {
	// PARITY: Unit.lua StartSinking, Sinker_script.lua
	const float scale = WT::SinkScale(4, 4), depth = 10.0f;
	DC::Fall f;
	f.depth = depth * WT::ELMOS_PER_MU;
	f.start = -WT::SinkWait(scale);
	f.seconds = WT::SinkSeconds(scale, depth, 0.5f, 0.5f);      // the mean of both draws
	const float wait = -f.start;
	KT1_CHECK(Near(wait, 1.05f));
	KT1_CHECK_EQ(DC::Lowered(f, wait), 0.0f);
	for (const float after : {5.0f, 10.0f, 20.0f}) KT1_CHECK(std::fabs(DC::Lowered(f, wait + after) - 0.5f * WT::SINK_ACCEL * after * after * WT::ELMOS_PER_MU) < 0.01f);
	KT1_CHECK(Near(DC::Lowered(f, f.seconds), f.depth));
}

KT1_CASE("ANM-DEATHCLIP-SAVE", "a save in the middle of a death goes on as one that was never saved") {
	DC::Fall f;
	f.depth = 24.0f;
	f.start = 3.3f;
	f.seconds = 8.2f;
	KT1::Core::Registry::Writer w;
	Out out{w};
	DC::Walk(out, f);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	In in{r};
	DC::Fall g;
	DC::Walk(in, g);
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK_EQ(DC::Lowered(g, 5.0f), DC::Lowered(f, 5.0f));
}
