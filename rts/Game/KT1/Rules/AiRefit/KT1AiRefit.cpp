/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: AiRefit (version 1). The computer opponent's aircraft go to a pad of their army when low on fuel or health (REQ SPC-012 v8 R8b).
//
// Replaces:   LuaRules/Gadgets/ai_refit.lua: its pass stands in that gadget's place
// Switch:     mod option kt1_airefit (default on)
// Config:     gamedata/kt1/airefit.lua; the aircraft and pads from the unit defs; saved
// Timer:      KT1::AiRefit
// Lua:        none
// Synced:     yes; saved (Persist::Saved)
//
// An aircraft of an AI army's air attack or scouting group whose fuel or health fraction is below its limit is sent to the nearest pad of its
// own army in reach that has room for it. When every aircraft refitting there has both at the done fraction, all are released together. While
// it refits, orders other gadgets and rules give it are refused.
//
// Differences from the Lua: aircraft and pads in ascending id (the Lua: its tables' order); one does not read another's result.
// KT1 lint: allow direct-write the gadget's writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <string>
#include <vector>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/AiRefit/AiRefitState.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/AI/AiApi.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Lua/LuaParser.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace AR = Core::AiRefit;
constexpr const char* NAME = "AiRefit";
constexpr const char* PASS = "AI refit";
constexpr int32_t CMD_DOCK = 39500;    // DESIGN: the game's order id
constexpr int FROM_SYNCED = 8;         // DESIGN: AllowCommand's argument

float Sq(float v) { return math::pow(v, 2.0f); }   // DESIGN: Lua's ^ 2
bool Refits(const std::string& code) {   // a fighter, bomber, gunship, fighter bomber, torpedo plane or scout: "T<digit>-AIR-<kind>..."
	constexpr size_t KIND = 7;         // DESIGN: the length of "T1-AIR-"
	if (code.size() < KIND || code[0] != 'T' || code[1] < '0' || code[1] > '9' || code.compare(2, KIND - 2, "-AIR-") != 0) return false;   // DESIGN: the code's letters
	for (const char* kind : {"FIGHT", "BOMB", "HBOMB", "GUN", "FB", "TORP", "SCOUT"})
		if (code.compare(KIND, std::char_traits<char>::length(kind), kind) == 0) return true;
	return false;
}

class AiRefit : public Rule {
public:
	AiRefit() : Rule({NAME, 1, true, "LuaRules/Gadgets/ai_refit.lua", false, false, true, Core::Registry::Persist::Saved}) {}
	void LoadConfig(const LuaTable& t) override {
		state.values = {t.GetFloat("fuel_fraction", 0), t.GetFloat("health_fraction", 0), t.GetFloat("done_fraction", 0), t.GetFloat("radius", 0),
			Core::Rate::Every(t.GetFloat("check_interval_s", 1))};
	}
	void Start() override {
		CTimeProfiler::RegisterTimer("KT1::AiRefit");
		for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec())
			if (ud.id > 0 && Refits(DefParams::Text(ud, "eco_code"))) state.kinds[ud.id] = DefParams::Num(ud, "spc_fuel_capacity").value_or(0.0f);
	}
	uint32_t SaveVersion() const override { return AR::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		AR::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		if (version != AR::SAVE_VERSION) return false;
		Core::Registry::WalkIn a(r);
		a(state);
		return a.Ok();
	}
	void LuaPasses(std::vector<LuaPass>& out) const override { out.push_back({PASS, 5, {"GameFrame", "AllowCommand", "UnitDestroyed"}, {}, {}}); }   // DESIGN: the gadget layer
	void RunPass(const std::string&, int frame) override {
		ScopedTimer t(hashString("KT1::AiRefit"));
		Carry* carry = Carry::Find();
		if (frame % state.values.every != 0 || carry == nullptr) return;
		for (const int32_t team : AiApi::Teams()) Send(*carry, team);
		Release(*carry);
	}
	OrderAnswer PassAllow(const std::string&, const OrderAsk& ask) override {
		return state.refitting.count(ask.unit) != 0 && ask.fromSynced && ask.Id() != CMD_DOCK && ask.Id() != CMD_STOP ? OrderAnswer::No : OrderAnswer::Nothing;
	}
	bool PassGone(const std::string& name, const UnitGone& gone) override {
		state.refitting.erase(gone.unit);
		return true;
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		const int32_t unit = lua_toint(L, first);
		if (callin == "UnitDestroyed") state.refitting.erase(unit);
		if (callin != "AllowCommand") return 0;
		const int32_t cmd = lua_toint(L, first + 3);   // DESIGN: the call-in's arguments
		return PassDoors::Yes(L, !(state.refitting.count(unit) != 0 && lua_toboolean(L, first + FROM_SYNCED) && cmd != CMD_DOCK && cmd != CMD_STOP));
	}

