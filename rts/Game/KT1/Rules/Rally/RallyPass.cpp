/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Rally: its values, its places (the passes "Factory rally" and "Factory guard"), a new factory's buttons and the HUD's messages.
#pragma GCC optimize("fp-contract=off")

#include <cstdio>
#include <cstdlib>
#include <tuple>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Host/PlacedAsk.h"
#include "Game/KT1/Rules/Common/Buttons.h"
#include "Game/KT1/Rules/Rally/RallyRule.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

using RallyKind = Core::Rally::Kind;

constexpr const char* RALLY = "Factory rally";
constexpr const char* GUARD = "Factory guard";
constexpr int RALLY_LAYER = -200, GUARD_LAYER = 5;   // DESIGN: the gadgets' layers
constexpr int FROM_LUA = 9;                          // DESIGN: AllowCommand's argument after the unit (..., tag, player, fromSynced, fromLua)
constexpr int FACTORY = 3;                           // DESIGN: UnitFromFactory's and UnitCreated's (the builder) argument after the unit
constexpr int USER_ORDERS = 5;                       // DESIGN: UnitFromFactory's final argument
constexpr float EXIT = 4;                            // DESIGN default (ord_rally.lua), map units; parity: fac_gap_values.lua
constexpr float ASSIST_S = 0.5f;                     // DESIGN default (fac_guard.lua), seconds
const std::string SET = "rally_set:", CLEAR = "rally_clear:", MOVE = "rally_move:", DEL = "rally_del:";

// PARITY: 01-095. After a handover the factory keeps its team. Use the same current
// controller set as ordinary orders, including the ally now commanding the abandoned army.
const CUnit* ControlledUnit(int unit, int player) {
	const CUnit* u = Doors::Living(unit);
	const CPlayer* p = playerHandler.IsValidPlayer(player) ? playerHandler.Player(player) : nullptr;
	return u != nullptr && p != nullptr && p->active && p->CanControlTeam(u->team) ? u : nullptr;
}

} // namespace

void Rally::LoadConfig(const LuaTable& t) {
	config.moveOffDelay = t.GetFloat("move_off_delay", 0);
	config.exitSide = t.GetFloat("exit_side", EXIT);
	config.exitFwd = t.GetFloat("exit_fwd", EXIT);
	config.assistStart = t.GetFloat("assist_start_s", ASSIST_S);
	const LuaTable p = t.SubTable("points");
	for (int i = 1; i <= p.GetLength(); ++i) {
		const LuaTable one = p.SubTable(i);
		const std::string code = one.GetString("code", "");
		configPoints[code].push_back({one.GetFloat("side", 0), one.GetFloat("fwd", 0)});
		configSpins[code].push_back(one.GetFloat("spin", 0));
	}
	const LuaTable ramps = t.SubTable("ramps");
	for (int i = 1; i <= ramps.GetLength(); ++i) {
		const LuaTable one = ramps.SubTable(i);
		const std::string code = one.GetString("code", "");
		configRamps[code].push_back({one.GetFloat("side", 0), one.GetFloat("fwd", 0)});
		configRampSpins[code].push_back(one.GetFloat("spin", 0));
	}
	const LuaTable own = t.SubTable("product_spins");
	for (int i = 1; i <= own.GetLength(); ++i) {
		const LuaTable one = own.SubTable(i);
		productSpins[one.GetString("code", "")] = one.GetFloat("spin", 0);
	}
}

void Rally::Start() {
	CTimeProfiler::RegisterTimer("KT1::Rally");
	state.values = config;
	for (unsigned id = 1; id <= unitDefHandler->NumUnitDefs(); ++id) {
		const UnitDef* def = unitDefHandler->GetUnitDefByID(static_cast<int>(id));
		if (def == nullptr || !def->IsFactoryUnit()) continue;
		const auto& cp = def->customParams;
		if (const auto x = cp.find("eco_side_x"); x != cp.end()) {
			const auto z = cp.find("eco_side_z");
			const float side = std::strtof(x->second.c_str(), nullptr), fwd = z != cp.end() ? std::strtof(z->second.c_str(), nullptr) : 0.0f;
			state.points[static_cast<int>(id)] = {{side, fwd}, {-side, fwd}};
		} else if (const auto code = cp.find("eco_code"); code != cp.end()) {
			if (const auto p = configPoints.find(code->second); p != configPoints.end()) state.points[static_cast<int>(id)] = p->second;
		}
	}
}

void Rally::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({RALLY, RALLY_LAYER, {"GameFrame", "AllowCommand", "UnitCreated", "UnitFromFactory", "UnitDestroyed", "UnitGiven"}});
	out.push_back({GUARD, GUARD_LAYER, {"GameFrame", "AllowCommand", "UnitCreated", "UnitDestroyed"}});
}

