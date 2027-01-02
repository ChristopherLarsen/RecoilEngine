/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the API of the unit effects (LUA-FREE D03). What is asked is taken at the next drawn frame.

#include "Game/KT1/Draw/UnitFx/UnitFxApi.h"

#include "Game/KT1/Draw/UnitFx/UnitFxSystem.h"

namespace KT1::UnitFx {

bool Active() { return System::Running() != nullptr; }

void Foot(int32_t unit, float x, float y, float z, Core::Fx::SizeBucket size, int32_t legs, int32_t step) {
	if (System* s = System::Running()) s->Push(FootAsk{unit, {x, y, z}, size, legs, step});
}

void Blast(Core::Fx::BlastClass cls, float x, float y, float z, int32_t weaponDef) {
	if (System* s = System::Running()) s->Push(BlastAsk{cls, {x, y, z}, weaponDef, true});
}

int32_t HealthBandOfUnit(int32_t unit) {
	const System* s = System::Running();
	return s != nullptr ? s->HealthBandOfUnit(unit) : 0;
}

uint32_t Particles() {
	const System* s = System::Running();
	return s != nullptr ? s->Particles() : 0;
}

const std::vector<PadInstance>& PadEnds() {
	static const std::vector<PadInstance> none;
	const System* s = System::Running();
	return s != nullptr ? s->PadEnds() : none;
}

} // namespace KT1::UnitFx
