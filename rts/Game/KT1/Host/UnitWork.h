/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: the work a unit is doing, for the progress bar (port 18-143). Kept out of DrawView.h, which many units include.
#pragma once

namespace KT1 {

// factory production (the unit being built) or a capture in progress against this unit; done in (0, 1); false: none
bool UnitWorkProgress(int id, float& done);

}  // namespace KT1