void Rally::RunPass(const std::string& name, int frame) {
	const ScopedTimer timer(hashString("KT1::Rally"));
	if (name == RALLY) Frame(frame);
	else AssistFrame(frame);
}

// the buttons the engine does not offer to a unit that cannot move
void Rally::Created(CUnit& u, bool guardOnly) {
	if (!guardOnly && !Factory(u) && Mobile(u) && Buttons::Find(u, Core::Orders::CUSTOM_FACTORY_RALLY) < 0) {
		SCommandDescription d = Buttons::Make(Core::Orders::CUSTOM_FACTORY_RALLY, CMDTYPE_ICON_UNIT_OR_MAP, "Rally point", "factory_rally");
		d.mouseicon = "Move";
		Buttons::Add(u, std::move(d));
		SCommandDescription patrol = Buttons::Make(Core::Orders::CUSTOM_FACTORY_PATROL, CMDTYPE_ICON_MAP, "Rally patrol", "factory_patrol");
		patrol.mouseicon = "Patrol";
		Buttons::Add(u, std::move(patrol));
	}
	if (!Factory(u)) return;
	if (!guardOnly) {
		if (CFactory* f = dynamic_cast<CFactory*>(&u)) f->boPerform = false;   // PTH-002 v6 R3
		for (const auto& [id, name, action] : {std::tuple{CMD_MOVE, "Move", "move"}, std::tuple{CMD_PATROL, "Patrol", "patrol"}}) {
			if (Buttons::Find(u, id) >= 0) continue;
			SCommandDescription d = Buttons::Make(id, CMDTYPE_ICON_MAP, name, action);
			d.mouseicon = name;
			Buttons::Add(u, std::move(d));
		}
	}
	if (Buttons::Find(u, CMD_GUARD) >= 0) return;
	SCommandDescription d = Buttons::Make(CMD_GUARD, CMDTYPE_ICON_UNIT, "Guard", "guard");
	if (guardOnly) d.tooltip = "Order a factory to build from another factory's queue";
	else d.mouseicon = "Guard";
	Buttons::Add(u, std::move(d));
}

OrderAnswer Rally::PassAllow(const std::string& name, const OrderAsk& ask) {
	const int32_t id = ask.Id();
	if (name == GUARD) return id == CMD_GUARD ? OrderSays(GuardAllow(ask.unit, id, ask.params, ask.fromLua)) : OrderAnswer::Nothing;
	if (id == Core::Orders::CUSTOM_FACTORY_PATROL || id == Core::Orders::CUSTOM_FACTORY_RALLY) return OrderAnswer::Ask;
	if (!ask.fromLua && !ask.Internal()) {
		if (id == CMD_STOP && !ask.Shift()) return OrderAnswer::Ask;
		if (id != CMD_STOP && ask.order.IsMoveCommand()) state.leaving.erase(ask.unit);
	}
	const CUnit* u = KindOf(id) == RallyKind::Other ? nullptr : Doors::Unit(ask.unit);
	return u == nullptr || !Factory(*u) ? OrderAnswer::Nothing : OrderAnswer::Ask;
}

bool Rally::PassGone(const std::string& name, const UnitGone& gone) {
	if (name == RALLY) Destroyed(gone.unit);
	return true;
}

