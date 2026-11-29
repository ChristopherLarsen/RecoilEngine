/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: everything the step is fed, as plain records, and their form in a trace (LUA-FREE H02,
// docs/engine/LUA-FREE-REPLAY.md). The adapter changes Core only through Apply and a settle through Settle, and records
// the same bytes it hands over, so a replay feeds Core what the engine fed it. Input columns of system "Economy":
//   init    once: the unit cap, the number of teams, the step values
//   op      one change between settles (Input)
//   settle  a settle opens: its step and what the world answers then (Snapshot)
//   done    the next grant of the open settle is made, and whether it is charged; changes made by the grant's
//           consumer come between these rows as `op`
//   close   the settle closes: its step, whether the HUD figures are due, and the world then (Snapshot). The
//           columns are computed here, before any later change
// No engine include.

#ifndef KT1_CORE_ECONOMY_TRACE_H
#define KT1_CORE_ECONOMY_TRACE_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyStep.h"
#include "Game/KT1/Core/Trace/TraceFile.h"

namespace KT1::Core::Economy {

enum class Op : uint8_t { Builder, Finished, Destroyed, Rate, Extra, Adjacency, ProductionOff, WorkSuspended, Upkeep,
	Request, Gain, Values };

// one change to the step; only the fields its op names are used
struct Input {
	Op op = Op::Destroyed;
	UnitId unit = NO_UNIT;
	int32_t team = 0;              // Request, Gain
	Amounts amount;                // Extra, Upkeep, Request; Gain: one resource in m or e by `resource`
	Resource resource = MASS;      // Gain
	Factors factors;               // Adjacency
	float rate = 0;                // Builder, Rate
	bool on = false;               // ProductionOff, WorkSuspended
	uint32_t consumer = 0;         // Request
	uint32_t tag = 0;              // Request
	DefEconomy def;                // Finished
	StepValues values;             // Values
};

void Apply(EconomyStep& step, const Input& in);

// what the world answers during one settle
class Snapshot: public World {
public:
	struct Side {
		Amounts stored;
		Amounts storage;
		bool free = false;
		bool passes = false;
		std::vector<uint8_t> takes;    // by receiving team
	};

	void Init(int32_t maxUnits, int32_t teams);
	// every producer and upkeep unit of the ledger, and every team, as `world` answers now
	void Take(const EconomyStep& step, const World& world);

	bool Active(UnitId unit) const override;
	int32_t Team(UnitId unit) const override;
	bool Free(int32_t team) const override;
	Amounts Stored(int32_t team) const override;
	Amounts Storage(int32_t team) const override;
	bool Passes(int32_t team) const override;
	bool Takes(int32_t from, int32_t to) const override;

	void Put(Trace::Bytes& bytes) const;
	bool Get(Trace::ByteReader& bytes);

private:
	struct Unit {
		int32_t team = -1;
		bool active = true;
	};
	const Side* SideOf(int32_t team) const;
	std::vector<Unit> units;           // by unit id
	std::vector<UnitId> listed;        // the units taken, ascending per list
	std::vector<Side> teams;
};

void PutInit(Trace::Bytes& bytes, int32_t maxUnits, int32_t teams, const StepValues& values);
bool GetInit(Trace::ByteReader& bytes, int32_t& maxUnits, int32_t& teams, StepValues& values);
void Put(Trace::Bytes& bytes, const Input& in);
bool Get(Trace::ByteReader& bytes, Input& in);

// a whole settle whose grants change nothing (tests)
void Settle(EconomyStep& step, Step now, const World& world);

} // namespace KT1::Core::Economy

#endif
