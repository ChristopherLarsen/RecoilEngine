/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionFog rules, engine-free: the cases of the removed Lua widget (vis_ui_gap_026.lua). Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only FOG-

#include "../KT1Test.h"

#include "Game/KT1/Draw/VisionOverlay/FogRules.h"

#include <cmath>

using namespace KT1::VisionFog;

namespace {

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

struct Record { float x = 0.0f; bool live = false; };
constexpr GhostFacts BUILDING = {true, false, false, false};

} // namespace

KT1_CASE("FOG-EMITTER-SLOT", "a source awaiting a renderer slot uses its own map position") {
	const auto pending = Lit::From(160, 0, 212, 412);
	KT1_CHECK(pending.slot == 0 && pending.fallbackX == 212 && pending.fallbackZ == 412);
	const auto assigned = Lit::From(160, 7, 212, 412);
	KT1_CHECK(assigned.slot == 7 && assigned.radius == pending.radius);
	KT1_CHECK_EQ(Lit::From(160, -1, 212, 412).slot, 0.0f);
}

KT1_CASE("FOG-FOCUS", "20-019/020: focused viewers keep fog with zero sources, unrestricted views clear it") {
	Focus following{0, 0, false, false};
	KT1_CHECK(following.FogOn(true));
	KT1_CHECK(following.CanReadTeam(0));
	KT1_CHECK(!following.CanReadTeam(1));
	KT1_CHECK(!Focus{}.CanReadTeam(-1));
	KT1_CHECK(!following.FogOn(false));
	Focus next = following;
	next.team = 1;
	KT1_CHECK(next != following);
	next.fullView = true;
	KT1_CHECK(!next.FogOn(true));
	next.fullView = false;
	next.globalLos = true;
	KT1_CHECK(!next.FogOn(true));
	next.globalLos = false;
	KT1_CHECK(next.FogOn(true));
}

KT1_CASE("FOG-CIRCLES", "20-021: share only reciprocal sight and detect equal-sum diagonal moves") {
	KT1_CHECK(SharesSight(true, false, false));
	KT1_CHECK(SharesSight(false, true, true));
	KT1_CHECK(!SharesSight(false, false, true));
	KT1_CHECK(!SharesSight(false, true, false));
	const Source a{40, 80, 90}, b{42, 76, 90};
	KT1_CHECK(a != b);
	KT1_CHECK_EQ(a.x + a.z * 0.5f, b.x + b.z * 0.5f);
}

KT1_CASE("FOG-NEVER-SEEN-LEVEL", "ground outside every circle has one level, seen before or never; inside it is full") {
	KT1_CHECK(Near(GroundLevel(false), 0.675f));
	KT1_CHECK(Near(GroundLevel(true), 1.0f));
}

KT1_CASE("FOG-GHOST-DIM", "a ghost is darkened by the fog's level as the ground around it, not inside a circle, not with the fog off") {
	KT1_CHECK(Near(GhostDim(false, true), GroundLevel(false)));
	KT1_CHECK(Near(GhostDim(true, true), 1.0f));
	KT1_CHECK(Near(GhostDim(false, false), 1.0f));
}

KT1_CASE("FOG-LANDED-CIRCLE", "a landed aircraft's circle has detection's share; flying or on the ground it is whole") {
	KT1_CHECK(Near(CircleElmos(200.0f, true, true, 0.5f), 100.0f));
	KT1_CHECK(Near(CircleElmos(200.0f, true, false, 0.5f), 200.0f));
	KT1_CHECK(Near(CircleElmos(200.0f, false, true, 0.5f), 200.0f));
}

KT1_CASE("FOG-MARKER", "12-060 the 63 map unit death point overrides its zero sight marker definition") {
	const float marker = VisionElmos(false, 0.0f, 0.0f, false);
	KT1_CHECK(Near(CircleElmos(marker, false, false, 1.0f, 63.0f * 8.0f), 504.0f));
}

KT1_CASE("FOG-LIVE-VISION", "12-034/066 fog follows shrinking optics and underwater sight without applying the landed share twice") {
	for (const float live: {240.0f, 120.0f, 12.0f, 0.0f, 120.0f, 240.0f})
		KT1_CHECK(Near(CircleElmos(240.0f, false, false, 0.5f, live), live));
	KT1_CHECK(Near(CircleElmos(240.0f, false, false, 0.5f, 192.0f), 192.0f));
	KT1_CHECK(Near(CircleElmos(240.0f, true, true, 0.5f, 96.0f), 96.0f));
}

KT1_CASE("FOG-VISION", "the parameter wins over the sight; none or 0 gives the least circle; a fake contact none") {
	KT1_CHECK(Near(VisionElmos(true, 20.0f, 999.0f, false), 160.0f));
	KT1_CHECK(Near(VisionElmos(false, 0.0f, 240.0f, false), 240.0f));
	KT1_CHECK(Near(VisionElmos(true, 0.0f, 240.0f, false), 80.0f));
	KT1_CHECK(Near(VisionElmos(false, 0.0f, 0.0f, false), 80.0f));
	KT1_CHECK(Near(VisionElmos(true, 20.0f, 240.0f, true), 0.0f));
}

KT1_CASE("FOG-GHOST-KEPT", "an enemy structure is kept after it leaves sight, where it was seen; destroyed or given away it goes") {
	GhostBook<Record> b;
	b.Note(7, BUILDING, {50.0f, true});
	b.Left(7);
	KT1_CHECK_EQ(b.All().size(), 1u);
	KT1_CHECK(Near(b.All()[7].x, 50.0f) && !b.All()[7].live);
	b.Note(7, BUILDING, {60.0f, true});
	KT1_CHECK(Near(b.All()[7].x, 60.0f) && b.All()[7].live);
	b.Drop(7);
	b.Left(7);
	KT1_CHECK(b.All().empty());
}

KT1_CASE("FOG-GHOST-WHICH", "no ghost of a moving unit, a fake contact, or an own or allied structure") {
	GhostBook<Record> b;
	b.Note(1, {false, true, false, false}, {});
	b.Note(2, {true, true, false, false}, {});
	b.Note(3, {true, false, true, false}, {});
	b.Note(4, {true, false, false, true}, {});
	KT1_CHECK(b.All().empty());
}
