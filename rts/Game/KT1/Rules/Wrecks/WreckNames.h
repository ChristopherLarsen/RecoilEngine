/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <string>

namespace KT1::Wrecks {
// DESIGN: the game's wreck features are the plain wreck and the ones drawn with a unit's own model (WrecksDefs.cpp)
inline bool IsWreckDef(const std::string& name) { return name == "m2_wreck" || name.rfind("pmu_", 0) == 0; }
}
