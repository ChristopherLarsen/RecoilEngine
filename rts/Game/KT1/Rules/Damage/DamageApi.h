/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage: what other native systems ask the damage system (LUA-FREE H01, COMBAT §4.2; step S21). It gives what
// GG.Cmb.lastKill, GG.CmbPatterns, GG.SpcExp and GG.RemoveWithoutBlast give the Lua today. The shots in flight at a
// target are targeting's (TargetingApi.h InFlight).
//
// Ids and values only. While the system is not live (off or check) every call answers its neutral value and Active() is
// false: the caller then asks the Lua. The rule class of the system takes another name (DamageRule): the namespace has
// this one.

#ifndef KT1_DAMAGE_API_H
#define KT1_DAMAGE_API_H

#include <cstdint>

#include "Game/KT1/Core/Damage/BlastState.h"

namespace KT1::Damage {

bool Active();   // the switch is on: the answers below are the native ones

// REQ CMB-008 R3: the unit's killing hit; false: none recorded
bool LastKill(int32_t unit, Core::Damage::KillRecord& out);

// GG.RemoveWithoutBlast[unit] = true: the unit is being removed, not killed (REQ CMB-008 R4)
void MarkNoBlast(int32_t unit);
bool NoBlastMarked(int32_t unit);

// a kill with no hit, a self-destruct: an aircraft in the air or on a pad starts its fall, as from a killing hit, or is falling already;
// false: it does not fall, the caller kills it. PARITY: lua/selfdestruct.lua:13-20 calls Unit::Kill, as a killing hit does
bool KillInAir(int32_t unit);

// falling aircraft (GG.SpcExp)
int32_t CrashingSince(int32_t unit);   // the step of the killing hit; -1: not crashing
bool CrashKillOf(int32_t unit, Core::Damage::CrashKill& out);
bool CrashContactOf(int32_t unit, Core::Damage::CrashContact& out);
const Core::Damage::BlastDef* EffectOf(int32_t unitDef);   // nullptr: the def has no death effect

// REQ CMB-022: what the Explosion call-in does for a pattern weapon (GG.CmbPatterns.Impact); false: no pattern
bool Impact(int32_t weaponDef, const float (&pos)[3], int32_t attacker);
int32_t Splits();                      // torpedoes that split

// DS-000222: a defence shot this missile down; its split children, if it has any, leave from pos. Call it before the deletion
bool ShotDown(int32_t projectile, const float (&pos)[3]);
// a shield stopped this shot at pos: a shell that splits on impact leaves its other pieces a step back (DamageState.h FragmentImpact).
// Call it before the deletion
void ShotStopped(int32_t projectile, const float (&pos)[3]);

// REQ CMB-007: the multiplier of a damage type ("" or nullptr: the default type) against a unit def's armour
float ArmourMult(int32_t unitDef, const char* damageType);

// REQ CMB-010 R8: an area hit's amount at impact from the engine's damage (DamageState.h FirstHitAmount); inactive: as given
float FirstHitAmount(int32_t weaponDef, float engineDamage);

// the combat values other systems read from cmb_values.lua (defences, wrecks, death animation)
float DeathThreshold();                // REQ CMB-008 R2
float DeathDelaySeconds();             // a fixture's delay for every death; -1: unset
float LandDeathToWreckSeconds();
float ShipDeathToWreckSeconds();       // REQ ECO-009 R6

// the rule's side (KT1Damage.cpp) hands its answers here when it starts. Active(), ArmourMult() and the two death
// delays ask them; the rest stay neutral until their step.
namespace Detail {
struct Answers {
	virtual ~Answers() = default;
	virtual bool Live() const = 0;                                   // switched on, not check
	virtual float ArmourMultOf(int32_t unitDef, const char* damageType) const = 0;
	virtual bool CrashKillAt(int32_t unit, Core::Damage::CrashKill& out) const = 0;
	virtual int32_t CrashingSinceOf(int32_t unit) const = 0;
	virtual bool CrashContactAt(int32_t unit, Core::Damage::CrashContact& out) const = 0;
	virtual const Core::Damage::BlastDef* BlastDefOf(int32_t unitDef) const = 0;   // by unit def id; nullptr: none
	virtual float DeathDelay() const = 0;                            // death_delay_s
	virtual float LandDeathToWreck() const = 0;                      // land_death_to_wreck_s
	virtual float ShipDeathToWreck() const = 0;                      // ship_death_to_wreck_s
	virtual float FirstHitAmountOf(int32_t weaponDef, float engineDamage) const = 0;
	virtual bool SplitShotDown(int32_t projectile, const float (&pos)[3]) = 0;
	virtual bool FallKilled(int32_t unit) = 0;
	virtual void SplitShotStopped(int32_t projectile, const float (&pos)[3]) = 0;
};
void Provide(Answers* answers);
} // namespace Detail

} // namespace KT1::Damage

#endif
