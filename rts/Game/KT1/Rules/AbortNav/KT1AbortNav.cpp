/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: AbortNav (version 1; TASK 03-090). Abort navigation: the player's request and the
// automatic transport drop, both through CMobileCAI::AbortMove (the engine hook).
//
// Replaces:   lua/sim/commands/abort-navigation.lua and the AbortNavigation sim callback (SupCom Lua).
// Switch:     mod option kt1_abortnav (default off)
// Config:     none; the values are AbortNavState.h's, the per-def data comes from the unit defs
// Timer:      KT1::AbortNav
// Lua:        Spring.KT1.AbortNav (AbortNavLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: no chat prints (the contract is the kt1_abortnav message); the guard is
// per player, keyed by the sending player.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "Game/KT1/Core/AbortNav/AbortNavState.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/AbortNav/AbortNavRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/Sides.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/CommandAI/MobileCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace AN = Core::AbortNav;

namespace {
constexpr const char* NAME = "AbortNav";
constexpr float GUARD_S = 0.52f;   // DESIGN (§2): the per-player guard, seconds (was 5 ticks at 10 Hz)
const std::string PREFIX = "kt1_abortnav ";   // DESIGN: the message's text

float Dist2D(const float3& a, const float3& b) {
	const float dx = a.x - b.x, dz = a.z - b.z;
	return math::sqrt(dx * dx + dz * dz);
}
} // namespace

AbortNav::AbortNav() : Rule({NAME, 1, true, "lua/sim/commands/abort-navigation.lua, lua/sim/units/AirTransportUnit.lua", false, false, false, Core::Registry::Persist::Saved}) {}

AbortNav* AbortNav::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<AbortNav*>(r) : nullptr;
}

void AbortNav::Start() {
	CTimeProfiler::RegisterTimer("KT1::AbortNav");
	state.values.guardSteps = Core::Rate::Every(GUARD_S);
	state.values.stillSpeed = Core::Rate::Speed30(AN::Values{}.stillSpeed);
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0) continue;
		AN::Def d;
		d.builder = ud.IsBuilderUnit();
		d.command = DefParams::Is(ud, "command_unit", "1");
		d.buildDistance = ud.buildDistance;
		d.sideX = ud.xsize * SQUARE_SIZE;
		d.sideZ = ud.zsize * SQUARE_SIZE;
		const auto hover = DefParams::Num(ud, "supcom_hover_height");
		const auto load = DefParams::Num(ud, "supcom_air_load_height");   // a transport's hover height (03-090)
		d.hover = AN::PickHover(hover ? &*hover : nullptr, load ? &*load : nullptr, d.hover);
		state.defs[ud.id] = d;
	}
}

void AbortNav::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({"Abort navigation", 1, {"GameFrame"}});
}

void AbortNav::RunPass(const std::string&, int frame) {
	const ScopedTimer t(hashString("KT1::AbortNav"));
	Frame(frame);
}

void AbortNav::Save(Core::Registry::Writer& w) const {
	AN::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool AbortNav::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != AN::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	return a.Ok();
}

// the ENGINEER+COMMAND units among `ids`, verified against the sender's team (SecureUnits);
// a synced Lua caller without a player (player < 0) is trusted and asks for no ownership check
int32_t AbortNav::Abort(const std::vector<int32_t>& ids, int32_t player) {
	int32_t team = Doors::NO_UNIT;
	if (player >= 0) {
		if (!playerHandler.IsValidPlayer(player)) return 0;
		const CPlayer* p = playerHandler.Player(player);
		if (p == nullptr || p->spectator) return 0;
		team = p->team;
	}

	std::vector<AN::Fact> facts;
	facts.reserve(ids.size());
	for (const int32_t id : ids) {
		const CUnit* u = Doors::Living(id);   // dead or missing: skipped by EligibleUnits
		AN::Fact f;
		f.id = id;
		f.def = u != nullptr ? u->unitDef->id : 0;
		f.alive = u != nullptr && (team == Doors::NO_UNIT || u->team == team);
		f.navigator = f.alive && !u->beingBuilt && u->GetTransporter() == nullptr && !u->unitDef->IsImmobileUnit() && u->moveType != nullptr
			&& dynamic_cast<const CMobileCAI*>(u->commandAI) != nullptr;
		facts.push_back(f);
	}
	const std::vector<int32_t> units = AN::EligibleUnits(state, facts);
	if (units.empty()) return 0;   // nothing eligible: refused, no stamp

	const int32_t now = Doors::Now().frame;
	if (!AN::GuardOk(state, player, now)) return 0;   // anti-automation: refused inside the guard
	AN::Stamp(state, player, now);

	std::vector<int32_t> aborted;
	for (const int32_t id : units) {
		CUnit* u = Doors::Living(id);
		if (u == nullptr) continue;
		if (CMobileCAI* m = dynamic_cast<CMobileCAI*>(u->commandAI)) {
			m->AbortMove();
			aborted.push_back(id);
		}
	}
	std::sort(aborted.begin(), aborted.end());
	if (!aborted.empty()) Refocus(aborted);
	return static_cast<int32_t>(aborted.size());
}

