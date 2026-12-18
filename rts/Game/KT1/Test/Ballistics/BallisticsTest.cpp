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
