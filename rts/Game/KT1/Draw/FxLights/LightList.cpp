/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxLights: the flash rules (LUA-FREE D04; LuaUI/fx/muzzle.lua and the planning and adding of gfx_fx_lights.lua).

#include "Game/KT1/Draw/FxLights/LightList.h"

#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Common/Rate.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>

namespace KT1::FxLights {
namespace {

namespace Flag = Core::Fx::WeaponFlag;
using Core::Fx::WeaponType;

constexpr std::string_view TYPE_NAMES[] = {"Other", "Cannon", "EmgCannon", "LaserCannon", "BeamLaser", "LightningCannon",
	"MissileLauncher", "StarburstLauncher", "Flame", "DGun", "AircraftBomb", "TorpedoLauncher", "Shield", "Melee"};
static_assert(std::size(TYPE_NAMES) == static_cast<size_t>(WeaponType::Melee) + 1);
constexpr std::string_view FALLBACK = "Cannon";   // DESIGN: muzzle.lua ForWeapon: a type without a row takes the Cannon row
constexpr float EXPIRY_SLACK = 0.005f;            // DESIGN: seconds, under a step and above a long game's float spacing

float Dist2(const Vec3& a, const Vec3& b) {
	const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return x * x + y * y + z * z;
}

// dropped, released quietly, not a shot, or switched off (a pooled shot has no light in the released pack)
bool Quiet(const Core::Fx::WeaponFx& w) {
	return (w.flags & (Flag::MuzzleOff | Flag::Pooled | Flag::Bomb)) != 0 || w.type == WeaponType::AircraftBomb ||
		w.type == WeaponType::TorpedoLauncher || w.type == WeaponType::Shield || w.type == WeaponType::Melee;
}

const MuzzleTypeRow* RowOf(const LightsConfig& c, std::string_view type) {
	for (const MuzzleTypeRow& r : c.types)
		if (r.weapon_type == type) return &r;
	return nullptr;
}

const Flash* FlashAt(const LightList& list, int32_t weaponDef) {
	if (weaponDef < 0 || static_cast<size_t>(weaponDef) >= list.flashes.size()) return nullptr;
	const Flash& f = list.flashes[weaponDef];
	return f.on ? &f : nullptr;
}

} // namespace

Flash FlashOf(const LightsConfig& c, const Core::Fx::WeaponFx& weapon, float stepSeconds) {
	Flash f;
	if (Quiet(weapon) || !(stepSeconds > 0.0f)) return f;
	const MuzzleTypeRow* row = RowOf(c, TYPE_NAMES[static_cast<size_t>(weapon.type)]);
	if (row == nullptr) row = RowOf(c, FALLBACK);
	if (row == nullptr) return f;

	f.on = true;
	f.color = {row->color[0], row->color[1], row->color[2]};
	if ((weapon.flags & Flag::MuzzleColour) != 0) {
		f.color = {weapon.muzzleRgb[0], weapon.muzzleRgb[1], weapon.muzzleRgb[2]};
	} else if (row->beam_color && (weapon.flags & Flag::BeamColour) != 0) {
		// DESIGN: muzzle.lua: the beam's colour halfway to white, so a dark beam still lights the ground
		f.color = {0.5f + 0.5f * weapon.beamRgb[0], 0.5f + 0.5f * weapon.beamRgb[1], 0.5f + 0.5f * weapon.beamRgb[2]};
	}
	const float size = std::sqrt(std::max(weapon.damage, 1.0f) / c.damage_ref);
	f.radius = std::clamp(row->radius * size, c.radius_min, c.radius_max);
	f.glow = std::clamp(size, c.glow_min, c.glow_max);
	// a whole number of steps: the engine light lives and decays by the step
	const long steps = std::max(1L, std::lround(row->life_s / stepSeconds));
	f.life = static_cast<float>(steps) * stepSeconds;
	f.decayPerStep = std::pow(c.light_end, 1.0f / static_cast<float>(steps));
	return f;
}

Flash ImpactFlashOf(const LightsConfig& c, const Core::Fx::WeaponFx& weapon, float stepSeconds) {
	Flash f;
	if (weapon.areaOfEffect < c.impact_area_min || !(stepSeconds > 0.0f)) return f;
	f.on = true;
	f.color = {c.impact_color[0], c.impact_color[1], c.impact_color[2]};
	f.radius = std::clamp(weapon.areaOfEffect * c.impact_reach, c.radius_min, c.radius_max);
	f.glow = std::clamp(std::sqrt(std::max(weapon.damage, 1.0f) / c.damage_ref), c.glow_min, c.glow_max);
	const long steps = std::max(1L, std::lround(c.impact_life_s / stepSeconds));
	f.life = static_cast<float>(steps) * stepSeconds;
	f.decayPerStep = std::pow(c.light_end, 1.0f / static_cast<float>(steps));
	return f;
}

float Envelope(const LightsConfig& c, float age) {
	if (age < 0.0f || age >= 1.0f) return 0.0f;
	if (age < c.attack) return age / c.attack;
	return std::pow(1.0f - (age - c.attack) / (1.0f - c.attack), c.decay_power);
}

Vec3 MuzzleOf(const Vec3& pos, const Vec3& velPerStep) {
	return {pos.x - velPerStep.x, pos.y - velPerStep.y, pos.z - velPerStep.z};
}

bool JustFired(const LightsConfig& c, const Vec3& shot, const Vec3& velPerStep, const Vec3& owner, float ownerRadius) {
	const float reach = ownerRadius + c.at_owner + std::sqrt(Dist2(velPerStep, {}));
	return Dist2(shot, owner) <= reach * reach;
}

// the shots of one step that are looked at: shots_max counts a step of 30 a second, so a longer step looks at more
static size_t ShotsLookedAt(const LightsConfig& c) {
	const int32_t most = std::max(c.shots_max, 0);
	return static_cast<size_t>(Core::Rate::IsSet() ? Core::PerStep::Budget(most, Core::Rate::StepsPerSecond()) : most);
}

int32_t PlanFlashes(const LightsConfig& c, const LightList& list, std::span<const ShotLight> shots, int32_t budget,
	const Vec3& camera, std::vector<PlannedLight>& out) {
	out.clear();
	const size_t looked = std::min(shots.size(), ShotsLookedAt(c));
	int32_t dropped = static_cast<int32_t>(shots.size() - looked);
	const float merge2 = c.merge * c.merge;
	for (size_t i = 0; i < looked; i++) {
		const ShotLight& s = shots[i];
		if (FlashAt(list, s.weaponDef) == nullptr) continue;
		const auto near = std::find_if(out.begin(), out.end(), [&](const PlannedLight& o) {
			return o.weaponDef == s.weaponDef && Dist2(o.pos, s.pos) < merge2;
		});
		if (near != out.end()) near->bright = std::min(c.bright_max, near->bright + c.merge_bright);
		else out.push_back({s.pos, s.weaponDef, 1.0f});
	}
	const size_t keep = static_cast<size_t>(std::max(budget, 0));
	if (out.size() > keep) {
		// equal distances keep their firing order
		std::stable_sort(out.begin(), out.end(), [&](const PlannedLight& a, const PlannedLight& b) {
			return Dist2(a.pos, camera) < Dist2(b.pos, camera);
		});
		dropped += static_cast<int32_t>(out.size() - keep);
		out.resize(keep);
	}
	return dropped;
}

// The engine-light limit is the room reserved in engineLights (the header holds no other place for it): AddFlashes never
// grows the list past it. FXL-LIMITS pins that on our compiler.
void InitLights(LightList& list, const LightsConfig& c, int32_t engineLimit) {
	list.engineLights = std::vector<Light>();
	list.engineLights.reserve(static_cast<size_t>(std::max(std::min(c.engine_lights, engineLimit), 0)));
	KT1::FxDraw::InitQuads(list.glows, c.glows_alive);
	list.plan.clear();
	list.plan.reserve(ShotsLookedAt(c));
	list.stats = {};
}

// As gfx_fx_lights.lua: the first flashes of every plan, up to the limit, are offered to the engine, whatever was offered
// before; the engine accepts or refuses each. engineLights ends with this plan's offers, in plan order, and drops its
// oldest past the limit. Every flash gets a glow while the pool has room.
void AddFlashes(LightList& list, const LightsConfig& c, std::span<const PlannedLight> plan, float now) {
	size_t offered = 0;
	for (const PlannedLight& p : plan) {
		const Flash* f = FlashAt(list, p.weaponDef);
		if (f == nullptr) continue;
		list.stats.flashes++;
		if (offered < list.engineLights.capacity()) {
			if (list.engineLights.size() == list.engineLights.capacity()) list.engineLights.erase(list.engineLights.begin());
			offered++;
			const float b = p.bright * c.light_gain * c.ground_light;
			list.engineLights.push_back({{p.pos.x, p.pos.y + c.light_lift, p.pos.z},
				{f->color.r * b, f->color.g * b, f->color.b * b}, f->radius, now, f->life});
			list.stats.engine++;
		}
		const float r = f->radius * c.glow_scale;
		const bool added = KT1::FxDraw::AddQuad(list.glows, {{p.pos.x, p.pos.z, r, r},
			{f->color.r, f->color.g, f->color.b, c.glow_alpha * f->glow * c.ground_light},
			{now, f->life, p.bright, c.attack}});
		if (added) list.stats.glows++;
	}
}

LightTail RemainingLight(const Flash& flash, float stepSeconds, int32_t elapsedSteps) {
	if (stepSeconds <= 0.0f) return {};
	const auto elapsed = std::max(0, elapsedSteps);
	const int32_t steps = static_cast<int32_t>(std::lround(flash.life / stepSeconds)) - elapsed;
	if (steps <= 0) return {};
	return {steps, elapsed == 0 ? 1.0f : std::pow(flash.decayPerStep, static_cast<float>(elapsed))};
}

void ExpireLights(LightList& list, float now) {
	std::erase_if(list.engineLights, [&](const Light& l) { return now >= l.born + l.life - EXPIRY_SLACK; });
	std::erase_if(list.glows.items, [&](const KT1::FxDraw::GroundQuad& q) {
		return now >= q.timing[0] + q.timing[1] - EXPIRY_SLACK;
	});
}

} // namespace KT1::FxLights
