/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 test only: the gate of the port-leaf self-tests (broker cases pl-*). A test runs when mod option kt1_portleavestest
// is "1" or its own leaf id ("13-091"). No Lua: the option is read from the game setup.

#ifndef KT1_RULES_COMMON_PORT_LEAVES_TEST_H
#define KT1_RULES_COMMON_PORT_LEAVES_TEST_H

#include <string>

#include "Game/GameSetup.h"

namespace KT1::PortLeaves {

inline bool Wanted(const char* leaf) {
	if (gameSetup == nullptr) return false;
	const auto& options = gameSetup->GetModOptionsCont();
	const auto it = options.find("kt1_portleavestest");
	return it != options.end() && (it->second == "1" || it->second == leaf);
}

} // namespace KT1::PortLeaves

#endif