int Rally::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	const int unit = luaL_checkint(L, first);
	if (callin == "AllowCommand") {
		const Command c = PlacedAsk::ReadCommand(L, first);
		CUnit* u = Doors::Unit(unit);
		const RallyKind kind = KindOf(c.GetID());
		const bool patrol = c.GetID() == Core::Orders::CUSTOM_FACTORY_PATROL;
		if (name == RALLY && (patrol || c.GetID() == Core::Orders::CUSTOM_FACTORY_RALLY)) {
			std::vector<float> at;
			for (unsigned i = 0; i < c.GetNumParams(); ++i) at.push_back(c.GetParam(i));
			lua_pushboolean(L, u != nullptr && Mobile(*u) && AllowMobile(*u, patrol, at, (c.GetOpts() & SHIFT_KEY) != 0));
			return 1;
		}
		// A new player destination supersedes the air/ship exit watch, even when
		// the replacement is the same command id as the original rally.
		const bool fromLua = lua_toboolean(L, first + FROM_LUA) != 0;
		if (name == RALLY && !fromLua && !c.IsInternalOrder()) {
			if (c.GetID() == CMD_STOP && (c.GetOpts() & SHIFT_KEY) == 0) {
				if (state.StopExit(unit) && u != nullptr && u->UsingScriptMoveType()) {
					u->DisableScriptMoveType();
					u->moveType->StopMoving(false, true, true);
					u->SetVelocityAndSpeed(ZeroVector);
				}
			} else if (c.IsMoveCommand()) state.leaving.erase(unit);
		}
		if (name == RALLY ? (u == nullptr || !Factory(*u) || kind == RallyKind::Other) : c.GetID() != CMD_GUARD) return 0;
		std::vector<float> params;
		for (unsigned i = 0; i < c.GetNumParams(); ++i) params.push_back(c.GetParam(i));
		lua_pushboolean(L, name == RALLY ? Allow(unit, c.GetID(), params, (c.GetOpts() & SHIFT_KEY) != 0, fromLua) : GuardAllow(unit, c.GetID(), params, fromLua));
		return 1;
	}
	if (callin == "UnitCreated") {
		CUnit* u = Doors::Unit(unit);
		if (u != nullptr) Created(*u, name == GUARD);
		CUnit* fac = name == RALLY && lua_isnumber(L, first + FACTORY) ? Doors::Unit(lua_toint(L, first + FACTORY)) : nullptr;
		if (u != nullptr && u->beingBuilt && fac != nullptr && Factory(*fac)) Spin(*u, *fac);
	} else if (callin == "UnitFromFactory") {
		// Factory.cpp records this before adding any launch steps. Preserve a
		// preassigned task, including a nearby move indistinguishable by distance.
		if (!lua_toboolean(L, first + USER_ORDERS)) FromFactory(unit, luaL_checkint(L, first + FACTORY));
	} else if (callin == "UnitDestroyed") {
		if (name == RALLY) Destroyed(unit);
	} else if (callin == "UnitGiven") {
		Given(unit);
	}
	return 0;
}

// PARITY:faf-re CWldSession.cpp:9111-9144 (OR UI5a): a rally set outside the playable rectangle is not sent; the old one stays
static bool InPlay(float x, float z) {
	const auto& rect = Core::TerrainTypes::PathBounds();
	return !rect.bounded || rect.Contains(x, z);
}

bool Rally::PlayerMessage(const std::string& msg, int player) {
	// audit-waypoint-editing W2, W3: rally_move:<fac>:<place from 1>:<x>:<y>:<z>, rally_del:<fac>:<place from 1>
	const bool move = msg.compare(0, MOVE.size(), MOVE) == 0;
	if (move || msg.compare(0, DEL.size(), DEL) == 0) {
		const std::string body = msg.substr(move ? MOVE.size() : DEL.size());
		if (body.empty() || body.find_first_not_of("0123456789.:-") != std::string::npos) return true;
		int fac = 0, at = 0, used = 0;
		float x = 0, y = 0, z = 0;
		const bool ok = move
			? std::sscanf(body.c_str(), "%9d:%9d:%f:%f:%f%n", &fac, &at, &x, &y, &z, &used) == 5 && used == static_cast<int>(body.size())   // DESIGN: the message's numbers
			: std::sscanf(body.c_str(), "%9d:%9d%n", &fac, &at, &used) == 2 && used == static_cast<int>(body.size());
		const CUnit* u = ok ? ControlledUnit(fac, player) : nullptr;
		if (u == nullptr || !HasRally(*u)) return true;
		if (move && !InPlay(x, z)) return true;
		if (move) MovePoint(fac, at - 1, x, y, z);
		else RemovePoint(fac, at - 1);
		return true;
	}
	const bool set = msg.compare(0, SET.size(), SET) == 0;
	if (!set && msg.compare(0, CLEAR.size(), CLEAR) != 0) return false;
	const std::string body = msg.substr(set ? SET.size() : CLEAR.size());
	if (body.empty() || body.find_first_not_of("0123456789.:-") != std::string::npos) return true;
	int fac = 0, cmd = 0, add = 0, used = 0;
	if (!set) {
		if (std::sscanf(body.c_str(), "%9d%n", &fac, &used) == 1 && used == static_cast<int>(body.size()) && ControlledUnit(fac, player) != nullptr) Clear(fac);
		return true;
	}
	float x = 0, y = 0, z = 0;
	constexpr int FIELDS = 6;   // DESIGN: the message's numbers
	if (std::sscanf(body.c_str(), "%9d:%9d:%f:%f:%f:%1d%n", &fac, &cmd, &x, &y, &z, &add, &used) != FIELDS || used != static_cast<int>(body.size())) return true;
	const CUnit* u = ControlledUnit(fac, player);
	if (u != nullptr && InPlay(x, z) && HasRally(*u) && cmd != CMD_GUARD && Core::Rally::RallyTakes(Mobile(*u), KindOf(cmd))) Set(fac, cmd, {x, y, z}, add == 1);
	return true;
}

} // namespace KT1
