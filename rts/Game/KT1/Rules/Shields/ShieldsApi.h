/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields: the calls native rules make (GG.Shields' Blast and Shelter). The notes wait for the next Take.

#ifndef KT1_RULES_SHIELDS_API_H
#define KT1_RULES_SHIELDS_API_H

#include <cstdint>
#include <vector>

namespace KT1::ShieldsApi {

bool Active();
int32_t Blast(const float (&pos)[3], float radius, float damage, int32_t allyTeam, int32_t owner, const char* kind = "ordinary",
		float vsStructure = -1, float vsCommand = -1);   // PARITY:D18 overcharge on structure / commander shields   // owner -1: none; a handle
// 2026-12-23: a shot that enters a bubble and lands in the same step burst at its surface: the centre of its further blasts and pulses
void BurstAt(int32_t projectile, float (&pos)[3]);
// one ring of a slow strategic warhead, inner to radius (elmos): a handle for Shelter
int32_t Ring(const float (&pos)[3], float inner, float radius, float damage, int32_t allyTeam, int32_t owner);
float Shelter(int32_t blast, int32_t unit, float damage);
float ShelterAt(int32_t blast, const float (&pos)[3], float damage);   // a wreck or a prop by its position; a blast it does not know: all of it
// a falling unit whose step crosses an enemy bubble surface (MOV-014): what it took, and the surface point and outward normal there; 0: no crossing
float CrashBounce(int32_t unit, const float (&prev)[3], const float (&pos)[3], float damage, float (&surface)[3], float (&normal)[3]);
float BeamStop(int32_t weaponDef, int32_t attacker, bool collideFriendly, const float (&from)[3], const float (&dir)[3], float len);   // a beam's stop dist, or -1; the shield takes the pulse
bool MissileStop(const float (&prev)[2], const float (&at)[2], int32_t allyTeam, int32_t owner, float damage, const float* heights = nullptr);   // silo-tml-bubble: a silo tactical missile's track (x, z; heights: its two heights, else a cylinder) enters an enemy bubble: absorbed there
void Nuclear(bool on);                                  // an instant strategic warhead's damage is being dealt
void CargoOpen(bool on);                                // V19: a strategic warhead's or command death's damage reaches shielded cargo
// CMB-006 v5 R6, CMB-022 v4: a damage pulse or later stage of an area weapon: a blast of its own, absorbed now; the damage the
// pulse then deals to the units in its radius is sheltered by it (UnitPreDamaged), not by the shot's first blast
void FollowUp(int32_t weaponDef, const float (&pos)[3], float radius, float amount, int32_t owner);
bool Sheltered(int32_t unit, const float (&pos)[3]);   // the point is inside a raised bubble of another unit
float BubbleMax(int32_t unit);                         // 13-092: the max health of the unit's own raised bubble; 0: none
bool HullSize(int32_t unit, float (&size)[3]);         // its hull's own hit volume while a raised bubble stands in for it; false: the unit has its own now
bool BubbleDown(int32_t unit);                         // 13-097: the unit has a bubble and it is down
bool Finishing(int32_t unit);                          // its shield is down and still to rise, so a carried one still pays
float PersonalHealth(int32_t unit);                    // of a raised shield that is no bubble; 0: none
bool Room(int32_t unit, float& room, float& max, float* perWork = nullptr);      // what a raised, damaged shield lacks; false: none
float TopUp(int32_t unit, float amount);               // what it took
void SetFraction(int32_t unit, float share);   // a captured shield's charge moves to its successor

// the shield look a unit script shows (ANM-004 v2 R5): the unit's new log events and its health share
struct LookEvent { int32_t kind; float x, y, z; int32_t frame; };   // kind 1 hit (x, y, z), 2 down, 3 down by collapse
float Fraction(int32_t unit);                                      // the shield's health share; 1 when the unit has none
void TakeLook(int32_t unit, std::vector<LookEvent>& out);          // its events since the last take, then forgotten

} // namespace KT1::ShieldsApi

#endif
