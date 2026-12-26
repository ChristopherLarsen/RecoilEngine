/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef MOVETYPE_STORAGE_H
#define MOVETYPE_STORAGE_H

#include <cstddef>

// KT1 header fan-out (docs/engine/HEADER-FANOUT.md P1): the size of CUnit::amtMemBuffer, fixed here so that Unit.h does
// not include the move type headers. A change to a move type then recompiles only its own users, not every file that
// includes Unit.h. MoveTypeFactory.cpp static_asserts that each move type fits; raise this when one outgrows it.
// Sizes on 2026-11-29: CGroundMoveType 640, CSupComGroundMoveType 1096, CSupComAirMoveType 584 (alignment 8).
static constexpr size_t MOVETYPE_BUFFER_BYTES = 2304;   // CSupComGroundMoveType 2088 with the place beside a gap and the corridor lane (gcc, 2026-12-25); CSupComGroundMoveType 1928 with the pressed unit's kept look (gcc, 2026-12-23); 1672 with MO2a's two fields (gcc, 2026-12-23); 03-068 + 03-121 + 03-119 + 03-023 + 03-064 grew CSupComGroundMoveType to about 1536 (03-023 1472 + 03-064 hover lean 64)
static constexpr size_t MOVETYPE_BUFFER_ALIGN = 16;

#endif
