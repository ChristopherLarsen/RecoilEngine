/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <array>
#include <cstdint>

namespace KT1::Core::Move {

// Scratch space for one HAPFS DoSearch with one move definition and fixed
// constraints. The slot is just a hint. Always compare the full node index.
// No collision, cost, mobile, direction or parent state is stored here.
class NodeTerrain {
public:
	struct Sample { float speed; bool inside; };
	NodeTerrain() : used{} {}

	template<class Evaluate>
	Sample Lookup(unsigned node, unsigned x, unsigned z, Evaluate evaluate)
	{
		// Most neighbors are two squares apart. Mix both axes even when
		// the linear map stride is an exact multiple of the table size.
		const unsigned slot = ((x >> 1) + 29u * (z >> 1)) & 255u;
		auto& word = used[slot >> 6];
		const auto bit = std::uint64_t{1} << (slot & 63u);
		if ((word & bit) && keys[slot] == node)
			return values[slot];

		const Sample sample = evaluate();
		keys[slot] = node;
		values[slot] = sample;
		word |= bit;
		return sample;
	}

private:
	std::array<std::uint64_t, 4> used;
	std::array<unsigned, 256> keys;
	std::array<Sample, 256> values;
};

} // namespace KT1::Core::Move
