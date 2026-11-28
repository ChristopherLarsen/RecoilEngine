/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundShade: the cosine and sine of the disc's rim. Two definitions, one per build: the engine's is the maths the
// script's math.cos and math.sin use (ShadeTrig.cpp), so the painted vertices are the Lua's bit for bit; the engine-free
// tests bring the C library's (Test/GroundShade/ShadeTrigTest.cpp). No engine include.

#ifndef KT1_SHADE_TRIG_H
#define KT1_SHADE_TRIG_H

namespace KT1::GroundShade {

float DiscCos(float radians);
float DiscSin(float radians);

} // namespace KT1::GroundShade

#endif
