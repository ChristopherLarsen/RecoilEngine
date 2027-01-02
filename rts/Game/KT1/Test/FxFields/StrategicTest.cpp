/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx look rules, engine-free: the cases of the removed Lua (fx_strategic.lua). Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only STW-

#include "../KT1Test.h"

#include "Game/KT1/Draw/FxFields/LargeLook.h"
#include "Game/KT1/Draw/FxFields/Strategic.h"
#include "Game/KT1/Test/TestIdent.h"

#include <cmath>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::FxFields;
using KT1::Core::Fx::StrategicLaunch;
using KT1::Core::Fx::Vec3;

KT1_CASE("STW-CAMERA", "strategic pulses obey ground range, view type, intensity and the simulation clock") {
	const KT1::Core::ViewSettings::Shake event{{0, 10, 0}, 500, 20, 2, 1};
	Vec3 ground, high, half;
	KT1_CHECK(StrategicOffset(event, {100, 0, 0}, 1.25f, false, 1, ground));
	KT1_CHECK(StrategicOffset(event, {100, 900, 0}, 1.25f, false, 1, high));
	KT1_CHECK(ground.x == high.x && ground.z == high.z && high.y == 0);
	KT1_CHECK(StrategicOffset(event, {100, 0, 0}, 1.25f, false, 0.5f, half));
	KT1_CHECK(half.x == ground.x * 0.5f && half.z == ground.z * 0.5f);
	KT1_CHECK(!StrategicOffset(event, {}, 1.25f, true, 1, high));
	KT1_CHECK(!StrategicOffset(event, {}, 1.25f, false, 0, high));
	KT1_CHECK(!StrategicOffset(event, {}, 3, false, 1, high));
}

namespace {

constexpr float STEP = 1.0f / 30.0f;

bool Near(float a, float b, float by = 0.01f) { return std::fabs(a - b) <= by; }
float FlatAt(void*, float, float) { return 0.0f; }
const GroundAt FLAT = {nullptr, FlatAt};

StrategicLaunch Ev() {
	StrategicLaunch e;
	e.id = 1;
	e.team = 0;
	e.allyTeam = 0;
	e.sx = e.sz = 1000.0f;
	e.x = 6000.0f;
	e.z = 5000.0f;
	e.orderStep = 300;
	e.launchStep = 411;
	e.hitStep = 900;
	return e;
}

} // namespace

KT1_CASE("STW-MARKER", "projectile glows pulse at distance, respect visibility and stop for reduced motion") {
	KT1_CHECK(!ShowMarker(3, false, true, true));
	KT1_CHECK(ShowMarker(4, false, true, true));
	KT1_CHECK(ShowMarker(-1, true, true, true));
	KT1_CHECK(!ShowMarker(7, true, true, false));
	KT1_CHECK(!ShowMarker(7, true, false, true));
	KT1_CHECK(Near(MarkerGlow(0, false), 0.01f));
	KT1_CHECK(Near(MarkerGlow(1, false), 0.15f));
	KT1_CHECK(Near(MarkerGlow(2, false), 0.01f));
	KT1_CHECK_EQ(MarkerGlow(0, true), MarkerGlow(1, true));
}

KT1_CASE("STW-WHO", "own: the target's ping; enemy: the voice alone, a row and the border only with the option, never a ping; full view: the team, silo and target") {
	const StrategicLookConfig c;
	const Warning own = LaunchWarning(c, Ev(), Viewer::Own, "Red", STEP);
	KT1_CHECK(own.on && own.text == "Strategic missile launched" && own.sound == "strategic_launch" && own.pingCount == 1);
	KT1_CHECK(Near(own.pings[0].x, 6000.0f) && Near(own.pings[0].z, 5000.0f));
	const Warning enemy = LaunchWarning(c, Ev(), Viewer::Enemy, "Red", STEP);
	KT1_CHECK(enemy.on && enemy.pingCount == 0 && !enemy.row && !enemy.edge && enemy.sound == "nuclear_launch");   // ui-scan UI25: as the original
	const Warning shown = LaunchWarning(c, Ev(), Viewer::Enemy, "Red", STEP, true);   // the option enemynukewarn on
	KT1_CHECK(shown.row && shown.edge && shown.text == "Nuclear launch detected" && shown.pingCount == 0);
	const Warning spec = LaunchWarning(c, Ev(), Viewer::Spectator, "Red", STEP);
	KT1_CHECK(spec.text == "Nuclear launch detected: Red" && spec.pingCount == 2);
	KT1_CHECK(own.row && spec.row && !own.edge && !spec.edge && LaunchWarning(c, Ev(), Viewer::Own, "Red", STEP, false).row);
	KT1_CHECK(Near(own.at, 13.7f) && Near(enemy.at, 13.7f));   // when the missile leaves (step 411), not at the order (300)
	KT1_CHECK(ViewerOf(0, 0, false) == Viewer::Own && ViewerOf(0, 1, false) == Viewer::Enemy && ViewerOf(0, 0, true) == Viewer::Spectator);
}

