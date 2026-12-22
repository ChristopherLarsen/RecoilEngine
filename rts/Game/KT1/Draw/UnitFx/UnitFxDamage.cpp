/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: damage smoke and fire, the smoke left by a unit that died burning, and structure ambience (LUA-FREE D03;
// gfx_unit_fx.lua Poll, EmitDamage, UnitDestroyed, EmitLingering, AmbientPoll, EmitAmbient).

#include <algorithm>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

using Core::Fx::AmbientKind;
using Core::Fx::Faction;
using Core::Fx::Priority;
namespace UnitDefFlag = Core::Fx::UnitDefFlag;
namespace UnitFlag = Core::Fx::UnitFlag;

struct Candidate { float dist = 0.0f; int32_t unit = -1; int32_t at = 0; };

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

// a point on the body, else near the top (the Lua's Point)
Vec3 PointOn(KT1::FxDraw::Random& r, const UnitNow& u, bool onBody) {
	const float angle = r.Unit() * Shape::TAU;
	const float reach = u.radius * (onBody ? Shape::BODY_SPREAD : Shape::TOP_SPREAD) * r.Unit();
	const float y = onBody ? u.height * (Shape::BODY_LOW + Shape::BODY_RANGE * r.Unit()) : u.height * Shape::TOP_HEIGHT;
	return {u.pos.x + std::cos(angle) * reach, u.pos.y + y, u.pos.z + std::sin(angle) * reach};
}

// damage smoke and fire come from a random bone of the def's listed damage bones (with offsets), else a random piece of the model,
// and follow it (the original picks one at random each time); without a model, from a point on the body
Vec3 DamageSpot(KT1::FxDraw::Random& r, const Env& e, int32_t unit, const UnitNow& u, bool onBody, int32_t) {
	constexpr int32_t PICKS = 1 << 16;   // DESIGN: range of the random pick the world reduces to its bones
	const Vec3 scattered = PointOn(r, u, onBody);
	Vec3 at;
	if (e.world.bone == nullptr || !e.world.bone(e.world.ctx, unit, r.Int(0, PICKS - 1), at)) return scattered;
	return at;
}

void CountDamage(const Env& e, const Part& p) {
	const uint32_t n = static_cast<uint32_t>(p.count);
	if (p.pool == Pool::Spark) {
		Count(e, &Counters::sparks, n);
	} else if (p.pool == Pool::Glow) {
		Count(e, &Counters::glows, n);
		if (p.role == static_cast<int8_t>(PaletteRole::Main)) Count(e, &Counters::fire, n);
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
	const Recipe* groups[3] = {};
	int32_t n = 0;
	const Recipe& own = e.book->structure[band >= static_cast<int32_t>(HealthBand::Heavy) ? 1 : 0];   // light, heavy
	if (key.structure && band > 0 && !own.parts.empty()) {   // a building has its own recipe in place of the faction's steps
		groups[n++] = &own;
	} else {
		for (int32_t g = std::min(band, 3) - 1; g >= 0; g--) {   // highest step first
			const Recipe& r = e.book->damage[static_cast<int>(key.faction)][g];
			if (!r.parts.empty()) groups[n++] = &r;
		}
	}
	const int32_t tick = f.time.step - StepOfTime(s.since[slot]);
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
	if (!e.gates.Open(Gate::Damage)) return;
	const DetailBand detail = e.world.unit != nullptr ? DetailOf(f.config, now.dist, now.icon, e.fullOpen, e.anyOpen) : key.detail;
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
			if (!DuePart(f.config, in, plume, tick, detail, p) || !AdmitOrSkip(e, Priority::State)) continue;
			const Rgb colour = PartColour(f, key.faction, p);
			if (detail != DetailBand::None) p.count *= std::max(1, s.plays[slot]);     // bigger units play the effect more times; an icon shows one puff
			for (int32_t i = 0; i < p.count; i++) {
				const Vec3 at = DamageSpot(s.random, e, unit, now, p.onBody, i);
				EmitPart(s, f, p, at, colour, mul);
			}
			CountDamage(e, p);
		}
	if (!burst || detail == DetailBand::None || key.submarine) return;
	for (const Part& b : e.book->burst[static_cast<int>(key.faction)].parts) {
		const Rgb colour = PartColour(f, key.faction, b);
		for (int32_t i = 0; i < b.count; i++) {
			const Vec3 at = DamageSpot(s.random, e, unit, now, true, i);
			EmitPart(s, f, b, at, colour, mul);
		}
	}
	Count(e, &Counters::bursts);
}

// the ambient effect a structure shows; a mobile jammer or stealth field shows it too (the Lua's Info)
AmbientKind AmbientOf(const Core::Fx::UnitDefFx& def) {
	return (def.ambient == AmbientKind::Jammer || def.ambient == AmbientKind::Stealth || IsStructure(def)) ? def.ambient : AmbientKind::None;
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

void EmitStructure(UnitFxState& s, const Frame& f, const Env& e, const SeenUnit& seen) {
	if (seen.def == nullptr || seen.sample == nullptr) return;
	if (!f.fullView && (!seen.visible || (!seen.allied && (seen.sample->flags & UnitFlag::Cloaked) != 0))) return;
	const AmbientKind kind = AmbientOf(*seen.def);
	if (kind == AmbientKind::None) return;
	const Recipe& recipe = e.book->ambient[static_cast<int>(kind) - 1];
	if (recipe.parts.empty() || recipe.period <= 0) return;   // a book without this recipe (older game data)
	if ((f.time.step + seen.unit * Shape::AMBIENT_STAGGER) % recipe.period != 0) return;
	const DetailBand detail = DetailOf(f.config, seen.dist, seen.icon, e.fullOpen, e.anyOpen);
	if ((seen.sample->flags & UnitFlag::Active) == 0 || detail == DetailBand::None) return;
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
	if (!Admit(e, Priority::Ambient)) return;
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
}

} // namespace

void ClearDamaged(UnitFxState& s) {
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
	const int32_t cap = CapAt(f.config.damage_caps, f.scale);
	if (!e.gates.Open(Gate::Damage) || cap <= 0) {
		CountClosed(e, Gate::Damage);
		ClearDamaged(s);
		return;
	}
	std::vector<Candidate> found;
	for (size_t i = 0; i < units.size(); i++) {
		const SeenUnit& u = units[i];
		if (u.sample == nullptr) continue;
		if (HealthBandOf(f.config, u.sample->health, u.sample->maxHealth, u.sample->build) == HealthBand::None) continue;
		if ((u.sample->flags & UnitFlag::Cloaked) != 0 && !u.allied && !f.fullView) CountSkip(e, Skip::Cloak);
		else if (f.fullView || u.visible) found.push_back({u.dist, u.unit, static_cast<int32_t>(i)});
		else CountSkip(e, Skip::Los);
	}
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
	for (const Candidate& c : found) Look(s, f, e, units[static_cast<size_t>(c.at)]);
	if (e.counters != nullptr) e.counters->units = static_cast<uint32_t>(s.damaged.Size());
}

// KT1 hot
void EmitDamage(UnitFxState& s, const Frame& f, const Env& e) {
	for (const int32_t unit : s.damaged.AscendingIds()) EmitUnit(s, f, e, unit, s.damaged.SlotOf(unit));
}

void UnitGone(UnitFxState& s, const Frame& f, const Env& e, int32_t unit, const Vec3& pos, float height, bool quiet) {
	const Core::DenseIndex::Slot slot = s.damaged.SlotOf(unit);
	if (slot == Core::DenseIndex::NONE) return;
	const EmitterKey key = s.key[slot];
	const float size = s.size[slot];
	Forget(s, unit);
	if (quiet) return;   // reclaimed or captured
	bool smoke = false;   // a unit dying past the second step leaves smoke if any step it reached smokes
	for (int32_t g = 0; g < std::min(static_cast<int32_t>(key.health), 3); g++) {
		const Recipe& r = e.book->damage[static_cast<int>(key.faction)][g];
		smoke = smoke || std::any_of(r.parts.begin(), r.parts.end(),
			[](const Part& p) { return p.role == static_cast<int8_t>(PaletteRole::Smoke); });
	}
	if (key.health < HealthBand::Medium || !smoke || key.detail == DetailBand::None ||
		!SeenAt(f, e, Up(pos, height))) return;
	if (static_cast<int32_t>(s.lingering.size()) >= f.config.lingering_max) return;
	const float until = TimeOfStep(f.time.step + Core::Rate::Steps(f.config.lingering_s));
	s.lingering.push_back({Up(pos, height * Shape::LINGER_HEIGHT), size, until, TimeOfStep(f.time.step), key.faction});
}

void EmitLingering(UnitFxState& s, const Frame& f, const Env& e) {
	const Recipe& light = e.book->damage[static_cast<int>(Faction::Human)][0];
	const int32_t whole = std::max(Core::Rate::Steps(f.config.lingering_s), 1);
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
			if (e.gates.Open(Gate::Damage) && !light.parts.empty() && SeenAt(f, e, l.pos) && Admit(e, Priority::Ambient)) {
				const float fade = static_cast<float>(until - f.time.step) / static_cast<float>(whole);
				Part q = light.parts[0];     // the human light smoke, fading, without its tints
				q.pool = Made(s, Pool::Wreck) ? Pool::Wreck : q.pool;
				q.sprite = Pool::Count;
				q.grey = q.dark = q.gravity = 0.0f;
				q.alpha *= Shape::LINGER_FADE_MIN + Shape::LINGER_FADE_VAR * fade;
				Reseed(s, Seed::Lingering, static_cast<int32_t>(i), f.time.step);
				EmitPart(s, f, q, l.pos, Role(f, l.faction, PaletteRole::Smoke), l.size);
				Count(e, &Counters::wreck);
			}
		}
		i++;
	}
}

