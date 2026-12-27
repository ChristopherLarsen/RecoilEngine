/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ShotFollower: what the follower's files share (ShotTrack.cpp: the step; ShotTrackEmit.cpp: puffs, pooled layers and
// energy families; ShotTrackEnd.cpp: a shot that is gone). Not for others.

#ifndef KT1_SHOT_TRACK_PARTS_H
#define KT1_SHOT_TRACK_PARTS_H

#include <cmath>
#include <string_view>

#include "Game/KT1/Core/Projectiles/EndKind.h"
#include "Game/KT1/Draw/FxCommon/FxRandom.h"
#include "Game/KT1/Draw/ShotFollower/ShotTrack.h"

namespace KT1::ShotFollower::Parts {

using Slot = Core::DenseIndex::Slot;

// flag bits of the follower's own, above the header's TrackFlag range
constexpr uint16_t SEEN = 1u << 15;       // among this step's shots
constexpr uint16_t GONE = 1u << 14;       // absent from them: kept one step for its ShotEnd
constexpr uint16_t CROSSED = 1u << 13;    // went from above the water to under it since the last step
constexpr uint16_t SURFACED = 1u << 12;   // went from under the water to above it since the last step

constexpr float TAU = 6.28318530717958647692f;     // DESIGN: a full turn

enum PuffPool : int { SMOKE = 0, GLOW = 1, BUBBLE = 2, NO_PUFF = -1 };

// the random streams of one shot in one step
// what a pooled hit lands on (PARITY: the original's surface-keyed impact sets)
enum class HitSurface : uint8_t { Land, Water, Underwater, Unit, Air };
constexpr float UNDERWATER_SCALE = 0.25f;   // PARITY: an underwater hit's set is drawn at a quarter size
constexpr float WATER_BAND = 1.0f;          // DESIGN: elmos under the water plane still counted as its surface
// land when the ground is at or above the water plane, else under or on the water by the end point's height
inline HitSurface SurfaceAt(float y, float ground, float waterLevel) {
	if (ground >= waterLevel) return HitSurface::Land;
	return y < waterLevel - WATER_BAND ? HitSurface::Underwater : HitSurface::Water;
}
constexpr float AIR_END_CLEAR = 4.0f;       // DESIGN: elmos over the end point's own lift that count as mid-air, where the cause does not tell
// it ended with nothing struck and no surface met
inline bool EndedInPlace(Core::Projectiles::EndCause cause) {
	return cause == Core::Projectiles::EndCause::InPlace || Core::Projectiles::IsShotDown(cause);
}
// a shot that struck no unit ended in mid-air: by its cause (PARITY: at any height over the ground or the water), else
// clear of the ground, or of the water plane where that is higher
inline bool EndsInAir(Core::Projectiles::EndCause cause, float y, float ground, float waterLevel, float lift) {
	if (cause == Core::Projectiles::EndCause::Surface) return false;
	if (EndedInPlace(cause)) return ground >= waterLevel || y >= waterLevel;
	return y >= (ground > waterLevel ? ground : waterLevel) + lift + AIR_END_CLEAR;
}
enum Salt : uint32_t { SALT_PUFF = 1, SALT_PATH = 2, SALT_ENTER = 3, SALT_MUZZLE = 4, SALT_HIT = 5, SALT_FRAGMENT = 6 };

inline Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 Mul(const Vec3& a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Length(const Vec3& a);
// one seed per shot and kind of emission
inline uint32_t SeedOf(int32_t projectile, Salt salt) { return static_cast<uint32_t>(projectile) * 8u + salt; }
inline KT1::FxDraw::Rgba ColourOf(const float (&c)[4]) { return {c[0], c[1], c[2], c[3]}; }

// what one step's work reads
struct Ctx {
	FollowerState& s;
	const FollowIn& in;
	const Plan::CapsRow* caps;
	Plan::Mode mode;
	const char* logLook = "";     // the effect log's look key (FxLog.h)
};
Ctx MakeCtx(FollowerState& s, const FollowIn& in);

int PuffIndex(std::string_view name);                       // smoke, glow, bubble; NO_PUFF
KT1::FxDraw::ParticlePool* PuffPoolOf(FollowerState& s, std::string_view name);
KT1::FxDraw::ParticlePool* LayerPoolOf(FollowerState& s, std::string_view code);
NamedRibbons* RibbonsOf(FollowerState& s, std::string_view look);

// ShotTrackEmit.cpp
// one puff of a stream at `pos`, made `stepsAgo` steps before this one; `vel` is the shot's, elmos per step; lifeK scales its life
void Puff(Ctx& c, const PuffStream& p, const Vec3& pos, const Vec3& vel, float lifeK, KT1::FxDraw::Random& random,
	float stepsAgo = 0.0f, bool litTrail = false);
void PuffStreams(Ctx& c, Slot slot, const ShotRecipe& r);
void EnterWater(Ctx& c, Slot slot, const ShotRecipe& r);
// a pooled look's muzzle or impact layers, along `dir`
uint32_t EmitLayers(Ctx& c, const std::vector<PoolLayer>& list, const Vec3& pos, const Vec3& dir, uint32_t seed, const char* stage = "",
	float scale = 1.0f);
void FamilyStep(Ctx& c, Slot slot, const ShotRecipe& r);

inline bool CanDrawPrim(const PrimPart& prim) {
	return prim.on && prim.length > 0.0f && prim.radius > 0.0f
		&& std::isfinite(prim.length) && std::isfinite(prim.radius);
}

// Initialization, adoption and removal must update the same columns.
template<class F> void ForEachColumn(ShotTracks& t, F f) {
	f(t.weaponDef); f(t.owner); f(t.recipe); f(t.flags); f(t.pos); f(t.vel);
	f(t.drawFrom); f(t.drawTo); f(t.prim); f(t.orient); f(t.history); f(t.prevPos); f(t.prevTime); f(t.u); f(t.phase);
	f(t.checkAt); f(t.depth); f(t.d2); f(t.band); f(t.life); f(t.ribbonStep); f(t.path); f(t.wake); f(t.wakeTime); f(t.wakeU);
	f(t.width); f(t.since);
}

// ShotTrack.cpp
float Waver(const RibbonPart& r, float now);
// the stretch from the shot's last ribbon point to `to`, the core and (when allowed) the dash and thread
void LaySegments(Ctx& c, Slot slot, const ShotRecipe& r, const Vec3& to, float life, bool extras);
void RemoveTrack(FollowerState& s, int32_t projectile);

} // namespace KT1::ShotFollower::Parts

#endif
