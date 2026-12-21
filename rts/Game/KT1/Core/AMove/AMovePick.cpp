/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: the pick and the builder step (AMoveStep.h; ord_orders.lua SeenCells, StripEnemies, Pick,
// BuilderStep).

#include "AMoveStep.h"

#include <algorithm>

#include "Game/KT1/Core/Orders/OrdersConfig.h"

namespace KT1::Core::AMove {

namespace {
	float DistSq(float ax, float az, float bx, float bz) { return (ax - bx) * (ax - bx) + (az - bz) * (az - bz); }

	// the army's seen list, built at most once per reuse period
	void LookRound(Walker& w, int32_t ally) {
		w.state.seen.Refresh(w.now, w.params.seenReuse);
		if (w.state.seen.Built(ally)) return;
		w.scratch.seen.clear();
		w.port.Seen(ally, w.scratch.seen);
		w.state.seen.Build(ally, w.scratch.seen);
	}

	// scratch.strip: the enemies seen now within g of the route ahead of (ax, az), ascending
	void StripEnemies(Walker& w, UnitId unit, Route& route, float ax, float az, float g, int32_t ally) {
		std::vector<UnitId>& strip = w.scratch.strip;
		StripCandidates(route, ax, az, ShapeFor(g, w.params), w.state.seen, ally, w.scratch.visited, strip);
		if (strip.empty()) return;
		const MatchStart::NoRush area = w.port.PickArea(unit);   // DS-000268
		const auto out = std::remove_if(strip.begin(), strip.end(), [&](UnitId e) {
			float ex = 0, ez = 0;
			return !(w.port.Position(e, ex, ez) && area.Contains(ex, ez) && RouteNear(route, ex, ez, ax, az, g) && w.port.SeesNow(ally, e));
		});
		strip.erase(out, strip.end());
		std::sort(strip.begin(), strip.end());
	}

	// the best armed threat of the strip: weapon 1's targets first, then rank, then distance, then id
	Choice PickThreat(Walker& w, UnitId unit, float x, float z) {
		Choice choice;
		// a pointer-only escort's pointer can take a target but deals no damage: it halts (PickHarmless), never fights
		if (w.port.Facts(unit).Has(Orders::DefFlag::PointerOnly)) return choice;
		PickKey best;
		for (const UnitId e : w.scratch.strip) {
			if (!w.port.Facts(e).Armed()) continue;
			float ex = 0, ez = 0;
			w.port.Position(e, ex, ez);
			const float dd = DistSq(ex, ez, x, z);
			const bool have = choice.target != Orders::NO_UNIT;
			if (have) {   // one whose best possible key cannot beat the pick so far is not asked further
				int32_t group = 0, rank = 0;
				if (!w.port.BestKey(unit, e, group, rank) || !Beats({group, rank, dd}, best)) continue;
			}
			const EngagedPair both = w.port.Engage2(unit, e);
			const Engaged& by = both.primary.can ? both.primary : both.any;
			if (!by.can) continue;
			const PickKey key{both.primary.can ? 0 : 1, by.rank, dd};
			if (!have || Beats(key, best)) {
				choice.target = e;
				best = key;
			}
		}
		choice.primary = choice.target != Orders::NO_UNIT && best.group == 0;
		return choice;
	}

	// the nearest unarmed enemy in sight that the unit could hit; never for an aircraft. A pointer-only escort
	// (11-129) instead halts for the nearest armed enemy within its halt radius that its pointer can take, so the
	// tick's harmless answer puts it in Mode::Halt at its own place rather than driving on ahead of the army
	UnitId PickHarmless(Walker& w, UnitId unit, float x, float z) {
		const Orders::DefFacts& def = w.port.Facts(unit);
		if (def.Air()) return Orders::NO_UNIT;
		const bool escort = def.Has(Orders::DefFlag::PointerOnly);
		const float limit = escort ? GuardRadius(def, w.params) : def.vision;
		if (escort && limit <= 0) return Orders::NO_UNIT;
		UnitId harmless = Orders::NO_UNIT;
		float best = 0;
		for (const UnitId e : w.scratch.strip) {
			if (w.port.Facts(e).Armed() != escort) continue;
			float ex = 0, ez = 0;
			w.port.Position(e, ex, ez);
			const float dd = DistSq(ex, ez, x, z);
			// A roster-defined support escort has no native targeter. Its only
			// response to a visible ground threat is to pause at its current spot.
			const bool passive = escort && def.primaryRange <= 0;
			if (dd <= limit * limit && (harmless == Orders::NO_UNIT || dd < best)
					&& (passive ? !w.port.Facts(e).Air() : w.port.Engage(unit, e, true, 0).can)) {
				harmless = e;
				best = dd;
			}
		}
		return harmless;
	}
}

Choice PickEnemy(Walker& w, UnitId unit, float x, float z) {
	const DenseIndex::Slot slot = w.state.SlotOf(unit);
	if (slot == DenseIndex::NONE) return {};
	const int32_t ally = w.port.AllyOf(unit);
	LookRound(w, ally);
	const float g = GuardRadius(w.port.Facts(unit), w.params);
	if (w.state.seen.All(ally).empty() || g <= 0) return {};
	const Resume& resume = w.state.resume[slot];
	StripEnemies(w, unit, w.state.route[slot], resume.set ? resume.x : x, resume.set ? resume.z : z, g, ally);
	Choice choice = PickThreat(w, unit, x, z);
	if (choice.target == Orders::NO_UNIT) choice.harmless = PickHarmless(w, unit, x, z);
	return choice;
}

bool BuilderStep(Walker& w, UnitId unit, float x, float z) {
	const Orders::DefFacts& def = w.port.Facts(unit);
	if (!def.Has(Orders::DefFlag::Repairs) || !def.Has(Orders::DefFlag::IsBuilder)) return false;
	const DenseIndex::Slot slot = w.state.SlotOf(unit);
	const Route& route = w.state.route[slot];
	const Resume& resume = w.state.resume[slot];
	const float ax = resume.set ? resume.x : x, az = resume.set ? resume.z : z;
	const float g = GuardRadius(def, w.params);
	int32_t best = -1;
	float bestD = 0;
	const auto take = [&](int32_t id, float px, float pz) {
		if (RouteDistSq(route, px, pz, ax, az) > g * g) return;
		const float dd = DistSq(px, pz, x, z);
		if (best < 0 || dd < bestD || (dd == bestD && id < best)) {
			best = id;
			bestD = dd;
		}
	};
	w.scratch.friends.clear();
	w.port.Friends(unit, x, z, def.vision, w.scratch.friends);
	for (const Friend& f : w.scratch.friends) {
		if (f.health <= w.patrol.repair_threshold * f.maxHealth + w.patrol.repair_epsilon && f.health < f.maxHealth) take(f.id, f.x, f.z);
	}
	Orders::OwnKind kind = Orders::OwnKind::Repair;
	if (best < 0) {
		kind = Orders::OwnKind::Reclaim;
		w.scratch.wrecks.clear();
		w.port.Wrecks(x, z, def.vision, w.scratch.wrecks);
		for (const Wreck& r : w.scratch.wrecks) {
			if (r.metal > 0) take(r.id, r.x, r.z);
		}
	}
	if (best < 0) return false;
	w.port.InsertStep(unit, kind, best);
	return true;
}

} // namespace KT1::Core::AMove
