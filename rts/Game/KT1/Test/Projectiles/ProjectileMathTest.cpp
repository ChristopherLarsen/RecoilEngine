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

KT1_CASE("PRJ-ARCPITCH", "CMB-014 v4 R2, PARITY:BAL-ARC: the speed is given and the angle solved: 14/s under 4.9/s^2 at 30 away") {
	constexpr float DEG = 3.14159265f / 180;
	const auto high = ArcPitch(T, 14, 4.9f, 30, 0, true), low = ArcPitch(T, 14, 4.9f, 30, 0, false);
	KT1_CHECK(high && Near(*high / DEG, 65.70f, 0.05f));
	KT1_CHECK(low && Near(*low / DEG, 24.30f, 0.05f));
	KT1_CHECK(ArcPitch(T, 14, 4.9f, 39.9f, 0, true) && !ArcPitch(T, 14, 4.9f, 41, 0, true));   // the reach is v^2 / g = 40
	const auto up = ArcPitch(T, 14, 4.9f, 20, 5, true);   // a target 5 higher: the path passes through it
	KT1_CHECK(up.has_value());
	const float t = 20 / (14 * std::cos(*up));
	KT1_CHECK(Near(14 * std::sin(*up) * t - 4.9f * t * t / 2, 5, 0.01f));
}

KT1_CASE("PRJ-SHELL-ARCS", "CMB-014-A, CMB-014-B, CMB-014-E, CMB-014-K (v4): 20/s under 6/s^2 at 30, 15 and 45 away; at 80 there is no arc") {
	struct Row { float d, deg, seconds, peak; };
	for (const Row& r : {Row{30, 76.6f, 6.49f, 31.6f}, Row{15, 83.5f, 6.62f, 32.9f}, Row{45, 68.8f, 6.21f, 29.0f}}) {
		const ShellAim a = AimHighShell(T, V3{}, V3{r.d, 0, 0}, V3{}, 20, 0, 6, 0.1f);
		const float up = 20 * std::sin(a.pitch);
		KT1_CHECK(a.ok && Near(a.pitch * 180 / 3.14159265f, r.deg, 0.1f) && a.point.x == r.d && a.hx == 1);
		KT1_CHECK(Near(2 * up / 6, r.seconds, 0.02f) && Near(up * up / 12, r.peak, 0.1f));
	}
	KT1_CHECK(!AimHighShell(T, V3{}, V3{80, 0, 0}, V3{}, 20, 0, 6, 0.1f).ok);
}

KT1_CASE("PRJ-SHORT-SHOT", "PARITY:BAL-MV: closer than the reduce distance the speed falls with the root of the distance over it") {
	KT1_CHECK(Near(ShortShotSpeed(14, 7, 28), 7, 1e-5f));
	KT1_CHECK(ShortShotSpeed(14, 30, 28) == 14 && ShortShotSpeed(14, 7, 0) == 14);
	// at 7 away the slowed shell needs 67.8 degrees where the full speed one would need 85
	const ShellAim a = AimHighShell(T, V3{}, V3{7, 0, 0}, V3{}, 14, 28, 4.9f, 0.1f);
	KT1_CHECK(a.ok && Near(std::sin(2 * a.pitch), 4.9f * 7 / 49, 1e-4f) && a.pitch > 3.14159265f / 4);
}

KT1_CASE("PRJ-SHELL-LIFE", "a high shell lands within its life, also when the barrel was level at the shot") {
	// the T1 mortar: 14 a second, reduce distance 28, gravity 4.9 (map units), at each distance it can fire
	for (float d = 5; d <= 30; d += 1) {
		const ShellAim a = AimHighShell(T, V3{}, V3{d, 0, 0}, V3{}, 14, 28, 4.9f, 0.1f);
		KT1_CHECK(a.ok);
		const float v = ShortShotSpeed(14, d, 28), flight = 2 * v * std::sin(a.pitch) / 4.9f;
		KT1_CHECK(flight < SHELL_LIFE_S);
		KT1_CHECK(flight > 2 * d / v);   // the old life from a level barrel was too short
	}
}

