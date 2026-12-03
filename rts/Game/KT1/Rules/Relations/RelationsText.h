/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Relations: an army's name as the messages say it.

#ifndef KT1_RULES_RELATIONS_TEXT_H
#define KT1_RULES_RELATIONS_TEXT_H

#include <cstdint>
#include <string>

namespace KT1 {
std::string ArmyName(int32_t team);   // its AI's name, its leader's, or "Army n"
}

#endif
