/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// CMB-001, the parity set only: a change of the rate of fire (a neighbour's bonus, an upgrade) changes the period of a charged
// weapon, not its charge. One shot a cycle and a muzzle charge alone.

#include <cstdlib>

#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1::Rules::UnitScript {

// the reload in frames with this share of the period; 0: not such a weapon, its reload stays the engine's
inline int ChargedReloadOf(const ::WeaponDef& def, float share) {
	namespace US = Core::UnitScript;
	if (share <= 0) return 0;
	const auto num = [&def](const char* key) { const auto it = def.customParams.find(key); return it != def.customParams.end() ? std::strtof(it->second.c_str(), nullptr) : 0.0f; };
	const float period = num("fire_period"), charge = num("muzzle_charge_delay");
	if (period <= 0 || charge <= 0 || num("charge_time") > 0 || def.salvosize != 1 || MatchFacts::Design()) return 0;
	// a rack reload, or data not on the original's clock: the reload is not the period less the charge
	if (US::ChargedReload(period, charge, 1, GAME_SPEED) != US::PeriodFrames(def.reload * GAME_SPEED, true, GAME_SPEED)) return 0;
	return US::ChargedReload(period, charge, share, GAME_SPEED);
}

} // namespace KT1::Rules::UnitScript
