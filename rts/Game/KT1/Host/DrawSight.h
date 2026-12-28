/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: whether the viewer sees a place, for draw code (what Spring.IsPosInLos tells an unsynced gadget about its own
// ally team; DrawView.h has no such read). No Sim/ include here.

#ifndef KT1_HOST_DRAWSIGHT_H
#define KT1_HOST_DRAWSIGHT_H

#include <string>
#include <string_view>

#include "System/float3.h"

class CProjectile;

namespace KT1::DrawSight {

// the point is in the local ally team's vision (IntelCoverage, as for units: hills do not block it), or its water vision for a
// point under water; true with a full view.
// For a place on the ground, not a thing in the water, give a height of 0 or more.
bool PosSeen(float x, float y, float z);
// Current movement layer for an already visible model. Empty if gone.
std::string_view MovementLayer(int unitID);
// the unit is on the layer Sub or Seabed, which only water vision sees; false for one that is gone
bool UnderWater(int unitID);
// the same for one ally team, whoever the viewer is (no full view); a team that is none: false
bool PosSeenBy(int allyTeam, const float3& pos);
// a projectile or effect particle: always of the ally team's own side or when always visible, else by PosSeenBy at its place or
// the next step's, a beam at either end
bool ProjectileSeenBy(int allyTeam, const CProjectile& p);
// the same for its model, trail and particles: those of the ally team's own side are not drawn off the map (RR-5). The far-view
// mark of an own shot is: that goes by ProjectileSeenBy. An effect layer that never asks is not put to this (kt1DrawnToItsEnd)
bool ProjectileShownBy(int allyTeam, const CProjectile& p);
// something of the viewer's own side at this place: a model in the playable area, an effect that asks for sight on the map
bool OwnShown(const float3& pos, bool model);
// Ground recon for the viewer only: 0 unknown, 1 explored, 2 current vision.
int ReconAt(float x, float z);
// the same of the radar (a full view: true)
bool PosInRadar(float x, float y, float z);
// the name of a team's leading player, or "team N"
std::string LeaderName(int team);

} // namespace KT1::DrawSight

#endif
