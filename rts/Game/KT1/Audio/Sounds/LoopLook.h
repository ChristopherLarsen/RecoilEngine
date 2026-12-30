/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 port 23-031: who sounds in a shared loop: by definition the unit nearest the listener and how many there are. No engine include.
#pragma once

#include <map>
#include <optional>
#include <vector>

#include "Policy.h"

namespace KT1::Audio::Rules {

struct LoopKind {
	Worker near;
	int count = 0;
	bool operator==(const LoopKind& o) const { return near.unit == o.near.unit && near.distance == o.near.distance && count == o.count; }
};

// a kind starts its next pass only when the last one's time is up, or when it never had one
inline bool PassDue(const std::map<int, LoopPass>& next, int def, float now) {
	const auto at = next.find(def);
	return at == next.end() || !(now < at->second.next);
}

// When the loops look for passes to start: 10 times a second, not on every picture. A pass that falls due before the middle of
// the way to the next look starts now, so that passes follow each other as closely as with a look on every picture.
struct LookTurn {
	static constexpr float EVERY = 0.1f, AHEAD = EVERY / 2;   // DESIGN: seconds
	float next = 0.0f;
	// whether it is time; a late look does not shift the ones after it, and a clock set back starts anew
	bool Take(float now) {
		if (now < next && next - now <= EVERY) return false;
		next = (now - next < EVERY && now >= next) ? next + EVERY : now + EVERY;
		return true;
	}
};

struct Heard { int def = 0; float distance = 0.0f; };   // squared
// matters(unit): false for one whose kind starts nothing now: it is not read. read(unit): nothing when it is not heard; reach 0: any distance
template<class Matters, class Read>
std::map<int, LoopKind> GatherKinds(const std::vector<int>& units, float reach, const Matters& matters, const Read& read) {
	std::map<int, LoopKind> kinds;
	for (const int unit: units) {
		if (!matters(unit)) continue;
		const std::optional<Heard> u = read(unit);
		if (!u || (reach > 0.0f && u->distance > reach * reach)) continue;
		LoopKind& k = kinds[u->def];
		if (k.count++ == 0 || u->distance < k.near.distance) k.near = {unit, u->distance};
	}
	return kinds;
}

} // namespace KT1::Audio::Rules
