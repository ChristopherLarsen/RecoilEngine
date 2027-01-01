/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: how far the marks on a unit grow as the camera comes closer (its bars, the selection reticle's lines). No engine include.
// DESIGN (owner 2026-12-26: "zooming in on units also causes the health bars to zoom up to massive scales. We need to limit how
// large these health bars can get"). The original sizes a bar in world units at the unit's depth and has no limit (faf-re
// unit/core/Unit.cpp, ui_LifebarWidth 1.5 map units), so the limit is ours: the marks keep the original's size until the view is
// TALL elmos high at the unit, and stay at that size on screen from there in.

#ifndef KT1_CORE_HUD_MARKS_ZOOM_CAP_H
#define KT1_CORE_HUD_MARKS_ZOOM_CAP_H

#include <algorithm>

namespace KT1::Core::HudMarks {

constexpr float TALL = 180.0f;             // DESIGN: 22.5 map units; the reticle's lines
constexpr float BAR_TALL = 80.0f;          // DESIGN (owner 2027-01-01: "The health bar is too small"): the bars grow until the view is this high
constexpr float WIDEST = 0.15f;            // DESIGN: no bar is wider than this share of the view's height (162 px at 1080, 432 px at 2880)
constexpr float DEEPEST = 0.0125f;         // DESIGN: nor a row of it deeper than this share: a twelfth of that, the default bar's shape

// px one elmo spans, limited; a view height of 0: no limit
inline float CapScale(float pxPerElmo, float viewHeight, float tall = TALL) {
	return viewHeight > 0.0f ? std::min(pxPerElmo, viewHeight / tall) : pxPerElmo;
}
// the share of its world size a mark's line keeps, given the elmos one px spans there
inline float CapShare(float elmosPerPx, float viewHeight) {
	return elmosPerPx > 0.0f ? CapScale(1.0f / elmosPerPx, viewHeight) * elmosPerPx : 1.0f;
}

} // namespace KT1::Core::HudMarks

#endif
