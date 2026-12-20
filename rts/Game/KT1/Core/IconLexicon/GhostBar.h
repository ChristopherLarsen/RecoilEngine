/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the life bar of a structure ghost (an enemy structure the army remembers under fog, out of sight now).
// PARITY: the original draws a ghost with its life bar and build fraction as they were when the army last saw it. The
// values come from the intel memory's record (frozen when sight was lost), never from the live unit: no info leak.
// No engine include; the drawer is Draw/UnitBars/BarInstance.cpp, tested in Test/IconLexicon/GhostBarTest.cpp.

#ifndef KT1_CORE_ICON_LEXICON_GHOST_BAR_H
#define KT1_CORE_ICON_LEXICON_GHOST_BAR_H

#include "Game/KT1/Core/Intel/IntelMemoryCore.h"

namespace KT1::Core::UnitBars {

struct GhostBar {
	bool show = false;
	float health = 0.0f, maxHealth = 0.0f;   // as last seen
	float build = -1.0f;                     // 0..1 below 1: under construction when last seen; below 0: no build row
};

// record: the army's memory of the structure; inSightNow: the army sees the unit now (its live bar draws instead).
// Our live bars show at full health too (PARITY:BAR-VIS), so a full-health ghost shows its bar as well.
inline GhostBar GhostBarOf(const IntelMemory::Record& record, bool inSightNow) {
	GhostBar bar;
	if (inSightNow || !record.snapshot || !(record.maxHealth > 0.0f)) return bar;   // no snapshot: never seen with health
	bar.show = true;
	bar.health = record.health;
	bar.maxHealth = record.maxHealth;
	if (record.build >= 0.0f && record.build < 1.0f) bar.build = record.build;
	return bar;
}

} // namespace KT1::Core::UnitBars

#endif
