/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000050: a transport's hover height, elmos above the reference. The original's Air.TransportHoverHeight is baked
// as customParams supcom_air_load_height (mov_roster.lua); supcom_air_transport_hover_height, when a def sets it, wins.

#pragma once

#include <algorithm>
#include <optional>

namespace KT1::Core::Carry {

inline float TransportHoverHeightOf(std::optional<float> own, std::optional<float> loadHeight)
{
	if (own) return std::max(0.0f, *own);
	if (loadHeight) return std::max(0.0f, *loadHeight);
	return 0.0f;
}

} // namespace KT1::Core::Carry