void PollAmbient(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> structures) {
	const int32_t cap = CapAt(f.config.ambient_caps, f.scale);
	s.ambient.clear();
	if (e.counters != nullptr) e.counters->ambUnits = 0;
	if (!e.gates.Open(Gate::Ambient) || cap <= 0) {
		CountClosed(e, Gate::Ambient);
		return;
	}
	std::vector<Candidate> found;
	for (const SeenUnit& u : structures) {
		if (u.icon || u.def == nullptr || u.sample == nullptr || AmbientOf(*u.def) == AmbientKind::None) continue;   // an icon takes no place
		if ((f.fullView || u.visible) && u.sample->build >= 1.0f) found.push_back({u.dist, u.unit, 0});
	}
	if (static_cast<int32_t>(found.size()) > cap) CountSkip(e, Skip::Cap);
	KeepNearest(found, cap);
	for (const Candidate& c : found) s.ambient.push_back(c.unit);
	if (e.counters != nullptr) e.counters->ambUnits = static_cast<uint32_t>(s.ambient.size());
}

void EmitAmbient(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> structures) {
	if (!e.gates.Open(Gate::Ambient)) return;
	for (const int32_t unit : s.ambient) {
		const auto it = std::lower_bound(structures.begin(), structures.end(), unit,
			[](const SeenUnit& u, int32_t id) { return u.unit < id; });
		if (it != structures.end() && it->unit == unit) EmitStructure(s, f, e, *it);
	}
}

} // namespace KT1::UnitFx
