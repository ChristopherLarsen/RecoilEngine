/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Recoil/RecoilTilt.h, engine-free (03-089): the surface-ship water roll. A sideways recoil impulse leans
// the hull up normal after one step and the wobble settles level with no further impulse; the turn bank banks
// against the turn and saturates at the cap.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Recoil/RecoilTilt.h"
#include "Game/KT1/Core/UnitScript/Locomotion.h"

using namespace KT1::Core::Recoil;

KT1_CASE("WATER-ROLL-SIDE", "a sideways impulse (forward +z) leans the up normal after one Step (x > 0, y < 1); a forward impulse leaves it exactly (0, 1, 0)") {
	Tilt t;
	Add(t, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, BLEND);
	Step(t, DAMPING, STABILITY);
	float n[3];
	UpNormal(t, n);
	KT1_CHECK(n[0] > 0.0f);
	KT1_CHECK(n[1] < 1.0f);
	KT1_CHECK(n[1] > 0.0f);
	KT1_CHECK_EQ(n[2], 0.0f);
	KT1_CHECK(std::fabs(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) - 1.0f) < 1e-6f);

	Tilt f;
	Add(f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 1.0f, BLEND);   // along the forward direction: thrown away
	Step(f, DAMPING, STABILITY);
	float m[3];
	UpNormal(f, m);
	KT1_CHECK_EQ(m[0], 0.0f);
	KT1_CHECK_EQ(m[1], 1.0f);
	KT1_CHECK_EQ(m[2], 0.0f);
}

KT1_CASE("WATER-ROLL-SETTLE", "with no new impulse the up normal is within 1e-4 of (0, 1, 0) after 200 steps") {
	Tilt t;
	Add(t, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, BLEND);
	for (int i = 0; i < 200; ++i)
		Step(t, DAMPING, STABILITY);
	float n[3];
	UpNormal(t, n);
	const float dx = n[0], dy = n[1] - 1.0f, dz = n[2];
	KT1_CHECK(std::sqrt(dx * dx + dy * dy + dz * dz) < 1e-4f);
}

KT1_CASE("WATER-ROCK-WAKE", "03-086 idle ships rock without a wake and submerged hulls show neither") {
	using namespace KT1::Core::UnitAnim;
	using KT1::Core::UnitScript::RockBody;
	using KT1::Core::UnitScript::ShowWake;
	UnitState u;
	u.body = B_ROCK; u.loco = L_WAKE; u.layer = Y_SURFACE;
	KT1_CHECK(RockBody(u) && !ShowWake(u, false) && ShowWake(u, true));
	u.layer = Y_UNDER;
	KT1_CHECK(!RockBody(u) && !ShowWake(u, true));
	u.layer = Y_LAND; u.loco = L_LEGS; u.locoWater = L_WAKE;
	KT1_CHECK(!RockBody(u) && !ShowWake(u, true));
	u.loco = u.locoWater = L_HOVER;   // owner 2026-12-26: a hovering body does not rock, on land or over water
	KT1_CHECK(!RockBody(u));
	u.layer = Y_SURFACE;
	KT1_CHECK(!RockBody(u));
}

KT1_CASE("HOVER-LIFT-ONCE", "the mover's hover height is not raised again by the model's; a hovering model on a ground mover keeps its own") {
	using KT1::Core::UnitScript::HoverLift;
	KT1_CHECK_EQ(HoverLift(0.5f, true), 0.0f);
	KT1_CHECK_EQ(HoverLift(1.02f, false), 1.02f);
}

KT1_CASE("WATER-ROLL-SURFACE", "03-089 turn banking is for a rocking surface ship, excluding submarines and hovercraft") {
	using namespace KT1::Core::UnitAnim;
	using KT1::Core::UnitScript::SurfaceTurn;
	UnitState u;
	u.body = B_ROCK; u.loco = L_WAKE; u.layer = Y_SURFACE;
	KT1_CHECK(SurfaceTurn(u, false) && !SurfaceTurn(u, true));
	u.layer = Y_LAND;
	KT1_CHECK(!SurfaceTurn(u, false));
	u.layer = Y_SURFACE; u.loco = L_HOVER;
	KT1_CHECK(!SurfaceTurn(u, false));
	u.loco = L_WAKE; u.body = B_STATIC;
	KT1_CHECK(!SurfaceTurn(u, false));
}

KT1_CASE("WATER-ROLL-TURN", "TurnRoll banks nothing at zero or under the deadband, -cap at +bankRate, +cap at -bankRate, and stays capped beyond") {
	KT1_CHECK_EQ(TurnRoll(0.0f, 4.0f, 2.0f), 0.0f);
	KT1_CHECK_EQ(TurnRoll(0.005f, 4.0f, 2.0f), 0.0f);    // under the 0.0105 deadband
	KT1_CHECK_EQ(TurnRoll(-0.005f, 4.0f, 2.0f), 0.0f);
	KT1_CHECK_EQ(TurnRoll(1.0f, 4.0f, 2.0f), -2.0f);     // half the bank rate: half the cap
	KT1_CHECK_EQ(TurnRoll(2.0f, 4.0f, 2.0f), -4.0f);
	KT1_CHECK_EQ(TurnRoll(-2.0f, 4.0f, 2.0f), 4.0f);
	KT1_CHECK_EQ(TurnRoll(8.0f, 4.0f, 2.0f), -4.0f);     // capped beyond the bank rate
	KT1_CHECK_EQ(TurnRoll(-8.0f, 4.0f, 2.0f), 4.0f);
}
