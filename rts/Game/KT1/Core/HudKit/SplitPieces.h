/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// How many pieces a weapon's shell splits into, for the damage a card shows. No engine include.

#ifndef KT1_CORE_HUD_KIT_SPLIT_PIECES_H
#define KT1_CORE_HUD_KIT_SPLIT_PIECES_H

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace KT1::Core::HudKit {

// PARITY: lua/ui/game/unitviewDetail.lua:612-617: the damage shown is multiplied by each split down the chain (Physics.Fragments).
// Only burst_fragments shells: a torpedo that splits names no Fragments in the original, so its card shows one torpedo's damage.
// `params`: the weapon's customParams, a map of strings; the keys and rounding are those of the split itself (KT1Damage.cpp).
template <class Params>
float SplitPieces(const Params& params) {
	const auto pattern = params.find("impact_pattern");
	if (pattern == params.end() || pattern->second != "burst_fragments") return 1.0f;
	const auto count = [&](const char* key) {
		const auto found = params.find(key);
		return found == params.end() ? 1.0f : std::max(1.0f, std::floor(std::strtof(found->second.c_str(), nullptr)));
	};
	return count("frag_count") * count("frag2_count");
}

} // namespace KT1::Core::HudKit

#endif
