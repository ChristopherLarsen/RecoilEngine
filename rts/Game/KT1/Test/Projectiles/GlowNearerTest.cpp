/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core cases: large glows and the ground (Core/Projectiles/GlowNearer.h).

#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Projectiles/GlowNearer.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;
struct Vec {
	float x, y, z;
	Vec(float ax, float ay, float az) : x(ax), y(ay), z(az) {}
};
} // namespace

KT1_CASE("FX-GLOW-UNCUT", "a glow of 640 elmos on the ground, the camera tilted 40 degrees: its lowest corner stays on its line of sight and lies over the ground") {
	constexpr float TILT = 40.0f * 3.14159265f / 180.0f, FAR = 3000.0f, SIZE = 640.0f;
	const Vec eye(0, FAR * std::cos(TILT), FAR * std::sin(TILT));
	const Vec low(0, 12.0f - SIZE * std::sin(TILT), SIZE * std::cos(TILT));   // the middle 12 elmos up, the corner straight down the screen
	KT1_CHECK(low.y < -390.0f);                    // the fault: far under the ground
	const Vec got = Nearer(low, eye, SIZE);
	KT1_CHECK(got.y > 0.0f);
	const float ax = low.y - eye.y, az = low.z - eye.z, bx = got.y - eye.y, bz = got.z - eye.z;
	KT1_CHECK(std::fabs(ax * bz - az * bx) < 1e-3f * FAR * FAR && got.x == 0.0f);   // the same line of sight
}

KT1_CASE("FX-GLOW-WHICH", "large sprites that add light move; smoke, solid rings and small sprites do not; close to the eye it stops half way") {
	const uint8_t glow[4] = {115, 173, 255, 0}, smoke[4] = {82, 79, 74, 102}, faint[4] = {60, 60, 60, 20}, none[4] = {0, 0, 0, 0};
	KT1_CHECK(IsLargeGlow(640, glow) && IsLargeGlow(16, glow) && !IsLargeGlow(15.9f, glow));
	KT1_CHECK(!IsLargeGlow(640, smoke) && IsLargeGlow(640, faint) && IsLargeGlow(640, none));
	KT1_CHECK(NearerShare(640, 3200) == 0.2f && NearerShare(640, 100) == 0.5f && NearerShare(640, 0) == 0.0f);
}
