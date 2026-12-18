/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Ballistics core cases: paths step by step against reference values worked from the original's formulas
// (docs/parity/ballistics.md). Units per sim step: a 14/s shell is 1.4, gravity 4.9/s^2 is 0.049.

#include <cmath>

#include "Game/KT1/Core/Ballistics/Ballistics.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Ballistics;
bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }
const Trig T{[](float a) { return std::sin(a); }, [](float a) { return std::cos(a); }, [](float a) { return std::atan(a); }};
constexpr float DEG = 3.14159265f / 180;
constexpr float V = 1.4f, G = 0.049f;   // T1 artillery: 14/s, gravity 4.9/s^2
float Flat(float, float) { return 0; }
} // namespace

KT1_CASE("BAL-ARC-HIGH", "T1 artillery at 30: the high root is 65.7 degrees and the shell lands 30 away") {
	const auto p = SolveArc(T, V, G, 30, 0, true);
	KT1_CHECK(p && Near(*p / DEG, 65.70f, 0.05f));
	const Path path = Fly(Vec{0, 0.001f, 0}, LaunchVelocity(T, V, *p, 1, 0), G, Flat, 400);
	KT1_CHECK(path.hit && Near(path.impact.x, 30, 0.1f));
	// the trapezoid step is exact for constant gravity: step 10 sits on the parabola
	const Vec v0 = LaunchVelocity(T, V, *p, 1, 0);
	KT1_CHECK(Near(path.points[10].y, 0.001f + v0.y * 10 - G * 100 / 2, 1e-3f));
}

KT1_CASE("BAL-ARC-LOW", "the low root at 30 is 24.3 degrees; same reach as the high one") {
	const auto p = SolveArc(T, V, G, 30, 0, false);
	KT1_CHECK(p && Near(*p / DEG, 24.30f, 0.05f));
	const Path path = Fly(Vec{0, 0.001f, 0}, LaunchVelocity(T, V, *p, 1, 0), G, Flat, 400);
	KT1_CHECK(path.hit && Near(path.impact.x, 30, 0.1f));
}

KT1_CASE("BAL-ARC-OUT", "past the reach (v^2/g = 40) there is no arc") {
	KT1_CHECK(!SolveArc(T, V, G, 41, 0, true));
}

KT1_CASE("BAL-MV", "below the reduce distance the speed falls with sqrt(d / reduce)") {
	KT1_CHECK(Near(ReducedSpeed(V, 7, 28), V * 0.5f, 1e-5f));
	KT1_CHECK(Near(ReducedSpeed(V, 30, 28), V, 1e-6f));
}

KT1_CASE("BAL-LEAD", "lead on a moving target: iterated flight time converges and the shell meets the target") {
	const Vec tv{0, 0, 0.1f};   // 1/s across the line
	const Aim a = AimShell(T, Vec{0, 0, 0}, Vec{25, 0, 0}, tv, V, 0, G, true, true, 10, 1);
	KT1_CHECK(a.ok);
	KT1_CHECK(Near(a.point.z, tv.z * a.steps, 0.15f));   // aimed where the target will be
	const Path path = Fly(Vec{0, 0.001f, 0}, LaunchVelocity(T, a.speed, a.pitch, a.hx, a.hz), G, Flat, 400);
	KT1_CHECK(path.hit);
	const float tz = tv.z * static_cast<float>(path.steps);
	KT1_CHECK(Near(path.impact.x, 25, 0.2f) && Near(path.impact.z, tz, 0.3f));
}

KT1_CASE("BAL-BLOCK", "a ridge between shooter and target stops a low shot on its face") {
	auto ridge = [](float x, float) { return (x > 12 && x < 14) ? 5.0f : 0.0f; };
	const auto p = SolveArc(T, V, G, 30, 0, false);
	const Path path = Fly(Vec{0, 0.001f, 0}, LaunchVelocity(T, V, *p, 1, 0), G, ridge, 400);
	KT1_CHECK(path.hit && path.impact.x > 11.9f && path.impact.x < 14 && path.impact.y <= 5.01f);
	const auto h = SolveArc(T, V, G, 30, 0, true);   // the high arc clears it
	const Path over = Fly(Vec{0, 0.001f, 0}, LaunchVelocity(T, V, *h, 1, 0), G, ridge, 400);
	KT1_CHECK(over.hit && Near(over.impact.x, 30, 0.1f));
}

