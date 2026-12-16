/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: intel coverage's unit list (int_coverage.lua F.List, F.Stable, the phase lists). A unit keeps its slot while it
// lives; a dead unit leaves a hole, which the next new unit takes. The order of the slots is a function of the engine's unit
// list only. Slots are 1-based, as the facts pass's. No engine include.

#ifndef KT1_CORE_INTELCOVERAGE_BOOK_H
#define KT1_CORE_INTELCOVERAGE_BOOK_H

#include <cstdint>
#include <set>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::IntelCoverage {

constexpr int32_t NONE = -1;   // DESIGN: no unit, no army

// One tick per army, including passive armies. Gaia is the engine's world team.
void AddArmyTurn(std::vector<int32_t>& turns, int32_t allyTeam, bool gaia);

class UnitList {
public:
	virtual ~UnitList() = default;
	virtual void All(std::vector<int32_t>& out) = 0;    // the engine's list, its order, fakes included
	virtual bool Exists(int32_t unit) = 0;
	virtual void SlotIs(int32_t slot, int32_t unit) = 0;   // the facts pass's slot; unit NONE: a hole
};

class SlotBook {
public:
	void Reset(size_t maxUnits);
	void Created() { dirty = true; }
	void Destroyed(int32_t unit) { dying.insert(unit); }

	// brings the slots up to the engine's list; fullEvery: steps between full reads (a safety net)
	void List(int32_t step, int32_t fullEvery, UnitList& units);
	void Stable(UnitList& units);                          // the full read
	void Drop(int32_t slot, int32_t unit, UnitList& units);   // a unit gone without a destroy event

	int32_t Count() const { return static_cast<int32_t>(slots.size()) - 1; }   // holes included
	int32_t UnitAt(int32_t slot) const { return slot >= 1 && slot <= Count() ? slots[slot] : NONE; }
	int32_t SlotOf(int32_t unit) const { return unit >= 0 && static_cast<size_t>(unit) < pos.size() ? pos[unit] : 0; }

	void SetPhases(int32_t m);                             // the phase lists' period (the detection slice)
	const std::vector<int32_t>& Phase(int32_t p) const { return phases[p]; }
	int32_t Phases() const { return period; }

	// the slots whose facts are read this step: the slice's phases, the fresh units, the new slots (each once)
	void Candidates(int32_t step, int32_t SG, int32_t FG, const std::set<int32_t>& fresh, std::vector<int32_t>& out);
	void ClearNew() { fresh.clear(); }

	void Save(Registry::Writer& w) const;
	bool Load(Registry::Reader& r);

private:
	void Add(int32_t slot, int32_t unit);
	void Del(int32_t slot, int32_t unit);
	void Free(int32_t slot, UnitList& units);
	bool Due(int32_t unit, int32_t SG, int32_t FG, int32_t ff) const { return (unit % SG) % FG == ff; }

	std::vector<int32_t> slots{NONE};   // [0] unused
	std::vector<int32_t> pos;           // by unit: its slot, 0 none
	std::vector<int32_t> freed;
	std::vector<int32_t> fresh;         // slots given out since the last pass
	std::set<int32_t> dying;
	std::vector<std::vector<int32_t>> phases;
	std::vector<int32_t> place;         // by slot: its place in its phase list, 1-based, 0 none
	int32_t period = 0, live = NONE, listed = NONE;
	bool dirty = true;
	std::vector<uint32_t> seen;         // by unit: the last full read that listed it (scratch)
	uint32_t pass = 0;
	std::vector<int32_t> raw, gone, marks;   // scratch
};

} // namespace KT1::Core::IntelCoverage

#endif
