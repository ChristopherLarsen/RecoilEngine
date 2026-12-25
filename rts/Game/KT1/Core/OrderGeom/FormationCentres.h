/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the formation centre of each unit's queued formation legs (UI-153 R7, R27). A formation move hands every unit
// its own slot point, but the original draws the group's order line to the point the player clicked, shared by the group.
// Formations notes each slot order it gives (slot point and the move's centre); the order lines read a leg's centre back
// and draw the leg there, so the units of one formation move share one line and one marker per waypoint. Engine-free.
// Draw-side only: written by the synced rule, read by the draw, never read by synced code, not saved (after a load the
// legs given before it draw to their slots until the next formation move).

#ifndef KT1_CORE_ORDERGEOM_FORMATION_CENTRES_H
#define KT1_CORE_ORDERGEOM_FORMATION_CENTRES_H

#include <cmath>
#include <cstddef>
#include <iterator>
#include <unordered_map>
#include <vector>

namespace KT1 {
namespace Core {
namespace OrderGeom {

class FormationCentres {
public:
	struct Leg { float sx, sz, cx, cz; };
	static constexpr size_t MAX_LEGS = 64;   // DESIGN: per unit; the oldest leg goes first (a queue rarely draws more)
	static constexpr float MATCH = 6.0f;     // DESIGN: elmos; the engine snaps a move order up to ~4 elmos (L20247 probe), slots stand >= 20 apart

	// a slot order given: a fresh (unqueued) order replaces the unit's legs, a queued one adds to them
	void Note(int unit, float sx, float sz, float cx, float cz, bool queued) {
		std::vector<Leg>& v = legs[unit];
		if (!queued) v.clear();
		if (v.size() >= MAX_LEGS) v.erase(v.begin());
		v.push_back({sx, sz, cx, cz});
	}
	void Forget(int unit) { legs.erase(unit); }
	void Clear() { legs.clear(); }
	size_t Units() const { return legs.size(); }

	// the centre of the unit's formation leg at (x, z), newest first; false: not a formation leg
	bool Centre(int unit, float x, float z, float& cx, float& cz) const {
		const auto it = legs.find(unit);
		if (it == legs.end()) return false;
		for (auto l = it->second.rbegin(); l != it->second.rend(); ++l) {
			if (std::fabs(l->sx - x) <= MATCH && std::fabs(l->sz - z) <= MATCH) { cx = l->cx; cz = l->cz; return true; }
		}
		return false;
	}

	// UI-153 R27: the route steps the orders rule puts at the head of a cut slot move (plain moves, not noted) are each
	// unit's own; while a formation leg follows them they are not drawn, so the formation's units share their first leg.
	// Returns how many head legs to drop: the non-centred moves before the first centred leg (0 when none is centred).
	template <typename LegT> static size_t RouteHead(const std::vector<LegT>& legs, int moveId) {
		size_t i = 0;
		while (i < legs.size() && !legs[i].centred && legs[i].id == moveId) ++i;
		return i < legs.size() && legs[i].centred ? i : 0;
	}

	// drop the units the keep test refuses (dead ones)
	template <typename Keep> void Prune(Keep keep) {
		for (auto it = legs.begin(); it != legs.end();) it = keep(it->first) ? std::next(it) : legs.erase(it);
	}

	// while one lives, the orders given are the rule's first answer to a formation order: they may leave its one mark. What the
	// rule gives later to keep the formation (a retry, a new pairing) may not.
	struct Answer {
		explicit Answer(FormationCentres& b): book(b), before(b.answering) { book.answering = true; }
		~Answer() { book.answering = before; }
		Answer(const Answer&) = delete;
		Answer& operator=(const Answer&) = delete;
		FormationCentres& book;
		const bool before;
	};
	bool Answering() const { return answering; }

	static FormationCentres& Shared() { static FormationCentres book; return book; }

private:
	std::unordered_map<int, std::vector<Leg>> legs;
	bool answering = false;
};

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
