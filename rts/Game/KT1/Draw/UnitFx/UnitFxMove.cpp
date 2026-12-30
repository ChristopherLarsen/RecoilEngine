/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: what moving units leave behind: a ship's bow crest and foam trail, its ripples at rest, a submarine's
// bubbles, a hover craft's spray or dust, a ground vehicle's dust. The pools are fixed, so many units cost no more than
// the nearest max_units of them.

#include <algorithm>
#include <cmath>
#include <string_view>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

using Core::Fx::Locomotion;
namespace DefFlag = Core::Fx::UnitDefFlag;

enum Wading : uint8_t { WadingNone, WadingSurface, WadingUnder, WadingLand };

constexpr float DEEP = -4.0f;          // DESIGN: ground below this is water a unit floats on or under
constexpr float SUBMERGED = -8.0f;     // DESIGN: a unit this far below the water is under it
constexpr float WATER_LIFT = 0.8f;     // DESIGN: elmos over the water a flat square lies
constexpr float LAND_LIFT = 1.5f;      // DESIGN
constexpr float HEADING_SPEED = 0.01f; // DESIGN: elmos a second: only tells the square which way is forward
constexpr float SPRAY_UP = 14.0f;      // DESIGN: elmos a second
constexpr float SPRAY_FALL = -30.0f;   // DESIGN
constexpr float DUST_UP = 4.0f;        // DESIGN
constexpr int SPLASH = 4;              // DESIGN: sprays of a dive or a surfacing
constexpr int HOVER_STRIDE = 2;        // DESIGN: trade a spray pulse for a crest every other bow beat
constexpr float HOVER_LIFE = 0.5f;     // DESIGN: reach the sprite's fade-in knee in 42 ms, overlap the next pulse briefly
constexpr float HOVER_DRAG = 1.5f;     // DESIGN: per second, shed the craft's initial velocity as the arc breaks
constexpr float HOVER_ALPHA = 0.44f;   // DESIGN: cap at the shipped stern opacity, even if a later foam look is brighter

// the steps between two of one unit's, 0: none
bool Due(const MoveLook& look, int32_t step, int32_t unit, int stride = 1) {
	if (look.every_s <= 0.0f) return false;
	const int32_t every = std::max(1, Core::Rate::Every(look.every_s));
	return (step + unit) % (every * stride) == 0;
}

// DESIGN: wheel_1..4 in final/t4_land_mega_a.s3o, local X and Z (model forward).
// Scale with the same loaded radius as the hull. Use one marker per existing dust beat.
Vec3 CrawlerWheel(const SeenUnit& u, float fx, float fz, int32_t beat) {
	constexpr float FILE_RADIUS = 30.417675f;
	struct Wheel { float x, z; };
	constexpr Wheel wheels[] = {{2.9f, 19.6f}, {-5.9f, -14.8f}, {-2.9f, 19.6f}, {5.9f, -14.8f}};
	// Swap each pair on alternate cycles so a half-rate tundra contact can visit both ends.
	const int32_t slot = (beat % 4) ^ ((beat / 4) % 2);
	const Wheel p = wheels[slot];
	const float scale = u.radius / FILE_RADIUS;
	return {u.pos.x + (fx * p.z - fz * p.x) * scale, 0.0f, u.pos.z + (fz * p.z + fx * p.x) * scale};
}

// DESIGN: keep at least half the bow pool available to ships. Inspect it only once on a step requesting hover crests.
int HoverRoom(const KT1::FxDraw::ParticlePool& pool, float now) {
	const auto& ends = pool.ends;
	const int live = static_cast<int>(std::count_if(ends.begin(), ends.end(), [now](float end) { return end > now; }));
	return std::max(0, static_cast<int>(ends.size() / 2) - live);
}

