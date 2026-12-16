/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: the site check another native system asks (GG.Placement.Check(nil, def, x, y, z, facing)).

#ifndef KT1_RULES_PLACEMENT_API_H
#define KT1_RULES_PLACEMENT_API_H

#include <functional>
#include <vector>

#include "Game/KT1/Core/Placement/DepositCells.h"

struct Command;
class CUnit;

namespace KT1::Placement {

// whether the structure may not stand there, for any army; false: not a structure, or the rule is off
bool SiteRefused(int def, float x, float z, int facing);
// Same-team frame, including a site temporarily unblocked for passing units.
const CUnit* SharedFrame(int def, int team, float x, float z, int facing);
// BLD-005 R5/R6: retain the normal model radius outside KT1 placement or when no footprint correction is needed.
float ConstructionRadius(int def, int facing, float dx, float dz, float dy, float modelRadius);
// BLD-004 R3, R4: the core drops a build order whose site is blocked at its start time; a structure in the way (of any
// army) is the refusal "overlaps structure". True: refused and recorded; false: no structure, or the rule is off
bool StartBlocked(int def, int builder, int team, float x, float z, int facing);
void SetPoints(const std::vector<Core::Placement::Deposit>& points, float cell);   // the resource points (Spring.KT1.Placement.Points)
void GetPoints(std::vector<Core::Placement::Deposit>& points, float& cell);       // as set; the rule off: left as they are
void PaysFeatureEnergy(bool on);
void DropRecords();   // the list records nobody reads
// BLD-001 v13 R2: the build order, queued by a builder of the team that skip does not name, whose site the structure would
// overlap (the same kind on the same spot: an assist, not an overlap); nullptr: none. The player's placement check only
const ::Command* OverQueuedSite(int def, float x, float z, int facing, int team, const std::function<bool(int)>& skip);

} // namespace KT1::Placement

#endif
