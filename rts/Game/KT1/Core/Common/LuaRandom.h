/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free: synced math.random()'s draws (recheck 01-033). The synced Lua state routes math.random and
// math.randomseed to the game's synced generator (gsRNG); unsynced states keep their own. PARITY: the original's sim
// draws from the sim's generator and the user layer from its own.

#ifndef KT1_CORE_COMMON_LUA_RANDOM_H
#define KT1_CORE_COMMON_LUA_RANDOM_H

#include <algorithm>

namespace KT1::Core::Common::LuaRandom {

// math.random(): [0, 1]
template<class Rng> float Unit(Rng& rng) { return rng.NextFloat(); }
// math.random(u), u >= 1: 1..u
template<class Rng> int UpTo(Rng& rng, int u) { return 1 + static_cast<int>(rng.NextInt(u)); }
// math.random(lower, upper), lower <= upper: lower..upper
template<class Rng> int Between(Rng& rng, int lower, int upper) {
	const float diff = static_cast<float>(upper - lower);
	const float r = rng.NextFloat();   // [0, 1]: the clamp keeps r == 1 at upper
	return std::clamp(lower + static_cast<int>(r * (diff + 1)), lower, upper);
}

} // namespace KT1::Core::Common::LuaRandom

#endif
