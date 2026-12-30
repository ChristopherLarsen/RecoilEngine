/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundStance: a ground unit's model against ground that is not level (owner 2026-12-26: a unit does not sink into the ground, and
// none turns to an unrealistic angle). The ground mover sets a unit's place and axes as the original does (SupComGroundMoveType.cpp
// AdjustCornersToWaterLine), which leaves a walker that stands upright with its uphill foot in the ground. After the unit scripts have posed
// the models, this step adds to a walker with separate legs what is missing: each foot lies on the ground under it, and hip and knee bend
// to it (GroundStance.h in Core/Move). Any other model stays as the mover set it: a hull cuts a sharp crest between its corners, as in the
// original (faf-re unit/CUnitMotion.cpp:4631-4668 takes the mean of the four corners alone; ClaudeCoordinator 2026-12-26). The unit's place, axes and collision volume stay as the mover set them.

#ifndef KT1_RULES_GROUND_STANCE_H
#define KT1_RULES_GROUND_STANCE_H

#include <vector>

class CUnit;

namespace KT1::GroundStance {

void Update(CUnit& unit);               // after the unit scripts' tick, for every unit; a function of its pose, place and the ground only
// kt1steplight 128, before Update's walk: sets the feet of all units but cargo and those on another unit's platform, on all threads. Each
// writes only its own pieces and reads only its own state and the ground. By place in the list: 1 done, Update does the rest; null: none are
const std::vector<char>* UpdateAhead(const std::vector<CUnit*>& units);
bool SetsFeet(const CUnit& unit);       // its feet are set here
// a unit whose data keeps it upright but whose model has no legs to set (wheels, tracks, or a body and legs in one mesh). DESIGN: it lies
// on the slope as a tank does. The original keeps it level (StandUpright), with its uphill side in the ground
bool LiesOnSlope(const CUnit& unit);

} // namespace KT1::GroundStance

#endif
