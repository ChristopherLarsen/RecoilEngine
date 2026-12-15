/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 19-024: exercise the same requests and frames as the renderer.
#include "../KT1Test.h"
#include "Game/KT1/Draw/FxBuild/CriteriaLogic.h"

using namespace KT1::FxBuild;
using KT1::Core::Fx::Vec3;

KT1_CASE("CAMSHAKE-FALLOFF", "shake follows ground range, fades and never moves vertically") {
	CriteriaState state;
	AddShake(state, CriteriaEnv{}, {0, 0, 0}, 20, 1, 1, 0);
	const ShakeConfig cfg;
	Vec3 here, half, above, edge;
	KT1_CHECK(CameraOffset(state.shake, cfg, {}, 0.25f, here));
	KT1_CHECK(CameraOffset(state.shake, cfg, {-80, 0, 0}, 0.25f, half));
	KT1_CHECK(CameraOffset(state.shake, cfg, {-80, 900, 0}, 0.25f, above));
	KT1_CHECK(half.x == here.x * 0.5f && half.z == here.z * 0.5f && here.y == 0.0f);
	KT1_CHECK(above.x == half.x && above.z == half.z && above.y == 0.0f);
	KT1_CHECK(!CameraOffset(state.shake, cfg, {160, 0, 0}, 0.25f, edge));
}

KT1_CASE("CAMSHAKE-PRIORITY", "only a stronger event replaces an active shake and the old one never returns") {
	CriteriaState state;
	const CriteriaEnv env;
	AddShake(state, env, {}, 20, 3, 4, 0);
	AddShake(state, env, {}, 20, 3, 8, 1);
	AddShake(state, env, {}, 20, 1, 8, 1);
	KT1_CHECK(state.shake && state.shake->born == 0);
	AddShake(state, env, {8, 0, 0}, 20, 4, 1, 1);
	KT1_CHECK(state.shake && state.shake->strength == 4 && state.shake->pos.x == 8);
	AddShake(state, env, {}, 20, 2, 4, 1.5f);
	Vec3 offset;
	KT1_CHECK(!CameraOffset(state.shake, {}, {}, 2, offset) && !state.shake);
	AddShake(state, env, {}, 0, 1, 1, 2);
	AddShake(state, env, {}, 20, 1, 0, 2);
	AddShake(state, env, {}, 20, 0, 1, 2);
	KT1_CHECK(!state.shake);
	AddShake(state, env, {}, 20, 1, 1, 2);
	AddShake(state, env, {}, 20, 1, 1, 3);
	KT1_CHECK(state.shake && state.shake->born == 3);
}

KT1_CASE("CAMSHAKE-VIEW", "scale the applied offset once and clear it when muted or orthographic, even on pause") {
	CriteriaState state;
	AddShake(state, CriteriaEnv{}, {}, 20, 1, 1, 0);
	bool shaking = false;
	Vec3 full, half;
	KT1_CHECK(ShakeStep(state.shake, {}, {}, 0.25f, false, shaking, full) == ShakeWrite::Set);
	KT1_CHECK(ShakeStep(state.shake, {}, {}, 0.25f, false, shaking, half, false, 0.5f) == ShakeWrite::Set);
	KT1_CHECK(half.x == full.x * 0.5f && half.z == full.z * 0.5f);
	KT1_CHECK(ShakeStep(state.shake, {}, {}, 0.25f, true, shaking, half, true) == ShakeWrite::End && !shaking);
	KT1_CHECK(ShakeStep(state.shake, {}, {}, 0.3f, false, shaking, half, true) == ShakeWrite::Hold);
	KT1_CHECK(ShakeStep(state.shake, {}, {}, 0.3f, false, shaking, full) == ShakeWrite::Set);
	KT1_CHECK(ShakeStep(state.shake, {}, {}, 0.3f, true, shaking, full, false, 0) == ShakeWrite::End && !shaking);
	KT1_CHECK(ShakeStep(state.shake, {}, {}, 1, false, shaking, full, false, 0) == ShakeWrite::Hold && !state.shake);
}
