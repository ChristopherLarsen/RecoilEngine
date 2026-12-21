/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: whether the viewer sees a place, for draw code (what Spring.IsPosInLos tells an unsynced gadget about its own
// ally team; DrawView.h has no such read). No Sim/ include here.

#ifndef KT1_HOST_DRAWSIGHT_H
#define KT1_HOST_DRAWSIGHT_H

#include <string>

namespace KT1::DrawSight {

// the point is in the local ally team's line of sight, or its water vision for a point under water; true with a full view.
// For a place on the ground, not a thing in the water, give a height of 0 or more.
bool PosSeen(float x, float y, float z);
// Ground recon for the viewer only: 0 unknown, 1 explored, 2 current vision.
int ReconAt(float x, float z);
// the same of the radar (a full view: true)
bool PosInRadar(float x, float y, float z);
// the name of a team's leading player, or "team N"
std::string LeaderName(int team);

} // namespace KT1::DrawSight

#endif
