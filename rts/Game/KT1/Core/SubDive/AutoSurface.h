/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sub dive core: when a submarine in auto-surface mode comes up on its own (port 13-006).
// The original surfaces a submerged sub that is told to attack a target none of its weapons can engage from below,
// when the sub's auto-surface mode is on. It does not surface an idle sub.
#ifndef KT1_CORE_SUBDIVE_AUTO_SURFACE_H
#define KT1_CORE_SUBDIVE_AUTO_SURFACE_H

#include <optional>

namespace KT1::Core::SubDive {

// 13-006: command descriptions are saved with each unit. A missing button
// means this unit has no mode, which is distinct from having it switched off.
template<class Buttons>
std::optional<bool> SavedSurfaceMode(const Buttons& buttons, int command) {
	for (const auto* button : buttons) {
		if (button == nullptr || button->id != command || button->params.empty()) continue;
		if (button->params.front() == "1") return true;
		if (button->params.front() == "0") return false;
	}
	return std::nullopt;
}

struct SurfaceAsk {
	bool modeOn = false;        // the auto-surface toggle
	bool submerged = false;     // ordered under water now
	bool attacking = false;     // the current order is an attack on a target
	bool weaponCanHit = false;  // some weapon of the sub can engage that target as it is
};

inline bool SurfacesToAttack(const SurfaceAsk& a) { return a.modeOn && a.submerged && a.attacking && !a.weaponCanHit; }

// port 13-006, PARITY: with the mode off the original's sub does not come up: it drops the attack order it cannot carry out
inline bool DropsAttack(const SurfaceAsk& a) { return !a.modeOn && a.submerged && a.attacking && !a.weaponCanHit; }

}

#endif
