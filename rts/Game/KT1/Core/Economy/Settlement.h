/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: one settle of game_eco.lua (REQ ECO-002, ECO-003 R2 to R6 and R9, MCH-004 R4). The float operations
// are in the Lua's order: check mode and replays compare the results bit for bit. No engine include.
//
// One settle, in this order:
//   Begin(); SetStore for every army; AddStanding for the paying upkeep units (ascending unit id); AddIncome per producer
//   (ascending unit id) and then per army for the reclaim gains; AddRequests (the list, in order); Join per unit that asks both; Share();
//   per request, in order: share = Draw(i), the grant, Refund(i) if the grant failed;
//   DrawStanding(); per standing unit still alive: ShareOfStanding(i); Overflow(...); Store(team).

#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyConfig.h"
#include "Game/KT1/Core/Economy/EconomyTypes.h"

namespace KT1::Core::Registry { class Writer; class Reader; }   // Core/Registry/SaveChunks.h (LUA-FREE H06)

namespace KT1::Core::Economy {

// who may pass surplus to whom
class OverflowRules {
public:
	virtual ~OverflowRules() = default;
	virtual Amounts Storage(int32_t team) const = 0;                  // current capacity, including work just finished
	virtual Amounts Lost(int32_t) const { return {}; }                 // DS-000264: stored amount a capacity loss just cut off
	virtual bool Passes(int32_t team) const = 0;                       // the army's overflow switch
	virtual bool Takes(int32_t from, int32_t to) const = 0;            // allied and alive (to != from)
};

class Settlement {
public:
	void Init(int32_t teams, int32_t requests, int32_t standing, float accountingUnit = EconomyConfig{}.accounting_unit);
	void Begin();                                                      // the rotation positions stay

	void SetStore(int32_t team, Amounts stored, Amounts max);
	void AddStanding(UnitId unit, int32_t team, Amounts amount);
	void AddIncome(int32_t team, Resource res, float amount);          // makes the army active
	void AddRequests(std::vector<Request>& list);                      // the list is kept until the next Begin
	// PARITY:faf-re CEconomy.cpp:372-460, Unit.cpp:12755-12763 a unit's build and upkeep are one request there, drawn at the lower
	// share. Only the draw: whether the upkeep is fed goes by its own resources (intel and cloak follow the energy store)
	void Join(int32_t team, UnitId unit);
	void Share();                                                      // available, shares and the rotating remainder

	float Draw(size_t request);                                        // charges it and returns its share
	void Refund(size_t request);                                       // the grant failed: not charged
	void DrawStanding();
	float ShareOfStanding(size_t index);                               // charges it in a shortage
	void Overflow(const OverflowRules& rules);
	Amounts Store(int32_t team) const;                                 // what is written: after, held in [0, max]

	int32_t Teams() const { return static_cast<int32_t>(armies.size()); }
	const Army& ArmyOf(int32_t team) const { return armies[static_cast<size_t>(team)]; }
	std::span<Standing> StandingUnits() { return standing; }
	void Save(Registry::Writer& out) const;                            // between settles (EconomySave.cpp)
	bool Load(Registry::Reader& in);

private:
	struct Part {
		UnitId unit;
		uint32_t seq;                                                  // the order added: equal ids keep it
		float request;
		float units;
		float* granted;
		float low;                                                     // a joined ask's share; below 0: not joined
	};

	bool Valid(int32_t team) const { return team >= 0 && team < Teams(); }
	Army& Active(int32_t team);
	void Rotate(int32_t team, int res);

	std::vector<Army> armies;
	std::vector<Standing> standing;
	std::vector<Request>* requests = nullptr;
	std::vector<Part> parts;
	std::vector<std::pair<int32_t, UnitId>> joins;                    // team, unit: this settle's
	std::vector<uint32_t> turn;                                        // team * RESOURCES + res: the rotation counter
	std::vector<int32_t> room;
	std::array<float, RESOURCES> units = {};                           // the accounting unit of each resource
};

} // namespace KT1::Core::Economy
