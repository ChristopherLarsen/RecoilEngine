/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: the pick and the builder step (AMoveStep.h; ord_orders.lua SeenCells, StripEnemies, Pick,
// BuilderStep).

#include "AMoveStep.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Orders/GuardRules.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"

namespace KT1::Core::AMove {

namespace {
	// PARITY:faf-re CUnitPatrolTask.cpp:642, 671, 679: what the squared distance of a job is multiplied by
	constexpr float REPAIR_WEIGHT = 2.0f, OBJECT_WEIGHT = 1.0f, ENEMY_WEIGHT = 0.5f;
	constexpr int32_t BLIP_GROUP = 2;   // DESIGN: PickKey's group of a contact never seen

	float DistSq(float ax, float az, float bx, float bz) { return (ax - bx) * (ax - bx) + (az - bz) * (az - bz); }

	// the army's seen list, built at most once per reuse period
	void LookRound(Walker& w, int32_t ally) {
		w.state.seen.Refresh(w.now, w.params.seenReuse);
		if (w.state.seen.Built(ally)) return;
		w.scratch.seen.clear();
		w.port.Seen(ally, w.scratch.seen);
		w.state.seen.Build(ally, w.scratch.seen);
	}

	// scratch.strip: the enemies seen or on radar now within g of the route ahead of (ax, az), ascending
	void StripEnemies(Walker& w, UnitId unit, Route& route, float ax, float az, float g, int32_t ally) {
		std::vector<UnitId>& strip = w.scratch.strip;
		StripCandidates(route, ax, az, ShapeFor(g, w.params), w.state.seen, ally, w.scratch.visited, strip);
		if (strip.empty()) return;
		const MatchStart::NoRush area = w.port.PickArea(unit);   // DS-000268
		const auto out = std::remove_if(strip.begin(), strip.end(), [&](UnitId e) {
			float ex = 0, ez = 0;
			return !(w.port.Position(e, ex, ez) && area.Contains(ex, ez) && RouteNear(route, ex, ez, ax, az, g) && w.port.SightOf(ally, e) != Sight::None);
		});
		strip.erase(out, strip.end());
		std::sort(strip.begin(), strip.end());
	}

	// the best enemy of the strip, armed or not: weapon 1's targets first, then rank, then distance, then id. PARITY:OR1c
	// (faf-re CAiAttackerImpl.cpp:806-1010, CUnitPatrolTask.cpp:511): only the guns' priorities count, and walls are left out
	// (BestKey). A radar contact counts too (Unit.cpp:15017-15033); one never seen comes behind every enemy of a known kind
	Choice PickThreat(Walker& w, UnitId unit, float x, float z, int32_t ally) {
		Choice choice;
		// a pointer-only escort's pointer can take a target but deals no damage: it halts (PickHarmless), never fights
		if (w.port.Facts(unit).Has(Orders::DefFlag::PointerOnly)) return choice;
		PickKey best;
		for (const UnitId e : w.scratch.strip) {
			const bool blip = w.port.SightOf(ally, e) == Sight::Blip;
			int32_t group = 0, rank = 0;
			if (!w.port.BestKey(unit, e, group, rank)) continue;
			float ex = 0, ez = 0;
			w.port.Position(e, ex, ez);
			const float dd = DistSq(ex, ez, x, z);
			const bool have = choice.target != Orders::NO_UNIT;
			// one whose best possible key cannot beat the pick so far is not asked further
			if (have && !Beats(blip ? PickKey{BLIP_GROUP, 0, dd} : PickKey{group, rank, dd}, best)) continue;
			const EngagedPair both = w.port.Engage2(unit, e);
			const Engaged& by = both.primary.can ? both.primary : both.any;
			if (!by.can) continue;
			const PickKey key = blip ? PickKey{BLIP_GROUP, 0, dd} : PickKey{both.primary.can ? 0 : 1, by.rank, dd};
			if (!have || Beats(key, best)) {
				choice.target = e;
				choice.primary = both.primary.can;
				best = key;
			}
		}
		return choice;
	}

	// StripEnemies and PickThreat in one look without the sort. PickThreat's answer is the least key, and of equal keys the least
	// id, whatever the order of asking: so what costs little and rules out most (the place, BestKey) is asked before the rest.
	// BestKey is never worse than the key Engage2 gives, nor than a blip's. Not for a pointer-only escort: PickHarmless needs the strip
	Choice PickByWorth(Walker& w, UnitId unit, Route& route, float ax, float az, float g, float x, float z, int32_t ally) {
		Choice choice;
		std::vector<UnitId>& near = w.scratch.strip;
		StripCandidates(route, ax, az, ShapeFor(g, w.params), w.state.seen, ally, w.scratch.visited, near);
		if (near.empty()) return choice;
		const MatchStart::NoRush area = w.port.PickArea(unit);   // DS-000268
		PickKey best;
		const auto taken = [&](const PickKey& key, UnitId e) {
			return choice.target == Orders::NO_UNIT || Beats(key, best) || (e < choice.target && !Beats(best, key));
		};
		for (const UnitId e : near) {
			float ex = 0, ez = 0;
			if (!w.port.Position(e, ex, ez)) continue;
			const float dd = DistSq(ex, ez, x, z);
			int32_t group = 0, rank = 0;
			if (!w.port.BestKey(unit, e, group, rank) || !taken({group, rank, dd}, e)) continue;
			if (!area.Contains(ex, ez) || !RouteNear(route, ex, ez, ax, az, g)) continue;
			const Sight sight = w.port.SightOf(ally, e);
			if (sight == Sight::None) continue;
			const bool blip = sight == Sight::Blip;
			if (blip && !taken({BLIP_GROUP, 0, dd}, e)) continue;
			const EngagedPair both = w.port.Engage2(unit, e);
			const Engaged& by = both.primary.can ? both.primary : both.any;
			if (!by.can) continue;
			const PickKey key = blip ? PickKey{BLIP_GROUP, 0, dd} : PickKey{both.primary.can ? 0 : 1, by.rank, dd};
			if (!taken(key, e)) continue;
			choice.target = e;
			choice.primary = both.primary.can;
			best = key;
		}
		return choice;
	}

	// only for a pointer-only escort (11-129): the nearest enemy, armed or not but no wall, in sight within its halt radius
	// that its pointer can take, so the tick's harmless answer puts it in Mode::Halt at its own place rather than driving on
	// ahead of the army. PARITY:lua UEL0307_script.lua:19,36-38 and its FireTargetLayerCapsTable: the dummy pointer weapon takes
	// any enemy on land or water, none in the air, submerged or on the sea bed
	UnitId PickHarmless(Walker& w, UnitId unit, float x, float z, int32_t ally) {
		const Orders::DefFacts& def = w.port.Facts(unit);
		if (def.Air() || !def.Has(Orders::DefFlag::PointerOnly)) return Orders::NO_UNIT;
		const float limit = GuardRadius(def, w.params);
		if (limit <= 0) return Orders::NO_UNIT;
		UnitId harmless = Orders::NO_UNIT;
		float best = 0;
		for (const UnitId e : w.scratch.strip) {
			if (w.port.SightOf(ally, e) != Sight::Seen || w.port.Wall(e)) continue;
			float ex = 0, ez = 0;
			w.port.Position(e, ex, ez);
			const float dd = DistSq(ex, ez, x, z);
			// A roster-defined support escort has no native targeter. Its only
			// response to a visible ground threat is to pause at its current spot.
			const bool passive = def.primaryRange <= 0;
			if (dd <= limit * limit && (harmless == Orders::NO_UNIT || dd < best)
					&& (passive ? !w.port.Facts(e).Air() && !w.port.UnderWater(e) : w.port.Engage(unit, e, true, 0).can)) {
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
	const float ax = resume.set ? resume.x : x, az = resume.set ? resume.z : z;
	if (Move::matchSpeed.amovePick != 0 && !w.port.Facts(unit).Has(Orders::DefFlag::PointerOnly))
		return PickByWorth(w, unit, w.state.route[slot], ax, az, g, x, z, ally);
	StripEnemies(w, unit, w.state.route[slot], ax, az, g, ally);
	Choice choice = PickThreat(w, unit, x, z, ally);
	if (choice.target == Orders::NO_UNIT) choice.harmless = PickHarmless(w, unit, x, z, ally);
	return choice;
}

bool BuilderStep(Walker& w, UnitId unit, float x, float z) {
	const Orders::DefFacts& def = w.port.Facts(unit);
	if (!def.Has(Orders::DefFlag::Repairs) || !def.Has(Orders::DefFlag::IsBuilder)) return false;
	// OR9a, PARITY:faf-re CUnitPatrolTask.cpp:549-557: patrol helpers only, and commanders only in a formation's attack-move
	if (!def.Has(Orders::DefFlag::PatrolHelper) || (def.Has(Orders::DefFlag::Chief) && !w.port.InFormation(unit))) return false;
	const DenseIndex::Slot slot = w.state.SlotOf(unit);
	const Route& route = w.state.route[slot];
	const Resume& resume = w.state.resume[slot];
	const float ax = resume.set ? resume.x : x, az = resume.set ? resume.z : z;
	const float g = GuardRadius(def, w.params);
	// PARITY:faf-re CUnitPatrolTask.cpp:544-712: one job of all kinds along the whole leg, the least weighted squared
	// distance; a map object once per leg. The search is a circle round the route ahead, its half width added.
	float x1 = std::min(ax, x), x2 = std::max(ax, x), z1 = std::min(az, z), z2 = std::max(az, z);
	for (size_t i = static_cast<size_t>(route.leg) + 1; i < route.points.size(); ++i) {
		x1 = std::min(x1, route.points[i].x);
		x2 = std::max(x2, route.points[i].x);
		z1 = std::min(z1, route.points[i].z);
		z2 = std::max(z2, route.points[i].z);
	}
	const float cx = (x1 + x2) / 2, cz = (z1 + z2) / 2;
	const float radius = std::sqrt(DistSq(x1, z1, x2, z2)) / 2 + g;
	std::vector<int32_t>& picked = w.state.picked[slot];
	bool any = false;
	Orders::OwnKind kind = Orders::OwnKind::Repair;
	int32_t best = -1;
	float bestD = 0;
	const auto take = [&](Orders::OwnKind k, int32_t id, float px, float pz, float weight) {
		const float d = DistSq(px, pz, x, z) * weight;
		if (any && (d > bestD || (d == bestD && id >= best))) return;
		if (RouteDistSq(route, px, pz, ax, az) > g * g) return;
		any = true;
		kind = k;
		best = id;
		bestD = d;
	};
	w.scratch.friends.clear();
	w.port.Friends(unit, cx, cz, radius, w.scratch.friends);
	for (const Friend& f : w.scratch.friends) {
		if (Orders::NeedsRepair(f.health, f.maxHealth, w.patrol.repair_threshold))
			take(Orders::OwnKind::Repair, f.id, f.x, f.z, REPAIR_WEIGHT);
	}
	w.scratch.wrecks.clear();
	w.port.Wrecks(cx, cz, radius, w.scratch.wrecks);
	for (const Wreck& r : w.scratch.wrecks) {
		if (r.id >= 0 && std::binary_search(picked.begin(), picked.end(), r.id)) continue;
		take(Orders::OwnKind::Reclaim, r.id, r.x, r.z, r.id < 0 ? ENEMY_WEIGHT : OBJECT_WEIGHT);
	}
	if (!any) return false;
	if (kind == Orders::OwnKind::Reclaim && best >= 0) picked.insert(std::lower_bound(picked.begin(), picked.end(), best), best);
	w.port.InsertStep(unit, kind, best);
	return true;
}

} // namespace KT1::Core::AMove
