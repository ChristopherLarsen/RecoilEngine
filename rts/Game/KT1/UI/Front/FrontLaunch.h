/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the covers over a restart, a quit and a match's first frames (KT1FrontLaunch.cpp).

#ifndef KT1_UI_FRONT_LAUNCH_H
#define KT1_UI_FRONT_LAUNCH_H

#include <string>

namespace KT1::Front::Launch {

// covers the screen, then restarts the engine into the script; false: the rule is off
bool Restart(const std::string& kind, const std::string& text, const std::string& script);
bool Quit();                                // the same, then ends the program
bool Waiting();                             // each frame until the match starts: our line while another player loads; false: the rule is off

std::string Tip(int i);                     // the loading tips, round and round
void WriteFile(const char* name, const std::string& text);     // in the write folder, for the launcher

} // namespace KT1::Front::Launch

#endif
