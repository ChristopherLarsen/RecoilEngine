/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 ShotFollower: the per-shot steps (LUA-FREE D05; the GameFrame of LuaRules/Gadgets/gfx_shots.lua). One call per sim
// step: the shots are adopted, those the viewer may see are banded and capped, and each lays its ribbons, puffs, wake,
// bodies and glow. Every decision is Core/ShotFollower's.

#include "Game/KT1/Draw/ShotFollower/ShotMesh.h"
#include "Game/KT1/Draw/ShotFollower/ShotTrackParts.h"
#include "Game/KT1/Draw/FxCommon/FxLog.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/ShotFollower/FarShots.h"

namespace KT1::ShotFollower {

namespace Parts {
namespace {
constexpr float WAVER_SECOND_RATE = 2.3f;     // DESIGN (gfx_shots.lua Waver): the flicker's second, unrelated rate
constexpr float GOLDEN = 0.6180339f;          // DESIGN: spreads the pulse phases of consecutive ids
constexpr float HEAD_MIN_LENGTH = 0.001f;    // DESIGN: the ribbon shader's minimum span for a front taper

bool Has(uint16_t flags, uint16_t bit) { return (flags & bit) != 0; }
void Set(uint16_t& flags, uint16_t bit, bool on) { flags = static_cast<uint16_t>(on ? flags | bit : flags & ~bit); }

bool HasLayers(const ShotRecipe& r) {
	return !r.muzzle.empty() || !r.land.empty() || !r.unit_hit.empty() || !r.fragments.empty()
		|| !r.water.empty() || !r.underwater.empty() || !r.air.empty();
}

// the recipe of a shot's weapon; NO_KEY: not followed
Core::Fx::RosterKey RecipeKey(const FollowerConfig& config, std::span<const Core::Fx::WeaponFx* const> weapons, int32_t def) {
	if (def < 0 || def >= static_cast<int32_t>(weapons.size()) || weapons[def] == nullptr) return Core::Fx::NO_KEY;
	const Core::Fx::RosterKey key = weapons[def]->look;
	return key < config.recipes.size() ? key : Core::Fx::NO_KEY;
}

// the weapon's own ribbon width over its recipe's; 1: the recipe's
float WidthScale(const ShotRecipe& r, std::span<const Core::Fx::WeaponFx* const> weapons, int32_t def) {
	if (def < 0 || def >= static_cast<int32_t>(weapons.size()) || weapons[def] == nullptr) return 1.0f;
	const float own = weapons[def]->width;
	return own > 0.0f && r.ribbon.w0 > 0.0f ? own / r.ribbon.w0 : 1.0f;
}

// Existing step sample for bodies, puffs, bands and impact extrapolation. Ribbon points use the actual render endpoints.
Vec3 PointOf(const Core::Fx::ShotSample& m) { return Sub(m.pos, m.vel); }

Slot Adopt(Ctx& c, const ShotIn& shot, Core::Fx::RosterKey key) {
	ShotTracks& t = c.s.tracks;
	const Slot slot = t.shots.Add(shot.projectile);
	if (slot == Core::DenseIndex::NONE) return slot;
	const Core::Fx::ShotSample& m = *shot.sample;
	const ShotRecipe& r = c.in.config.recipes[key];
	t.weaponDef[slot] = m.weaponDef;
	t.owner[slot] = m.owner;
	t.recipe[slot] = key;
	uint16_t flags = 0;
	Set(flags, TrackFlag::Enemy, m.ownerAllyTeam < 0 || m.ownerAllyTeam != c.in.allyTeam);
	Set(flags, TrackFlag::New, HasLayers(r));
	t.flags[slot] = flags;
	t.pos[slot] = PointOf(m);
	t.prevPos[slot] = m.preFramePos;
	t.prevTime[slot] = c.in.simNow;
	t.ribbonStep[slot] = t.checkAt[slot] = t.since[slot] = c.in.step;
	t.phase[slot] = shot.projectile;
	t.wakeTime[slot] = -1.0f;
	return slot;
}

// Sight may change on any step. Only the more expensive owner lookup is polled.
void Look(Ctx& c, const FollowWorld& world, Slot slot, const Core::Fx::ShotSample& m) {
	ShotTracks& t = c.s.tracks;
	uint16_t& flags = t.flags[slot];
	const bool enemy = Has(flags, TrackFlag::Enemy);
	Set(flags, TrackFlag::InLos, !enemy || Core::Fx::Sees(m.seen, c.in.allyTeam, c.in.fullView));
	if (c.in.step < t.checkAt[slot]) return;
	t.checkAt[slot] = c.in.step + Core::Rate::Every(c.in.config.track.check_every_s);
	Set(flags, TrackFlag::OwnerIcon,
		t.owner[slot] >= 0 && world.ownerIcon != nullptr && world.ownerIcon(world.ctx, t.owner[slot]));
}

// PARITY (faf-re CEfxEmitter.cpp:610-650): an emitter with EmitIfVisible and CreateIfVisible false is made and drawn without a sight test.
// The shot's other parts stop as at a lost sight.
void TakeUnseen(Ctx& c, const ShotIn& shot, Slot slot) {
	ShotTracks& t = c.s.tracks;
	uint16_t& flags = t.flags[slot];
	t.pos[slot] = PointOf(*shot.sample);
	t.vel[slot] = shot.sample->vel;
	Set(flags, TrackFlag::Ribbon, false);
	Set(flags, TrackFlag::Unseen, true);
	Set(flags, SEEN, true);
}

// drawn again: as a shot first seen, but of the same look and with its stream unbroken
Slot Reappear(Ctx& c, const ShotIn& shot, Slot slot) {
	ShotTracks& t = c.s.tracks;
	const Core::Fx::RosterKey key = t.recipe[slot];
	const float width = t.width[slot];
	const Plan::PathState path = t.path[slot];
	const int32_t since = t.since[slot];
	const uint16_t kept = t.flags[slot] & (TrackFlag::InLos | TrackFlag::OwnerIcon);
	RemoveTrack(c.s, shot.projectile);
	slot = Adopt(c, shot, key);
	if (slot == Core::DenseIndex::NONE) return slot;
	t.width[slot] = width;
	t.path[slot] = path;
	t.since[slot] = since;
	t.flags[slot] |= kept;
	return slot;
}

// adopts or updates one shot of the step; true: the viewer sees it and it joins the plan
bool Take(Ctx& c, const ShotIn& shot, std::span<const Core::Fx::WeaponFx* const> weapons, const FollowWorld& world) {
	if (shot.sample == nullptr) return false;
	ShotTracks& t = c.s.tracks;
	const Core::Fx::ShotSample& m = *shot.sample;
	Slot slot = t.shots.SlotOf(shot.projectile);
	if (slot != Core::DenseIndex::NONE && (shot.fresh || t.weaponDef[slot] != m.weaponDef || t.owner[slot] != m.owner)) {
		// A reused id must never join an old trail or inherit its owner's sight privileges.
		RemoveTrack(c.s, shot.projectile);
		slot = Core::DenseIndex::NONE;
	}
	if (slot == Core::DenseIndex::NONE) {
		const auto key = shot.commanderLook < c.in.config.recipes.size() ? shot.commanderLook : RecipeKey(c.in.config, weapons, m.weaponDef);
		if (key == Core::Fx::NO_KEY) return false;
		slot = Adopt(c, shot, key);
		if (slot == Core::DenseIndex::NONE) return false;
		t.width[slot] = WidthScale(c.in.config.recipes[key], weapons, m.weaponDef);
	}
	const ShotRecipe& r = c.in.config.recipes[t.recipe[slot]];
	Look(c, world, slot, m);
	const bool enemy = Has(t.flags[slot], TrackFlag::Enemy);
	const bool sighted = Plan::Visible(enemy, Has(t.flags[slot], TrackFlag::InLos), c.in.fullView);
	FollowerStats& stats = c.s.stats;
	if (enemy) ++stats.enemy;
	if (!sighted) ++stats.fogged;
	if (!sighted || !shot.drawn) {
		// back in sight it starts anew; its ribbon fades by itself
		if (!r.EmitsUnseen()) RemoveTrack(c.s, shot.projectile);
		else TakeUnseen(c, shot, slot);
		return false;
	}
	if (Has(t.flags[slot], TrackFlag::Unseen)) slot = Reappear(c, shot, slot);
	if (slot == Core::DenseIndex::NONE) return false;
	uint16_t& flags = t.flags[slot];
	if (enemy) ++stats.enemySeen;
	const Vec3 at = PointOf(m);
	Set(flags, CROSSED, t.pos[slot].y > 0.0f && at.y <= 0.0f);
	Set(flags, SURFACED, t.pos[slot].y <= 0.0f && at.y > 0.0f);
	t.pos[slot] = at;
	t.vel[slot] = m.vel;
	t.drawFrom[slot] = m.preFramePos;
	t.drawTo[slot] = m.pos;
	// Lua plans before projectile movement. The display snapshot is published after it.
	if (r.prim.on) SamplePrim(t.prim[slot], c.in.step, shot.projectile, m.preFramePos, m.preFrameVelocity);
	// Drawn orientation, once per sim step (WVFX-RKT-001 v7; never in RebuildPrims, which stays
	// idempotent per draw): prim shots turn toward the sampled displacement, others toward the
	// pre-frame velocity, the first displacement dir. Seeded on first sight, stepped after.
	const Vec3 orientVel = r.prim.on ? t.prim[slot].displacement : m.preFrameVelocity;
	Plan::OrientSample& orient = t.orient[slot];
	if (!orient.seeded) {
		orient = Plan::SeedOrient(shot.projectile, {orientVel.x, orientVel.y, orientVel.z},
			r.rotational_deg_s, r.rotational_range_deg_s);
	} else {
		const Plan::OrientParams params{r.velocity_align, r.stay_upright, r.turn_rate_deg_s};
		Plan::StepOrient(orient.basis, orient.omega, {orientVel.x, orientVel.y, orientVel.z}, params,
			Core::Rate::StepSeconds());
	}
	const bool collapsed = !r.layered && Plan::Collapsed(c.in.overview, Has(flags, TrackFlag::OwnerIcon));
	Set(flags, TrackFlag::Collapsed, collapsed);
	if (collapsed) ++stats.collapsed;
	Set(flags, SEEN, true);
	if (Has(flags, TrackFlag::New)) {     // a pooled look's muzzle: first seen next to its owner
		Set(flags, TrackFlag::New, false);
		if (KT1::FxDraw::LogOn()) {     // the ribbons of this shot, as configured (elmos, seconds)
			const std::pair<const char*, const RibbonPart*> parts[] = {{"ribbon", &r.ribbon}, {"dash", &r.dash}, {"thread", &r.thread}};
			for (const auto& [name, part] : parts)
				if (part->on)
					KT1::FxDraw::LogLine("[FXLOG] sys=ribbon look=%s layer=%s w0=%.3f w1=%.3f life=%.3f length=%.3f cutoff=%.1f blend=%s rgba=%.3f,%.3f,%.3f,%.3f speed=%.3f step=%d",
						r.name.c_str(), name, part->w0, part->w1, part->life, part->length, part->has_cutoff ? part->cutoff : -1.0f,
						part->smoke ? "smoke" : "hot", part->rgba[0], part->rgba[1], part->rgba[2], part->rgba[3],
						std::sqrt(m.vel.x * m.vel.x + m.vel.y * m.vel.y + m.vel.z * m.vel.z), c.in.step);
			KT1::FxDraw::LogLine("[FXLOG] sys=body look=%s layer=prim on=%d body=%d step=%d", r.name.c_str(), int(r.prim.on), int(r.body.on), c.in.step);
		}
		// The engine captured the firing piece before recoil on the active barrel.
		// Never project a late sighting back to a hidden shooter.
		const bool commander = r.name.starts_with("cmdbolt.");
		const Vec3 origin = commander ? m.launchPos : Sub(at, m.vel);
		if ((!commander || (shot.fresh && shot.commanderLook != Core::Fx::NO_KEY))
			&& t.owner[slot] >= 0 && world.ownerNear != nullptr
			&& world.ownerNear(world.ctx, t.owner[slot], commander ? origin : at, c.in.config.plan.muzzleNearOwnerElmos)) {
			c.logLook = r.name.c_str();
			stats.pfxMuzzle += EmitLayers(c, r.muzzle, origin, m.vel, SeedOf(shot.projectile, SALT_MUZZLE), "muzzle");
		}
	}
	return true;
}

// distance band, view depth and whether the ribbon may be drawn, before the cap
Plan::PlanShot Banded(Ctx& c, Slot slot, int32_t projectile) {
	ShotTracks& t = c.s.tracks;
	const ShotRecipe& r = c.in.config.recipes[t.recipe[slot]];
	const Vec3 d = Sub(t.pos[slot], c.in.camPos);
	const Vec3& p = t.pos[slot];
	t.d2[slot] = d.x * d.x + d.y * d.y + d.z * d.z;
	t.depth[slot] = Plan::ViewDepth(p.x, p.y, p.z, c.in.camPos.x, c.in.camPos.y, c.in.camPos.z, c.in.forward.x,
		c.in.forward.y, c.in.forward.z, c.in.detailScale);
	// PARITY (faf-re CEfxTrailEmitter.cpp:71-94, 234-238; CEfxEmitter.cpp:91-99): the original has no bands. Each trail, emitter, beam and
	// model stops at its own cut-off by view depth; so do the parts of a layered look, at every distance as in the near band.
	const Plan::Band band = r.layered ? Plan::BAND_NEAR : Has(t.flags[slot], TrackFlag::Collapsed) ? Plan::BAND_BEYOND
		: Plan::BandOf(c.in.config.plan, t.d2[slot]);
	t.band[slot] = static_cast<uint8_t>(band);
	const bool far = c.in.far && !KT1::FxDraw::LogOn();
	Set(t.flags[slot], TrackFlag::Far, far);
	if (far) {     // beyond every band and collapsed: no body, slug, puffs, wake or glow (FarShots.h)
		t.band[slot] = static_cast<uint8_t>(Plan::BAND_BEYOND);
		Set(t.flags[slot], TrackFlag::Collapsed, true);
		Plan::PlanShot out;
		out.id = projectile;
		out.priority = r.priority;
		out.d2 = t.d2[slot];
		out.want = (c.mode.ribbons || c.mode.keep) && Core::FarShots::KeepsTrail(r.name);
		return out;
	}
	if (KT1::FxDraw::LogOn()) {     // the log records what the look spawns, not what this camera would keep
		t.depth[slot] = 0.0f;
		t.band[slot] = static_cast<uint8_t>(Plan::BAND_NEAR);
	}
	if (r.prim.on) {
		PrimSample& sample = t.prim[slot];
		const Vec3 toCamera = Sub(sample.position, c.in.camPos);
		const float distance = toCamera.x * toCamera.x + toCamera.y * toCamera.y + toCamera.z * toCamera.z;
		sample.band = static_cast<uint8_t>(r.layered ? Plan::BAND_NEAR : Plan::BandOf(c.in.config.plan, distance));
	}
	Plan::PlanShot out;
	out.id = projectile;
	out.priority = r.priority;
	out.d2 = t.d2[slot];
	if (r.ribbon.on) {
		Plan::RibbonTraits traits;
		traits.missile = r.missile;
		traits.flak = r.flak;
		traits.highOnly = static_cast<int8_t>(r.ribbon.full ? 1 : r.high_only);
		traits.essential = CoreOf(r).ribbon;
		traits.layered = r.layered;
		out.want = Plan::Eligible(traits, band, c.mode, Has(t.flags[slot], TrackFlag::Started));
	}
	return out;
}

float MainLife(Ctx& c, Slot slot, const ShotRecipe& r, float heavyK) {
	const float speed = Length(c.s.tracks.vel[slot]) * Core::Rate::StepsPerSecond();
	const float base = Plan::LifeUnderMode(r.ribbon.life, c.mode) * heavyK;
	return Plan::RibbonLife(c.in.config.plan, base, r.ribbon.flight, r.ribbon.length, speed);
}

void Ribbon(Ctx& c, Slot slot, const ShotRecipe& r, bool draw, const Plan::Heavy& heavy) {
	ShotTracks& t = c.s.tracks;
	uint16_t& flags = t.flags[slot];
	t.history[slot] = {};
	const Vec3& pos = t.drawFrom[slot];
	const bool far = Has(flags, TrackFlag::Far);
	const bool coreOut = draw && !far && Plan::CoreOut(r.ribbon.cutoff, r.ribbon.has_cutoff, t.depth[slot]);
	if (coreOut && !r.layered) draw = false;
	Set(flags, TrackFlag::Ribbon, draw);
	Set(flags, TrackFlag::CoreOut, draw && coreOut);
	if (draw) {
		const RibbonPart& part = far ? c.in.config.farTrail : r.ribbon;
		const float life = !far ? MainLife(c, slot, r, heavy.lifeK) : Plan::ExtraLife(c.in.config.plan, part.life, part.flight,
			part.length, Length(t.vel[slot]) * Core::Rate::StepsPerSecond());
		t.life[slot] = life;
		const int32_t points = Plan::PointsFor(*c.caps, static_cast<Plan::Band>(t.band[slot]));
		if (c.in.step - t.ribbonStep[slot] < Plan::StrideSteps(life, points)) return;
		const NamedRibbons* pool = RibbonsOf(c.s, part.look);
		const float length = Length(Sub(pos, t.prevPos[slot]));
		if (pool != nullptr && length > c.in.config.plan.minSegmentElmos) {
			LaySegments(c, slot, r, pos, life, !heavy.noExtras);
			++c.s.stats.segments;
			Set(flags, TrackFlag::Started, true);
		}
		t.u[slot] += length;
	}
	t.prevPos[slot] = pos;     // no ribbon this step: the next one starts here
	t.prevTime[slot] = c.in.simNow;
	t.ribbonStep[slot] = c.in.step;
}

// DESIGN: "torpedo_wake" opts into a submerged track. Other wake pools
// retain the original High-only projection onto the water surface.
constexpr std::string_view TORPEDO_WAKE = "torpedo_wake";

void Wake(Ctx& c, Slot slot, const ShotRecipe& r, std::span<const Core::Fx::WeaponFx* const> weapons) {
	const WakePart& w = r.wake;
	if (!w.on) return;
	ShotTracks& t = c.s.tracks;
	const bool submerged = w.look == TORPEDO_WAKE;
	// Some of the fallback effect classes also serve guns. Check the
	// actual weapon, including when a shot uses a recipe override.
	const int32_t def = t.weaponDef[slot];
	const bool torpedo = def >= 0 && static_cast<size_t>(def) < weapons.size() && weapons[def] != nullptr
		&& weapons[def]->type == Core::Fx::WeaponType::TorpedoLauncher;
	const Vec3 pos = submerged ? t.drawFrom[slot] : t.pos[slot];
	const bool in = (!submerged || torpedo) && c.caps != nullptr && c.caps->scale >= (submerged ? 1 : 2)
		&& c.mode.puffs && t.band[slot] <= Plan::BAND_MID && pos.y < 0.0f && pos.y > -w.max_depth
		&& (w.cutoff <= 0.0f || t.depth[slot] <= w.cutoff);
	if (!in) {
		t.wakeTime[slot] = -1.0f;
		return;
	}
	const TrackConfig& track = c.in.config.track;
	if (t.wakeTime[slot] < 0.0f) {
		t.wake[slot] = pos;
		t.wakeTime[slot] = c.in.simNow;
		t.wakeU[slot] = 0.0f;
	}
	NamedRibbons* pool = RibbonsOf(c.s, w.look);
	const float age = c.in.simNow - t.wakeTime[slot];
	if (pool == nullptr || age < Core::Rate::Seconds(Core::Rate::Every(track.wake_every_s)) - Core::Rate::StepSeconds() / 2)     // DESIGN: half a step of float slack
		return;
	Vec3 from = t.wake[slot], to = pos;
	if (!submerged) from.y = to.y = track.wake_y;
	const float length = submerged ? Length(Sub(to, from)) : std::hypot(to.x - from.x, to.z - from.z);
	KT1::FxDraw::AddSegment(pool->core, {from, t.wakeTime[slot]}, {to, c.in.simNow},
		{w.w0, w.w1, w.life, ColourOf(w.rgba)}, t.wakeU[slot]);
	++c.s.stats.wake;
	t.wake[slot] = pos;
	t.wakeTime[slot] = c.in.simNow;
	t.wakeU[slot] += length;
}

// Complete the gap between the last committed wake point and this draw's
// hull pose. Like the other ribbon heads this has no effect on step state.
void WakeHead(FollowerState& s, Slot slot, const WakePart& w, float fraction, float now) {
	const ShotTracks& t = s.tracks;
	if (t.wakeTime[slot] < 0.0f || w.look != TORPEDO_WAKE) return;
	NamedRibbons* pool = RibbonsOf(s, w.look);
	if (pool == nullptr || pool->head.slots.empty()) return;
	const Vec3 a = t.drawFrom[slot], delta = Sub(t.drawTo[slot], a);
	// Clip a rising round at the crossing even between simulation samples.
	if (delta.y > 0.0f) fraction = std::min(fraction, -a.y / delta.y);
	const Vec3 end = Add(a, Mul(delta, fraction));
	if (Length(Sub(end, t.wake[slot])) <= HEAD_MIN_LENGTH) return;
	// a full pool drops the new head; the living one keeps its slot and its link
	const int index = pool->head.next;
	if (KT1::FxDraw::AddSegment(pool->head, {t.wake[slot], t.wakeTime[slot]}, {end, now},
			{w.w0, w.w1, w.life, ColourOf(w.rgba)}, t.wakeU[slot]) != 0)
		pool->continuations[index] = 0;
}

KT1::FxDraw::BodyLook BodyLookOf(std::string_view name) {
	if (name == "glow") return KT1::FxDraw::BodyLook::Glow;
	if (name == "bomb") return KT1::FxDraw::BodyLook::Bomb;
	return KT1::FxDraw::BodyLook::Capsule;
}

void Body(Ctx& c, Slot slot, const ShotRecipe& r) {
	const BodyPart& b = r.body;
	ShotTracks& t = c.s.tracks;
	if (!b.on || t.band[slot] > Plan::BAND_FAR || (b.cutoff > 0.0f && t.depth[slot] > b.cutoff)) return;
	const Vec3 pos = t.pos[slot];
	const bool under = b.medium == "under";
	if (under && pos.y >= c.in.config.track.under_depth) return;
	const float speed = Length(t.vel[slot]);
	Vec3 dir = speed > 0.001f ? Mul(t.vel[slot], 1.0f / speed) : Vec3{0.0f, 1.0f, 0.0f};   // DESIGN: standing still, up
	const Plan::OrientSample& orient = t.orient[slot];   // the capsule rides the drawn fwd (roll about it is invisible there)
	if (orient.seeded) {
		const Plan::Vec3& f = orient.basis.fwd;
		const float fl = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
		if (fl > 1e-6f)
			dir = {f.x / fl, f.y / fl, f.z / fl};
	}
	float fade = r.layered ? 1.0f : Plan::BodyFade(c.in.config.plan, t.d2[slot]);
	if (under) fade *= Plan::DepthAlpha(c.in.config.plan, pos.y);
	const KT1::FxDraw::BodyLook look = BodyLookOf(b.look);
	// a capsule sits just ahead of the shot's point (the engine draws the flare there), its tail on the flare
	const float ahead = look == KT1::FxDraw::BodyLook::Capsule ? b.length * c.in.config.track.capsule_ahead : 0.0f;
	const Vec3 at = Add(pos, Mul(dir, ahead));
	const float turns = static_cast<float>(t.phase[slot]) * GOLDEN;
	const float width = std::max(b.width, b.min_px * c.in.refPixel * std::sqrt(t.d2[slot]));     // a small shot stays visible
	const float bodyLength = std::max(b.length, width);
	const KT1::FxDraw::BodyInstance body = {{at.x, at.y, at.z, bodyLength}, {dir.x, dir.y, dir.z, width},
		{turns - std::floor(turns), c.mode.pulse ? b.amp : 0.0f, b.pulse, speed}, {b.rgba[0], b.rgba[1], b.rgba[2], b.rgba[3] * fade}};
	if (KT1::FxDraw::AddBody(c.s.bodies[static_cast<int>(look)], body)) ++c.s.stats.bodies;
}

// the post pass's glow source of a near or mid shot
void GlowSource(Ctx& c, Slot slot, const ShotRecipe& r) {
	ShotTracks& t = c.s.tracks;
	if (r.glow_radius <= 0.0f || Plan::BandOf(c.in.config.plan, t.d2[slot]) > Plan::BAND_MID || t.band[slot] > Plan::BAND_MID) return;     // bloom is ours
	if (!r.body.on && !r.ribbon.on) return;
	const float (&colour)[4] = r.body.on ? r.body.rgba : r.ribbon.rgba;
	if (c.s.glows.size() >= c.s.glows.capacity()) return;
	const Vec3& p = t.pos[slot];
	c.s.glows.push_back({p.x, p.y, p.z, r.glow_radius, r.glow_amount, colour[0], colour[1], colour[2]});
}

// the bodies sampled this step and their post-pass glow sources
void Present(Ctx& c, bool writeBodies) {
	ShotTracks& t = c.s.tracks;
	if (writeBodies)
		for (auto& list : c.s.bodies) list.items.clear();
	c.s.glows.clear();
	for (const Plan::PlanShot& p : c.s.plan) {
		const Slot slot = t.shots.SlotOf(p.id);
		const ShotRecipe& r = c.in.config.recipes[t.recipe[slot]];
		if (writeBodies) Body(c, slot, r);
		GlowSource(c, slot, r);
	}
}

// tracks absent from the last step and not ended since are dropped; the rest wait to be seen again
void Sweep(FollowerState& s) {
	ShotTracks& t = s.tracks;
	for (Slot slot = t.shots.Size() - 1; slot >= 0; --slot) {
		if (Has(t.flags[slot], GONE)) RemoveTrack(s, t.shots.IdOf(slot));
	}
	for (uint16_t& flags : t.flags.Live(t.shots)) Set(flags, SEEN, false);
}
} // namespace

float Length(const Vec3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

Ctx MakeCtx(FollowerState& s, const FollowIn& in) {
	const Plan::CapsRow* caps = Plan::CapsFor(in.config.plan, in.scale);
	return {s, in, caps, Plan::MakeMode(in.config.plan, in.setting, in.limiting, caps)};
}

int PuffIndex(std::string_view name) {
	if (name == "smoke") return SMOKE;
	if (name == "glow") return GLOW;
	if (name == "bubble") return BUBBLE;
	return NO_PUFF;
}

KT1::FxDraw::ParticlePool* PuffPoolOf(FollowerState& s, std::string_view name) {
	const int i = PuffIndex(name);
	return i == NO_PUFF ? nullptr : &s.puffs[i];
}

KT1::FxDraw::ParticlePool* LayerPoolOf(FollowerState& s, std::string_view code) {
	for (LayerPool& p : s.layers)
		if (p.code == code) return &p.pool;
	return nullptr;
}

NamedRibbons* RibbonsOf(FollowerState& s, std::string_view look) {
	for (NamedRibbons& n : s.ribbons)
		if (n.look == look) return &n;
	return nullptr;
}

float Waver(const RibbonPart& r, float now) {
	if (r.waver_amp == 0.0f) return 1.0f;
	// two rates: an uneven flicker, not a clean sine
	return 1.0f + r.waver_amp * std::sin(now * r.waver_hz * TAU) * std::sin(now * r.waver_hz * WAVER_SECOND_RATE);
}

namespace {
void LayRibbonSpan(FollowerState& s, const FollowerConfig& config, Slot slot, const ShotRecipe& r,
	const KT1::FxDraw::RibbonPoint& end, float life, bool extras, bool head) {
	const Plan::ShotFollowerConfig& plan = config.plan;
	ShotTracks& t = s.tracks;
	const KT1::FxDraw::RibbonPoint from{t.prevPos[slot], t.prevTime[slot]};
	HistoryWrites& history = t.history[slot];
	const bool continues = head && Length(Sub(end.pos, from.pos)) > HEAD_MIN_LENGTH;
	const auto lay = [&](size_t layer, const RibbonPart& part, float width0, float width1, float partLife) {
		NamedRibbons* pool = RibbonsOf(s, part.look);
		if (pool == nullptr) return;
		const KT1::FxDraw::RibbonStyle style{width0, width1, partLife, ColourOf(part.rgba), part.min_px};
		if (head) {
			const int index = pool->head.next;
			if (KT1::FxDraw::AddSegment(pool->head, from, end, style, t.u[slot]) != 0)
				pool->continuations[index] = continues ? history[layer] : 0;
		} else {
			history[layer] = KT1::FxDraw::AddSegment(pool->core, from, end, style, t.u[slot]);
		}
	};
	if (Has(t.flags[slot], TrackFlag::Far)) {
		const RibbonPart& trail = config.farTrail;
		if (trail.on) lay(0, trail, trail.w0, trail.w1, life);
		return;
	}
	if (!Has(t.flags[slot], TrackFlag::CoreOut)) {
		const float wave = Waver(r.ribbon, head && history[0] != 0 ? from.time : end.time) * t.width[slot];
		lay(0, r.ribbon, r.ribbon.w0 * wave, r.ribbon.w1 * wave, life);
	}
	const bool dashIsShot = CoreOf(r).dash;
	if (!extras && !dashIsShot) return;
	const float speed = Length(t.vel[slot]) * Core::Rate::StepsPerSecond();
	const Plan::Band band = static_cast<Plan::Band>(t.band[slot]);
	const auto parts = std::array{&r.dash, &r.thread};
	for (size_t i = 0; i < parts.size(); ++i) {
		const RibbonPart& part = *parts[i];
		if (!extras && i != 0) break;     // a heavy fight: only a dash that is the shot itself
		if (!part.on || !Plan::PartIn(part.cutoff, part.has_cutoff, t.depth[slot], band, r.tiers, r.layered)) continue;
		lay(i + 1, part, part.w0, part.w1, Plan::ExtraLife(plan, part.life, part.flight, part.length, speed));
	}
}
} // namespace

void LaySegments(Ctx& c, Slot slot, const ShotRecipe& r, const Vec3& to, float life, bool extras) {
	LayRibbonSpan(c.s, c.in.config, slot, r, {to, c.in.simNow}, life, extras, false);
}

void RemoveTrack(FollowerState& s, int32_t projectile) {
	const Core::DenseIndex::Move move = s.tracks.shots.Remove(projectile);
	ForEachColumn(s.tracks, [&move](auto& column) { column.Apply(move); });
}

} // namespace Parts

void ClearFollowerView(FollowerState& s) {
	while (s.tracks.shots.Size() > 0) Parts::RemoveTrack(s, s.tracks.shots.IdOf(s.tracks.shots.Size() - 1));
	for (auto& ribbons : s.ribbons) {
		KT1::FxDraw::ClearRibbons(ribbons.core);
		KT1::FxDraw::ClearRibbons(ribbons.head);
	}
	for (auto& list : s.bodies) list.items.clear();
	s.prims.items.clear();
	for (auto& pool : s.puffs) KT1::FxDraw::ClearPool(pool);
	for (auto& layer : s.layers) KT1::FxDraw::ClearPool(layer.pool);
	s.glows.clear();
}

// KT1 hot
void FollowStep(FollowerState& s, const FollowIn& in, std::span<const ShotIn> shots,
	std::span<const Core::Fx::WeaponFx* const> weapons, const FollowWorld& world) {
	Parts::Ctx c = Parts::MakeCtx(s, in);
	s.puffBudget.SetPerSecond(c.caps != nullptr ? c.caps->puffsPerSecond : 0);
	s.puffBudget.NewStep(in.step);
	Parts::Sweep(s);
	s.plan.clear();
	const size_t scan = std::min(shots.size(), s.order.size());
	for (size_t i = 0; i < scan; ++i) {
		if (!Parts::Take(c, shots[i], weapons, world)) continue;
		s.plan.push_back(Parts::Banded(c, s.tracks.shots.SlotOf(shots[i].projectile), shots[i].projectile));
	}
	for (uint16_t& flags : s.tracks.flags.Live(s.tracks.shots))
		if (!Parts::Has(flags, Parts::SEEN)) Parts::Set(flags, Parts::GONE, true);
	const int32_t n = static_cast<int32_t>(s.plan.size());
	s.stats.shots += static_cast<uint32_t>(n);
	const bool writeBodies = Plan::DueAt(in.step, 0, Core::Rate::Every(in.config.track.body_write_s));
	if (c.caps == nullptr) {     // effects off: nothing new starts; bodies still draw
		for (const Plan::PlanShot& p : s.plan) {
			const Parts::Slot slot = s.tracks.shots.SlotOf(p.id);
			Parts::Set(s.tracks.flags[slot], TrackFlag::Ribbon, false);
			s.tracks.wakeTime[slot] = -1.0f;
		}
		Parts::Present(c, writeBodies);
		return;
	}
	const Plan::PlanResult plan = Plan::Plan(s.plan.data(), n, c.caps, s.order.data());
	const Plan::Heavy heavy = Plan::HeavyFor(in.config.plan, n);
	s.stats.ribbons += static_cast<uint32_t>(plan.drawn);
	s.stats.capped += static_cast<uint32_t>(plan.capped);
	for (const Plan::PlanShot& p : s.plan) {
		const Parts::Slot slot = s.tracks.shots.SlotOf(p.id);
		const ShotRecipe& r = in.config.recipes[s.tracks.recipe[slot]];
		Parts::Ribbon(c, slot, r, p.draw, heavy);
		Parts::EnterWater(c, slot, r);
		Parts::Wake(c, slot, r, weapons);
		if (r.family && c.mode.puffs && s.tracks.band[slot] <= Plan::BAND_MID
			&& !Parts::Has(s.tracks.flags[slot], TrackFlag::Collapsed))
			Parts::FamilyStep(c, slot, r);
		Parts::PuffStreams(c, slot, r);
	}
	for (Parts::Slot slot = 0; slot < s.tracks.shots.Size(); ++slot) {
		const uint16_t flags = s.tracks.flags[slot];
		if (!Parts::Has(flags, TrackFlag::Unseen) || !Parts::Has(flags, Parts::SEEN)) continue;
		Parts::Banded(c, slot, s.tracks.shots.IdOf(slot));
		Parts::PuffStreams(c, slot, in.config.recipes[s.tracks.recipe[slot]]);
	}
	Parts::Present(c, writeBodies);
}

// Each draw starts the transient head pools again. The last laid point and all emission state stay at the sampled step.
void RebuildRibbonHeads(FollowerState& s, const FollowerConfig& config, float stepFraction, float now) {
	for (NamedRibbons& n : s.ribbons) {
		for (int i = 0; i < n.head.used; ++i) KT1::FxDraw::SetRibbonAhead(n.core, n.continuations[i], 0.0f);
		KT1::FxDraw::ClearRibbons(n.head);
	}
	const ShotTracks& t = s.tracks;
	const bool extras = !Plan::HeavyFor(config.plan, static_cast<int32_t>(s.plan.size())).noExtras;
	for (const Plan::PlanShot& p : s.plan) {
		const Parts::Slot slot = t.shots.SlotOf(p.id);
		if (slot == Core::DenseIndex::NONE) continue;
		if (t.wakeTime[slot] >= 0.0f)
			Parts::WakeHead(s, slot, config.recipes[t.recipe[slot]].wake, stepFraction, now);
		if (!Parts::Has(t.flags[slot], TrackFlag::Ribbon)
			|| Parts::Has(t.flags[slot], TrackFlag::CoreOut))
			continue;
		const Vec3 from = t.drawFrom[slot];
		const Vec3 to = Parts::Add(from, Parts::Mul(Parts::Sub(t.drawTo[slot], from), stepFraction));
		Parts::LayRibbonSpan(s, config, slot, config.recipes[t.recipe[slot]], {to, now}, t.life[slot], extras, true);
	}
	// If the head ring wrapped, only the still-drawn heads can take ownership of a history cap.
	for (NamedRibbons& n : s.ribbons)
		for (int i = 0; i < n.head.used; ++i) {
			const KT1::FxDraw::RibbonSegment& h = n.head.slots[i];
			KT1::FxDraw::SetRibbonAhead(n.core, n.continuations[i],
				Parts::Length({h.p1t[0] - h.p0t[0], h.p1t[1] - h.p0t[1], h.p1t[2] - h.p0t[2]}));
		}
}

void RebuildPrims(FollowerState& s, const FollowerConfig& config, float stepFraction) {
	s.prims.items.clear();
	if (s.prims.max <= 0) return;
	const ShotTracks& t = s.tracks;
	constexpr float MOVING = 1e-3f;   // DESIGN (gfx_shots.lua Prims): a still projectile has no direction to draw
	for (const Plan::PlanShot& shot : s.plan) {
		const Parts::Slot slot = t.shots.SlotOf(shot.id);
		if (slot == Core::DenseIndex::NONE || Parts::Has(t.flags[slot], TrackFlag::Collapsed)) continue;
		const PrimPart& prim = config.recipes[t.recipe[slot]].prim;
		if (!Parts::CanDrawPrim(prim) || Mesh::Has(t.weaponDef[slot])) continue;   // a loaded mesh replaces the slug
		const PrimSample& sample = t.prim[slot];
		if (sample.step < 0 || sample.band > Plan::BAND_FAR) continue;
		if (prim.cutoff > 0.0f && t.depth[slot] > prim.cutoff) continue;   // its own cut-off, scaled by the detail option
		const float speed = Parts::Length(sample.displacement);
		if (speed <= MOVING) continue;
		Vec3 dir = Parts::Mul(sample.displacement, 1.0f / speed);   // fallback: the instant displacement dir
		const Vec3 upRef = std::fabs(dir.y) > 0.95f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
		Vec3 side{dir.y * upRef.z - dir.z * upRef.y, dir.z * upRef.x - dir.x * upRef.z, dir.x * upRef.y - dir.y * upRef.x};
		const float sideLen = Parts::Length(side);
		side = sideLen > 1e-6f ? Parts::Mul(side, 1.0f / sideLen) : Vec3{1.0f, 0.0f, 0.0f};
		const Plan::OrientSample& orient = t.orient[slot];   // stored fwd and side, stepped in Take only
		if (orient.seeded) {
			const Plan::Vec3& f = orient.basis.fwd;
			const float fl = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
			if (fl > 1e-6f) {
				dir = {f.x / fl, f.y / fl, f.z / fl};
				const Plan::Vec3 sp = Plan::SideOf(orient.basis);
				const float spl = std::sqrt(sp.x * sp.x + sp.y * sp.y + sp.z * sp.z);
				if (spl > 1e-6f)
					side = {sp.x / spl, sp.y / spl, sp.z / spl};
			}
		}
		const Vec3 centre = Parts::Add(sample.position, Parts::Mul(sample.displacement, stepFraction));
		if (static_cast<int32_t>(s.prims.items.size()) >= s.prims.max) break;
		s.prims.items.push_back({{centre.x, centre.y, centre.z, prim.length}, {dir.x, dir.y, dir.z, prim.radius},
			{side.x, side.y, side.z, 0.0f}, {prim.rgba[0], prim.rgba[1], prim.rgba[2], 1.0f}});
	}
}

// removes what has run out; the system destroys those stains' ground decals before the call
void ExpireStains(FollowerState& s, float now) {
	std::erase_if(s.stains, [now](const Stain& stain) { return stain.until <= now; });
}

// A frame handed to the Lua follower must not replay its pending marks on a later native draw.
void DiscardPendingStains(FollowerState& s) {
	std::erase_if(s.stains, [](const Stain& stain) { return stain.decal == -1; });
}

} // namespace KT1::ShotFollower