KT1_CASE("PRJ-SHORT-SHOT-LOW", "PARITY:BAL-MV, CMB-014 v5 R2b: a low shell slows down near too, and still lands on its point") {
	// the original's T2 artillery: 27.8 a second, reduce distance 115, gravity 4.9 (map units); stepped as CProjectile::Update does
	constexpr float V = 27.8f, REDUCE = 115, G = 4.9f, DT = 1.0f / 30;
	KT1_CHECK(Near(ShortShotSpeed(V, 60, REDUCE), 20.08f, 0.01f));
	KT1_CHECK(ShortShotSpeed(V, 115, REDUCE) == V && ShortShotSpeed(V, 0, REDUCE) == V);
	KT1_CHECK(Near(ShortShotSpeed(V, 28.75f, REDUCE), 13.9f, 1e-3f));   // CMB-014-L: a quarter of the distance, half the speed
	for (const float d : {20.0f, 28.75f, 60.0f, 100.0f, 115.0f}) {
		const float v = ShortShotSpeed(V, d, REDUCE);
		const auto pitch = ArcPitch(T, v, G, d, 0, false);
		KT1_CHECK(pitch && Near(*pitch, 0.5f * std::asin(G * REDUCE / (V * V)), 1e-3f));   // the speed's rule keeps one angle near
		if (!pitch) continue;
		const float vx = v * std::cos(*pitch);
		float x = 0, y = 0, vy = v * std::sin(*pitch);
		do { const float was = vy; vy -= G * DT; x += vx * DT; y += (was + vy) / 2 * DT; } while (y > 0);
		KT1_CHECK(Near(x, d, vx * DT + 0.01f));
	}
	// full speed at 60 leaves flatter and gets there sooner than the slowed shell
	const auto fast = ArcPitch(T, V, G, 60, 0, false), slow = ArcPitch(T, ShortShotSpeed(V, 60, REDUCE), G, 60, 0, false);
	KT1_CHECK(fast && slow && *fast < *slow);
	// up a slope of 0.4 the slowed shell has no arc, where the full speed one has
	KT1_CHECK(ArcReaches(V, -G, 60, 24) && !ArcReaches(ShortShotSpeed(V, 60, REDUCE), -G, 60, 24));
	KT1_CHECK(ArcReaches(ShortShotSpeed(V, 60, REDUCE), -G, 60, 0));
}

KT1_CASE("PRJ-NO-ARC", "PARITY:BAL-ARC: up a slope a shell at full speed can lack an arc inside the gun's range; on the flat and up a gentle slope it has one") {
	constexpr float G = -4.9f;                                          // map units (8 elmos) and seconds
	KT1_CHECK(ShortShotSpeed(25, 93.75f, 90) == 25);                    // t4_land_mega_a (UEL0401), a target 750 elmos off: not slowed
	KT1_CHECK(ArcReaches(25, G, 93.75f, 0) && ArcReaches(25, G, 93.75f, 0.3f * 93.75f - 2));
	KT1_CHECK(!ArcReaches(25, G, 93.75f, 0.4f * 93.75f - 2));           // up 21.8 degrees, the muzzle 2 above the ground
	KT1_CHECK(ArcReaches(12.8f, G, 25, 0) && ArcReaches(12.8f, G, 25, 0.15f * 25));   // t2_land_bot_a's second gun (DEL0204), 200 elmos
	KT1_CHECK(!ArcReaches(12.8f, G, 25, 0.4f * 25));
}

