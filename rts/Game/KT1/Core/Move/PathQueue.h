/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::PathQueue {

// A malformed mod option must not lift the limit. Only an explicit zero does that.
inline int ParseCap(std::string_view text, int fallback) {
	if (text.empty() || text.front() == '-') return fallback;
	int n = 0;
	const char* end = text.data() + text.size();
	const auto parsed = std::from_chars(text.data(), end, n);
	return parsed.ec == std::errc{} && parsed.ptr == end && n >= 0 ? n : fallback;
}

// The cap counts requests in a step of 30 a second: at another rate the same number a second. 0 (no limit) stays 0.
constexpr int CapPerStep(int cap, int stepsPerSecond) { return PerStep::Budget(cap, stepsPerSecond); }

// Keep the original processing order when nobody exhausts their allowance.
// A burst from one army never consumes another army's allowance.
template<typename Request, typename Team, typename Id>
void Select(std::vector<Request>& work, std::span<int> counts, int cap, Team teamOf, Id idOf) {
	if (cap <= 0 || work.size() <= static_cast<std::size_t>(cap)) return;
	std::fill(counts.begin(), counts.end(), 0);
	if (std::none_of(work.begin(), work.end(), [&](const auto& r) { return ++counts[teamOf(r)] > cap; })) return;

	std::sort(work.begin(), work.end(), [&](const auto& a, const auto& b) { return idOf(a) < idOf(b); });
	std::fill(counts.begin(), counts.end(), 0);
	std::size_t kept = 0;
	for (const auto& request: work) {
		if (++counts[teamOf(request)] <= cap)
			work[kept++] = request;
	}
	work.resize(kept);
}

enum class Refinement { None, Immediate, Queued };
inline Refinement NextSegment(bool coarseRemaining, std::size_t detailPoints, bool nearSegment, bool synced, bool hasOwner) {
	if (!coarseRemaining || (!nearSegment && detailPoints > 2)) return Refinement::None;
	return synced && hasOwner ? Refinement::Queued : Refinement::Immediate;
}

} // namespace KT1::Core::PathQueue
