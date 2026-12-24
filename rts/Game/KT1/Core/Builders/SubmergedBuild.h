/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the submerged build ban (03-085). No engine include: tested engine-free (Test/Builders).
// A diving hull cannot build until fully surfaced. Use its dive state, never raw depth.
// PARITY: a mobile factory is not held by its hull (its factory is a unit of its own, lua/defaultcomponents.lua:858-908; UES0401_script.lua:133-135 takes
// no build away below). UAS0401 is held on the sea bed by UnderwaterLock.h.

#ifndef KT1_CORE_BUILDERS_SUBMERGEDBUILD_H
#define KT1_CORE_BUILDERS_SUBMERGEDBUILD_H

namespace KT1::Core::Builders {

inline bool SubmergedBuildBlocked(bool submarine, bool belowSurface, bool mobileFactory = false) {
	return submarine && belowSurface && !mobileFactory;
}

} // namespace KT1::Core::Builders

#endif
