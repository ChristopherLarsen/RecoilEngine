/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Carry (version 1; LUA-FREE S13). Transports' room, carriers' stored aircraft, air pads, their queues, repair and refuel.
//
// Replaces:   LuaRules/Gadgets/spc_cargo.lua and LuaRules/Gadgets/spc_staging.lua (REQ ORD-009, ORD-011, SPC-009, SPC-012, SPC-015,
//             MOV-015 R3): its passes (CarryDefs.cpp) stand in their places; what happens to cargo that dies is CargoDeath's.
// Switch:     mod option kt1_carry (default off); needs kt1_economy and kt1_fuel on
// Config:     gamedata/kt1/carry.lua; the per-def data from the unit defs (CarryDefs.cpp); both are saved.
// Timer:      KT1::Carry
// Lua:        Spring.KT1.Carry (CarryLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended. Not carried over: the mod option spc_transport_height (the bridge keeps the Lua then),
// spc_cargo_log, the failure counters of the tests. Stored aircraft ride in carrier id order (the Lua: hash order).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cstdlib>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/MoveTypes/HoverAirMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {
constexpr const char* NAME = "Carry";
}

Carry::Carry() : Rule({NAME, 1, true, "LuaRules/Gadgets/spc_cargo.lua, spc_staging.lua", false, false, true, Core::Registry::Persist::Saved}) {}

Carry* Carry::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Carry*>(r) : nullptr;
}

void Carry::Start() {
	CTimeProfiler::RegisterTimer("KT1::Carry");
	state = State{};
	hoverHeld.clear();
	hoverRebuild = false;
	const Rule* eco = Registry::Get().Find("Economy");
	const Rule* fuel = Registry::Get().Find("Fuel");
	if (eco == nullptr || eco->SwitchMode() != Mode::On || fuel == nullptr || !fuel->Enabled()) {
		LOG_L(L_FATAL, "[KT1] kt1_carry needs kt1_economy and kt1_fuel on");
		std::abort();
	}
	FPS = Core::Rate::StepsPerSecond();
	BuildDefs();
	FuelApi::SetLowDefault(state.lowFuel);
	FuelApi::Drive();
	consumer = Economy::AddConsumer(NAME, this, &Carry::Granted);
}

void Carry::Save(Core::Registry::Writer& w) const { Core::Carry::Save(state, w); }
bool Carry::Load(Core::Registry::Reader& r, uint32_t version) {
	const bool ok = Core::Carry::Load(state, unitHandler.MaxUnits(), r, version);
	if (!ok) return false;
	hoverRebuild = true;   // MOV-015 v5: the tracked transports are found again on the next cargo frame
	// DS-000143: the engine does not save these two flags; the units are already loaded here (CregLoadSaveHandler LoadGame)
	for (const int32_t a : state.HiddenUnits()) {
		CUnit* u = CarryWorld::Unit(a);
		if (u != nullptr) u->noDraw = u->noSelect = true;
	}
	return true;
}

namespace CarryWorld {

CUnit* Unit(int32_t id) { return id < 0 ? nullptr : unitHandler.GetUnit(static_cast<unsigned>(id)); }

void Order(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options) {
	Command c(cmd, static_cast<unsigned char>(options));
	for (const float p : params) c.PushParam(p);
	u.commandAI->GiveCommand(c, -1, true, true);   // KT1 lint: allow direct-write,number-label the rule has no check mode; no player
}

bool SetMove(int32_t id, const char* key, float value) {
	CUnit* u = Unit(id);
	auto* mt = u != nullptr ? dynamic_cast<CHoverAirMoveType*>(u->moveType) : nullptr;
	return mt != nullptr && mt->SetMemberValue(spring::LiteHash(key, static_cast<unsigned>(std::char_traits<char>::length(key)), 0), &value);
}

void Param(CUnit& u, const char* name, float value, bool allied) {
	LuaRulesParams::Param& p = u.modParams[name];   // KT1 lint: allow direct-write the rule has no check mode
	if (allied) p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
	p.value.emplace<float>(value);
}

void SetHealth(CUnit& u, float value) { u.health = std::min(u.maxHealth, value); }   // KT1 lint: allow direct-write the rule has no check mode

int32_t FrontId(const CUnit& u, size_t i) {
	const CCommandQueue& q = u.commandAI->commandQue;
	return i < q.size() ? q.at(i).GetID() : 0;
}

} // namespace CarryWorld

// ORDER: 4760, after Economy (4620), whose consumer it is
KT1_REGISTER_SYSTEM(Carry, 4760, Carry)

} // namespace KT1
