/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StillHide: what other rules ask about units that hide while they stand still. False while the rule is not on.

#ifndef KT1_RULES_STILL_HIDE_API_H
#define KT1_RULES_STILL_HIDE_API_H

#include <cstdint>

namespace KT1::StillHideApi {

bool Hides(int32_t def);      // the def hides while it stands still
bool Hidden(int32_t unit);    // the unit is hidden now
void Fired(int32_t unit);     // the unit has fired a shot

} // namespace KT1::StillHideApi

#endif
