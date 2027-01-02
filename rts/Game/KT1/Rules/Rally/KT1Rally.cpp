/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Rally (version 1; LUA-FREE S15). Factory rally orders, the factory exit, and a factory's guard on a factory.
//
// Replaces:   LuaRules/Gadgets/ord_rally.lua (REQ ORD-010 R7, ECO-012), fac_guard.lua (REQ FAC-002 R9, R10). The order buttons and the
//             HUD's messages too (RallyPass.cpp).
// Switch:     mod option kt1_rally (default off)
// Config:     gamedata/kt1/rally.lua; what it gives is saved
// Timer:      KT1::Rally
// Lua:        Spring.KT1.Rally (RallyLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended. The exit paths EXIT_ONE_OWNER turned off (Exit, the side step) and the log lines are left out.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <string>

#include "Game/KT1/Core/Rally/FactoryGuard.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Exp/ExpApi.h"
#include "Game/KT1/Rules/Rally/RallyApi.h"
#include "Game/KT1/Rules/Rally/RallyRule.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace RA = Core::Rally;

namespace {
constexpr const char* NAME = "Rally";
constexpr size_t GUARD_LOOK = 8;   // DESIGN (fac_guard.lua): orders looked at for the guard
constexpr size_t POINT = 3;        // DESIGN: a point order's parameters
}

Rally::Rally() : Rule({NAME, 1, true, "LuaRules/Gadgets/ord_rally.lua, fac_guard.lua", false, false, true, Core::Registry::Persist::Saved}) {}

Rally* Rally::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Rally*>(r) : nullptr;
}

void Rally::Save(Core::Registry::Writer& w) const {
	RA::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool Rally::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != RA::SAVE_VERSION && version != 1 && version != 2 && version != 3) return false;   // 1: before the driven exits; 2: before R8e; 3: before the launches
	Core::Registry::WalkIn a(r);
	if (version == 1) state.WalkV1(a);
	else if (version == 2) state.WalkV2(a);
	else if (version == 3) state.WalkV3(a);
	else a(state);
	return a.Ok();
}

bool Rally::Factory(const CUnit& u) { return u.unitDef->IsFactoryUnit(); }
bool Rally::Mobile(const CUnit& u) { return ExpApi::MobileFactory(u.unitDef->id); }

RA::Kind Rally::KindOf(int32_t cmd) {
	switch (cmd) {
		case CMD_MOVE: return RA::Kind::Move;
		case CMD_FIGHT: return RA::Kind::Fight;
		case CMD_PATROL: return RA::Kind::Patrol;
		case CMD_GUARD: return RA::Kind::Guard;
		default: return RA::Kind::Other;
	}
}

RA::RallyOrder Rally::CoreOf(const Kept& k) {
	RA::RallyOrder o;
	o.kind = KindOf(k.cmd);
	o.point = k.point;
	o.x = k.x; o.y = k.y; o.z = k.z;
	o.target = k.target;
	return o;
}

std::string Rally::CodeOf(const CUnit& u) {
	const auto it = u.unitDef->customParams.find("eco_code");
	return it != u.unitDef->customParams.end() ? it->second : std::string();
}

const std::vector<RA::ExitPoint>* Rally::Ramps(const CUnit& fac, const CUnit& leaving) const {
	if (leaving.unitDef->canfly) return nullptr;
	const auto it = configRamps.find(CodeOf(fac));
	return it != configRamps.end() ? &it->second : nullptr;
}

std::vector<RA::ExitPoint> Rally::ExitPoints(const CUnit& fac, const CUnit& leaving) const {
	if (const auto* ramps = Ramps(fac, leaving); ramps != nullptr) return *ramps;
	std::vector<RA::ExitPoint> out;
	const std::vector<RA::Point>* p = state.PointsOf(fac.unitDef->id);
	if (p != nullptr) for (const RA::Point& x : *p) out.push_back({x.side, x.fwd});
	return out;
}

