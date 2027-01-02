/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The order of what is drawn on the overview map inside DrawInMiniMap: a lower layer is drawn first and lies underneath.
#ifndef KT1_CORE_HUD_MARKS_MAP_LAYERS_H
#define KT1_CORE_HUD_MARKS_MAP_LAYERS_H

namespace KT1::Core::HudMarks {

inline constexpr int MAP_UNITS_LAYER = -58;                     // DESIGN: models, fog and unit icons (IconsWidget.cpp)
inline constexpr int MAP_LINES_LAYER = -65;     // DESIGN: shore and contour lines: part of the ground, under all of those and the ping rings (-59)

} // namespace KT1::Core::HudMarks

#endif
