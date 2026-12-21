/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy: what other native systems ask veterancy (LUA-FREE H01, COMBAT §4.7; step S26). It gives what GG.Vet
// gives death_blast, game_eco and ord_cargo_death today. Draw code reads Snapshot<Core::Veterancy::VetMark> instead.
//
// Ids and values only. While the rule does not run every call answers its neutral value and Active() is false.

#ifndef KT1_VET_API_H
#define KT1_VET_API_H

#include <cstdint>

namespace KT1::Veterancy {

bool Active();   // the rule runs (the mod option veterancy "0" keeps it off)
int32_t Level(int32_t unit);
float HealthFactor(int32_t unit);                   // what its level multiplies its maximum health by; 1: no level
void Credit(int32_t unit, float mass);              // REQ VET-001 R1, VET-002 R1
bool Xp(int32_t unit, float& xp);                   // false: none set
void Carry(int32_t unit, bool hasXp, float xp, int32_t level);   // a captured unit's go on to the new one
void SetBase(int32_t unit, float health);           // the health at level 0
// X1: the level-0 health to carry to a captured unit's successor (its stored base, else maxHealth over the level's factor)
float CapturedBase(int32_t unit, float maxHealth, int32_t level);
// REQ ORD-014 R5: before a falling transport's cargo goes
void PayKill(int32_t victim, int32_t team, int32_t attacker, float mass);   // DS-000021
void CreditCargo(int32_t transport, int32_t team, int32_t attacker, int32_t attackerTeam);

namespace Detail {
// the running rule's answers (VeterancyRule gives itself in Start)
struct Answers {
	virtual bool Live() const = 0;
	virtual int32_t LevelOf(int32_t unit) const = 0;
	virtual float HealthFactorOf(int32_t unit) const = 0;
	virtual void CreditUnit(int32_t unit, float mass) = 0;
	virtual void PayKillOf(int32_t victim, int32_t team, int32_t attacker, float mass) = 0;
	virtual void CreditCargoOf(int32_t transport, int32_t team, int32_t attacker, int32_t attackerTeam) = 0;
	virtual bool XpOf(int32_t unit, float& xp) const = 0;
	virtual void CarryUnit(int32_t unit, bool hasXp, float xp, int32_t level) = 0;
	virtual void SetBaseOf(int32_t unit, float health) = 0;
	virtual float CapturedBaseOf(int32_t unit, float maxHealth, int32_t level) const = 0;
protected:
	~Answers() = default;
};
void Provide(Answers* a);
} // namespace Detail

} // namespace KT1::Veterancy

#endif
