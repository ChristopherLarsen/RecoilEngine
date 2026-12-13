/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 buff layer on live units (port 13-008): vision, radar, omni, splash and rate of fire.
// Each source (an upgrade set today) hands its whole list of buffs for one unit; the layer sums every source's list
// (Core/Buffs/BuffLayer.h) and sets the unit's values from its def's base: (base + add) * mult.
// Not saved: the applied values live in the unit and its weapons, which are saved; each source hands its list again
// when it recomputes (Abilities::Effects does so from the installed set). A kind no buff has touched is left alone, so
// rules that set these values themselves (commander water vision, still-hide) keep working.
#ifndef KT1_RULES_BUFFS_BUFF_APPLY_H
#define KT1_RULES_BUFFS_BUFF_APPLY_H

#include <cstdint>
#include <span>

#include "Game/KT1/Core/Buffs/BuffLayer.h"

class CUnit;

namespace KT1::Rules::Buffs {

enum Source : int32_t { UPGRADES = 1 };   // DESIGN: who hands buffs

void Set(CUnit& u, Source source, std::span<const Core::Buffs::Buff> buffs);
void Forget(int32_t unit);

}

#endif
