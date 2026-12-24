/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <cassert>


#include "Player.h"
#include "Game/SupComLocalView.h"
#include "Game/GameSetup.h" // KT1 hook: Beaten
#include "Game/KT1/Core/Relations/Relations.h" // KT1 hook: Beaten
#include "Game/KT1/Rules/Relations/RelationsApi.h"
#include "PlayerHandler.h"
#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GlobalUnsynced.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/UI/MouseHandler.h"
#include "Game/UI/UnitTracker.h"
#include "Lua/LuaUI.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/SpringMath.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"
#include "System/creg/STL_Set.h"

#include "System/Misc/TracyDefs.h"


CR_BIND_DERIVED(CPlayer, PlayerBase, )
CR_REG_METADATA(CPlayer, (
	CR_MEMBER(active),
	CR_MEMBER(playerNum),
	CR_IGNORED(ping),
	CR_MEMBER(currentStats),
	CR_IGNORED(fpsController),
	CR_MEMBER(modParams),
	CR_MEMBER(controlledTeams)
))


//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CPlayer::CPlayer()
{
	fpsController.SetControllerPlayer(this);
}



void CPlayer::SetControlledTeams()
{
	RECOIL_DETAILED_TRACY_ZONE;
	controlledTeams.clear();
	controlledTeams.reserve(teamHandler.ActiveTeams());

	if (gs->godMode != 0) {
		// anyone can control any (friendly and/or enemy) unit
		for (int t = 0; t < teamHandler.ActiveTeams(); t++) {
			if ((gs->godMode & GODMODE_ATC_BIT) != 0 &&  teamHandler.AlliedTeams(team, t))
				controlledTeams.insert(t);
			if ((gs->godMode & GODMODE_ETC_BIT) != 0 && !teamHandler.AlliedTeams(team, t))
				controlledTeams.insert(t);
		}

		// facilitate LuaUnsyncedCtrl checks
		if (gs->godMode == GODMODE_MAX_VAL)
			controlledTeams.insert(CEventClient::AllAccessTeam);

		// self-control
		controlledTeams.insert(team);
		return;
	}

	// KT1 hook (recheck 01-019): a defeated player (spectating, its army dead) may still rejoin by a hand-over below
	const bool defeated = Beaten();
	if (spectator && !defeated)
		return;

	// my team
	if (!spectator)
		controlledTeams.insert(team);

	// KT1 hook (recheck 01-019): allies of a disconnected army hold real control of it (army_control union_on_disconnect)
	for (int t = 0; t < teamHandler.ActiveTeams(); t++) {
		if (KT1::RelationsApi::Controls(team, t))
			controlledTeams.insert(t);
	}
}


bool CPlayer::StartedAsPlayer() const
{
	const auto& setup = gameSetup->GetPlayerStartingDataCont();
	return playerNum >= 0 && size_t(playerNum) < setup.size() && !setup[playerNum].spectator;
}

bool CPlayer::Beaten() const
{
	return KT1::Core::Relations::State::Beaten(spectator, StartedAsPlayer(), team >= 0 && team < teamHandler.ActiveTeams() && teamHandler.Team(team)->isDead);
}


void CPlayer::UpdateControlledTeams()
{
	RECOIL_DETAILED_TRACY_ZONE;
	for (int p = 0; p < playerHandler.ActivePlayers(); p++) {
		CPlayer* player = playerHandler.Player(p);

		if (player == nullptr)
			continue;

		player->SetControlledTeams();
	}

	SupComLocalView::SettleFocus(); // KT1 hook: an ally in view whom the player no longer commands
}


void CPlayer::StartSpectating()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (spectator)
		return;

	spectator = true;

	if (gu->myPlayerNum == this->playerNum) {
		// HACK: unsynced code should just listen for the PlayerChanged event
		gu->spectating           = true;
		// KT1 hook: establish the permitted view before refreshing LuaUI or terrain.
		SupComLocalView::AlliedSight();
		selectedUnitsHandler.ClearSelected();
		unitTracker.Disable();
	}

	StopControllingUnit();
	eventHandler.PlayerChanged(playerNum);
}

