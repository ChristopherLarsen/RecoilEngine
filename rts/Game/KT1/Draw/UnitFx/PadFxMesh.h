/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the two meshes of the teleport pad's whirlwind (PadFxShaders.h). Engine-free.

#ifndef KT1_UNIT_FX_PAD_MESH_H
#define KT1_UNIT_FX_PAD_MESH_H

#include <utility>
#include <vector>

#include "Game/KT1/Draw/UnitFx/PadFxShaders.h"

namespace KT1::UnitFx {

inline std::vector<float> PadFunnelMesh() {
	std::vector<float> m;
	const auto at = [&m](int layer, int s, int r) {
		m.insert(m.end(), {static_cast<float>(s) / PAD_SECTORS, static_cast<float>(r) / PAD_RINGS, static_cast<float>(layer)});
	};
	for (int l = 0; l < PAD_LAYERS; l++)
		for (int s = 0; s < PAD_SECTORS; s++)
			for (int r = 0; r < PAD_RINGS; r++) {      // front faces look inwards
				at(l, s, r); at(l, s + 1, r); at(l, s + 1, r + 1);
				at(l, s, r); at(l, s + 1, r + 1); at(l, s, r + 1);
			}
	return m;
}

inline std::vector<float> PadPieceMesh() {
	std::vector<float> m;
	const auto quad = [&m](float x0, float x1, float id) {
		for (const auto& c : {std::pair{x0, -1.0f}, {x1, -1.0f}, {x1, 1.0f}, {x0, -1.0f}, {x1, 1.0f}, {x0, 1.0f}})
			m.insert(m.end(), {c.first, c.second, id});
	};
	const int pieces = PAD_DUST + PAD_WISPS + PAD_SPARKS + PAD_PULL + 2 + PAD_DEBRIS;   // DESIGN: the flash and the ring
	for (int i = 0; i < pieces; i++) {
		const int bends = i >= PAD_DUST && i < PAD_DUST + PAD_WISPS ? PAD_BENDS : 1;
		for (int b = 0; b < bends; b++)
			quad(-1.0f + 2.0f * static_cast<float>(b) / bends, -1.0f + 2.0f * static_cast<float>(b + 1) / bends, static_cast<float>(i));
	}
	return m;
}

} // namespace KT1::UnitFx

#endif
