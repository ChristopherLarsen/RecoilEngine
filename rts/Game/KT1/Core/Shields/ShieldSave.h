/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core: what a saved game keeps (LUA-FREE H06 pattern). No engine include.
//
// Saved: every shield, the decay override, the flights with the bubbles each is inside, the blasts, the blasts by shooter and
// the blast count. Not saved: defs and values (rebuilt at Start), directBy and spillBy (read in their own step only), the notes
// (drained each call). Refused: ids out of range or order, a def without a shield, a cut chunk.

#ifndef KT1_CORE_SHIELDS_SHIELDSAVE_H
#define KT1_CORE_SHIELDS_SHIELDSAVE_H

#include "Game/KT1/Core/Registry/SaveLists.h"
#include "Game/KT1/Core/Shields/ShieldBook.h"

namespace KT1::Core::Shields {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: bump when what SaveShields writes changes (v2: Shield::opened)
constexpr uint32_t MIN_SAVE_VERSION = 1;   // DESIGN: the oldest read

void SaveShields(const ShieldState& state, const ShieldBook& book, Registry::Writer& w);
bool LoadShields(ShieldState& state, ShieldBook& book, int32_t maxUnits, Registry::Reader& r, uint32_t version = SAVE_VERSION);

} // namespace KT1::Core::Shields

#endif
