/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Commander: for other native rules.

#ifndef KT1_RULES_COMMANDER_API_H
#define KT1_RULES_COMMANDER_API_H

#include <cstdint>

class CUnit;

namespace KT1::CommanderApi {
void BaseStores(int32_t team);   // CMD-009 R2: the army's base storage (GG.SetArmyBaseStores)
bool ShotShort(const CUnit& u, int32_t weapon);   // CMD-005: the special shot waits for its stored energy
// CMD-012, for the unit cards: a command unit's death blast, two areas (radii in elmos); false: the rule is not on
bool DeathRings(float& inner, float& innerRadius, float& outer, float& outerRadius);
}

#endif
