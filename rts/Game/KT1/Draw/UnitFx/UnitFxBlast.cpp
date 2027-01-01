/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: craters, burning plants, charged and XL beam hits and the scorch under a new unit wreck (LUA-FREE D03;
// gfx_unit_fx.lua Crater, Ignite, Char, Burn, WeaponHit, EmitTrees, CraterExpire, FeatureCreated). Marks share one ring,
// gone from its oldest end only; the caller places and removes the decals (Draw/Decals).

#include <algorithm>
#include <cstdio>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

using Core::Fx::BlastClass;
using Core::Fx::Faction;
using Core::Fx::Priority;
using KT1::FxDecals::DecalOp;
using KT1::FxDecals::DecalRequest;
using KT1::FxDecals::MarkKind;
namespace WeaponFlag = Core::Fx::WeaponFlag;

const char* ClassName(BlastClass c) {
	switch (c) {
		case BlastClass::SmallArms: return "small_arms";
		case BlastClass::TankShell: return "tank_shell";
		case BlastClass::Artillery: return "artillery";
		case BlastClass::BuildingDeath: return "building_death";
		case BlastClass::ExperimentalDeath: return "experimental_death";
		case BlastClass::None: break;
	}
	return "";
}

const CraterRow* RowOf(const UnitFxConfig& c, BlastClass cls) {
	const std::string_view name = ClassName(cls);
	for (const CraterRow& row : c.craters)
		if (row.blast_class == name) return &row;
	return nullptr;
}

// whole steps of a time, rounded down (the Lua's floor(seconds x steps per second))
int32_t WholeSteps(float seconds) {
	return static_cast<int32_t>(std::floor(seconds * static_cast<float>(Core::Rate::StepsPerSecond())));
}

// the texture format of the config with its %s (biome) and %d (variant) filled in
std::string CraterTexture(const std::string& format, std::string_view biome, int32_t variant) {
	static constexpr std::string_view known[] = {"meadow", "tundra", "dunes", "badlands", "ember", "lunar"};
	const bool has = std::find(std::begin(known), std::end(known), biome) != std::end(known);
	std::string out = format;
	if (const size_t at = out.find("%s"); at != std::string::npos) out.replace(at, 2, has ? biome : known[0]);   // DESIGN: "%s" is two characters
	if (const size_t at = out.find("%d"); at != std::string::npos) out.replace(at, 2, std::to_string(variant));   // DESIGN: "%d" is two characters
	return out;
}

DecalRequest MarkOf(MarkKind kind, const std::string& texture, const Vec3& at, float size, float rotation, float alpha, float life) {
	DecalRequest r;
	r.op = DecalOp::Create;
	r.kind = kind;
	std::snprintf(r.texture, sizeof(r.texture), "%s", texture.c_str());
	r.x = at.x;
	r.z = at.z;
	r.halfX = r.halfZ = size;
	r.rotation = rotation;
	r.alpha = alpha;
	r.alphaFalloff = life > 0.0f ? alpha / life : 0.0f;
	return r;
}

void IntoRing(UnitFxState& s, const Frame& f, const Vec3& at, float life, const DecalRequest& request, DecalOut& out) {
	s.craters.push_back({at, -1, TimeOfStep(f.time.step), life});
	out.wanted.push_back({static_cast<int32_t>(s.craters.size()) - 1, request});
}

void DropOldest(UnitFxState& s, DecalOut& out) {
	if (s.craters.front().decal > 0) out.removed.push_back(s.craters.front().decal);
	s.craters.erase(s.craters.begin());
}

// a scorch of the biome at a point: burnt plants, new wrecks, heavy hits
void Scar(UnitFxState& s, const Frame& f, const Env& e, MarkKind kind, const Vec3& at, float size, float alpha, float life,
	const float* tint, DecalOut& out) {
	const int32_t pick = s.random.Int(0, static_cast<int32_t>(e.scars.size()) - 1);
	DecalRequest r = MarkOf(kind, e.scars[static_cast<size_t>(pick)], at, size, s.random.Unit() * Shape::TAU, alpha, life);
	if (tint != nullptr) {
		std::copy(tint, tint + 3, r.tint);   // DESIGN: red, green, blue
		r.tint[3] = Shape::BURN_TINT_ALPHA;
	}
	IntoRing(s, f, at, life, r, out);
}

void Char(UnitFxState& s, const Frame& f, const Env& e, const Vec3& at, float radius, DecalOut& out) {
	if (e.scars.empty()) return;
	const UnitFxConfig& c = f.config;
	Scar(s, f, e, MarkKind::Scorch, at, radius * c.char_size, c.char_alpha, c.char_life, nullptr, out);
	Count(e, &Counters::charred);
}

void DigCrater(UnitFxState& s, const Frame& f, const Env& e, const BlastIn& in, DecalOut& out) {
	const bool death = in.cls == BlastClass::BuildingDeath || in.cls == BlastClass::ExperimentalDeath;
	if (e.criteriaDeaths && death) return;     // a death's mark is the criteria effects' scorch
	const CraterRow* row = RowOf(f.config, in.cls);
	if (row == nullptr || row->size <= 0.0f) return;
	if (in.groundY <= 0.0f) return Count(e, &Counters::craterWater);
	if (in.pos.y - in.groundY > f.config.crater_air) return Count(e, &Counters::craterAir);
	if (!e.gates.Open(Gate::Decals)) return CountClosed(e, Gate::Decals);
	const int32_t cap = CapAt(f.config.crater_caps, f.scale);
	if (cap <= 0) return;
	const Vec3 at{in.pos.x, in.groundY, in.pos.z};
	if (!SeenAt(f, e, at)) return CountSkip(e, Skip::Los);
	const std::string texture = CraterTexture(f.config.crater_texture, e.biome, s.random.Int(1, 2));   // DESIGN: two textures a biome
	DecalRequest r = MarkOf(MarkKind::Crater, texture, at, row->size, s.random.Unit() * Shape::TAU, 1.0f, row->life);
	r.normalMap = 1;
	s.craters.push_back({at, -1, TimeOfStep(f.time.step), row->life});
	while (static_cast<int32_t>(s.craters.size()) > cap) DropOldest(s, out);
	out.wanted.push_back({static_cast<int32_t>(s.craters.size()) - 1, r});
	Count(e, &Counters::craters);
}

// A replaced id can ignite in the same draw as the previous plant's removal.
bool NewFire(UnitFxState& s, const BurnCandidate& p) {
	const auto at = std::lower_bound(s.burnt.begin(), s.burnt.end(), p.feature);
	if (at == s.burnt.end() || at->feature != p.feature) return true;
	if (at->serial == p.serial) return false;
	FeatureGone(s, p.feature);
	return true;
}

void Light(UnitFxState& s, const Frame& f, const Env& e, const BurnCandidate& p) {
	const auto at = std::lower_bound(s.burnt.begin(), s.burnt.end(), p.feature);
	s.burnt.insert(at, BurnKey{p.feature, p.serial});
	const float seconds = f.config.burn_s[0] + (f.config.burn_s[1] - f.config.burn_s[0]) * s.random.Unit();
	const float burn = TimeOfStep(WholeSteps(seconds));
	s.burning.push_back({p.feature, p.points, p.pos, std::max(p.height, Shape::PLANT_HEIGHT_MIN),
		TimeOfStep(f.time.step), burn, 0});
	Count(e, &Counters::treesLit);
}

void Ignite(UnitFxState& s, const Frame& f, const Env& e, const BlastIn& in, std::span<const BurnCandidate> plants) {
	const CraterRow* row = RowOf(f.config, in.cls);
	if (row == nullptr || row->ignite_reach <= 0.0f) return;
	if (!e.gates.Open(Gate::Trees)) return CountClosed(e, Gate::Trees);
	const int32_t cap = CapAt(f.config.tree_caps, f.scale);
	if (cap <= 0) return;
	for (const BurnCandidate& p : plants) {
		if (p.points <= 0 || !NewFire(s, p) || !SeenAt(f, e, p.pos)) continue;
		if (static_cast<int32_t>(s.burning.size()) >= cap) return CountSkip(e, Skip::Cap);
		Light(s, f, e, p);
	}
}

void ChargedHit(UnitFxState& s, const Frame& f, const Env& e, const BlastIn& in, float factor, const Rgb& colour, DecalOut& out) {
	const HeavyShotLook& h = f.config.heavy;
	const Vec3& at = in.pos;
	KT1::FxDraw::ParticlePool& glow = PoolIn(s, Pool::Glow);
	Mote(glow, Up(at, Shape::HIT_LIFT), {}, f.time.now, h.charged_life, h.charged_flash * factor,
		h.charged_flash * factor * Shape::HIT_END, colour, 1.0f);
	const float speed = h.charged_ring * factor / h.charged_life;
	for (int32_t i = 1; i <= h.charged_ring_count; i++) {
		const float a = Shape::TAU * static_cast<float>(i) / static_cast<float>(h.charged_ring_count);
		Mote(glow, Up(at, Shape::HIT_RING_LIFT), {std::cos(a) * speed, 0.0f, std::sin(a) * speed}, f.time.now, h.charged_life,
			Shape::HIT_RING_SIZE * factor, Shape::HIT_RING_END * factor, colour, Shape::HIT_RING_ALPHA);
	}
	const bool onGround = in.groundY > 0.0f && at.y - in.groundY < Shape::BURN_MAX_HEIGHT;
	if (onGround && e.gates.Open(Gate::Decals) && !e.scars.empty())
		Scar(s, f, e, MarkKind::Weapon, at, h.charged_scorch * factor, Shape::BURN_ALPHA, h.charged_scorch_life, nullptr, out);
	Count(e, &Counters::chargedHits);
}

void BeamHit(UnitFxState& s, const Frame& f, const Env& e, const BlastIn& in, const Rgb& colour, DecalOut& out) {
	const HeavyShotLook& h = f.config.heavy;
	Mote(PoolIn(s, Pool::Glow), Up(in.pos, Shape::BEAM_LIFT), {}, f.time.now, h.beam_light_life, h.beam_light,
		h.beam_light * Shape::BEAM_END, colour, Shape::BEAM_ALPHA);
	const bool onGround = in.groundY > 0.0f && in.pos.y - in.groundY < Shape::BURN_MAX_HEIGHT;
	if (onGround && e.gates.Open(Gate::Decals) && !e.scars.empty()) {
		const float tint[3] = {colour.r * Shape::TINT_R + Shape::TINT_R_ADD, colour.g * Shape::TINT_G, colour.b * Shape::TINT_B};
		Scar(s, f, e, MarkKind::Weapon, in.pos, h.beam_burn * h.beam_burn_size, Shape::BURN_ALPHA, h.beam_burn_life, tint, out);
	}
	Count(e, &Counters::xlBeamHits);
}

void WeaponHit(UnitFxState& s, const Frame& f, const Env& e, const BlastIn& in, DecalOut& out) {
	if (in.weapon == nullptr) return;
	const bool charged = (in.weapon->flags & WeaponFlag::Charged) != 0, beam = (in.weapon->flags & WeaponFlag::XlBeam) != 0;
	if (!(charged || beam) || !Made(s, Pool::Glow)) return;
	if (!SeenAt(f, e, in.pos)) return CountSkip(e, Skip::Los);
	if (!e.gates.Open(Gate::Decals) && !e.gates.Open(Gate::Abilities)) return;
	const int tier = std::clamp(static_cast<int>(in.weapon->tier), 0, static_cast<int>(Core::Fx::Tier::Count) - 1);
	const Rgb colour = Energy(f, in.weapon->faction);
	if (charged && e.gates.Open(Gate::Abilities)) ChargedHit(s, f, e, in, f.config.charge.tier_factor[tier], colour, out);
	if (beam) BeamHit(s, f, e, in, colour, out);     // the end light has no switch of its own (as the Lua)
}

// the parts of a burning plant at this step: fire while it burns, the smoulder after; at half detail the smoke only
void BurnPulse(UnitFxState& s, const Frame& f, const Env& e, const BurningPlant& b, const PlantNow& now, int32_t tick,
	int32_t burnSteps) {
	const DetailBand detail = DetailOf(f.config, now.dist, false, e.fullOpen, e.anyOpen);
	if (detail == DetailBand::None) return;
	const bool fire = tick < burnSteps;
	const Recipe& recipe = fire ? e.book->treeFire : e.book->treeSmoulder;
	const auto shows = [tick, fire, detail](const Part& p) {
		return tick % p.every == 0 && !(fire && detail == DetailBand::Half && p.pool != Pool::Smoke);
	};
	if (std::none_of(recipe.parts.begin(), recipe.parts.end(), shows) || !Admit(e, Priority::Ambient)) return;
	const bool fallen = std::fabs(now.rotX) + std::fabs(now.rotZ) > Shape::FALLEN_ROT;     // lying down: fire along the ground
	const float radius = std::max(now.radius > 0.0f ? now.radius : Shape::PLANT_RADIUS, Shape::PLANT_RADIUS_MIN);
	const float reach = b.points > 1 ? radius * Shape::PLANT_POINT : 0.0f;
	for (const Part& p : recipe.parts) {
		if (!shows(p)) continue;
		const Rgb colour = PartColour(f, Faction::Human, p);
		for (int32_t i = 1; i <= b.points; i++) {
			const float a = Shape::TAU * static_cast<float>(i) / static_cast<float>(b.points);
			float rise = b.height * (fallen ? Shape::FALLEN_HEIGHT : Shape::STANDING_HEIGHT);
			if (p.crown && !fallen) rise = b.height * (Shape::CROWN_LOW + Shape::CROWN_RANGE * s.random.Unit());
			const Vec3 at{b.pos.x + std::cos(a) * reach, b.pos.y + rise, b.pos.z + std::sin(a) * reach};
			for (int32_t k = 0; k < p.count; k++) EmitPart(s, f, p, at, colour, 1.0f);
		}
		if (p.pool == Pool::Glow) Count(e, &Counters::treeFire);
	}
}

} // namespace

