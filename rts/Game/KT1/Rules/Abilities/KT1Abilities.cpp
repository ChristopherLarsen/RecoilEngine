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

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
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
	const Rule* eco = Registry::Get().Find("Economy");
	if (eco == nullptr || eco->SwitchMode() != Mode::On) {
		LOG_L(L_FATAL, "[KT1] kt1_abilities needs kt1_economy on");
		std::abort();
	}
	BuildDefs();
	consumer = Economy::AddConsumer(NAME, this, &Abilities::Granted);
}

void Abilities::Save(Core::Registry::Writer& w) const {
	AB::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool Abilities::Load(Core::Registry::Reader& r, uint32_t version) {
	Core::Registry::WalkIn a(r);
	state.auras.clear();   // the older formats keep no aura buffs; their extra roles stay this run's config
	if (version == AB::SAVE_VERSION) {
		a(state);
	} else if (version == AB::LEGACY_V5) {   // a train 27 save: no extra roles, no aura buffs
		state.WalkV5(a);
	} else if (version == AB::LEGACY_V4) {   // a train 23 stack save: the stations walked in their old order
		std::map<int32_t, AB::StationV4> stations;
		state.WalkV4(a, stations);
		state.stations.clear();
		for (const auto& [id, s] : stations) state.stations[id] = s;
	} else if (version == AB::LEGACY_VERSION) {   // a train 24 save: no bones; each station's construction becomes its repair work
		std::vector<std::map<int32_t, AB::UpgradeV3>> sets;
		std::map<int32_t, int32_t> assisting;
		state.WalkV3(a, sets, assisting);
		state.sets.assign(sets.size(), {});
		for (size_t k = 0; k < sets.size(); ++k)
			for (const auto& [n, u] : sets[k]) state.sets[k][n] = u;
		state.assistingWork.clear();
		for (const auto& [id, t] : assisting) state.assistingWork[id] = AB::Work{CMD_REPAIR, static_cast<float>(t)};
	} else {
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
		case AB::AskKind::Station: {
			const auto it = state.stations.find(a.unit);
			if (it == state.stations.end() || it->second.serial != a.serial) return;
			AB::Station& s = it->second;
			s.pend = s.pend - a.part;
			if (!s.job) return;
			s.job = *s.job + a.part * share;
			if (*s.job < 1 - AB::DONE) return;
			s.job.reset();
			SpawnDrone(a.unit);
			if (CUnit* u = Doors::Unit(a.unit)) Doors::Param(*u, "spc_drones_alive", static_cast<float>(state.stations[a.unit].drones.size()));
			return;
		}
		case AB::AskKind::Carrier: {
			const auto it = state.carriers.find(a.unit);
			if (it == state.carriers.end() || it->second.serial != a.serial || !it->second.job || it->second.job->serial != a.job) return;
			AB::Job& j = *it->second.job;
			j.pend = j.pend - a.part;
			j.progress = j.progress + a.part * share;
			if (j.progress < 1 - AB::DONE) return;
			it->second.job.reset();
			SpawnCmdDrone(a.unit);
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
