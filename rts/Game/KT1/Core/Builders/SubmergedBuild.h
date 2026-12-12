/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the submerged build ban (03-085). No engine include: tested engine-free (Test/Builders).
// A submarine that has settled submerged (the "sub" layer at the bottom of its dive) cannot build;
// surfaced, still transiting, and every non-submarine may. The caller owns both inputs: the submarine
// flag (supcom_submarine) and the settled test (engine layer "sub" with the dive finished, never raw
// depth: a surfaced unit below y=0 in the shallows still builds).

#ifndef KT1_CORE_BUILDERS_SUBMERGEDBUILD_H
#define KT1_CORE_BUILDERS_SUBMERGEDBUILD_H

namespace KT1::Core::Builders {

// true only for a submarine settled submerged
inline bool SubmergedBuildBlocked(bool submarine, bool submergedSettled) {
	return submarine && submergedSettled;
}

} // namespace KT1::Core::Builders

#endif
