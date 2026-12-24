/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 ShotFollower: a shot that is gone (LUA-FREE D05; PFX.End, Impact, Stain and PFX.Hit of
// LuaRules/Gadgets/gfx_shots.lua): its ribbons reach the end point, then the energy family's hit and the pooled look's
// impact are made there.

#include "Game/KT1/Draw/ShotFollower/ShotTrackParts.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::ShotFollower {
namespace Parts {
namespace {
using KT1::FxDraw::ParticleAdd;

constexpr float IMPACT_LIFT = 2.0f;           // DESIGN (gfx_shots.lua Impact): an impact under the ground is set above it
constexpr float IMPACT_RISE = 4.0f;           // DESIGN: elmos above that point the implosion, ring and release sit
constexpr float WAVE_RISE = 3.0f;             // DESIGN: and the waves
constexpr float RELEASE_UP = 0.6f;            // DESIGN: share of the release's speed upwards
constexpr float RELEASE_DRAG = 1.5f;          // DESIGN
constexpr float STAIN_REACH = 30.0f;     // DESIGN: elmos; higher above the ground, no stain. KT1 lint: allow frame-literal a height in elmos

float Ground(const FollowWorld& world, float x, float z) {
	return world.groundHeight != nullptr ? world.groundHeight(world.ctx, x, z) : 0.0f;
}

ParticleAdd Still(const Vec3& pos, float now, float lead, float life, float size0, float size1, const float (&colour)[4]) {
	ParticleAdd p;
	p.pos = pos;
	p.birth = now + lead;
	p.lead = lead;
	p.life = life;
	p.size0 = size0;
	p.size1 = size1;
	p.color = ColourOf(colour);
	return p;
}

// the ribbons' last stretch, to where the shot ended: only a ribbon drawn at the last step
void Close(Ctx& c, Slot slot, const ShotRecipe& r, const FollowWorld& world) {
	ShotTracks& t = c.s.tracks;
	if ((t.flags[slot] & TrackFlag::Ribbon) == 0 || !r.ribbon.on) return;
	const Vec3 p = t.pos[slot], v = t.vel[slot];
	const Plan::Vec3 end = Plan::EndPoint({p.x, p.y, p.z}, {v.x, v.y, v.z}, c.in.config.plan.endLiftRibbon,
		[&world](float x, float z) { return Ground(world, x, z); });
	const Vec3 to{end.x, end.y, end.z};
	const Vec3 d = Sub(to, t.prevPos[slot]);
	const float min = c.in.config.plan.minEndElmos;
	if (d.x * d.x + d.y * d.y + d.z * d.z < min * min) return;
	const Plan::Heavy heavy = Plan::HeavyFor(c.in.config.plan, static_cast<int32_t>(c.s.plan.size()));
	LaySegments(c, slot, r, to, t.life[slot], !heavy.noExtras);
}

// at most stains_max stains live: the oldest is marked run out (the system destroys its decal, then ExpireStains)
void AddStain(Ctx& c, const Vec3& at, float size, float life) {
	const float now = c.in.simNow;
	const int32_t max = c.in.config.track.stains_max;
	if (max <= 0 || c.s.stains.size() >= c.s.stains.capacity()) return;
	c.s.stains.push_back({at, size, now + life, -1});
	int32_t live = 0;
	for (auto it = c.s.stains.rbegin(); it != c.s.stains.rend(); ++it)
		if (it->until > now && ++live > max) it->until = now;
}

// an energy family's hit: matter falls in, a ring shrinks, the release flies out, waves follow, a stain is left
void Impact(Ctx& c, Slot slot, const ImpactPart& i, const FollowWorld& world) {
	const ShotTracks& t = c.s.tracks;
	const int32_t id = t.shots.IdOf(slot);
	Vec3 at = Add(t.pos[slot], t.vel[slot]);     // one step on: where it ended
	const float ground = Ground(world, at.x, at.z);
	if (at.y < ground) at.y = ground + IMPACT_LIFT;
	const Vec3 high{at.x, at.y + IMPACT_RISE, at.z};
	const float now = c.in.simNow;
	if (i.implode) {
		const Burst& m = i.implosion;
		KT1::FxDraw::Implode(c.s.puffs[GLOW], high, m.radius, m.count, now, m.life, m.s0, m.s1, ColourOf(m.rgba), {},
			static_cast<uint32_t>(id));
	}
	if (i.shrink.life > 0.0f)
		KT1::FxDraw::AddParticle(c.s.puffs[BUBBLE], Still(high, now, 0.0f, i.shrink.life, i.shrink.s0, i.shrink.s1, i.shrink.rgba));
	if (const Burst& m = i.release; m.count > 0) {
		Plan::Lcg random(static_cast<int64_t>(id) * 13 + c.in.step);     // DESIGN (gfx_shots.lua Impact)
		for (int n = 0; n < m.count; ++n) {
			const float u = random.Next() * 2.0f - 1.0f, v = random.Next() * TAU;     // DESIGN: -1 to 1
			const float k = std::sqrt(std::max(0.0f, 1.0f - u * u));
			ParticleAdd p = Still(high, now, m.delay, m.life, m.s0, m.s1, m.rgba);
			p.vel = {k * std::cos(v) * m.speed, std::fabs(u) * m.speed * RELEASE_UP, k * std::sin(v) * m.speed};
			p.drag = RELEASE_DRAG;
			KT1::FxDraw::AddParticle(c.s.puffs[GLOW], p);
		}
		KT1::FxDraw::AddParticle(c.s.puffs[BUBBLE], Still(high, now, m.delay, m.life, m.s0 * 2.0f, m.speed * m.life, m.rgba));     // DESIGN (gfx_shots.lua Impact): the ring starts twice a particle
	}
	for (int n = 0; n < i.waves.count; ++n)
		KT1::FxDraw::AddParticle(c.s.puffs[BUBBLE], Still({at.x, at.y + WAVE_RISE, at.z},
			now, static_cast<float>(n) * i.waves.gap, i.waves.life, i.waves.s0, i.waves.s1, i.waves.rgba));
	if (i.stain_size > 0.0f && ground > 0.0f && at.y - ground < STAIN_REACH)
		AddStain(c, {at.x, ground, at.z}, i.stain_size, i.stain_life);
	++c.s.stats.impacts;
}

// a pooled look's impact by what is at the end point: a unit (its set and fragments), under the water (the
// underwater set at a quarter size), on the water, else the ground; an empty water or underwater set falls back to
// the ground set. Clear of both, the air set where the look has one
void Hit(Ctx& c, Slot slot, const ShotRecipe& r, const FollowWorld& world, Core::Projectiles::EndCause cause) {
	if (r.muzzle.empty() && r.land.empty() && r.unit_hit.empty() && r.fragments.empty() && r.water.empty()
		&& r.underwater.empty() && r.air.empty()) return;
	const ShotTracks& t = c.s.tracks;
	const int32_t id = t.shots.IdOf(slot);
	const Vec3 p = t.pos[slot], v = t.vel[slot];
	const Plan::Vec3 end = Plan::EndPoint({p.x, p.y, p.z}, {v.x, v.y, v.z}, c.in.config.plan.endLiftImpact,
		[&world](float x, float z) { return Ground(world, x, z); });
	const Vec3 at{end.x, end.y, end.z};
	const bool nearUnit = world.unitNear != nullptr && world.unitNear(world.ctx, at, c.in.config.track.unit_hit_radius);
	const float ground = Ground(world, at.x, at.z);
	const bool inAir = !r.air.empty() && (!nearUnit || EndedInPlace(cause)) && EndsInAir(cause, at.y, ground, world.waterLevel, c.in.config.plan.endLiftImpact);
	const bool onUnit = nearUnit && !inAir;
	const HitSurface surface = onUnit ? HitSurface::Unit : inAir ? HitSurface::Air : SurfaceAt(at.y, ground, world.waterLevel);
	c.logLook = r.name.c_str();
	const Vec3 up{0.0f, 1.0f, 0.0f};
	const uint32_t seed = SeedOf(id, SALT_HIT);
	if (surface == HitSurface::Unit)
		c.s.stats.pfxUnit += EmitLayers(c, r.unit_hit, at, up, seed, "unit");
	else if (surface == HitSurface::Air)
		c.s.stats.pfxAir += EmitLayers(c, r.air, at, up, seed, "air");
	else if (surface == HitSurface::Underwater && !r.underwater.empty())
		c.s.stats.pfxUnderwater += EmitLayers(c, r.underwater, at, up, seed, "underwater", UNDERWATER_SCALE);
	else if (surface == HitSurface::Water && !r.water.empty())   // an empty underwater set falls back to land
		c.s.stats.pfxWater += EmitLayers(c, r.water, at, up, seed, "water");
	else
		c.s.stats.pfxLand += EmitLayers(c, r.land, at, up, seed, "land");
	if (onUnit) c.s.stats.pfxFrag += EmitLayers(c, r.fragments, at, Mul(v, -1.0f), SeedOf(id, SALT_FRAGMENT), "frag");
}
} // namespace
} // namespace Parts

// `world.unitNear` must not count the shot's own unit (the system leaves ShotEnd::owner out)
void EndShot(FollowerState& s, const FollowIn& in, const Core::Fx::ShotEnd& end, const FollowWorld& world) {
	const Parts::Slot slot = s.tracks.shots.SlotOf(end.projectile);
	if (slot == Core::DenseIndex::NONE) return;     // not followed, or out of the viewer's sight
	if (s.tracks.owner[slot] != end.owner || (end.weaponDef >= 0 && s.tracks.weaponDef[slot] != end.weaponDef))
		return;   // a delayed end event for an older use of this id
	if ((s.tracks.flags[slot] & TrackFlag::Unseen) != 0) {     // its trail alone was followed
		Parts::RemoveTrack(s, end.projectile);
		return;
	}
	if ((s.tracks.flags[slot] & TrackFlag::Enemy) != 0 && !Core::Fx::Sees(end.seen, in.allyTeam, in.fullView)) {
		Parts::RemoveTrack(s, end.projectile);
		return;
	}
	Parts::Ctx c = Parts::MakeCtx(s, in);
	const ShotRecipe& r = in.config.recipes[s.tracks.recipe[slot]];
	s.tracks.pos[slot] = Parts::Sub(end.pos, end.vel);     // its point at the step it ended in: one step on is the end
	s.tracks.vel[slot] = end.vel;
	Parts::Close(c, slot, r, world);
	if (!end.quiet) {     // DS-000014: a shield stop draws only the shield's own hit (FAF FxImpactShield)
		if (c.mode.puffs && r.impact.on) Parts::Impact(c, slot, r.impact, world);
		Parts::Hit(c, slot, r, world, end.cause);
	}
	Parts::RemoveTrack(s, end.projectile);
}

namespace {
// the strips of a remnant's strike: DESIGN (the game's gamedata/fx_eight.lua REMNANT.beam and RIBBONS)
struct Strip { const char* look; float width, tile; };     // width: elmos; tile: its texture's repeat, elmos
constexpr Strip STRIPS[] = {{"fx8_lightning", 3.4f, 27.0f}, {"fx8_lightning2", 1.8f, 37.0f}};     // DESIGN: two bolts, never in step
constexpr float STRIP_LIFE_S = 0.2f;                       // DESIGN
constexpr float STRIP_RGBA[4] = {0.55f, 0.74f, 1.0f, 1.0f};     // DESIGN: the pale blue of the Hadean models' light
} // namespace

void LayRemnantBeam(FollowerState& s, const FollowIn& in, const Core::Fx::RemnantBeam& beam) {
	constexpr float NO_TIP = 1e6f;  // elmos: the tip is out of any taper's reach
	if (in.setting == Plan::Setting::None || in.scale <= 0.0f) return;
	KT1::FxDraw::Random random;     // a new place on the bolt each time
	random.SeedFrom(static_cast<uint32_t>(beam.unit), static_cast<uint32_t>(in.step));
	for (const Strip& strip : STRIPS) {
		NamedRibbons* pool = Parts::RibbonsOf(s, strip.look);
		if (pool == nullptr) continue;
		const KT1::FxDraw::RibbonWrite bolt = KT1::FxDraw::AddSegment(pool->core, {beam.from, in.simNow}, {beam.to, in.simNow},
			{strip.width, strip.width, STRIP_LIFE_S, Parts::ColourOf(STRIP_RGBA)}, random.Unit() * strip.tile);
		KT1::FxDraw::SetRibbonAhead(pool->core, bolt, NO_TIP);     // no soft front: it is whole to what it struck
	}
}

} // namespace KT1::ShotFollower
