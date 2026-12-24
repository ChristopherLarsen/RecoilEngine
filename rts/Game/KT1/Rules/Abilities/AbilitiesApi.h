/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities: for other native rules (11-130, ORD-012 R2).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"

namespace KT1 {

struct SimContext;

namespace AbilitiesApi {
struct StationJob {
	int32_t station, target;
	bool feature;
};
bool Mends(int32_t drone, int32_t unit);   // SPC-008 v3: its station (or carrier) has given the drone the repair of this unit
// the unit whose enhancement or drone an economy ask of ours builds; -1: not such an ask
int32_t Payer(uint32_t consumer, uint32_t tag);
int32_t HelpsTo(int32_t builder);   // the whole unit a station works on itself, or has given this pod; -1 none
bool HelpsInstall(int32_t builder, int32_t unit);   // its rate goes into the unit's running install
bool Enhancing(int32_t unit);                       // V19: an install or a removal is its running task
bool PauseOnTransfer(int32_t unit);   // 15-037 engineering station or one of its drones
std::vector<StationJob> StationJobs();   // SPC-008: the automatic work of the stations that work themselves (no drones)
// 11-130: the torpedo approach range, elmos, only where the torpedo governs (submerged with it fitted), for the
// ORD-003 stop exemption; 0 otherwise (on land, no torpedo fitted, system off, a non-commander upgraded unit, no such unit)
float ApproachRangeOf(const SimContext& context, int32_t unit);
// commander-shields-rest: whether the unit has the named upgrade installed (false: no such unit, name or rule)
bool Installed(int32_t unit, const std::string& name);
// V19: the toggle caps an installed upgrade has taken from the player
uint32_t LockedSwitches(int32_t unit);
std::optional<Core::Abilities::CarriedUpgrades> CaptureUpgrades(int32_t unit);
void RestoreUpgrades(int32_t unit, const Core::Abilities::CarriedUpgrades& carried);
float BuildRate(int32_t unit, float none);   // its build rate with its upgrades; none: not an upgraded unit
void EndAura(int32_t unit);   // a regen aura's buff ends now, with its max health (a capture's successor has no buff)
} // namespace AbilitiesApi

} // namespace KT1
