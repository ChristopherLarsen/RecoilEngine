/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: MatchGuard (version 1). This client's side of the match options: cheats stay off when the match has none (MCH-001 R8), the match
// opens at normal speed and only game_speed = adjustable lets it change (MCH-007 R1-R3), a pause past the allowance is undone.
//
// Replaces:   the unsynced halves of LuaRules/Gadgets/mch_options.lua and game_options.lua
// Switch:     mod option kt1_matchguard (family match)
// Config:     data/tables/gamedata/match_times.json [setup]
// Timer:      KT1::MatchGuard
// Synced:     no: it gives the commands a player could

#include "Game/KT1/Core/MatchGuard/Guard.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/UI/GuiHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Config/ConfigHandler.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "System/Exceptions.h"
#include "System/GlobalConfig.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace G = Core::MatchGuard;

constexpr float CHEAT_CHECK = 0.5f;            // DESIGN: seconds, the gadget's
constexpr int OPENING = 1, LIMITS = 2;         // DESIGN: the frames the speed commands go out
constexpr int ORDER = 0;

void Command(const std::vector<std::string>& commands) {   // Spring.SendCommands
	if (guihandler == nullptr || gs->noHelperAIs) return;
	configHandler->EnableWriting(globalConfig.luaWritableConfigFile);
	guihandler->RunCustomCommands(commands, false);
	configHandler->EnableWriting(true);
}

class MatchGuard final: public Rule {
	class Client final: public CEventClient {
	public:
		explicit Client(MatchGuard& r): CEventClient("[KT1MatchGuard]", ORDER, false), rule(r) {}
		bool WantsEvent(const std::string& n) override { return n == "GameFrame" || n == "GamePaused"; }
		void GameFrame(int f) override { rule.Frame(f); }
		void GamePaused(int player, bool paused) override { if (paused) rule.Paused(player); }

	private:
		MatchGuard& rule;
	};

public:
	MatchGuard(): Rule({"MatchGuard", 1, false, "LuaRules/Gadgets/game_options.lua (unsynced)", false}) {}
	void Start() override {
		pauses = {};
		driven = G::Driven(M::ModOptions());
		const auto table = MatchFacts::Table("gamedata/match_times");
		const auto* setup = MatchFacts::At(table ? &*table : nullptr, "setup");
		if (setup == nullptr) throw content_error("MatchGuard has no [setup] in gamedata/match_times");
		few = static_cast<int>(MatchFacts::Number(setup, "pauses_few", 0));
		slowest = MatchFacts::Text(setup, "speed_min");
		fastest = MatchFacts::Text(setup, "speed_max");
		every = MatchFacts::Every(CHEAT_CHECK);
		static Client* client = nullptr;       // leaked: the event handler outlives statics
		if (client != nullptr) return;
		client = new Client(*this);
		eventHandler.AddClient(client);
	}

private:
	void Frame(int f) {
		if (!Enabled()) return;
		if (f % every == 0 && gs->cheatEnabled && M::Float(M::GameParam("mch_cheats"), 1.0f) != 1.0f) {
			LOG("[MCH] cheats are off for this match: cheat switch cleared");
			Command({"@@cheat 0"});
		}
		if (driven) return;
		if (f == OPENING) Command({"@@setmaxspeed 1", "@@setminspeed 1"});
		// any player may change the speed (owner ruling 2026-11-10). With speed_host_only on the range stays pinned at 1: the engine clamps
		// everyone's speed requests, and only the host's top bar re-pins it (HudScore)
		else if (f == LIMITS && M::IsOne(M::GameParam("mch_set_game_speed")) && M::String(M::GameParam("mch_game_speed")) == "adjustable"
			&& !M::IsOne(M::GameParam("mch_speed_host_only")))
			Command({"@@setminspeed " + slowest, "@@setmaxspeed " + fastest});
	}
	void Paused(int player) {
		if (!Enabled()) return;
		const auto allowance = G::Allowance(M::String(M::GameParam("mch_timeouts")), MatchFacts::Given("pause").value_or(""), few);
		int humans = 0;
		for (const auto& p : M::Players()) humans += p.active && !p.spectator ? 1 : 0;
		if (!pauses.Refused(player, allowance, humans, M::ModOption("mch_t3_multi") == "1")) return;   // mch_t3_multi: the refusal's test run has one player
		LOG("[OPTIONS] pause refused: player %d has used its %d pauses", player, *allowance);
		Command({"@@pause 0"});
	}

	G::Pauses pauses;
	std::string slowest, fastest;
	bool driven = false;
	int few = 0, every = 1;
};

} // namespace

// ORDER: 8110, among the interface systems; it reads only rules params, so any unsynced place serves
KT1_REGISTER_SYSTEM(MatchGuard, 8110, MatchGuard)

} // namespace KT1
