/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

/* SupCom: a per-machine setting that picks between two ways to the same result of the simulation (a comparison run, a cross-check).
 * Should the two ever differ, clients with different settings fall out of sync (docs/engine/DESYNC-AUDIT-2026-12-23.md in the game
 * repository, row 5). So the setting counts only in a match with one client; with more, every client takes the built-in default.
 * A setting that is meant to change the result is a mod option (SupComSimSwitch.h), never this. */
#ifndef SUPCOM_LOCAL_SETTING_H
#define SUPCOM_LOCAL_SETTING_H

#include "Game/GameSetup.h"
#include "Game/Players/PlayerBase.h"
#include "System/Config/ConfigHandler.h"

#include <cstdlib>

namespace SupComLocalSetting {
	inline bool OneClient() { return CGameSetup::GetPlayerStartingData().size() <= 1; }   // players and spectators; not computer players

	inline int DefaultOf(const char* name)
	{
		const ConfigVariableMetaData* meta = ConfigVariable::GetMetaData(name);
		return (meta != nullptr && meta->GetDefaultValue().IsSet()) ? std::atoi(meta->GetDefaultValue().ToString().c_str()) : 0;
	}
	inline int Int(const char* name) { return OneClient() ? configHandler->GetInt(name) : DefaultOf(name); }
	inline bool Bool(const char* name) { return OneClient() ? configHandler->GetBool(name) : (DefaultOf(name) != 0); }
}

#endif
