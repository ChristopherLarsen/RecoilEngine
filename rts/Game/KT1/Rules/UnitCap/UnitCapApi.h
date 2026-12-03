/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitCap: a script spawn asked by a native rule (the gadget's Spring.CreateUnit asks the same; MCH-003).

#ifndef KT1_RULES_UNITCAP_API_H
#define KT1_RULES_UNITCAP_API_H

namespace KT1::UnitCapApi {
bool AllowSpawn(int def, int team);   // true while the rule is off; a refusal logs the gadget's line
bool AtCap(int team, int extra);      // GG.Mch.Cap.AtCap; false while the rule is off
void Bypass(bool on);                // GG.Mch.Cap.Bypass
}

#endif
