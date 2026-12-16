/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the loading screen and the theme's faces (game-build docs/engine/rules/front.md, rule FrontLaunch), called
// from stock files: Game/LoadScreen.cpp, Rml/Backends/RmlUi_Backend.cpp.

#ifndef KT1_UI_FRONT_LOADING_H
#define KT1_UI_FRONT_LOADING_H

#include <string>

namespace KT1::FrontLoading {

bool KeepCover();
bool Connection(bool local, bool connected, int seconds);
void JoinReturn(std::string script);
bool JoinFailed(bool timeout);
bool Failed();
bool ConnectionKey(int key);
void Presented();
bool Start();                               // true: this screen is drawn and LuaIntro is not loaded
bool On();
void Message(const std::string& text);      // the engine's load progress
void Draw();
void Stop();
const std::string& LastTip();               // the same tip on the first world frames, empty when tips are hidden
void Faces();                               // once the interface library is up

} // namespace KT1::FrontLoading

#endif
