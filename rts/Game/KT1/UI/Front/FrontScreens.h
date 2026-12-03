/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the screens.

#ifndef KT1_UI_FRONT_SCREENS_H
#define KT1_UI_FRONT_SCREENS_H

#include "FrontTheme.h"

namespace KT1::Front {

std::unique_ptr<Screen> MakeMain(Host& host);
std::unique_ptr<Screen> MakeCredits(Host& host);
std::unique_ptr<Screen> MakeSkirmish(Host& host);
std::unique_ptr<Screen> MakeOptions(Host& host);
std::unique_ptr<Screen> MakeReplays(Host& host);
std::unique_ptr<Screen> MakeFirstRun(Host& host);
bool FirstRunDone(const Host& host);

void StartTutorial(Host& host);         // the guided game (screens/tutorial.lua)
void StartShowcase(Host& host);         // every unit on one map (screens/showcase.lua)

} // namespace KT1::Front

#endif
