/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: stationary hiding (inventory leaf 12-007, port-missing-12). A scout hides after it has stood still, not firing,
// for a wait; moving or firing shows it at once, firing also restarts the wait; the player's cloak switch forces it shown.
// While hidden its sight and radar shrink by a factor. Behaviour read from the original's Seraphim scout script and
// blueprint (units:XSL0101), restated; values are PARITY:INT-HIDE-1 until a capture band exists. No engine include.

#ifndef KT1_CORE_HIDING_STATIONARYHIDE_H
#define KT1_CORE_HIDING_STATIONARYHIDE_H

#include <cstdint>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Hiding {

struct HideConfig {
	int32_t waitSteps = 0;       // steps still and quiet before hiding; the host converts seconds with Rate::Steps
	float hiddenSightMult = 1;   // DESIGN: 1 = no change; set from data (original: 0.8)
};

struct HideInput {
	bool built = false;     // fully built
	bool moving = false;    // the unit moves this step
	bool fired = false;     // a weapon fired this step
	bool allowed = true;    // the player's switch (off: stays shown)
};

class StationaryHide {
public:
	// one sim step; returns whether the unit is hidden after it
	bool Step(const HideConfig& cfg, const HideInput& in);
	bool Hidden() const { return hidden; }
	int32_t Waited() const { return waited; }
	float SightMult(const HideConfig& cfg) const { return hidden ? cfg.hiddenSightMult : 1; }
	void Reset() { hidden = false; waited = 0; }

	void Save(Registry::Writer& w) const { w.Bool(hidden); w.I32(waited); }
	bool Load(Registry::Reader& r) { hidden = r.Bool(); waited = r.I32(); return r.Ok() && waited >= 0; }

private:
	bool hidden = false;
	int32_t waited = 0;
};

} // namespace KT1::Core::Hiding

#endif
