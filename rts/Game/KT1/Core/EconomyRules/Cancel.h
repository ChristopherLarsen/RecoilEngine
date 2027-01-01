/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, cancel and decay (eco_cancel.lua, ported as it is; REQ ECO-016 v2). No engine include.
//
// Kept: the builders and the units under construction (from the unit events), what a factory's order cancelled, the
// sites that are abandoned or cancelled by a player, and each army's total of refunds. game_eco.lua asks NoRefund and
// Forget inside UnitDestroyed, also while Confirm or the Lua's own destroys are running, so no walk here holds an
// iterator across a write that raises call-ins.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <vector>

#include "Types.h"

namespace KT1::Core::EconomyRules::Cancel {

// what a unit def says, as the gadget reads it at load
struct DefInput {
	bool builder = false;            // ud.isBuilder with a build speed
	bool factory = false;            // ud.isFactory
	bool canMove = false;
	float metal = 0;
	float energy = 0;
	float buildTime = 0;             // DS-000028: the def's build time; 0: the flat handed-in rate
	// port 02-110: a barely started frame decays fast. 0: this unit never does
	float fastBelow = 0;             // progress below which it does
	float fastPerSecond = 0;         // target fraction of maximum HP lost per second, including natural decay
};

// handed in by the stub when the gadget loads
// PARITY:MOVE-ATK-5: the original takes 5 for Shift or Ctrl, and 5 for both (no product); none takes 1
constexpr int Take(bool shift, bool ctrl, int takeShift, int takeCtrl) {
	if (shift && ctrl) return takeShift > takeCtrl ? takeShift : takeCtrl;
	return shift ? takeShift : (ctrl ? takeCtrl : 1);
}

struct Settings {
	float decayPerSecond = 0;        // handed in: progress an abandoned site loses
	float decaySteps = 0;            // handed in: the steps one pass's loss stands for (correction note C-ECO-R8)
	float stepsPerSecond = 1;        // handed in: the sim rate
	int confirmSteps = 0;            // handed in: the wait for the engine to drop a cancelled item
	int takeShift = 1;               // handed in: entries a Shift order takes, a factor
	int takeCtrl = 1;                // handed in: entries a Ctrl order takes, a factor
};

// DS-000028 (parity: FAF Unit::MotionTick, Materialize(-0.1 / max(BuildCostEnergy, BuildCostMass, BuildTime)) every 0.1 s):
// the progress an abandoned unit loses a second follows its own def. A def with no costs keeps the flat handed-in rate;
// the costs are in the original's amounts (Core/Common/EcoScale.h): they are compared with a time
constexpr float NaturalPerSecond(float metal, float energy, float buildTime, float flat) {
	const float most = metal > energy ? (metal > buildTime ? metal : buildTime) : (energy > buildTime ? energy : buildTime);
	return buildTime > 0 && most > 0 ? 1.0f / most : flat;
}

// DS-000028: Materialize lowers health by the same fraction of maximum health as the progress lost
constexpr float DecayedHealth(float health, float maxHealth, float lost, float buildAfter) {
	const float h = health - lost * maxHealth;
	const float cap = buildAfter * maxHealth;
	return h < cap ? h : cap;
}

enum class Flag : uint8_t { Abandoned, Cancelled, FactoryCancel };
constexpr int FLAGS = 3;             // DESIGN: the number of flags

// REQ ECO-016 R4: WAIT shifts the current build one place behind the queue head.
template<class Queue>
size_t BuildFront(const Queue& queue, int wait) {
	return !queue.empty() && queue.front().GetID() == wait ? 1 : 0;
}

// A priority order goes after WAIT, and in repeat mode after the current item too.
template<class Queue>
size_t PriorityPosition(const Queue& queue, int wait, bool repeat) {
	const size_t first = BuildFront(queue, wait);
	return first + (repeat && first < queue.size() ? 1 : 0);
}

inline bool RemovesPausedBuild(int order, bool waiting, size_t position) {
	return waiting && position == 1 && order < 0;
}

// what Confirm did with an entry; the numbers are the check's
enum class Outcome : int8_t { NotDue = -1, Gone = 0, Destroyed = 1, Kept = 2 };

struct Health {
	float health = 0;
	float maxHealth = 0;
	float build = 0;
};

struct Refunded {
	float m = 0;
	float e = 0;
};

struct UnitRefund {
	bool answer = false;             // RefundUnit's return
	bool pays = false;               // this call returns resources (else the economy tracks them, or there are none)
	int team = NONE;
	float m = 0;
	float e = 0;
};

class World {
public:
	virtual ~World() = default;
	virtual bool Valid(UnitId unit) = 0;
	virtual int Def(UnitId unit) = 0;                          // NONE: gone
	virtual int Team(UnitId unit) = 0;                         // NONE: gone
	virtual bool BeingBuilt(UnitId unit) = 0;
	virtual bool Read(UnitId unit, Health& out) = 0;           // false: gone
	virtual UnitId Building(UnitId builder) = 0;               // NONE: nothing
	virtual int Queued(UnitId factory, int command) = 0;       // that command's entries in a factory's build queue
	virtual int Frame() = 0;
	virtual void AllUnits(std::vector<UnitId>& out) = 0;
	// removed as a reclaim removes it; raises the unit's call-ins before it returns
	virtual void Destroy(UnitId unit) = 0;
	virtual void Decay(UnitId unit, float health, float build) = 0;
	// resource: 0 mass, 1 energy; false: no such army
	virtual bool Store(int team, int resource, float& stored, float& storage) = 0;
	virtual void SetStore(int team, int resource, float value) = 0;
	virtual void Total(int team, const Refunded& total) = 0;   // the army's refund totals, written
};

class Cancels {
public:
	// nothing is kept; the defs are by unit def id
	void Reset(Settings settings, std::vector<DefInput> defs);

