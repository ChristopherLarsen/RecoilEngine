/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/UnitMaterial/WorldPose.h"

namespace {
struct Matrix {
	float rotation, position, axisLength;
};
struct Rotation {
	float angle;
	static Rotation MakeFrom(const Matrix& m) { return {m.rotation}; }
};
struct Pose {
	Rotation r;
	float t;
	float s = 1.0f;
	static Pose FromMatrix(const Matrix& m) { return {Rotation::MakeFrom(m), m.position, m.axisLength}; }
};
struct Unit {
	Pose preFrameTra = {{0.25f}, 17.0f};
	float angle = 0.25f;
	float pos = 17.0f;
	Matrix GetTransformMatrix(bool synced) const { return {angle, pos, synced ? 0.9999914f : 0.5f}; }
};
struct Feature {
	Pose preFrameTra = {{0.0f}, 0.0f};
	Matrix GetTransformMatrix(bool synced) const { return {0.5f, 3.0f, synced ? 2.0f : 1.0f}; }
};
} // namespace

KT1_CASE("UNITMAT-WORLD-POSE", "stationary unit samples match, motion survives and features retain scale") {
	using KT1::Core::UnitMaterial::CurrentWorldPose;
	Unit unit;
	const auto still = CurrentWorldPose<Unit>(&unit);
	KT1_CHECK(Pose::FromMatrix(unit.GetTransformMatrix(true)).s != unit.preFrameTra.s);
	KT1_CHECK(still.r.angle == unit.preFrameTra.r.angle);
	KT1_CHECK(still.t == unit.preFrameTra.t);
	KT1_CHECK(still.s == unit.preFrameTra.s);
	unit.pos += 0.001f;
	unit.angle += 0.001f;
	const auto moved = CurrentWorldPose<Unit>(&unit);
	KT1_CHECK(moved.t == unit.pos);
	KT1_CHECK(moved.r.angle == unit.angle);
	KT1_CHECK(moved.s == 1.0f);
	const Feature feature;
	const auto placed = CurrentWorldPose<Unit>(&feature);
	KT1_CHECK(placed.s == 2.0f);
	KT1_CHECK(placed.t == 3.0f);
}
