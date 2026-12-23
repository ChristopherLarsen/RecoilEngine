/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Giants: what the weapon code asks the rule.

#ifndef KT1_RULES_GIANTS_API_H
#define KT1_RULES_GIANTS_API_H

class CWeapon;

namespace KT1::GiantsApi {
bool Refuses(const CWeapon& weapon, int unit);   // V19: a Colossus's eye lets go of a unit a claw holds
}

#endif
