/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MatchObservers (version 1). Observers and late join (REQ MCH-008): who is a player, who observes, who may join a running match.
//
// Replaces:   LuaRules/Gadgets/mch_observers.lua and gamedata/mch_observers.lua's match half. An H07 pass keeps its place ("Observers", layer 11)
// Switch:     mod option kt1_matchobservers (family match)
// Config:     none; the option `observers` (MatchOptions)
// Timer:      KT1::MatchObservers
// Lua:        Spring.KT1.MatchObservers, synced callers only: MayAct(player, action, chatAll) -> bool  SetView(player, view) -> bool  ViewOf(player) -> view | nil
//             Changes() -> { { player =, frame =, role = }, ... }: the tests'
// Synced:     yes; saved (Persist::Saved): the roles
//
// Differences from the Lua: a refused joiner is logged, not kicked: the gadget's kick never reached the host (synced Lua has no SendCommands),
// and its log line said so.

#include <string>
#include <vector>

#include "Game/KT1/Core/MatchObservers/Observers.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/MatchObservers/MatchObserversApi.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/Players/PlayerHandler.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {

namespace MO = Core::MatchObservers;

namespace {

constexpr const char* NAME = "MatchObservers";
constexpr const char* PASS = "Observers";
constexpr double LAYER = 11;                   // KT1 lint: allow double,number-label the gadget's layer
enum Arg { A1 = 1, A2, A3 };

struct Change { int32_t player = 0, frame = 0; };

class MatchObservers : public Rule {
public:
	MatchObservers() : Rule({NAME, 1, true, "LuaRules/Gadgets/mch_observers.lua", false, false, true, Core::Registry::Persist::Saved}) {}
	void Start() override {
		state = {};
		changes.clear();
	}
	void LuaPasses(std::vector<LuaPass>& out) const override {
		if (!MatchFacts::SetupMenu()) out.push_back({PASS, LAYER, {"Initialize"}});
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		if (callin == "Initialize") Begin();
		return 0;
	}
	uint32_t SaveVersion() const override { return MO::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		MO::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		if (version != MO::SAVE_VERSION) return false;
		Core::Registry::WalkIn a(r);
		a(state);
		return a.Ok();
	}
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "MayAct", LMayAct);
		LuaPushRawNamedCFunc(L, "SetView", LSetView);
		LuaPushRawNamedCFunc(L, "ViewOf", LViewOf);
		LuaPushRawNamedCFunc(L, "Changes", LChanges);
	}
	static MatchObservers* Find() {
		Rule* r = Registry::Get().Find(NAME);
		return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<MatchObservers*>(r) : nullptr;
	}
	void Defeated(int32_t team, int32_t f) {
		for (const int32_t p : MO::OnDefeat(state, team, MatchObserversApi::DefeatViewAllowed())) {
			changes.push_back({p, f});
			LOG("[MCH] observers: player %d becomes an observer (army %d defeated), frame %d", p, team, f);
		}
	}

	void Added(int32_t p) {   // R5: a participant added after the start
		const MatchFacts::Sender who = MatchFacts::Player(p);
		if (!who.known) return;
		state.roles.try_emplace(p, MO::RoleOf(who.spectator, who.team));
		if (gs->GetLuaSimFrame() <= 0) return;                             // before the start the lobby decides
		const char* kind = who.spectator ? "observer" : "player";
		const char* why = MO::JoinRefusal(who.spectator, MatchOptionsApi::Yes("observers"));
		LOG("[MCH] observers: late join %s %s (%d) frame %d: %s%s%s", kind, who.name.c_str(), p, gs->GetLuaSimFrame(), why == nullptr ? "accepted" : "refused",
			why == nullptr ? "" : " - ", why == nullptr ? "" : why);
		if (why != nullptr) state.roles.erase(p);
	}
	void Removed(int32_t p) {
		if (state.roles.erase(p) > 0) LOG("[MCH] observers: player %d left, frame %d", p, gs->GetLuaSimFrame());
	}

private:
	void Begin() {
		for (int p = 0; p < playerHandler.ActivePlayers(); ++p) {
			const MatchFacts::Sender who = MatchFacts::Player(p);
			if (who.known) state.roles[p] = MO::RoleOf(who.spectator, who.team);
		}
		state.armies = teamHandler.ActiveTeams();
	}
	static MatchObservers* Self(lua_State* L) {
		MatchObservers* r = CLuaHandle::GetHandleSynced(L) ? Find() : nullptr;
		if (r == nullptr) luaL_error(L, "KT1.MatchObservers is off or not asked by synced code");
		return r;
	}
	MO::Role* RoleAt(lua_State* L) {
		const auto it = state.roles.find(luaL_checkint(L, A1));
		return it != state.roles.end() ? &it->second : nullptr;
	}
	static int LMayAct(lua_State* L) {
		const MO::Role* r = Self(L)->RoleAt(L);
		lua_pushboolean(L, r != nullptr && MO::MayAct(*r, luaL_checkstring(L, A2), lua_toboolean(L, A3) != 0));
		return 1;
	}
	static int LSetView(lua_State* L) {
		MatchObservers* self = Self(L);
		MO::Role* r = self->RoleAt(L);
		lua_pushboolean(L, r != nullptr && r->observer && MO::SetView(*r, luaL_checkstring(L, A2), self->state.armies));
		return 1;
	}
	static int LViewOf(lua_State* L) {
		const MO::Role* r = Self(L)->RoleAt(L);
		if (r == nullptr) return 0;
		lua_pushstring(L, r->view.empty() ? "all" : r->view.c_str());
		return 1;
	}
	static int LChanges(lua_State* L) {
		const MatchObservers* self = Self(L);
		lua_newtable(L);
		for (size_t i = 0; i < self->changes.size(); ++i) {
			lua_newtable(L);
			lua_pushnumber(L, static_cast<float>(self->changes[i].player));
			lua_setfield(L, -2, "player");
			lua_pushnumber(L, static_cast<float>(self->changes[i].frame));
			lua_setfield(L, -2, "frame");
			lua_pushstring(L, "observer");
			lua_setfield(L, -2, "role");
			lua_rawseti(L, -2, static_cast<int>(i) + 1);
		}
		return 1;
	}

	MO::State state;
	std::vector<Change> changes;   // the tests'; not match state
};

} // namespace

// from the net messages: the PlayerAdded and PlayerRemoved call-ins reach only unsynced clients
void MatchObserversApi::PlayerAdded(int32_t player) {
	if (MatchObservers* r = MatchObservers::Find(); r != nullptr && !MatchFacts::SetupMenu()) r->Added(player);
}
void MatchObserversApi::PlayerRemoved(int32_t player) {
	if (MatchObservers* r = MatchObservers::Find(); r != nullptr && !MatchFacts::SetupMenu()) r->Removed(player);
}

bool MatchObserversApi::DefeatViewAllowed() {
	// A missing option (older matches) keeps the default permission.
	return MatchOptionsApi::Get("defeat_observe") != Core::MatchOptions::Value::Bool(false);
}

void MatchObserversApi::Defeated(int32_t team, int32_t f) {
	if (MatchObservers* r = MatchObservers::Find()) r->Defeated(team, f);
}

// ORDER: 4844, after MatchEnd (4770), which tells it of defeats
KT1_REGISTER_SYSTEM(MatchObservers, 4844, MatchObservers)

} // namespace KT1
