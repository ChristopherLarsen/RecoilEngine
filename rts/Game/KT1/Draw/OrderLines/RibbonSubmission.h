/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_DRAW_ORDERLINES_RIBBON_SUBMISSION_H
#define KT1_DRAW_ORDERLINES_RIBBON_SUBMISSION_H

#include <cstddef>
#include <cstdint>

namespace KT1::Core::OrderGeom {
class RibbonBook;
}

namespace KT1::OrderLinesRibbons {

// DESIGN: the Lua layer packs 20 floats and four unsigned words of unit instance data.
inline constexpr std::size_t RIBBON_INSTANCE_STRIDE = 24 * 4;

void LogRibbonSubmission(uint32_t draw, unsigned int buffer, const Core::OrderGeom::RibbonBook& book, bool instances);

}

#endif
