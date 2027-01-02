/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: damage smoke and fire, the smoke left by a unit that died burning, and structure ambience (LUA-FREE D03;
// gfx_unit_fx.lua Poll, EmitDamage, UnitDestroyed, EmitLingering, AmbientPoll, EmitAmbient).

#include <algorithm>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {

AmbientLane* AmbientTrace::Get(int32_t unit, bool reset) {
	constexpr size_t LIMIT = 32;   // DESIGN: 24 PGEN/MEX variants and eight controls
	if (unit < 0 || identity == nullptr) return nullptr;
	for (auto it = lanes.begin(); it != lanes.end(); ++it) {
		if (it->unit != unit) continue;
		const auto* serial = identity(unit);
		if (serial == nullptr || (!reset && *serial != it->serial)) {
			lanes.erase(it);
			return nullptr;
		}
		if (reset) *it = AmbientLane{unit, *serial};
		return &*it;
	}
	if (!reset || lanes.size() >= LIMIT) return nullptr;
	const auto* serial = identity(unit);
	if (serial == nullptr) return nullptr;
	lanes.push_back({unit, *serial});
	return &lanes.back();
}

namespace {

using Core::Fx::AmbientKind;
using Core::Fx::Faction;
using Core::Fx::Priority;
namespace UnitDefFlag = Core::Fx::UnitDefFlag;
namespace UnitFlag = Core::Fx::UnitFlag;

struct Candidate { float dist = 0.0f; int32_t unit = -1; int32_t at = 0; };

// DESIGN (bug 25): keep the nearest eight indicators of each kind at their normal cadence.
// A lower quality cap, explicit switch, visibility and per-step admission still win.
int32_t IndicatorCap(const Frame& f, const Env& e, Gate gate, const std::vector<CapPoint>& points) {
	if (e.gates.Of(gate) != Why::Guard || f.scale <= 0.0f) return CapAt(points, f.scale);
	// The guard overlays 0.5, which has zero slots. Only the indicator count uses the
	// saved player value. Admission still runs against the reduced shared budget.
	return std::min(CapAt(points, f.playerScale >= 0.0f ? f.playerScale : f.scale), 8);
}

// the nearest `cap`, ties by unit id (U.Nearest)
void KeepNearest(std::vector<Candidate>& list, int32_t cap) {
	std::sort(list.begin(), list.end(), [](const Candidate& a, const Candidate& b) {
		return a.dist != b.dist ? a.dist < b.dist : a.unit < b.unit;
	});
	if (static_cast<int32_t>(list.size()) > cap) list.resize(static_cast<size_t>(std::max(cap, 0)));
}

bool IsStructure(const Core::Fx::UnitDefFx& def) {
	return (def.flags & (UnitDefFlag::Building | UnitDefFlag::Immobile)) != 0 || def.speed == 0.0f;
}

void Forget(UnitFxState& s, int32_t unit) {
	const Core::DenseIndex::Move move = s.damaged.Remove(unit);
	s.key.Apply(move);
	s.health.Apply(move);
	s.since.Apply(move);
	s.nextEmit.Apply(move);
	s.size.Apply(move);
	s.plays.Apply(move);
	s.hit.Apply(move);
	s.pos.Apply(move);
}

void Look(UnitFxState& s, const Frame& f, const Env& e, const SeenUnit& u) {
	const Core::Fx::UnitFxSample& sample = *u.sample;
	const bool fresh = !s.damaged.Has(u.unit);
	const Core::DenseIndex::Slot slot = s.damaged.Add(u.unit);
	if (slot == Core::DenseIndex::NONE) return;
	EmitterKey& key = s.key[slot];
	if (fresh) {
		s.since[slot] = TimeOfStep(f.time.step);
		s.nextEmit[slot] = 0.0f;
		key.faction = u.def != nullptr ? u.def->faction : Faction::Human;
		const DamageLook look = u.def != nullptr ? DamageLookOf(f.config, *u.def) : DamageLook{};
		s.size[slot] = look.size;
		s.plays[slot] = look.plays;
		key.structure = u.def != nullptr && IsStructure(*u.def);
	} else if (key.health >= HealthBand::Medium && sample.health < s.health[slot]) {
		s.nextEmit[slot] = 1.0f;     // hit while burning: a burst is due
	}
	key.health = HealthBandOf(f.config, sample.health, sample.maxHealth, sample.build);
	key.detail = DetailOf(f.config, u.dist, u.icon, e.fullOpen, e.anyOpen);
	key.moving = sample.vel.x != 0.0f || sample.vel.y != 0.0f || sample.vel.z != 0.0f;
	key.airborne = u.def != nullptr && (u.def->flags & UnitDefFlag::CanFly) != 0;
	key.submarine = u.def != nullptr && (u.def->flags & UnitDefFlag::Submarine) != 0;
	s.health[slot] = sample.health;
	s.pos[slot] = u.pos;
}

enum class Burn : uint8_t { Fire, Smoke, Out };

bool FiresGoOut(const UnitFxConfig& c) { return c.damage_fire_s > 0.0f || c.damage_smoke_s > 0.0f; }

Burn BurnAt(const UnitFxConfig& c, int32_t hitStep, int32_t step) {
	if (!FiresGoOut(c)) return Burn::Fire;
	if (hitStep < 0) return Burn::Out;
	const int32_t age = step - hitStep;
	if (age < Core::Rate::Steps(c.damage_fire_s)) return Burn::Fire;
	return age < Core::Rate::Steps(c.damage_fire_s + c.damage_smoke_s) ? Burn::Smoke : Burn::Out;
}

// Which units in view lost health since the last look. One that comes into view damaged was not seen hit: its fire is out.
void LookForHits(UnitFxState& s, const Frame& f, std::span<const SeenUnit> units) {
	const auto byUnit = [](const LastHit& a, const LastHit& b) { return a.unit < b.unit; };
	s.hitsNow.clear();
	for (const SeenUnit& u : units)
		if (u.sample != nullptr && (f.fullView || u.visible)) s.hitsNow.push_back({u.unit, u.sample->health, -1});
	std::sort(s.hitsNow.begin(), s.hitsNow.end(), byUnit);
	for (LastHit& now : s.hitsNow) {
		const auto before = std::lower_bound(s.hits.begin(), s.hits.end(), now, byUnit);
		if (before == s.hits.end() || before->unit != now.unit) continue;
		now.step = now.health < before->health ? f.time.step : before->step;
	}
	std::swap(s.hits, s.hitsNow);
}

int32_t HitStepOf(const UnitFxState& s, int32_t unit) {
	const auto it = std::lower_bound(s.hits.begin(), s.hits.end(), unit, [](const LastHit& h, int32_t id) { return h.unit < id; });
	return it != s.hits.end() && it->unit == unit ? it->step : -1;
}

// a point on the body, else near the top (the Lua's Point)
Vec3 PointOn(KT1::FxDraw::Random& r, const UnitNow& u, bool onBody) {
	const float angle = r.Unit() * Shape::TAU;
	const float reach = u.radius * (onBody ? Shape::BODY_SPREAD : Shape::TOP_SPREAD) * r.Unit();
	const float y = onBody ? u.height * (Shape::BODY_LOW + Shape::BODY_RANGE * r.Unit()) : u.height * Shape::TOP_HEIGHT;
	return {u.pos.x + std::cos(angle) * reach, u.pos.y + y, u.pos.z + std::sin(angle) * reach};
}

// Damage smoke and fire come from one of the def's listed damage bones (with offsets), else a piece of the model, and follow it.
// PARITY: Unit.lua PlayDamageEffect attaches each play to one random bone and it burns there until the unit is repaired, so
// `spot` (the step and the play) always asks for the same bone of a unit. Without a model: a point on the body.
Vec3 DamageSpot(KT1::FxDraw::Random& r, const Env& e, int32_t unit, const UnitNow& u, bool onBody, int32_t spot) {
	constexpr int32_t PICKS = 1 << 16;   // DESIGN: range of the random pick the world reduces to its bones
	const Vec3 scattered = PointOn(r, u, onBody);
	KT1::FxDraw::Random own;
	own.SeedFrom(static_cast<uint32_t>(Seed::Damage), static_cast<uint32_t>(unit), static_cast<uint32_t>(spot));
	Vec3 at;
	if (e.world.bone == nullptr || !e.world.bone(e.world.ctx, unit, own.Int(0, PICKS - 1), at)) return scattered;
	return at;
}

void CountDamage(const Env& e, const Part& p) {
	const uint32_t n = static_cast<uint32_t>(p.count);
	if (p.pool == Pool::Spark) {
		Count(e, &Counters::sparks, n);
	} else if (p.pool == Pool::Glow) {
		Count(e, &Counters::glows, n);
		if (p.sprite == Pool::SpriteFire || (p.sprite == Pool::Count && p.role == static_cast<int8_t>(PaletteRole::Main)))
			Count(e, &Counters::fire, n);
	} else {
		Count(e, &Counters::smoke, n);
	}
}

// the part of a damage recipe to emit on this tick; at icon detail only the plume, one small puff (U.DamageParts)
bool DuePart(const UnitFxConfig& c, const Part& in, const Part* plume, int32_t tick, DetailBand detail, Part& out) {
	if (tick % in.every != 0) return false;
	out = in;
	if (detail == DetailBand::Half) return !in.secondary;
	if (detail == DetailBand::Full) return true;
	if (&in != plume) return false;
	out.count = 1;
	out.size0 = in.size0 * c.icon_smoke;
	out.size1 = in.size1 * c.icon_smoke;
	return true;
}

void EmitUnit(UnitFxState& s, const Frame& f, const Env& e, int32_t unit, Core::DenseIndex::Slot slot) {
	const EmitterKey key = s.key[slot];
	const int32_t band = static_cast<int32_t>(key.health);   // 1..3: the steps reached, each adds its recipe
	const Recipe* groups[DAMAGE_STEPS] = {};
	int32_t steps[DAMAGE_STEPS] = {};
	int32_t n = 0;
	const auto& building = e.book->structure;   // PARITY: a building has its own steps in place of the faction's
	const bool own = key.structure && std::any_of(std::begin(building), std::end(building), [](const Recipe& r) { return !r.parts.empty(); });
	const Recipe* const recipes = own ? building : e.book->damage[static_cast<int>(key.faction)];
	for (int32_t g = std::min(band, DAMAGE_STEPS) - 1; g >= 0; g--) {   // highest step first
		if (recipes[g].parts.empty()) continue;
		steps[n] = g;
		groups[n++] = &recipes[g];
	}
	const int32_t tick = f.time.step - StepOfTime(s.since[slot]);
	const Burn phase = BurnAt(f.config, s.hit[slot], f.time.step);
	if (phase == Burn::Out) return;
	const bool burst = s.nextEmit[slot] > 0.0f;
	bool due = false;
	for (int32_t g = 0; g < n; g++)
		due = due || std::any_of(groups[g]->parts.begin(), groups[g]->parts.end(), [tick](const Part& p) { return tick % p.every == 0; });
	if (!due && !burst) return;
	s.nextEmit[slot] = 0.0f;
	UnitNow now;
	now.pos = s.pos[slot];
	if (e.world.unit != nullptr && !e.world.unit(e.world.ctx, unit, now)) return;
	if (!f.fullView && e.world.unit != nullptr && !now.visible) return;
	if (!e.gates.Indicators(Gate::Damage)) return;
	const DetailBand detail = e.world.unit != nullptr ? DetailOf(f.config, now.dist, now.icon, e.fullOpen, e.anyOpen) : key.detail;
	if (e.gates.Of(Gate::Damage) == Why::Guard && detail == DetailBand::None) return;
	s.pos[slot] = now.pos;
	const Part* plume = nullptr;   // at icon detail only the top step's plume shows
	if (n > 0)
		for (const Part& p : groups[0]->parts)
			if (!p.secondary) { plume = &p; break; }
	Reseed(s, Seed::Damage, unit, f.time.step);
	const float mul = s.size[slot];
	Part p;
	for (int32_t g = 0; g < n; g++)
		for (const Part& in : groups[g]->parts) {
			if (key.submarine && in.pool != Pool::Spark) continue;     // PARITY:DMGFX-SUB: no smoke or fire under water
			if (phase == Burn::Smoke && in.pool != Pool::Smoke) continue;
			if (!DuePart(f.config, in, plume, tick, detail, p) || !AdmitOrSkip(e, Priority::State)) continue;
			const Rgb colour = PartColour(f, key.faction, p);
			if (detail != DetailBand::None) p.count *= std::max(1, s.plays[slot]);     // bigger units play the effect more times; an icon shows one puff
			const int32_t plays = detail != DetailBand::None ? std::max(1, s.plays[slot]) : 1;
			for (int32_t i = 0; i < p.count; i++) {
				const Vec3 at = DamageSpot(s.random, e, unit, now, p.onBody, steps[g] + DAMAGE_STEPS * (i % plays));
				EmitPart(s, f, p, at, colour, mul);
			}
			CountDamage(e, p);
		}
	if (!burst || detail == DetailBand::None || key.submarine || !e.gates.Open(Gate::Damage)) return;
	for (const Part& b : e.book->burst[static_cast<int>(key.faction)].parts) {
		const Rgb colour = PartColour(f, key.faction, b);
		for (int32_t i = 0; i < b.count; i++) {
			const Vec3 at = DamageSpot(s.random, e, unit, now, true, s.random.Int(0, DAMAGE_STEPS * 3 - 1));
			EmitPart(s, f, b, at, colour, mul);
		}
	}
	Count(e, &Counters::bursts);
}

// the ambient effect a structure shows; a mobile jammer or stealth field shows it too (the Lua's Info)
AmbientKind AmbientOf(const Core::Fx::UnitDefFx& def) {
	return (def.ambient == AmbientKind::Jammer || def.ambient == AmbientKind::Stealth || IsStructure(def)) ? def.ambient : AmbientKind::None;
}

bool SelfStealth(const Core::Fx::UnitFxSample& sample) { return (sample.flags & UnitFlag::SelfStealth) != 0; }

// a unit with no look of its def shows the stealth field's motes while its own stealth upgrade works
AmbientKind AmbientOf(const SeenUnit& u) {
	const AmbientKind kind = AmbientOf(*u.def);
	return kind == AmbientKind::None && SelfStealth(*u.sample) ? AmbientKind::Stealth : kind;
}

bool EconomyIndicator(AmbientKind kind, DetailBand detail) {
	return detail != DetailBand::None && (kind == AmbientKind::Power || kind == AmbientKind::Extract);
}

// a generator's or extractor's own idle look by faction and tier, else its kind's
const Recipe& AmbientRecipe(const Book& book, const Core::Fx::UnitDefFx& def, AmbientKind kind) {
	const int32_t faction = static_cast<int32_t>(def.faction), tier = def.ambientTier - 1;
	if (tier >= 0 && tier < AMBIENT_TIERS && (kind == AmbientKind::Power || kind == AmbientKind::Extract)) {
		const Recipe& own = kind == AmbientKind::Power ? book.power[faction][tier] : book.extract[faction][tier];
		if (own.given) return own;
	}
	return book.ambient[static_cast<int>(kind) - 1];
}

bool PartShows(const Part& p, bool smoky, DetailBand detail) {
	if ((p.smoky && !smoky) || (p.noSmoke && smoky)) return false;
	return !(detail == DetailBand::Half && p.pool != Pool::Glow);
}

Rgb AmbientColour(const Frame& f, const Env& e, Faction faction, const Part& p, float groundY) {
	if (!p.dust) return PartColour(f, faction, p);
	if (groundY < 0.0f && !e.book->footSilt.parts.empty()) return PartColour(f, faction, e.book->footSilt.parts[0]);
	return DustColour(f, e.biome);
}

void Pulse(UnitFxState& s, const Frame& f, const Part& p, const UnitNow& u, const Rgb& colour, float y) {
	if (p.ring > 0.0f) {     // a ripple: glows round the structure moving outward
		if (!Made(s, Pool::Glow)) return;
		for (int32_t i = 1; i <= p.count; i++) {
			const float a = Shape::TAU * static_cast<float>(i) / static_cast<float>(p.count);
			const float speed = p.ring / p.life;
			Mote(PoolIn(s, Pool::Glow), {u.pos.x + std::cos(a) * Shape::RIPPLE_RADIUS, y, u.pos.z + std::sin(a) * Shape::RIPPLE_RADIUS},
				{std::cos(a) * speed, 0.0f, std::sin(a) * speed}, f.time.now, p.life, p.size0, p.size1, colour, p.alpha);
		}
		return;
	}
	for (int32_t i = 0; i < p.count; i++) {
		const float a = s.random.Unit() * Shape::TAU;
		const float r = u.radius * Shape::AMBIENT_SPREAD * s.random.Unit();
		EmitPart(s, f, p, {u.pos.x + std::cos(a) * r, y, u.pos.z + std::sin(a) * r}, colour, 1.0f);
	}
}

// DESIGN: only a fully visible model gets pad lights. Recheck after polling as the gate can
// switch off, lose contact or become an icon between the poll and a pulse.
bool GateLit(const Frame& f, const Env& e, const SeenUnit& u) {
	const auto flags = u.sample->flags;
	return e.gates.Open(Gate::Ambient) && f.scale > 0.0f && u.sample->build >= 1.0f && (flags & UnitFlag::Active) != 0
		&& (flags & (UnitFlag::BeingBuilt | UnitFlag::Carried)) == 0
		&& (f.fullView || (u.visible && (u.allied || (flags & UnitFlag::Cloaked) == 0)))
		&& DetailOf(f.config, u.dist, u.icon, e.fullOpen, e.anyOpen) == DetailBand::Full;
}

// PARITY: Display.IntelEffects of the original's radars and omnis (Radar01): shown while the intel works, gone from 150 map
// units of view width. Decoration, so it needs open effects and a whole model in sight, as the gate's lights.
bool RadarLit(const Frame& f, const Env& e, const SeenUnit& u) {
	constexpr float VIEW_WIDTH = 150.0f * 8.0f;
	const auto flags = u.sample->flags;
	if (!e.gates.Open(Gate::Ambient) || f.scale <= 0.0f || u.icon || u.sample->build < 1.0f) return false;
	if ((flags & (UnitFlag::BeingBuilt | UnitFlag::Carried | UnitFlag::Dead)) != 0) return false;
	if (!f.fullView && (!u.visible || (!u.allied && (flags & UnitFlag::Cloaked) != 0))) return false;
	if (e.viewWidthKnown) return Core::MeshDissolve::WidthAt(e.viewWidth, u.pos.x, u.pos.y, u.pos.z) <= VIEW_WIDTH;
	return DetailOf(f.config, u.dist, u.icon, e.fullOpen, e.anyOpen) == DetailBand::Full;
}

// a faint pair of bows going out from the top of the mast. It marks no range and stays by the building.
void EmitRadar(UnitFxState& s, const Frame& f, const Env& e, const SeenUnit& u) {
	constexpr float LIFE = 7.7f;                      // PARITY: one a second, 7.7 s each, growing evenly
	constexpr float FROM = 1.0f, TO = 12.0f;          // PARITY: 0.246 to 3.048 map units across
	const int32_t period = Core::Rate::Every(1.0f);
	if ((f.time.step + u.unit * Shape::AMBIENT_STAGGER) % period != 0 || !RadarLit(f, e, u)) return;
	if (!Made(s, Pool::Signal) || !AdmitOrSkip(e, Priority::Ambient)) return;
	Vec3 at{u.pos.x, u.pos.y + u.def->height, u.pos.z}, top;
	if (e.world.bone != nullptr && e.world.bone(e.world.ctx, u.unit, -1, top)) at = top;
	Mote(PoolIn(s, Pool::Signal), at, {}, f.time.now, LIFE, FROM, TO, {0.9f, 0.95f, 1.0f}, 0.15f);   // DESIGN (owner, 2026-12-29): faint
	Count(e, &Counters::ambient);
}

// DESIGN: offsets in elmos from the centred pad pieces in objects3d/final/t3_gate_{a,x,y,z}.s3o.
// One ambient request every 0.3 s. At most four small glows per pulse and two pulses alive.
void EmitGate(UnitFxState& s, const Frame& f, const Env& e, const SeenUnit& u) {
	const int32_t period = Core::Rate::Every(0.3f);
	if ((f.time.step + u.unit * Shape::AMBIENT_STAGGER) % period != 0 || !GateLit(f, e, u)) return;
	if (!Made(s, Pool::Glow) || !AdmitOrSkip(e, Priority::Ambient)) return;
	const Faction faction = u.def->faction;
	const Rgb colour = Energy(f, faction);
	auto& pool = PoolIn(s, Pool::Glow);
	const auto before = pool.added;
	const auto light = [&](float x, float y, float z, Vec3 velocity, float alpha = 0.28f) {
		Mote(pool, {u.pos.x + x, u.pos.y + y, u.pos.z + z}, velocity, f.time.now, 0.54f, 3.4f, 1.5f, colour, alpha);
	};
	const float phase = Shape::TAU * (f.time.simNow * 0.25f + float(u.unit % 8) / 8.0f);
	switch (faction) {
		case Faction::Human:   // DESIGN: keep the column against the dark pad, clear of the rear arm in the front view
			for (float lift : {1.5f, 4.5f})
				light(4 * u.sample->front.x, 4.46f + lift, 4 * u.sample->front.z, {0, 3.5f, 0}, 0.48f);
			break;
		case Faction::Arachnid: {   // bowed chain across the gate, oscillating above the pad
			const float bow = 3.0f + 2.0f * std::sin(phase);
			for (float x : {-9.0f, -3.0f, 3.0f, 9.0f}) {
				const float y = 0.36f + 3 + (std::abs(x) < 6 ? bow : 0.0f);
				light(x * u.sample->front.z, y, -x * u.sample->front.x, {0, 2, 0});
			}
			break;
		}
		case Faction::Grey: {   // two counterposed lights skim the pad
			const float x = 7 * std::cos(phase), z = 7 * std::sin(phase);
			light(x, 3.04f + 2, z, {-z, 0, x});
			light(-x, 3.04f + 2, -z, {z, 0, -x});
			break;
		}
		case Faction::Hadean:   // DESIGN: lift the central point above the bright floor visible through the hoop
			light(0, 13.88f + 11, 0, {0, 7, 0}, 0.34f);
			for (float x : {-6.0f, 6.0f})
				light(x * u.sample->front.z, 13.88f + 2, -x * u.sample->front.x, {0, 7, 0}, 0.34f);
			break;
		case Faction::Count: break;
	}
	Count(e, &Counters::ambient, pool.added - before);
}

// An enemy in sight keeps the public look. Never expose a private switch through births or cap occupancy.
bool AmbientSuppressed(const Frame& f, const SeenUnit& u) {
	if (!f.fullView && !u.allied) return false;
	const auto flags = u.sample->flags;
	return (flags & UnitFlag::FieldOff) != 0 || (u.def->ambient == AmbientKind::Extract && (flags & UnitFlag::ExtractorOff) != 0);
}

void EmitStructure(UnitFxState& s, const Frame& f, const Env& e, const SeenUnit& seen) {
	if (seen.def == nullptr || seen.sample == nullptr) return;
	if (AmbientSuppressed(f, seen)) return;   // power or switch can change between polls
	if (!f.fullView && (!seen.visible || (!seen.allied && (seen.sample->flags & UnitFlag::Cloaked) != 0))) return;
	const AmbientKind kind = AmbientOf(seen);
	if (kind == AmbientKind::None) return;
	if (kind == AmbientKind::MusterGate) return EmitGate(s, f, e, seen);
	if (kind == AmbientKind::Radar) return EmitRadar(s, f, e, seen);
	const Recipe& recipe = AmbientRecipe(*e.book, *seen.def, kind);
	if (recipe.parts.empty() || recipe.period <= 0) return;   // a book without this recipe (older game data)
	if ((f.time.step + seen.unit * Shape::AMBIENT_STAGGER) % recipe.period != 0) return;
	const DetailBand detail = DetailOf(f.config, seen.dist, seen.icon, e.fullOpen, e.anyOpen);
	if (e.gates.Of(Gate::Ambient) == Why::Guard && !EconomyIndicator(kind, detail)) return;
	if (((seen.sample->flags & UnitFlag::Active) == 0 && !SelfStealth(*seen.sample)) || detail == DetailBand::None) return;
	const Faction faction = seen.def->faction;
	const bool smoky = faction == Faction::Human || faction == Faction::Arachnid;     // DESIGN: U.AmbientParts' factions
	const auto shows = [smoky, detail](const Part& p) { return PartShows(p, smoky, detail); };
	if (std::none_of(recipe.parts.begin(), recipe.parts.end(), shows)) return;
	UnitNow u;
	u.pos = seen.pos;
	u.radius = seen.def->radius;
	u.height = seen.def->height;
	if (e.world.unit != nullptr && !e.world.unit(e.world.ctx, seen.unit, u)) return;
	if (!f.fullView && e.world.unit != nullptr && !u.visible) return;
	AmbientLane* lane = nullptr;
	if (e.counters != nullptr && !e.counters->trace.lanes.empty() && seen.allied && seen.visible
		&& (EconomyIndicator(kind, detail) || kind == AmbientKind::Stealth || kind == AmbientKind::Jammer))
		lane = e.counters->trace.Get(seen.unit);
	if (lane != nullptr) ++lane->eligible;
	if (!Admit(e, Priority::Ambient)) return;
	const auto births = [&s]() {
		uint32_t total = 0;
		for (const auto& pool : s.pools) total += pool.added;
		return total;
	};
	const uint32_t before = lane != nullptr ? births() : 0;
	const float gy = GroundAt(e, u.pos.x, u.pos.z);
	Reseed(s, Seed::Ambient, seen.unit, f.time.step);
	for (const Part& p : recipe.parts) {
		if (!shows(p)) continue;
		float y = u.pos.y + u.height * Shape::AMBIENT_BASE;
		if (p.at == Place::Top) y = u.pos.y + u.height * Shape::AMBIENT_TOP;
		else if (p.at == Place::Ground) y = std::max(gy, 0.0f) + Shape::AMBIENT_LIFT;
		UnitNow from = u;
		Vec3 top;
		if (p.at == Place::Top && e.world.bone != nullptr && e.world.bone(e.world.ctx, seen.unit, -1, top)) {
			from.pos.x = top.x;     // over the highest piece, not the middle of the footprint
			from.pos.z = top.z;
		}
		Pulse(s, f, p, from, AmbientColour(f, e, faction, p, gy), y);
		Count(e, &Counters::ambient, static_cast<uint32_t>(p.count));
	}
	if (lane != nullptr) {
		++lane->admitted;
		const uint32_t added = births() - before;
		if (added == 0) return;
		if (lane->first < 0) lane->first = f.time.step;
		lane->last = f.time.step;
		lane->actual += added;
	}
}

} // namespace

void ClearDamaged(UnitFxState& s) {
	s.hits.clear();
	while (s.damaged.Size() > 0) Forget(s, s.damaged.IdOf(s.damaged.Size() - 1));
}

float UnitSize(const UnitFxConfig& c, const Core::Fx::UnitDefFx& def) {
	return SizeFactor(c, def.radius) * (IsStructure(def) ? c.structure_size : 1.0f);
}

DamageLook DamageLookOf(const UnitFxConfig& c, const Core::Fx::UnitDefFx& def) {
	if (def.xsize <= 0 || def.zsize <= 0 || def.height <= 0.0f || c.elmos_per_u <= 0.0f) return {1, UnitSize(c, def)};
	const float volume = static_cast<float>(def.xsize) * static_cast<float>(def.zsize) * def.height / c.elmos_per_u;
	if (volume > c.damage_volume_big) return {3, c.damage_scale_big};
	if (volume > c.damage_volume_mid) return {2, c.damage_scale_mid};
	return {1, 1.0f};
}

void PollDamage(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> units) {
	const int32_t cap = IndicatorCap(f, e, Gate::Damage, f.config.damage_caps);
	if (!e.gates.Indicators(Gate::Damage) || cap <= 0) {
		CountClosed(e, Gate::Damage);
		ClearDamaged(s);
		if (e.counters != nullptr) e.counters->units = 0;
		return;
	}
	if (FiresGoOut(f.config)) LookForHits(s, f, units);
	std::vector<Candidate> found;
	for (size_t i = 0; i < units.size(); i++) {
		const SeenUnit& u = units[i];
		if (u.sample == nullptr) continue;
		if (HealthBandOf(f.config, u.sample->health, u.sample->maxHealth, u.sample->build) == HealthBand::None) continue;
		if (FiresGoOut(f.config) && BurnAt(f.config, HitStepOf(s, u.unit), f.time.step) == Burn::Out) continue;   // takes no place under the cap
		if (e.gates.Of(Gate::Damage) == Why::Guard && DetailOf(f.config, u.dist, u.icon, e.fullOpen, e.anyOpen) == DetailBand::None) continue;
		if ((u.sample->flags & UnitFlag::Cloaked) != 0 && !u.allied && !f.fullView) CountSkip(e, Skip::Cloak);
		else if (f.fullView || u.visible) found.push_back({u.dist, u.unit, static_cast<int32_t>(i)});
		else CountSkip(e, Skip::Los);
	}
	if (found.empty() && e.gates.Of(Gate::Damage) == Why::Guard) CountClosed(e, Gate::Damage);
	if (static_cast<int32_t>(found.size()) > cap) CountSkip(e, Skip::Cap);
	KeepNearest(found, cap);
	std::vector<int32_t> kept;
	kept.reserve(found.size());
	for (const Candidate& c : found) kept.push_back(c.unit);
	std::sort(kept.begin(), kept.end());
	for (int32_t slot = s.damaged.Size() - 1; slot >= 0; slot--) {     // downwards: a removal moves the last slot here
		const int32_t id = s.damaged.IdOf(slot);
		if (!std::binary_search(kept.begin(), kept.end(), id)) Forget(s, id);
	}
	for (const Candidate& c : found) {
		Look(s, f, e, units[static_cast<size_t>(c.at)]);
		if (const auto slot = s.damaged.SlotOf(c.unit); slot != Core::DenseIndex::NONE) s.hit[slot] = HitStepOf(s, c.unit);
	}
	if (e.counters != nullptr) e.counters->units = static_cast<uint32_t>(s.damaged.Size());
}

// KT1 hot
void EmitDamage(UnitFxState& s, const Frame& f, const Env& e) {
	for (const int32_t unit : s.damaged.AscendingIds()) EmitUnit(s, f, e, unit, s.damaged.SlotOf(unit));
}

void UnitGone(UnitFxState& s, int32_t unit) {
	Forget(s, unit);
	// A destination-only charge cannot detect removal by polling its source.
	std::erase_if(s.teleports, [unit](const Teleporting& t) { return t.destinationOnly && t.unit == unit; });
}

void SmokeWreck(UnitFxState& s, const Frame& f, const Env& e, int32_t feature, const Vec3& pos, float radius, float height,
	Faction faction, uint32_t serial) {
	const UnitFxConfig& c = f.config;
	if (!e.gates.Open(Gate::Damage) || !SeenAt(f, e, Up(pos, height))) return;
	// PARITY: lua/sim/Unit.lua CreateWreckageProp: only a wreck on land smokes, none afloat or sunk. A hovercraft's layer
	// changes 0.1 map units below the surface
	constexpr float SHORE = -0.8f;     // PARITY: as LayerTransition.h HOVER_CHANGE_OFFSET
	if (GroundAt(e, pos.x, pos.z) < SHORE) return;
	const float sizes = (4.0f * radius * Shape::WRECK_SIDE + height) / std::max(c.elmos_per_u, 1.0f);     // length, width and height, U
	const int32_t spots = std::clamp(1 + static_cast<int32_t>(c.lingering_per_u * sizes), 1, std::max(c.lingering_spots, 1));
	Reseed(s, Seed::Lingering, feature, 0);
	for (int32_t i = 0; i < spots && static_cast<int32_t>(s.lingering.size()) < c.lingering_max; i++) {
		const float angle = s.random.Unit() * Shape::TAU, reach = radius * Shape::BODY_SPREAD * s.random.Unit(), k = s.random.Unit();
		const Vec3 at{pos.x + std::cos(angle) * reach, pos.y + height * Shape::LINGER_HEIGHT, pos.z + std::sin(angle) * reach};
		const float seconds = c.lingering_min_s + (c.lingering_s - c.lingering_min_s) * k;
		const float size = c.lingering_size_min + (c.lingering_size_max - c.lingering_size_min) * k;
		s.lingering.push_back({at, size, TimeOfStep(f.time.step + Core::Rate::Steps(seconds)), TimeOfStep(f.time.step),
			TimeOfStep(f.time.step), faction, feature, serial});
	}
}

void EmitLingering(UnitFxState& s, const Frame& f, const Env& e) {
	const bool own = !e.book->wreckSmoke.parts.empty();
	const Recipe& smoke = own ? e.book->wreckSmoke : e.book->damage[static_cast<int>(Faction::Human)][0];
	for (size_t i = 0; i < s.lingering.size();) {
		Lingering& l = s.lingering[i];
		const int32_t until = StepOfTime(l.until);
		if (f.time.step >= until) {
			l = s.lingering.back();
			s.lingering.pop_back();
			continue;
		}
		if (f.time.step >= StepOfTime(l.next)) {
			l.next = TimeOfStep(f.time.step + Core::Rate::Every(f.config.lingering_every_s));
			if (e.gates.Open(Gate::Damage) && !smoke.parts.empty() && SeenAt(f, e, l.pos) && Admit(e, Priority::Ambient)) {
				const float fade = static_cast<float>(until - f.time.step) / static_cast<float>(std::max(until - StepOfTime(l.from), 1));
				Part q = smoke.parts[0];
				Rgb colour = PartColour(f, l.faction, q);
				if (!own) {     // the human light smoke, without its tints
					q.pool = Made(s, Pool::Wreck) ? Pool::Wreck : q.pool;
					q.sprite = Pool::Count;
					q.grey = q.dark = q.gravity = 0.0f;
					colour = Role(f, l.faction, PaletteRole::Smoke);
				}
				q.alpha *= Shape::LINGER_FADE_MIN + Shape::LINGER_FADE_VAR * fade;
				Reseed(s, Seed::Lingering, static_cast<int32_t>(i), f.time.step);
				EmitPart(s, f, q, l.pos, colour, l.size);
				Count(e, &Counters::wreck);
			}
		}
		i++;
	}
}

void PollAmbient(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> structures) {
	const int32_t cap = IndicatorCap(f, e, Gate::Ambient, f.config.ambient_caps);
	s.ambient.clear();
	if (e.counters != nullptr) e.counters->ambUnits = 0;
	if (!e.gates.Indicators(Gate::Ambient) || cap <= 0) {
		CountClosed(e, Gate::Ambient);
		return;
	}
	std::vector<Candidate> found, gates;
	for (const SeenUnit& u : structures) {
		if (u.icon || u.def == nullptr || u.sample == nullptr || AmbientOf(u) == AmbientKind::None) continue;   // an icon takes no place
		if (AmbientSuppressed(f, u)) continue;
		if (u.def->ambient == AmbientKind::MusterGate) {
			if (GateLit(f, e, u)) gates.push_back({u.dist, u.unit, 0});
			continue;
		}
		if (u.def->ambient == AmbientKind::Radar) {
			if (RadarLit(f, e, u)) gates.push_back({u.dist, u.unit, 0});
			continue;
		}
		if (e.gates.Of(Gate::Ambient) == Why::Guard) {
			if ((u.sample->flags & UnitFlag::Active) == 0 || (!f.fullView && !u.allied && (u.sample->flags & UnitFlag::Cloaked) != 0)) continue;
			if (!EconomyIndicator(AmbientOf(u), DetailOf(f.config, u.dist, u.icon, e.fullOpen, e.anyOpen))) continue;
		}
		if ((f.fullView || u.visible) && u.sample->build >= 1.0f) found.push_back({u.dist, u.unit, 0});
	}
	if (found.empty() && e.gates.Of(Gate::Ambient) == Why::Guard) CountClosed(e, Gate::Ambient);
	if (static_cast<int32_t>(found.size() + gates.size()) > cap) CountSkip(e, Skip::Cap);
	KeepNearest(found, cap);
	for (const Candidate& c : found) s.ambient.push_back(c.unit);
	// Decorative lights take only remaining slots, never evict an existing indicator.
	KeepNearest(gates, cap - static_cast<int32_t>(found.size()));
	for (const Candidate& c : gates) s.ambient.push_back(c.unit);
	if (e.counters != nullptr) e.counters->ambUnits = static_cast<uint32_t>(s.ambient.size());
}

void EmitAmbient(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> structures) {
	if (!e.gates.Indicators(Gate::Ambient)) return;
	for (const int32_t unit : s.ambient) {
		const auto it = std::lower_bound(structures.begin(), structures.end(), unit,
			[](const SeenUnit& u, int32_t id) { return u.unit < id; });
		if (it != structures.end() && it->unit == unit) EmitStructure(s, f, e, *it);
	}
}

} // namespace KT1::UnitFx
