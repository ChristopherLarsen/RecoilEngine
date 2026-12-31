/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the outline of one merged ring layer, worked out a few times a second instead of in every picture. Between two workings-out the
// caller draws the kept arcs round the rings' places of now, so an arc never trails its unit: only where two arcs meet can a small gap or a
// small overlap show. Engine-free.

#ifndef KT1_CORE_INPUT_KEPT_OUTLINE_H
#define KT1_CORE_INPUT_KEPT_OUTLINE_H

#include "Rings.h"

#include <unordered_map>
#include <vector>

namespace KT1::Core::Input {

class KeptOutline {
public:
	// The visible edges of `bands`; units[i]: whose ring bands[i] is, the rings of one unit side by side. seconds: how long an outline may
	// be kept. A ring that has gone takes its arcs with it at once. newAtOnce: a ring that was not there makes a new outline now, else it
	// waits for the next one.
	const std::vector<RingEdge>& Edges(const std::vector<RingBand>& bands, const std::vector<int>& units, float now, float seconds, bool newAtOnce) {
		if (built && SameRings(bands, units)) {
			if (SameBands(bands)) return edges;                            // nothing moved: it holds as long as that lasts
			if (Holds(now, seconds)) return edges;
			return Build(bands, units, now);
		}
		if (!built || !Holds(now, seconds) || !Moved(units, newAtOnce)) return Build(bands, units, now);
		return shown;
	}

private:
	static long long Key(int unit, int nth) { return (static_cast<long long>(unit) << 32) | static_cast<unsigned>(nth); }
	template<typename F> static void Each(const std::vector<int>& units, F f) {   // (ring, the unit's how-manieth)
		for (size_t i = 0, first = 0; i < units.size(); ++i) {
			if (units[i] != units[first]) first = i;
			f(i, static_cast<int>(i - first));
		}
	}
	bool Holds(float now, float seconds) const { return now >= at && now - at < seconds; }
	bool SameRings(const std::vector<RingBand>& bands, const std::vector<int>& units) const { return bands.size() == was.size() && units == owners; }
	bool SameBands(const std::vector<RingBand>& bands) const {
		for (size_t i = 0; i < bands.size(); ++i) {
			const auto& a = bands[i];
			const auto& b = was[i];
			if (a.x != b.x || a.z != b.z || a.inner != b.inner || a.outer != b.outer) return false;
		}
		return true;
	}
	// the kept edges with the places the rings have now in the list; false: a new ring wants a new outline
	bool Moved(const std::vector<int>& units, bool newAtOnce) {
		place.clear();
		Each(units, [&](size_t i, int nth) { place.emplace(Key(units[i], nth), i); });
		std::vector<size_t> to(owners.size(), units.size());
		size_t found = 0;
		Each(owners, [&](size_t i, int nth) {
			const auto it = place.find(Key(owners[i], nth));
			if (it == place.end()) return;
			to[i] = it->second;
			++found;
		});
		if (newAtOnce && found < units.size()) return false;
		shown.clear();
		for (auto e: edges) {
			e.band = to[e.band];
			if (e.band < units.size()) shown.push_back(e);
		}
		return true;
	}
	const std::vector<RingEdge>& Build(const std::vector<RingBand>& bands, const std::vector<int>& units, float now) {
		edges = LayerEdges(bands);
		was = bands;
		owners = units;
		at = now;
		built = true;
		return edges;
	}

	bool built = false;
	float at = 0;
	std::vector<RingBand> was;
	std::vector<int> owners;
	std::vector<RingEdge> edges, shown;
	std::unordered_map<long long, size_t> place;
};

} // namespace KT1::Core::Input

#endif
