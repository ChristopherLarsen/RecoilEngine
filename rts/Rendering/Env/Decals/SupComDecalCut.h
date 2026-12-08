/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

/* SupCom (RND-005 v2 R13): the fade fraction of the per-decal cut-off. A Lua decal with a cut-off (user data 0 y) starts fading at
 * fade x its cut-off and is not drawn at the cut-off (GroundDecalsVertProg.glsl, uniform cutFade). Set by Spring.KT1.Decals.SetFade. Draw only.
 * KT1 (RND-006 v4 R3 to R5, owner 2026-12-06): a decal whose user data 0 z is above 0.5 measures its cut-off against the camera zoom
 * distance (`zoom`, uniform cutZoom) instead of its own distance to the camera; KT1 FxDecals marks its decals so, and the engine's
 * tread tracks and structure plates take their cut-offs (and the tracks their lifetime) from the tables below, filled by KT1. */
#ifndef SUPCOM_DECAL_CUT_H
#define SUPCOM_DECAL_CUT_H

#include <vector>

namespace SupComDecalCut {
	inline constexpr float DEFAULT_FADE = 0.25f;   // PARITY (RND-005 v2 R13; G0-FARVIEW r2 decal_fade)
	inline float fade = DEFAULT_FADE;
	// KT1 zoom gate (owner 2026-11-27: decals are not drawn beyond the closest zoom levels): while true the ground decal pass is skipped;
	// the decals stay (new ones are still made and aged). Set by Spring.KT1.Decals.SetHidden from unsynced Lua, and by KT1 ViewSettings
	// only with mod option decal_zoom_gate=1 (owner 2026-12-06: off by default, per-decal cut-offs instead). Draw only.
	inline bool hidden = false;
	// DESIGN (owner 2026-12-07, "Cap treads"): at most this many live tread tracks in view are drawn, the nearest ones. Draw only.
	inline constexpr int TREAD_CAP = 500;
	// the camera zoom distance, elmos, of this frame (KT1 ViewSettings); below 0: none known, the decal's own camera distance is used
	inline float zoom = -1.0f;
	// by unit def id (KT1 FxDecals, RND-006 R4): a tread track's cut-off, elmos (0: none), and its lifetime, seconds (0: the engine's)
	inline std::vector<float> trackCut, trackLife;
	// by unit def id (KT1 ViewSettings, RND-006 R5): a structure plate's cut-off, elmos (0: none)
	inline std::vector<float> plateCut;
	// RND-006 R5: no plate under a unit on or under water (set while KT1 ViewSettings runs)
	inline bool plateLandOnly = false;

	inline float Of(const std::vector<float>& table, int defId) {
		return (defId >= 0 && defId < static_cast<int>(table.size())) ? table[defId] : 0.0f;
	}
}

#endif