int32_t Put(UnitFxState& s, const Frame& f, const Env& e, Pool pool, const MoveLook& look, const Vec3& at, const Vec3& vel, float scale,
		const Rgb& tint, float gravity = 0.0f, float drag = 0.0f) {
	if (!Made(s, pool)) return -1;
	ParticleAdd p;
	p.pos = at;
	p.vel = vel;
	p.birth = f.time.now;
	p.life = look.life;
	p.size0 = look.size0 * scale;
	p.size1 = look.size1 * scale;
	p.gravity = gravity;
	p.drag = drag;
	p.color = {look.rgb[0] * tint.r, look.rgb[1] * tint.g, look.rgb[2] * tint.b, look.alpha};
	const int32_t slot = KT1::FxDraw::AddParticle(PoolIn(s, pool), p);
	if (slot < 0) return -1;
	switch (pool) {
		case Pool::MoveDust: Count(e, &Counters::moveDust); break;
		case Pool::MoveSpray: Count(e, &Counters::moveSpray); break;
		case Pool::MoveBow: Count(e, &Counters::moveBow); break;
		case Pool::MoveFoam: Count(e, &Counters::moveFoam); break;
		case Pool::MoveRipple: Count(e, &Counters::moveRipple); break;
		case Pool::MoveBubble: Count(e, &Counters::moveBubble); break;
		default: break;
	}
	return slot;
}

// No forward motion left. Hide only our own still-live arcs on the next upload.
// Keep their reservations and lifetime accounting, including the hover limit.
void StopCrests(MoveHistory& h, KT1::FxDraw::ParticlePool& pool, float now) {
	for (const auto& ref : h.crests) {
		const int32_t i = ref.slot;
		if (i < 0 || i >= static_cast<int32_t>(pool.slots.size()) || pool.serials[i] != ref.serial || pool.ends[i] <= now) continue;
		pool.slots[i].color[3] = 0.0f;
		pool.dirtyLo = pool.dirtyHi <= pool.dirtyLo ? i : std::min(pool.dirtyLo, i);
		pool.dirtyHi = std::max(pool.dirtyHi, i + 1);
	}
	h.crests = {};
}

// DESIGN (owner, 2026-12-29): a unit that sets off takes its idle rings with it. They fade over the first half second or so
// of travel, so none stays behind on the water. The same share a second at every step rate.
void FadeRings(MoveHistory& h, KT1::FxDraw::ParticlePool& pool, float now) {
	constexpr float PER_SECOND = 8.0f, GONE = 0.01f;
	const float keep = std::exp(-PER_SECOND * Core::Rate::StepSeconds());
	for (auto& ref : h.rings) {
		const int32_t i = ref.slot;
		if (i < 0) continue;
		if (i >= static_cast<int32_t>(pool.slots.size()) || pool.serials[i] != ref.serial || pool.ends[i] <= now) {
			ref = {};
			continue;
		}
		float& alpha = pool.slots[i].color[3];
		alpha *= keep;
		if (alpha < GONE) {
			alpha = 0.0f;
			ref = {};
		}
		pool.dirtyLo = pool.dirtyHi <= pool.dirtyLo ? i : std::min(pool.dirtyLo, i);
		pool.dirtyHi = std::max(pool.dirtyHi, i + 1);
	}
}

// DESIGN: a fast light ship outruns a stationary arc before it brightens. Move it along the hull axis
// for two bow beats at most. Preserve the original width at every age.
void MovingBow(UnitFxState& s, MoveHistory& h, const Frame& f, const Env& e, const MoveLook& bow, const Vec3& at, float fx, float fz,
		float speed, float scale, const Rgb& tint, float drawFraction) {
	constexpr float DRAG = 1.5f;   // DESIGN: per second, as the short hover crest
	MoveLook crest = bow;
	crest.life = std::min(bow.life, 2.0f * bow.every_s);   // DESIGN: at most two bow beats
	if (crest.life <= 0.0f) return;
	crest.size1 = bow.size0 + (bow.size1 - bow.size0) * std::sqrt(crest.life / bow.life);
	// Advance already spaced old steps along the path. Only the fractional draw offset is counted twice.
	const float t = drawFraction * Core::Rate::StepSeconds();
	const float lead = speed * (1.0f - std::exp(-DRAG * t)) / DRAG;
	const int32_t slot = Put(s, f, e, Pool::MoveBow, crest, {at.x - fx * lead, WATER_LIFT, at.z - fz * lead},
		{fx * speed, 0.0f, fz * speed}, scale, tint, 0.0f, DRAG);
	if (slot < 0) return;
	h.crests[1] = h.crests[0];
	h.crests[0] = {slot, PoolIn(s, Pool::MoveBow).serials[slot]};
}

