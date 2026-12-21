/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the walk over a footprint's squares in the blocking tests (MoveMath, SupComPathFast). Engine-free.
// DS-000153: every square is visited. The stock walk took every second one, which holds only while no obstacle is a
// single square: a 3x3 footprint tested its four corners and planned straight over a 1x1 structure on its middle row.
// PARITY: OCCUPY_FootprintFits scans the whole footprint rectangle.

#ifndef KT1_CORE_MOVE_FOOTPRINTSTEP_H
#define KT1_CORE_MOVE_FOOTPRINTSTEP_H

namespace KT1::Core::Move {

// the square after `at` on a footprint's row or column
constexpr int NextFootprintSquare(int at) { return at + 1; }

} // namespace KT1::Core::Move

#endif
