/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

namespace KT1::Patrol {
// Read once at the first simulation frame. No persistent game state.
inline int mode = 0;
inline bool Orders() { return (mode & 1) != 0; }
inline bool Sensors() { return (mode & 2) != 0; }
}
