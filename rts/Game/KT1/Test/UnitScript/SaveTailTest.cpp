/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core cases: the end of a saved unit script, read by the version it was written with.

#include <string>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"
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

KT1_CASE("ANM-SCRIPT-SAVE-OLD", "records of versions 5 to 9 read to their end; what one lacks starts as in a new unit") {
	for (const uint32_t version : {5u, 6u, 7u, 8u, 9u}) {   // DESIGN: 5 is the 1226 and 1227 releases'; 6 only a trial's; 7 the 1228 release's; 8 only a trial's
		Writer w;                                    // the fields each version wrote, by hand
		if (version >= 6) { w.F32(0.75f); w.F32(1.5f); }
		if (version >= 7) { w.I32(UnitAnim::ClipPlayer::BUILD_OPEN); w.F32(0.5f); w.Bool(true); }
		if (version >= 8) {
			w.Bool(true); w.I32(2); w.F32(4.0f); w.F32(5.0f);
			w.F32(0.1f); w.F32(0.2f); w.F32(0.3f); w.F32(0.4f); w.I32(77); w.Bool(true);
		}
		if (version >= 9) { w.F32(24.0f); w.F32(3.3f); w.F32(8.2f); }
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
		UnitAnim::DeathClip::Fall fall{1.0f, 1.0f, 1.0f};
		UnitScript::SaveTail::Walk(in, version, arm, clip, gait, fall);
		KT1_CHECK(r.Ok() && r.AtEnd());
		KT1_CHECK(arm.open == (version >= 6 ? 0.75f : 0.0f) && arm.phase == (version >= 6 ? 1.5f : 0.0f));
		KT1_CHECK(clip.role == (version >= 7 ? UnitAnim::ClipPlayer::BUILD_OPEN : UnitAnim::ClipPlayer::NONE));
		KT1_CHECK(clip.time == (version >= 7 ? 0.5f : 0.0f) && clip.posed == (version >= 7));
		KT1_CHECK(clip.held == (version >= 8) && clip.from.size() == (version >= 8 ? 2u : 0u));
		KT1_CHECK(gait.walkPhase == (version >= 8 ? 0.1f : 0.0f) && gait.lastHeading == (version >= 8 ? 77 : 0) && gait.haveHeading == (version >= 8));
		KT1_CHECK(fall.depth == (version >= 9 ? 24.0f : 0.0f) && fall.start == (version >= 9 ? 3.3f : 0.0f) && fall.seconds == (version >= 9 ? 8.2f : 0.0f));
		Writer again;
		Out out{again};
		UnitScript::SaveTail::Walk(out, version, arm, clip, gait, fall);
		KT1_CHECK(again.Bytes() == bytes);
	}
}
