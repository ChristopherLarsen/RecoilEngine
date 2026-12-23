/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: NetPace. It acts only where a config sets SpeedControl 1 or 2: the default, 3 (rr-speed-limit), paces
// alone and with others, and this system leaves it. Formerly the interim multiplayer pace (NEW-ENGINE-PLAN Phase 1, F4): while two or more players are in the match
// the host's server paces the game by the most loaded client instead of the median, through the engine's "speedcontrol" action (it acts
// only on the machine that runs the server), so nothing is written to the player's settings. Mod option speedcontrol_host=0 turns it off.
//
// Replaces:   code/LuaUI/Widgets/net_speedcontrol.lua
// Switch:     mod option kt1_netpace. Unsynced
// Reads:      the players, config SpeedControl

#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

#include <algorithm>

namespace KT1 {
namespace {

namespace M = HudMatch;

constexpr int MOST_LOADED = 0, MEDIAN = 1;   // DESIGN: the action's values (config SpeedControl 2 and 1)
constexpr int PACE_RULE = 3;                 // DESIGN: config SpeedControl, the fork's own pace rule: the action would knock the server out of it
constexpr float EVERY = 2.0f;                // DESIGN: seconds between player counts

class NetPace final: public HudKit::Panel {
public:
	NetPace(): Panel(PanelInfo("NetPace", "LuaUI/Widgets/net_speedcontrol.lua")) {}

protected:
	HudKit::Entry Doors() const override { return {0, {{"step", ""}}}; }
	void Update(float dt) override {
		since += dt;
		if (since < EVERY) return;
		since = 0.0f;
		if (configHandler->GetIntSafe("SpeedControl", MEDIAN) == PACE_RULE || M::ModOption("speedcontrol_host") == "0" || M::Replay()) return;
		const auto players = M::Players();
		const auto count = std::count_if(players.begin(), players.end(), [](const HudPlayer& p) { return p.active && !p.spectator; });
		const int want = count >= 2 ? MOST_LOADED : MEDIAN;   // DESIGN: two players make a multiplayer match
		if (want == state.value_or(MEDIAN)) return;           // one player from the start: the engine's own setting stays
		state = want;
		Command("speedcontrol " + std::to_string(want));
		LOG("[NETPACE] speedcontrol %d%s", want, want == MOST_LOADED ? " (most loaded client; multiplayer)" : " (median; one player left)");
	}

private:
	std::optional<int> state;
	float since = EVERY;
};

} // namespace

KT1_REGISTER_SYSTEM(NetPace, 8090, NetPace)

} // namespace KT1