// PlantFall already made the gameplay decision. Reuse only the visual part of a blast.
void OnPlantFire(UnitFxState& s, const Frame& f, const Env& e, const BurnCandidate& p) {
	if (!Made(s, Pool::Glow) || p.points <= 0 || !e.gates.Open(Gate::Trees) || !NewFire(s, p)) return;
	const int32_t cap = CapAt(f.config.tree_caps, f.scale);
	if (static_cast<int32_t>(s.burning.size()) >= cap || !SeenAt(f, e, p.pos)) return;
	const auto saved = s.random;
	Reseed(s, Seed::Tree, p.feature, f.time.step);
	Light(s, f, e, p);
	s.burning.back().direct = 1;
	s.random = saved;
}

void OnBlast(UnitFxState& s, const Frame& f, const Env& e, const BlastIn& in, std::span<const BurnCandidate> plants,
	DecalOut& out) {
	if (!Made(s, Pool::Glow)) return;
	Reseed(s, Seed::Blast, static_cast<int32_t>(in.pos.x) * 31 + static_cast<int32_t>(in.pos.z), f.time.step);   // DESIGN: 31 mixes the two coordinates into the seed
	DigCrater(s, f, e, in, out);
	Ignite(s, f, e, in, plants);
	WeaponHit(s, f, e, in, out);
}