// A long draw frame replays multiple simulation steps against one Gather.
// Space their births along the visible path. Never backfill through a cut,
// a new unit, a gap in LOS, or an implausible jump.
bool Advance(SeenUnit& u, MoveHistory& h, const Env& e, int32_t step, int32_t drawnStep) {
	const Vec3& v = u.sample->vel;
	const float n = static_cast<float>(drawnStep - step + 1);
	const float reach = u.radius + 2.0f * n * std::hypot(v.x, v.z);   // DESIGN: allow a turn and draw interpolation
	const bool continuous = h.medium != WadingNone && h.step == step - 1 && h.defId == u.defId &&
		std::hypot(u.pos.x - h.pos.x, u.pos.z - h.pos.z) <= reach;
	if (!continuous) {
		h.medium = WadingNone;
		h.surfaceTeam = -1;
		h.restTeam = -1;
		h.crests = {};
		h.rings = {};
	}
	if (step < drawnStep) {
		if (!continuous) return false;
		u.pos.x = h.pos.x + (u.pos.x - h.pos.x) / n;
		u.pos.y = h.pos.y + (u.pos.y - h.pos.y) / n;
		u.pos.z = h.pos.z + (u.pos.z - h.pos.z) / n;
		if (e.world.ground != nullptr) u.groundY = GroundAt(e, u.pos.x, u.pos.z);
		Count(e, &Counters::moveCatchup);
	}
	h.step = step;
	h.defId = u.defId;
	h.pos = u.pos;
	return true;
}

// PARITY (UES0401 Surface02: tt_water_surface02_01/02/03, 10 keys a second): the giant's surfacing effects start with the
// rise and outlast it. Jets at the hull from the first tick, rings on the water from 2.27 s, splashes from 1.31 s that peak
// at 6.1 s and end at 10.8 s. DESIGN: our own sprites, with the spray, ring and bubble looks of the movement pools.
constexpr std::string_view GIANT_SUB = "t4_nav_mega_a";
constexpr float RISE_JET_S = 0.1f;      // DESIGN: seconds between jets
constexpr float RISE_JETS_END = 6.5f;
constexpr float RISE_RINGS_FROM = 2.27f;
constexpr float RISE_END = 10.8f;

float RiseSplash(float t) {
	struct Key { float at, level; };
	constexpr Key keys[] = {{1.31f, 0.0f}, {2.6f, 3.0f / 7.73f}, {6.1f, 1.0f}, {RISE_END, 0.0f}};
	for (int i = 1; i < 4; ++i)
		if (t > keys[i - 1].at && t <= keys[i].at)
			return keys[i - 1].level + (keys[i].level - keys[i - 1].level) * (t - keys[i - 1].at) / (keys[i].at - keys[i - 1].at);
	return 0.0f;
}

