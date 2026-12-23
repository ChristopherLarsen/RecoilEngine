/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: today's GG.Wrecks and GG.Eco.noWreck (LUA-FREE ECON step S20). While the system is off every read answers
// its neutral value: ask Active() first. Writes made while the caller runs in check mode are skipped.
#ifndef KT1_RULES_WRECKS_API_H
#define KT1_RULES_WRECKS_API_H

#include <cstdint>
#include <string_view>

#include "Game/KT1/Core/Wrecks/DeathVariants.h"

class CUnit;

namespace KT1 {

struct SimContext;

namespace Wrecks {

enum class Made : uint8_t { Unknown, None, Held, Placed };

bool Active();
bool PendingFor(int unit);
std::string_view LayerAtDeath(const CUnit& unit);   // land, water, sub, seabed or air
bool DiesOverWater(const CUnit& unit);   // it sinks: a mobile unit by its layer, an aircraft or a structure by the ground below it
int DueOf(int unit);          // the step its waiting wreck appears; -1: none waits
// which of its death animations a unit killed at this step plays, and how fast: always the same answer, on or off, before and after a load
Core::Wrecks::DeathVariants::Draw DeathDraw(int unit, int step);
// Reserve a matching wreck during site clearance. Consume it only when the new frame actually exists.
int RebuildFeature(int builder, int def, float x, float z);
inline constexpr char REBUILT[] = "kt1_rebuild_health";
void StartRebuild(int builder, int unit);

void NoWreck(const SimContext& context, int unit);                 // removed (capture, upgrade, test): no wreck
void NoOverkill(const SimContext& context, int unit);              // its death counts no overkill
void Refund(const SimContext& context, int unit);                  // killed at once, unfinished, by a full unit cap: what was spent stays
bool Release(const SimContext& context, int unit, float x, float y, float z);   // REQ ORD-014 R2; false: none held
bool ReleaseAt(int unit, float x, float y, float z, int contact);   // the contact at an earlier step
void Drop(const SimContext& context, int unit);                    // a held wreck that will never be placed
Made MadeOf(const SimContext& context, int unit, int& feature);    // feature: set when Placed

} // namespace Wrecks
} // namespace KT1

#endif
