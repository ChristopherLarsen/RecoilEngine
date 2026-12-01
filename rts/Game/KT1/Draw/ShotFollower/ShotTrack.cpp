/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 ShotFollower: the per-shot steps (LUA-FREE D05; the GameFrame of LuaRules/Gadgets/gfx_shots.lua). One call per sim
// step: the shots are adopted, those the viewer may see are banded and capped, and each lays its ribbons, puffs, wake,
// bodies and glow. Every decision is Core/ShotFollower's.

#include "Game/KT1/Draw/ShotFollower/ShotTrackParts.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/Config.h"

namespace KT1::ShotFollower {

Data::Report ReadFollowerConfig(std::optional<std::string_view> text, Data::Strictness strictness, FollowerConfig& target) {
	if (text) return Data::ParseInto(*text, strictness, target);
	Data::Report report;
	report.strictness = strictness;
	report.Error("", "file not found in the game archive");
	return report;
}

Core::Fx::RosterKey WeaponRecipeKey(const FxDraw::KeyTable& keys, const Core::Fx::WeaponFx& weapon) {
	if (weapon.fxClass[0] == 0) return Core::Fx::NO_KEY;
	constexpr const char* FACTIONS[] = {"hum", "ara", "gry", "had"};  // DESIGN: in the order of Core::Fx::Faction
	constexpr const char* TIERS[] = {"s", "m", "l", "xl"};            // DESIGN: in the order of Core::Fx::Tier
	const size_t faction = std::min(static_cast<size_t>(weapon.faction), std::size(FACTIONS) - 1);
	const size_t tier = std::min(static_cast<size_t>(weapon.tier), std::size(TIERS) - 1);
	const std::string name = std::string(weapon.fxClass) + "." + FACTIONS[faction] + "." + TIERS[tier];
	if (weapon.fxVariant[0] != 0) {
		const Core::Fx::RosterKey variant = FxDraw::KeyOf(keys, name + "." + weapon.fxVariant);
		if (variant != Core::Fx::NO_KEY) return variant;
	}
	return FxDraw::KeyOf(keys, name);
}

namespace Parts {
namespace {
constexpr float WAVER_SECOND_RATE = 2.3f;     // DESIGN (gfx_shots.lua Waver): the flicker's second, unrelated rate
constexpr float GOLDEN = 0.6180339f;          // DESIGN: spreads the pulse phases of consecutive ids
constexpr float HEAD_MIN_LENGTH = 0.001f;    // DESIGN: the ribbon shader's minimum span for a front taper

template<class F> void ForEachColumn(ShotTracks& t, F f) {
	f(t.weaponDef); f(t.owner); f(t.recipe); f(t.flags); f(t.pos); f(t.vel);
	f(t.drawFrom); f(t.drawTo); f(t.prim); f(t.history); f(t.prevPos); f(t.prevTime); f(t.u); f(t.phase);
	f(t.checkAt); f(t.depth); f(t.d2); f(t.band); f(t.life); f(t.ribbonStep); f(t.path); f(t.wake); f(t.wakeTime); f(t.wakeU);
}

bool Has(uint16_t flags, uint16_t bit) { return (flags & bit) != 0; }
void Set(uint16_t& flags, uint16_t bit, bool on) { flags = static_cast<uint16_t>(on ? flags | bit : flags & ~bit); }

bool HasLayers(const ShotRecipe& r) {
	return !r.muzzle.empty() || !r.land.empty() || !r.unit_hit.empty() || !r.fragments.empty();
}

// the recipe of a shot's weapon; NO_KEY: not followed
Core::Fx::RosterKey RecipeKey(const FollowerConfig& config, std::span<const Core::Fx::WeaponFx* const> weapons, int32_t def) {
	if (def < 0 || def >= static_cast<int32_t>(weapons.size()) || weapons[def] == nullptr) return Core::Fx::NO_KEY;
	const Core::Fx::RosterKey key = weapons[def]->look;
	return key < config.recipes.size() ? key : Core::Fx::NO_KEY;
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
	Set(flags, TrackFlag::Enemy, m.ownerAllyTeam >= 0 && m.ownerAllyTeam != c.in.allyTeam);
	Set(flags, TrackFlag::New, HasLayers(r));
	t.flags[slot] = flags;
	t.pos[slot] = PointOf(m);
	t.prevPos[slot] = m.preFramePos;
	t.prevTime[slot] = c.in.simNow;
	t.ribbonStep[slot] = t.checkAt[slot] = c.in.step;
	t.phase[slot] = shot.projectile;
	t.wakeTime[slot] = -1.0f;
	return slot;
}

// sight and the owner's icon are asked again every check_every_s
void Look(Ctx& c, const FollowWorld& world, Slot slot, const Core::Fx::ShotSample& m) {
	ShotTracks& t = c.s.tracks;
	if (c.in.step < t.checkAt[slot]) return;
	t.checkAt[slot] = c.in.step + Core::Rate::Every(c.in.config.track.check_every_s);
	uint16_t& flags = t.flags[slot];
	const bool enemy = Has(flags, TrackFlag::Enemy);
	Set(flags, TrackFlag::InLos, !enemy || Core::Fx::Sees(m.seen, c.in.allyTeam, c.in.fullView));
	Set(flags, TrackFlag::OwnerIcon,
		t.owner[slot] >= 0 && world.ownerIcon != nullptr && world.ownerIcon(world.ctx, t.owner[slot]));
}

// adopts or updates one shot of the step; true: the viewer sees it and it joins the plan
bool Take(Ctx& c, const ShotIn& shot, std::span<const Core::Fx::WeaponFx* const> weapons, const FollowWorld& world) {
	if (shot.sample == nullptr) return false;
	ShotTracks& t = c.s.tracks;
	const Core::Fx::ShotSample& m = *shot.sample;
	Slot slot = t.shots.SlotOf(shot.projectile);
	if (slot != Core::DenseIndex::NONE && t.weaponDef[slot] != m.weaponDef) {     // the engine used the id again
		RemoveTrack(c.s, shot.projectile);
		slot = Core::DenseIndex::NONE;
	}
	if (slot == Core::DenseIndex::NONE) {
		const Core::Fx::RosterKey key = RecipeKey(c.in.config, weapons, m.weaponDef);
		if (key == Core::Fx::NO_KEY) return false;
		slot = Adopt(c, shot, key);
		if (slot == Core::DenseIndex::NONE) return false;
	}
	const ShotRecipe& r = c.in.config.recipes[t.recipe[slot]];
	Look(c, world, slot, m);
	uint16_t& flags = t.flags[slot];
	const bool enemy = Has(flags, TrackFlag::Enemy);
	FollowerStats& stats = c.s.stats;
	if (enemy) ++stats.enemy;
	if (!Plan::Visible(enemy, Has(flags, TrackFlag::InLos), c.in.fullView)) {
		++stats.fogged;
		RemoveTrack(c.s, shot.projectile);     // back in sight it starts anew; its ribbon fades by itself
		return false;
	}
	if (enemy) ++stats.enemySeen;
	const Vec3 at = PointOf(m);
	Set(flags, CROSSED, t.pos[slot].y > 0.0f && at.y <= 0.0f);
	t.pos[slot] = at;
	t.vel[slot] = m.vel;
	t.drawFrom[slot] = m.preFramePos;
	t.drawTo[slot] = m.pos;
	// Lua plans before projectile movement. The display snapshot is published after it.
	if (r.prim.on) SamplePrim(t.prim[slot], c.in.step, shot.projectile, m.preFramePos, m.preFrameVelocity);
	const bool collapsed = Plan::Collapsed(c.in.overview, Has(flags, TrackFlag::OwnerIcon) && !r.layered);
	Set(flags, TrackFlag::Collapsed, collapsed);
	if (collapsed) ++stats.collapsed;
	Set(flags, SEEN, true);
	if (Has(flags, TrackFlag::New)) {     // a pooled look's muzzle: first seen next to its owner
		Set(flags, TrackFlag::New, false);
		if (t.owner[slot] >= 0 && world.ownerNear != nullptr
			&& world.ownerNear(world.ctx, t.owner[slot], at, c.in.config.plan.muzzleNearOwnerElmos))
			stats.pfxMuzzle += EmitLayers(c, r.muzzle, Sub(at, m.vel), m.vel, SeedOf(shot.projectile, SALT_MUZZLE));
	}
	return true;
}

// distance band, view depth and whether the ribbon may be drawn, before the cap
Plan::PlanShot Banded(Ctx& c, Slot slot, int32_t projectile) {
	ShotTracks& t = c.s.tracks;
	const ShotRecipe& r = c.in.config.recipes[t.recipe[slot]];
	const Vec3 d = Sub(t.pos[slot], c.in.camera);
	const Vec3& p = t.pos[slot];
	t.d2[slot] = d.x * d.x + d.y * d.y + d.z * d.z;
	t.depth[slot] = Plan::ViewDepth(p.x, p.y, p.z, c.in.camera.x, c.in.camera.y, c.in.camera.z, c.in.forward.x,
		c.in.forward.y, c.in.forward.z, c.in.detailScale);
	const Plan::Band band = Has(t.flags[slot], TrackFlag::Collapsed) ? Plan::BAND_BEYOND
		: Plan::BandOf(c.in.config.plan, t.d2[slot]);
	t.band[slot] = static_cast<uint8_t>(band);
	if (r.prim.on) {
		PrimSample& sample = t.prim[slot];
		const Vec3 toCamera = Sub(sample.position, c.in.camera);
		const float distance = toCamera.x * toCamera.x + toCamera.y * toCamera.y + toCamera.z * toCamera.z;
		sample.band = static_cast<uint8_t>(Plan::BandOf(c.in.config.plan, distance));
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
		traits.essential = r.ribbon.essential;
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
	const bool coreOut = draw && Plan::CoreOut(r.ribbon.cutoff, r.ribbon.has_cutoff, t.depth[slot]);
	if (coreOut && !r.layered) draw = false;
	Set(flags, TrackFlag::Ribbon, draw);
	Set(flags, TrackFlag::CoreOut, draw && coreOut);
	if (draw) {
		const float life = MainLife(c, slot, r, heavy.lifeK);
		t.life[slot] = life;
		const int32_t points = Plan::PointsFor(*c.caps, static_cast<Plan::Band>(t.band[slot]));
		if (c.in.step - t.ribbonStep[slot] < Plan::StrideSteps(life, points)) return;
		const NamedRibbons* pool = RibbonsOf(c.s, r.ribbon.look);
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

// a shallow torpedo's surface wake (High and up)
void Wake(Ctx& c, Slot slot, const ShotRecipe& r) {
	const WakePart& w = r.wake;
	if (!w.on) return;
	ShotTracks& t = c.s.tracks;
	const Vec3 pos = t.pos[slot];
	const bool in = c.caps != nullptr && c.caps->scale >= 2     // DESIGN (shots.lua S.Wake): the top effect row
		&& c.mode.puffs && t.band[slot] <= Plan::BAND_MID && pos.y < 0.0f && pos.y > -w.max_depth;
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
	const Vec3 from = t.wake[slot];
	const float length = std::hypot(pos.x - from.x, pos.z - from.z);
	KT1::FxDraw::AddSegment(pool->core, {{from.x, track.wake_y, from.z}, t.wakeTime[slot]},
		{{pos.x, track.wake_y, pos.z}, c.in.simNow}, {w.w0, w.w1, w.life, ColourOf(w.rgba)}, t.wakeU[slot]);
	++c.s.stats.wake;
	t.wake[slot] = pos;
	t.wakeTime[slot] = c.in.simNow;
	t.wakeU[slot] += length;
}

KT1::FxDraw::BodyLook BodyLookOf(std::string_view name) {
	if (name == "glow") return KT1::FxDraw::BodyLook::Glow;
	if (name == "bomb") return KT1::FxDraw::BodyLook::Bomb;
	return KT1::FxDraw::BodyLook::Capsule;
}

void Body(Ctx& c, Slot slot, const ShotRecipe& r) {
	const BodyPart& b = r.body;
	ShotTracks& t = c.s.tracks;
	if (!b.on || t.band[slot] > Plan::BAND_FAR) return;
	const Vec3 pos = t.pos[slot];
	const bool under = b.medium == "under";
	if (under && pos.y >= c.in.config.track.under_depth) return;
	const float speed = Length(t.vel[slot]);
	const Vec3 dir = speed > 0.001f ? Mul(t.vel[slot], 1.0f / speed) : Vec3{0.0f, 1.0f, 0.0f};   // DESIGN: standing still, up
	float fade = Plan::BodyFade(c.in.config.plan, t.d2[slot]);
	if (under) fade *= Plan::DepthAlpha(c.in.config.plan, pos.y);
	const KT1::FxDraw::BodyLook look = BodyLookOf(b.look);
	// a capsule sits just ahead of the shot's point (the engine draws the flare there), its tail on the flare
	const float ahead = look == KT1::FxDraw::BodyLook::Capsule ? b.length * c.in.config.track.capsule_ahead : 0.0f;
	const Vec3 at = Add(pos, Mul(dir, ahead));
	const float turns = static_cast<float>(t.phase[slot]) * GOLDEN;
	const KT1::FxDraw::BodyInstance body = {{at.x, at.y, at.z, b.length}, {dir.x, dir.y, dir.z, b.width},
		{turns - std::floor(turns), c.mode.pulse ? b.amp : 0.0f, b.pulse, speed}, {b.rgba[0], b.rgba[1], b.rgba[2], b.rgba[3] * fade}};
	if (KT1::FxDraw::AddBody(c.s.bodies[static_cast<int>(look)], body)) ++c.s.stats.bodies;
}

// the post pass's glow source of a near or mid shot
void GlowSource(Ctx& c, Slot slot, const ShotRecipe& r) {
	ShotTracks& t = c.s.tracks;
	if (r.glow_radius <= 0.0f || t.band[slot] > Plan::BAND_MID) return;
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
void LayRibbonSpan(FollowerState& s, const Plan::ShotFollowerConfig& plan, Slot slot, const ShotRecipe& r,
	const KT1::FxDraw::RibbonPoint& end, float life, bool extras, bool head) {
	ShotTracks& t = s.tracks;
	const KT1::FxDraw::RibbonPoint from{t.prevPos[slot], t.prevTime[slot]};
	HistoryWrites& history = t.history[slot];
	const bool continues = head && Length(Sub(end.pos, from.pos)) > HEAD_MIN_LENGTH;
	const auto lay = [&](size_t layer, const RibbonPart& part, float width0, float width1, float partLife) {
		NamedRibbons* pool = RibbonsOf(s, part.look);
		if (pool == nullptr) return;
		const KT1::FxDraw::RibbonStyle style{width0, width1, partLife, ColourOf(part.rgba)};
		if (head) {
			const int index = pool->head.next;
			if (KT1::FxDraw::AddSegment(pool->head, from, end, style, t.u[slot]) != 0)
				pool->continuations[index] = continues ? history[layer] : 0;
		} else {
			history[layer] = KT1::FxDraw::AddSegment(pool->core, from, end, style, t.u[slot]);
		}
	};
	if (!Has(t.flags[slot], TrackFlag::CoreOut)) {
		const float wave = Waver(r.ribbon, head && history[0] != 0 ? from.time : end.time);
		lay(0, r.ribbon, r.ribbon.w0 * wave, r.ribbon.w1 * wave, life);
	}
	if (!extras) return;
	const float speed = Length(t.vel[slot]) * Core::Rate::StepsPerSecond();
	const Plan::Band band = static_cast<Plan::Band>(t.band[slot]);
	const auto parts = std::array{&r.dash, &r.thread};
	for (size_t i = 0; i < parts.size(); ++i) {
		const RibbonPart& part = *parts[i];
		if (!part.on || !Plan::PartIn(part.cutoff, part.has_cutoff, t.depth[slot], band, r.tiers, r.layered)) continue;
		lay(i + 1, part, part.w0, part.w1, Plan::ExtraLife(plan, part.life, part.flight, part.length, speed));
	}
}
} // namespace

void LaySegments(Ctx& c, Slot slot, const ShotRecipe& r, const Vec3& to, float life, bool extras) {
	LayRibbonSpan(c.s, c.in.config.plan, slot, r, {to, c.in.simNow}, life, extras, false);
}

void RemoveTrack(FollowerState& s, int32_t projectile) {
	const Core::DenseIndex::Move move = s.tracks.shots.Remove(projectile);
	ForEachColumn(s.tracks, [&move](auto& column) { column.Apply(move); });
}

} // namespace Parts

namespace {
using KT1::FxDraw::ParticlePoolConfig;

const char* LayerLook(const PoolLayer& spec) {
	return spec.dark != 0.0f ? "smoke" : (spec.stretch ? "spark" : "glow");
}

bool LayerPremultiplied(const PoolLayer& spec) { return spec.dark == 0.0f && !spec.straight; }

// This checks the configured pool. System::PrepareDraw also requires its texture and shader before Ready.
bool LayerPoolMatches(const FollowerState& s, const PoolLayer& spec) {
	if (spec.code.empty() || spec.file.empty() || spec.grid_cols <= 0 || spec.grid_rows <= 0
		|| spec.ramp.size() != KT1::FxDraw::RAMP_KEYS
		|| !std::any_of(spec.ramp.begin(), spec.ramp.end(), [](const RampColour& key) { return key.rgba[3] > 0.0f; })
		|| (spec.dark == 0.0f && spec.gain <= 0.0f))
		return false;
	for (const LayerPool& layer : s.layers) {
		if (layer.code != spec.code) continue;
		const ParticlePoolConfig& c = layer.pool.config;
		return !layer.pool.slots.empty() && c.texture == spec.file && c.look == LayerLook(spec)
			&& c.grid_cols == spec.grid_cols && c.grid_rows == spec.grid_rows
			&& c.premul == LayerPremultiplied(spec) && c.flat == spec.flat && c.spin == spec.spin && c.elong == spec.elong
			&& std::equal(spec.ramp.begin(), spec.ramp.end(), c.ramp.begin(), c.ramp.end(),
				[](const RampColour& key, const KT1::FxDraw::RampKey& bound) {
					return std::equal(std::begin(key.rgba), std::end(key.rgba), std::begin(bound.rgba));
				});
	}
	return false;
}

bool LayerBirths(const PoolLayer& spec) {
	return spec.life[0] > 0.0f && spec.life[1] >= spec.life[0]
		&& spec.size0[0] >= 0.0f && spec.size0[1] >= spec.size0[0]
		&& spec.size1[0] >= 0.0f && spec.size1[1] >= spec.size1[0] && (spec.size0[1] > 0.0f || spec.size1[1] > 0.0f)
		&& !spec.births.empty() && std::all_of(spec.births.begin(), spec.births.end(),
			[](const Birth& birth) { return birth.at_s >= 0.0f && birth.count > 0; });
}

void AddLayerPool(FollowerState& s, const FollowerConfig& c, const PoolLayer& spec) {
	if (Parts::LayerPoolOf(s, spec.code) != nullptr) return;     // layers of one code share a pool
	ParticlePoolConfig config;
	config.max = c.track.layer_pool_max;
	config.look = LayerLook(spec);
	config.texture = spec.file;
	config.grid_cols = spec.grid_cols;
	config.grid_rows = spec.grid_rows;
	config.premul = LayerPremultiplied(spec);
	for (const RampColour& key : spec.ramp)
		config.ramp.push_back({{key.rgba[0], key.rgba[1], key.rgba[2], key.rgba[3]}});
	config.ramp_only = true;
	config.flat = spec.flat;
	config.lift = spec.flat ? 1.0f : 0.0f;     // DESIGN (gfx_shots.lua PFX.Pool)
	config.pull = spec.flat ? 0.0f : 0.5f;     // DESIGN (gfx_shots.lua PFX.Pool)
	config.spin = spec.spin;
	config.elong = spec.elong;
	s.layers.push_back({spec.code, {}});
	KT1::FxDraw::InitPool(s.layers.back().pool, config);
}

// the darkening pools first (they draw before the additive ones)
void InitLayerPools(FollowerState& s, const FollowerConfig& c) {
	s.layers.clear();
	for (const bool dark : {true, false}) {
		const auto add = [&](const std::vector<PoolLayer>& list) {
			for (const PoolLayer& spec : list)
				if ((spec.dark != 0.0f) == dark) AddLayerPool(s, c, spec);
		};
		for (const ShotRecipe& r : c.recipes) {
			add(r.muzzle); add(r.land); add(r.unit_hit); add(r.fragments); add(r.puffs.pfx);
			for (const PuffStream& stream : r.extra_puffs) add(stream.pfx);
		}
	}
}

bool CanDrawPrim(const PrimPart& prim) {
	return prim.on && prim.length > 0.0f && prim.radius > 0.0f
		&& std::isfinite(prim.length) && std::isfinite(prim.radius);
}

void AddRibbons(FollowerState& s, const FollowerConfig& c, const std::string& name, KT1::FxDraw::RibbonPoolConfig config) {
	s.ribbons.push_back({name, {}, {}, {}});
	NamedRibbons& n = s.ribbons.back();
	KT1::FxDraw::InitRibbons(n.core, config);
	config.head = true;
	config.max = c.track.bodies_max;
	KT1::FxDraw::InitRibbons(n.head, config);
	n.continuations.assign(n.head.slots.size(), 0);
}
} // namespace

void InitFollower(FollowerState& s, const FollowerConfig& c, int32_t maxProjectiles) {
	ShotTracks& t = s.tracks;
	t.shots.Init(maxProjectiles);
	Parts::ForEachColumn(t, [&t](auto& column) { column.Init(t.shots); });
	s.ribbons.clear();
	for (const RibbonLookRow& row : c.ribbon_looks) AddRibbons(s, c, row.name, row.pool);
	for (const char* name : {"hot", "smoke"}) {     // the two every look may name
		if (Parts::RibbonsOf(s, name) != nullptr) continue;
		KT1::FxDraw::RibbonPoolConfig config;
		config.look = name;
		config.max = c.track.ribbons_max;
		AddRibbons(s, c, name, config);
	}
	for (auto& list : s.bodies) KT1::FxDraw::InitBodies(list, c.track.bodies_max);
	const bool hasPrims = std::any_of(c.recipes.begin(), c.recipes.end(), [](const ShotRecipe& recipe) { return CanDrawPrim(recipe.prim); });
	s.prims.max = hasPrims ? std::max(0, std::min(c.track.scan_max, maxProjectiles)) : 0;
	s.prims.items.clear();
	s.prims.items.reserve(static_cast<size_t>(s.prims.max));
	const struct { const char* look; int32_t max; } puffs[3] = {{"smoke", c.track.smoke_puffs_max},
		{"glow", c.track.glow_puffs_max}, {"bubble", c.track.bubble_puffs_max}};
	for (int i = 0; i < 3; ++i) {     // DESIGN: the three puff pools
		ParticlePoolConfig config;
		config.look = puffs[i].look;
		config.max = puffs[i].max;
		KT1::FxDraw::InitPool(s.puffs[i], config);
	}
	InitLayerPools(s, c);
	s.stains.clear();
	s.stains.reserve(static_cast<size_t>(std::max(c.track.stains_max, 0)) * 2);     // DESIGN: room for run-out stains
	s.glows.clear();
	s.glows.reserve(static_cast<size_t>(std::max(c.track.scan_max, 0)));
	s.plan.clear();
	s.plan.reserve(static_cast<size_t>(std::max(c.track.scan_max, 0)));
	s.order.assign(static_cast<size_t>(std::max(c.track.scan_max, 0)), 0);
	s.puffBudget.Init(c.plan, 0);
	s.stats = {};
}

RecipeCoverage DescribeRecipeCoverage(const FollowerState& state, const ShotRecipe& r, bool stainsReady) {
	const auto ribbonPool = [&](std::string_view name, bool withHead) {
		return std::any_of(state.ribbons.begin(), state.ribbons.end(), [&](const NamedRibbons& n) {
			return n.look == name && !n.core.slots.empty() && (!withHead || !n.head.slots.empty())
				&& (n.core.config.look == "hot" || n.core.config.look == "smoke");
		});
	};
	const auto puffPool = [&](std::string_view name) {
		const int index = Parts::PuffIndex(name);
		return index != Parts::NO_PUFF && !state.puffs[index].slots.empty();
	};
	const auto dimensions = [](const auto& p, float start, float end) {
		return p.life > 0.0f && start >= 0.0f && end >= 0.0f && (start > 0.0f || end > 0.0f);
	};
	const auto sized = [&](const auto& p, float start, float end) {
		return dimensions(p, start, end) && p.rgba[3] > 0.0f;
	};
	const auto strip = [&](const RibbonPart& p) {
		// Transparent source strips still take their slot in the plan and must retain their configured pool.
		return p.on && dimensions(p, p.w0, p.w1) && p.rgba[3] >= 0.0f && ribbonPool(p.look, true);
	};
	const auto stream = [&](const PuffStream& p, bool extra) {
		const bool hasCadence = p.every_s > 0.0f || (!extra && p.rate > 0.0f);
		if (!hasCadence || !dimensions(p, p.s0, p.s1)) return false;
		if (p.pfx.empty()) return p.rgba[3] >= 0.0f && puffPool(p.pool);
		// Each stream submits to one textured pool, and no colour comes from the analytic puff.
		return p.pfx.size() == 1 && LayerPoolMatches(state, p.pfx.front());
	};
	const auto layers = [&](const std::vector<PoolLayer>& list) {
		return std::count_if(list.begin(), list.end(), [&](const PoolLayer& spec) {
			return LayerBirths(spec) && LayerPoolMatches(state, spec);
		});
	};
	const auto burst = [&](const Burst& p) { return sized(p, p.s0, p.s1); };

	RecipeCoverage out;
	out.ribbon = strip(r.ribbon);
	out.dash = out.ribbon && strip(r.dash);
	out.thread = out.ribbon && strip(r.thread);
	out.wake = r.wake.on && r.wake.max_depth > 0.0f && sized(r.wake, r.wake.w0, r.wake.w1)
		&& ribbonPool(r.wake.look, false);
	out.puffs = stream(r.puffs, false);
	out.pfx.trail = out.puffs && !r.puffs.pfx.empty();
	for (const PuffStream& p : r.extra_puffs) {
		if (!stream(p, true)) continue;
		++out.extraPuffs;
		if (!p.pfx.empty()) ++out.pfx.extraPuffs;
	}
	out.pfx.muzzle = layers(r.muzzle);
	out.pfx.land = layers(r.land);
	out.pfx.unit = layers(r.unit_hit);
	out.pfx.frag = layers(r.fragments);
	out.enterWater = std::count_if(r.enter_water.begin(), r.enter_water.end(), [&](const Burst& p) {
		return p.count > 0 && burst(p) && puffPool(p.pool);
	});

	const BodyPart& body = r.body;
	const bool bodyLook = body.look == "capsule" || body.look == "glow" || body.look == "bomb";
	out.body = body.on && bodyLook && body.length > 0.0f && body.width > 0.0f && body.rgba[3] > 0.0f;
	out.prim = state.prims.max > 0 && CanDrawPrim(r.prim);
	out.glow = r.glow_radius > 0.0f && r.glow_amount > 0.0f && (out.body || out.ribbon);

	const bool bubble = puffPool("bubble"), glow = puffPool("glow"), smoke = puffPool("smoke");
	out.arc = r.family && r.arc.on && sized(r.arc, r.arc.w0, r.arc.w1) && r.arc.length > 0.0f
		&& r.arc.every_s > 0.0f && r.arc.pieces > 0 && r.arc.pieces <= MAX_ARC_PIECES && ribbonPool("hot", false);
	out.waves = r.family && r.waves.every_s > 0.0f && burst(r.waves) && bubble;
	out.implode = r.family && r.implode.every_s > 0.0f && r.implode.count > 0 && burst(r.implode) && glow;
	out.core = r.family && r.core_size > 0.0f && r.core_colour[3] > 0.0f && smoke;

	if (const ImpactPart& hit = r.impact; hit.on) {
		out.impact.implode = hit.implode && hit.implosion.count > 0 && burst(hit.implosion) && glow;
		out.impact.shrink = burst(hit.shrink) && bubble;
		out.impact.release = hit.release.count > 0 && burst(hit.release) && glow && bubble;
		out.impact.waves = hit.waves.count > 0 && burst(hit.waves) && bubble;
		out.impact.stain = hit.stain_size > 0.0f && hit.stain_life > 0.0f && stainsReady;
	}
	return out;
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
		for (const Plan::PlanShot& p : s.plan)
			Parts::Set(s.tracks.flags[s.tracks.shots.SlotOf(p.id)], TrackFlag::Ribbon, false);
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
		Parts::Wake(c, slot, r);
		if (r.family && c.mode.puffs && s.tracks.band[slot] <= Plan::BAND_MID
			&& !Parts::Has(s.tracks.flags[slot], TrackFlag::Collapsed))
			Parts::FamilyStep(c, slot, r);
		Parts::PuffStreams(c, slot, r);
	}
	Parts::Present(c, writeBodies);
}

// Each draw starts the transient head pools again. The last laid point and all emission state stay at the sampled step.
void RebuildRibbonHeads(FollowerState& s, const FollowerConfig& config, float stepFraction, float now) {
	for (NamedRibbons& n : s.ribbons) {
		for (int i = 0; i < n.head.used; ++i) KT1::FxDraw::SetRibbonContinued(n.core, n.continuations[i], false);
		KT1::FxDraw::ClearRibbons(n.head);
	}
	const ShotTracks& t = s.tracks;
	const bool extras = !Plan::HeavyFor(config.plan, static_cast<int32_t>(s.plan.size())).noExtras;
	for (const Plan::PlanShot& p : s.plan) {
		const Parts::Slot slot = t.shots.SlotOf(p.id);
		if (slot == Core::DenseIndex::NONE || !Parts::Has(t.flags[slot], TrackFlag::Ribbon)
			|| Parts::Has(t.flags[slot], TrackFlag::CoreOut))
			continue;
		const Vec3 from = t.drawFrom[slot];
		const Vec3 to = Parts::Add(from, Parts::Mul(Parts::Sub(t.drawTo[slot], from), stepFraction));
		Parts::LayRibbonSpan(s, config.plan, slot, config.recipes[t.recipe[slot]], {to, now}, t.life[slot], extras, true);
	}
	// If the head ring wrapped, only the still-drawn heads can take ownership of a history cap.
	for (NamedRibbons& n : s.ribbons)
		for (int i = 0; i < n.head.used; ++i) KT1::FxDraw::SetRibbonContinued(n.core, n.continuations[i], true);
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
		if (!CanDrawPrim(prim)) continue;
		const PrimSample& sample = t.prim[slot];
		if (sample.step < 0 || sample.band > Plan::BAND_FAR) continue;
		const float speed = Parts::Length(sample.displacement);
		if (speed <= MOVING) continue;
		const Vec3 dir = Parts::Mul(sample.displacement, 1.0f / speed);
		const Vec3 centre = Parts::Add(sample.position, Parts::Mul(sample.displacement, stepFraction));
		if (static_cast<int32_t>(s.prims.items.size()) >= s.prims.max) break;
		s.prims.items.push_back({{centre.x, centre.y, centre.z, prim.length}, {dir.x, dir.y, dir.z, prim.radius},
			{prim.rgba[0], prim.rgba[1], prim.rgba[2], 1.0f}});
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
