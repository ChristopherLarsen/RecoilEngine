/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules, the adapter's own header: the system around the Core parts, the engine's reads and writes, the unit
// defs' facts and the Lua bridge. In check mode the worlds write nothing: they report what they would feed the engine,
// and answer the reads of what Lua has since changed with what Lua read itself.
#ifndef KT1_RULES_ECONOMY_RULES_SYSTEM_H
#define KT1_RULES_ECONOMY_RULES_SYSTEM_H

#include <array>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/EconomyRules/Adjacency.h"
#include "Game/KT1/Core/EconomyRules/Cancel.h"
#include "Game/KT1/Core/EconomyRules/EconomyRulesConfig.h"
#include "Game/KT1/Core/EconomyRules/Reasons.h"
#include "Game/KT1/Core/EconomyRules/T36.h"
#include "Game/KT1/Core/EconomyRules/Tech.h"
#include "Game/KT1/Core/EconomyRules/Upgrade.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

class CUnit;
struct lua_State;

namespace KT1::EconomyRules {

namespace CR = Core::EconomyRules;

constexpr char NAME[] = "EconomyRules";

// one reported value: the check's answer in check mode, a trace row of a recording run otherwise
// (Core/EconomyRules/Report.h has the keys)
void Give(bool checking, const char* column, int id, int index, int count, float value);

inline auto Reporter(bool checking) {
	return [checking](const char* column, int id, int index, int count, float value) {
		Give(checking, column, id, index, count, value);
	};
}

// the scout pass's reads and writes, as the Spring calls unit_t36_rules.lua makes do them
class ScoutWorld: public CR::T36::World {
public:
	bool Valid(CR::UnitId unit) override;
	bool Position(CR::UnitId unit, CR::Point& out) override;
	bool MoveWanted(CR::UnitId unit) override;
	void Hold(CR::UnitId unit, bool on) override;
	void Deployed(CR::UnitId unit, bool on) override;

	bool checking = false;
};

// the build buttons' reads and writes, for one pass: `lua` and `restrictedAt` name the restrictions table the pass was
// given
class ButtonWorld: public CR::Reasons::World {
public:
	bool Builder(CR::UnitId unit, int& def, int& team) override;
	std::span<const int> Options(int def) override;
	std::optional<float> Needed(CR::UnitId unit) override;
	std::optional<float> NeededFor(CR::UnitId unit, int option) override;
	bool Restricted(int def) override;
	void Looked(CR::UnitId unit, int def, int team, const std::optional<float>& need) override;
	int Find(CR::UnitId unit, int option) override;
	std::string Tooltip(CR::UnitId unit, int index, int option) override;
	void Edit(CR::UnitId unit, int index, int option, CR::Reasons::Reason reason, const std::string& tooltip) override;

	bool checking = false;
	bool debug = false;                                   // mod option bld_reasons_debug
	const CR::Tech::Tech* tech = nullptr;
	std::vector<std::vector<int>> options;                // by unit def id
	std::map<std::pair<int, int>, std::string> luaRead;   // check: (unit, option) -> the tooltip Lua read
	lua_State* lua = nullptr;
	int restrictedAt = 0;
};

// the upgrades' reads and writes, as the Spring calls eco_upgrade.lua makes do them; the economy's setters go through
// EconomyApi.h
class UpgradeWorld: public CR::Upgrade::World {
public:
	bool Alive(CR::UnitId unit) override;
	int Def(CR::UnitId unit) override;
	int Team(CR::UnitId unit) override;
	bool Built(CR::UnitId unit, float& progress) override;
	bool Producing(CR::UnitId unit) override;
	bool Position(CR::UnitId unit, CR::Point& out) override;
	float Radius(CR::UnitId unit) override;
	float Side(CR::UnitId unit) override;
	void Discount(CR::UnitId unit, float& mass, float& energy) override;
	void Near(const CR::Point& at, float radius, std::vector<CR::UnitId>& out) override;
	bool Allied(int team, int other) override;
	bool Guards(CR::UnitId builder, CR::UnitId target, int look) override;
	int Frame() override;
	void State(CR::UnitId unit, CR::Upgrade::Param param, float value) override;
	void Suspend(CR::UnitId unit, bool suspended) override;
	void Clear(CR::UnitId unit) override;
	void AddUpkeep(CR::UnitId unit, float energyPerSecond) override;
	void Started(CR::UnitId unit, const CR::Upgrade::Task& task) override;
	void Offer(CR::UnitId unit, int target) override;
	void Chained(CR::UnitId unit, float step) override;
	bool Store(int team, int resource, float& stored, float& storage) override;
	void SetStore(int team, int resource, float value) override;
	void Button(CR::UnitId unit, int command, const std::string& name, const std::string& action,
		const std::string& tooltip) override;

