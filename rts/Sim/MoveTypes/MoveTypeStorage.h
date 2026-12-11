/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef MOVETYPE_STORAGE_H
#define MOVETYPE_STORAGE_H

#include <cstddef>

// KT1 header fan-out (docs/engine/HEADER-FANOUT.md P1): the size of CUnit::amtMemBuffer, fixed here so that Unit.h does
// not include the move type headers. A change to a move type then recompiles only its own users, not every file that
// includes Unit.h. MoveTypeFactory.cpp static_asserts that each move type fits; raise this when one outgrows it.
// Sizes on 2026-12-11: CGroundMoveType 640, CSupComGroundMoveType 1416 (03-120 stay-in-water members),
// CSupComAirMoveType 584 (alignment 8); buffer raised from 1408.
static constexpr size_t MOVETYPE_BUFFER_BYTES = 1424;
static constexpr size_t MOVETYPE_BUFFER_ALIGN = 16;

#endif
