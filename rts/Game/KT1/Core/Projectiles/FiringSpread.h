/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: firing randomness (port 06-021). A weapon's data "spread" is the original's
// firing randomness: degrees of arc, drawn per shot with a normal spread. The engine scatters a shot by a
// vector drawn evenly from a ball of radius sprayAngle, so the conversion matches the spread per axis:
// a ball of radius r has a per-axis spread of r / sqrt(5). Script reads and sets the result through the
// weapon state "sprayAngle". Engine-free; the loader passes sin(degrees) in.

#ifndef KT1_CORE_PROJECTILES_FIRINGSPREAD_H
#define KT1_CORE_PROJECTILES_FIRINGSPREAD_H

#include <algorithm>

namespace KT1::Core::Projectiles {

// DESIGN: ball radius per unit of normal per-axis spread (sqrt 5), so the shot cone's spread matches
constexpr float kSpreadBallPerSigma = 2.2360680f;

// whether a weapon's "spread" turns into an angular spray: high-arc shells use it as a ground scatter
// (ProjectileState), a fixed_spread_radius weapon has its own rule (06-110), and a stock sprayAngle wins
inline bool SpreadIsAngular(float spreadDeg, bool highArc, float fixedSpreadRadius, float stockSpray) {
	return spreadDeg > 0.0f && !highArc && fixedSpreadRadius <= 0.0f && stockSpray <= 0.0f;
}

// spray (the engine's ball radius) from sin(spread degrees)
inline float SprayFromSpread(float sinSpread) {
	return std::max(0.0f, sinSpread) * kSpreadBallPerSigma;
}

// port 06-111 (PARITY:units XEL0306 script, OnLostTarget): a launcher marked salvo_stops_on_target_loss cuts
// the rest of its salvo once it has no target; the next shot is the first one skipped
inline bool SalvoStops(bool stopsOnLoss, bool haveTarget) { return stopsOnLoss && !haveTarget; }

// port 06-108 (PARITY:lua DefaultProjectileWeapon, the while-moving randomness): a weapon with a moving spread
// switches only when its unit starts or stops moving, so a value script set in between stays until the next
// switch. movingSpray < 0: no moving spread. Returns the spray to set, or a negative value for no change.
inline float MoveSpreadStep(bool& wasMoving, bool moving, float stillSpray, float movingSpray) {
	if (movingSpray < 0.0f || moving == wasMoving) return -1.0f;
	wasMoving = moving;
	return moving ? movingSpray : stillSpray;
}
// PARITY (2026-12-19, audit-weapon-ballistics G1/G2): the data's firing_randomness (the original's FiringRandomness, degrees) is a
// flat weapon's spread too: an explicit "spread" wins, else firing_randomness; likewise the while-moving value
// (FiringRandomnessWhileMoving) from "spread_moving", else "firing_randomness_moving". Returns degrees, 0 for none.
inline float SpreadDegrees(float spread, float firingRandomness) {
	return spread > 0.0f ? spread : (firingRandomness > 0.0f ? firingRandomness : 0.0f);
}

} // namespace KT1::Core::Projectiles


#endif
