/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_REGISTRY_ARCHIVE_DEFAULTS_H
#define KT1_CORE_REGISTRY_ARCHIVE_DEFAULTS_H

#include <string_view>

namespace KT1::Core::Registry {

inline constexpr char MATCH_OPTIONS_H06_ARCHIVE[] = "gamedata/kt1/h06/matchoptions-v1.txt";
inline constexpr int MATCH_OPTIONS_REQUIRED_ARCHIVE_VERSION = 1;
inline constexpr char MATCH_OPTIONS_REQUIRED_ARCHIVE[] = "gamedata/kt1/required/matchoptions-v1.txt";
inline constexpr char MATCH_OPTIONS_RETIRED_GAME[] = "Kardashev Type One 0.2.1-m1";
inline constexpr char MATCH_OPTIONS_SAVE_SEAL[] = " kt1-m1-v1:";

// Only the selected primary game archive may opt into an owner by default.
inline constexpr const char* DefaultOnArchiveMarker(std::string_view ruleKey) {
	if (ruleKey == "unitcap") return "gamedata/kt1/defaults/unitcap-v1.txt";
	if (ruleKey == "matchoptions") return "gamedata/kt1/defaults/matchoptions-v1.txt";
	return nullptr;
}

} // namespace KT1::Core::Registry

#endif
