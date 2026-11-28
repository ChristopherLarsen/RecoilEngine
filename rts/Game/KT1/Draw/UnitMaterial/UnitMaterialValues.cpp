/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 draw: the values of system "unitmaterial" and what the per-object uniform block holds (UnitMaterialValues.h; LUA-FREE
// D06). A unit is in the state only while its block differs from the engine's blank one.

#include "UnitMaterialPass.h"

namespace KT1::UnitMaterial {

namespace {

const UnitMaterialState* running = nullptr;

bool Same(const UnitMaterialValues& a, const UnitMaterialValues& b) {
	return a.tintOn == b.tintOn && a.tint[0] == b.tint[0] && a.tint[1] == b.tint[1] && a.tint[2] == b.tint[2];
}

} // namespace

void UnitMaterialState::Init(int32_t maxIds) {
	units.Init(maxIds);
	written.Init(units);
	writes.clear();
	writes.reserve(units.Capacity());
	selectionSeen = 0;
	levelSeen = -1;
}

void UnitMaterialState::Remove(int32_t id) { written.Apply(units.Remove(id)); }

UnitMaterialValues ValuesFor(const UnitMaterialConfig& config, const UnitMaterialFacts& facts, int zoomLevel) {
	UnitMaterialValues values;
	// a level that is not known yet (below 0) does not hide the tint, as the widget it replaces drew before the first read
	if (!facts.selected || facts.asIcon || facts.masked || zoomLevel > config.select_max_level) return values;
	values.tint[0] = values.tint[1] = values.tint[2] = config.select_gain;
	values.tintOn = TINT_MAIN_VIEW;
	return values;
}

bool Set(UnitMaterialState& state, int32_t id, const UnitMaterialValues& values) {
	if (!state.units.InRange(id)) return false;
	const auto slot = state.units.SlotOf(id);
	const UnitMaterialValues blank;
	if (Same(slot == Core::DenseIndex::NONE ? blank : state.written[slot], values)) return false;
	if (Same(values, blank)) {
		state.Remove(id);
	} else {
		const auto at = state.units.Add(id);
		state.written[at] = values;
	}
	state.writes.push_back({id, values});
	return true;
}

const UnitMaterialState& State() {
	static const UnitMaterialState none;
	return running != nullptr ? *running : none;
}

void Running(const UnitMaterialState* state) { running = state; }

} // namespace KT1::UnitMaterial
