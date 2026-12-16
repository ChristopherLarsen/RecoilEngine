/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the cartographic view's player toggle and its switch at the largest zoom. Engine-free. Presentation
// only: the caller feeds it the camera distance and its far limit and asks whether the far view is wanted; a forced
// request (a test mod option) wins over both. The player state starts off and changes only by a toggle.

#ifndef KT1_CORE_WORLDVIEW_CARTO_STATE_H
#define KT1_CORE_WORLDVIEW_CARTO_STATE_H

namespace KT1::Core::WorldView {

struct CartoConfig {
	float enter = 0.99f;   // DESIGN: share of the camera's far limit where the at-max switch turns on
	float leave = 0.97f;   // DESIGN: share below which it turns off again (the band between enter and leave holds)
};

using WorldViewConfig = CartoConfig;

struct CartoState {
	using Config = CartoConfig;

	bool on = false;       // the player's toggle: off until toggled (or seeded on from the profile)
	bool atMax = false;    // the camera is at (or near) its far limit
	CartoConfig config;

	bool Toggle() { on = !on; return on; }

	// The at-max switch from the camera distance and its far limit; the band between leave and enter holds the
	// last answer. A controller without zoom limits clears the automatic switch. Returns atMax.
	bool UpdateAtMax(const CartoConfig& cfg, float dist, float dMax) {
		if (dMax <= 0.0f || dist < 0.0f) {
			atMax = false;
			return false;
		}
		atMax = dist >= dMax * (atMax ? cfg.leave : cfg.enter);
		return atMax;
	}
	bool UpdateAtMax(float dist, float dMax) { return UpdateAtMax(config, dist, dMax); }
	bool UpdateAtMax(float dist, float dMax, const CartoConfig& cfg) { return UpdateAtMax(cfg, dist, dMax); }

	// The far view is wanted when forced, toggled on by the player, or at the largest zoom.
	bool Want(bool forced = false) const { return forced || on || atMax; }
};

} // namespace KT1::Core::WorldView

namespace KT1::Core::View {
using WorldView::CartoConfig;
using WorldView::CartoState;
} // namespace KT1::Core::View

namespace KT1 {
using Core::WorldView::CartoConfig;
using Core::WorldView::CartoState;
} // namespace KT1

#endif
