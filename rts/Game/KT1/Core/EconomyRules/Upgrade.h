/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, structure upgrades and unit enhancements (eco_upgrade.lua, ported as it is; REQ ECO-011,
// ECO-006 R3). No engine include.
//
// The Lua stub drives it at the gadget's own places: it asks which tasks to work on, holds the paused ones, sums the
// assistants' build rates, makes the economy request and, at a completion, replaces the structure itself, then says
// what was made (After). A task is told apart from a later one of the same unit by its serial.

#ifndef KT1_CORE_ECONOMY_RULES_UPGRADE_H
#define KT1_CORE_ECONOMY_RULES_UPGRADE_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Types.h"

namespace KT1::Core::EconomyRules::Upgrade {

// PARITY (2026-12-20): the new structure carries the old one's damage in points: newMax - (oldMax - oldHealth). The original's finish hook
// sets the OLD unit to oldMax * (1 - damage / newMax), and its engine then gives the new unit the old one's health share, which comes to
// newMax - damage; an undamaged structure is full after the upgrade. Never below 1, never above newMax.
inline float CarriedHealth(float oldHealth, float oldMax, float newMax) {
	if (!(newMax > 0.0f) || !(oldMax > 0.0f)) return newMax;
	const float health = newMax - (oldMax - oldHealth);
	return health < 1.0f ? 1.0f : (health > newMax ? newMax : health);
}

// PARITY:02-101 keep current and queued guards in their slots, including factory rally orders.
// Changing only the target preserves each command's tag, options and surrounding orders.
template<class Queue, class Bind>
void RetargetGuards(Queue& commands, int guard, UnitId old, UnitId made, Bind bind) {
	for (auto& c : commands) {
		if (c.GetID() != guard || c.GetNumParams() != 1 || c.GetParam(0) != static_cast<float>(old)) continue;
		if (c.SetParam(0, static_cast<float>(made))) bind(c);
	}
}

enum class Kind : uint8_t { Upgrade, Enhance };
enum class Param : uint8_t { State, Ahead, Progress };       // rules params eco_upgrade_state, _ahead, _progress
enum class Refusal : uint8_t { None, Unfinished, PauseIdle };

// the reason an order is refused with (gamedata/ord_refuse.lua); empty: not refused
const char* Reason(Refusal r);
// "upgrade" or "enhance", as the Lua's task.kind
const char* KindName(Kind k);

constexpr float STATE_NONE = 0;      // DESIGN (eco_upgrade.lua): eco_upgrade_state
constexpr float STATE_RUNNING = 2;   // DESIGN (eco_upgrade.lua): eco_upgrade_state
constexpr int RESOURCES = 2;         // mass, then energy
// PARITY:FAF lua/SimUtils.lua:351 (progress > 0.05, "EcoManager & auto-paused mexes"): a given unit keeps its upgrade
// only above this fraction of the work
constexpr float GIFT_KEEP_ABOVE = 0.05f;
// PARITY:FAF lua/SimUtils.lua:257 (shareUpgrades = Share ~= 'ShareUntilDeath') and 346-353 (TransferUpgradeProgress is
// set by an upgrade start only, lua/sim/Unit.lua:2909): what an army change keeps of a task
constexpr bool KeepsOnGift(bool upgrade, float progress, bool shareUpgrades) {
	return upgrade && shareUpgrades && progress > GIFT_KEEP_ABOVE;
}

// what a unit def says, as the gadget reads it at load
struct DefInput {
	std::string name;
	std::optional<std::string> upgradeTo;     // customParams.eco_upgrade_to
	bool plant = false;                       // factory upgrades require another factory
	bool listed = false;                      // in a buildOptions: a builder can fresh-build it
	bool immediateUpgrade = false;            // customParams.eco_immediate_upgrade == "1": a plain order clears the queue first
	bool queueUnbuilt = false;                // customParams.ord_queue_unbuilt == "1": may queue an upgrade while built (11-125)
	bool differential = false;                // customParams.eco_upgrade_differential == "1" on the TARGET: an upgrade into it pays its cost less the source's
	std::optional<float> enhanceWork;         // customParams.eco_enhance_work
	std::optional<float> enhanceUpkeep;       // customParams.eco_enhance_upkeep_energy, per second
	bool extractor = false;                   // customParams.eco_needs_point == "1"
	float buildDistance = 0;
	float buildTime = 0;
	float metal = 0;
	float energy = 0;
	std::optional<std::string> supportTo = {};
};

// DS-000018 (parity: FAF issues a factory upgrade as a queued, non-clearing command, construction.lua
// UNITCOMMAND_Upgrade with clear false, appended behind the build in progress by Sim UNIT_IssueCommand): the upgrade
// waits, at no cost and no progress, until the factory's current product is finished; the factory starts no new
// product meanwhile (Tech::Start refuses creation while upgrading)
constexpr bool UpgradeRuns(bool producing) { return !producing; }

struct DefUpgrade {
	std::string name;
	int to = NONE;                            // the def an upgrade makes
	bool upgradeOnly = false;                 // an upgrade target no builder lists: only by upgrading
	bool plant = false;                       // a factory: its HQ upgrade refuses Guard while it runs (BLD-MECH-3)
	bool immediateUpgrade = false;
	bool queueUnbuilt = false;
	bool differential = false;
	std::optional<float> enhanceWork;
	std::optional<float> enhanceUpkeep;
	bool extractor = false;
	float buildDistance = 0;
	float buildTime = 0;
	float metal = 0;
	float energy = 0;
	int support = NONE;
};

// handed in by the stub when the gadget loads
struct Settings {
	int upgradeCommand = 0;
	int enhanceCommand = 0;
	int waitCommand = 0;                      // the engine's
	int stopCommand = 0;                      // the engine's
	int guardCommand = -1;                    // the engine's; -1: none
	float assistRadius = 0;                   // handed in: where an upgrade looks for its guards
	int assistLook = 0;                       // handed in: the orders of a builder looked through for its guard
	float stepsPerSecond = 1;                 // handed in: the sim rate
	std::string upgradeName, upgradeAction, upgradeTip;   // the Upgrade button; the tip is followed by the target's name
	std::string enhanceName, enhanceAction, enhanceTip;   // the Enhance button
};

struct Task {
	uint32_t serial = 0;
	Kind kind = Kind::Upgrade;
	int target = NONE;                        // an enhancement has none
	float work = 0;
	float m = 0;
	float e = 0;
	float progress = 0;
	int start = 0;
	std::optional<float> chainTo;             // the later step of the chain the order named
	std::optional<float> share;               // the last grant's, 0 too; none: no step of it has run yet
	bool Begun() const { return share.has_value(); }
	int assistSteps = 0;                      // the three readouts below stand only once a guard was seen
	int guardSteps = 0;
	float maxAssistDist = 0;                  // beyond reach
};

struct Refund {
	UnitId unit = NONE;
	int team = NONE;
	float m = 0;
	float e = 0;
};

// AllowCommand's answer and what it did
struct Answer {
	bool allowed = true;
	Refusal refusal = Refusal::None;          // the stub leaves the reason on the unit
	std::optional<Refund> refund;             // for the Lua's refund log
};

class World {
public:
	virtual ~World() = default;
	virtual bool Alive(UnitId unit) = 0;                      // there and not dead
	virtual int Def(UnitId unit) = 0;                         // NONE: gone
	virtual int Team(UnitId unit) = 0;                        // NONE: gone
	virtual bool Built(UnitId unit, float& progress) = 0;     // false: gone
	virtual bool Producing(UnitId) { return false; }          // DS-000018: a factory with an unfinished product on its pad
	virtual bool Position(UnitId unit, Point& out) = 0;
	virtual float Radius(UnitId unit) = 0;
	// the larger side of the unit's footprint, elmos (Core/Common/Reach.h); 0: none known
	virtual float Side(UnitId) { return 0; }
	// REQ ECO-014: multiplies the unit's own build cost by its neighbours' factors
	virtual void Discount(UnitId, float& /*mass*/, float& /*energy*/) {}
	// as Spring.GetUnitsInCylinder, in its order
	virtual void Near(const Point& at, float radius, std::vector<UnitId>& out) = 0;
	virtual bool Allied(int team, int other) = 0;             // as Spring.AreTeamsAllied(other, team)
	virtual bool Guards(UnitId builder, UnitId target, int look) = 0;
	virtual int Frame() = 0;
	virtual void State(UnitId unit, Param param, float value) = 0;
	// the unit's production stays on; its own work is suspended or not (upgrades never do: Upgrades::State)
	virtual void Suspend(UnitId unit, bool suspended) = 0;
	virtual void AddUpkeep(UnitId unit, float energyPerSecond) = 0;
	virtual void Clear(UnitId unit) = 0;      // the whole queue, before an immediate upgrade starts
	virtual void Started(UnitId unit, const Task& task) = 0;  // a task was made
	// owner 2027-01-01, PARITY: a factory at work on its upgrade takes orders for what the target builds, kept for the target
	// (Tech::Start holds them). target NONE: the upgrade is off, and those orders with it. Not called at a completion.
	virtual void Offer(UnitId, int /*target*/) {}
	virtual void Chained(UnitId unit, float step) = 0;        // and given a later step of the chain to go on to
	// resource: 0 mass, 1 energy; false: no such army
	virtual bool Store(int team, int resource, float& stored, float& storage) = 0;
	virtual void SetStore(int team, int resource, float value) = 0;
	// a command button, put behind the last
	virtual void Button(UnitId unit, int command, const std::string& name, const std::string& action,
		const std::string& tooltip) = 0;
};

// the amounts of one step's request
// DS-000019 (parity: FAF CUnitRepairTask/CBuildTaskHelper, each assisting builder spends from its own army; REQ ECO-006
// R2/R3): the upgrade's rate split by paying army. The upgraded unit's army comes first with its own rate; each
// assistant's rate goes to its own army, so an allied engineer's army pays its own share.
// DS-000160 (REQ ECO-014; PARITY:FAF Unit.lua UpdateConsumptionValues): each builder pays with its own neighbours' build
// factors, so an army's factors are the rate-weighted mean of its builders'.
struct TeamRate {
	int team;
	float rate;
	float mass = 1;                           // of the raw cost
	float energy = 1;
};
inline void RatesByTeam(int owner, float own, const std::vector<TeamRate>& helpers, std::vector<TeamRate>& out,
	float mass = 1, float energy = 1) {
	out.clear();
	out.push_back({owner, own, mass, energy});
	for (const TeamRate& h : helpers) {
		bool merged = false;
		for (TeamRate& o : out)
			if (o.team == h.team) {
				const float sum = o.rate + h.rate;
				if (sum > 0) {
					o.mass = (o.mass * o.rate + h.mass * h.rate) / sum;
					o.energy = (o.energy * o.rate + h.energy * h.rate) / sum;
				}
				o.rate = sum;
				merged = true;
				break;
			}
		if (!merged) out.push_back(h);
	}
}

// DS-000199 (PARITY:faf-re CUnitUpgradeTask, CBuildTaskHelper): the pause is the structure's alone. Its own rate stops and its
// assistants build on at theirs. DS-000267: the product stands from the first unpaused step, whatever that step was paid; an
// upgrade paused before it has none to assist yet. False: nothing works.
inline bool PausedShare(bool paused, bool begun, float others, float& own) {
	if (!paused) return true;
	own = 0;
	return begun && others > 0;
}

struct Cost {
	uint32_t serial = 0;
	int team = NONE;
	float m = 0;
	float e = 0;
	float part = 0;                           // the progress the whole request would make
};

struct Granted {
	bool live = false;                        // false: the task the grant was for is gone
	bool done = false;
	Task task;                                // as the grant left it
};

class Upgrades {
public:
	// nothing is kept; the defs are by unit def id
	void Reset(Settings settings, const std::vector<DefInput>& inputs);
	const Settings& Values() const { return settings; }

	void Created(UnitId unit, int def, World& world);         // the buttons of its def
	void Destroyed(UnitId unit) { tasks.erase(unit); }
	bool Taken(UnitId unit, World& world);                    // an army change loses the task, unrefunded
	// 15-037: an army change keeps an upgrade's progress when shareUpgrades and above GIFT_KEEP_ABOVE, else loses the task
	// unrefunded. true: kept (the caller pauses the unit).
	bool Carried(UnitId unit, bool shareUpgrades, World& world);
	Answer Command(UnitId unit, int def, int command, bool right, bool internal, std::optional<float> want,
		World& world, bool shift = false, bool priorWork = false);

	// a step's work on one unit, in the Lua's order: Visit; then, unless it is paused, Assist, Cost, the request
	const Task* Visit(UnitId unit, World& world);             // nullptr: no task (dropped when the unit is gone)
	void Assist(UnitId unit, World& world, std::vector<UnitId>& builders);   // the guards in reach, counted on the task
	bool Helps(UnitId builder, UnitId unit, World& world) const;   // Assist would count it, and the upgrade runs
	bool CostOf(UnitId unit, float rate, std::optional<float> fixedSeconds, World& world, Cost& out, float pending = 0) const;
	Granted Grant(UnitId unit, uint32_t serial, float part, float share, World& world, bool replaceReady = true);
	// after the Lua's part of a completion: the chain's next step on the unit made, an enhancement's upkeep
	// returns the upkeep added, if one was
	std::optional<float> After(UnitId old, UnitId made, Kind kind, std::optional<float> chainTo, World& world);

	const DefUpgrade* Def(int def) const;
	bool UpgradeOnly(int def) const;                    // an upgrade target no builder lists
	std::vector<int> UpgradeOnlyDefs() const;           // those defs, ascending
	const Task* Find(UnitId unit) const;
	size_t Count() const { return tasks.size(); }
	std::vector<UnitId> Ids() const {   // the structures with a task, ascending
		std::vector<UnitId> out;
		for (const auto& [unit, task] : tasks) out.push_back(unit);
		return out;
	}

private:
	bool Serves(UnitId builder, UnitId unit, const Point& at, World& world, float& gap, float& reach) const;
	friend struct EconomyRules::SaveAccess;   // a saved game (EconomyRulesSave.h)
	void Start(UnitId unit, Kind kind, World& world, bool support = false);
	void State(UnitId unit, float state, World& world);
	std::optional<Refund> Return(UnitId unit, const Task& task, World& world);

	Settings settings;
	std::vector<DefUpgrade> defs;
	std::map<UnitId, Task> tasks;
	std::vector<UnitId> near;                 // Assist's scratch
	uint32_t serial = 0;
};

// a step's `part` split among the armies building it, each by its rate's share and at its own factors of the raw cost
struct TeamPart {
	int team;
	float part, mass, energy;
};
inline std::vector<TeamPart> PartsByTeam(int owner, float own, const std::vector<TeamRate>& helpers, float part,
	float mass = 1, float energy = 1) {
	std::vector<TeamRate> shares;
	RatesByTeam(owner, own, helpers, shares, mass, energy);
	float total = 0;
	for (const TeamRate& s : shares) total += s.rate;
	std::vector<TeamPart> out;
	for (const TeamRate& s : shares) {
		const float f = total > 0 ? s.rate / total : (s.team == owner ? 1.0f : 0.0f);
		if (f > 0) out.push_back({s.team, part * f, s.mass, s.energy});
	}
	return out;
}

} // namespace KT1::Core::EconomyRules::Upgrade

#endif
