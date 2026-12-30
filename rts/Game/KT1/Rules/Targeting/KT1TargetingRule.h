/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: the rule class (KT1Targeting.cpp), seen by TargetingApi.cpp and TargetingBridge.cpp only.

#ifndef KT1_TARGETING_RULE_H
#define KT1_TARGETING_RULE_H

#include <cstdint>
#include <vector>

#include "KT1TargetingWorld.h"

#include "Game/KT1/Core/Targeting/TargetState.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/KT1Rule.h"

class CUnit;
class CProjectile;
struct Command;

struct lua_State;

namespace KT1::Targeting {

class TargetingRule : public Rule {
public:
	void LuaPasses(std::vector<LuaPass>& out) const override;   // H07: unit_cmd_gun's place, cmb_targeting's order check
	void RunPass(const std::string&, int) override { StepGuns(); }
	void SetLuaStepsGuns(bool on);
	// the event client, at the call-in (as cmb_targeting's UnitCreated and UnitDestroyed): the engine step gets the calls in
	// the engine's event order, interleaved with the fire-state orders as in Lua (its wake queue keeps call order)
	void UnitCreatedNow(const CUnit* u);
	void UnitDestroyedNow(const CUnit* u);
	void ShotCreatedNow(const CProjectile* p);   // cmb_targeting's ProjectileCreated, at the call-in
	void ShotGoneNow(const CProjectile* p);
	// check mode, before the game: the call-ins in order, replayed at step 0's FrameStart, where the gadget's answers to
	// them are compared (its pre-game answers fall in step 0). On mode takes them at once (the engine step's call order)
	enum class PreCall { Created, Command, Destroyed };
	struct PreGame { int32_t unit; int32_t command; PreCall call; };
	std::vector<PreGame> preGame;
	bool Deferred(const CUnit* u, int32_t command, PreCall call);
	void ReplayPreGame();
	void SetAtPlace(bool on);
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	void SetRules(float insetMu, float skipS, float overkill, int32_t extraTicks, bool lineFriends);   // dev fixtures
	bool AskAtPlace(lua_State* L);   // cmb_targeting's AllowCommand arguments from stack index 1
	void StepGuns();   // the command guns of this step (unit_cmd_gun GameFrame)
	static constexpr const char* NAME = "Targeting";

	TargetingRule();
	// the rule after its LoadConfig (on or check), else nullptr
	static TargetingRule* Live();
	bool On() const { return Enabled() && SwitchMode() == Mode::On; }

	void LoadConfig(const LuaTable& cfg) override;
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override;   // data/kt1/targeting.json (TargetingConfig::Describe)
	void ConfigValues(Data::Values& values) const override;
	void Start() override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override;
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;

	Core::Targeting::TargetState state;
	Core::Targeting::TargetingDefs defs;
	Core::Targeting::TargetingParams params;
	Core::Targeting::TargetingConfig config;
	EngineWorld world;
	bool atPlace = false;   // cmb_targeting asks the order check from its AllowCommand (AtPlace): the chain answers yes
	bool luaStepsGuns = true;   // unit_cmd_gun calls StepGuns (CallsStepGuns): the command guns run there, not at FrameStart
	Core::Targeting::TargetingContext Context() const { return {defs, params}; }
	int32_t CurrentFrame() const;

private:
	void SetUp();   // after either config read: the params each time, the state and registrations once
	bool setUp = false;
	void RegisterPhases();
	void RegisterAllow();
	void RegisterSync();
	void CommandGuns(const SimContext& c);
	void Created(const SimContext& c, int32_t id, int32_t def);
	void Destroyed(const SimContext& c, int32_t id);
	void ShotCreated(const SimContext& c, int32_t projectile, int32_t weaponDef);
	void ShotGone(const SimContext& c, int32_t projectile);
	bool AllowCommand(const CUnit* u, const Command& cmd);
public:
	void UnitCommand(const CUnit* u, const Command& cmd);   // the fire-state client's call
private:
	void AddFireStateClient();
};

} // namespace KT1::Targeting

#endif
