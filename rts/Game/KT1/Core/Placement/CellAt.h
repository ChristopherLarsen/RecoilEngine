/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Which map cell a position falls in, limited to the map while it is still a float. Turning a float past the range of int into
// an int has no defined answer: x86 gives the most negative number (cell 0), ARM the largest (the last cell), so limiting
// afterwards put one far point in two different cells and the two machines' games parted (long game b, 25 December 2026).
// Header only, no engine include.

#ifndef KT1_CORE_PLACEMENT_CELL_AT_H
#define KT1_CORE_PLACEMENT_CELL_AT_H

namespace KT1::Core::Placement {

// cell: the position in cells (elmos over the cell size). For every value an int can hold this equals
// std::clamp(int(cell), first, last); a value that is no number gives the first cell
constexpr int CellAt(float cell, int first, int last) {
	return cell > float(first) ? (cell < float(last) ? int(cell) : last) : first;
}

} // namespace KT1::Core::Placement

#endif
