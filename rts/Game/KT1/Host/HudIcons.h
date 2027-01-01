/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: a unit kind's or a unit's picture in the native HUD panels: the icon lexicon's markup, else the engine's icon image.

#ifndef KT1_HOST_HUD_ICONS_H
#define KT1_HOST_HUD_ICONS_H

#include <string>

namespace KT1::HudIcons {

float ContactRadius(int unit);                  // on-screen pixels, zero if not drawn
float IconRadius(int unit);                     // any drawn icon, on-screen pixels, zero if not drawn (DS-000020)

std::string Lexicon(int def, int px);             // the lexicon's markup, empty: none
std::string Corner(int def, int picture, int level, bool bulkhead);       // the strategic icon over a picture that wide; level: option buildstrategic
std::string OfUnit(int unit, int px);             // with the unit's live badges
std::string ImagePath(int def);                             // original definition icon, even under the strategic overlay
std::string Image(int def, const std::string& attributes);   // the engine's icon file as an img, empty: no file

} // namespace KT1::HudIcons

#endif
