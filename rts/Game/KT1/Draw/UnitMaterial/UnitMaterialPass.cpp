/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 draw: UnitMaterialPass.h (LUA-FREE D06).

#include "UnitMaterialPass.h"

#include <algorithm>

namespace KT1::UnitMaterial {

namespace {

constexpr uint32_t NEVER_SEEN = ~uint32_t(0);   // DESIGN: no selection counter reaches it, so the next pass runs

} // namespace

// KT1 hot
void Pass(UnitMaterialState& state, const UnitMaterialConfig& config, std::span<const int> selected, uint32_t selectionChanges,
          int zoomLevel) {
	state.writes.clear();
	if (selectionChanges == state.selectionSeen && zoomLevel == state.levelSeen) return;
	state.selectionSeen = selectionChanges;
	state.levelSeen = zoomLevel;
	// from the last slot down: a removal only moves a slot already looked at
	for (auto slot = state.units.Size() - 1; slot >= 0; --slot) {
		const int id = state.units.IdOf(slot);
		if (!std::binary_search(selected.begin(), selected.end(), id)) Set(state, id, {});
	}
	UnitMaterialFacts facts;
	facts.selected = true;
	const UnitMaterialValues values = ValuesFor(config, facts, zoomLevel);
	for (const int id : selected) Set(state, id, values);
}

void Dirty(UnitMaterialState& state) { state.selectionSeen = NEVER_SEEN; }

void Forget(UnitMaterialState& state) {
	state.writes.clear();
	while (state.units.Size() > 0) Set(state, state.units.IdOf(state.units.Size() - 1), {});
	Dirty(state);
}

} // namespace KT1::UnitMaterial
