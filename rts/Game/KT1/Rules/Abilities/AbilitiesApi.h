/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities: for other native rules (11-130, ORD-012 R2).

#pragma once

#include <cstdint>
#include <optional>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"

namespace KT1 {

struct SimContext;

namespace AbilitiesApi {
// 11-130: the torpedo approach range, elmos, only where the torpedo governs (submerged with it fitted), for the
// ORD-003 stop exemption; 0 otherwise (on land, no torpedo fitted, system off, a non-commander upgraded unit, no such unit)
float ApproachRangeOf(const SimContext& context, int32_t unit);
std::optional<Core::Abilities::CarriedUpgrades> CaptureUpgrades(int32_t unit);
void RestoreUpgrades(int32_t unit, const Core::Abilities::CarriedUpgrades& carried);
} // namespace AbilitiesApi

} // namespace KT1