void EmitRise(UnitFxState& s, const Frame& f, const Env& e, const MoveRules& rules, const SeenUnit& u, float t, bool under,
		float fx, float fz, float scale) {
	const Rgb white{1.0f, 1.0f, 1.0f};
	const auto around = [&](int32_t beat, float y) {
		const float side = (beat % 2 == 0 ? 1.0f : -1.0f) * u.radius * 0.4f, along = (beat % 4 < 2 ? 0.5f : -0.5f) * u.radius;
		return Vec3{u.pos.x + fx * along - fz * side, y, u.pos.z + fz * along + fx * side};
	};
	MoveLook jet = rules.bubble;
	jet.every_s = RISE_JET_S;
	if (under && t < RISE_JETS_END && Due(jet, f.time.step, u.unit)) {
		// Never above the band's edge: a bubble rises 7.5 elmos in its life and must stay in the water.
		const float y = std::min(u.pos.y + u.height * 0.5f, SUBMERGED);
		Put(s, f, e, Pool::MoveBubble, jet, around((f.time.step + u.unit) / std::max(1, Core::Rate::Every(RISE_JET_S)), y), {0.0f, 3.0f, 0.0f}, scale, white);
	}
	if (const float level = RiseSplash(t); level > 0.0f && Due(rules.spray, f.time.step, u.unit)) {
		MoveLook splash = rules.spray;
		splash.alpha *= level;
		const int32_t beat = (f.time.step + u.unit) / std::max(1, Core::Rate::Every(rules.spray.every_s));
		Put(s, f, e, Pool::MoveSpray, splash, around(beat, WATER_LIFT), {0.0f, SPRAY_UP, 0.0f}, scale * 1.5f, white, SPRAY_FALL);
	}
	// At the surface the ordinary idle ring keeps the same beat.
	if (under && t >= RISE_RINGS_FROM && Due(rules.ripple, f.time.step, u.unit))
		Put(s, f, e, Pool::MoveRipple, rules.ripple, {u.pos.x, WATER_LIFT, u.pos.z}, {fx * HEADING_SPEED, 0.0f, fz * HEADING_SPEED}, scale, white);
}

// Apply the same draft to surface ships through travel, rest and restart.
bool ShipWater(const SeenUnit& u) {
	constexpr float DRAFT = 2.0f; // DESIGN: m3_ship_x3 minimum water depth, elmos
	return u.groundY < DEEP || ((u.def->flags & DefFlag::SurfaceHull) != 0 && u.groundY <= -DRAFT
		&& u.pos.y >= SUBMERGED && u.pos.y < -DEEP);
}

void SelectMovers(UnitFxState& s, const MoveRules& rules, std::span<const SeenUnit> seen, float threshold) {
	s.movers.clear();
	for (int32_t i = 0; i < static_cast<int32_t>(seen.size()); ++i) {
		const SeenUnit& u = seen[i];
		if (u.icon || !u.visible || u.dist > rules.near_dist || u.def == nullptr || u.sample == nullptr) continue;
		// PARITY: lua/sim/Unit.lua DeathThread destroys the idle and movement effects at the blast: a sinking hull rings no water (W013)
		if ((u.sample->flags & (Core::Fx::UnitFlag::Carried | Core::Fx::UnitFlag::Dead)) != 0) continue;
		if ((u.def->flags & (DefFlag::Building | DefFlag::Immobile | DefFlag::CanFly)) != 0 || u.sample->build < 1.0f) continue;
		// Idle land units have no movement look and must not crowd movers out of the cap.
		const auto& v = u.sample->vel;
		const bool wetHover = u.def->loco == Locomotion::Hover && u.groundY < 0.0f && u.pos.y >= SUBMERGED;
		if (!wetHover && !ShipWater(u) && v.x * v.x + v.z * v.z <= threshold * threshold) continue;
		s.movers.push_back(i);
	}
	const int32_t most = std::max(rules.max_units, 0);
	if (static_cast<int32_t>(s.movers.size()) > most) {
		std::nth_element(s.movers.begin(), s.movers.begin() + most, s.movers.end(),
			[&](int32_t a, int32_t b) { return seen[a].dist != seen[b].dist ? seen[a].dist < seen[b].dist : a < b; });
		s.movers.resize(most);
	}
}

}  // namespace