// an aborted unit's engineer guards get their orders cleared and a fresh guard on it
void AbortNav::Refocus(const std::vector<int32_t>& sorted) {
	for (const int32_t gid : Doors::AllUnits()) {
		CUnit* g = Doors::Living(gid);
		if (g == nullptr || g->beingBuilt || g->GetTransporter() != nullptr || g->unitDef->IsFactoryUnit()) continue;
		const auto def = state.defs.find(g->unitDef->id);
		if (def == state.defs.end() || !def->second.builder) continue;
		const int32_t unit = AN::RefocusTarget(Doors::Queue(*g), sorted, CMD_GUARD, CMD_MOVE);
		if (unit < 0 || unit == gid) continue;
		const CUnit* target = Doors::Living(unit);
		if (target == nullptr || !Sides::Same(target->allyteam, g->allyteam)) continue;
		Doors::Order(*g, CMD_STOP, {}, INTERNAL_ORDER);
		Doors::Order(*g, CMD_GUARD, {static_cast<float>(unit)}, 0);
	}
}

bool AbortNav::PlayerMessage(const std::string& msg, int player) {
	if (msg.compare(0, PREFIX.size(), PREFIX) != 0) return false;
	const std::string body = msg.substr(PREFIX.size());
	std::vector<int32_t> ids;
	size_t at = 0;
	while (at < body.size()) {   // DESIGN: the message's ids, comma by comma
		const size_t comma = body.find(',', at);
		const std::string one = body.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
		if (one.empty() || one.size() > 9 || one.find_first_not_of("0123456789") != std::string::npos) return true;   // malformed: handled, nothing done (the 9-digit cap keeps atoi in range)
		ids.push_back(std::atoi(one.c_str()));
		if (comma == std::string::npos) break;
		at = comma + 1;
	}
	Abort(ids, player);
	return true;
}

// the automatic transport path: a stopped unloading transport close to its order point and
// its navigator goal drops its cargo where it stands (CMobileCAI consumes the flag there)
void AbortNav::Frame(int32_t) {
	for (const int32_t id : Doors::AllUnits()) {
		CUnit* u = Doors::Living(id);
		if (u == nullptr || u->transportedUnits.empty() || u->moveType == nullptr) continue;
		const CCommandQueue& q = Doors::Queue(*u);
		if (q.empty()) continue;
		const Command& front = q.front();
		if ((front.GetID() != CMD_UNLOAD_UNITS && front.GetID() != CMD_UNLOAD_UNIT) || front.GetNumParams() < 3) continue;

		float hover = AN::Def().hover;   // DESIGN (§2): the fallback when the def is unknown
		if (const auto it = state.defs.find(u->unitDef->id); it != state.defs.end()) hover = it->second.hover;

		const float3& goal = u->moveType->goalPos;
		if (!AN::TransportMayDrop(state.values, u->speed.Length2D(), Dist2D(u->pos, front.GetPos(0)), Dist2D(u->pos, goal),
		                          u->pos.y - goal.y, hover))
			continue;
		if (CMobileCAI* m = dynamic_cast<CMobileCAI*>(u->commandAI)) m->AbortMove(true);
	}
}

// ORDER: 2500, the first free order in the 2000s (the entry pass's neighbourhood; no family)
KT1_REGISTER_SYSTEM(AbortNav, 2500, AbortNav)

} // namespace KT1
