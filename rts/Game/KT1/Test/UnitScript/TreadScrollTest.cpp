/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the tread scroll between sim beats (port row 20-015): lane interpolation, the tread piece mask, idle.
#include "Game/KT1/Core/UnitScript/Scroller.h"
#include "Game/KT1/Core/UnitScript/TreadScroll.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::UnitScript;

namespace {
bool Near(float a, float b) { return a - b < 1e-4f && b - a < 1e-4f; }
} // namespace

KT1_CASE("TREAD-SCROLL-01", "interpolation: the drawn offset runs start to end over the beat, clamped") {
	KT1_CHECK(Near(Interp(1.0f, 3.0f, 0.0f), 1.0f));
	KT1_CHECK(Near(Interp(1.0f, 3.0f, 0.25f), 1.5f));
	KT1_CHECK(Near(Interp(1.0f, 3.0f, 1.0f), 3.0f));
	KT1_CHECK(Near(Interp(1.0f, 3.0f, -0.5f), 1.0f) && Near(Interp(1.0f, 3.0f, 2.0f), 3.0f));
}

KT1_CASE("TREAD-SCROLL-02", "ground speed: one beat of 2 elmos forward is 1.0 at mult 0.5; half way through draws 0.5") {
	ScrollerDef d; d.mode = ScrollMode::Thread; d.mult = 0.5f;
	ScrollerTrack t;
	Step(d, t, {0, 0, 0}, 0);
	Step(d, t, {0, 2, 0}, 1);
	KT1_CHECK(Near(Interp(t.start[0], t.end[0], 0.5f), 0.5f) && Near(Interp(t.start[1], t.end[1], 0.5f), 0.5f));
	Step(d, t, {0, 5, 0}, 1);          // faster: 3 elmos this beat
	KT1_CHECK(Near(t.start[0], 1.0f) && Near(t.end[0], 2.5f));
	KT1_CHECK(Near(Interp(t.start[0], t.end[0], 0.5f), 1.75f));
}

KT1_CASE("TREAD-SCROLL-03", "idle: a stopped unit settles both lanes, so the drawn offset holds still across the beat") {
	ScrollerDef d; d.mode = ScrollMode::Thread; d.mult = 0.5f;
	ScrollerTrack t;
	Step(d, t, {0, 0, 0}, 0);
	Step(d, t, {0, 2, 0}, 1);
	Step(d, t, {0, 2, 0}, 1);          // stopped
	KT1_CHECK(Near(t.start[0], 1.0f) && Near(t.end[0], 1.0f) && Near(t.start[1], 1.0f) && Near(t.end[1], 1.0f));
	KT1_CHECK(Near(Interp(t.start[0], t.end[0], 0.0f), Interp(t.start[0], t.end[0], 1.0f)));
}

KT1_CASE("TREAD-SCROLL-04", "tread mask: only the named pieces scroll; no names scroll the whole model") {
	const uint32_t m = TreadMask({2, 5, 23, 24, -1});
	KT1_CHECK(m == ((1u << 2) | (1u << 5) | (1u << 23)));
	KT1_CHECK(Dropped({2, 5, 23, 24, -1}) == 2);
	const float mask = static_cast<float>(m);
	KT1_CHECK(static_cast<uint32_t>(mask) == m);   // the float slot holds it exactly
	KT1_CHECK(PieceScrolls(SCROLL_TREADS, mask, 2) && PieceScrolls(SCROLL_TREADS, mask, 23));
	KT1_CHECK(!PieceScrolls(SCROLL_TREADS, mask, 0) && !PieceScrolls(SCROLL_TREADS, mask, 3) && !PieceScrolls(SCROLL_TREADS, mask, 24));
	KT1_CHECK(PieceScrolls(SCROLL_ALL, 0.0f, 0) && PieceScrolls(SCROLL_ALL, 0.0f, 30));
	KT1_CHECK(!PieceScrolls(0.0f, mask, 2));
	const auto names = SplitNames("tread_l, tread_r  belt");
	KT1_CHECK(names.size() == 3 && names[0] == "tread_l" && names[1] == "tread_r" && names[2] == "belt");
}
