/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the screens.

#ifndef KT1_UI_FRONT_SCREENS_H
#define KT1_UI_FRONT_SCREENS_H

#include "FrontTheme.h"

#include "Game/KT1/Core/Front/Demo.h"

namespace KT1::Front {

std::unique_ptr<Screen> MakeMain(Host& host);
std::unique_ptr<Screen> MakeCredits(Host& host);
std::unique_ptr<Screen> MakeLicence(Host& host);
std::unique_ptr<Screen> MakeExtras(Host& host);
std::unique_ptr<Screen> MakeSkirmish(Host& host);
std::unique_ptr<Screen> MakeOptions(Host& host);
std::unique_ptr<Screen> MakeReplays(Host& host);
std::unique_ptr<Screen> MakeFirstRun(Host& host);
std::unique_ptr<Screen> MakeProfiles(Host& host);
std::unique_ptr<Screen> MakeLobby(Host& host, Screen& skirmish);
const char* SaveMissing(const Core::Front::DemoInfo& info);   // the text key why the save it was resumed from cannot be used; "": it can
std::optional<Core::Front::DemoInfo> ReadDemo(const std::string& file);   // a recording's head
bool FirstRunDone(const Host& host);

bool AskLook(Host& host, Fn after = {});      // the one question which look; false: not asked, and `after` is not called
void StartTutorial(Host& host);         // the guided game (screens/tutorial.lua)
void StartShowcase(Host& host);         // every unit on one map (screens/showcase.lua)

} // namespace KT1::Front

#endif
