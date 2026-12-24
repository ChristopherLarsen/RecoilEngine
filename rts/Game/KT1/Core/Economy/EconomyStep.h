/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: one settle step as game_eco.lua runs it (LUA-FREE step S17), resumable at each grant. No engine include.
//
//   Request / Gain at any time (a request made during a settle goes to the next one);
//   Open(now, world); while Next(handle, share): the caller grants it and says Done(ok); Close(now, world).
//
// After Close the caller writes: stores of active armies, the overflow figures, field ranges (FieldWrites), HUD figures.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "Game/KT1/Core/Economy/EnergyReturn.h"
#include "Game/KT1/Core/Economy/Ledger.h"
#include "Game/KT1/Core/Economy/Settlement.h"

namespace KT1::Core::Economy {

// what only the game knows at a settle
class World: public OverflowRules {
public:
	virtual bool Active(UnitId unit) const = 0;            // the unit's toggle
	virtual int32_t Team(UnitId unit) const = 0;           // below 0: gone
	virtual bool Free(int32_t team) const = 0;             // a fixed-time army (dev): pays nothing
	virtual bool Human(int32_t) const { return true; }     // only a human player's army manages its converters
	virtual float IncomeScale(int32_t) const { return 1; } // the army's handicap: times what its producers make
	virtual Amounts Stored(int32_t team) const = 0;
	virtual bool Upgrading(UnitId) const { return false; }   // the unit builds its own upgrade
	virtual bool Paused(UnitId) const { return false; }
	virtual UnitId Payer(const struct Request& r) const { return r.unit; }   // the unit whose build a request is
};

// the config's values in the units the step works in (a test fixture may change them at run time)
struct StepValues {
	float settlesPerSecond = 1;                // DESIGN: set from the config and the sim rate
	Step stepsPerSettle = 1;                   // DESIGN: set from the config and the sim rate
	float stepsPerSecond = 1;                  // DESIGN: set from the sim rate
	float powerWindowSeconds = 1;              // DESIGN: set from the config
	float fieldRestartSeconds = 5;             // DESIGN: set from the config
	float stallRestartSeconds = 3;             // DESIGN: set from the config
	float spendSeconds = 0.5f;                 // DESIGN: set from the config
	float fieldStep = 1;                       // DESIGN: set from the config
	float accountingUnit = 0.001f;             // DESIGN: set from the config
	EnergyReturn energyReturn;                 // DESIGN: the shields' return level (ECO-003 v9 R5, CMB-009 R10)
};

struct Spend {                                 // the HUD's average, per second
	Amounts requested;
	Amounts granted;
};

struct FieldWrite {
	UnitId unit;
	bool sonar;
	float range;
};

struct Grant {
	uint32_t consumer = 0;
	uint32_t tag = 0;
	UnitId unit = NO_UNIT;
	float share = 0;
};

class EconomyStep {
public:
	void Init(int32_t maxUnits, int32_t teams, const StepValues& values);
	void SetValues(const StepValues& values) { this->values = values; }
	const StepValues& Values() const { return values; }

	Ledger& Units() { return ledger; }
	const Ledger& Units() const { return ledger; }
	void Destroyed(UnitId unit);                           // the ledger's, and a standing consumer of this settle

	void Request(const Request& request);
	void Gain(int32_t team, Resource res, float amount);

	bool Settling() const { return settling; }
	void Open(Step now, const World& world);
	bool Next(Grant& grant);                               // the next grant owed; false: none left
	bool AwaitingDone() const { return taken; }           // a consumer may explicitly reject its grant
	void Done(bool ok);                                    // of the grant just taken; false: not charged
	void Close(Step now, const World& world);

	const Army& ArmyOf(int32_t team) const { return settlement.ArmyOf(team); }
	Amounts Store(int32_t team) const { return settlement.Store(team); }
	std::span<const FieldWrite> FieldWrites() const { return fields; }
	std::span<const Grant> Granted() const { return granted; }   // this settle's, in order
	int32_t Teams() const { return settlement.Teams(); }

	float Income(int32_t team, Resource res, const World& world) const;   // per second
	float PowerFraction(int32_t team) const;               // without the field wait; 1: army not seen
	float FieldScale(UnitId unit) const;
	bool Depleted(int32_t team) const { return ValidTeam(team) && armies[static_cast<size_t>(team)].depleted; }
	float FieldFraction(int32_t team) const;
	float PowerScale(int32_t team) const;
	Amounts TotalDrawn(int32_t team) const;                // all settles
	Amounts RequestedDrawn(int32_t team) const;            // the last settle: what requests drew
	Amounts RequestedAsked(int32_t team, UnitId unit = NO_UNIT) const;   // the last settle: what requests asked (NO_UNIT: the whole army)
	Amounts OverflowGiven(int32_t team) const;             // the last settle's
	Spend SpendOf(int32_t team) const;

private:
	friend struct SaveAccess;                              // a saved game (EconomySave.h)
	struct Team {
		PowerWindow power;
		Spend spend;
		Amounts gain;
		Amounts drawnTotal;
		Amounts requested;
		bool hasPower = false;
		bool gainMass = false;
		bool gainEnergy = false;
		bool depleted = false;                     // ECO-003 v9 R5: the store ran empty; maintained intel is off until the return level
	};

	bool ValidTeam(int32_t team) const { return team >= 0 && static_cast<size_t>(team) < armies.size(); }
	void ToggleConverters(const World& world);
	void UpdateInfiniteGenerators(const World& world);
	void OpenUpkeep(Step now, const World& world);
	void FeedUpgrades(const World& world);
	void OpenIncome(const World& world);
	void CloseStanding(Step now);
	void CloseArmies(Step now);
	void CloseFields();

	Ledger ledger;
	Settlement settlement;
	StepValues values;
	std::vector<Team> armies;
	std::vector<bool> toggled;                             // this settle: the army has switched a converter
	std::vector<struct Request> pending;                   // asked since the settle opened (or ever, before it)
	std::vector<struct Request> current;                   // this settle's
	std::vector<Grant> granted;
	std::vector<FieldWrite> fields;
	size_t cursor = 0;
	bool taken = false;
	bool settling = false;
};

} // namespace KT1::Core::Economy
