/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, adjacency bonuses (eco_adjacency.lua with gamedata/eco_adjacency.lua, ported as they are;
// REQ ECO-014): the structures that give or may receive, and each one's three factors when one is finished, dies or
// changes army. No engine include.

#ifndef KT1_CORE_ECONOMY_RULES_ADJACENCY_H
#define KT1_CORE_ECONOMY_RULES_ADJACENCY_H

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Types.h"

namespace KT1::Core::EconomyRules::Adjacency {

// what a giver adds, as fractions
struct Gives {
	float energy = 0;          // adj_energy_production
	float mass = 0;            // adj_mass_production
	float upkeep = 0;          // adj_upkeep_energy: the energy upkeep it takes off
};

// what a unit def says, as the gadget reads it at load
struct DefInput {
	std::string code;          // customParams.eco_code, else the def's name
	Gives gives;
	float productionEnergy = 0;    // eco_production_energy
	float productionMass = 0;      // eco_production_mass
	float upkeepEnergy = 0;        // eco_upkeep_energy
	bool getsEnergy = true;
	bool getsMass = true;
	float width = 1;           // adj_w, map units
	float depth = 1;           // adj_d
};

struct Structure {
	UnitId unit = NONE;
	int def = NONE;
	int team = 0;
	float x = 0;               // the centre, map units
	float z = 0;
	float hx = 0;              // the footprint's half extents
	float hz = 0;
};

struct Factors {
	float energy = 1;
	float mass = 1;
	float upkeep = 1;
};

// a side of one footprint faces a side of the other with at most `gap` cells between them and the sides overlap
bool Touching(const Structure& a, const Structure& b, float gap);

class Adjacency {
public:
	void Reset(const std::vector<DefInput>& inputs);   // by unit def id; nothing is kept
	bool Any() const { return any; }                   // false: no def gives, and the gadget does nothing at all
	bool Relevant(int def) const;

	// x, z: elmos. set(unit, factors) for each structure whose factors are written, in ascending unit id
	template<class F> void Add(UnitId unit, int def, int team, float x, float z, float gap, F&& set) {
		Structure s;
		if (Place(unit, def, team, x, z, s)) Near(s, gap, set);
	}
	template<class F> void Remove(UnitId unit, float gap, F&& set) {
		const auto it = structures.find(unit);
		if (it == structures.end()) return;
		const Structure gone = it->second;
		structures.erase(it);
		set(unit, Factors{});
		Near(gone, gap, set);      // the neighbours lose the bonus in the step the structure goes
	}

	Factors Bonus(const Structure& s, float gap) const;
	const std::map<UnitId, Structure>& All() const { return structures; }

private:
	friend struct EconomyRules::SaveAccess;   // a saved game (EconomyRulesSave.h)
	struct Def {
		DefInput in;
		bool relevant = false;
		int code = NONE;       // index into the codes
	};

	bool Place(UnitId unit, int def, int team, float x, float z, Structure& out);
	bool Close(const Structure& n, const Structure& s, float gap) const;
	template<class F> void Near(const Structure& s, float gap, F&& set) {
		for (const auto& [unit, n] : structures) {
			if (Close(n, s, gap)) set(unit, Bonus(n, gap));
		}
	}

	std::vector<Def> defs;
	std::vector<std::optional<Gives>> values;          // by code: what a structure of that code gives
	std::map<UnitId, Structure> structures;
	bool any = false;
};

} // namespace KT1::Core::EconomyRules::Adjacency

#endif