void ExpireCraters(UnitFxState& s, const Frame& f, DecalOut& out) {
	while (!s.craters.empty()) {
		const Crater& c = s.craters.front();
		if (StepOfTime(c.born) + WholeSteps(c.life) > f.time.step) break;
		DropOldest(s, out);
	}
}

void EmitTrees(UnitFxState& s, const Frame& f, const Env& e, DecalOut& out) {
	for (size_t i = 0; i < s.burning.size();) {
		BurningPlant& b = s.burning[i];
		const int32_t start = StepOfTime(b.start), burnSteps = StepOfTime(b.burn);
		if (f.time.step >= start + burnSteps + Core::Rate::Steps(f.config.smoulder_s)) {
			s.burning.erase(s.burning.begin() + static_cast<std::ptrdiff_t>(i));
			continue;
		}
		const int32_t tick = f.time.step - start;
		PlantNow now;
		now.pos = b.pos;
		if (e.world.plant != nullptr && e.world.plant(e.world.ctx, b.feature, now)) b.pos = now.pos;     // knocked over, sinking
		if (!e.gates.Open(Gate::Trees) || !SeenAt(f, e, b.pos)) {
			i++;
			continue;
		}
		Reseed(s, Seed::Tree, b.feature, f.time.step);
		if (b.charred == 0 && tick >= burnSteps) {
			const float radius = std::max(now.radius > 0.0f ? now.radius : Shape::PLANT_RADIUS, Shape::PLANT_RADIUS_MIN);
			Char(s, f, e, b.pos, radius, out);
			b.charred = 1;
		}
		BurnPulse(s, f, e, b, now, tick, burnSteps);
		i++;
	}
}

