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
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "System/EventClient.h"
#include "System/GlobalConfig.h"
#include "System/EventHandler.h"
#include "System/Exceptions.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace G = Core::MatchGuard;

constexpr float CHEAT_CHECK = 0.5f;            // DESIGN: seconds, the gadget's
constexpr int OPENING = 1, LIMITS = 2;         // DESIGN: the frames the speed commands go out
constexpr int ORDER = 0;

class MatchGuard final: public Rule {
	class Client final: public CEventClient {
	public:
		Client(): CEventClient("[KT1MatchGuard]", ORDER, false) {}
		bool WantsEvent(const std::string& n) override { return n == "GameFrame" || n == "GamePaused"; }
		void GameFrame(int f) override { if (MatchGuard* r = Live()) r->Frame(f); }
		void GamePaused(int player, bool paused) override {
			MatchGuard* r = paused ? Live() : nullptr;
			if (r != nullptr) r->Paused(player);
		}
	};
	static MatchGuard* Live() {   // the client outlives the rule: Registry::Reset makes a new one
		Rule* r = Registry::Get().Find("MatchGuard");
		return r != nullptr && r->Enabled() ? static_cast<MatchGuard*>(r) : nullptr;
	}

public:
	MatchGuard(): Rule({"MatchGuard", 1, false, "LuaRules/Gadgets/game_options.lua (unsynced)", false}) {}
	void Start() override {
		pauses = {};
		driven = G::Driven(M::ModOptions());
		shift = -1;
		const auto table = MatchFacts::Table("gamedata/match_times");
		const auto* setup = MatchFacts::At(table ? &*table : nullptr, "setup");
		if (setup == nullptr) throw content_error("MatchGuard has no [setup] in gamedata/match_times");
		few = static_cast<int>(MatchFacts::Number(setup, "pauses_few", 0));
		slowest = MatchFacts::Text(setup, "speed_min");
		fastest = MatchFacts::Text(setup, "speed_max");
		every = MatchFacts::Every(CHEAT_CHECK);
		static Client* client = nullptr;       // leaked: the event handler outlives statics
		if (client == nullptr) client = new Client();
		else eventHandler.RemoveClient(client);   // the event handler may have been emptied since
		eventHandler.AddClient(client);
	}

private:
	void Frame(int f) {
		if (!Enabled()) return;
		const float value = M::Float(M::GameParam("mch_cheats"), -1.0f);   // DESIGN: -1, no value
		const std::string param = value < 0 ? "" : (value == 1.0f ? "1" : "0");
		const std::string option = MatchFacts::Given("cheats").value_or("");
		if (f == OPENING && !M::Cheating() && G::CheatsAtStart(param, option)) {
			LOG("[MCH] cheats are on for this match (setup)");
			HudKit::Panel::RunCommand("cheat 1");
		}
		if (f % every == 0 && M::Cheating() && !G::CheatsAllowed(param, option)) {
			LOG("[MCH] cheats are off for this match: cheat switch cleared");
			HudKit::Panel::RunCommand("cheat 0");
		}
		if (shift < 0) shift = f > OPENING ? f - OPENING : 0;   // 01-068: a loaded game opens at its saved frame, not frame 1
		const int g = f - shift;                  // the frame counted from this run's opening
		if (g == OPENING) {                       // 15-081: the disconnection delay sets how long a silent player's connection is kept
			std::string delay = M::ModOption("disconnect_delay");
			if (delay.empty()) delay = M::ModOption("opt_disconnect_delay");
			if (const auto drop = G::DropAfter(delay)) {
				globalConfig.networkTimeout = *drop;
				LOG("[MCH] disconnection delay %s s: a silent player is dropped after %d s", delay.c_str(), *drop);
			}
		}
		if (driven) return;
		if (g == OPENING) {
			// 15-045: "fast" pins everyone to the fast speed (PLACEHOLDER 1.5, the original's value is unread)
			const std::string pin = M::String(M::GameParam("mch_game_speed")) == "fast" ? "1.5" : "1";
			HudKit::Panel::RunCommand("setmaxspeed " + pin);
			HudKit::Panel::RunCommand("setminspeed " + pin);
		}
		// any player may change the speed (owner ruling 2026-11-10). With speed_host_only on the range stays pinned at 1: the engine clamps
		// everyone's speed requests, and only the host's top bar re-pins it (HudScore)
		else if (g == LIMITS && M::IsOne(M::GameParam("mch_set_game_speed")) && M::String(M::GameParam("mch_game_speed")) == "adjustable"
			&& !M::IsOne(M::GameParam("mch_speed_host_only"))) {
			HudKit::Panel::RunCommand("setminspeed " + slowest);
			HudKit::Panel::RunCommand("setmaxspeed " + fastest);
		}
	}
	void Paused(int player) {
		if (!Enabled()) return;
		const auto allowance = G::Allowance(M::String(M::GameParam("mch_timeouts")), MatchFacts::Given("pause").value_or(""), few);
		int humans = 0;
		for (const auto& p : M::Players()) humans += p.active && !p.spectator ? 1 : 0;
		if (!pauses.Refused(player, allowance, humans, M::ModOption("mch_t3_multi") == "1")) return;   // mch_t3_multi: the refusal's test run has one player
		LOG("[OPTIONS] pause refused: player %d has used its %d pauses", player, *allowance);
		HudKit::Panel::RunCommand("pause 0");
	}

	G::Pauses pauses;
	std::string slowest, fastest;
	bool driven = false;
	int shift = -1;                            // 01-068: unset until the first frame of this run
	int few = 0, every = 1;
};

} // namespace

// ORDER: 8110, among the interface systems; it reads only rules params, so any unsynced place serves
KT1_REGISTER_SYSTEM(MatchGuard, 8110, MatchGuard)

} // namespace KT1
