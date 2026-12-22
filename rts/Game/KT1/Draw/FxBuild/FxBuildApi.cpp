/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the API of the build and criteria effects (LUA-FREE D15). A hit is taken at the next drawn frame. The Lua
// bridge is FxBuildBridge.cpp.

#include "Game/KT1/Draw/FxBuild/FxBuildApi.h"

#include "Game/KT1/Draw/FxBuild/FxBuildSystem.h"

namespace KT1::FxBuild {

bool Active() { return System::Running() != nullptr; }

bool CriteriaOn() {
	const System* s = System::Running();
	return s != nullptr && s->CriteriaEnabled();
}

void Hit(float x, float y, float z, int32_t weaponDef, bool underWater) {
	if (System* s = System::Running()) s->Push(HitAsk{{x, y, z}, weaponDef, underWater});
}

void FootShake(float x, float y, float z, float reach, float strength, float time, float floor) {
	if (System* s = System::Running()) s->Push(FootShakeAsk{{x, y, z}, reach, strength, time, floor});
}

} // namespace KT1::FxBuild
