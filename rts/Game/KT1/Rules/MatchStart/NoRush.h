/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchStart: a map's own no-rush circle, as the map list (data/map_list.json) gives it. Engine-free.

#ifndef KT1_RULES_MATCHSTART_NORUSH_H
#define KT1_RULES_MATCHSTART_NORUSH_H

#include <cstdint>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/MatchStart/StartState.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"

namespace KT1::NoRush {

// PARITY:15-060 (DS-000263) the original's map file carries one radius for the map and an offset for each army's start point
struct Circle {
	float radius = 0;                                     // elmos; 0: the map gives none
	std::vector<Core::MatchStart::Place> offsets;         // elmos, by start point (point - 1); the centre moved off the start
};

// `maps`: the map list's records. "noRushRadius": elmos. "noRushOffsets": one [dx, dz] per start spot, elmos
inline Circle Listed(const Data::Node& maps, std::string_view map) {
	const auto number = [](const Data::Node* n) {
		float v = 0;
		if (n != nullptr && n->kind == Data::Node::Kind::Number) Data::ReadNumber(n->text, v);
		return v;
	};
	Circle out;
	for (const Data::Node& m : maps.items) {
		const Data::Node* name = m.Find("name");
		if (name == nullptr || name->text != map) continue;
		out.radius = number(m.Find("noRushRadius"));
		if (const Data::Node* offsets = m.Find("noRushOffsets"); offsets != nullptr) {
			for (const Data::Node& p : offsets->items) {
				const bool pair = p.kind == Data::Node::Kind::List && p.items.size() > 1;
				out.offsets.push_back({pair ? number(&p.items[0]) : 0, 0, pair ? number(&p.items[1]) : 0});
			}
		}
		return out;
	}
	return out;
}

// the circle's centre for an army that starts at `start` on the map's start point `point` (from 1; 0: none)
inline Core::MatchStart::Place Centre(const Core::MatchStart::Place& start, const std::vector<Core::MatchStart::Place>& offsets, int32_t point) {
	if (point < 1 || static_cast<size_t>(point) > offsets.size()) return start;
	const auto& by = offsets[point - 1];
	return {start.x + by.x, start.y, start.z + by.z};
}

} // namespace KT1::NoRush

#endif
