/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Toggles: the runtime cap mask and the script bits of a unit. Every call does nothing while rule Toggles is not on.

#ifndef KT1_RULES_TOGGLES_API_H
#define KT1_RULES_TOGGLES_API_H

#include <cstdint>

#include "Game/KT1/Core/Toggles/ToggleCaps.h"

namespace KT1::Toggles {

bool Active();

bool Test(int32_t unit, Core::Toggles::Cap cap);       // the def names the cap
bool Allowed(int32_t unit, Core::Toggles::Cap cap);    // the runtime mask still has it
bool Working(int32_t unit, Core::Toggles::Cap cap);    // shield set=on, the rest clear=on
bool PausedLook(int32_t unit);                         // one of its switches is off (its working sound stops)

// Only definitions without a mode switch should use the general activation
// flag. A custom toggle order updates the saved script bit independently.
inline bool AlternateMode(int32_t unit, bool activated) {
	const auto cap = Core::Toggles::Cap::Weapon;
	return Test(unit, cap) ? Working(unit, cap) : activated;
}

bool ModeWasSet(int32_t unit);   // N45: its weapon mode was changed since it was made

// HUD callers check visibility before reading a live unit. Most slots have
// no mode switch and require no registry lookup.
inline bool SlotVisible(int32_t unit, bool activated, bool disabled, int mode) {
	return Core::Toggles::SlotVisible(disabled, mode, mode >= 0 && AlternateMode(unit, activated));
}

bool Set(int32_t unit, Core::Toggles::Cap cap, bool on);   // the script bit itself; false: refused
bool Toggle(int32_t unit, Core::Toggles::Cap cap);         // flip the script bit
void SyncUpgrades(int32_t unit, uint32_t managed, uint32_t installed);
bool AddCap(int32_t unit, Core::Toggles::Cap cap);
bool RemoveCap(int32_t unit, Core::Toggles::Cap cap);
bool RestoreCaps(int32_t unit);                            // the def's blueprint mask

} // namespace KT1::Toggles

#endif
