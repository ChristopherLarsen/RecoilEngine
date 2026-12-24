/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: the standing state game_eco.lua keeps between settles (LUA-FREE step S17): who produces, who pays
// upkeep, builders' rates, adjacency, extras and switches. Every walk is in ascending unit id. Amounts "per second" are the
// unit's; the settle (EconomyStep.h) turns them into amounts per settle. No engine include.

#ifndef KT1_CORE_ECONOMY_LEDGER_H
#define KT1_CORE_ECONOMY_LEDGER_H

#include <cstdint>
#include <span>
#include <vector>

#include "Game/KT1/Core/Common/SortedIdList.h"
#include "Game/KT1/Core/Economy/Upkeep.h"

namespace KT1::Core::Registry { class Writer; class Reader; }   // Core/Registry/SaveChunks.h (LUA-FREE H06)

namespace KT1::Core::Economy {

// what a unit def says, read once
struct DefEconomy {
	Amounts production;            // customParams.eco_production_*, per second
	Amounts engineMake;            // the def's own make: the engine's lump income is cancelled and booked here
	Amounts upkeep;                // customParams.eco_upkeep_*, per second
	float radar = 0;               // the full range of a field (ECO-003 R5 a); 0: none
	float sonar = 0;
	bool freeSensors = false;      // customParams.eco_free_sensors: radar and sonar need no upkeep (DS-000251); only paid fields close
	float restartDelay = -1;       // customParams.eco_restart_delay in seconds; below 0: the shared one
	bool converter = false;        // turns spare energy into mass: switched off and on by the army's energy
	bool infinite = false;         // SPC-014: output is reset to the army's demand each settle, up to productionCap
	Amounts productionCap;         // infinite only: the per-second output caps
	bool natural = false;          // 09-012: command units keep producing while an unrelated ability lacks power
	bool Produces() const { return infinite || production.m > 0 || production.e > 0 || engineMake.m != 0 || engineMake.e != 0; }
	bool Upkeeps() const { return upkeep.m > 0 || upkeep.e > 0; }
	bool Field() const { return !freeSensors && (radar > 0 || sonar > 0); }
};

struct Factors {                   // ECO-014 adjacency
	float energy = 1;
	float mass = 1;
	float upkeep = 1;
	float buildEnergy = 1;         // times what its building work drains
	float buildMass = 1;
};

struct UnitEconomy {
	DefEconomy def;                // of the unit as it finished
	Upkeep upkeep;
	Amounts extra;
	Amounts displayDraw;            // accepted work in the last settle, per second (HUD only, rebuilt after load)
	Amounts dynamicProduction;     // infinite only: this settle's demand share, per second
	Factors adjacency;
	float rate = 0;                // build work per second
	float fraction = 0;            // the field fraction last applied
	float radar = 0;               // the ranges last written
	float sonar = 0;
	int32_t team = -1;             // of the last settle it paid in
	int32_t booked = 0;            // settles that booked its income
	bool producer = false;
	bool hasUpkeep = false;
	bool hasExtra = false;
	bool hasRate = false;
	bool productionOff = false;
	bool idled = false;            // a converter switched off for want of spare energy
	bool workSuspended = false;
	bool hasFraction = false;
	bool hasRadar = false;
	bool hasSonar = false;
	float feed = -1;               // an upgrading producer: its output factor this settle (set at Open, not saved)
};

class Ledger {
public:
	void Init(int32_t maxUnits);

	void Builder(UnitId unit, float rate);           // at creation: kept when already set
	void SetRate(UnitId unit, float rate);
	bool Rate(UnitId unit, float& out) const;
	void Finished(UnitId unit, const DefEconomy& def);
	void Destroyed(UnitId unit);

	void SetExtra(UnitId unit, Amounts perSecond);
	void SetAdjacency(UnitId unit, Factors factors);
	void SetProductionOff(UnitId unit, bool off);
	void SetWorkSuspended(UnitId unit, bool suspended);
	void AddUpkeep(UnitId unit, Amounts perSecond);  // ECO-002: an installed enhancement's; negative takes it off

	Factors Adjacency(UnitId unit) const;
	Amounts Booked(UnitId unit) const;               // output per second
	UnitRates Rates(UnitId unit, float incomeScale, bool freeArmy) const;
	bool UpkeepOn(UnitId unit) const;                // paid and not suspended
	bool UpkeepShare(UnitId unit, float& out) const;
	bool UpkeepEnergy(UnitId unit, float& out) const;
	bool Produces(UnitId unit) const;                // a producer whose upkeep is covered
	int32_t BookedSettles(UnitId unit) const;

	std::span<const UnitId> Producers() const { return producers.Ids(); }
	std::span<const UnitId> Upkeeps() const { return upkeeps.Ids(); }
	bool Valid(UnitId unit) const { return unit >= 0 && static_cast<size_t>(unit) < units.size(); }
	UnitEconomy& At(UnitId unit) { return units[static_cast<size_t>(unit)]; }
	const UnitEconomy& At(UnitId unit) const { return units[static_cast<size_t>(unit)]; }
	void Save(Registry::Writer& out) const;          // a saved game (EconomySave.cpp)
	bool Load(Registry::Reader& in);

private:
	std::vector<UnitEconomy> units;
	SortedIdList producers;
	SortedIdList upkeeps;
};

} // namespace KT1::Core::Economy

#endif
