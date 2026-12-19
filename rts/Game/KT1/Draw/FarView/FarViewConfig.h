/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FarView: its config.
// Engine-free. Values: game-build game/data/kt1/ (full labels there). The members hold the defaults, each
// with its source label.

#ifndef KT1_FARVIEW_CONFIG_H
#define KT1_FARVIEW_CONFIG_H

#include <string>

#include "Game/KT1/Data/Schema.h"

namespace KT1 {

struct FarViewConfig {
	float switchHeight = 4000.0f;   // DESIGN: camera height (or zoom) where the far view begins
	float hysteresis = 0.05f;       // DESIGN: band below the switch before the full view returns
	int grid = 128;                 // DESIGN: mesh cells per map side
	float refreshS = 0.5f;          // DESIGN: seconds between mesh height refreshes while far
	int refreshFrames = 0;          // DESIGN: not a JSON key: the .lua config's drawn frames between refreshes (0: refreshS)   // KT1 lint: allow frame-literal a count of drawn frames
	float waterLevel = 0.0f;        // DESIGN: the engine's water plane
	float waterColor[4] = {0.10f, 0.22f, 0.32f, 0.0f};   // DESIGN: tint below water; a = 0 keeps the image's water
	float brightness = 1.0f;        // DESIGN: multiplier on the baked image
	std::string texture;            // DESIGN: "" = the map's minimap image; else a game-archive image
	bool carto = true;              // DESIGN: the far view takes the cartographic look; false = the baked image
	bool autoSwitch = true;         // DESIGN: switch by zoom
	bool realGround = true;         // PARITY (terrain-look-zoom): the automatic far view draws the real terrain shader, as the original does at every zoom; false = the baked image
	float rampDark[3] = {0.31f, 0.63f, 0.21f};   // DESIGN: dark end of the height ramp (a per-map ramp still wins)
	float rampLight[3] = {0.99f, 0.99f, 0.98f};   // DESIGN: light end of the height ramp
	float contourStep = 0.0476f;      // DESIGN: contour spacing as a share of the height range (21 bands)
	float edgeGain = 16.8f;         // DESIGN: sharpness of a contour line
	bool drawModels = true;         // DESIGN (owner 2026-11-27; RND-005 withdrawn): the cartographic frame draws unit and feature meshes
	bool drawFx = true;             // DESIGN: projectiles, particles and ground flashes draw in the far view
	float fxCutoff = -1.0f;         // DESIGN: a value > 0 culls effects past this view depth
	float weaponCutoff = -1.0f;     // DESIGN: the same for weapon projectiles

	void Describe(Data::Schema& s) {
		s.Field("switch_height", switchHeight);
		s.Field("hysteresis", hysteresis, Data::Between(0, 0.5f));
		s.Field("grid", grid, Data::Between(8, 512));
		s.Field("refresh_s", refreshS, Data::AtLeast(0));
		s.Field("water_level", waterLevel);
		s.Field("water_color", waterColor);
		s.Field("brightness", brightness);
		s.Field("texture", texture);
		s.Field("cartographic", carto);
		s.Field("auto_switch", autoSwitch);
		s.Field("real_ground", realGround);
		s.Field("ramp_dark", rampDark);
		s.Field("ramp_light", rampLight);
		// the double nearest 0.0098, not the engine's float literal: a file may say exactly 0.0098
		s.Field("contour_step", contourStep, Data::AtLeast(static_cast<double>(98) / 10000));
		s.Field("contour_edge_gain", edgeGain);
		s.Field("draw_models", drawModels);
		s.Field("draw_fx", drawFx);
		s.Field("fx_cutoff", fxCutoff);
		s.Field("weapon_cutoff", weaponCutoff);
	}
};

} // namespace KT1

#endif