void EmitMovement(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> seen, int32_t drawnStep,
	float drawFraction) {
	const MoveRules& rules = f.config.move;
	const float threshold = Core::Rate::Speed30(rules.min_speed);
	SelectMovers(s, rules, seen, threshold);
	const Rgb white{1.0f, 1.0f, 1.0f};
	int hoverRoom = -1;
	for (const int32_t i : s.movers) {
		SeenUnit u = seen[i];
		if (u.unit < 0 || u.unit >= static_cast<int32_t>(s.motion.size())) continue;
		MoveHistory& history = s.motion[u.unit];
		if (!Advance(u, history, e, f.time.step, drawnStep)) continue;
		const Core::Fx::UnitDefFx& def = *u.def;
		const Vec3& v = u.sample->vel;
		const bool moving = v.x * v.x + v.z * v.z > threshold * threshold;
		if (moving && history.rings[0].slot >= 0) FadeRings(history, PoolIn(s, Pool::MoveRipple), f.time.now);
		const float flat = std::hypot(u.sample->front.x, u.sample->front.z);
		const float fx = flat > 0.0f ? u.sample->front.x / flat : 0.0f, fz = flat > 0.0f ? u.sample->front.z / flat : 1.0f;
		const Vec3 forward{fx * HEADING_SPEED, 0.0f, fz * HEADING_SPEED};
		const float scale = std::clamp(u.radius / std::max(rules.ref_radius, 1.0f), 0.4f, 3.0f);
		const bool hover = def.loco == Locomotion::Hover;
		const bool water = hover ? u.groundY < 0.0f : ShipWater(u);
		const bool under = water && u.pos.y < SUBMERGED;
		const uint8_t now = under ? WadingUnder : (water && (hover || u.pos.y < -DEEP) ? WadingSurface : WadingLand);
		{
			const uint8_t before = history.medium;
			history.medium = now;
			// Only adjacent drawn steps have two observed layers. Never invent an exit on a replay step.
			const bool ashore = before != WadingNone && f.time.step == drawnStep &&
				history.wetTeam >= 0 && history.wetTeam == u.shore.landedTeam;
			history.wetTeam = f.time.step == drawnStep ? u.shore.wetTeam : -1;
			// For a shore exit replace the upward body-depth proxy, which may precede the beach.
			const bool surface = !u.shore.participant && before == WadingUnder && now == WadingSurface;
			// A surfaced sub sits at exactly Y=0. Compare visible committed positions, never orders,
			// interpolated catch-up steps or the later crossing into the bubble band.
			const bool sub = (def.flags & DefFlag::Submarine) != 0;
			const bool observe = sub && f.time.step == drawnStep && u.subTeam >= 0 && water;
			const bool dive = observe && history.surfaceTeam == u.subTeam && history.surfaceSerial == u.subSerial
				&& u.sample->pos.y < 0.0f && u.sample->pos.y >= SUBMERGED;
			if (sub && f.time.step == drawnStep) {
				history.surfaceTeam = observe && u.sample->pos.y == 0.0f ? u.subTeam : -1;
				history.surfaceSerial = u.subSerial;
			}
			// Start from an observed order to rise, never from a depth change over the seabed or a first sight mid-rise.
			if (sub && f.time.step == drawnStep) {
				const bool surfacing = (u.sample->flags & Core::Fx::UnitFlag::Surfacing) != 0;
				if (observe && surfacing && history.restTeam == u.subTeam && history.restSerial == u.subSerial
					&& std::string_view(def.name) == GIANT_SUB) {
					history.riseTeam = u.subTeam;
					history.riseSerial = u.subSerial;
					history.riseStep = f.time.step;
				}
				const bool resting = observe && !surfacing && u.sample->pos.y < SUBMERGED;
				history.restTeam = resting ? u.subTeam : -1;
				history.restSerial = u.subSerial;
				if (resting || dive) history.riseTeam = -1;
			}
			const float risen = static_cast<float>(f.time.step - history.riseStep) * Core::Rate::StepSeconds();
			const bool rising = sub && water && history.riseTeam >= 0 && history.riseTeam == u.subTeam
				&& history.riseSerial == u.subSerial && risen >= 0.0f && risen <= RISE_END;
			if (rising) EmitRise(s, f, e, rules, u, risen, under, fx, fz, scale);
			if (ashore || (surface && !rising) || dive || (!sub && before == WadingSurface && now == WadingUnder)) {
				const Vec3 at{u.pos.x, WATER_LIFT, u.pos.z};
				for (int k = 0; k < SPLASH; ++k) {
					const float side = (k % 2 == 0 ? 1.0f : -1.0f) * u.radius * 0.4f, along = (k < 2 ? 0.5f : -0.5f) * u.radius;
					Put(s, f, e, Pool::MoveSpray, rules.spray, {at.x + fx * along - fz * side, at.y, at.z + fz * along + fx * side},
						{0.0f, SPRAY_UP, 0.0f}, scale * 1.5f, white, SPRAY_FALL);
				}
				Put(s, f, e, Pool::MoveRipple, rules.ripple, at, forward, scale, white);
				// A stationary submarine has already placed its ring, even on an idle beat.
				if (!moving && sub && (surface || (dive && !under))) continue;
			}
		}
		const Vec3 bow{u.pos.x + fx * u.radius, 0.0f, u.pos.z + fz * u.radius};
		const Vec3 stern{u.pos.x - fx * u.radius, 0.0f, u.pos.z - fz * u.radius};
		if (under) {
			if (Due(rules.bubble, f.time.step, moving ? u.unit : u.unit * 5))
				Put(s, f, e, Pool::MoveBubble, rules.bubble, {stern.x, u.pos.y, stern.z}, {0.0f, 3.0f, 0.0f}, scale, white);
		} else if (water && now == WadingSurface) {
			const bool movingBow = (def.flags & (DefFlag::FrigateCrest | DefFlag::DestroyerCrest)) != 0;
			const float ahead = fx * v.x + fz * v.z;
			const bool forwardCrest = !movingBow || (moving && flat > 0.0f && ahead > threshold);
			if (!forwardCrest && f.time.step == drawnStep && history.crests[0].slot >= 0)
				StopCrests(history, PoolIn(s, Pool::MoveBow), f.time.now);
			if (moving) {
				if (!hover && forwardCrest && Due(rules.bow, f.time.step, u.unit)) {
					if (movingBow)
						MovingBow(s, history, f, e, rules.bow, bow, fx, fz, ahead * Core::Rate::StepsPerSecond(), scale, white, drawFraction);
					else
						Put(s, f, e, Pool::MoveBow, rules.bow, {bow.x, WATER_LIFT, bow.z}, forward, scale, white);
					if (hoverRoom > 0) --hoverRoom;
				}
				// Foam needs every sample to join up behind the hull. Spend only an airborne spray slot on a crest.
				if (Due(rules.foam, f.time.step, u.unit))
					Put(s, f, e, Pool::MoveFoam, rules.foam, {stern.x, WATER_LIFT, stern.z}, forward, scale, white);
				if (!hover || !Due(rules.spray, f.time.step, u.unit) || !Made(s, Pool::MoveSpray)) continue;
				if (Due(rules.bow, f.time.step, u.unit, HOVER_STRIDE)) {
					if (hoverRoom < 0) hoverRoom = HoverRoom(PoolIn(s, Pool::MoveBow), f.time.now);
					if (hoverRoom > 0) {
						--hoverRoom;
						MoveLook crest = rules.bow;
						// Keep the proven foam-width cap and stay within the replaced spray's life and opacity.
						crest.size0 = crest.size1 = std::min({rules.foam.size0, rules.foam.size1, crest.size1});
						crest.alpha = std::min({HOVER_ALPHA, rules.foam.alpha, rules.spray.alpha});
						crest.life = std::min({HOVER_LIFE, rules.spray.life, crest.life});
						// A hover craft can slide sideways. The shader uses velocity both to orient and to
						// translate the arc. Start on the leading waterline and leave vertical motion out.
						const float offset = u.radius / std::hypot(v.x, v.z);   // moving requires nonzero planar speed
						const Vec3 at{u.pos.x + v.x * offset, WATER_LIFT, u.pos.z + v.z * offset};
						const float hz = static_cast<float>(Core::Rate::StepsPerSecond());
						Put(s, f, e, Pool::MoveBow, crest, at, {v.x * hz, 0.0f, v.z * hz}, scale, white, 0.0f, HOVER_DRAG);
						continue;
					}
				}
				Put(s, f, e, Pool::MoveSpray, rules.spray, {stern.x, WATER_LIFT, stern.z}, {-fx * 6.0f, SPRAY_UP, -fz * 6.0f},
					scale, white, SPRAY_FALL);
			} else if (Due(rules.ripple, f.time.step, u.unit)) {
				const int32_t slot = Put(s, f, e, Pool::MoveRipple, rules.ripple, {u.pos.x, WATER_LIFT, u.pos.z}, forward, scale, white);
				if (slot >= 0) {
					std::move_backward(history.rings.begin(), history.rings.end() - 1, history.rings.end());
					history.rings[0] = {slot, PoolIn(s, Pool::MoveRipple).serials[slot]};
				}
			}
		} else if (moving && !water && (hover || def.loco == Locomotion::Treads || def.loco == Locomotion::Wheels)) {
			const auto lookup = [&](std::string_view key) -> const MoveLook* {
				for (const DustLook& row : rules.dust_types)
					if (row.biome == key) return &row.look;
				return &rules.dust;
			};
			auto biome = e.world.biomeAt != nullptr ? e.world.biomeAt(e.world.ctx, stern) : e.biome;
			const MoveLook* dust = lookup(biome);
			if (!Due(*dust, f.time.step, u.unit)) continue;
			float y = e.world.ground != nullptr ? GroundAt(e, stern.x, stern.z) : u.groundY;
			if (y < 0.0f) continue;
			const float maxLife = dust->life;
			Vec3 at = stern;
			float drift = -3.0f;   // DESIGN: elmos per second
			if (def.loco == Locomotion::Treads && std::string_view(def.name) == "t4_land_mega_a") {
				// Spend only a permitted stern beat. A wet or disabled wheel drops its turn without a retry.
				if (flat <= 0.0f || u.radius <= 0.0f || e.world.ground == nullptr || maxLife <= 0.0f || dust->alpha <= 0.0f) continue;
				at = CrawlerWheel(u, fx, fz, (f.time.step + u.unit) / Core::Rate::Every(dust->every_s));
				y = GroundAt(e, at.x, at.z);
				if (y < 0.0f) continue;
				if (e.world.biomeAt != nullptr) {
					biome = e.world.biomeAt(e.world.ctx, at);
					dust = lookup(biome);
					if (dust->life <= 0.0f || dust->alpha <= 0.0f || !Due(*dust, f.time.step, u.unit)) continue;
				}
				if (fx * v.x + fz * v.z < 0.0f) drift = -drift;
			}
			at.y = y + LAND_LIFT;
			const Rgb tint = dust == &rules.dust ? DustColour(f, biome) : white;
			MoveLook look = *dust;
			look.life = std::min(maxLife, look.life);   // keep the original lifetime budget across biome boundaries
			Put(s, f, e, Pool::MoveDust, look, at, {fx * drift, DUST_UP, fz * drift}, scale, tint);
		}
	}
}