	void Created(UnitId unit, int def, World& world);
	void Finished(UnitId unit, World& world);
	void Destroyed(UnitId unit);

	// a factory's right-clicked build order; the unit whose item it takes, else NONE
	UnitId Command(UnitId factory, int def, int command, bool right, bool shift, bool ctrl, bool alt, World& world);
	// A tagged removal also reaches StopBuild, without a preceding right-click order.
	void FactoryCancelled(UnitId item) { flags[Index(Flag::FactoryCancel)].insert(item); }
	// one cancelled item, a moment later: the unit the engine kept is removed
	Outcome Confirm(UnitId unit, int frame, World& world);

	// the abandoned-site pass: `targets` are the units the economy and the upgrades work on
	void Decay(std::span<const UnitId> targets, World& world, int elapsedSteps = 0);
	// its two halves, for the check
	void DecayBegin(std::span<const UnitId> targets, World& world);
	bool DecayOne(UnitId unit, World& world, int elapsedSteps = 0);                  // true: it lost progress

	bool NoRefund(UnitId unit) const;                          // REQ ECO-016 v2 R3, R5
	void Forget(UnitId unit);
	bool Has(Flag flag, UnitId unit) const { return flags[Index(flag)].count(unit) != 0; }

	void CreditStore(int team, int resource, float amount, World& world);
	void Credit(int team, float m, float e, World& world);     // the stores, then Count
	void Count(int team, float m, float e, World& world);
	const Refunded* TotalOf(int team) const;

	// tracked: the economy holds what this unit was paid and returns it itself; apply: pay it here
	UnitRefund RefundUnit(UnitId unit, bool tracked, bool apply, World& world);
	// a player's cancel of a site: true when the stub is to refund it and remove it (it is marked cancelled here).
	// team: the player's, empty for none; built: a factory is building it
	bool CancelSite(UnitId unit, std::optional<int> team, bool built, World& world);

	size_t Pending() const { return cancelling.size(); }
	std::vector<UnitId> PendingIds() const {   // ascending
		std::vector<UnitId> out;
		for (const auto& [unit, item] : cancelling) out.push_back(unit);
		return out;
	}
	size_t Unfinished() const { return unfinished.size(); }
	size_t Abandoned() const { return flags[Index(Flag::Abandoned)].size(); }

private:
	friend struct EconomyRules::SaveAccess;   // a saved game (EconomyRulesSave.h)
	struct Item {
		UnitId factory = NONE;
		int frame = 0;
	};
	static size_t Index(Flag flag) { return static_cast<size_t>(flag); }
	const DefInput* Def(int def) const;

	Settings settings;
	std::vector<DefInput> defs;
	std::set<UnitId> builders;
	std::set<UnitId> unfinished;
	std::map<UnitId, float> fastLoss;         // temporary HP penalty, independent of work and combat damage
	std::map<UnitId, Item> cancelling;
	std::array<std::set<UnitId>, FLAGS> flags;
	std::map<int, Refunded> refunded;
	std::set<UnitId> worked;                 // the pass under way
	std::vector<UnitId> scratch;
	bool seeded = false;
};

} // namespace KT1::Core::EconomyRules::Cancel