KT1_CASE("STW-PING-LIFE-MERGE", "same team near and soon merges; another team, far or late does not") {
	const StrategicLookConfig c;
	std::vector<RecentPing> r;
	KT1_CHECK(Near(c.ping_life, 10.0f));
	KT1_CHECK(!MergePing(c, r, 1000.0f, 1000.0f, 0, 0.0f));
	KT1_CHECK(MergePing(c, r, 1060.0f, 1000.0f, 0, 5.0f));
	KT1_CHECK(!MergePing(c, r, 1000.0f, 1000.0f, 1, 5.0f));
	KT1_CHECK(!MergePing(c, r, 1300.0f, 1000.0f, 0, 6.0f));
	KT1_CHECK(!MergePing(c, r, 1000.0f, 1000.0f, 0, 20.0f));
	KT1_CHECK(!MergePing(c, r, 1000.0f, 1000.0f, 0, 1.0f));   // rewind
	KT1_CHECK(MergePing(c, r, 1000.0f, 1000.0f, 0, 2.0f));
}

KT1_CASE("STW-INTERCEPT-WHO", "everyone is told; the place only the two sides, or a third that sees it") {
	const StrategicLookConfig c;
	StrategicLaunch e = Ev();
	e.interceptStep = 390;
	e.defenceAlly = 1;
	const Warning own = InterceptWarning(c, e, Viewer::Own, false, false, 1100.0f, 1050.0f, STEP);
	KT1_CHECK(own.on && own.text == "Strategic missile intercepted" && own.pingCount == 1 && own.sound == "nuclear_intercept" && Near(own.at, 13.0f));
	KT1_CHECK_EQ(InterceptWarning(c, e, Viewer::Enemy, true, false, 0.0f, 0.0f, STEP).pingCount, 1);
	KT1_CHECK_EQ(InterceptWarning(c, e, Viewer::Enemy, false, false, 0.0f, 0.0f, STEP).pingCount, 0);
	KT1_CHECK_EQ(InterceptWarning(c, e, Viewer::Enemy, false, true, 0.0f, 0.0f, STEP).pingCount, 1);
}

KT1_CASE("STW-PLAN-HIT", "it leaves at the launch, reaches the target at the hit, high between") {
	const StrategicLookConfig c;
	const StrategicLaunch e = Ev();
	const FlightPlan p = PlanFlight(c, e, STEP);
	KT1_CHECK(Near(p.liftoff, 411 * STEP));
	KT1_CHECK(MissileAt(c, e, p, 410 * STEP, FLAT).phase == FlightPhase::None);
	const FlightPoint hit = MissileAt(c, e, p, p.hit, FLAT), mid = MissileAt(c, e, p, (p.liftoff + p.hit) / 2.0f, FLAT);
	KT1_CHECK(Near(hit.pos.x, 6000.0f, 1.0f) && Near(hit.pos.z, 5000.0f, 1.0f) && Near(hit.pos.y, 0.0f, 1.0f));
	KT1_CHECK(mid.pos.y > 700.0f);
}

