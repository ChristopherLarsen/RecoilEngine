/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the minimap's unit layer (see IconMinimapState.h).

#include "IconMinimapState.h"

#include <algorithm>

namespace KT1::Core::IconLexicon {

void MinimapState::Init(int32_t maxInstances) {
	const size_t n = static_cast<size_t>(std::max(maxInstances, 0));
	order.clear();
	order.reserve(n);
	instances.clear();
	instances.reserve(n);
	contacts.clear();
	contacts.reserve(n);
}

void MinimapView::SetMap(float mapX, float mapZ, int turns, float zoom, float centreX, float centreY) {
	// DESIGN: map +z goes down, clip +y goes up. Exact quarter turns keep the same pixel centres at the edges.
	constexpr float COS[] = {1.0f, 0.0f, -1.0f, 0.0f};
	constexpr float SIN[] = {0.0f, 1.0f, 0.0f, -1.0f};
	const float c = COS[turns & 3], s = SIN[turns & 3];
	const float span = 2.0f * zoom;   // DESIGN: clip space spans -1..1
	const float left = -centreX * span, top = (1.0f - centreY) * span;
	projection[0][0] = c * span / mapX;
	projection[0][1] = s * span / mapX;
	projection[2][0] = s * span / mapZ;
	projection[2][1] = -c * span / mapZ;
	projection[3][0] = c * left - s * top;
	projection[3][1] = s * left + c * top;
	projection[3][3] = 1.0f;
}

void MinimapView::Point(const float (&world)[4], float& x, float& y) const {
	const auto normalized = [&](int axis) {
		const float clip = projection[0][axis] * world[0] + projection[2][axis] * world[2] + projection[3][axis];
		return (clip + 1.0f) * 0.5f;
	};
	x = normalized(0) * w;
	y = normalized(1) * h;
}

// KT1 hot
void BuildMinimap(MinimapState& state, const IconConfig& config, const IconState& icons, std::span<const IconUnitFacts> facts,
                  std::span<const IconClass> classes, std::span<const Paint> paints, float iconScale) {
	IconParams params;
	params.force = true;   // PARITY icons I-13: the minimap is always past the switch
	params.scale = MinimapScale(config.sizes, iconScale);
	const auto classOf = [classes](int32_t def) -> const IconClass* {
		return (def >= 0 && def < static_cast<int32_t>(classes.size())) ? &classes[def] : nullptr;
	};
	const auto bornOf = [&icons](int32_t id) -> uint32_t {
		const int32_t slot = icons.units.SlotOf(id);
		return slot != DenseIndex::NONE ? icons.born[slot] : 0;
	};
	state.order.clear();
	state.instances.clear();
	state.contacts.clear();
	// `order` holds indices into `facts` until the instances are written
	for (int32_t i = 0; i < static_cast<int32_t>(facts.size()); ++i) {
		if (KindOf(classOf(facts[i].defId), facts[i], params) != IconKind::None) state.order.push_back(i);
	}
	std::sort(state.order.begin(), state.order.end(), [&bornOf, facts](int32_t a, int32_t b) {
		const uint32_t x = bornOf(facts[a].id), y = bornOf(facts[b].id);
		return x != y ? x < y : facts[a].id < facts[b].id;
	});
	size_t kept = 0;
	for (const int32_t i: state.order) {
		if (static_cast<int32_t>(kept) >= icons.limit) break;
		const IconUnitFacts& unit = facts[i];
		const IconClass* cls = classOf(unit.defId);
		const IconKind kind = KindOf(cls, unit, params);
		const bool team = unit.team >= 0 && unit.team < static_cast<int32_t>(paints.size());
		IconInstance made;
		if (!MakeInstance(config, params, cls, unit, team ? paints[unit.team] : Paint{}, kind, made)) continue;
		if (kind == IconKind::Contact) state.contacts.push_back(static_cast<int32_t>(kept));
		state.instances.push_back(made);
		state.order[kept++] = unit.id;   // never ahead of the read: kept <= the position of i
	}
	state.order.resize(kept);
}

} // namespace KT1::Core::IconLexicon
