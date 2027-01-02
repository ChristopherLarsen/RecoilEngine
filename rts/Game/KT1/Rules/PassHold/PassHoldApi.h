/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PassHold: for a rule that takes a unit into its own hands.

#ifndef KT1_RULES_PASSHOLD_API_H
#define KT1_RULES_PASSHOLD_API_H

namespace KT1::PassHoldApi {
// A light unit held while a heavy one passes gets its own flags, move type and orders back at once. Call it before noting a unit's
// flags: a held one is not solid
void LetGo(int light);
}

#endif