KT1_CASE("STW-LAUNCH-PLACE", "a launch flash sits on the ground; at sea at the launcher: a ship's deck, a submarine's depth, never the sea floor") {
	KT1_CHECK(LaunchHeight(40, true, 52) == 40 && LaunchFloor(40, true, 52) == 40);       // a silo on land, as before
	KT1_CHECK(LaunchHeight(-60, true, 11) == 11 && LaunchFloor(-60, true, 11) == 0);      // a ship
	KT1_CHECK(LaunchHeight(-60, true, -18) == -18 && LaunchFloor(-60, true, -18) == -18); // a submarine
	KT1_CHECK(LaunchHeight(-60, false, 0) == -60 && LaunchFloor(-60, false, 0) == -60);   // no height told
}

KT1_CASE("STW-TUBE", "the missile climbs out of its tube, over the sea floor or under the water, to the same height as from the ground") {
	const StrategicLookConfig c;
	const auto sea = [](void*, float, float) { return -60.0f; };
	StrategicLaunch e = Ev();
	const FlightPlan p = PlanFlight(c, e, STEP);
	KT1_CHECK(Near(MissileAt(c, e, p, p.liftoff, {nullptr, sea}).pos.y, -60.0f));   // no height told: the ground
	const FlightPoint floor = MissileAt(c, e, p, p.liftoff + c.rise_s, {nullptr, sea});
	for (const float tube : {11.0f, -18.0f}) {
		e.hasHeight = 1;
		e.sy = tube;
		KT1_CHECK(Near(MissileAt(c, e, p, p.liftoff, {nullptr, sea}).pos.y, tube));
		KT1_CHECK(Near(MissileAt(c, e, p, p.liftoff + c.rise_s, {nullptr, sea}).pos.y, floor.pos.y));
	}
}

KT1_CASE("STW-STRIKE-PATH", "straight up, a quarter turn, level, a dive turn and a straight drop onto the target; three trail stages") {
	const StrategicLookConfig c;
	StrategicLaunch e;
	e.x = 680.0f;
	FlightPlan p;
	p.hit = p.ends = 477 * STEP;
	const FlightPoint a = MissileAt(c, e, p, 200 * STEP, FLAT), b = MissileAt(c, e, p, 300 * STEP, FLAT), d = MissileAt(c, e, p, 440 * STEP, FLAT);
	KT1_CHECK(a.phase == FlightPhase::Climb && Near(a.pos.x, 0.0f));
	KT1_CHECK(b.phase == FlightPhase::Arc && Near(b.pos.y, 915.0f, 1.0f));
	KT1_CHECK(d.pos.x > 600.0f && d.pos.y < b.pos.y);
	KT1_CHECK(Near(MissileAt(c, e, p, p.hit, FLAT).pos.x, 680.0f, 0.1f));
	KT1_CHECK_EQ(TrailStage(c, p, 0.0f), 1);
	KT1_CHECK_EQ(TrailStage(c, p, 160 * STEP), 3);
}

KT1_CASE("STW-CRUISE-SPEED", "owner bug nuke speed: the level leg flies at the original's 30 map units a second, not a share of the flight") {
	const StrategicLookConfig c;
	StrategicLaunch e;
	e.x = 4000.0f;                    // 500 map units
	FlightPlan p;
	p.hit = p.ends = 12.0f + 500.0f / 30.0f;   // the simulation's lift and cruise speed (silo.lua strategic_lift, strategic_speed)
	const FlightPoint a = MissileAt(c, e, p, 12.0f, FLAT), b = MissileAt(c, e, p, 20.0f, FLAT);
	KT1_CHECK(Near(a.pos.y, b.pos.y, 0.1f));
	KT1_CHECK(Near((b.pos.x - a.pos.x) / 8.0f, 240.0f, 2.0f));
	const FlightPoint r = MissileAt(c, e, p, 7.5f, FLAT);
	KT1_CHECK(r.phase == FlightPhase::Climb && Near(r.pos.y, 675.0f, 1.0f));
}

