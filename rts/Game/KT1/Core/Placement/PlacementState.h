/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_PLACEMENT_STATE_H
#define KT1_CORE_PLACEMENT_STATE_H

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "DepositCells.h"

namespace KT1::Core::Placement {

// a build order's site: a builder's front order (Front) or a watched one
struct Site {
	int def = 0;
	float x = 0, z = 0;
	int facing = 0;
	unsigned tag = 0;
	bool refused = false;
	int building = -1;
};

struct ClearSite {
	int builder = 0, team = 0, def = 0;
	float x = 0, z = 0;
	int facing = 0;
};

// Spring.GetUnitBlocking's values, to put back
struct Blocking {
	bool blocking = true, solid = true, projectiles = true, rays = true, crushable = false, enemyPush = false, heights = false;
};
struct LetThrough {
	Rect site;
	std::vector<int> units;
	Blocking state;
};

struct PassStart {
	int def = 0;
	float x = 0, z = 0;
	Rect site;
	std::vector<int> units;
};

// one GG.Placement list record (refusals, moved, cleared, passed), handed to the gadget by Drain (S28 step 6)
struct ListRecord {
	char kind = 'r';                                    // r refusals, m moved, c cleared, p passed
	int team = -1, unit = -1, def = -1, builder = -1, frame = 0;
	float x = 0, z = 0;
	std::string text;                                   // the refusal reason, or the cleared feature's def name
};

// Native Placement state kept between call-ins. Definitions, map geometry and step counts are rebuilt by Start.
struct State {
	int lastOccupant = -1;                              // GG.Placement.lastOccupant: the structure in the way, for the log
	std::vector<Deposit> points;
	float pointCell = 16;                               // PLACEHOLDER: game_eco's cell replaces it when Points is called
	bool havePoints = false;

	std::map<int, std::set<int>> ordered;               // builder -> features it was ordered by hand to reclaim
	std::map<int, std::optional<Site>> watched;         // GG.Placement.watched (false: nullopt)
	// A start refusal is already reported when the engine pops the order. The next watch must not repeat it.
	void MarkStartRefused(int builder, unsigned tag) {
		const auto it = watched.find(builder);
		if (it != watched.end() && it->second && it->second->tag == tag) it->second->refused = true;
	}
	std::vector<ClearSite> clearNext;                   // sites placed this frame: their units move next frame
	std::vector<std::pair<int, Blocking>> passing;      // own units let through for one frame
	// One mover can straddle two adjacent starts in the same frame. The second
	// callback sees it unblocked, so keep only the first snapshot.
	void PassOnce(int id, const Blocking& state) {
		if (std::none_of(passing.begin(), passing.end(), [&](const auto& p) { return p.first == id; }))
			passing.emplace_back(id, state);
	}
	std::map<int, LetThrough> letThrough;               // structure -> the units it lets through
	std::optional<PassStart> passStart;                 // the start being allowed
	std::map<int, int> createdBy;                       // structure -> the builder that started it
	std::map<int, std::string> waiting;                 // builder -> site key, to log a wait once
	// Unit ids are reused. No replacement builder inherits a queue or credit
	// for the previous builder's work, or a departed mover's collision flags.
	void UnitGone(int id) {
		ordered.erase(id);
		waiting.erase(id);
		watched.erase(id);
		createdBy.erase(id);
		std::erase_if(createdBy, [id](const auto& entry) { return entry.second == id; });
		std::erase_if(clearNext, [id](const ClearSite& s) { return s.builder == id; });
		std::erase_if(passing, [id](const auto& p) { return p.first == id; });
		letThrough.erase(id);
		for (auto& [site, through] : letThrough) std::erase(through.units, id);
		if (passStart) std::erase(passStart->units, id);
	}
	std::vector<ListRecord> records;                    // not yet drained into GG.Placement
	bool paysFeatureEnergy = false;                     // GG.Eco.paysFeatureEnergy, handed by game_placement (map_props R2)
	bool propsHanded = false;                           // a game with step 7 handed it: the props pass answers (else map_props does)
	int propFixed = 0, propEnergyOnly = 0;              // GG.MapProps.refusals: fixed, energy_only
};

} // namespace KT1::Core::Placement

#endif