KT1_CASE("BAL-FR", "firing randomness: pitch then heading, each a normal draw times the degrees") {
	float seq[] = {0.75f, 0.5f};   // u = 0.5, w = 0: s = 0.25
	int i = 0;
	auto uni = [&] { return seq[i++ % 2]; };
	Gauss g;
	const Jitter j = FiringJitter(g, uni, 0, 0, 1.0f);
	const float m = std::sqrt(-2 * std::log(0.25f) / 0.25f);
	KT1_CHECK(Near(j.pitch / DEG, 0.5f * m, 1e-4f) && Near(j.heading, 0, 1e-6f));
	KT1_CHECK(i == 2);   // one pair drawn, the second value kept for the heading
}

KT1_CASE("BAL-TOL", "tolerance is checked on yaw and on pitch; yaw-only weapons skip pitch") {
	KT1_CHECK(!OnTarget(0, 3 * DEG, 0, 0, 2, false));
	KT1_CHECK(OnTarget(0, 3 * DEG, 0, 0, 2, true));
	KT1_CHECK(!OnTarget(3 * DEG, 0, 0, 0, 2, true));
	KT1_CHECK(OnTarget(1 * DEG, 1.5f * DEG, 0, 0, 2, false));
	KT1_CHECK(std::fabs(ClampAxis(1.0f, 0, 0.5f) - 0.5f) < 1e-5f);
	KT1_CHECK(std::fabs(ClampAxis(1.0f, 0, PI) - 1.0f) < 1e-5f);
	KT1_CHECK(std::fabs(Slew(0, 1.0f, 0.1f) - 0.1f) < 1e-6f);
	KT1_CHECK(std::fabs(AngleDiff(0, 7.0f) - (7.0f - 2 * PI)) < 1e-5f);   // synced wrap, no fmod
}

KT1_CASE("BAL-BARREL", "the shell leaves along the barrel unless the weapon asks for the firing solution") {
	const Dir barrel{20 * DEG, 0}, solution{22 * DEG, 0};
	KT1_CHECK(LaunchDir(barrel, solution, false).pitch == barrel.pitch);
	KT1_CHECK(LaunchDir(barrel, solution, true).pitch == solution.pitch);
	const Vec bv{0.6f, 0.8f, 0}, sv{0, 3, 4};
	const Vec a0 = LaunchAxis(bv, sv, LaunchMode::Barrel);
	KT1_CHECK(a0.x == 0.6f && a0.y == 0.8f);                       // PARITY:BAL-BARREL: muzzle axis, not the solution
	const Vec a1 = LaunchAxis(bv, sv, LaunchMode::Solution);
	KT1_CHECK(std::fabs(a1.y - 0.6f) < 1e-6f && std::fabs(a1.z - 0.8f) < 1e-6f);
	KT1_CHECK(LaunchAxis(bv, Vec{}, LaunchMode::Solution).x == 0.6f);   // no solution: keep the barrel
	KT1_CHECK(LaunchAxis(bv, sv, LaunchMode::StraightDown).y == -1);
	const Vec v = DirVelocity(T, V, barrel);
	KT1_CHECK(std::fabs(v.y - V * std::sin(20 * DEG)) < 1e-5f && std::fabs(v.x) < 1e-6f);
}

KT1_CASE("BAL-HIT", "segment-sphere sweep with the 1% extension; tiny steps use radius + 1") {
	const auto t = SweepSphere(Vec{0, 0, 0}, Vec{10, 0, 0}, Vec{5, 0, 0}, 1);
	KT1_CHECK(t && std::fabs(*t - 0.4f) < 1e-4f);
	KT1_CHECK(!SweepSphere(Vec{0, 0, 0}, Vec{10, 0, 0}, Vec{5, 2, 0}, 1));
	KT1_CHECK(SweepSphere(Vec{0, 0, 0}, Vec{10.05f, 0, 0}, Vec{11, 0, 0}, 1).has_value());   // reached by the extension
	KT1_CHECK(SweepSphere(Vec{5, 0, 0}, Vec{5.001f, 0, 0}, Vec{6.8f, 0, 0}, 1).has_value());  // tiny step: radius 2
	KT1_CHECK(HitsProjectile(Vec{0, 0, 0}, Vec{1, 0, 0}, Vec{1, 0, 0}));
	KT1_CHECK(!HitsProjectile(Vec{0, 0, 0}, Vec{1.3f, 0, 0}, Vec{1, 0, 0}));
}