void CPlayer::JoinTeam(int newTeam)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// a player that joins a team always stops spectating
	spectator = false;
	team = newTeam;

	if (gu->myPlayerNum == this->playerNum) {
		// HACK: see StartSpectating
		gu->myPlayingTeam = gu->myTeam = newTeam;
		gu->myPlayingAllyTeam = gu->myAllyTeam = teamHandler.AllyTeam(gu->myTeam);

		gu->spectating           = false;
		gu->spectatingFullView   = false;
		gu->spectatingFullSelect = false;
		SupComLocalView::Apply(); // supcom: a player of a game with fog of war off keeps the local full view

		CLuaUI::UpdateTeams();
		selectedUnitsHandler.ClearSelected();
		unitTracker.Disable();
	}

	eventHandler.PlayerChanged(playerNum);
}

void CPlayer::GameFrame(int frameNum)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!active || (fpsController.GetControllee() == nullptr))
		return;

	fpsController.Update();
}



void CPlayer::StartControllingUnit()
{
	RECOIL_DETAILED_TRACY_ZONE;
	CUnit* curControlleeUnit = fpsController.GetControllee();
	CUnit* newControlleeUnit = nullptr;

	if (curControlleeUnit != nullptr) {
		// player released control
		StopControllingUnit();
	} else {
		// player took control
		const std::vector<int>& ourSelectedUnits = selectedUnitsHandler.netSelected[this->playerNum];

		if (ourSelectedUnits.empty())
			return;

		// pick the first unit we have selected
		newControlleeUnit = unitHandler.GetUnit(ourSelectedUnits[0]);

		if (newControlleeUnit == nullptr || newControlleeUnit->weapons.empty())
			return;

		// KT1 (recheck 01-017): the selection may be stale (a captured unit); recheck control now, as GiveCommandNet does
		if (!CanControlTeam(newControlleeUnit->team))
			return;

		if (newControlleeUnit->fpsControlPlayer != nullptr) {
			if (this->playerNum == gu->myPlayerNum) {
				LOG_L(L_WARNING,
						"player %d (%s) is already controlling unit %d",
						newControlleeUnit->fpsControlPlayer->playerNum,
						newControlleeUnit->fpsControlPlayer->name.c_str(),
						newControlleeUnit->id);
			}

			return;
		}

		if (eventHandler.AllowDirectUnitControl(this->playerNum, newControlleeUnit)) {
			newControlleeUnit->fpsControlPlayer = this;
			fpsController.SetControlleeUnit(newControlleeUnit);
			selectedUnitsHandler.ClearNetSelect(this->playerNum);

			if (this->playerNum == gu->myPlayerNum) {
				// update the unsynced state
				selectedUnitsHandler.ClearSelected();

				gu->fpsMode = true;
				mouse->wasLocked = mouse->locked;

				if (!mouse->locked) {
					mouse->locked = true;
					mouse->HideMouse();
				}
				camHandler->PushMode();
				camHandler->SetCameraMode(0);
			}
		}
	}
}

void CPlayer::StopControllingUnit()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (fpsController.GetControllee() == nullptr || mouse == nullptr)
		return;

	CPlayer* that = gu->GetMyPlayer();
	CUnit* thatUnit = that->fpsController.GetControllee();
	CUnit* thisUnit = this->fpsController.GetControllee();

	// note: probably better to issue CMD_STOP via thisUnit->commandAI
	thisUnit->AttackUnit(nullptr, true, false, true);
	thisUnit->fpsControlPlayer = nullptr;
	fpsController.SetControlleeUnit(nullptr);
	selectedUnitsHandler.ClearNetSelect(this->playerNum);

	if (thatUnit == thisUnit) {
		// update the unsynced state
		selectedUnitsHandler.ClearSelected();

		gu->fpsMode = false;
		assert(gu->myPlayerNum == this->playerNum);

		// switch back to the camera we were using before
		camHandler->PopMode();

		if (mouse->locked && !mouse->wasLocked) {
			mouse->locked = false;
			mouse->ShowMouse();
		}
	}
}
