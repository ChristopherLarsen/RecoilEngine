/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Commander: for other native rules.

#ifndef KT1_RULES_COMMANDER_API_H
#define KT1_RULES_COMMANDER_API_H

#include <cstdint>

class CUnit;

namespace KT1::CommanderApi {
void BaseStores(int32_t team);   // CMD-009 R2: the army's base storage (GG.SetArmyBaseStores)
bool ShotShort(const CUnit& u, int32_t weapon);   // CMD-005: the special shot waits for its stored energy
}

#endif
