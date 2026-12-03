/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxFields: the cloak rules (LuaUI/fx/shield_fx.lua's cloak half).

#include "Game/KT1/Draw/FxFields/Cloak.h"

#include <algorithm>

namespace KT1::FxFields {

void InitCloaks(CloakState& s, const CloakConfig& c, int32_t maxUnits) {
	s = {};
	s.units.Init(maxUnits);
	s.cloaks.Init(s.units);
	s.instances.max = c.max;
	s.instances.items.reserve(static_cast<size_t>(std::max(c.max, 0)));
}

void TrackCloak(CloakState& s, int32_t unit, bool cloaked, float now, const CloakConfig& c) {
	const Core::DenseIndex::Slot at = s.units.Add(unit);
	if (at == Core::DenseIndex::NONE) return;
	s.cloaks[at] = {};
	s.cloaks[at].cloaked = cloaked;
	if (cloaked) s.cloaks[at].since = now - c.cloak_life_s;
}

void ForgetCloak(CloakState& s, int32_t unit) { s.cloaks.Apply(s.units.Remove(unit)); }

CloakChange SetCloaked(Cloak& cloak, float now, bool cloaked) {
	if (cloaked == cloak.cloaked) return CloakChange::None;
	cloak.cloaked = cloaked;
	(cloaked ? cloak.since : cloak.decloakAt) = now;
	return cloaked ? CloakChange::Cloak : CloakChange::Decloak;
}

Relation RelationOf(int32_t team, int32_t allyTeam, int32_t myTeam, int32_t myAllyTeam, bool fullView) {
	if (fullView || team == myTeam) return Relation::Own;
	return allyTeam == myAllyTeam ? Relation::Ally : Relation::Enemy;
}

CloakDrawing DrawingOf(const CloakConfig& c, const Cloak& cloak, float now, Relation relation, bool seen) {
	if (cloak.cloaked) {
		if (relation == Relation::Enemy) return {};
		return {relation == Relation::Own ? CloakMode::Haze : CloakMode::Outline,
			std::clamp((now - cloak.since) / c.cloak_life_s, 0.0f, 1.0f)};
	}
	const float t = (now - cloak.decloakAt) / c.decloak_life_s;
	if (seen && cloak.flash && t >= 0.0f && t < 1.0f) return {CloakMode::Flash, t};
	return {};
}

} // namespace KT1::FxFields