// ------------------------------------------------------------------ the rally list
void Rally::Publish(int32_t id) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	const auto it = state.rally.find(id);
	const size_t n = it != state.rally.end() ? it->second.size() : 0;
	Doors::Param(*u, "rally_n", static_cast<float>(n), Doors::ALLIED);
	if (n == 0 && Mobile(*u)) ExpApi::RallyEmptied(id);
	for (size_t i = 0; i < n; ++i) {
		const Kept& o = it->second[i];
		const std::string at = "rally_" + std::to_string(i + 1);
		Doors::Param(*u, (at + "_cmd").c_str(), static_cast<float>(o.cmd), Doors::ALLIED);
		if (o.point) {
			Doors::Param(*u, (at + "_x").c_str(), o.x, Doors::ALLIED);
			Doors::Param(*u, (at + "_y").c_str(), o.y, Doors::ALLIED);
			Doors::Param(*u, (at + "_z").c_str(), o.z, Doors::ALLIED);
		}
		Doors::Param(*u, (at + "_t").c_str(), o.point ? 0.0f : static_cast<float>(o.target), Doors::ALLIED);
	}
}

void Rally::SetByScript(int32_t fac, int32_t cmd, const std::vector<float>& p, bool add) {
	const auto had = state.rally.find(fac);
	const bool before = !add || had == state.rally.end() || had->second.empty() || ScriptRally(fac);
	Set(fac, cmd, p, add);
	state.scriptRally[fac] = before;
}
void Rally::Set(int32_t fac, int32_t cmd, const std::vector<float>& p, bool add) {
	if (p.empty()) return;
	state.scriptRally.erase(fac);   // PlayerMessage calls Set directly. Script callers restore the flag after Set.
	std::vector<Kept>& list = state.rally[fac];
	if (!add) list.clear();
	if (static_cast<int32_t>(list.size()) < RA::RallyList::MaxOrders()) {
		Kept k;
		k.cmd = cmd;
		k.point = p.size() >= POINT;
		if (k.point) { k.x = p[0]; k.y = p[1]; k.z = p[2]; }   // DESIGN: the parameters' places
		else k.target = static_cast<int32_t>(p[0]);
		list.push_back(k);
	}
	Publish(fac);
}

void Rally::MovePoint(int32_t fac, int32_t i, float x, float y, float z) {
	const auto it = state.rally.find(fac);
	if (it != state.rally.end() && Core::Rally::MoveRallyPoint(it->second, i, x, y, z)) {
		state.scriptRally.erase(fac);   // the player edited it
		Publish(fac);
	}
}
void Rally::RemovePoint(int32_t fac, int32_t i) {
	const auto it = state.rally.find(fac);
	if (it == state.rally.end() || !Core::Rally::RemoveRallyOrder(it->second, i)) return;
	if (it->second.empty()) return Clear(fac);
	state.scriptRally.erase(fac);
	Publish(fac);
}

void Rally::Clear(int32_t fac) {
	state.rally.erase(fac);
	state.scriptRally.erase(fac);
	Publish(fac);
}

bool Rally::Allow(int32_t id, int32_t cmd, const std::vector<float>& p, bool shift, bool fromLua) {
	const CUnit* u = Doors::Unit(id);
	if (u == nullptr) return true;
	RA::AllowFacts f;
	f.factory = Factory(*u);
	f.kind = KindOf(cmd);
	f.numParams = static_cast<int32_t>(p.size());
	if (p.size() >= POINT) { f.px = p[0]; f.pz = p[2]; }   // DESIGN: x, z
	f.hasPosition = true;
	f.fx = u->pos.x; f.fz = u->pos.z;
	f.xsize = u->xsize; f.zsize = u->zsize;   // 03-031: rectangular docks rotate with their build facing
	const CUnit* target = p.size() == 1 ? Doors::Unit(static_cast<int32_t>(p[0])) : nullptr;
	f.targetValid = target != nullptr;
	f.targetFactory = target != nullptr && Factory(*target);
	f.fromLua = fromLua;
	if (RA::AllowRally(f) == RA::Allow::Pass) return true;
	const auto had = state.rally.find(id);
	const bool before = !shift || had == state.rally.end() || had->second.empty() || ScriptRally(id);
	Set(id, cmd, p, shift);
	state.scriptRally[id] = fromLua && before;              // FAC-002 v9 R8e: a rally wholly set by script
	return false;                                           // kept here; the engine would refuse it (a factory cannot move)
}

// PARITY: lua/ui/game/orders.lua:713-717, 1416-1431: the original selects the attached factory with a button and orders it as any factory: a
// click on the ground, or on a unit to guard. Ours is one unit with it, so the order is one of its own; the vehicle's queue stays as it is
bool Rally::AllowMobile(const CUnit& u, bool patrol, const std::vector<float>& p, bool shift) {
	const CUnit* target = p.size() == 1 ? Doors::Living(static_cast<int32_t>(p[0])) : nullptr;
	const RA::Kind kind = RA::MobileRally(patrol, static_cast<int32_t>(p.size()));
	if (kind == RA::Kind::Move || kind == RA::Kind::Patrol) Set(u.id, kind == RA::Kind::Patrol ? CMD_PATROL : CMD_MOVE, p, shift);
	else if (kind == RA::Kind::Guard && target != nullptr && target != &u && !Factory(*target) && teamHandler.AlliedTeams(u.team, target->team)) Set(u.id, CMD_GUARD, p, shift);
	return false;
}

