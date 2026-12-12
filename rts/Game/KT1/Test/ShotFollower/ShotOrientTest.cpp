/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 shot orientation cases (WVFX-RKT-001 v7, port): Core/ShotFollower's align cap, upright
// rebuild and spin reproject, stepped at an explicit dt (the adapter passes Rate::StepSeconds).

#include "../KT1Test.h"

#include "Game/KT1/Core/ShotFollower/ShotFollowerCore.h"

#include <algorithm>
#include <cmath>

namespace {
using namespace KT1::Core::ShotFollower;

constexpr float DEG2RAD = 0.01745329252f;
constexpr float DT = 1.0f / 30.0f;   // one sim step at 30 Hz
const Vec3 PX{1.0f, 0.0f, 0.0f};
const Vec3 PY{0.0f, 1.0f, 0.0f};
const Vec3 PZ{0.0f, 0.0f, 1.0f};

bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Len(const Vec3& a) { return std::sqrt(Dot(a, a)); }
float AngleDeg(const Vec3& a, const Vec3& b)
{
	const float d = std::max(-1.0f, std::min(1.0f, Dot(a, b) / (Len(a) * Len(b))));
	return std::acos(d) / DEG2RAD;
}
bool IsVec(const Vec3& v, const Vec3& e, float eps = 1e-4f)
{
	return Near(v.x, e.x, eps) && Near(v.y, e.y, eps) && Near(v.z, e.z, eps);
}
bool Orthonormal(const Basis& b)
{
	return Len(b.fwd) > 0.0f && Near(Len(b.fwd), 1.0f, 1e-3f) && Near(Len(b.up), 1.0f, 1e-3f)
		&& Near(Dot(b.fwd, b.up), 0.0f, 1e-3f) && std::isfinite(b.fwd.x + b.fwd.y + b.fwd.z + b.up.x + b.up.y + b.up.z);
}
float CosDegS(float degPerS, float t) { return std::cos(degPerS * DEG2RAD * t); }
} // namespace

KT1_CASE("SHOTT-ORIENT-ALIGN-CAP", "align turns at most turn_rate x dt (363 deg/s: ~12.1 deg a step at 30 Hz), roll carried") {
	Basis basis{PX, PY};
	Vec3 omega{0.0f, 0.0f, 0.0f};
	OrientParams params;   // align on, upright off, turn 363
	StepOrient(basis, omega, PZ, params, DT);
	const float turned = AngleDeg(basis.fwd, PX);
	KT1_CHECK(turned <= 12.2f && turned > 11.0f);   // capped, not the full 90 deg snap
	KT1_CHECK(basis.fwd.z > 0.0f);
	KT1_CHECK(IsVec(basis.up, PY));                 // roll carried: the turn about -Y leaves up
	KT1_CHECK(Orthonormal(basis));
	for (int i = 0; i < 7; ++i) StepOrient(basis, omega, PZ, params, DT);   // 8 steps in all
	KT1_CHECK(AngleDeg(basis.fwd, PZ) <= 5.0f);
	KT1_CHECK(Orthonormal(basis));

	Basis opposed{PX, PY};   // velocity exactly opposed: the +Y fallback axis, finite and capped
	StepOrient(opposed, omega, {-1.0f, 0.0f, 0.0f}, params, DT);
	KT1_CHECK(AngleDeg(opposed.fwd, PX) <= 12.2f);
	KT1_CHECK(Near(opposed.fwd.y, 0.0f));
	KT1_CHECK(Orthonormal(opposed));
}

