/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally: for the engine's factory code.

#ifndef KT1_RULES_RALLY_API_H
#define KT1_RULES_RALLY_API_H

#include <cstdint>

namespace KT1::RallyApi {
int32_t AssistOf(int32_t factory);   // the factory it assists (FAC-002 R10), -1: none
}

#endif