KT1_CASE("BAL-BOMB", "PARITY:BAL-BOMB: release point from the fall; inside the threshold release; 1-2x only once the point is passed and the target is >= 0.866 ahead") {
	// level flight at 2 per tick, 20 up, gravity 0.1 per tick^2: fall time 20 ticks, release 40 short of the target.
	const auto p = BombDropPoint(Vec{2, 0, 0}, 0.1f, Vec{40, 0, 0}, Vec{0, 20, 0});
	KT1_CHECK(p && std::fabs(p->x) < 1e-3f && std::fabs(p->z) < 1e-6f);
	KT1_CHECK(!BombDropPoint(Vec{2, 0, 0}, 0, Vec{40, 0, 0}, Vec{0, 20, 0}));   // no gravity: no fall time
	const Vec plane{0, 20, 0}, fwd{1, 0, 0}, tgt{40, 0, 0};
	const float H = 0.866f;
	KT1_CHECK(BombRelease(true, 1, 2, plane, fwd, Vec{5, 0, 0}, tgt, 10, H));        // inside the threshold
	KT1_CHECK(!BombRelease(true, 1, 2, plane, fwd, Vec{15, 0, 0}, tgt, 10, H));      // 1-2x, point still ahead
	KT1_CHECK(BombRelease(true, 1, 2, plane, fwd, Vec{-15, 0, 0}, tgt, 10, H));      // 1-2x, passed, target ahead
	KT1_CHECK(!BombRelease(true, 1, 2, plane, fwd, Vec{-15, 0, 0}, Vec{0.8f, 0, 30}, 10, H));   // target 0.8 ahead < 0.866
	KT1_CHECK(BombRelease(true, 1, 2, plane, fwd, Vec{-15, 0, 0}, Vec{0.9f, 0, 30}, 10, H));
	KT1_CHECK(!BombRelease(true, 1, 2, plane, fwd, Vec{-25, 0, 0}, tgt, 10, H));     // 2x or more
	KT1_CHECK(!BombRelease(true, 0.4f, 2, plane, fwd, Vec{5, 0, 0}, tgt, 10, H));    // under a quarter of top speed
	KT1_CHECK(!BombRelease(false, 1, 2, plane, fwd, Vec{5, 0, 0}, tgt, 10, H));
	KT1_CHECK(!BombRelease(true, 1, 2, plane, fwd, std::nullopt, tgt, 10, H));
	const Vec b = BombVelocity(Vec{3, -1, 4}, plane, Vec{0, 0, 10});
	KT1_CHECK(std::fabs(b.x) < 1e-5f && std::fabs(b.z - 5) < 1e-5f && b.y == -1);
}

KT1_CASE("BAL-TRACK", "closed-form intercept at top speed; turning is limited per step") {
	const auto t = InterceptTime(Vec{0, 0, 0}, Vec{10, 0, 0}, Vec{0, 0, 1}, 2);
	KT1_CHECK(t && std::fabs(*t - 5.7735f) < 1e-3f);
	KT1_CHECK(!InterceptTime(Vec{0, 0, 0}, Vec{10, 0, 0}, Vec{3, 0, 0}, 2));
	Vec pos{0, 0, 0}, vel{1, 0, 0}, fwd{1, 0, 0};
	TrackStep(T, pos, vel, fwd, Vec{0, 0, 10}, 0.1f, 0, 0, true);   // nose turns 0.1, velocity projected onto it
	const float c = std::cos(0.1f), s = std::sin(0.1f);
	KT1_CHECK(std::fabs(fwd.x - c) < 1e-5f && std::fabs(fwd.z - s) < 1e-5f);
	KT1_CHECK(std::fabs(vel.x - c * c) < 1e-5f && std::fabs(vel.z - c * s) < 1e-5f && pos.x == vel.x);
	Vec p2{0, 0, 0}, v2{1, 0, 0}, f2{1, 0, 0};
	TrackStep(T, p2, v2, f2, Vec{10, 0, 0.1f}, 0.1f, 5, 2, false);   // within a turn: face the aim; speed capped at 2
	KT1_CHECK(std::fabs(std::sqrt(v2.x * v2.x + v2.z * v2.z) - 2) < 1e-5f && v2.z > 0);
	const Vec lp = LeadPoint(Vec{0, 0, 0}, Vec{10, 0, 0}, Vec{0, 0, 1}, 2);   // two passes, both from the aim point
	KT1_CHECK(std::fabs(lp.x - 10) < 1e-5f && std::fabs(lp.z - 5.59017f) < 1e-4f);
}

