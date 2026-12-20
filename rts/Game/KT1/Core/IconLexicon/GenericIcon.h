/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the generic fallback icon (port leaf 19-049): a unit with no icon of its own (an unidentified radar
// contact, a def without an icon class) shows a grey shape by its layer: structure, land, naval, submerged, air.
// No engine include.

#ifndef KT1_CORE_ICON_GENERIC_ICON_H
#define KT1_CORE_ICON_GENERIC_ICON_H

#include "IconClass.h"
#include "IconState.h"
#include <algorithm>
#include <cmath>

namespace KT1::Core::IconLexicon {

enum class GenericLayer : uint8_t { Structure, Land, Naval, Sub, Air };

inline GenericLayer GenericLayerOf(bool structure, ContactLayer layer) {
	if (structure) return GenericLayer::Structure;
	switch (layer) {
		case ContactLayer::Air: return GenericLayer::Air;
		case ContactLayer::Naval: return GenericLayer::Naval;
		case ContactLayer::Sub: return GenericLayer::Sub;
		default: return GenericLayer::Land;
	}
}

// DESIGN: the land and air shapes are the ones contacts always had; the others are told apart by their outline
inline Shape GenericShape(GenericLayer layer) {
	switch (layer) {
		case GenericLayer::Structure: return Shape::Square;
		case GenericLayer::Naval: return Shape::Rect;
		case GenericLayer::Sub: return Shape::Circle;
		case GenericLayer::Air: return Shape::Triangle;
		default: return Shape::Diamond;
	}
}

// Inscribed circle about the contact's shown point, excluding space for
// bars below it. Never use a hidden model's size or selection volume.
// DS-000020: any drawn icon, own or enemy, as pick geometry: the original picks by mesh bounds plus a 4 px tolerance and
// never by an icon size; the engine's iconRadius comes from the transparent lex3_none icon (about 1.4 px)
inline float DrawnPickRadius(const IconState& state, int id) {
	if (!state.units.Has(id)) return 0;
	const auto slot = state.units.SlotOf(id);
	const int place = state.place[slot];
	if (place < 0 || place >= static_cast<int>(state.instances.size()) || place >= static_cast<int>(state.order.size())) return 0;
	if (state.order[place] != id) return 0;
	const auto& icon = state.instances[place];
	return std::max(0.0f, std::min(icon.width * 0.5f, icon.height * 0.5f - std::abs(icon.lift)));
}

inline float ContactPickRadius(const IconState& state, int id) {
	if (!state.units.Has(id) || state.kind[state.units.SlotOf(id)] != static_cast<uint8_t>(IconKind::Contact)) return 0;
	return DrawnPickRadius(state, id);
}

} // namespace KT1::Core::IconLexicon

#endif
