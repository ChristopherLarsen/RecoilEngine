/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: the criteria effects over time: chain blasts, the main blast with its debris, mark, shake and plumes, the
// arcs on a dying structure and the plumes (LUA-FREE D15; gfx_criteria_fx.lua MainBlast, ChainBlast, Debris and Update).

#include "Game/KT1/Draw/FxBuild/CriteriaLogic.h"

#include <algorithm>
#include <cmath>

namespace KT1::FxBuild {
namespace {

using Core::Fx::DeathMedium;
using KT1::FxDraw::AddParticle;
using KT1::FxDraw::ParticleAdd;
namespace Fx = Core::Fx;

struct Step {
	CriteriaState& s;
	CriteriaBook& book;
	const CriteriaConfig& c;
	const ShakeConfig& shake;
	const CriteriaEnv& env;
	float now;
	uint32_t frame;
	std::vector<DeathMarkAsk>& marks;
};

enum class Draws : uint32_t { Main = 1, Chain, Arc, Plume, Chunk };     // what the generator is seeded for

KT1::FxDraw::ParticlePool& Pool(CriteriaState& s, CriteriaPool p) { return s.pools[static_cast<int>(p)]; }

KT1::FxDraw::Rgba Colour(const float (&rgb)[3], float alpha) { return {rgb[0], rgb[1], rgb[2], alpha}; }   // DESIGN: rgb

void Seed(Step& st, Draws what, int32_t id, float at) {
	st.s.random.SeedFrom(static_cast<uint32_t>(what), static_cast<uint32_t>(id),
		static_cast<uint32_t>(at * 1000.0f));   // DESIGN: by the millisecond
}

float Between(Step& st, float lo, float span) { return lo + span * st.s.random.Unit(); }

// a number from -half to half of `width`
float Either(Step& st, float width) { return (st.s.random.Unit() - 0.5f) * width; }   // DESIGN: centred

// a point of the disc of `radius` round the centre (the Lua's angle and a distance that is even along the radius)
Fx::Vec3 Around(Step& st, const Fx::Vec3& centre, float radius) {
	const float angle = st.s.random.Unit() * Crit::TURN;
	const float far = st.s.random.Unit() * radius;
	return {centre.x + std::cos(angle) * far, centre.y, centre.z + std::sin(angle) * far};
}

void Smoke(Step& st, const Fx::Vec3& pos, const Fx::Vec3& vel, float life, float size0, float size1, float drag,
	const KT1::FxDraw::Rgba& colour) {
	AddParticle(Pool(st.s, CriteriaPool::Smoke), {pos, vel, st.now, life, size0, size1, 0.0f, drag, colour});
}

void AddPlume(Step& st, const Fx::Vec3& pos, float scale, float until, const PlumeMore& more) {
	st.s.plumes.push_back({pos, scale, until, st.now});
	st.book.plumes.push_back(more);
}

void WaterMark(Step& st, const DeathRec& d) {
	const float size = std::max(Crit::MARK_MIN_SIZE, d.radius * st.shake.map_unit * Crit::FOAM_SIZE_PER_RADIUS);
	AddPlume(st, {d.pos.x, 0.0f, d.pos.z}, size, st.now + Crit::FOAM_EMIT_S, {PlumeKind::Foam, st.now, st.now});
}

// fire first, then a grey cloud to about the structure's size
void StructureCloud(Step& st, const DeathRec& d) {
	const float fire = st.c.cloud_fire_s;
	const float total = Between(st, st.c.cloud_life, st.c.cloud_life_random);
	const float size = std::max(Crit::MARK_MIN_SIZE, d.radius * st.shake.map_unit);
	AddPlume(st, d.pos, size, st.now + total - Crit::CLOUD_TAIL_S, {PlumeKind::Cloud, st.now, st.now + fire,
		d.sight.y - d.pos.y});
}

void WreckPlumes(Step& st, const DeathRec& d) {
	const float size = 2.0f * d.bound;   // DESIGN: the wreck's summed size is its bounding diameter
	const int32_t wanted = static_cast<int32_t>(std::floor(size / st.c.plume_per_size)) + 1;
	const int32_t count = std::max(1, std::min(wanted, d.parts));
	for (int32_t i = 0; i < count; i++) {
		const float span = st.c.plume_scale_max - st.c.plume_scale_min;
		const float scale = Between(st, st.c.plume_scale_min, span);
		const float share = span > 0.0f ? (scale - st.c.plume_scale_min) / span : 0.0f;
		const float emit = st.c.plume_emit_min + (st.c.plume_emit_max - st.c.plume_emit_min) * share;
		const Fx::Vec3 at = Around(st, d.pos, d.radius * st.shake.map_unit);
		AddPlume(st, at, scale, st.now + emit, {PlumeKind::Wisp, st.now, st.now, 0.0f, d.owner});
	}
	st.s.stats.plumes += static_cast<uint32_t>(count);
}

void DeathDebris(Step& st, const DeathRec& d) {
	int32_t least = 0, most = 0;
	DebrisRange(st.c, d.bound, least, most);
	const int32_t rolled = least + static_cast<int32_t>(std::floor(static_cast<float>(most - least + 1) * st.s.random.Unit()));
	Debris(st.s, st.c, st.shake, d.pos, std::min(st.c.debris_cap, rolled), d.bound, st.now, st.frame);
}

void MainBlast(Step& st, const DeathRec& d) {
	Seed(st, Draws::Main, d.id, st.now);
	const float unit = st.shake.map_unit;
	const float radius = Between(st, st.c.death_flash_min, st.c.death_flash_random) * d.radius * unit;
	const float life = Between(st, st.c.death_flash_life, st.c.death_flash_life_random);
	// PARITY: lua/defaultexplosions.lua:318-326, 329, 346: the flash and the debris come on every layer, but debris made under water
	// is gone at once, with no splash (DestroyOnWater; faf-re projectile/Projectile.cpp:650-652, read by Windows)
	if (radius > 0.0f) Flash(st.s, st.c, d.pos, radius, life, st.now, st.c.death_core, st.c.death_gain);
	if (st.env.optional && d.pos.y >= 0.0f) DeathDebris(st, d);
	st.s.stats.chunks += static_cast<uint32_t>(ThrowChunks(st.s.chunks, st.c.chunks, unit, d.chunks, st.now, st.s.random));
	// PARITY: lua/defaultexplosions.lua:240-275: the mark is 0.25 x (SizeX + SizeZ) map units over its full width (engine/Sim.lua:211-224 CreateDecal), which is
	// the bound its sets were chosen by. Without sets the footprint stands in (engine squares of one map unit), then the radius
	const int32_t foot = d.xsize + d.zsize;
	const float width = d.sets ? d.bound : foot > 0 ? st.c.scorch_footprint_share * static_cast<float>(foot)
		: st.c.scorch_size * d.radius;
	const float mark = width * unit * 0.5f;     // DESIGN: the decals take the half side
	for (int32_t i = 0; i < d.marks; ++i) {
		const float stays = Between(st, st.c.scorch_life, st.c.scorch_life_random);
		st.marks.push_back({d.pos.x, d.pos.z, mark, stays, st.c.scorch_alpha});
		st.s.stats.scorches++;
	}
	AddShake(st.s, st.env, d.pos, st.shake.death_reach * d.radius, d.radius, st.shake.death_time, st.now);
	if (!st.env.optional) return;
	if (d.medium == DeathMedium::Water && !d.sets) WaterMark(st, d);     // a set brings its own foam
	if (d.structure && d.medium == DeathMedium::Land) StructureCloud(st, d);
	if (d.smokes) WreckPlumes(st, d);
}

// a short bright pop over the smoke, a little debris and a small fireball somewhere on the body
void ChainBlast(Step& st, const DeathRec& d, float at) {
	Seed(st, Draws::Chain, d.id, at);
	Fx::Vec3 pos = Around(st, d.pos, d.radius * st.shake.map_unit);
	pos.y = d.pos.y + Crit::CHAIN_LIFT + st.s.random.Unit() * d.radius * Crit::CHAIN_HEIGHT_PER_U;
	const float size = st.c.chain_radius * st.shake.map_unit;
	Flash(st.s, st.c, pos, size, Crit::CHAIN_FLASH_S, st.now);
	if (st.env.optional)
		Debris(st.s, st.c, st.shake, pos, Crit::CHAIN_DEBRIS, Crit::CHAIN_DEBRIS_BOUND, st.now, st.frame);
	Smoke(st, pos, {0.0f, Crit::CHAIN_FIRE_RISE, 0.0f}, Crit::CHAIN_FIRE_S, size * Crit::CHAIN_FIRE_SIZE0,
		size * Crit::CHAIN_FIRE_SIZE1, Crit::CHAIN_FIRE_DRAG, Colour(st.c.fire_colour, Crit::CHAIN_FIRE_ALPHA));
	AddShake(st.s, st.env, d.pos, st.shake.chain_reach, st.shake.chain_strength, st.shake.chain_time,
		st.now);
	st.s.stats.chains++;
}

// a few blue-white sparks and a blink at a point of the body
void ArcTick(Step& st, const DeathRec& d) {
	Seed(st, Draws::Arc, d.id, st.now);
	Fx::Vec3 pos = Around(st, d.pos, d.radius * st.shake.map_unit);
	pos.y = d.pos.y + Crit::ARC_LIFT + st.s.random.Unit() * d.radius * Crit::ARC_HEIGHT_PER_U;
	for (int32_t i = 0; i < Crit::ARC_SPARKS; i++) {
		const float angle = st.s.random.Unit() * Crit::TURN;
		ParticleAdd p;
		p.pos = pos;
		p.vel.x = std::cos(angle) * Crit::ARC_SPARK_SPEED;
		p.vel.y = Between(st, Crit::ARC_SPARK_RISE, Crit::ARC_SPARK_RISE_SPAN);
		p.vel.z = std::sin(angle) * Crit::ARC_SPARK_SPEED;
		p.birth = st.now;
		p.life = Between(st, Crit::ARC_SPARK_S, Crit::ARC_SPARK_S_SPAN);
		p.size0 = Crit::ARC_SPARK_SIZE0;
		p.size1 = Crit::ARC_SPARK_SIZE1;
		p.gravity = Crit::ARC_SPARK_GRAVITY;
		p.drag = Crit::ARC_SPARK_DRAG;
		p.color = Colour(st.c.arc_colour, 1.0f);
		AddParticle(Pool(st.s, CriteriaPool::Spark), p);
	}
	AddParticle(Pool(st.s, CriteriaPool::Flash), {pos, {}, st.now, Crit::ARC_FLASH_S, Crit::ARC_FLASH_SIZE0,
		Crit::ARC_FLASH_SIZE1, 0.0f, 0.0f, Colour(st.c.arc_colour, Crit::ARC_FLASH_ALPHA)});
}

void CloudPuff(Step& st, const Plume& p, const PlumeMore& more) {
	const bool fire = st.now < more.fireUntil;
	const float thin = fire ? 1.0f
		: std::max(Crit::CLOUD_THIN_FLOOR, 1.0f - (st.now - more.fireUntil) / (p.until - more.fireUntil));
	Fx::Vec3 at = Around(st, p.pos, p.scale);
	at.y = p.pos.y + Crit::CLOUD_LIFT;
	Fx::Vec3 vel;
	vel.x = Either(st, Crit::CLOUD_DRIFT);
	vel.y = fire ? Crit::CLOUD_FIRE_RISE : Crit::CLOUD_RISE;
	vel.z = Either(st, Crit::CLOUD_DRIFT);
	Smoke(st, at, vel, fire ? Crit::CLOUD_FIRE_PUFF_S : Crit::CLOUD_PUFF_S, p.scale * Crit::CLOUD_SIZE0,
		p.scale * (fire ? Crit::CLOUD_FIRE_SIZE1 : Crit::CLOUD_SIZE1), Crit::CLOUD_DRAG,
		Colour(fire ? st.c.fire_colour : st.c.cloud_colour, (fire ? Crit::CLOUD_FIRE_ALPHA : Crit::CLOUD_ALPHA) * thin));
}

// pale foam spreading flat on the surface
void FoamPuff(Step& st, const Plume& p) {
	Fx::Vec3 at;
	at.x = p.pos.x + Either(st, p.scale);
	at.y = Crit::FOAM_HEIGHT;
	at.z = p.pos.z + Either(st, p.scale);
	Smoke(st, at, {0.0f, Crit::FOAM_RISE, 0.0f}, Crit::FOAM_PUFF_S, p.scale, p.scale * Crit::FOAM_GROWTH,
		Crit::FOAM_DRAG, Colour(st.c.foam_colour, Crit::FOAM_ALPHA));
}

// a small fire on the wreck and a thin short wisp
void WispPuff(Step& st, const Plume& p, const PlumeMore& more) {
	const float left = (p.until - st.now) / std::max(Crit::WISP_MIN_SPAN_S, p.until - more.from);
	const float size = Crit::WISP_SIZE * p.scale;
	if (left > Crit::WISP_FIRE_SHARE) {
		Fx::Vec3 at, vel;
		at.x = p.pos.x + Either(st, Crit::WISP_FIRE_SPREAD);
		at.y = p.pos.y + Crit::WISP_FIRE_LIFT;
		at.z = p.pos.z + Either(st, Crit::WISP_FIRE_SPREAD);
		vel.x = Either(st, Crit::WISP_DRIFT);
		vel.y = Crit::WISP_FIRE_RISE;
		vel.z = Either(st, Crit::WISP_DRIFT);
		Smoke(st, at, vel, Crit::WISP_FIRE_LIFE, size, size * Crit::WISP_FIRE_GROWTH, Crit::WISP_DRAG,
			Colour(st.c.fire_colour, Crit::WISP_FIRE_ALPHA));
	}
	Fx::Vec3 vel;
	vel.x = Either(st, Crit::WISP_DRIFT);
	vel.y = Crit::WISP_RISE + Crit::WISP_RISE_PER_SCALE * p.scale;
	vel.z = Either(st, Crit::WISP_DRIFT);
	Smoke(st, {p.pos.x, p.pos.y + Crit::WISP_LIFT, p.pos.z}, vel, Crit::WISP_LIFE, size, size * Crit::WISP_GROWTH,
		Crit::WISP_SMOKE_DRAG, Colour(st.c.smoke_colour,
		Crit::WISP_ALPHA * (Crit::WISP_ALPHA_FLOOR + Crit::WISP_ALPHA_SPAN * left)));
}

const DeathRec* Find(const CriteriaBook& book, int32_t id) {
	for (const DeathRec& d : book.deaths)
		if (d.id == id) return &d;
	return nullptr;
}

// due blasts, the newest queued first (the Lua walks its list from the end)
void RunQueue(Step& st) {
	for (size_t i = st.s.queue.size(); i-- > 0;) {
		const TimedEvent q = st.s.queue[i];
		if (st.now < q.at) continue;
		st.s.queue.erase(st.s.queue.begin() + i);
		const DeathRec* d = Find(st.book, q.death);
		if (d == nullptr || !st.env.Visible(d->sight)) continue;
		if (q.kind == Timed::Chain) ChainBlast(st, *d, q.at);
		else MainBlast(st, *d);
	}
}

void RunArcs(Step& st) {
	for (size_t i = st.book.arcs.size(); i-- > 0;) {
		Arc& a = st.book.arcs[i];
		const DeathRec* d = Find(st.book, a.death);
		if (d == nullptr || st.now > a.until) {
			st.book.arcs.erase(st.book.arcs.begin() + i);
		} else if (st.now >= a.next && st.now >= a.from) {
			a.next = st.now + st.c.arc_every_s;
			if (st.env.Visible(d->sight)) ArcTick(st, *d);
		}
	}
}

// Only land-wreck wisps are owned. Clouds, foam and particles already in flight retain their own clocks.
WispState CheckWisp(const CriteriaEnv& env, PlumeMore& more, Plume& p) {
	if (more.kind != PlumeKind::Wisp || env.wreck == nullptr) return WispState::Visible;
	WispOwner& owner = more.owner;
	Fx::Vec3 centre = owner.origin;
	const WispState state = env.wreck(env.world, env.sourceStep, owner, centre);
	if (state == WispState::Lost || !env.Visible(centre)) return WispState::Lost;
	if (state != WispState::Visible) return owner.shown ? WispState::Lost : state;
	owner.shown = true;
	p.pos.x += centre.x - owner.origin.x;
	p.pos.y += centre.y - owner.origin.y;
	p.pos.z += centre.z - owner.origin.z;
	owner.origin = centre;
	return state;
}

void RunPlumes(Step& st) {
	if (st.book.plumes.size() != st.s.plumes.size()) st.book.plumes.resize(st.s.plumes.size());
	for (size_t i = st.s.plumes.size(); i-- > 0;) {
		Plume& p = st.s.plumes[i];
		const WispState status = st.now > p.until ? WispState::Lost : CheckWisp(st.env, st.book.plumes[i], p);
		if (status == WispState::Lost) {
			st.s.plumes.erase(st.s.plumes.begin() + i);
			st.book.plumes.erase(st.book.plumes.begin() + i);
			continue;
		}
		if (status != WispState::Visible || st.now < p.next) continue;
		p.next = st.now + st.c.plume_every_s;
		const PlumeMore more = st.book.plumes[i];
		if (!st.env.Visible({p.pos.x, p.pos.y + more.sightLift, p.pos.z})) continue;
		Seed(st, Draws::Plume, static_cast<int32_t>(i), st.now);
		if (more.kind == PlumeKind::Cloud) CloudPuff(st, p, more);
		else if (more.kind == PlumeKind::Foam) FoamPuff(st, p);
		else WispPuff(st, p, more);
	}
}

// a death with nothing left to happen is forgotten
void Forget(Step& st) {
	std::erase_if(st.book.deaths, [&st](const DeathRec& d) {
		return std::none_of(st.s.queue.begin(), st.s.queue.end(), [&d](const TimedEvent& q) { return q.death == d.id; })
			&& std::none_of(st.book.arcs.begin(), st.book.arcs.end(), [&d](const Arc& a) { return a.death == d.id; });
	});
}

} // namespace

int32_t Debris(CriteriaState& s, const CriteriaConfig& c, const ShakeConfig& shake, const Fx::Vec3& pos, int32_t n,
	float bound, float now, uint32_t frame) {
	if (s.pools[static_cast<int>(CriteriaPool::Spark)].slots.empty()) return 0;
	if (frame != s.frame) {
		s.frame = frame;
		s.frameDebris = 0;
	}
	n = std::max(0, std::min(n, c.debris_per_frame - s.frameDebris));
	s.frameDebris += n;
	const float base = Crit::DEBRIS_SPEED + Crit::DEBRIS_SPEED_PER_ELMO * bound * shake.map_unit;
	for (int32_t i = 0; i < n; i++) {
		const float angle = s.random.Unit() * Crit::TURN;
		const float up = Crit::DEBRIS_UP_FLOOR + Crit::DEBRIS_UP_SPAN * s.random.Unit();
		const float flat = std::sqrt(std::max(1.0f - up * up, 0.0f));
		const float speed = base * (Crit::DEBRIS_SPEED_LOW + s.random.Unit());
		ParticleAdd p;
		p.pos = {pos.x, pos.y + Crit::DEBRIS_LIFT, pos.z};
		p.vel = {std::cos(angle) * flat * speed, up * speed, std::sin(angle) * flat * speed};
		p.birth = now;
		p.life = Crit::DEBRIS_LIFE + Crit::DEBRIS_LIFE_SPAN * s.random.Unit();
		p.size0 = Crit::DEBRIS_SIZE0;
		p.size1 = Crit::DEBRIS_SIZE1;
		p.gravity = Crit::DEBRIS_GRAVITY;
		p.drag = Crit::DEBRIS_DRAG;
		p.color = {1.0f, Crit::DEBRIS_GREEN + Crit::DEBRIS_GREEN_SPAN * s.random.Unit(), Crit::DEBRIS_BLUE, 1.0f};
		AddParticle(s.pools[static_cast<int>(CriteriaPool::Spark)], p);
	}
	s.stats.debris += static_cast<uint32_t>(n);
	return n;
}

// The engine draws a killed unit for as long as it stands, in its death's own pose. A stand-in over it is a second, darker body
// that does not move (1297: the black hull of the first second).
static void StepDying(std::vector<Dying>& dying, const CriteriaEnv& env, float now) {
	for (Dying& g : dying) {
		g.hull = !g.gone && env.hull != nullptr && env.hull(env.world, g.unit, g.defId);
		if (g.hull) g.stood = now;
		else g.gone = true;
	}
	std::erase_if(dying, [now](const Dying& g) { return now > g.until || (g.gone && g.stood - g.from > Crit::HULL_DEATH_S); });
}

void StepCriteria(CriteriaState& s, CriteriaBook& book, const CriteriaConfig& c, const ShakeConfig& shake,
	const CriteriaEnv& env, float now, uint32_t frame, std::vector<DeathMarkAsk>& marks) {
	Step st{s, book, c, shake, env, now, frame, marks};
	RunQueue(st);
	RunArcs(st);
	RunPlumes(st);
	if (!s.chunks.empty()) {
		Seed(st, Draws::Chunk, static_cast<int32_t>(s.chunks.size()), now);
		StepChunks(s.chunks, c.chunks, shake.map_unit, {env.world, env.ground, env.seen, env.eye, env.optional}, now,
			Pool(s, CriteriaPool::Smoke), s.random);
	}
	Forget(st);
	StepDying(s.dying, env, now);
}

} // namespace KT1::FxBuild
