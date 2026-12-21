/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy: the calls native rules make, answered by the running rule.

#include "VetApi.h"

namespace KT1::Veterancy {
namespace { Detail::Answers* answers = nullptr; }

void Detail::Provide(Answers* a) { answers = a; }

bool Active() { return answers != nullptr && answers->Live(); }
int32_t Level(int32_t unit) { return Active() ? answers->LevelOf(unit) : 0; }
float HealthFactor(int32_t unit) { return Active() ? answers->HealthFactorOf(unit) : 1.0f; }
void Credit(int32_t unit, float mass) { if (Active()) answers->CreditUnit(unit, mass); }
bool Xp(int32_t unit, float& xp) { return Active() && answers->XpOf(unit, xp); }
void Carry(int32_t unit, bool hasXp, float xp, int32_t level) { if (Active()) answers->CarryUnit(unit, hasXp, xp, level); }
void SetBase(int32_t unit, float health) { if (Active()) answers->SetBaseOf(unit, health); }
void PayKill(int32_t victim, int32_t team, int32_t attacker, float mass) { if (Active()) answers->PayKillOf(victim, team, attacker, mass); }
float CapturedBase(int32_t unit, float maxHealth, int32_t level) { return Active() ? answers->CapturedBaseOf(unit, maxHealth, level) : maxHealth; }
void CreditCargo(int32_t transport, int32_t team, int32_t attacker, int32_t attackerTeam) {
	if (Active()) answers->CreditCargoOf(transport, team, attacker, attackerTeam);
}

} // namespace KT1::Veterancy
