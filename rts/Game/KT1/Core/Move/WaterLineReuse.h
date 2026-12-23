/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// A unit standing on a slope is tilted twice on every tick it is awake: the heading step tilts it to the ground normal at its
// centre, then the footprint step (CSupComGroundMoveType::AdjustCornersToWaterLine) tilts it back to the plane under its corners.
// So the footprint step never finds the unit as it left it, but it finds it the same every time. This says when the outcome of
// one step may be written again for the same words: when the step changed the direction vectors and nothing else.
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace KT1::Core::Move::WaterLineReuse {
	// the direction vectors' place in the words (SnapWaterLine): front, right and up, three floats each
	constexpr std::size_t DIRS = 9, DIR_WORDS = 9;
	using Dirs = std::array<std::uint32_t, DIR_WORDS>;

	template<std::size_t N> bool OnlyDirsChanged(const std::array<std::uint32_t, N>& before, const std::array<std::uint32_t, N>& after) {
		static_assert(N >= DIRS + DIR_WORDS);
		return std::equal(before.begin(), before.begin() + DIRS, after.begin())
			&& std::equal(before.begin() + DIRS + DIR_WORDS, before.end(), after.begin() + DIRS + DIR_WORDS);
	}
	template<std::size_t N> Dirs DirsOf(const std::array<std::uint32_t, N>& words) {
		Dirs d;
		std::copy_n(words.begin() + DIRS, DIR_WORDS, d.begin());
		return d;
	}
}
