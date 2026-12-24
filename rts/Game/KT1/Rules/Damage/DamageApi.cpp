/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage: DamageApi.h. Active() and ArmourMult() are the rule's (S22-pre); the rest answer neutral until their step.

#include "DamageApi.h"

namespace KT1::Damage {

namespace {
Detail::Answers* answers = nullptr;
}

void Detail::Provide(Answers* a) { answers = a; }

bool Active() { return answers != nullptr && answers->Live(); }

bool LastKill(int32_t, Core::Damage::KillRecord&) { return false; }

void MarkNoBlast(int32_t) {}
bool NoBlastMarked(int32_t) { return false; }

int32_t CrashingSince(int32_t unit) { return Active() ? answers->CrashingSinceOf(unit) : -1; }
bool KillInAir(int32_t unit) { return Active() && answers->FallKilled(unit); }
bool CrashKillOf(int32_t unit, Core::Damage::CrashKill& out) { return Active() && answers->CrashKillAt(unit, out); }
bool CrashContactOf(int32_t unit, Core::Damage::CrashContact& out) { return Active() && answers->CrashContactAt(unit, out); }
const Core::Damage::BlastDef* EffectOf(int32_t unitDef) { return Active() ? answers->BlastDefOf(unitDef) : nullptr; }

bool Impact(int32_t, const float (&)[3], int32_t) { return false; }
int32_t Splits() { return 0; }
bool ShotDown(int32_t projectile, const float (&pos)[3]) { return Active() && answers->SplitShotDown(projectile, pos); }
void ShotStopped(int32_t projectile, const float (&pos)[3]) { if (Active()) answers->SplitShotStopped(projectile, pos); }

float ArmourMult(int32_t unitDef, const char* damageType) { return Active() ? answers->ArmourMultOf(unitDef, damageType) : 1; }

float FirstHitAmount(int32_t weaponDef, float engineDamage) { return Active() ? answers->FirstHitAmountOf(weaponDef, engineDamage) : engineDamage; }

float DeathThreshold() { return 0; }
float DeathDelaySeconds() { return Active() ? answers->DeathDelay() : -1; }
float LandDeathToWreckSeconds() { return Active() ? answers->LandDeathToWreck() : 0; }
float ShipDeathToWreckSeconds() { return Active() ? answers->ShipDeathToWreck() : 0; }

} // namespace KT1::Damage
