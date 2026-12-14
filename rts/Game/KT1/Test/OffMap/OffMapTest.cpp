/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OffMap/OffMapCore.h and Rules/OffMap/OffMapConfig.h, engine-free (port 03-072).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/OffMap/OffMapCore.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/OffMap/OffMapConfig.h"

using namespace KT1::Core::OffMap;

namespace {
	bool Near(float a, float b) { return std::fabs(a - b) <= 0.001f; }
	const Rect RECT{0.0f, 0.0f, 1000.0f, 1000.0f};
}

KT1_CASE("OFFMAP-NEAREST-POINT", "the return point is clamped into the rect and inset on the violated axis") {
	const Point left = NearestPoint(RECT, -50.0f, 500.0f, 5.2f);
	KT1_CHECK(Near(left.x, 5.2f) && Near(left.z, 500.0f));
	const Point right = NearestPoint(RECT, 1050.0f, 500.0f, 5.2f);
	KT1_CHECK(Near(right.x, 994.8f) && Near(right.z, 500.0f));
	const Point below = NearestPoint(RECT, 500.0f, 1050.0f, 5.2f);
	KT1_CHECK(Near(below.x, 500.0f) && Near(below.z, 994.8f));
	const Point corner = NearestPoint(RECT, -50.0f, -50.0f, 5.2f);
	KT1_CHECK(Near(corner.x, 5.2f) && Near(corner.z, 5.2f));
	const Point inside = NearestPoint(RECT, 500.0f, 500.0f, 5.2f);
	KT1_CHECK(Near(inside.x, 500.0f) && Near(inside.z, 500.0f));
}

KT1_CASE("OFFMAP-ALLOWED-SECONDS", "allowed seconds come from the max speed, the kind, and chasing last") {
	const Params p;
	KT1_CHECK(Near(AllowedSeconds(10.0f, Kind::Normal, false, p), 10.0f));
	KT1_CHECK(Near(AllowedSeconds(10.0f, Kind::Bomber, false, p), 10.0f / 5.2f));
	KT1_CHECK(Near(AllowedSeconds(10.0f, Kind::Transport, false, p), 2.1f));
	KT1_CHECK(Near(AllowedSeconds(10.0f, Kind::Normal, true, p), 21.0f));
	KT1_CHECK(Near(AllowedSeconds(10.0f, Kind::Bomber, true, p), 21.0f));
	KT1_CHECK(Near(AllowedSeconds(10.0f, Kind::Transport, true, p), 21.0f));
}

KT1_CASE("OFFMAP-WATCHER", "the watcher orders past the allowed seconds off the map and ends after 6 on the map") {
	Watcher w;
	Begin(w, Params{});
	KT1_CHECK(w.active);
	KT1_CHECK(Step(w, false, 2.1f) == StepResult::None);
	KT1_CHECK(Step(w, false, 2.1f) == StepResult::None);
	KT1_CHECK(Step(w, false, 99.0f) == StepResult::Order);   // the allowed time was fixed at the first step
	KT1_CHECK(Step(w, false, 2.1f) == StepResult::Order);
	for (int i = 0; i < 5; ++i) {
		KT1_CHECK(Step(w, true, 2.1f) == StepResult::None);
		KT1_CHECK(w.active);
	}
	KT1_CHECK(w.offSeconds == 4);   // four off-map seconds, kept across the on-map seconds, as in the original
	KT1_CHECK(Step(w, true, 2.1f) == StepResult::None);
	KT1_CHECK(!w.active && w.onSeconds == 0 && w.offSeconds == 0);
	KT1_CHECK(Step(w, false, 2.1f) == StepResult::None && !w.active);
}

KT1_CASE("OFFMAP-ZONE", "the four zones lie outside the rect and the map count is strictly inside it") {
	KT1_CHECK(Zone(RECT, 500.0f, 500.0f, 102.0f) == BorderZone::Inside);
	KT1_CHECK(Zone(RECT, -50.0f, 500.0f, 102.0f) == BorderZone::Left);
	KT1_CHECK(Zone(RECT, 1050.0f, 500.0f, 102.0f) == BorderZone::Right);
	KT1_CHECK(Zone(RECT, 500.0f, -50.0f, 102.0f) == BorderZone::Above);
	KT1_CHECK(Zone(RECT, 500.0f, 1050.0f, 102.0f) == BorderZone::Below);
	KT1_CHECK(Zone(RECT, -50.0f, -50.0f, 102.0f) == BorderZone::Above);
	KT1_CHECK(Zone(RECT, 1050.0f, 1050.0f, 102.0f) == BorderZone::Below);
	KT1_CHECK(Zone(RECT, -500.0f, 500.0f, 102.0f) == BorderZone::Far);
	KT1_CHECK(Zone(RECT, 500.0f, 1200.0f, 102.0f) == BorderZone::Far);
	KT1_CHECK(OnMap(RECT, 500.0f, 500.0f));
	KT1_CHECK(!OnMap(RECT, 0.0f, 500.0f));
	KT1_CHECK(!OnMap(RECT, 1000.0f, 500.0f));
}

KT1_CASE("OFFMAP-CONFIG", "the file's keys fill the config; a key it leaves out keeps its default") {
	KT1::OffMapConfig c;
	KT1_CHECK(KT1::Data::ParseInto(R"({"zone_width": 50, "x0": 10})", KT1::Data::Strictness::Dev, c).accepted);
	KT1_CHECK_EQ(c.zone_width, 50.0f);
	KT1_CHECK_EQ(c.x0, 10.0f);
	KT1_CHECK_EQ(c.z0, -1.0f);
	KT1_CHECK(Near(c.inset, 5.2f));
}

KT1_CASE("OFFMAP-BOMBER-CODE", "bombers, heavy bombers and fighter-bombers count as bombers by eco code; fighters and gunships do not (03-072 #4)") {
	KT1_CHECK(BomberCode("T1-AIR-BOMB-A"));
	KT1_CHECK(BomberCode("T3-AIR-HBOMB-B"));
	KT1_CHECK(BomberCode("T2-AIR-FB-A"));
	KT1_CHECK(!BomberCode("T1-AIR-FIGHT-A"));
	KT1_CHECK(!BomberCode("T2-AIR-GUN-A"));
	KT1_CHECK(!BomberCode(""));
}
