/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core: group guard rings (GuardRings.h). No engine include.

#include "GuardRings.h"

#include <algorithm>

namespace KT1::Core::Formations {

namespace {
constexpr int32_t MIN_GROUP = 2;      // REQ FRM-005 v1 R3: two or more units guarding one
constexpr Num FULL_TURN_DEG = 360;    // PARITY:frm_guard.lua `i * 360 / take`
} // namespace

Num BaseFootprint(std::span<const Num> footprints) {
	// kinds in first-seen order, then sorted (the Lua's table.sort on numbers)
	std::vector<Num> kinds;
	std::vector<int32_t> count;
	for (const Num f: footprints) {
		const auto it = std::find(kinds.begin(), kinds.end(), f);
		if (it == kinds.end()) {
			kinds.push_back(f);
			count.push_back(1);
		} else {
			++count[static_cast<size_t>(it - kinds.begin())];
		}
	}
	if (kinds.empty()) return 0;
	std::vector<size_t> order(kinds.size());
	for (size_t i = 0; i < order.size(); ++i) order[i] = i;
	std::sort(order.begin(), order.end(), [&kinds](size_t a, size_t b) { return kinds[a] < kinds[b]; });
	const Num share = static_cast<Num>(footprints.size()) / static_cast<Num>(kinds.size());
	for (const size_t i: order)
		if (static_cast<Num>(count[i]) >= share) return kinds[i];
	return kinds[order[0]];
}

void Places(std::span<const Num> footprints, const GuardValues& P, std::vector<RingPlace>& out) {
	out.clear();
	const int32_t n = static_cast<int32_t>(footprints.size());
	if (n < MIN_GROUP) return;
	const Num step = BaseFootprint(footprints) + P.spacingExtra;
	int32_t left = n;
	int32_t ring = P.firstRing;
	if (P.ringPlaces <= 0 || ring <= 0) return;   // the Lua would not end: refused here
	while (left > 0) {
		const int32_t places = P.ringPlaces * ring;
		const int32_t take = (static_cast<Num>(left) < P.squeeze * static_cast<Num>(places)) ? left : std::min(places, left);
		for (int32_t i = 0; i < take; ++i)
			out.push_back({ring, static_cast<Num>(ring) * step, static_cast<Num>(i) * FULL_TURN_DEG / static_cast<Num>(take)});
		left -= take;
		++ring;
	}
}

void ChoosePlaces(std::span<const RingPlace> places, std::span<const Num> cosA, std::span<const Num> sinA, Num gx, Num gz,
                  std::span<const GuardUnit> units, Num mu, std::vector<GuardPlace>& out) {
	out.clear();
	std::vector<bool> free(places.size(), true);
	for (const GuardUnit& u: units) {
		int32_t best = -1;
		Num bd = 0;
		for (size_t i = 0; i < places.size(); ++i) {
			if (!free[i]) continue;
			const Num ax = gx + cosA[i] * places[i].distance * mu - u.x;
			const Num az = gz + sinA[i] * places[i].distance * mu - u.z;
			const Num d = ax * ax + az * az;
			if (best < 0 || d < bd) {
				best = static_cast<int32_t>(i);
				bd = d;
			}
		}
		GuardPlace g;
		g.unit = u.id;
		g.place = best;
		if (best >= 0) {
			free[static_cast<size_t>(best)] = false;
			g.dx = cosA[best] * places[best].distance * mu;
			g.dz = sinA[best] * places[best].distance * mu;
		}
		out.push_back(g);
	}
}

bool RingsWanted(int32_t units) { return units >= MIN_GROUP; }

} // namespace KT1::Core::Formations
