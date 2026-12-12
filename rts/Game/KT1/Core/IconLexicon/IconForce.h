/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: when every unit is an icon whatever the zoom (port leaf 19-053): the far map view or the always-show
// option, both off when icons are switched off. No engine include.

#ifndef KT1_CORE_ICON_ICON_FORCE_H
#define KT1_CORE_ICON_ICON_FORCE_H

#include "HudOptions.h"

namespace KT1::Core::IconLexicon {

inline bool IconsForced(const HudOptions& options, bool farView) { return farView || options.alwaysIcons; }

// the key and the option row flip the same flag; the change counter moves so the set is rebuilt
inline void ToggleAlwaysIcons(HudOptions& options) {
	options.alwaysIcons = !options.alwaysIcons;
	++options.changes;
}

} // namespace KT1::Core::IconLexicon

#endif
