/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: the site check another native system asks (GG.Placement.Check(nil, def, x, y, z, facing)).

#ifndef KT1_RULES_PLACEMENT_API_H
#define KT1_RULES_PLACEMENT_API_H

#include <vector>

#include "Game/KT1/Core/Placement/DepositCells.h"

namespace KT1::Placement {

// whether the structure may not stand there, for any army; false: not a structure, or the rule is off
bool SiteRefused(int def, float x, float z, int facing);
void SetPoints(const std::vector<Core::Placement::Deposit>& points, float cell);   // the resource points (Spring.KT1.Placement.Points)
void GetPoints(std::vector<Core::Placement::Deposit>& points, float& cell);       // as set; the rule off: left as they are
void PaysFeatureEnergy(bool on);
void DropRecords();   // the list records nobody reads

} // namespace KT1::Placement

#endif
