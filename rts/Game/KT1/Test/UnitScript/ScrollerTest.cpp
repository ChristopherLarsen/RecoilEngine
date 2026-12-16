/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the texture scrollers (ANM-001 v4): manual, ping-pong and the motion-derived tread scroll.
#include "Game/KT1/Core/UnitScript/Scroller.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::UnitScript;

namespace {
bool Near(float a, float b) { return a - b < 1e-4f && b - a < 1e-4f; }
} // namespace

KT1_CASE("UNITSCRIPT-SCROLL-MANUAL", "manual: start takes the old end, end advances by the speeds over 30 frames") {
	ScrollerDef d; d.mode = ScrollMode::Manual; d.manual[0] = 0.5f; d.manual[1] = -0.25f;
	ScrollerTrack t;
	const float dt = 30 * SCROLL_RATE / 30;   // 30 elapsed frames at the game speed: 10.5 scroller ticks
	Step(d, t, {0, 0, 0}, dt);
	KT1_CHECK(Near(t.start[0], 0) && Near(t.start[1], 0));
	KT1_CHECK(Near(t.end[0], 5.25f) && Near(t.end[1], -2.625f));
	Step(d, t, {0, 0, 0}, dt);
	KT1_CHECK(Near(t.start[0], 5.25f) && Near(t.start[1], -2.625f));
	KT1_CHECK(Near(t.end[0], 10.5f) && Near(t.end[1], -5.25f));
}

KT1_CASE("UNITSCRIPT-SCROLL-PINGPONG", "ping-pong: tick one snaps to ping, the pong after the ping duration, axes independently") {
	ScrollerDef d; d.mode = ScrollMode::PingPong;
	d.ping[0] = d.ping[1] = 0.006f; d.pong[0] = d.pong[1] = 0.039f;
	d.pingDur[0] = d.pingDur[1] = d.pongDur[0] = d.pongDur[1] = 2.5f;
	ScrollerTrack t;
	Step(d, t, {0, 0, 0}, 1);   // tick one: both axes flip and snap to ping
	KT1_CHECK(Near(t.start[0], 0.006f) && Near(t.end[0], 0.006f) && Near(t.start[1], 0.006f) && Near(t.end[1], 0.006f));
	for (int i = 0; i < 25; ++i) Step(d, t, {0, 0, 0}, 1);   // the 2.5 s ping lasts floor(2.5 * 10.5) = 26 ticks
	KT1_CHECK(Near(t.end[0], 0.006f) && Near(t.end[1], 0.006f));
	Step(d, t, {0, 0, 0}, 1);   // the 26th tick after the snap: both axes flip to pong
	KT1_CHECK(Near(t.start[0], 0.039f) && Near(t.end[0], 0.039f) && Near(t.start[1], 0.039f) && Near(t.end[1], 0.039f));

	ScrollerDef e = d; e.ping[1] = 0.011f; e.pong[1] = 0.044f; e.pingDur[0] = 0.5f;   // U's ping is short
	ScrollerTrack u;
	Step(e, u, {0, 0, 0}, 1);
	for (int i = 0; i < 5; ++i) Step(e, u, {0, 0, 0}, 1);   // floor(0.5 * 10.5) = 5 ticks: U flips, V stays
	KT1_CHECK(Near(u.start[0], 0.039f) && Near(u.end[0], 0.039f));
	KT1_CHECK(Near(u.start[1], 0.011f) && Near(u.end[1], 0.011f));
}

KT1_CASE("UNITSCRIPT-SCROLL-TIMING", "ping-pong preserves fractional phase and catches up over several cycles") {
	ScrollerDef d; d.mode = ScrollMode::PingPong;
	d.pingDur[0] = 0.5f; d.pongDur[0] = 0.3f;   // 5 ticks then 3
	ScrollerTrack t;
	Step(d, t, {}, 0);
	Step(d, t, {}, 5.25f);
	KT1_CHECK(!t.dir[0] && Near(t.count[0], 2.75f));
	Step(d, t, {}, 18.75f);
	KT1_CHECK(t.dir[0] && Near(t.count[0], 5));
	KT1_CHECK(t.dir[1] && Near(t.count[1], 1));   // zero durations still take one tick per phase
}

KT1_CASE("UNITSCRIPT-CARRIED-TREADS", "22-005 transport flight and the drop displacement do not drive the treads") {
	ScrollerDef d; d.mode = ScrollMode::Thread; d.mult = 1;
	ScrollerTrack t;
	Step(d, t, {}, 0);
	Step(d, t, {0, 2, 0}, 1);
	Step(d, t, {0, 10, 0, true}, 1);
	Step(d, t, {90, 50, 1, true}, 1);
	KT1_CHECK(Near(t.start[0], 2) && Near(t.start[1], 2));
	Step(d, t, {100, 70, 0}, 1);
	KT1_CHECK(Near(t.end[0], 2) && Near(t.end[1], 2));
	Step(d, t, {100, 71, 0}, 1);
	KT1_CHECK(Near(t.end[0], 3) && Near(t.end[1], 3));
}

KT1_CASE("UNITSCRIPT-SCROLL-TURN", "a heading change uses mean forward travel for the two tread lanes") {
	ScrollerDef d; d.mode = ScrollMode::Thread; d.side = 1; d.mult = 1;
	ScrollerTrack t;
	Step(d, t, {}, 0);
	Step(d, t, {1, 1, 1.57079633f}, 1);
	KT1_CHECK(Near(t.end[0], 2) && Near(t.end[1], 0));
}

KT1_CASE("UNITSCRIPT-09", "motion: a heading-only change does not scroll, forward motion scrolls both treads; none freezes") {
	ScrollerDef d; d.mode = ScrollMode::Thread; d.mult = 0.5f;
	KT1_CHECK(Near(d.side, 1.05f) && Near(ScrollerDef().mult, 0.21f));
	ScrollerTrack t;
	Step(d, t, {0, 0, 0}, 0);          // seeds the previous position
	Step(d, t, {0, 0, 1.0f}, 1);       // heading only: no scroll
	KT1_CHECK(Near(t.end[0], 0) && Near(t.end[1], 0));
	Step(d, t, {0, 0, 0}, 1);          // heading back, still no motion
	Step(d, t, {0, 2, 0}, 1);          // two elmos forward (heading 0 faces +Z): both treads by 2 * 0.5
	KT1_CHECK(Near(t.start[0], 0) && Near(t.start[1], 0));
	KT1_CHECK(Near(t.end[0], 1.0f) && Near(t.end[1], 1.0f));

	ScrollerDef n; ScrollerTrack f; f.start[0] = 1; f.start[1] = 2; f.end[0] = 9; f.end[1] = 9;
	Step(n, f, {3, 4, 0}, 1);
	KT1_CHECK(Near(f.end[0], 1) && Near(f.end[1], 2));
}
