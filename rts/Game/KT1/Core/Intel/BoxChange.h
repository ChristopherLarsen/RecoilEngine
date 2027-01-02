/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the squares a box of squares leaves and enters as it moves or grows (Lua/SupComIntIndex.cpp, match option kt1ruleslight 32).
// Engine-free, tested in Test/Intel.

#ifndef KT1_CORE_INTEL_BOXCHANGE_H
#define KT1_CORE_INTEL_BOXCHANGE_H

#include <algorithm>

namespace KT1::Core::Intel {

struct SquareSpan { long long x0, x1, z0, z1; };   // both ends are in it

// each square of a that is not in b
template<typename F>
void OnlyIn(const SquareSpan& a, const SquareSpan& b, const F& f) {
	for (long long x = a.x0; x <= a.x1; ++x) {
		if (x < b.x0 || x > b.x1 || b.z1 < a.z0 || b.z0 > a.z1) {
			for (long long z = a.z0; z <= a.z1; ++z) f(x, z);
			continue;
		}
		for (long long z = a.z0; z < b.z0; ++z) f(x, z);
		for (long long z = std::max(a.z0, b.z1 + 1); z <= a.z1; ++z) f(x, z);
	}
}

} // namespace KT1::Core::Intel

#endif
