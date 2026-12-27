/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: the records of the settlement (LUA-FREE step S17, docs/engine/families/ECON.md). No engine include.
// All amounts are per settle unless a name says per second, and float: the Lua's number.

#ifndef KT1_CORE_ECONOMY_TYPES_H
#define KT1_CORE_ECONOMY_TYPES_H

#include <algorithm>
#include <array>
#include <cstdint>

namespace KT1::Core::Economy {

using UnitId = int32_t;
constexpr UnitId NO_UNIT = -1;

// request handles cross to Lua as its number, a float: they repeat before one would lose a digit
constexpr uint32_t HANDLES = (1u << 24) - 1;   // DESIGN: every handle is exact in a float
constexpr uint32_t NextHandle(uint32_t last) { return last % HANDLES + 1; }   // 1 to HANDLES, never 0

enum Resource : int { MASS = 0, ENERGY = 1 };
constexpr int RESOURCES = 2;

struct Amounts {
	float m = 0;
	float e = 0;
};

// Per-second HUD values. Demand includes the upkeep discount even when the unit is idle.
struct UnitRates {
	Amounts made, used;
	Amounts upkeep;                // of used, what standing upkeep took
	float powerDemand = 0;
	bool running = false;
	bool converter = false;
};

// one transient consumer of a settle, in the order asked (GG.Eco.Request)
struct Request {
	int32_t team = 0;
	Amounts amount;
	UnitId unit = NO_UNIT;         // takes part in the rotating remainder; NO_UNIT: its exact share
	uint32_t consumer = 0;         // who is granted (the adapter's table)
	uint32_t tag = 0;              // the consumer's own
	float granted = -1;            // the whole-unit share of a short resource (ECO-003 R9); below 0: none
};

// one upkeep unit paying in this settle, in ascending unit id (ECO-003 R5)
struct Standing {
	UnitId unit = NO_UNIT;
	int32_t team = 0;
	Amounts amount;
	float granted = -1;            // as Request::granted
	bool alive = true;             // the adapter clears it when the unit goes or its upkeep is replaced during the settle
	bool joined = false;           // its unit also asks both resources (Settlement::Join): drawn at the lower share; not saved
};

// one army's settle
struct Army {
	bool active = false;           // something produced, gained or asked: only an active army's stores are written
	Amounts stored;
	Amounts max;
	Amounts income;
	Amounts request;
	Amounts available;             // stored + income
	std::array<float, RESOURCES> share = {1, 1};
	Amounts drawn;
	Amounts standingSum;
	Amounts dual;                  // of request, what consumers of both resources ask (not saved: one settle only)
	bool standingFull = false;     // no shortage: the standing sum was drawn in one subtraction
	Amounts after;                 // stored + income - drawn, then the overflow; the store written (before the clamp)
	Amounts given;                 // surplus passed to allies (MCH-004 R4)
	bool gave = false;
	Amounts received;              // overflow credited this settle, consumed by statistics before save

	Amounts Excess() const {       // after overflow, before clamping the store
		return {std::max(0.0f, after.m - max.m), std::max(0.0f, after.e - max.e)};
	}
};

// 09-030: the counters missing from TeamStatistics. Track demand before
// rationing and capacity even on ticks with no production or consumption.
struct ArmyTotals {
	Amounts requested, peakStorage;

	void Include(const Army& a) {
		requested.m += a.request.m;
		requested.e += a.request.e;
		peakStorage.m = std::max(peakStorage.m, a.max.m);
		peakStorage.e = std::max(peakStorage.e, a.max.e);
	}
};

} // namespace KT1::Core::Economy

#endif