void Rally::Destroyed(int32_t u) {
	state.rally.erase(u);
	state.leaving.erase(u);
	state.launches.erase(u);
	state.held.erase(u);
	state.assist.erase(u);
	state.driven.erase(u);
	state.scriptRally.erase(u);
	state.drivenRally.erase(u);
	state.TargetGone(u, [this](int32_t factory) { Publish(factory); });
}
void Rally::TargetUpgraded(const RA::State::TargetCarry& carry, int32_t old, int32_t made) {
	state.RestoreTargets(carry, old, made, [this](int32_t factory) { Publish(factory); });
}
bool Rally::ScriptRally(int32_t fac) const {
	const auto it = state.scriptRally.find(fac);
	return it != state.scriptRally.end() && it->second;
}
void Rally::Given(int32_t u) {
	state.assist.erase(u);
	state.leaving.erase(u);
	state.launches.erase(u);
	state.drivenRally.erase(u);
	if (state.rally.count(u) > 0) Clear(u);                 // a given factory starts without the old owner's rally
}

// ------------------------------------------------------------------ a factory's guard on a factory (FAC-002 v5)
int32_t Rally::Of(int32_t fac) const {
	const auto it = state.assist.find(fac);
	return it != state.assist.end() ? it->second.of : Doors::NO_UNIT;
}

int32_t RallyApi::AssistOf(int32_t factory) {
	const Rally* r = Rally::Find();
	return r != nullptr ? r->Of(factory) : Doors::NO_UNIT;
}

bool Rally::GuardAllow(int32_t id, int32_t cmd, const std::vector<float>& p, bool fromLua) {
	const CUnit* u = Doors::Unit(id);
	const CUnit* target = p.empty() ? nullptr : Doors::Unit(static_cast<int32_t>(p[0]));
	RA::GuardFacts f;
	f.guard = cmd == CMD_GUARD;
	f.orderedFactory = u != nullptr && Factory(*u);
	f.hasTarget = target != nullptr;
	f.targetFactory = target != nullptr && Factory(*target);
	f.targetSelf = target != nullptr && target->id == id;
	f.fromLua = fromLua;
	const RA::GuardAllow a = RA::AllowGuard(f);
	if (a == RA::GuardAllow::Assist) {
		if (!teamHandler.AlliedTeams(u->team, target->team) || !state.CanAssist(id, target->id)) return false;
		RA::Assist s;
		s.of = target->id;
		s.at = gs->GetLuaSimFrame();
		state.assist[id] = s;
	}
	return a != RA::GuardAllow::Refuse;
}

namespace {
int32_t Builds(const CUnit& u) {   // the build items in a factory's queue (REQ FAC-002 v10 R10: the queue shared out)
	int32_t n = 0;
	for (const Command& c : u.commandAI->commandQue) n += c.GetID() < 0 ? 1 : 0;
	return n;
}
// A repeating queue keeps its item. If the assistant's order is refused, restore it even without repeat.
void GiveItem(CUnit& assistant, CUnit& lead, int32_t def) {
	const int32_t before = Builds(assistant);
	Doors::Order(assistant, def, {});
	if (lead.commandAI->repeatOrders || Builds(assistant) <= before) Doors::Order(lead, def, {});
}
} // namespace

