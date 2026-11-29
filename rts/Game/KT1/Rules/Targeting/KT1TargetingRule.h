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
struct Command;

struct lua_State;

namespace KT1::Targeting {

class TargetingRule : public Rule {
public:
	void SetLuaStepsGuns(bool on);
	void TakePendingOrders(int32_t id);
	void NoteCreated(const CUnit* u);   // the event client: a unit made, in the engine's order
	void SetAtPlace(bool on);
	bool AskAtPlace(lua_State* L);   // cmb_targeting's AllowCommand arguments from stack index 1
	void StepGuns();   // the command guns of this step (unit_cmd_gun GameFrame)
	static constexpr const char* NAME = "Targeting";

	TargetingRule();
	// the rule after its LoadConfig (on or check), else nullptr
	static TargetingRule* Live();
	bool On() const { return Enabled() && SwitchMode() == Mode::On; }

	void LoadConfig(const LuaTable& cfg) override;
	void ConfigValues(Data::Values& values) const override;
	void Start() override;
	void PushLua(lua_State* L) override;

	Core::Targeting::TargetState state;
	Core::Targeting::TargetingDefs defs;
	Core::Targeting::TargetingParams params;
	Core::Targeting::TargetingConfig config;
	EngineWorld world;
	bool atPlace = false;   // cmb_targeting asks the order check from its AllowCommand (AtPlace): the chain answers yes
	bool luaStepsGuns = false;   // unit_cmd_gun calls StepGuns (CallsStepGuns): the command guns run there, not at FrameStart
	bool startRead = false;   // the step-0 FrameStart reader handled the events up to startSeq
	uint64_t startSeq = 0;
	// the fire-state orders given before Created reached this rule, in the order given: Lua calls SupComTgtFireState once
	// per order, so each is applied (and compared) once. Step -1: an order given before the game
	// after: the units made in this batch before the order was given (createdSeen then). The engine step queues each wake in
	// call order, so the orders are applied between the batch's Created calls as they were given in Lua
	struct PendingOrder { int32_t unit, step, cmd, after; };
	std::vector<PendingOrder> pendingOrders;
	int32_t createdSeen = 0;                 // real units made since the last FrameEnd batch (the event client's count)
	std::vector<int32_t> createdInBatch;     // the ids this Events call has passed to Created
	void ApplyOrders(const SimContext& c, int32_t upTo);
	int32_t diagCreated = 0, diagSkipped = 0, diagNoSlot = 0, diagStored = 0;   // DIAG 3: per step, logged at FrameEnd
	Core::Targeting::TargetingContext Context() const { return {defs, params}; }
	int32_t CurrentFrame() const;

private:
	void RegisterPhases();
	void RegisterAllow();
	void RegisterSync();
	void CommandGuns(const SimContext& c);
	void Events(const SimContext& c, bool skipStart);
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
