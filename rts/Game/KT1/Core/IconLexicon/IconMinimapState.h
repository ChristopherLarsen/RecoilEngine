/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the minimap's unit layer (LUA-FREE H01, UNITDRAW §4.4, parity I-13). Each redraw uses the current
// viewer's facts, the world icon geometry and the minimap's relation colours, even below the world's switch zoom.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "IconState.h"

namespace KT1::Core::IconLexicon {

struct MinimapState {
	std::vector<int32_t> order;              // unit ids in draw order
	std::vector<IconInstance> instances;      // parallel to order
	std::vector<int32_t> contacts;           // places that are radar contacts, ascending

	void Init(int32_t maxInstances);
};

// The minimap's display pixels and world-to-clip matrix, column major. Only positions go through the map zoom
// and rotation. The world shader builds upright icons in pixels around those positions.
struct MinimapView {
	float w = 0.0f, h = 0.0f;
	float projection[4][4] = {};

	// centre in normalized map coordinates, y up. Quarter turns counterclockwise.
	void SetMap(float mapX, float mapZ, int turns, float zoom, float centreX, float centreY);
	void Point(const float (&world)[4], float& x, float& y) const;   // contact point in minimap px for Instances
};

// the layer from the facts of every seen unit, in the world set's creation order, later on top; past the set's limit the
// oldest keep their icons
void BuildMinimap(MinimapState& state, const IconConfig& config, const IconState& icons, std::span<const IconUnitFacts> facts,
                  std::span<const IconClass> classes, std::span<const Paint> paints, float iconScale);

} // namespace KT1::Core::IconLexicon