// PARITY: which units, scale, layers and view width: Display.IdleEffects and MovementEffects of the paired blueprints
// (AeonGroundFX01, AeonGroundFXT1Engineer and T2Engineer, SeraphimGroundFX01 and 02). The original births 20 to 40 short
// flashes a second under the unit. DESIGN: the look is ours, ten soft discs a second that ride with it.
enum class GlowKind : uint8_t { Grey, GreyEngineer, Hadean };
struct HoverGlow { std::string_view name; GlowKind kind; float scale; bool water; };   // water: also over water
constexpr HoverGlow HOVER_GLOWS[] = {
	{"t1_land_scout_y", GlowKind::Grey, 0.75f, false}, {"t1_land_tank_y", GlowKind::Grey, 1.0f, false},
	{"t2_land_aa_y", GlowKind::Grey, 1.15f, false}, {"t2_land_shield_y", GlowKind::Grey, 1.0f, false},
	{"t3_land_assault_c_y", GlowKind::Grey, 1.0f, false}, {"t2_hover_tank_y", GlowKind::Grey, 1.2f, true},
	{"t1_eng_y", GlowKind::GreyEngineer, 1.0f, true}, {"t2_eng_y", GlowKind::GreyEngineer, 1.0f, true},
	{"t3_eng_y", GlowKind::GreyEngineer, 1.0f, true},
	{"t1_land_arty_z", GlowKind::Hadean, 0.6f, true}, {"t3_land_shield_z", GlowKind::Hadean, 1.0f, true},
	{"t1_eng_z", GlowKind::Hadean, 0.55f, true}, {"t2_eng_z", GlowKind::Hadean, 0.75f, true},
	{"t3_eng_z", GlowKind::Hadean, 0.85f, true}, {"t2_hover_tank_z", GlowKind::Hadean, 1.0f, true},
	{"t2_land_aa_z", GlowKind::Hadean, 1.0f, true}, {"t3_land_assault_z", GlowKind::Hadean, 1.0f, true}};

