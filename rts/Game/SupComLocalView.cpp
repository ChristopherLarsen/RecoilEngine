/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComLocalView.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Core/MatchObservers/Observers.h"
#include "Game/KT1/Rules/MatchObservers/MatchObserversApi.h"
#include "Game/GlobalUnsynced.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Lua/LuaUI.h"
#include "Map/ReadMap.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

CONFIG(bool, SupComLocalFullView).defaultValue(true).description("supcom: in a game with fog of war off (mod option fog), a player's own client draws the whole map without changing what the player's army sees; 0 draws as stock Recoil.");

namespace {
	int active = -1; // -1: not decided yet (the game setup and the config are read once)
}

static bool FogOff()
{
	const auto& opts = CGameSetup::GetModOptions();
	const auto it = opts.find("fog");

	if (it == opts.end())
		return false;

	return (it->second != "1" && it->second != "true");
}

bool SupComLocalView::Active()
{
	if (gu == nullptr || gu->spectating)
		return false;

	if (active < 0) {
		const bool setting = configHandler->GetBool("SupComLocalFullView");
		const bool fogOff = FogOff();
		active = (setting && fogOff)? 1: 0;
		LOG("[SupComLocalView] local full view %s (SupComLocalFullView %d, fog of war off %d)", (active != 0)? "on": "off", setting, fogOff);
	}

	return (active != 0);
}

void SupComLocalView::Apply()
{
	if (!Active())
		return; // spectators keep the stock /specfullview; players keep stock LOS

	gu->spectatingFullView = true;

	if (luaUI != nullptr)
		CLuaUI::UpdateTeams();
}

bool SupComLocalView::OrderFullView()
{
	return (gu->spectatingFullView && !Active());
}

// a human player of an army allied with this one is still in the match
static bool HumanAllyPlays(int team)
{
	for (int p = 0; p < playerHandler.ActivePlayers(); ++p) {
		const CPlayer* c = playerHandler.Player(p);

		// A disconnected ally can still return until their army is out.
		if (c->spectator || !teamHandler.IsValidTeam(c->team))
			continue;

		// Use the army the player actually played, even after /specteam.
		if (!teamHandler.Team(c->team)->isDead && teamHandler.AlliedTeams(team, c->team))
			return true;
	}

	return false;
}

bool SupComLocalView::LockedView()
{
	if (gu == nullptr || !gu->spectating || !teamHandler.IsValidTeam(gu->myPlayingTeam))
		return false;

	const bool allyPlays = HumanAllyPlays(gu->myPlayingTeam);

	return KT1::Core::MatchObservers::LockedView(gu->myPlayingTeam, KT1::MatchObserversApi::DefeatViewAllowed(), allyPlays);
}

bool SupComLocalView::StillPlays(int player)
{
	if (gameSetup == nullptr || !playerHandler.IsValidPlayer(player))
		return false;
	if (!playerHandler.Player(player)->spectator)
		return true;
	if (gameSetup->hostDemo)
		return false;

	// The setup tells a defeated player from someone who joined as an observer (their team is 0).
	const auto& start = gameSetup->GetPlayerStartingDataCont();
	if (player >= static_cast<int>(start.size()) || start[player].spectator || !teamHandler.IsValidTeam(start[player].team))
		return false;

	const int team = start[player].team;
	return KT1::Core::MatchObservers::StillPlays(true, team, KT1::MatchObserversApi::DefeatViewAllowed(), HumanAllyPlays(team));
}

void SupComLocalView::AlliedSight()
{
	if (gu == nullptr || !gu->spectating || !teamHandler.IsValidTeam(gu->myPlayingTeam))
		return;

	const bool locked = LockedView();
	const bool revealing = !locked && !gu->spectatingFullView;
	if (locked) {
		gu->myTeam = gu->myPlayingTeam;
		gu->myAllyTeam = gu->myPlayingAllyTeam;
	}
	gu->spectatingFullView = !locked;
	gu->spectatingFullSelect = !locked;

	if (revealing && readMap != nullptr)
		readMap->BecomeSpectator();

	if (luaUI != nullptr)
		CLuaUI::UpdateTeams();
}