KT1_CASE("BAL-LOST", "a shot at a land target keeps its last aim; at an air or sub target it stops steering") {
	TrackState land; land.keepLastAim = KeepLastAimAtLaunch(false);
	TrackState air;  air.keepLastAim = KeepLastAimAtLaunch(true);
	Vec aim; bool lost = false;
	KT1_CHECK(TrackAim(land, true, Vec{5, 0, 5}, aim, lost) && !lost);
	KT1_CHECK(TrackAim(land, false, Vec{}, aim, lost) && lost && aim.x == 5 && !land.tracking);
	KT1_CHECK(TrackAim(land, false, Vec{}, aim, lost) && !lost);   // event fires once
	KT1_CHECK(TrackAim(air, true, Vec{5, 0, 5}, aim, lost));
	KT1_CHECK(!TrackAim(air, false, Vec{}, aim, lost) && lost);
}

KT1_CASE("BAL-WATER", "underwater shots: aim 0.25 and body 0.01 below the surface; steer and nose clipped") {
	KT1_CHECK(std::fabs(ClampAimUnderwater(3, 0) + 0.25f) < 1e-6f && ClampAimUnderwater(-4, 0) == -4);
	KT1_CHECK(std::fabs(ClampPosUnderwater(1, 0) + 0.01f) < 1e-6f && ClampPosUnderwater(-2, 0) == -2);
	KT1_CHECK(std::fabs(ClampAimUnderwater(NAN, 0) + 0.25f) < 1e-6f);
	KT1_CHECK(SteerUnderwater(Vec{-1, 3, 0}, Vec{1, 0, 0}).y == 0 && SteerUnderwater(Vec{1, 3, 0}, Vec{1, 0, 0}).y == 3);
	const float r = std::sqrt(0.5f);
	const Vec n = FlattenNoseUnderwater(Vec{r, r, 0}, -0.5f, 0);   // t = 0.5/r < 1: rise scaled by t
	KT1_CHECK(std::fabs(n.y / n.x - 0.5f / r) < 1e-5f);
	KT1_CHECK(FlattenNoseUnderwater(Vec{r, r, 0}, -5, 0).y == r);   // surface too far: unchanged
}

KT1_CASE("BAL-ZIGZAG", "zig-zag re-rolls every floor(freq*10) ticks and blends by distance over max") {
	KT1_CHECK(ZigZagPeriodSteps(0.25f) == 6 && ZigZagPeriodSteps(1.0f) == 30 && ZigZagPeriodSteps(0.05f) == 0);
	ZigZagState zz; int rolls = 0;
	auto rnd = [&](float, float hi) { ++rolls; return hi; };   // always the top of the range
	Vec st = ZigZagSteer(zz, 0, rnd, Vec{0, 10, 0}, Vec{100, 10, 0}, Vec{100, 0, 0}, 2, 0.5f, 4, 0, -100, false);
	KT1_CHECK(rolls == 3 && zz.nextStep == 15);
	KT1_CHECK(std::fabs(st.x - 6) < 1e-5f && std::fabs(st.y - 2) < 1e-5f && std::fabs(st.z - 2) < 1e-5f);
	ZigZagSteer(zz, 14, rnd, Vec{0, 10, 0}, Vec{100, 10, 0}, Vec{100, 0, 0}, 2, 0.5f, 4, 0, -100, false);
	KT1_CHECK(rolls == 3);   // not yet due
	// near the aim (distance 1, max 2): half the offset
	st = ZigZagSteer(zz, 14, rnd, Vec{0, 10, 0}, Vec{1, 10, 0}, Vec{1, 0, 0}, 2, 0.5f, 4, 0, -100, false);
	KT1_CHECK(std::fabs(st.x - 5) < 1e-5f && std::fabs(st.z - 1) < 1e-5f);
	// a negative offset may not push the point below the ground + 0.5
	ZigZagState low; auto rlo = [](float lo, float) { return lo; };
	st = ZigZagSteer(low, 0, rlo, Vec{0, 1, 0}, Vec{100, 1, 0}, Vec{100, 0, 0}, 2, 0.5f, 4, 0, -100, false);
	KT1_CHECK(std::fabs(st.y - (-0.5f)) < 1e-5f);   // base 1 > ground 0.5: floor 0.5, from y 1
	KT1_CHECK(ZigZagSteer(low, 0, rlo, Vec{}, Vec{1, 0, 0}, Vec{1, 0, 0}, 0, 0.5f, 4, 0, 0, false).x == 1);   // off
}

