/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rules: a wait that a data table gives in seconds, in steps. Until the table is baked again it holds the old key, a count of
// frames of 1/30 s.

#ifndef KT1_RULES_COMMON_STEP_KEY_H
#define KT1_RULES_COMMON_STEP_KEY_H

#include <string>

#include "Game/KT1/Core/Common/Rate.h"
#include "Lua/LuaParser.h"

namespace KT1 {

inline int StepKey(const LuaTable& t, const std::string& seconds, const std::string& frames, int missing) {
	return t.KeyExists(seconds) ? Core::Rate::Steps(t.GetFloat(seconds, 0)) : Core::Rate::Of30(t.GetInt(frames, missing));
}

} // namespace KT1

#endif