void Rally::AssistLook(int32_t id, int32_t f, std::vector<int32_t>& gone) {
	RA::Assist& s = state.assist.find(id)->second;
	CUnit* a = Doors::Living(id);
	CUnit* b = Doors::Living(s.of);
	RA::AssistFacts t;
	t.alive = a != nullptr && b != nullptr && teamHandler.AlliedTeams(a->team, b->team) && state.CanAssist(id, s.of);
	RA::SpareItems spare;
	if (t.alive) {
		const CCommandQueue& own = Doors::Queue(*a);
		for (size_t i = 0; i < std::min(own.size(), GUARD_LOOK); ++i) {
			const Command& c = own.at(i);
			t.ownGuard = t.ownGuard || (c.GetID() == CMD_GUARD && c.GetNumParams() > 0 && static_cast<int32_t>(c.GetParam(0)) == s.of);
		}
		// OR2c: the lead itself, else the first factory up its chain with an item to spare; b is that one from here on
		const auto spareOf = [&](int32_t lead) {
			CUnit* u = Doors::Living(lead);
			if (u == nullptr || u->beingBuilt || u->KT1HeldAboard() || Doors::Paused(*u) || !teamHandler.AlliedTeams(a->team, u->team)) return false;
			std::vector<int32_t> cmds;
			for (const Command& c : u->commandAI->commandQue) cmds.push_back(c.GetID());
			spare = RA::SpareOf(cmds, Doors::Building(*u) != Doors::NO_UNIT, u->commandAI->repeatOrders, state.assist.count(lead) > 0);
			return !spare.cmds.empty();
		};
		if (const int32_t source = state.AssistSource(id, s.of, spareOf); source >= 0) b = Doors::Living(source);
		t.targetQueue = Builds(*b);   // build items only: a removal turns the item into a STOP in place, the size stays (L15999)
		t.assistantBuilding = Doors::Building(*a) != Doors::NO_UNIT;
		for (const Command& c : a->commandAI->commandQue) t.assistantHasBuild = t.assistantHasBuild || c.GetID() < 0;
		t.targetBuilding = Doors::Building(*b) != Doors::NO_UNIT;
		const auto* cai = dynamic_cast<const CFactoryCAI*>(a->commandAI);
		if (cai != nullptr && !a->beingBuilt && !a->KT1HeldAboard() && !Doors::Paused(*a))
			t.firstWaiting = RA::FirstBuildable(spare.cmds, cai->buildOptions);
	}
	RA::AssistRecord r;
	r.of = s.of; r.at = s.at; r.waiting = s.waiting; r.n0 = s.n0; r.def = s.def; r.waitAt = s.waitAt;
	const RA::AssistAct act = RA::AssistStep(r, t, f, RA::StartFrames(state.values.assistStart, GAME_SPEED));
	s.waiting = r.waiting; s.n0 = r.n0; s.def = r.def; s.waitAt = r.waitAt;
	if (act == RA::AssistAct::Release) gone.push_back(id);
	else if (act == RA::AssistAct::AskRemove) {
		if (spare.copyRunning) {
			s.waiting = false;
			Doors::Order(*a, r.def, {});
			return;
		}
		const int32_t tag = RA::WaitingTag(b->commandAI->commandQue, t.targetBuilding, r.def);
		// CTRL selects the factory production queue. Native removal is synchronous:
		// do not mistake an unrelated completion after a refusal for a hand-off.
		s.waiting = false;
		if (tag == 0) return;
		Doors::Order(*b, CMD_REMOVE, {static_cast<float>(tag)}, CONTROL_KEY);
		const bool taken = Builds(*b) < s.n0;
		// DS-000037, PARITY:faf-re CUnitGuardTask (MoveCommandToBackOfQueue): a repeating leader keeps the item, at the back.
		// GiveItem orders it there, once (OR2c: ordered here as well, the lead's queue grew by one at every hand-off)
		if (taken) GiveItem(*a, *b, r.def);
	}
	else if (act == RA::AssistAct::GiveAssistant) {
		GiveItem(*a, *b, r.def);
	}
	if (act != RA::AssistAct::None && act != RA::AssistAct::Release) {   // FAC-002 K: each assist step, for the hand-off's trace
		LOG("[FACG] f=%d act=%d A=%d B=%d def=%d n0=%d Bq=%d Bbuilding=%d Aq=%d Abuilding=%d waiting=%d", f, static_cast<int>(act), id, s.of, r.def,
		    s.n0, Builds(*b), Doors::Building(*b) != Doors::NO_UNIT ? 1 : 0,
		    static_cast<int>(a->commandAI->commandQue.size()), Doors::Building(*a) != Doors::NO_UNIT ? 1 : 0, s.waiting ? 1 : 0);
	}
}

void Rally::AssistFrame(int32_t f) {
	if (f % RA::LookFrames() != 0 || state.assist.empty()) return;
	std::vector<int32_t> keys, gone;
	for (const auto& [a, s] : state.assist) keys.push_back(a);
	for (const int32_t a : keys) if (state.assist.count(a) > 0) AssistLook(a, f, gone);
	for (const int32_t a : gone) state.assist.erase(a);
}

// ORDER: 4790, no phase (its passes run at their layers)
KT1_REGISTER_SYSTEM(Rally, 4790, Rally)

} // namespace KT1
