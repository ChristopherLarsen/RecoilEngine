/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// Shared zoom level L0..L7 (KardashevGameBuild docs/engine/ZOOM-TIER-PLAN.md 2b). PRESENTATION ONLY: unsynced code reads
// it; synced code must never read it (PRF-002 R3/R6). Updated once per drawn frame at the start of CGame::Draw.
#pragma once

namespace SupComZoomLevel {
	enum Pass : unsigned {
		Units       = 1u << 0,   // unit models, opaque and alpha
		Features    = 1u << 1,   // feature models, opaque and alpha
		Projectiles = 1u << 2,   // projectile models, sprites and ground flashes
		Particles   = 1u << 3,   // nano particles
		Decals      = 1u << 4,   // ground decals (scars, tracks, build plates)
		Foliage     = 1u << 5,   // grass
		Sky         = 1u << 6,
	};
	constexpr int MAX_LEVEL = 7;
	constexpr int SKIP_FROM = 4;   // icon_zoom: L4 and out

	void Init();                   // reads springsetting SupComZoomSkip (mask of Pass; default 0 = nothing skipped)
	void Update();                 // from the active camera; fires SupComZoomLevelChanged on a change
	int   Get();
	float Dist();
	// PARITY (icons I-1): the visible ground width at the focus, map units of 8 elmos (the original's "zoom"), from the
	// zoom distance and the camera's horizontal field of view; the widest view's (the controller's furthest distance, at
	// this field of view; 0: unknown); the zoom distance at which the view has a width
	float ViewWidth();
	float MaxViewWidth();
	float DistForWidth(float width);
	bool  Skip(Pass p);            // p is in the skip mask and the level is SKIP_FROM or more
	// Per-pass zoom gates (DRAW-ZOOM-MAP): the pass is drawn only at levels <= its max level (springsettings
	// SupComShadowMaxLevel, SupComDecalMaxLevel; default 7 = always drawn). Re-read every drawn frame, so
	// Spring.SetConfigInt takes effect on the next frame.
	bool  ShadowsOff();            // the whole shadow-map pass (terrain, models, projectiles, trees, Lua)
	bool  DecalsOff();             // ground decals: scars, tracks, building plates, Lua decals
	bool  ReflTexOff();            // the per-frame reflection cubemap update (SupComReflTexMaxLevel): the last cubemap is kept
}
