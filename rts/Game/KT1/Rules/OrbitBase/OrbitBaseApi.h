/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrbitBase: what the unit script reads for the base's hatch and arm.

#ifndef KT1_RULES_ORBIT_BASE_API_H
#define KT1_RULES_ORBIT_BASE_API_H

#include "Game/KT1/Core/OrbitBase/OrbitBase.h"

class CUnit;

namespace KT1::OrbitBaseApi {
Core::OrbitBase::Way WayOf(const CUnit& base);   // SHUT for any other unit
}

#endif
