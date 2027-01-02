/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rules: whether two ally teams are on one side. With "teams locked" off every army has an ally team of its own, and friends are only
// marked as allied: two different numbers do not mean two enemies.

#ifndef KT1_RULES_COMMON_SIDES_H
#define KT1_RULES_COMMON_SIDES_H

#include "Sim/Misc/TeamHandler.h"

namespace KT1::Sides {

// the same ally team, or each allied with the other. A number that is no ally team (none, every army) is on its own side only
inline bool Same(int a, int b) {
	return a == b || (teamHandler.IsValidAllyTeam(a) && teamHandler.IsValidAllyTeam(b) && teamHandler.Ally(a, b) && teamHandler.Ally(b, a));
}

} // namespace KT1::Sides

#endif
