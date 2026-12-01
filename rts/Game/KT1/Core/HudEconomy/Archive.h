/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_HUD_ECONOMY_ARCHIVE_H
#define KT1_CORE_HUD_ECONOMY_ARCHIVE_H

#include "../Registry/Switch.h"

namespace KT1::Core::HudEconomy {

inline constexpr char ARCHIVE_GAME[] = "Kardashev Type One 0.2.1-u02-eco";
inline constexpr char ARCHIVE_MARKER[] = "gamedata/kt1/required/hudeconomy-v1.txt";
inline constexpr char RULE_KEY[] = "hudeconomy";
inline constexpr int ARCHIVE_VERSION = 1;

inline constexpr bool PreviewArchive(std::string_view game) {
	return game == ARCHIVE_GAME;
}

inline constexpr bool AllowedArchiveMode(bool required, Registry::SwitchMode mode) {
	return !required || mode == Registry::SwitchMode::On;
}

} // namespace KT1::Core::HudEconomy

#endif