KT1_CASE("STW-PLAN-INTERCEPT", "a known intercept: drawn liftoff 1.5 s before it, the interceptor meets it, nothing after") {
	const StrategicLookConfig c;
	StrategicLaunch e = Ev();
	e.interceptStep = 390;
	const FlightPlan p = PlanFlight(c, e, STEP);
	const float t = 390 * STEP;
	KT1_CHECK(Near(p.liftoff, 345 * STEP));
	const FlightPoint m = MissileAt(c, e, p, t, FLAT);
	KT1_CHECK(m.phase != FlightPhase::None && m.pos.y > 0.0f);
	KT1_CHECK(MissileAt(c, e, p, 391 * STEP, FLAT).phase == FlightPhase::None);
	const FlightPoint i = InterceptorAt(p, {4000.0f, 0.0f, 1000.0f}, m.pos, t);
	KT1_CHECK(Near(i.pos.x, m.pos.x, 0.5f) && Near(i.pos.y, m.pos.y, 0.5f) && Near(i.pos.z, m.pos.z, 0.5f));
	e.interceptStep = 310;
	const FlightPlan early = PlanFlight(c, e, STEP);
	KT1_CHECK(early.liftoff >= 10.0f && early.liftoff < 310 * STEP);
}

KT1_CASE("STW-INTERCEPTOR-DRAWN", "on its pad at launch; on the drawn missile where the simulation meets it") {
	const StrategicLookConfig c;
	StrategicLaunch e;
	e.x = 4000.0f;
	e.launchStep = 111;
	e.hitStep = 600;
	const FlightPlan p = PlanFlight(c, e, STEP);
	const float t = 400 * STEP;
	float sx = 0.0f, sz = 0.0f;
	SimMissileAt(e, t, STEP, sx, sz);
	const Vec3 m = MissileAt(c, e, p, t, FLAT).pos;
	const Vec3 a = InterceptorDrawn(c, e, p, 3000.0f, 600.0f, 700.0f, 0.0f, t, STEP, FLAT);
	const Vec3 b = InterceptorDrawn(c, e, p, sx, sz, 700.0f, 2.0f, t, STEP, FLAT);
	KT1_CHECK(Near(a.x, 3000.0f) && Near(a.z, 600.0f) && Near(a.y, 0.0f));
	KT1_CHECK(Near(b.x, m.x) && Near(b.y, m.y) && Near(b.z, m.z));
	const float own[2] = {sx - 500.0f, 40.0f};   // a missile on its own path is met where the simulation has it
	const Vec3 d = InterceptorDrawn(c, e, p, own[0], own[1], 700.0f, 2.0f, t, STEP, FLAT, own);
	KT1_CHECK(Near(d.x, m.x) && Near(d.y, m.y) && Near(d.z, m.z));
	const Vec3 tube{0.0f, 12.0f, 11.0f};   // out of its tube; on its simulated path once it has climbed, and at the hit at any age
	const Vec3 out = InterceptorDrawn(c, e, p, 3000.0f, 600.0f, 700.0f, 0.0f, t, STEP, FLAT, nullptr, &tube);
	KT1_CHECK(Near(out.x, a.x) && Near(out.y, a.y + 12.0f) && Near(out.z, a.z + 11.0f));
	const Vec3 up = InterceptorDrawn(c, e, p, 3000.0f, 600.0f, 700.0f, c.interceptor_climb_s, t, STEP, FLAT, nullptr, &tube);
	const Vec3 same = InterceptorDrawn(c, e, p, 3000.0f, 600.0f, 700.0f, c.interceptor_climb_s, t, STEP, FLAT);
	KT1_CHECK(up.x == same.x && up.y == same.y && up.z == same.z);
	const Vec3 met = InterceptorDrawn(c, e, p, sx, sz, 700.0f, 0.0f, t, STEP, FLAT, nullptr, &tube);
	KT1_CHECK(Near(met.x, m.x) && Near(met.y, m.y) && Near(met.z, m.z));
}