void EmitHoverGlow(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> seen, float drawAge) {
	constexpr float EVERY = 0.1f, LIFE = 0.6f;           // DESIGN: six overlap, so the glow holds steady
	constexpr float NEAR_WIDTH = 80.0f * 8.0f, FAR_WIDTH = 150.0f * 8.0f;   // PARITY: the emitters' LOD cutoffs
	constexpr auto unavailable = Core::Fx::UnitFlag::BeingBuilt | Core::Fx::UnitFlag::Carried | Core::Fx::UnitFlag::Dead;
	if (!e.gates.Open(Gate::Ambient) || f.scale <= 0.0f || !Made(s, Pool::HoverGlow)) return;
	const int32_t every = std::max(1, Core::Rate::Every(EVERY));
	const float hz = static_cast<float>(Core::Rate::StepsPerSecond());
	for (const SeenUnit& u : seen) {
		if ((f.time.step + u.unit) % every != 0 || u.def == nullptr || u.sample == nullptr || u.icon) continue;
		if ((u.def->faction != Core::Fx::Faction::Grey && u.def->faction != Core::Fx::Faction::Hadean)
			|| (u.def->flags & (DefFlag::Building | DefFlag::Immobile | DefFlag::CanFly)) != 0) continue;
		const auto flags = u.sample->flags;
		if ((flags & unavailable) != 0 || u.sample->build < 1.0f) continue;
		if (!f.fullView && (!u.visible || (!u.allied && (flags & Core::Fx::UnitFlag::Cloaked) != 0))) continue;
		const std::string_view name = u.def->name;
		const auto row = std::find_if(std::begin(HOVER_GLOWS), std::end(HOVER_GLOWS), [name](const HoverGlow& g) { return g.name == name; });
		if (row == std::end(HOVER_GLOWS)) continue;
		const bool water = u.groundY < 0.0f;
		if (u.pos.y < SUBMERGED || (water && !row->water)) continue;
		const float cut = row->kind == GlowKind::Hadean ? FAR_WIDTH : NEAR_WIDTH;
		if (e.viewWidthKnown ? Core::MeshDissolve::WidthAt(e.viewWidth, u.pos.x, u.pos.y, u.pos.z) > cut : u.dist > cut) continue;
		// DESIGN: half width at scale 1, colour and strength. The Hadean glow is uneven, as a field that crackles.
		float size = 11.0f, alpha = 0.16f;
		Rgb colour{0.72f, 1.0f, 0.78f};
		if (row->kind == GlowKind::GreyEngineer) {
			size = 9.0f;
			colour = {0.35f, 0.6f, 1.0f};
		} else if (row->kind == GlowKind::Hadean) {
			Reseed(s, Seed::Ambient, u.unit, f.time.step);
			size = 12.0f * (0.85f + 0.3f * s.random.Unit());
			alpha = 0.1f + 0.16f * s.random.Unit();
			colour = {0.51f, 0.6f, 1.0f};
		}
		const Vec3 vel{u.sample->vel.x * hz, u.sample->vel.y * hz, u.sample->vel.z * hz};
		// the unit is placed at draw time and the birth is the step's: start where it was then
		const Vec3 at{u.pos.x - vel.x * drawAge, (water ? WATER_LIFT : u.groundY + LAND_LIFT) - vel.y * drawAge, u.pos.z - vel.z * drawAge};
		Mote(PoolIn(s, Pool::HoverGlow), at, vel, f.time.now, LIFE, size * row->scale, size * row->scale, colour, alpha);
	}
}

} // namespace KT1::UnitFx
