/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: the work a unit is doing, for the progress bar (port 18-143). Kept out of DrawView.h, which many units include.
#pragma once

namespace KT1 {

// Allied construction, reclaim or capture. Only readable targets contribute. False when idle.
bool UnitWorkProgress(int id, float& done);

}  // namespace KT1
