/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields: the calls native rules make (GG.Shields' Blast and Shelter). The notes wait for the next Take.

#ifndef KT1_RULES_SHIELDS_API_H
#define KT1_RULES_SHIELDS_API_H

#include <cstdint>

namespace KT1::ShieldsApi {

bool Active();
int32_t Blast(const float (&pos)[3], float radius, float damage, int32_t allyTeam, int32_t owner, const char* kind = "ordinary");   // owner -1: none; a handle
float Shelter(int32_t blast, int32_t unit, float damage);
// CMB-006 v5 R6, CMB-022 v4: a damage pulse or later stage of an area weapon: a blast of its own, absorbed now; the damage the
// pulse then deals to the units in its radius is sheltered by it (UnitPreDamaged), not by the shot's first blast
void FollowUp(int32_t weaponDef, const float (&pos)[3], float radius, float amount, int32_t owner);
bool Sheltered(int32_t unit, const float (&pos)[3]);   // the point is inside a raised bubble of another unit
float PersonalHealth(int32_t unit);                    // of a raised shield that is no bubble; 0: none
bool Room(int32_t unit, float& room, float& max);      // what a raised, damaged shield lacks; false: none
float TopUp(int32_t unit, float amount);               // what it took

} // namespace KT1::ShieldsApi

#endif