KT1_CASE("PRJ-SHELL-LEAD", "PARITY:BAL-LEAD: the flight time and the led place are found in turn, height too; a still target is aimed at") {
	const V3 tv{0, 0.2f, 1};
	const ShellAim a = AimHighShell(T, V3{}, V3{25, 0, 0}, tv, 14, 0, 4.9f, 0.1f);
	KT1_CHECK(a.ok && a.point.x == 25 && a.point.y > 0);
	const float t = std::sqrt(a.point.x * a.point.x + a.point.z * a.point.z) / (14 * std::cos(a.pitch));
	KT1_CHECK(Near(a.point.z, t, 0.11f) && Near(a.point.y, 0.2f * t, 0.03f));   // where it is when the shell arrives
	KT1_CHECK(Near(14 * std::sin(a.pitch) * t - 4.9f * t * t / 2, a.point.y, 0.02f));
	const ShellAim still = AimHighShell(T, V3{}, V3{25, 0, 0}, V3{}, 14, 0, 4.9f, 0.1f);
	KT1_CHECK(still.ok && still.point.z == 0 && still.hz == 0);
	// led out of reach: no arc
	KT1_CHECK(!AimHighShell(T, V3{}, V3{39, 0, 0}, V3{3, 0, 0}, 14, 0, 4.9f, 0.1f).ok);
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

KT1_CASE("PRJ-STEER", "CMB-005 R2, R4: turn rate cap, zigzag scale") {
	const V3 r = Rotate(T, V3{1, 0, 0}, V3{0, 0, 1}, 0.1f);
	KT1_CHECK(Near(std::atan2(r.z, r.x), 0.1f, 1e-5f) && r.y == 0);
	const V3 same = Rotate(T, V3{1, 0, 0}, V3{0.99f, 0, 0.141f}, 0.5f);
	KT1_CHECK(same.x == 0.99f);
	KT1_CHECK_EQ(ZigScale(20, 5), 0.25f);
	KT1_CHECK_EQ(ZigScale(20, 50), 1.0f);
}

KT1_CASE("PRJ-TURN-EXACT", "PARITY:BAL-TRACK: a guided shot turns by its whole turn rate whatever the angle left, even with its target straight behind") {
	for (const float away : {0.5f, 1.5f, 2.5f, 3.1f}) {
		const V3 r = Rotate(T, V3{1, 0, 0}, V3{std::cos(away), 0, std::sin(away)}, 0.3f);
		KT1_CHECK(Near(std::atan2(r.z, r.x), 0.3f, 1e-4f));
	}
	const V3 back = Rotate(T, V3{1, 0, 0}, V3{-1, 0, 0}, 0.3f);
	KT1_CHECK(Near(back.x, std::cos(0.3f), 1e-5f) && Near(std::fabs(back.z), std::sin(0.3f), 1e-5f) && back.y == 0);
	const V3 up = Rotate(T, V3{0, 1, 0}, V3{0, -1, 0}, 0.3f);
	KT1_CHECK(Near(up.y, std::cos(0.3f), 1e-5f));
}

KT1_CASE("PRJ-TURN-KEEP", "PARITY:BAL-TRACK: three steps' turn keeps what one original tick's does, the cosine of the whole turn") {
	const V3 a{1, 0, 0}, b{std::cos(0.1f), 0, std::sin(0.1f)};
	const float k = TurnKeep(T, a, b, 3);
	KT1_CHECK(Near(k * k * k, std::cos(0.3f), 1e-4f));
	KT1_CHECK_EQ(TurnKeep(T, a, a, 3), 1.0f);
	KT1_CHECK_EQ(TurnKeep(T, a, V3{0, 0, 1}, 3), 0.0f);
}

KT1_CASE("PRJ-UNDER-NOSE", "PARITY:BAL-WATER: an aim behind the nose is taken level; the rise fades over the last map unit below the surface") {
	const V3 n{1, 0, 0};
	const V3 behind = LevelIfBehind(n, V3{-0.6f, 0.8f, 0}), ahead = LevelIfBehind(n, V3{0.6f, 0.8f, 0});
	KT1_CHECK(Near(behind.x, -1, 1e-5f) && behind.y == 0 && ahead.y == 0.8f);
	const V3 rise{0.6f, 0.8f, 0};
	KT1_CHECK_EQ(FlattenUnderSurface(rise, -8, 8).y, 0.8f);     // over a map unit along the nose
	const V3 f = FlattenUnderSurface(rise, -3.2f, 8);           // half a map unit along it: half the rise
	KT1_CHECK(Near(f.y / f.x, 0.4f / 0.6f, 1e-4f));
	KT1_CHECK_EQ(FlattenUnderSurface(V3{0.6f, -0.8f, 0}, -1, 8).y, -0.8f);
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
