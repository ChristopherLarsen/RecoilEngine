/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_UNITCAP_SWITCH_H
#define KT1_CORE_UNITCAP_SWITCH_H

#include <string_view>

namespace KT1::Core::UnitCap {

// The versioned marker is shipped by game packages with the M3 cap and score hooks.
inline constexpr const char* DefaultOnArchiveMarker(std::string_view ruleKey) {
	return ruleKey == "unitcap" ? "gamedata/kt1/defaults/unitcap-v1.txt" : nullptr;
}

} // namespace KT1::Core::UnitCap

#endif
