/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy: the calls native rules make, answered by the running rule.

#include "VetApi.h"

namespace KT1::Veterancy {
namespace { Detail::Answers* answers = nullptr; }

void Detail::Provide(Answers* a) { answers = a; }

bool Active() { return answers != nullptr && answers->Live(); }
int32_t Level(int32_t unit) { return Active() ? answers->LevelOf(unit) : 0; }
void Credit(int32_t unit, float mass) { if (Active()) answers->CreditUnit(unit, mass); }
void CreditCargo(int32_t transport, int32_t team, int32_t attacker, int32_t attackerTeam) {
	if (Active()) answers->CreditCargoOf(transport, team, attacker, attackerTeam);
}

} // namespace KT1::Veterancy
