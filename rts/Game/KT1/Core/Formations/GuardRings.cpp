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

void ShieldIndices(std::span<const RingPlace> places, int32_t shieldCount, const GuardValues& P, std::vector<int32_t>& out) {
	out.clear();
	if (shieldCount <= 0 || places.empty()) return;
	int32_t remainingShields = std::min(shieldCount, static_cast<int32_t>(places.size()));
	int32_t ringIndex = 0;
	size_t start = 0;
	while (start < places.size()) {
		size_t end = start + 1;
		while (end < places.size() && places[end].ring == places[start].ring) ++end;
		const int32_t capacity = static_cast<int32_t>(end - start);
		const int32_t remainingUnits = static_cast<int32_t>(places.size() - start);
		const Num pool = static_cast<Num>(remainingUnits + capacity) + P.shieldPoolOffset;
		Num shieldsInRing = 0;
		if (ringIndex == 0 || static_cast<Num>(remainingShields) >= pool * P.shieldHalfShare)
			shieldsInRing = std::min(static_cast<Num>(capacity) / 2, static_cast<Num>(remainingShields));
		else if (static_cast<Num>(remainingShields) >= pool * P.shieldThirdShare)
			shieldsInRing = std::min(static_cast<Num>(capacity) / 3, static_cast<Num>(remainingShields));
		const Num fit = static_cast<Num>(remainingShields - (remainingUnits - capacity));   // no shield left unpackable
		if (fit > shieldsInRing) shieldsInRing = fit;
		if (shieldsInRing > 0) {
			const Num unitsPerShield = static_cast<Num>(capacity) / shieldsInRing;
			Num nextShield = unitsPerShield - P.shieldStepEpsilon;
			for (int32_t i = 1; i <= capacity; ++i) {
				if (static_cast<Num>(i) < nextShield) continue;
				if (remainingShields <= 0) break;
				out.push_back(static_cast<int32_t>(start) + i - 1);
				--remainingShields;
				nextShield = nextShield + unitsPerShield;
			}
		}
		++ringIndex;
		start = end;
	}
}

void ChoosePlaces(std::span<const RingPlace> places, std::span<const Num> cosA, std::span<const Num> sinA, Num gx, Num gz,
                  std::span<const GuardUnit> units, Num mu, std::vector<GuardPlace>& out, const GuardValues& values) {
	out.assign(units.size(), {});
	std::vector<size_t> shieldOrder, otherOrder;
	for (size_t i = 0; i < units.size(); ++i) (units[i].shield ? shieldOrder : otherOrder).push_back(i);
	std::sort(shieldOrder.begin(), shieldOrder.end(), [&units](size_t a, size_t b) { return units[a].id < units[b].id; });
	std::vector<int32_t> designated;
	ShieldIndices(places, static_cast<int32_t>(shieldOrder.size()), values, designated);
	std::vector<bool> isDesignated(places.size(), false);
	for (const int32_t d: designated)
		if (d >= 0 && static_cast<size_t>(d) < places.size()) isDesignated[static_cast<size_t>(d)] = true;
	std::vector<bool> free(places.size(), true);
	const auto nearest = [&places, &cosA, &sinA, &free, &isDesignated, gx, gz, mu](const GuardUnit& u, bool designatedOnly) {
		int32_t best = -1;
		Num bd = 0;
		for (size_t i = 0; i < places.size(); ++i) {
			if (!free[i] || (designatedOnly && !isDesignated[i])) continue;
			const Num ax = gx + cosA[i] * places[i].distance * mu - u.x;
			const Num az = gz + sinA[i] * places[i].distance * mu - u.z;
			const Num d = ax * ax + az * az;
			if (best < 0 || d < bd) {
				best = static_cast<int32_t>(i);
				bd = d;
			}
		}
		return best;
	};
	const auto assign = [&](size_t unitIndex, bool shieldsOnly) {
		const GuardUnit& u = units[unitIndex];
		int32_t best = nearest(u, shieldsOnly);
		if (best < 0 && shieldsOnly) best = nearest(u, false);   // designated places spent: any free place
		GuardPlace g;
		g.unit = u.id;
		g.place = best;
		if (best >= 0) {
			free[static_cast<size_t>(best)] = false;
			g.dx = cosA[static_cast<size_t>(best)] * places[static_cast<size_t>(best)].distance * mu;
			g.dz = sinA[static_cast<size_t>(best)] * places[static_cast<size_t>(best)].distance * mu;
		}
		out[unitIndex] = g;
	};
	for (const size_t i: shieldOrder) assign(i, true);
	for (const size_t i: otherOrder) assign(i, false);
}

bool RingsWanted(int32_t units) { return units >= MIN_GROUP; }

} // namespace KT1::Core::Formations
