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

constexpr int PX = 0, PY = 1, PZ = 2;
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
	f.sinks = true;                       // a hover: no clip while it sinks
	KT1_CHECK(DC::Pick(set, f) == NONE);
	f.naval = true;                       // PARITY: Unit.lua PlayAnimationThread
	KT1_CHECK(DC::Pick(set, f) == DEATH);
	f = {};
	f.naval = true;
	KT1_CHECK(DC::Pick(set, f) == DEATH_LAND);
	Set sea = Both();
	sea.clips[DEATH_LAND] = {};
	KT1_CHECK(DC::Pick(sea, f) == NONE && DC::Pick(Set{}, {}) == NONE);
}

KT1_CASE("ANM-DEATHCLIP-BLEND", "the clip takes over without a jump: the pose it died in fades, what it was turned to about the upright axis stays") {
	const Track pitch = Make(PX, true, 2.0f, 90.0f), yaw = Make(PY, true, 2.0f, 40.0f), down = Make(PY, false, 2.0f, -10.0f);
	KT1_CHECK_EQ(DC::Offset(pitch, 25.0f, 0.0f), 25.0f);                      // the kill: as it stood
	KT1_CHECK(Near(DC::Offset(pitch, 25.0f, DC::BLEND_S / 2), 25.0f / 2 + 90.0f * DC::BLEND_S / 4));
	KT1_CHECK(Near(DC::Offset(pitch, 25.0f, DC::BLEND_S), 90.0f * DC::BLEND_S / 2));
	KT1_CHECK_EQ(DC::Offset(pitch, 25.0f, 2.0f), 90.0f);                      // the clip's own end
	KT1_CHECK_EQ(DC::Offset(pitch, 25.0f, 9.0f), 90.0f);                      // held
	KT1_CHECK_EQ(DC::Offset(yaw, 120.0f, 0.0f), 120.0f);                      // a turret aimed to the side
	KT1_CHECK_EQ(DC::Offset(yaw, 120.0f, 2.0f), 160.0f);
	KT1_CHECK_EQ(DC::Offset(down, 3.0f, 2.0f), -10.0f);                       // a move along the same axis fades
	KT1_CHECK(Near(DC::Fold(350.0f), -10.0f) && Near(DC::Fold(-190.0f), 170.0f) && Near(DC::Fold(725.0f), 5.0f));
	KT1_CHECK(Near(DC::Fold(180.0f), 180.0f) && Near(DC::Fold(-180.0f), 180.0f));
}

KT1_CASE("ANM-DEATHCLIP-TRACKS", "several tracks on one piece, turns and moves mixed, each keep their own offset") {
	const Track a = Make(PX, true, 2.0f, 30.0f), b = Make(PZ, true, 2.0f, -60.0f), c = Make(PY, false, 2.0f, -4.0f);
	KT1_CHECK(Near(DC::Offset(a, 0, 1.0f), 15.0f) && Near(DC::Offset(b, 0, 1.0f), -30.0f) && Near(DC::Offset(c, 0, 1.0f), -2.0f));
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

KT1_CASE("ANM-DEATHCLIP-SAVE", "a save in the middle of a death goes on as one that was never saved") {
	DC::Fall f;
	f.from = {12.0f, -3.5f};
	f.depth = 24.0f;
	f.start = 3.3f;
	f.seconds = 8.2f;
	KT1::Core::Registry::Writer w;
	Out out{w};
	DC::Walk(out, f, 2);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	In in{r};
	DC::Fall g;
	DC::Walk(in, g, 2);
	KT1_CHECK(r.Ok() && r.AtEnd() && g.from == f.from);
	KT1_CHECK_EQ(DC::Lowered(g, 5.0f), DC::Lowered(f, 5.0f));
}
