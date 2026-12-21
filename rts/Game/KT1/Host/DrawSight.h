/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: whether the viewer sees a place, for draw code (what Spring.IsPosInLos tells an unsynced gadget about its own
// ally team; DrawView.h has no such read). No Sim/ include here.

#ifndef KT1_HOST_DRAWSIGHT_H
#define KT1_HOST_DRAWSIGHT_H

#include <string>

#include "System/float3.h"

class CProjectile;

namespace KT1::DrawSight {

// the point is in the local ally team's line of sight, or its water vision for a point under water; true with a full view.
// For a place on the ground, not a thing in the water, give a height of 0 or more.
bool PosSeen(float x, float y, float z);
// the same for one ally team, whoever the viewer is (no full view); a team that is none: false
bool PosSeenBy(int allyTeam, const float3& pos);
// a projectile or effect particle: always of the ally team's own side or when always visible, else by PosSeenBy at its place or
// the next step's, a beam only at its far end; one that flies high goes by the air sight above water (DS-000265)
bool ProjectileSeenBy(int allyTeam, const CProjectile& p);
// Ground recon for the viewer only: 0 unknown, 1 explored, 2 current vision.
int ReconAt(float x, float z);
// the same of the radar (a full view: true)
bool PosInRadar(float x, float y, float z);
// the name of a team's leading player, or "team N"
std::string LeaderName(int team);

} // namespace KT1::DrawSight

#endif
