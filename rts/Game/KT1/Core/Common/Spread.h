/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common: a value with a random share of a spread on top, as an effect layer's size, life and speed have. Without a spread
// nothing is drawn, so a layer that does not use it leaves the random numbers of the others as they were. No engine include.

#ifndef KT1_CORE_COMMON_SPREAD_H
#define KT1_CORE_COMMON_SPREAD_H

namespace KT1::Core {

// draw(): 0 to 1
template<class Draw> float WithSpread(float base, float spread, Draw&& draw) {
	return (spread != 0.0f) ? base + draw() * spread : base;
}

} // namespace KT1::Core

#endif