void OnUnitWreck(UnitFxState& s, const Frame& f, const Env& e, const Vec3& pos, float radius, DecalOut& out) {
	if (!SeenAt(f, e, pos)) return;
	Count(e, &Counters::unitWrecks);
	if (e.criteriaDeaths || !e.gates.Open(Gate::Decals)) return;     // the criteria effects mark the death
	Reseed(s, Seed::Char, static_cast<int32_t>(pos.x), f.time.step);
	Char(s, f, e, pos, radius * Shape::WRECK_CHAR, out);
}

void ScorchGround(UnitFxState& s, const Frame& f, const Env& e, const Vec3& at, float size, float alpha, float life, DecalOut& out) {
	if (!e.scars.empty()) Scar(s, f, e, MarkKind::Scorch, at, size, alpha, life, nullptr, out);
}

float IgniteReach(const UnitFxConfig& c, BlastClass cls) {
	const CraterRow* row = RowOf(c, cls);
	return row != nullptr ? row->ignite_reach : 0.0f;
}

BlastClass BlastClassOf(std::string_view name) {
	for (const BlastClass c : {BlastClass::SmallArms, BlastClass::TankShell, BlastClass::Artillery, BlastClass::BuildingDeath,
		BlastClass::ExperimentalDeath})
		if (name == ClassName(c)) return c;
	return BlastClass::None;
}

void FeatureGone(UnitFxState& s, int32_t feature) {
	std::erase_if(s.burning, [feature](const BurningPlant& b) { return b.feature == feature; });
	const auto at = std::lower_bound(s.burnt.begin(), s.burnt.end(), feature);
	if (at != s.burnt.end() && at->feature == feature) s.burnt.erase(at);
}

} // namespace KT1::UnitFx