private:
	void Fractions(const CUnit& u, float& fuel, float& health) const {
		const auto it = state.kinds.find(u.unitDef->id);
		const float capacity = it != state.kinds.end() ? it->second : 0.0f;
		float level = 0;
		fuel = capacity > 0 && FuelApi::Get(u.id, level) ? level / capacity : 1.0f;
		health = u.maxHealth > 0 ? u.health / u.maxHealth : 1.0f;
	}
	int32_t Nearest(const Carry& carry, const CUnit& u, int32_t team) const {
		int32_t best = Doors::NO_UNIT;
		float bestD = 0;
		for (const int32_t id : Doors::TeamUnits(team)) {
			const CUnit* p = Doors::Unit(id);
			if (p == nullptr || !DefParams::Has(*p->unitDef, "spc_dock_slots") || p->beingBuilt || !carry.Fits(id, u.id)) continue;
			const float d = math::sqrt(Sq(p->pos.x - u.pos.x) + Sq(p->pos.z - u.pos.z));
			if (d > state.values.radius || (best != Doors::NO_UNIT && d >= bestD)) continue;
			best = id;
			bestD = d;
		}
		return best;
	}
	void Send(const Carry& carry, int32_t team) {
		for (const int32_t id : Doors::TeamUnits(team)) {
			CUnit* u = Doors::Unit(id);
			if (u == nullptr || u->beingBuilt || carry.state.padOf.contains(id) || state.kinds.count(u->unitDef->id) == 0 || state.refitting.count(id) != 0) continue;
			float fuel = 1, health = 1;
			Fractions(*u, fuel, health);
			if (!(fuel < state.values.fuel || health < state.values.health)) continue;
			const int32_t pad = Nearest(carry, *u, team);
			if (pad == Doors::NO_UNIT) continue;
			// Insert before locking orders so the AI's own command filter accepts
			// the dock and the existing route stays queued for departure.
			Doors::Order(*u, CMD_INSERT, {0, static_cast<float>(CMD_DOCK), 0, static_cast<float>(pad)}, ALT_KEY);
			if (carry.ActiveDock(pad, id)) state.refitting[id] = pad;
		}
	}
	void Release(Carry& carry) {       // a pad's refitting aircraft together, once all of them are at the done fraction
		std::erase_if(state.refitting, [&](const auto& e) {
			const CUnit* aircraft = Doors::Unit(e.first);
			const CUnit* pad = Doors::Unit(e.second);
			return !aircraft || !pad || aircraft->team != pad->team || !carry.ActiveDock(e.second, e.first);
		});
		for (const auto& [pad, list] : state.Docked(carry.state.padOf)) {
			const bool all = std::all_of(list.begin(), list.end(), [&](int32_t id) {
				float fuel = 1, health = 1;
				Fractions(*Doors::Unit(id), fuel, health);
				return !(fuel < state.values.done) && !(health < state.values.done);
			});
			if (!all) continue;
			for (const int32_t id : list) {
				state.refitting.erase(id);
				carry.Leave(id);
				carry.FinishDock(pad, id);
			}
		}
	}

	AR::State state;
};

} // namespace

// ORDER: 4830, no phase: its pass
KT1_REGISTER_SYSTEM(AiRefit, 4832, AiRefit)

} // namespace KT1
