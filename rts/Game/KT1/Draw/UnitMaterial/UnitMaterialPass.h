/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: one drawn frame's pass of system "unitmaterial", engine-free (LUA-FREE D06): which units' blocks change.
// Only the system and its tests include this; other systems read UnitMaterialValues.h.

#ifndef KT1_DRAW_UNIT_MATERIAL_PASS_H
#define KT1_DRAW_UNIT_MATERIAL_PASS_H

#include <cstdint>
#include <span>

#include "UnitMaterialValues.h"

namespace KT1::UnitMaterial {

// DESIGN: UnitMaterialValues::tintOn as the model shader reads it: the tint in the main view's forward pass only, as the
// widget drew it over the finished world (1 would tint reflections too: the wrecks' use of these slots)
constexpr float TINT_MAIN_VIEW = 2.0f;

// Queues in state.writes (emptied first) what differs from the blocks, and nothing while the selection counter and the
// zoom level stand: the units that lost their tint first, then the selected ones in the list's order.
// `selected`: ascending unit ids.
void Pass(UnitMaterialState& state, const UnitMaterialConfig& config, std::span<const int> selected, uint32_t selectionChanges,
          int zoomLevel);

void Dirty(UnitMaterialState& state);    // the config changed: the next pass works every unit out again
void Forget(UnitMaterialState& state);   // switched off: queues the blank block for every unit written, and drops them

void Running(const UnitMaterialState* state);   // what State() answers with; null: none

} // namespace KT1::UnitMaterial

#endif
