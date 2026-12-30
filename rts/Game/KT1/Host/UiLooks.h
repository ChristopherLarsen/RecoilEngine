/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: whether the interface's work of every frame leaves out what cannot matter. Same sounds and picture either way;
// this machine only.
#pragma once

namespace KT1::UiLooks {

enum Mode : int { PLAIN = 0, SHORT = 1, CHECK = 2 };   // CHECK: short, and compared with the plain look; a difference is logged
Mode Now();
// the same three modes, KT1HudLight: the sound loops' look, the economy card's parts and the mass points' kinds of unit
Mode Light();
// in CHECK: counts a comparison, logs a difference at once and a line of counts now and then. what: a literal
void Compared(const char* what, bool same);

} // namespace KT1::UiLooks
