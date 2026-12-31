/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, adjacency bonuses (eco_adjacency.lua with gamedata/eco_adjacency.lua, ported as they are;
// REQ ECO-014): the structures that give or may receive, and each one's three factors when one is finished, dies or
// changes army. No engine include.

#ifndef KT1_CORE_ECONOMY_RULES_ADJACENCY_H
#define KT1_CORE_ECONOMY_RULES_ADJACENCY_H

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Types.h"

namespace KT1::Core::EconomyRules::Adjacency {

constexpr int SIZES = 5;       // receiver size classes by width + depth: 4, 8, 12, 16, 20 map units
constexpr int NO_CLASS = -1;       // a receiver without a size class takes no bonus at all
constexpr int BY_FOOTPRINT = -2;   // the class follows from the footprint

// a fraction for each receiver size class; one number serves every class
struct BySize {
	float v[SIZES] = {};
	BySize() = default;
	BySize(float all) { for (float& x : v) x = all; }
	bool Any() const { for (const float x : v) if (x > 0) return true; return false; }
};

// what a giver adds, as fractions
struct Gives {
	BySize energy;             // adj_energy_production
	BySize mass;               // adj_mass_production
	BySize upkeep;             // adj_upkeep_energy: the energy upkeep it takes off
	BySize buildEnergy;        // adj_build_energy: what it takes off a builder's energy drain
	BySize buildMass;          // adj_build_mass
	BySize reload;             // adj_reload: what it takes off a weapon's reload time
	float reloadArtillery = 0; // adj_reload_artillery: the same for artillery of the smallest size class, which reload leaves out (DS-000107)
	BySize weaponEnergy;       // adj_weapon_energy: what it takes off a weapon's energy per shot (the original's *PowerEnergyWeaponBonus)
	bool Any() const { return energy.Any() || mass.Any() || upkeep.Any() || buildEnergy.Any() || buildMass.Any() || reload.Any() || reloadArtillery > 0 || weaponEnergy.Any(); }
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
	bool builds = false;       // a structure that spends on building: a builder or a silo
	bool armed = false;        // a structure with a weapon
	bool artillery = false;    // an armed structure IsArtillery names
	float width = 1;           // adj_w, map units
	float depth = 1;           // adj_d
	int size = BY_FOOTPRINT;   // adj_size, where the original's class is not the one the footprint gives
	bool Relevant() const { return gives.Any() || productionEnergy > 0 || productionMass > 0 || upkeepEnergy > 0 || builds || armed; }
};

// Fractions from one neighbour. The simulation and placement preview use the same eligibility rules.
struct Contribution {
	float energy, mass, upkeep, buildEnergy, buildMass, reload, weaponEnergy;
};
Contribution Applicable(const Gives& giver, const DefInput& receiver, int size);

struct Structure {
	UnitId unit = NONE;
	int def = NONE;
	int team = 0;
	float x = 0;               // the centre, map units
	float z = 0;
	float hx = 0;              // the footprint's half extents
	float hz = 0;
	bool giving = true;        // PARITY (StructureUnit OnAdjacentTo, MassCollectionUnit/MassFabricationUnit): a giver that is
	                           // switched off, or whose upkeep is off, gives nothing until it is on again
};

struct Factors {
	float energy = 1;
	float mass = 1;
	float upkeep = 1;
	float buildEnergy = 1;
	float buildMass = 1;
	float reload = 1;          // times the reload time
	float weaponEnergy = 1;    // times a weapon's energy per shot
};

BySize ReadSizes(const char* text);
// target_classes names siege, and it is no missile silo (a tactical launcher is siege too, and is no artillery in the original)
bool IsArtillery(const std::string& classes, bool silo);
int SizeClass(float width, float depth);           // 0 to SIZES - 1
int ReadSizeClass(const char* text);               // "4", "8" .. "20": that class; "0": NO_CLASS; no text: BY_FOOTPRINT
inline int SizeClass(const DefInput& d) { return d.size == BY_FOOTPRINT ? SizeClass(d.width, d.depth) : d.size; }

// The smaller edge must fit entirely alongside the larger edge. The gap is an exclusive grid tolerance.
bool SideContact(float dx, float dz, float ax, float az, float bx, float bz, float gap);
bool Touching(const Structure& a, const Structure& b, float gap);

// PARITY: lua/sim/units/MassCollectionUnit.lua:26-31: a giver's bonus stays while it consumes anything: its upkeep, or its own
// upgrade, which goes on drawing while the extractor is switched off (lua/sim/Unit.lua:1112-1115 stops only upkeep and output)
inline bool StillGives(bool upkeepPaid, bool upgrading, bool paused) { return upkeepPaid || (upgrading && !paused); }

class Adjacency {
public:
	void Reset(const std::vector<DefInput>& inputs);   // by unit def id; nothing is kept
	bool Any() const { return any; }                   // false: no def gives, and the gadget does nothing at all
	bool Relevant(int def) const;

	// x, z: elmos. set(unit, factors) for each structure whose factors are written, in ascending unit id
	template<class F> void Add(UnitId unit, int def, int team, float x, float z, float gap, F&& set, bool turned = false) {
		Structure s;
		if (Place(unit, def, team, x, z, turned, s)) Near(s, gap, set);
	}
	template<class F> void Remove(UnitId unit, float gap, F&& set) {
		const auto it = structures.find(unit);
		if (it == structures.end()) return;
		const Structure gone = it->second;
		structures.erase(it);
		set(unit, Factors{});
		Near(gone, gap, set);      // the neighbours lose the bonus in the step the structure goes
	}

	// on: the giver gives. When it changes, its neighbours' factors are written again. Returns whether it changed.
	template<class F> bool SetGiving(UnitId unit, bool on, float gap, F&& set) {
		const auto it = structures.find(unit);
		if (it == structures.end() || it->second.giving == on) return false;
		it->second.giving = on;
		const Structure s = it->second;
		Near(s, gap, set);
		return true;
	}
	bool HasGives(int def) const;   // a def whose structures give something

	Factors Bonus(const Structure& s, float gap) const;
	// the structures whose factors Add would write again if `def` were placed here, each with the factors it has now; it stays unplaced
	std::vector<std::pair<UnitId, Factors>> Beside(int def, float x, float z, float gap) const;
	const std::map<UnitId, Structure>& All() const { return structures; }

private:
	friend struct EconomyRules::SaveAccess;   // a saved game (EconomyRulesSave.h)
	struct Def {
		DefInput in;
		bool relevant = false;
		int code = NONE;       // index into the codes
	};

	bool Place(UnitId unit, int def, int team, float x, float z, bool turned, Structure& out);
	bool Close(const Structure& n, const Structure& s, float gap) const;
	// Most structures give nothing: those that do are listed once, in ascending unit id, and each bonus is summed over them alone.
	// `set` may not add or remove a structure, nor switch one.
	template<class F> void Near(const Structure& s, float gap, F&& set) {
		const bool listed = (Move::matchSpeed.listenAhead & Move::LISTEN_GIVERS) != 0;
		if (listed) ListGivers();
		for (const auto& [unit, n] : structures) {
			if (Close(n, s, gap)) set(unit, listed ? BonusOf(n, gap, givers) : Bonus(n, gap));
		}
	}
	void ListGivers();
	Factors BonusOf(const Structure& s, float gap, const std::vector<const Structure*>& from) const;

	std::vector<Def> defs;
	std::vector<std::optional<Gives>> values;          // by code: what a structure of that code gives
	std::map<UnitId, Structure> structures;
	std::vector<const Structure*> givers;              // scratch of one Near
	bool any = false;
};

} // namespace KT1::Core::EconomyRules::Adjacency

#endif
