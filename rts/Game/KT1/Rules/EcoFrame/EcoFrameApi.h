/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EcoFrame: for native rules.

#ifndef KT1_RULES_ECOFRAME_API_H
#define KT1_RULES_ECOFRAME_API_H

#include <cstdint>
#include <vector>

namespace KT1::EcoFrameApi {
bool Active();
void SetCheatFixed(int32_t team, float seconds);
void RequestCharge(int32_t team, float energy, int32_t unit, int32_t weapon);   // answered by TimedRules::ChargeGranted
void NoBlast(int32_t unit, bool on);       // GG.RemoveWithoutBlast[unit]
bool HasNoBlast(int32_t unit);
void BuildSpeed(int32_t unit, float speed); // Spring.SetUnitBuildSpeed: the economy works at that rate
std::vector<int32_t> UpgradeUnits();       // ascending
bool Upgrading(int32_t unit);              // GG.EcoUpgrade.tasks[unit]
}

#endif
