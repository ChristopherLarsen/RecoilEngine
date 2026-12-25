/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: the site check another native system asks (GG.Placement.Check(nil, def, x, y, z, facing)).

#ifndef KT1_RULES_PLACEMENT_API_H
#define KT1_RULES_PLACEMENT_API_H

#include <functional>
#include <vector>

#include "Game/KT1/Core/Placement/DepositCells.h"

struct Command;
class CFeature;
class CUnit;

namespace KT1::Placement {

// whether the structure may not stand there, for any army; false: not a structure, or the rule is off
bool SiteRefused(int def, float x, float z, int facing);
// BLD-002 v3, for the placement preview: the order's own answer about the map edge and the ground, as its reason text; "": it
// may stand there, it is no structure, or the rule is off. Says nothing of units or deposits
const char* GroundRefusal(int def, float x, float z, int facing);
// Same-team frame, including a site temporarily unblocked for passing units.
const CUnit* SharedFrame(int def, int team, float x, float z, int facing);
// BLD-004 R3, R4: the core drops a build order whose site is blocked at its start time; a structure in the way (of any
// army) is the refusal "overlaps structure". True: refused and recorded; false: no structure, or the rule is off
bool StartBlocked(int def, int builder, int team, float x, float z, int facing);
// RR-13: a factory's build spot is taken: its army's idle units on it go to the nearest free spots outside the factory
void StepAside(const CUnit& factory, int def, float x, float z);
// RR-13: an idle unit, of any army, still stands where the factory's next unit goes; false: none, or the rule is off
bool PadHeld(const CUnit& factory, int def, float x, float z);
// BP1b: at the start of a build order, before the walk: true: a structure, its props are this rule's; next: the one to
// reclaim now, the nearest to the builder that obstructs the footprint, else nullptr. PARITY: CUnitMobileBuildTask.cpp:345-411, 463-468
bool ClearsSite(int def, int builder, int team, float x, float z, int facing, CFeature*& next);
// BLD-005 R7: the structure's skirt (its place rectangle) at the build position; false: not a structure, or the rule is off
bool SiteSkirt(int def, float x, float z, int facing, float& x1, float& z1, float& x2, float& z2);
// BLD-005 R7: where a mobile builder at (bx, bz) with a half box (hx, hz) stands to build the structure: the free spot
// nearest it in the first ring round the site, its box clear of the skirt grown by one square. (cx, cz): the ring centre
// on the builder's grid. isFree(x, z): the caller's ground test. false: not a structure, the rule is off, or nothing free
bool StandSpot(int def, float x, float z, int facing, float cx, float cz, float hx, float hz, float bx, float bz,
	const std::function<bool(float, float)>& isFree, float& outX, float& outZ);
void SetPoints(const std::vector<Core::Placement::Deposit>& points, float cell);   // the resource points (Spring.KT1.Placement.Points)
void GetPoints(std::vector<Core::Placement::Deposit>& points, float& cell);       // as set; the rule off: left as they are
void PaysFeatureEnergy(bool on);
void DropRecords();   // the list records nobody reads
// BLD-001 v13 R2: the build order, queued by a builder of the team that skip does not name, whose site the structure would
// overlap (the same kind on the same spot: an assist, not an overlap); nullptr: none. The player's placement check only
const ::Command* OverQueuedSite(int def, float x, float z, int facing, int team, const std::function<bool(int)>& skip);

} // namespace KT1::Placement

#endif