KT1_CASE("STW-INTERCEPTOR-TUBE", "an interceptor leaves along its tilted tube, and three tubes fire in turn") {
	const StrategicLookConfig c;
	StrategicLaunch e;
	e.x = 4000.0f;
	e.launchStep = 111;
	e.hitStep = 600;
	const FlightPlan p = PlanFlight(c, e, STEP);
	const float t = 400 * STEP;
	const Vec3 tube{0.0f, 15.0f, 6.3f}, tilted{0.0f, 0.848f, 0.53f}, up{0.0f, 1.0f, 0.0f};
	const auto at = [&](float age, const Vec3* way) { return InterceptorDrawn(c, e, p, 3000.0f, 600.0f, 700.0f, age, t, STEP, FLAT, nullptr, &tube, way); };
	const Vec3 a = at(0.0f, &tilted), b = at(0.01f, &tilted);
	KT1_CHECK(Near(a.y, 15.0f) && Near(a.z, 606.3f) && Near(b.x, a.x));
	KT1_CHECK(Near(std::atan2(b.z - a.z, b.y - a.y), std::atan2(tilted.z, tilted.y), 0.06f));   // 3 degrees
	for (const float age: {0.1f, 0.3f, c.interceptor_climb_s}) {   // a tube that stands up: as without one
		const Vec3 s = at(age, &up), none = at(age, nullptr);
		KT1_CHECK(s == none);
	}
	KT1_CHECK(at(c.interceptor_climb_s, &tilted) == at(c.interceptor_climb_s, nullptr));   // on its path once it has climbed
	const Vec3 level{0.0f, 0.0f, 1.0f};
	KT1_CHECK(at(0.1f, &level) == at(0.1f, nullptr));
	const std::vector<float> more = {2.0f, -4.0f, -2.0f, -4.0f};
	KT1_CHECK(TubeOff(more, 0, 0.0f, 1.0f) == Vec3{} && TubeOff(more, 3, 0.0f, 1.0f) == Vec3{} && TubeOff({}, 5, 0.0f, 1.0f) == Vec3{});
	const Vec3 one = TubeOff(more, 1, 0.0f, 1.0f), two = TubeOff(more, 5, 0.0f, 1.0f), turned = TubeOff(more, 1, 1.0f, 0.0f);
	KT1_CHECK(one.x == -2.0f && one.z == -4.0f && two.x == 2.0f && two.z == -4.0f && turned.x == -4.0f && turned.z == 2.0f);
}

KT1_CASE("STW-ALLOWED", "warnings, marker and missile always; the rest follow the switches and reduce motion") {
	const EffectSwitches guard = {false, false, false, false, false};
	for (const auto e: {StrategicEffect::Warning, StrategicEffect::Marker, StrategicEffect::Missile}) KT1_CHECK(Allowed(e, guard));
	for (const auto e: {StrategicEffect::Ring, StrategicEffect::Crater, StrategicEffect::Shake}) KT1_CHECK(!Allowed(e, guard));
	EffectSwitches s;
	s.lights = false;
	KT1_CHECK(!Allowed(StrategicEffect::Flash, s) && Allowed(StrategicEffect::Crater, s) && Allowed(StrategicEffect::Trail, s));
	s.lights = s.reduceMotion = true;
	KT1_CHECK(!Allowed(StrategicEffect::Shake, s) && !Allowed(StrategicEffect::Flash, s) && Allowed(StrategicEffect::Ring, s));
	s = {};
	s.shake = false;
	KT1_CHECK(!Allowed(StrategicEffect::Shake, s));
}

KT1_CASE("STW-SHAKE", "strongest at the impact, gone beyond its reach and time") {
	KT1_CHECK(Near(ShakeAt(0.0f, 0.0f, 28.0f, 4500.0f, 1.6f), 28.0f));
	const float at = ShakeAt(2000.0f, 0.0f, 28.0f, 4500.0f, 1.6f);
	KT1_CHECK(at > 0.0f && at < 28.0f);
	KT1_CHECK(Near(ShakeAt(4501.0f, 0.0f, 28.0f, 4500.0f, 1.6f), 0.0f) && Near(ShakeAt(0.0f, 1.6f, 28.0f, 4500.0f, 1.6f), 0.0f));
	KT1_CHECK(Near(ShakeAt(2250.0f, 0.0f, 28.0f, 4500.0f, 1.6f, true), 14.0f));  // stacked phases are linear
}

