/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: the rule class, shared by its files (KT1Abilities.cpp says what it does).

#ifndef KT1_RULES_ABILITIES_RULE_H
#define KT1_RULES_ABILITIES_RULE_H

#include <cstdint>
#include <map>
#include <vector>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"

class CUnit;

namespace KT1 {

class Abilities : public Rule {
public:
	using State = Core::Abilities::State;
	using Upgraded = Core::Abilities::Upgraded;
	using TaskNow = Core::Abilities::TaskNow;
	enum Cmd : int32_t { SACRIFICE = 39520, REBUILD = 39530, ASSIST = 39531, INSTALL = 39200, REMOVE = 39250, TELEPORT = 39260 };   // DESIGN: the custom orders of the two gadgets

	Abilities();
	void Start() override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::Abilities::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static Abilities* Find();   // the running rule, else nullptr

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
	bool Fallback(int32_t u, float site, bool& remove, float& before, float& after);         // true: the sacrifice was made

	// AbilitiesUpgrades.cpp: unit_cmd_upgrades.lua
	void UpgradeCreated(int32_t u, int32_t def, int32_t team);
	void UpgradeDestroyed(int32_t u);
	void UpgradesFrame(int32_t f, const std::map<int32_t, float>& fixed);
	void Now(int32_t u, int32_t name, bool remove);
	int32_t AllowUpgrade(int32_t u, int32_t cmd);            // 0 yes, 1 no, 2 refuse

	State state;
	std::vector<Doors::Note> notes;

private:
	void SpawnDrone(int32_t u);
	void SpawnCmdDrone(int32_t u);
	void Rebuild();
	void Tend(int32_t f);
	void RebuildCmd();
	void Follow(int32_t f);
	void FollowOne(int32_t f, int32_t u, Core::Abilities::Carrier& c);
	void Assist(int32_t u, float reach);
	void AssistWork();
	void CmdDroneLost(int32_t d);
	void CarrierGone(int32_t u);
	void PublishToggle(int32_t u);
	void Request(const Core::Abilities::Ask& ask, int32_t team, float mass, float energy);
	static void Granted(void* self, const SimContext& context, int unit, uint32_t tag, float share);
	void Apply(const Core::Abilities::Ask& a, float share);

	void PublishSlots(int32_t u, const Upgraded& s);
	void Effects(int32_t u, Upgraded& s);
	void Begin(int32_t f, int32_t u, Upgraded& s, int32_t cmd, int32_t tag, const float* params);
	void Cancel(int32_t f, int32_t u, Upgraded& s);
	void Complete(int32_t u, Upgraded& s);
	void Teleport(int32_t u, const TaskNow& t);
	void StepTask(int32_t u, Upgraded& s, const std::map<int32_t, float>& fixed);
	void Progress(int32_t u, int32_t serial, float dp, float factor);
	float AssistRate(int32_t u) const;
	void Note(const char* kind, std::vector<float> values, std::string text = "") { notes.push_back({kind, std::move(values), std::move(text)}); }
	float MU = 1, FPS = 1;
	Economy::ConsumerId consumer = 0;

public:
	void LoadConfig(const LuaTable& cfg) override;
	void ConfigValues(Data::Values& v) const override;
};

} // namespace KT1

#endif
