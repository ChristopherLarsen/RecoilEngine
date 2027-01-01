/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OffMap/OffMapCore.h and Rules/OffMap/OffMapConfig.h, engine-free (port 03-072).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/OffMap/OffMapCore.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/OffMap/OffMapConfig.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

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

KT1_CASE("OFFMAP-ROSTER-SPEED", "baked speeds are converted to map units before computing the timeout") {
	const Params p;
	constexpr float elmos = 8;   // one map unit, as used in the roster bake
	const float scout = AllowedFromDef(152, elmos, Classify(false, false), false, p);
	KT1_CHECK(Near(scout, 19));   // t1_air_scout_x
	KT1_CHECK(Near(AllowedFromDef(80, elmos, Classify(true, false), false, p), 10.0f / 5.2f));
	KT1_CHECK(Near(AllowedFromDef(86, elmos, Classify(false, true), false, p), 2.1f));
	KT1_CHECK(Near(AllowedFromDef(120, elmos, Classify(true, true), false, p), 15.0f / 5.2f));
	KT1_CHECK(Near(AllowedFromDef(120, elmos, Classify(true, true), true, p), 31.5f));
	Watcher w;
	Begin(w, p);
	for (int s = 1; s <= 19; ++s) KT1_CHECK(Step(w, false, scout) == StepResult::None);
	KT1_CHECK(Step(w, false, scout) == StepResult::Order);
}

KT1_CASE("OFFMAP-EDGE", "an aircraft on an edge is picked up by the scan and its return point is inside") {
	KT1_CHECK(Zone(RECT, 0, 500, 102) == BorderZone::Left);
	KT1_CHECK(Zone(RECT, 1000, 500, 102) == BorderZone::Right);
	KT1_CHECK(Zone(RECT, 500, 0, 102) == BorderZone::Above);
	KT1_CHECK(Zone(RECT, 500, 1000, 102) == BorderZone::Below);
	const Point corner = NearestPoint(RECT, -10, 1000, 5.2f);
	KT1_CHECK(OnMap(RECT, corner.x, corner.z));
	const Rect narrow{10, 20, 14, 23};
	const Point centre = NearestPoint(narrow, 14, 20, 5.2f);
	KT1_CHECK(OnMap(narrow, centre.x, centre.z) && centre.x == 12 && centre.z == 21.5f);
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
	KT1_CHECK(Near(c.inset, 40.0f));
}

KT1_CASE("OFFMAP-BOMBER-CODE", "bombers, heavy bombers and fighter-bombers count as bombers by eco code; fighters and gunships do not (03-072 #4)") {
	KT1_CHECK(BomberRole(Is("T1-AIR-BOMB")));
	KT1_CHECK(BomberRole(Is("T3-AIR-BOMB")));
	KT1_CHECK(BomberRole(Is("T2-AIR-FIGHTBOMB")));
	KT1_CHECK(!BomberRole(Is("T1-AIR-FIGHT")));
	KT1_CHECK(!BomberRole(Is("T2-AIR-GUN")));
	KT1_CHECK(!BomberRole({}));
}

KT1_CASE("OFFMAP-CARRIER-KIND", "a flying carrier with a hangar has its top speed as time, not the transports' time (MO12a)") {
	KT1_CHECK(Classify(false, Transports(false, true, true)) == Kind::Normal);     // T4-AIR-MEGA-Y
	KT1_CHECK(Classify(false, Transports(true, true, false)) == Kind::Transport);
	KT1_CHECK(Classify(false, Transports(false, true, false)) == Kind::Transport);  // a transport or gunship without the parameter
	KT1_CHECK(Classify(false, Transports(false, false, false)) == Kind::Normal);
}

KT1_CASE("OFFMAP-CHOOSE-RECT", "the config rect wins, then the map's playable rect, then the whole map") {
	const Rect cfg{10.0f, 10.0f, 20.0f, 20.0f}, play{32.0f, 960.0f, 4064.0f, 3168.0f}, whole{0.0f, 0.0f, 4096.0f, 4096.0f};
	KT1_CHECK(ChooseRect(true, cfg, true, play, whole).x1 == 20.0f);
	const Rect p = ChooseRect(false, cfg, true, play, whole);
	KT1_CHECK(p.x0 == 32.0f && p.z0 == 960.0f && p.x1 == 4064.0f && p.z1 == 3168.0f);
	const Rect w = ChooseRect(false, cfg, false, play, whole);
	KT1_CHECK(w.x1 == 4096.0f && w.z1 == 4096.0f);
	// a unit above the playable rect of a map smaller than its heightmap is off the map there, not on it
	KT1_CHECK(!OnMap(p, 2000.0f, 500.0f) && OnMap(p, 2000.0f, 2000.0f));
}
