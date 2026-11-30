/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13: the order ribbons' GLSL (RibbonShader.cpp, generated from hud_orderribbons.lua).

#ifndef KT1_DRAW_ORDERLINES_RIBBON_SHADER_H
#define KT1_DRAW_ORDERLINES_RIBBON_SHADER_H

namespace KT1 {
namespace OrderLinesRibbons {

// the vertex and fragment sources with the %UBO% and //UNIT_DATA marks still in; shadow: the shadow-sampling variant
const char* RibbonVS(bool shadow);
const char* RibbonFS(bool shadow);

} // namespace OrderLinesRibbons
} // namespace KT1

#endif
