/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: the AI core's config from the game's data tables (ai_values, ai_jobs, ai_classes, design/ai), the mod options, data/kt1/ai.json
// and the unit defs.

#ifndef KT1_RULES_AI_CONFIG_H
#define KT1_RULES_AI_CONFIG_H

#include "AiConfigData.h"

namespace KT1::AIRules {

void ReadConfig(const ConfigData& data, Core::AI::Config& c);   // the unit defs included
void ReadMatch(Core::AI::Config& c);                            // the match's own: resource points, restrictions

} // namespace KT1::AIRules

#endif
