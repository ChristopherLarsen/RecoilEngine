/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the submerged build ban (03-085). No engine include: tested engine-free (Test/Builders).
// A diving hull cannot build until fully surfaced. Use its dive state, never raw depth.

#ifndef KT1_CORE_BUILDERS_SUBMERGEDBUILD_H
#define KT1_CORE_BUILDERS_SUBMERGEDBUILD_H

namespace KT1::Core::Builders {

inline bool SubmergedBuildBlocked(bool submarine, bool belowSurface) {
	return submarine && belowSurface;
}

} // namespace KT1::Core::Builders

#endif
