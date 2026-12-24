/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core: group guard rings (GuardRings.h). No engine include.

#include "GuardRings.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace KT1::Core::Formations {

namespace {
constexpr Num FULL_TURN_DEG = 360;
constexpr Num HALF_TURN = static_cast<Num>(3.14159265358979323846);
constexpr Num RADIANS = HALF_TURN / 180;               // a degree
constexpr Num TURN_NEAR = static_cast<Num>(0.06);      // PARITY:CAiFormationInstance.cpp:3882-3895: the share of the turn left, an update: near the unit
constexpr Num TURN_FAR = static_cast<Num>(0.01);       // and at the farthest slot
constexpr Num SMOOTH = static_cast<Num>(0.1);          // PARITY:CAiFormationInstance.cpp:3870-3915: the share of the way to its place, an update

Num Wrap(Num a) {   // to within half a turn
	while (a > HALF_TURN) a = a - 2 * HALF_TURN;
	while (a < -HALF_TURN) a = a + 2 * HALF_TURN;
	return a;
}

// each slot goes `share` of the way to its place now
void Offsets(std::vector<GuardSlot>& slots, const GuardedNow& at, Num builtHeading, Num mu, const GuardTrig& trig, Num share) {
	std::vector<std::pair<Num, Num>> offs;
	Num mx = 0, mz = 0;
	for (const GuardSlot& s: slots) {
		const Num fx = trig.sin(builtHeading + s.turn), fz = trig.cos(builtHeading + s.turn);
		Num x = 0, z = 0;
		SlotWorld(0, 0, fx, fz, fz, -fx, s.across, s.behind, mu, x, z);
		offs.push_back({x, z});
		mx = mx + x;
		mz = mz + z;
	}
	const Num n = static_cast<Num>(slots.size());
	for (size_t i = 0; i < slots.size(); ++i) {
		const Num x = at.x + offs[i].first - mx / n, z = at.z + offs[i].second - mz / n;
		slots[i].x = share >= 1 ? x : slots[i].x + (x - slots[i].x) * share;
		slots[i].z = share >= 1 ? z : slots[i].z + (z - slots[i].z) * share;
	}
}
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
	if (n < 1) return;
	const Num step = BaseFootprint(footprints) + P.spacingExtra;
	int32_t left = n;
	int32_t ring = P.firstRing;
	if (P.ringPlaces <= 0 || ring <= 0) return;   // the Lua would not end: refused here
	while (left > 0) {
		const int32_t places = P.ringPlaces * ring;
		const int32_t take = (static_cast<Num>(left) < P.squeeze * static_cast<Num>(places)) ? left : std::min(places, left);
		for (int32_t i = 0; i < take; ++i)
			out.push_back({ring, static_cast<Num>(ring) * step, static_cast<Num>(i + 1) * FULL_TURN_DEG / static_cast<Num>(take)});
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

std::vector<GuardSlot> LayGuards(std::span<const GuardUnit> units, const GuardedNow& at, Num mu, const GuardValues& P, const GuardTrig& trig) {
	std::vector<Num> footprints;
	std::vector<UnitId> shields, others;
	std::vector<Member> members;
	Pairing o;
	Num largest = 0;
	for (const GuardUnit& u: units) largest = std::max(largest, u.footprint);
	for (const GuardUnit& u: units) {
		footprints.push_back(u.footprint);
		(u.shield ? shields : others).push_back(u.id);
		Member m;
		m.id = u.id;
		m.x = u.x;
		m.z = u.z;
		m.cat = u.shield ? Category::Shield : Category::Front;   // the script's two kinds
		m.footprint = largest;
		members.push_back(m);
		o.headX = o.headX + u.headX;
		o.headZ = o.headZ + u.headZ;
	}
	std::vector<RingPlace> places;
	Places(footprints, P, places);
	std::vector<int32_t> designated;
	ShieldIndices(places, static_cast<int32_t>(shields.size()), P, designated);
	std::vector<Slot> slots;
	size_t shield = 0, other = 0;
	for (size_t i = 0; i < places.size(); ++i) {
		const bool forShield = std::find(designated.begin(), designated.end(), static_cast<int32_t>(i)) != designated.end();
		const std::vector<UnitId>& kind = forShield ? shields : others;
		size_t& next = forShield ? shield : other;
		if (next >= kind.size()) continue;   // no guard of its kind is left: not filled
		Slot s;
		s.id = kind[next++];
		s.across = places[i].distance * trig.sin(places[i].angle * RADIANS);
		s.behind = places[i].distance * trig.cos(places[i].angle * RADIANS);
		slots.push_back(s);
	}
	o.fx = trig.sin(at.heading);
	o.fz = trig.cos(at.heading);
	o.mu = mu;
	Assign(slots, members, o);
	std::vector<GuardSlot> out;
	for (const Slot& s: slots) out.push_back({s.id, s.across, s.behind});
	Offsets(out, at, at.heading, mu, trig, 1);
	return out;
}

void MoveGuards(std::vector<GuardSlot>& slots, const GuardedNow& at, Num builtHeading, Num mu, const GuardTrig& trig) {
	const auto away = [](const GuardSlot& s) { return std::sqrt(s.across * s.across + s.behind * s.behind); };
	Num farthest = 0;
	for (const GuardSlot& s: slots) farthest = std::max(farthest, away(s));
	const Num turned = Wrap(at.heading - builtHeading);
	for (GuardSlot& s: slots) {
		const Num share = farthest > 0 ? TURN_NEAR + (TURN_FAR - TURN_NEAR) * (away(s) / farthest) : TURN_NEAR;   // DESIGN: even between the two
		s.turn = Wrap(s.turn + Wrap(turned - s.turn) * share);
	}
	Offsets(slots, at, builtHeading, mu, trig, SMOOTH);
}

} // namespace KT1::Core::Formations
