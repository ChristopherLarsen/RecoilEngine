/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: what the screens know of the game: its maps and races (code/gamedata/skirmish_setup.lua, map_catalog.lua,
// map_packs.lua), the facts of a start script, and whether a setup is rated.

#ifndef KT1_UI_FRONT_DATA_H
#define KT1_UI_FRONT_DATA_H

#include "Game/KT1/Core/Front/Script.h"
#include "Game/KT1/Host/HudData.h"

#include <optional>

namespace KT1::Front {

class Facts {
public:
	void Load();
	const Core::Front::Catalog& Catalog() const { return catalog; }

	static Core::Front::ScriptFacts Script();              // of a match started from this game
	static Core::Front::ScriptFacts MenuScript();          // of the way back to the menu
	static Core::Front::BuildStamp Build();
	static void LogBuild();                   // a crash report's infolog names the build and the engine
	static std::vector<Core::Front::Map> Packaged();       // data/map_list.json
	static std::string GameVersion();
	static std::string BuildLine();                        // LuaUI/lib/build_stamp.lua Line
	static bool Rated(const Core::Front::Config& cfg);     // MCH-001 R7, before the start
	static bool RatedMatch();                              // the running match's options (mch_logic.lua RatedFromOptions)
	static Core::Front::Catalog Races();                   // a catalog with the races alone
	static std::optional<std::string> OptionsText(const std::map<std::string, Core::Front::Value>& options);   // mch_logic.lua OptionsText
	static bool Installed(const std::string& map);
	static bool Exists(const std::string& file);
	static std::optional<std::string> Read(const std::string& file, const char* modes);
	static int Pick(int n);                                // 0 to n - 1, unsynced
	static bool Development();                             // the game has its development files

private:
	Core::Front::Catalog catalog;
};

} // namespace KT1::Front

#endif
