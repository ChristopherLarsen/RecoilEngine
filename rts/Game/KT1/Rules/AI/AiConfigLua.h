/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: the AI core's config from what ai_kardashev.lua hands over (the game's AI tables), from data/kt1/ai.json
// and from the unit defs.

#ifndef KT1_RULES_AI_CONFIG_LUA_H
#define KT1_RULES_AI_CONFIG_LUA_H

#include "AiConfigData.h"

struct lua_State;

namespace KT1::AIRules {

// the table at index 1 (docs/engine/rules/ai.md has its keys) and the file's tables into c, the unit defs included
void ReadConfig(lua_State* L, const ConfigData& data, Core::AI::Config& c);
// the match's own: { points, cell, restricted } of the first frame
void ReadMatch(lua_State* L, int index, Core::AI::Config& c);

} // namespace KT1::AIRules

#endif
