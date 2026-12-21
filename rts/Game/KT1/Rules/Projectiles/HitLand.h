/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles: an aircraft's hit volume across landing and take-off (HIT-LAND, docs/parity/hit-detection.md in the
// game repo). The shape choice and the hit_land format are in Core/Projectiles/HitBox.h.

#ifndef KT1_RULES_PROJECTILES_HITLAND_H
#define KT1_RULES_PROJECTILES_HITLAND_H

class CUnit;

namespace KT1::HitLand {

// called by the aircraft move types when their state changes; a unit def without hit_land keeps its volume
void OnAircraftState(CUnit* unit, bool wasLanded, bool landed);

// DS-000112: a landed aircraft is a surface target, not an air one (weapon target categories). Also called at creation:
// an aircraft starts landed
void SyncAirCategory(CUnit* unit, bool landed);

// called by CUnit when it is created, finished or turned back into a nanoframe (HIT-LAND-BUILD)
void OnBuildState(CUnit* unit, bool wasBeingBuilt, bool beingBuilt);

} // namespace KT1::HitLand

#endif