KT1_CASE("SHOTT-ORIENT-UPRIGHT-SPIN", "spin about the up axis leaves up fixed while fwd and side yaw about it; vertical fwd falls back") {
	Basis basis{PX, PY};
	Vec3 omega = SeedOmega(42, 909.0f, 0.0f);
	KT1_CHECK(Near(Len(omega), 909.0f * DEG2RAD, 0.01f));
	OrientParams params;
	params.velocityAlign = false;
	params.stayUpright = true;
	const Vec3 side0 = SideOf(basis);
	for (int i = 0; i < 3; ++i) StepOrient(basis, omega, PX, params, DT);   // t = 0.1 s, ~90.9 deg of spin
	const Vec3 side = SideOf(basis);
	KT1_CHECK(IsVec(basis.up, PY));   // the spin axis itself does not move
	KT1_CHECK(Near(Dot(side, side0), CosDegS(909.0f, 3.0f * DT), 0.02f));
	KT1_CHECK(Near(Dot(basis.fwd, PX), CosDegS(909.0f, 3.0f * DT), 0.02f));
	KT1_CHECK(Near(side.y, 0.0f) && Near(basis.fwd.y, 0.0f));
	KT1_CHECK(Near(omega.x, 0.0f) && Near(omega.z, 0.0f) && Near(omega.y, 909.0f * DEG2RAD, 0.01f));
	KT1_CHECK(Orthonormal(basis));

	const Basis vert = MakeBasis(PY);   // vertical fwd: quarter-turn about X, finite and orthonormal
	KT1_CHECK(Orthonormal(vert) && IsVec(vert.up, {0.0f, 0.0f, -1.0f}));
	const Basis down = MakeBasis({0.0f, -1.0f, 0.0f});
	KT1_CHECK(Orthonormal(down) && IsVec(down.up, PZ));
	const Basis identity = MakeBasis({0.0f, 0.0f, 0.0f});   // a zero forward is the identity
	KT1_CHECK(IsVec(identity.fwd, PZ) && IsVec(identity.up, PY));
	Basis stepped{PY, {0.0f, 0.0f, -1.0f}};   // the same fallback through a step
	Vec3 still{0.0f, 0.0f, 0.0f};
	StepOrient(stepped, still, PY, params, DT);
	KT1_CHECK(Orthonormal(stepped) && IsVec(stepped.up, {0.0f, 0.0f, -1.0f}));
}

KT1_CASE("SHOTT-ORIENT-FREEZE-REPROJECT", "no align and no spin freezes the seed basis; align reprojects omega onto local fwd") {
	Basis frozen{PX, PY};
	Vec3 none{0.0f, 0.0f, 0.0f};
	OrientParams off;
	off.velocityAlign = false;
	off.stayUpright = false;
	for (int i = 0; i < 3; ++i) StepOrient(frozen, none, PZ, off, DT);   // a 90 deg velocity swing
	KT1_CHECK(IsVec(frozen.fwd, PX) && IsVec(frozen.up, PY));

	const Vec3 ranged = SeedOmega(3, 202.0f, 101.0f);   // seeded speed inside either side of the spread
	const float rangedDeg = Len(ranged) / DEG2RAD;
	KT1_CHECK(rangedDeg >= 100.0f && rangedDeg <= 304.0f);
	const Vec3 again = SeedOmega(3, 202.0f, 101.0f);   // the same id seeds the same omega
	KT1_CHECK(ranged.x == again.x && ranged.y == again.y && ranged.z == again.z);

	Basis basis{PX, PY};
	Vec3 omega = SeedOmega(7, 505.0f, 0.0f);
	OrientParams params;   // align on
	params.turnRateDegS = 363.0f;
	const Vec3 side0 = SideOf(basis);
	StepOrient(basis, omega, PX, params, DT);   // velocity along fwd: align itself does not turn
	KT1_CHECK(Near(omega.x, 0.0f) && Near(omega.y, 0.0f) && Near(omega.z, 505.0f * DEG2RAD, 0.01f));
	for (int i = 0; i < 2; ++i) StepOrient(basis, omega, PX, params, DT);   // t = 0.1 s in all
	const Vec3 side = SideOf(basis);
	KT1_CHECK(IsVec(basis.fwd, PX));   // spin about fwd leaves fwd unchanged
	KT1_CHECK(Near(Dot(side, side0), CosDegS(505.0f, 3.0f * DT), 0.02f));
	KT1_CHECK(Near(side.x, 0.0f));   // side rotated about fwd, in the plane across it
	KT1_CHECK(Near(omega.x, 0.0f) && Near(omega.y, 0.0f) && Near(omega.z, 505.0f * DEG2RAD, 0.01f));
	KT1_CHECK(Orthonormal(basis));
}
