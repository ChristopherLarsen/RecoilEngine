/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: which of a unit's death animations this death plays, and how fast (death-motion, step E4 of
// docs/plans/animations/death-animations-plan.md). The wreck book times the wreck by it and the unit script plays the clip by it, each for
// itself: the draw is a plain function of the match's seed, the unit and the step, so the two always agree and nothing is saved.
// No engine include.
//
// PARITY: Unit.lua ChooseAnimBlock (lines 1689-1707) and PlayAnimationThread (1712-1739): one block of Display.AnimationDeath by its
// Weight, then a rate anywhere between its AnimationRateMin and AnimationRateMax.

#ifndef KT1_CORE_WRECKS_DEATH_VARIANTS_H
#define KT1_CORE_WRECKS_DEATH_VARIANTS_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Wrecks/DeathTiming.h"

namespace KT1::Core::Wrecks::DeathVariants {

constexpr int CLIPS = 5;    // Death, Death2 to Death5; PARITY: the most blocks a unit has (SRL0310, Display.AnimationDeath)

struct Variant {
	int clip = 1;           // 1 to CLIPS: the clip of our model that shows it
	int weight = 0;
	float clipS = 0;        // the original clip's seconds at rate 1
	float rateMin = 1, rateMax = 1;
};
using List = std::vector<Variant>;   // in the blueprint's order, which the choice depends on

// customParams death_variants: "clip:weight:seconds:rate_min:rate_max", one a variant, with a space between. A broken text is no list.
inline List Parse(std::string_view text) {
	constexpr size_t FIELDS = 5;
	List out;
	while (!text.empty()) {
		if (text.front() == ' ') { text.remove_prefix(1); continue; }
		std::string_view word = text.substr(0, text.find(' '));
		text.remove_prefix(word.size());
		std::array<float, FIELDS> field{};
		for (size_t i = 0; i < FIELDS; ++i) {
			const size_t colon = word.find(':');
			if ((colon == std::string_view::npos) != (i + 1 == FIELDS)) return {};
			const std::string number(word.substr(0, colon));
			char* end = nullptr;
			field[i] = std::strtof(number.c_str(), &end);
			if (number.empty() || end != number.c_str() + number.size()) return {};
			if (colon != std::string_view::npos) word.remove_prefix(colon + 1);
		}
		const Variant v{static_cast<int>(field[0]), static_cast<int>(field[1]), field[2], field[3], field[4]};
		if (v.clip < 1 || v.clip > CLIPS || v.weight < 1 || !(v.clipS > 0) || !(v.rateMin > 0) || !(v.rateMax >= v.rateMin)) return {};
		out.push_back(v);
	}
	return out;
}

// the two draws of one death
struct Draw {
	uint32_t choice = 0;
	float rate = 0.5f;      // 0 to 1
};
inline Draw DrawFor(uint64_t seed, int unit, int step) {
	// DESIGN: a public-domain mixer (MurmurHash3's last step on a running sum): one bit of any input changes about half of the result
	constexpr int FOLD = 33;
	uint64_t x = seed ^ (static_cast<uint64_t>(static_cast<uint32_t>(unit)) << 32 | static_cast<uint32_t>(step));
	const auto next = [&x]() {
		x += 0x9e3779b97f4a7c15ull;
		uint64_t z = x;
		z = (z ^ (z >> FOLD)) * 0xff51afd7ed558ccdull;
		z = (z ^ (z >> FOLD)) * 0xc4ceb9fe1a85ec53ull;
		return z ^ (z >> FOLD);
	};
	constexpr int TOP_24 = 40;               // DESIGN: as many bits as a float holds exactly
	constexpr float UNIT = 1.0f / 16777216.0f;   // DESIGN: 2 to the -24
	Draw d;
	d.choice = static_cast<uint32_t>(next() >> 32);
	d.rate = static_cast<float>(next() >> TOP_24) * UNIT;
	return d;
}

// PARITY: ChooseAnimBlock draws a whole number from 0 to the weights' sum, both included (faf-re Sim.cpp cfunc_RandomSimL), and takes the first
// block whose running sum, begun at 1, is above it. So the first block has one chance more than its weight.
inline size_t Choose(const List& list, uint32_t choice) {
	uint64_t total = 0;
	for (const Variant& v : list) total += static_cast<uint64_t>(v.weight);
	const uint64_t num = ((total + 1) * choice) >> 32;
	uint64_t sum = 1;
	for (size_t i = 0; i < list.size(); ++i) {
		sum += static_cast<uint64_t>(list[i].weight);
		if (num < sum) return i;
	}
	return 0;
}

struct Played {
	int clip = 1;
	float seconds = 0;      // how long it lasts in this death
	float slower = 1;       // over its time at the mean rate, by which the sea-floor line was read
};
// `defS`: customParams death_anim_s. A unit without variants, or without a death animation, keeps it.
inline Played Of(const List& list, const Draw& draw, float defS) {
	if (list.empty() || !(defS > 0)) return {1, defS, 1};
	const Variant& v = list[Choose(list, draw.choice)];
	const float rate = v.rateMin + draw.rate * (v.rateMax - v.rateMin);
	return {v.clip, v.clipS / rate, (v.rateMin + v.rateMax) * 0.5f / rate};
}

// the hull reaches each depth sooner in a faster clip. DESIGN: the line was read from the first clip only and serves them all
inline Timing::FloorTouch Touch(Timing::FloorTouch line, const Played& played) { return {line.start * played.slower, line.perMu * played.slower}; }

} // namespace KT1::Core::Wrecks::DeathVariants

#endif
