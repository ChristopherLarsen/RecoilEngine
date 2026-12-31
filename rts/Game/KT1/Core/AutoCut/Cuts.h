/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AutoCut Core: what the pictures leave out now, for the drawing code (Host/PictureCuts.h). Values DESIGN.

#ifndef KT1_CORE_AUTO_CUT_CUTS_H
#define KT1_CORE_AUTO_CUT_CUTS_H

namespace KT1::Core::AutoCut {

// what the drawing code leaves out now; the defaults are the player's own settings
struct Cuts {
	int groundTier = 0;         // steps the ground's shader goes down from the player's level of detail
	float shadowMinPx = 0.0f;   // units and wrecks narrower than this cast no shadow; pixels of a 1080 line picture
	float markReach = 1.0f;     // share of the zoom distance up to which ground marks are drawn
	float traces = 1.0f;        // how strongly tracks and scorch marks show; 0: not drawn
	float plates = 1.0f;        // the same of the plates under buildings
	float effectReach = 1.0f;   // share of the distance up to which particles are made
	float animScale = 1.0f;     // times the size on screen under which picture-only animation rests
	bool shadows = true;
	bool operator==(const Cuts&) const = default;
};

} // namespace KT1::Core::AutoCut

#endif
