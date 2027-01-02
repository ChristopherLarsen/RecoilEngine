/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: the rule class, shared by its files (KT1Abilities.cpp says what it does).

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Core/EconomyRules/Upgrade.h"
#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/Abilities/TeleportLanding.h"
#include "Game/KT1/Core/Buffs/BuffLayer.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"

class CUnit;
struct UnitDef;

namespace KT1 {

class Abilities : public Rule {
public:
	using State = Core::Abilities::State;
	using Upgraded = Core::Abilities::Upgraded;
	using TaskNow = Core::Abilities::TaskNow;
	enum Cmd : int32_t { SACRIFICE = 39520, REBUILD = 39530, ASSIST = 39531, INSTALL = 39200, REMOVE = 39250, TELEPORT = Core::Abilities::TELEPORT_ORDER };   // DESIGN: the custom orders of the two gadgets

	Abilities();
	void Start() override;
	// the gadgets' places (AbilitiesPass.cpp)
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	void Flush();                                            // does what the notes ask
	std::map<int32_t, float> fixed;                          // by army: a development build's build seconds; not saved
	struct CarrierConfig {                                   // SPC-016, by unit code
		bool command = false, toggle = false, removeUpgrade = false, fixedTime = false;
		std::optional<float> reach;
		std::optional<Core::Abilities::Kind> kind;
		float fixed = 0, retask = 0;
		int32_t count = -1;                                  // DESIGN: -1 no count
		std::string unit;
	};
	void PushLua(lua_State* L) override;
	uint32_t MinLoadVersion() const override { return Core::Abilities::MIN_SAVE_VERSION; }
	uint32_t SaveVersion() const override { return Core::Abilities::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static Abilities* Find();   // the running rule, else nullptr
	static float ApproachRangeOf(const SimContext& context, int32_t unit);   // 11-130: AbilitiesApi.h's torpedo approach, elmos; 0: no torpedo approach

	// AbilitiesDrones.cpp: spc_abilities.lua
	void Created(int32_t u, int32_t def);
	void Finished(int32_t u, int32_t def);
	void Given(int32_t u, int32_t team);
	void Destroyed(int32_t u);
	void HandOver(int32_t u);
	void Frame(int32_t f);
	bool Register(int32_t u, int32_t def, bool upgraded);   // SPC-016: a command unit's carrier; false: its def is none
	void SetUpgrades(int32_t u, int32_t n);
	void SetRebuild(int32_t u, bool on);
	int32_t Allow(int32_t u, int32_t def, int32_t cmd, const std::vector<float>& params);   // 0 yes, 1 no, 2 refuse (the order's reason)
	bool Asks(Economy::ConsumerId id) const { return id == consumer; }
	bool HelpsInstall(int32_t builder, int32_t id) const;   // its rate goes into the command unit's running install
	bool StationHelps(int32_t station, int32_t unit) const;
	bool Installing(const CUnit* site) const;                                                // DS-000126
	bool Fallback(int32_t u, float site, bool walk, bool& remove, float& before, float& after);         // true: the sacrifice was made

	// AbilitiesUpgrades.cpp: unit_cmd_upgrades.lua
	void UpgradeCreated(int32_t u, int32_t def, int32_t team);
	void UpgradeDestroyed(int32_t u);
	void UpgradesFrame(int32_t f, const std::map<int32_t, float>& fixed);
	void PadsFrame(const std::map<int32_t, float>& fixedTeams);   // AbilitiesPads.cpp: the teleport pads
	void AurasFrame(int32_t f);                              // 13-049 / 13-010: the regen aura's buffs
	void Now(int32_t u, int32_t name, bool remove);
	void RestoreUpgrades(int32_t unit, const Core::Abilities::CarriedUpgrades& carried);
	int32_t AllowUpgrade(int32_t u, int32_t cmd, bool shifted);            // 0 yes, 1 no, 2 refuse
	static bool Banned(const std::string& upgrade);          // port 10-042: named in the match's restrict_units or by a preset

	State state;
	std::vector<Doors::Note> notes;

	uint32_t LockedSwitches(int32_t unit) const;           // V19
	bool BuildCommandAllowed(int32_t u, int32_t target, bool shifted) const;   // 10-096: a build target's tab against the suite's reach
private:
	std::vector<std::string> setCodes;                       // the unit code of each set behind the command unit's
	std::map<std::string, CarrierConfig> carrierConfigs;     // codes in lower case
	std::optional<CarrierConfig> commandCarrier;
	std::vector<std::map<int32_t, std::string>> tips;        // by set and name's place: the install order's tooltip
	std::vector<std::map<int32_t, std::vector<Core::Buffs::Buff>>> buffs;   // 13-008: by set and name's place; config, not saved
	std::vector<std::map<int32_t, uint32_t>> toggleCaps;   // 11-115: toggle caps an installed upgrade grants, by set and name; config, not saved
	std::vector<std::map<int32_t, uint32_t>> toggleLocks;  // V19: switches an installed upgrade takes from the player; config, not saved
	std::vector<std::set<int32_t>> stunUps;                // CMB-023 R6: by set, the upgrades that switch the gun's stun on; config, not saved
	void BuildDefs();
	Core::Abilities::Def DefOf(const UnitDef& ud) const;
	void Do(const Doors::Note& n);
	static void DoEffects(CUnit& u, const std::vector<float>& v);
	void SpecialButtons(CUnit& u) const;
	bool SacrificeOpen(const CUnit& u) const;                // a def's spc_sacrifice_enhancement: the upgrade that grants the order
	void Sacrifice(int32_t unit, float site, bool walk, bool& remove);   // walk: may set the goal
	void SacrificeFrame();
	int SpecialCallIn(const std::string& callin, lua_State* L, int first);
	void UpgradeButtons(CUnit& u, int32_t set);
	const char* UpgradeReason(int32_t cmd) const;
	int UpgradeCallIn(const std::string& callin, lua_State* L, int first);
	void PruneSuiteBuilds(const CUnit& u, const Upgraded& s);                  // 10-096: queued builds past the suite's reach
	bool SpawnDrone(int32_t u);
	bool SpawnCmdDrone(int32_t u);
	void Rebuild();
	void Tend(int32_t f);
	void Berths();
	void Undock(int32_t drone);
	void RebuildCmd();
	void Follow(int32_t f);
	void FollowOne(int32_t f, int32_t u, Core::Abilities::Carrier& c);
	void Assist(int32_t u, float reach);
	void StationDrones(int32_t f, int32_t u, float reach);
	void AssistWork();
	void DroneLost(int32_t d, bool surviving, bool retiring = false);
	void CarrierGone(int32_t u);
	void PublishToggle(int32_t u);
	void Request(const Core::Abilities::Ask& ask, int32_t team, float mass, float energy);
	static void Granted(void* self, const SimContext& context, int unit, uint32_t tag, float share);
	void Apply(const Core::Abilities::Ask& a, float share);

	void PublishSlots(int32_t u, const Upgraded& s);
	void Bones(int32_t u, const Upgraded& s);
	void Effects(int32_t u, Upgraded& s);
	void Begin(int32_t f, int32_t u, Upgraded& s, int32_t cmd, int32_t tag, const float* params);
	void Cancel(int32_t f, int32_t u, Upgraded& s, const char* reason = "order replaced");
	void Complete(int32_t u, Upgraded& s);
	bool Teleport(int32_t u, const TaskNow& t);
	static bool CanLand(const CUnit& u, float x, float z);   // port 13-064

	// AbilitiesPads.cpp
	void PadCreated(int32_t id, const UnitDef& ud);
	void PadGone(int32_t id);
	void PadShow(int32_t id, float charge);
	void PadBegin(int32_t id, Core::Abilities::Pad& p, int32_t tag, float x, float z);
	void PadIdle(int32_t id, Core::Abilities::Pad& p);
	void PadCancel(int32_t id, Core::Abilities::Pad& p, const char* reason);
	void PadFire(int32_t id, Core::Abilities::Pad& p);
	void PadProgress(int32_t id, int32_t serial, float part, float share);
	std::map<int32_t, int32_t> padLights;                    // by pad: how many of its lights are on; not saved
	void StepTask(int32_t u, Upgraded& s, const std::map<int32_t, float>& fixed, bool paused);
	void Progress(int32_t u, int32_t serial, float dp, float factor);
	bool Assists(int32_t builder, const CUnit& u) const;
	bool InAssistReach(const CUnit& builder, const CUnit& u) const;
	std::vector<Core::EconomyRules::Upgrade::TeamRate> Helpers(const CUnit& u, int32_t serial, bool paused) const;
	bool Joins(const CUnit& builder, int32_t serial, bool paused) const;
	void Note(const char* kind, std::vector<float> values, std::string text = "") { notes.push_back({kind, std::move(values), std::move(text)}); }
	float MU = 1, FPS = 1;
	Economy::ConsumerId consumer = 0;

public:
	void LoadConfig(const LuaTable& cfg) override;
	void ConfigValues(Data::Values& v) const override;
};

} // namespace KT1
