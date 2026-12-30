/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_HUD_PLACES_LAYOUT_CHECKS_H
#define KT1_HUD_PLACES_LAYOUT_CHECKS_H

#include <cstdio>
#include <string>
#include <vector>

#include "Game/KT1/Core/HudPlaces/Places.h"

namespace HudPlacesTest {

using namespace KT1::Core::HudPlaces;

inline std::string Shown(const std::vector<float>& numbers) {
	std::string out;
	for (const float n: numbers) {
		char text[32];
		std::snprintf(text, sizeof(text), "%g", n);
		if (!out.empty()) out += ',';
		out += text;
	}
	return out;
}
inline std::string Boxes(const Layout& layout) {
	std::string out;
	layout.Each([&](Id id) {
		const Box b = layout.BoxOf(id);
		if (!out.empty()) out += ' ';
		out += std::string(NAMES[At(id)]) + ':' + Shown({b.x, b.y, b.w, b.h});
	});
	return out;
}
inline bool Clear(const Layout& layout) {       // every panel on the screen, none on another
	bool good = true;
	layout.Each([&](Id id) {
		const Box b = layout.BoxOf(id);
		if (b.x < 0 || b.y < 0 || b.x + b.w > layout.Width() || b.y + b.h > layout.Height()) good = false;
		for (const Box& o: layout.Others(id)) if (Meet(o, b)) good = false;
	});
	return good;
}

} // namespace HudPlacesTest

#endif
