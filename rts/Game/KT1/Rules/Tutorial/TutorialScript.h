/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Tutorial: the script of the match's data set.

#ifndef KT1_RULES_TUTORIAL_SCRIPT_H
#define KT1_RULES_TUTORIAL_SCRIPT_H

#include "Game/KT1/Core/Tutorial/Tutorial.h"
#include "Game/KT1/Data/Json.h"

namespace KT1::TutorialRule {
Core::Tutorial::Script ReadScript(const Data::Node& table);   // gamedata/tut_script
}

#endif
