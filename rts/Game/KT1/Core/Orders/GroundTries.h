/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// PARITY:MOVE-ATK-1 ground attack tries, engine-free. In the original a weapon counts its shots at an ordered ground
// point; once it reaches the blueprint's AttackGroundTries (3 by default) and another command is queued, the attack
// gives way. With nothing queued it fires on until stopped. Planes follow the same rule.

namespace KT1::Core::Orders {

constexpr int GROUND_TRIES = 3;

// a shot at a point: counts on while the point stays the same, starts again at 1 for a new point, 0 when not ground
inline void CountGroundShot(int& shots, float& x, float& z, bool ground, float px, float pz) {
	if (!ground) { shots = 0; return; }
	const float dx = px - x, dz = pz - z;
	if (shots == 0 || dx * dx + dz * dz > 1.0f) { shots = 0; x = px; z = pz; }
	++shots;
}

// the shots already counted at this point
inline int GroundShotsAt(int shots, float x, float z, float px, float pz) {
	const float dx = px - x, dz = pz - z;
	return (dx * dx + dz * dz <= 1.0f) ? shots : 0;
}

inline bool GroundAttackGivesWay(int shots, int tries, bool nextQueued) { return nextQueued && shots >= tries; }

// out of reach of the point on the ground: drive on, set out again (stopped in range, then pushed out of it), or end, for the order behind it waits
// and the way to the point failed or ended short. Without an order behind it, and while a longer gun has tries left (`fires`), it stands as before
enum class GroundWay { GoOn, SetOut, End };
constexpr GroundWay GroundWayNext(bool driving, bool failed, bool endedAtPoint, bool fires, bool orderBehind) {
	if (driving || fires) return GroundWay::GoOn;
	if (!failed && !endedAtPoint) return GroundWay::SetOut;
	return orderBehind ? GroundWay::End : GroundWay::GoOn;
}

} // namespace KT1::Core::Orders
