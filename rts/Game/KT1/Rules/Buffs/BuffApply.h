/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 buff layer on live units (port 13-008, 06-081): vision, radar, omni, splash, rate of fire, damage, range and
// the buffs a weapon gives its unit when it fires.
// Each source (an upgrade set, a weapon's on-fire buffs) hands its whole list of buffs for one unit; the layer sums
// every source's list (Core/Buffs/BuffLayer.h) and sets the unit's values from its def's base: (base + add) * mult.
// Not saved: the applied values live in the unit and its weapons, which are saved; each source hands its list again
// when it recomputes (Abilities::Effects does so from the installed set). A kind no buff has touched is left alone, so
// rules that set these values themselves (commander water vision, still-hide) keep working.
#ifndef KT1_RULES_BUFFS_BUFF_APPLY_H
#define KT1_RULES_BUFFS_BUFF_APPLY_H

#include <cstdint>
#include <span>

#include "Game/KT1/Core/Buffs/BuffLayer.h"

class CUnit;
class CWeapon;

namespace KT1::Rules::Buffs {

enum Source : int32_t { UPGRADES = 1, ON_FIRE = 2 };   // DESIGN: who hands buffs

void Reset();
void Set(CUnit& u, Source source, std::span<const Core::Buffs::Buff> buffs);
void Forget(int32_t unit);

// The command upgrades set a weapon's gun damage and range outright (damage below 0: as it is); the layer takes that as
// the weapon's base, so damage and range buffs stack on top of it instead of fighting it.
void Strength(CUnit& u, size_t weapon, float damage, float range);

// A weapon that carries on-fire buffs (customParams on_fire_buff) gives them to its unit as it fires; a buff already on
// is refreshed, not stacked. Expiry runs from Frame.
void OnFire(CUnit& u, const CWeapon& w);
void Frame(int32_t frame);

}

#endif
