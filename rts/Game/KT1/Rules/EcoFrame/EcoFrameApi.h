/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EcoFrame: for native rules.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace KT1::EcoFrameApi {
bool Active();
// Only the HQ condition on a direct support conversion. No answer for other targets or unavailable state.
std::optional<bool> SupportNeedsHQ(int32_t unit, int32_t target);
bool CanStartFactoryBuild(int32_t unit, int32_t team);
bool NeedsHQ(int32_t def, int32_t team);       // a support factory's def while the team has no main factory of its tier and domain
bool FactoryMayBuild(int32_t unit, int32_t product, int32_t team);   // product: a unit def id
bool RemovesPausedBuild(int order, bool waiting, std::size_t position);
bool FactoryCancelled(int32_t item);        // true when KT1 handles cancellation and the engine must skip its metal refund
void SetCheatFixed(int32_t team, float seconds);
void RequestCharge(int32_t team, float energy, int32_t unit, int32_t weapon);   // answered by TimedRules::ChargeGranted
void NoBlast(int32_t unit, bool on);       // GG.RemoveWithoutBlast[unit]
bool HasNoBlast(int32_t unit);
void BuildSpeed(int32_t unit, float speed); // Spring.SetUnitBuildSpeed: the economy works at that rate
std::vector<int32_t> UpgradeUnits();       // ascending
bool Upgrading(int32_t unit);              // GG.EcoUpgrade.tasks[unit]
void ArrivesPaused(int32_t unit);          // at the end of an army change: an upgrade that was kept waits for the new owner
bool HelpsUpgrade(int32_t builder, int32_t unit);   // its rate goes into the unit's running upgrade
}
