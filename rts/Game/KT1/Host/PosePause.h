/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: units whose moving pieces no one can see take no work in the picture. Nothing synced reads any of this, and the
// match poses every piece as before.
//  KT1PosePauseHidden: a unit no pass draws (out of the picture, an icon) doesn't keep the pose of the step before, which only
//    smooths the picture between two steps. In its first picture back it stands in its pose of now.
//  KT1PosePausePixels: below this size on screen the legs, wheels, rotors, wings, lamps and spinners of a unit stand still
//    on the nearest piece above them that goes on moving (Core/DrawHost/PosePause.h, which also says which pieces of a model may).
#ifndef KT1_HOST_POSE_PAUSE_H
#define KT1_HOST_POSE_PAUSE_H

class CUnit;
class CFeature;

namespace KT1::PosePause {

// main thread, before the unit drawer updates
void Begin();

// the step, one task a unit: does the picture want this unit's earlier pose? If it was kept, or is the pose of now: Kept
bool Wanted(int unitID);
void Kept(int unitID, int frame);

// the drawer, one task a unit
void Drawn(const CUnit* unit, bool drawn);
bool EarlierPose(const CUnit* unit);   // false: only the pose of now is right
bool Still(const CUnit* unit);         // its picture-only pieces stand still
bool Overdue(const CUnit* unit);       // they stood still, and are large enough again

inline void Drawn(const CFeature*, bool) {}
inline bool EarlierPose(const CFeature*) { return true; }
inline bool Still(const CFeature*) { return false; }
inline bool Overdue(const CFeature*) { return false; }

} // namespace KT1::PosePause

#endif