	// check: an army's stores as they stand now, before the Lua writes them
	void ReadStores(int team);

	bool checking = false;
	// check: by army (mass, its storage, energy, its storage), until the mirrored order is over
	std::map<int, std::array<float, 4>> stores;   // DESIGN: the four numbers
};

// the cancel and decay passes' reads and writes, as eco_cancel.lua's Spring calls do them
class CancelWorld: public CR::Cancel::World {
public:
	bool Valid(CR::UnitId unit) override;
	int Def(CR::UnitId unit) override;
	int Team(CR::UnitId unit) override;
	bool BeingBuilt(CR::UnitId unit) override;
	bool Read(CR::UnitId unit, CR::Cancel::Health& out) override;
	CR::UnitId Building(CR::UnitId builder) override;
	int Queued(CR::UnitId factory, int command) override;
	int Frame() override;
	void AllUnits(std::vector<CR::UnitId>& out) override;
	void Destroy(CR::UnitId unit) override;
	void Decay(CR::UnitId unit, float health, float build) override;
	bool Store(int team, int resource, float& stored, float& storage) override;
	void SetStore(int team, int resource, float value) override;
	void Total(int team, const CR::Cancel::Refunded& total) override;

	bool checking = false;
};

class System {
public:
	bool Checking() const;
	void Save(Core::Registry::Writer& out) const;
	bool Load(Core::Registry::Reader& in, uint32_t version);   // false: the saved game is refused

	void ResetScouts(int period);
	void ResetTech();
	void ResetAdjacency();
	void ResetReasons(CR::Reasons::Settings settings, bool debug);
	void ResetUpgrades(CR::Upgrade::Settings settings);
	void ResetCancels(const CR::Cancel::Settings& settings);
	const KT1::Core::EconomyRules::EconomyRulesConfig* defsConfig = nullptr;   // the rule's own, for what is read per unit def

	// a unit left a factory; luaMoves: check mode, the moves Lua read before it ordered
	void FromFactory(int unit, int def, int factory, int factoryDef);
	// adjacency: a structure finished, or one gone; the factors are the economy's
	void Add(int unit, int def, float gap);
	void Remove(int unit, float gap);
	void CheckBeside(const CUnit& mark, float gap) const;   // kt1ruleslight 8
	void RefreshGiving(float gap);   // before each settle: a giver gives while it is on (its upkeep paid)

	bool Frozen(int unit) const;                          // GG.Tech.Frozen: a secondary without a primary of its tier
	bool MayBuild(int factory, int product) const;        // a unit and a unit def (Tech.h)

	CR::T36::Scouts scouts;
	CR::T36::Values unitValues;
	ScoutWorld scoutWorld;
	bool factoryLog = false;                              // mod option fac_test
	std::map<int, std::vector<CR::Point>> luaMoves;       // check: by unit
	CR::Tech::Tech tech;
	CR::Adjacency::Adjacency adjacency;
	CR::Reasons::Reasons reasons;
	ButtonWorld buttons;
	CR::Upgrade::Upgrades upgrades;
	UpgradeWorld upgradeWorld;
	CR::Cancel::Cancels cancels;
	CancelWorld cancelWorld;

private:
	// the parts whose Reset a gadget called
	struct Made {
		bool scouts = false, tech = false, adjacency = false, reasons = false, upgrades = false, cancels = false;
	};

	void Factors(int unit, const CR::Adjacency::Factors& f);

	Made made;
	std::vector<std::pair<int, bool>> changed;   // RefreshGiving's scratch: not saved
};

// what each unit def says, as the gadgets read it at load (EconomyRulesDefs.cpp)
std::vector<CR::Tech::DefInput> ReadTechDefs();
std::vector<CR::Adjacency::DefInput> ReadAdjacencyDefs();
std::vector<std::vector<int>> ReadBuildOptions();
std::vector<CR::Upgrade::DefInput> ReadUpgradeDefs();
std::vector<CR::Cancel::DefInput> ReadCancelDefs(const KT1::Core::EconomyRules::EconomyRulesConfig& config);

// the running system: nullptr when it is off
System* Running();

} // namespace KT1::EconomyRules

#endif