KT1_CASE("STW-LAUNCH-PARTS", "the order's part of a launch starts at the order and is dropped once the missile has left; the lift-off's part waits") {
	const StrategicLookConfig c;
	const FlightPlan p = PlanFlight(c, Ev(), STEP);
	KT1_CHECK(p.order < p.liftoff);
	KT1_CHECK(!PartDue(p, LaunchPart::Order, p.order - STEP) && PartDue(p, LaunchPart::Order, p.order));
	KT1_CHECK(!PartDue(p, LaunchPart::Order, p.liftoff + STEP));
	KT1_CHECK(!PartDue(p, LaunchPart::Liftoff, p.liftoff - STEP) && PartDue(p, LaunchPart::Liftoff, p.liftoff));
	FlightPlan now;     // no wait: both at once
	now.order = now.liftoff = 1.0f;
	KT1_CHECK(PartDue(now, LaunchPart::Order, 1.0f) && PartDue(now, LaunchPart::Liftoff, 1.0f));
}

KT1_CASE("STW-LAUNCH-GLOW", "a class without lights of its own keeps the three old ones, all on") {
	const LaunchGlow g;
	KT1_CHECK(Near(g.ring[1], 0.7f) && Near(g.ring[2], 0.4f) && Near(g.lift[1], 0.75f) && Near(g.lift[2], 0.45f));
	KT1_CHECK(Near(g.head[1], 0.97f) && Near(g.head[2], 0.92f));
	KT1_CHECK(g.ring[3] == 1.0f && g.lift[3] == 1.0f && g.head[3] == 1.0f);
}

KT1_CASE("STW-CLASS-OF", "each launcher flies its own faction's missile: the look's classes stand in the pack's order a, y, x, z") {
	LargeLook look;
	for (const char* name: {"A", "B", "C", "D", "E", "F", "G", "H"}) look.classes[name];
	const auto is = [&](const KT1::Core::Ident::Unit& launcher, const char* name) { return look.ClassOf(launcher) == &look.classes.at(name); };
	KT1_CHECK(is(Is("T3-BLD-SML"), "A") && is(Is("T3-BLD-SML", Race::Grey), "B") && is(Is("T3-BLD-SML", Race::Arachnid), "C") && is(Is("T3-BLD-SML", Race::Hadean), "D"));
	KT1_CHECK(is(Is("T3-NAV-MSLSUB"), "E") && is(Is("T3-NAV-MSLSUB", Race::Grey), "F") && is(Is("T3-NAV-MSLSUB", Race::Arachnid), "G") && is(Is("T3-NAV-BATT", Race::Hadean), "H"));
	KT1_CHECK(is(Is("T0-LAND-CMD"), "E"));                                                // the commander's nuke is the submarine's missile
	KT1_CHECK(look.ClassOf({}) == nullptr && look.ClassOf(Is("T0-LAND-CMD", Race::Grey)) == nullptr);
}

KT1_CASE("STW-SHOT-OF", "a defence's shot has its race's look, by the unit table; the plain one without a row") {
	LargeLook look;
	look.shots['x'] = {.beam = true, .hit = "burn"};
	KT1_CHECK(look.ShotOf(Is("T2-BLD-TMD", Race::Arachnid)).beam && look.ShotOf(Is("T2-NAV-CRUISER", Race::Arachnid)).hit == "burn");
	KT1_CHECK(!look.ShotOf(Is("T2-BLD-TMD")).beam && look.ShotOf({}).hit.empty());
}

KT1_CASE("STW-MISSILE-OF", "a launcher's missile has its model by kind: a submarine flies two") {
	LargeLook look;
	look.missiles[{MissileKind::Strategic, "t3_nav_strikesub_a"}] = {.model = "shots/a_nuke.s3o", .scale = 0.286f, .cutoff = 0.0f};
	look.missiles[{MissileKind::Tactical, "t3_nav_strikesub_a"}] = {.model = "shots/a_tac_missile.s3o", .scale = 0.75f, .cutoff = 1840.0f};
	KT1_CHECK(look.MissileOf(MissileKind::Strategic, "t3_nav_strikesub_a")->model == "shots/a_nuke.s3o");
	KT1_CHECK(look.MissileOf(MissileKind::Tactical, "t3_nav_strikesub_a")->cutoff == 1840.0f);
	KT1_CHECK(look.MissileOf(MissileKind::Interceptor, "t3_nav_strikesub_a") == nullptr);
	KT1_CHECK(look.MissileOf(MissileKind::Strategic, "") == nullptr);
	KT1_CHECK(!MissileLook{}.Told() && MissileLook{.launch = "flash"}.Told());   // T3-SABM-Z has no model, only effects
}
