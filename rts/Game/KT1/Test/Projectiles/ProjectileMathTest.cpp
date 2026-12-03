/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core cases (LUA-FREE S22): cmb_projectiles.lua's arithmetic, values worked by hand.

#include <cmath>

#include "Game/KT1/Core/Projectiles/ProjectileMath.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;
bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }
const Trig T{[](float a) { return std::sin(a); }, [](float a) { return std::cos(a); }, [](float a) { return std::acos(a); },
	[](float a) { return std::atan(a); }, [](float a, float b) { return std::pow(a, b); }, 3.14159265f};
} // namespace

KT1_CASE("PRJ-HIGHARC", "CMB-014 v2 R2: v = sqrt(R g / sin 2 theta); at 45 degrees the shell lands R away") {
	const float g = 0.1f, th = 3.14159265f / 4;
	const Launch l = HighArc(T, 0, 0, 300, 400, g, th);
	KT1_CHECK(Near(l.R, 500, 1e-3f) && Near(l.v, std::sqrt(500 * g), 1e-4f));
	const float steps = 2 * l.vel.y / g;   // time of flight
	KT1_CHECK(Near(std::sqrt(l.vel.x * l.vel.x + l.vel.z * l.vel.z) * steps, 500, 0.05f));
}

KT1_CASE("PRJ-SPREAD", "CMB-014 v2 R3: one error along, one across the line, never past the spread") {
	SpreadResult s = Spread(0, 0, 100, 0, 10, 1.0f, 0.5f);   // along +10, across 0
	KT1_CHECK(Near(s.ax, 110, 1e-4f) && Near(s.az, 0, 1e-4f));
	s = Spread(0, 0, 0, 100, 10, 0.5f, 1.0f);                // along 0, across +10 (to the left of +z: -x)
	KT1_CHECK(Near(s.ax, -10, 1e-4f) && Near(s.az, 100, 1e-4f));
	s = Spread(0, 0, 100, 0, 10, 0.9f, 0.9f);
	KT1_CHECK(s.along * s.along + s.across * s.across <= 100.001f);
}

KT1_CASE("PRJ-LEAD-ARC", "CMB-021 v1: one step of lead by the flight time; a still target is aimed at; low arc in reach") {
	const V3 still = ShellLead(V3{0, 0, 0}, 0, 0, V3{100, 0, 0}, [](float, float& t) { t = 10; return true; });
	KT1_CHECK(still.x == 100);
	const V3 led = ShellLead(V3{0, 0, 2}, 0, 0, V3{100, 0, 0}, [](float R, float& t) { t = R / 5; return true; });
	KT1_CHECK(Near(led.x, 100, 1e-4f) && Near(led.z, 40, 1e-4f));
	const Arc a = LowArc(T, 10, 0.1f, V3{0, 0, 0}, V3{500, 0, 0});
	KT1_CHECK(a.ok && a.theta > 0 && a.theta < 0.4f && Near(a.hx, 1, 1e-6f));
	KT1_CHECK(!LowArc(T, 1, 0.1f, V3{0, 0, 0}, V3{5000, 0, 0}).ok);
}

KT1_CASE("PRJ-STEER", "CMB-005 R2, R4, R3-ahead: turn rate cap, zigzag scale, terrain raised ahead") {
	const V3 r = Rotate(T, V3{1, 0, 0}, V3{0, 0, 1}, 0.1f);
	KT1_CHECK(std::acos(r.x) <= 0.1f && std::acos(r.x) > 0.05f && r.z > 0);   // the Lua interpolates, then normalises: under the cap
	const V3 same = Rotate(T, V3{1, 0, 0}, V3{0.99f, 0, 0.141f}, 0.5f);
	KT1_CHECK(same.x == 0.99f);
	KT1_CHECK_EQ(ZigScale(20, 5), 0.25f);
	KT1_CHECK_EQ(ZigScale(20, 50), 1.0f);
	const V3 aim = ClearAhead(V3{0, 10, 0}, V3{480, 10, 0}, 480, [](float x, float) { return x > 200 && x < 300 ? 60.0f : 0.0f; });
	KT1_CHECK(aim.y == 60 && aim.x > 200 && aim.x < 300);
}

KT1_CASE("PRJ-TORP-CORRIDOR", "CMB-022 v2 R8 torpedo speed; CMB-016 v2 R1 corridor and collision rule") {
	const std::vector<std::pair<float, float>> ramp{{2, 0}, {6, 4}, {10, 8}};
	KT1_CHECK_EQ(TorpSpeed(1, 6, 2, ramp, 8, 30, 100), 3.0f);                  // half way through the stop
	KT1_CHECK(Near(TorpSpeed(4, 6, 2, ramp, 8, 30, 100), 2 * 8.0f / 30, 1e-5f));
	KT1_CHECK(Near(TorpSpeed(20, 6, 2, ramp, 8, 30, 100), 8 * 8.0f / 30, 1e-5f));
	KT1_CHECK_EQ(TorpSpeed(20, 6, 2, ramp, 8, 30, 1), 1.0f);
	KT1_CHECK(OnCorridor(0, 0, 100, 0, 50, 10, 8));
	KT1_CHECK(!OnCorridor(0, 0, 100, 0, 50, 13, 8));
	KT1_CHECK(WantCollide(0, 0) && WantCollide(2, 1) && !WantCollide(1, 0));
}
