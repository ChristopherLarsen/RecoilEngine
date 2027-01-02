/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Abilities (version 1; LUA-FREE S15). Sacrifice, engineering stations, drones and their carriers, command unit upgrades.
//
// Replaces:   LuaRules/Gadgets/spc_abilities.lua (REQ SPC-005, SPC-007, SPC-008, SPC-016) and unit_cmd_upgrades.lua (REQ CMD-007, CMD-008).
//             While it is on those gadgets hand their call-ins over at their own places and do what the notes say (Doors::Note).
// Switch:     mod option kt1_abilities (default off); needs kt1_economy on
// Config:     gamedata/kt1/abilities.lua: the values; per-def data from the unit defs (AbilitiesDefs.cpp); both are saved.
// Timer:      KT1::Abilities
// Lua:        Spring.KT1.Abilities (AbilitiesLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: the effects of an upgrade that the gadget applies (weapons, build speed, extra income) come right after the
// settle that completed it, not inside it; the "task" progress log lines and the drone_lost line are not written.
#pragma GCC optimize("fp-contract=off")

#include <cstdlib>

#include "Game/KT1/Core/Abilities/PodPay.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/Buffs/BuffApply.h"
#include "Lua/LuaParser.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace AB = Core::Abilities;

namespace { constexpr const char* NAME = "Abilities"; }

Abilities::Abilities()
	: Rule({NAME, 1, true, "LuaRules/Gadgets/spc_abilities.lua, unit_cmd_upgrades.lua", false, false, true, Core::Registry::Persist::Saved}) {}

Abilities* Abilities::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Abilities*>(r) : nullptr;
}

void Abilities::Start() {
	CTimeProfiler::RegisterTimer("KT1::Abilities");
	Rules::Buffs::Reset();   // a new match can reuse both unit and definition IDs
	const Rule* eco = Registry::Get().Find("Economy");
	if (eco == nullptr || eco->SwitchMode() != Mode::On) {
		LOG_L(L_FATAL, "[KT1] kt1_abilities needs kt1_economy on");
		std::abort();
	}
	BuildDefs();
	consumer = Economy::AddConsumer(NAME, this, &Abilities::Granted);
	// OR4c: a player's click only: a script's order passes, as the original's scripts append theirs or clear the queue themselves
	AllowChain::AddCommand(NAME, 0, [this](const CUnit* u, const ::Command& c, int player, bool, bool fromLua, Faked faked) {
		// V19, with a side effect: a docked drone leaves its dock before it takes an order, its station's own too, so it goes at once
		if (!faked.first && AB::LeavesDock(c.GetID())) Undock(u->id);
		if (player < 0 || fromLua) return true;
		const auto it = state.units.find(u->id);
		return it == state.units.end() || !AB::UpgradeHolds(it->second.task, c.GetID(), (c.GetOpts() & SHIFT_KEY) != 0);
	});
}

void Abilities::Save(Core::Registry::Writer& w) const {
	AB::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool Abilities::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version < AB::MIN_SAVE_VERSION || version > AB::SAVE_VERSION) return false;
	const std::vector<std::string> names = state.names;   // this game's, from the config
	Core::Registry::WalkIn a(r, version);
	a(state);
	if (a.Ok() && state.names != names) {   // the saved order ids and slots count by these names
		LOG_L(L_ERROR, "[KT1] Abilities: the save is of a game with other upgrades, it cannot be continued");
		return false;
	}
	return a.Ok();
}

void Abilities::Request(const AB::Ask& ask, int32_t team, float mass, float energy) {
	const int32_t tag = state.nextAsk++;
	state.asks[tag] = ask;
	Economy::Request(Doors::Now(), team, {mass, energy}, consumer, Core::Economy::NO_UNIT, static_cast<uint32_t>(tag));
}

void Abilities::Granted(void* self, const SimContext&, int, uint32_t tag, float share) {
	Abilities& r = *static_cast<Abilities*>(self);
	const auto it = r.state.asks.find(static_cast<int32_t>(tag));
	if (it == r.state.asks.end()) return;
	const AB::Ask ask = it->second;
	r.state.asks.erase(it);
	r.Apply(ask, share);
}

void Abilities::Apply(const AB::Ask& a, float share) {
	switch (static_cast<AB::AskKind>(a.kind)) {
		case AB::AskKind::Pad: PadProgress(a.unit, a.serial, a.part, share); return;
		case AB::AskKind::Station: {
			const auto it = state.stations.find(a.unit);
			if (it == state.stations.end() || it->second.serial != a.serial) return;
			AB::Station& s = it->second;
			s.pend = s.pend - a.part;
			if (!s.job) return;
			s.job = *s.job + a.part * share;
			AB::DeliverDrone(s.job, *s.job, [&] { return SpawnDrone(a.unit); });
			return;
		}
		case AB::AskKind::Carrier: {
			const auto it = state.carriers.find(a.unit);
			if (it == state.carriers.end() || it->second.serial != a.serial || !it->second.job || it->second.job->serial != a.job) return;
			AB::Job& j = *it->second.job;
			AB::PodGrant(j, a.part, share);
			AB::DeliverDrone(it->second.job, j.progress, [&] { return SpawnCmdDrone(a.unit); });
			return;
		}
		case AB::AskKind::Assist: {
			const auto it = state.assistPend.find(a.unit);
			const float left = (it != state.assistPend.end() ? it->second : a.part) - a.part;
			if (left <= AB::LEAST) state.assistPend.erase(a.unit);
			else state.assistPend[a.unit] = left;
			CUnit* t = Doors::Unit(a.unit);
			if (t == nullptr) return;
			if (!(t->buildProgress < 1)) {   // SPC-008 v2: a complete, damaged unit repairs instead of building
				if (t->health < t->maxHealth) Doors::Health(*t, std::min(t->maxHealth, t->health + a.part * share * t->maxHealth));
				return;
			}
			const float nb = std::min(1.0f, t->buildProgress + a.part * share);
			Doors::HealthAndBuild(*t, std::min(t->maxHealth, t->health + (nb - t->buildProgress) * t->maxHealth), nb);
			return;
		}
		case AB::AskKind::Task: Progress(a.unit, a.serial, a.part, share); return;
	}
}

// ORDER: 4775, after Economy (4620), whose consumer it is
KT1_REGISTER_SYSTEM(Abilities, 4775, Abilities)

} // namespace KT1
