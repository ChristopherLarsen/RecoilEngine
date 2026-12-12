/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the generic fallback icon (port leaf 19-049): a unit with no icon of its own (an unidentified radar
// contact, a def without an icon class) shows a grey shape by its layer: structure, land, naval, submerged, air.
// No engine include.

#ifndef KT1_CORE_ICON_GENERIC_ICON_H
#define KT1_CORE_ICON_GENERIC_ICON_H

#include "IconClass.h"
#include "IconState.h"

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

} // namespace KT1::Core::IconLexicon

#endif
