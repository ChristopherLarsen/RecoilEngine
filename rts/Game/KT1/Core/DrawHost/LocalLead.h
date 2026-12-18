/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>

namespace KT1::Core::DrawHost {
	// Allow one tick in progress and one queued, measured from the last completed
	// local tick. A negative publication disables the limit. Never replay debt.
	inline unsigned LimitLocalLead(unsigned proposed, int produced, int completed) {
		if (completed < 0 || produced < completed) return proposed;
		const int lead = produced - completed;
		return lead >= 2 ? 0u : std::min(proposed, unsigned(2 - lead));
	}
}
