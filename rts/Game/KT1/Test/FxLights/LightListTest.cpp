/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxLights Core, engine-free (LUA-FREE D04): the flash of a weapon, one step's plan and the lists drawn. Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only FXL-

#include "../KT1Test.h"

#include "Game/KT1/Draw/FxLights/LightList.h"

#include <cmath>
#include <vector>

using namespace KT1::FxLights;
using KT1::Core::Fx::WeaponFx;
using KT1::Core::Fx::WeaponType;
namespace Flag = KT1::Core::Fx::WeaponFlag;

namespace {

constexpr float STEP = 1.0f / 30.0f;

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

WeaponFx Weapon(WeaponType type, float damage = 100.0f, uint32_t flags = 0) {
	WeaponFx w;
	w.type = type;
	w.damage = damage;
	w.flags = flags;
	return w;
}

// defs 0: a cannon, 1: a bomb (no flash), 2: a heavy lightning gun
LightList Lists(const LightsConfig& c, int32_t engineLimit = 8) {
	LightList l;
	l.flashes = {FlashOf(c, Weapon(WeaponType::Cannon), STEP), FlashOf(c, Weapon(WeaponType::AircraftBomb), STEP),
		FlashOf(c, Weapon(WeaponType::LightningCannon, 400.0f), STEP)};
	InitLights(l, c, engineLimit);
	return l;
}

std::vector<ShotLight> Row(int count, float spacing, int32_t def = 0) {
	std::vector<ShotLight> shots;
	for (int i = 0; i < count; i++) shots.push_back({{i * spacing, 0.0f, 0.0f}, def});
	return shots;
}

} // namespace

KT1_CASE("FXL-FLASH-SIZE", "reach and glow grow with the root of the damage, within their limits") {
	const LightsConfig c;
	const Flash base = FlashOf(c, Weapon(WeaponType::Cannon), STEP);
	KT1_CHECK(base.on && Near(base.radius, 180.0f) && Near(base.glow, 1.0f));
	KT1_CHECK(Near(base.color.r, 1.0f) && Near(base.color.g, 0.66f) && Near(base.color.b, 0.32f));
	const Flash small = FlashOf(c, Weapon(WeaponType::Cannon, 25.0f), STEP);
	KT1_CHECK(Near(small.radius, 90.0f) && Near(small.glow, 0.7f));
	const Flash huge = FlashOf(c, Weapon(WeaponType::Cannon, 40000.0f), STEP);
	KT1_CHECK(Near(huge.radius, 440.0f) && Near(huge.glow, 1.6f));
	KT1_CHECK(Near(FlashOf(c, Weapon(WeaponType::Cannon, 0.0f), STEP).radius, 80.0f));
}

KT1_CASE("FXL-FLASH-LIFE", "a flash lives whole steps and its engine light ends at the share left, at both step rates") {
	const LightsConfig c;
	const Flash five = FlashOf(c, Weapon(WeaponType::Cannon), STEP);
	KT1_CHECK(Near(five.life, 5.0f * STEP));
	KT1_CHECK(Near(std::pow(five.decayPerStep, 5.0f), 0.2f));
	const Flash six = FlashOf(c, Weapon(WeaponType::BeamLaser), STEP);
	KT1_CHECK(Near(six.life, 6.0f * STEP));
	const Flash slow = FlashOf(c, Weapon(WeaponType::Cannon), 0.1f);
	KT1_CHECK(Near(slow.life, 0.2f) && Near(slow.decayPerStep * slow.decayPerStep, 0.2f));
	KT1_CHECK(!FlashOf(c, Weapon(WeaponType::Cannon), 0.0f).on);
}

KT1_CASE("FXL-FLASH-COLOUR", "the set colour wins over the beam's, which is taken halfway to white; other types are cannons") {
	const LightsConfig c;
	WeaponFx beam = Weapon(WeaponType::BeamLaser, 100.0f, Flag::BeamColour);
	beam.beamRgb[0] = 1.0f;
	const Flash lit = FlashOf(c, beam, STEP);
	KT1_CHECK(Near(lit.color.r, 1.0f) && Near(lit.color.g, 0.5f) && Near(lit.color.b, 0.5f));
	beam.flags |= Flag::MuzzleColour;
	beam.muzzleRgb[1] = 0.25f;
	const Flash set = FlashOf(c, beam, STEP);
	KT1_CHECK(Near(set.color.r, 0.0f) && Near(set.color.g, 0.25f));
	// a cannon's row takes no beam colour
	KT1_CHECK(Near(FlashOf(c, Weapon(WeaponType::Cannon, 100.0f, Flag::BeamColour), STEP).color.g, 0.66f));
	const Flash other = FlashOf(c, Weapon(WeaponType::Other), STEP);
	KT1_CHECK(other.on && Near(other.radius, 180.0f) && Near(other.color.b, 0.32f));
}

KT1_CASE("FXL-FLASH-NONE", "bombs, torpedoes, shields, melee, pooled shots and switched-off weapons have no flash") {
	const LightsConfig c;
	for (const WeaponType t : {WeaponType::AircraftBomb, WeaponType::TorpedoLauncher, WeaponType::Shield, WeaponType::Melee})
		KT1_CHECK(!FlashOf(c, Weapon(t), STEP).on);
	for (const uint32_t f : {Flag::MuzzleOff, Flag::Pooled, Flag::Bomb})
		KT1_CHECK(!FlashOf(c, Weapon(WeaponType::Cannon, 100.0f, f), STEP).on);
	LightsConfig none = c;
	none.types.clear();
	KT1_CHECK(!FlashOf(none, Weapon(WeaponType::Cannon), STEP).on);
}

KT1_CASE("FXL-ENVELOPE", "up over the attack share, then down to nothing") {
	const LightsConfig c;
	KT1_CHECK(Near(Envelope(c, -0.1f), 0.0f) && Near(Envelope(c, 1.0f), 0.0f));
	KT1_CHECK(Near(Envelope(c, 0.075f), 0.5f) && Near(Envelope(c, 0.15f), 1.0f));
	KT1_CHECK(Near(Envelope(c, 0.575f), std::pow(0.5f, 1.5f)));
}

KT1_CASE("FXL-JUST-FIRED", "a shot counts within the owner's radius, the margin and one step of flight") {
	const LightsConfig c;
	const Vec3 vel = {30.0f, 0.0f, 40.0f}, owner = {100.0f, 0.0f, 100.0f};   // 50 elmos a step; reach 20 + 48 + 50
	KT1_CHECK(JustFired(c, {218.0f, 0.0f, 100.0f}, vel, owner, 20.0f));
	KT1_CHECK(!JustFired(c, {219.0f, 0.0f, 100.0f}, vel, owner, 20.0f));
	const Vec3 muzzle = MuzzleOf({100.0f, 50.0f, 100.0f}, {30.0f, -5.0f, 40.0f});
	KT1_CHECK(Near(muzzle.x, 70.0f) && Near(muzzle.y, 55.0f) && Near(muzzle.z, 60.0f));
}

KT1_CASE("FXL-PLAN-MERGE", "close shots of one weapon become one brighter flash, up to the limit") {
	const LightsConfig c;
	const LightList l = Lists(c);
	std::vector<PlannedLight> out;
	std::vector<ShotLight> shots = {{{0, 0, 0}, 0}, {{10, 0, 0}, 0}, {{20, 0, 0}, 0}, {{0, 0, 10}, 0}, {{5, 0, 0}, 2},
		{{24, 0, 0}, 0}, {{0, 0, 0}, 1}, {{0, 0, 0}, 9}};
	KT1_CHECK_EQ(PlanFlashes(c, l, shots, 48, {}, out), 0);
	KT1_CHECK_EQ(out.size(), 3u);                       // the cannon cluster, the other weapon, the one 24 elmos off
	KT1_CHECK(Near(out[0].pos.x, 0.0f) && Near(out[0].bright, 2.0f));
	KT1_CHECK(out[1].weaponDef == 2 && Near(out[1].bright, 1.0f));
	KT1_CHECK(Near(out[2].pos.x, 24.0f) && Near(out[2].bright, 1.0f));
}

KT1_CASE("FXL-PLAN-BUDGET", "256 shots are looked at; over the budget the nearest to the camera stay") {
	const LightsConfig c;
	const LightList l = Lists(c);
	std::vector<PlannedLight> out;
	const std::vector<ShotLight> shots = Row(300, 100.0f);
	KT1_CHECK_EQ(PlanFlashes(c, l, shots, 48, {25500.0f, 0.0f, 0.0f}, out), 44 + 208);
	KT1_CHECK_EQ(out.size(), 48u);
	KT1_CHECK(Near(out[0].pos.x, 25500.0f) && Near(out[47].pos.x, 20800.0f));
	// within the budget the firing order stays, wherever the camera is
	KT1_CHECK_EQ(PlanFlashes(c, l, Row(48, 100.0f), 48, {4700.0f, 0.0f, 0.0f}, out), 0);
	KT1_CHECK(Near(out[0].pos.x, 0.0f) && Near(out[47].pos.x, 4700.0f));
}

KT1_CASE("FXL-ADD", "a flash makes a lifted engine light and a ground glow with the released share") {
	const LightsConfig c;
	LightList l = Lists(c);
	const std::vector<PlannedLight> plan = {{{100, 20, 300}, 0, 1.5f}};
	AddFlashes(l, c, plan, 2.0f);
	KT1_CHECK_EQ(l.engineLights.size(), 1u);
	const Light& e = l.engineLights[0];
	KT1_CHECK(Near(e.pos.x, 100.0f) && Near(e.pos.y, 34.0f) && Near(e.pos.z, 300.0f));
	KT1_CHECK(Near(e.color.r, 0.6f) && Near(e.color.g, 0.66f * 0.6f) && Near(e.radius, 180.0f));   // 1.5 x 1.6 x 0.25
	KT1_CHECK(Near(e.born, 2.0f) && Near(e.life, 5.0f * STEP));
	KT1_CHECK_EQ(l.glows.items.size(), 1u);
	const auto& q = l.glows.items[0];
	KT1_CHECK(Near(q.posSize[0], 100.0f) && Near(q.posSize[1], 300.0f) && Near(q.posSize[2], 234.0f) && Near(q.posSize[3], 234.0f));
	KT1_CHECK(Near(q.color[0], 1.0f) && Near(q.color[1], 0.66f) && Near(q.color[3], 0.25f));
	KT1_CHECK(Near(q.timing[0], 2.0f) && Near(q.timing[1], 5.0f * STEP) && Near(q.timing[2], 1.5f) && Near(q.timing[3], 0.15f));
	KT1_CHECK(l.stats.flashes == 1 && l.stats.engine == 1 && l.stats.glows == 1);
}

KT1_CASE("FXL-LIMITS", "each step offers its first flashes up to the smaller of our limit and the engine's; glows stop at the pool's") {
	LightsConfig c;
	std::vector<PlannedLight> plan;
	for (int i = 0; i < 12; i++) plan.push_back({{i * 100.0f, 0, 0}, 0, 1.0f});
	LightList eight = Lists(c, 32);
	AddFlashes(eight, c, plan, 0.0f);
	KT1_CHECK(eight.engineLights.size() == 8 && eight.glows.items.size() == 12 && eight.stats.engine == 8);
	KT1_CHECK(Near(eight.engineLights[7].pos.x, 700.0f));
	LightList three = Lists(c, 3);
	AddFlashes(three, c, plan, 0.0f);
	AddFlashes(three, c, plan, STEP);                    // offered again: the engine says which find a free slot
	KT1_CHECK(three.engineLights.size() == 3 && three.stats.engine == 6 && three.stats.flashes == 24);
	KT1_CHECK(Near(three.engineLights[0].born, STEP) && Near(three.engineLights[2].pos.x, 200.0f));
	const std::vector<PlannedLight> one = {{{900, 0, 0}, 0, 1.0f}};
	AddFlashes(three, c, one, 2.0f * STEP);              // the oldest makes room; the new offer is last
	KT1_CHECK(three.engineLights.size() == 3 && Near(three.engineLights[2].pos.x, 900.0f) && Near(three.engineLights[0].pos.x, 100.0f));
	c.glows_alive = 5;
	LightList none = Lists(c, 0);
	AddFlashes(none, c, plan, 0.0f);
	KT1_CHECK(none.engineLights.empty() && none.glows.items.size() == 5 && none.stats.glows == 5);
}

KT1_CASE("FXL-CATCHUP", "a late draw only starts the unexpired portion of a flash at its current brightness") {
	Flash flash;
	flash.life = 3 * STEP;
	flash.decayPerStep = 0.5f;
	const auto fresh = RemainingLight(flash, STEP, 0);
	KT1_CHECK(fresh.steps == 3 && Near(fresh.gain, 1.0f));
	const auto late = RemainingLight(flash, STEP, 2);
	KT1_CHECK(late.steps == 1 && Near(late.gain, 0.25f));
	KT1_CHECK_EQ(RemainingLight(flash, STEP, 3).steps, 0);
	KT1_CHECK_EQ(RemainingLight(flash, STEP, 40).steps, 0);
}

KT1_CASE("FXL-EXPIRE", "a light goes after its steps, late in a long game too; the others keep their order") {
	const LightsConfig c;
	LightList l = Lists(c, 2);
	const std::vector<PlannedLight> shortLived = {{{1, 0, 0}, 0, 1.0f}};     // 5 steps
	const std::vector<PlannedLight> longLived = {{{2, 0, 0}, 2, 1.0f}};      // 6 steps
	AddFlashes(l, c, shortLived, 30.0f * STEP);
	AddFlashes(l, c, longLived, 30.0f * STEP);
	ExpireLights(l, 34.0f * STEP);
	KT1_CHECK(l.engineLights.size() == 2 && l.glows.items.size() == 2);
	ExpireLights(l, 35.0f * STEP);
	KT1_CHECK(l.engineLights.size() == 1 && l.glows.items.size() == 1 && Near(l.engineLights[0].pos.x, 2.0f));
	AddFlashes(l, c, shortLived, 35.0f * STEP);
	KT1_CHECK(l.engineLights.size() == 2 && Near(l.engineLights[1].pos.x, 1.0f));
	ExpireLights(l, 40.0f * STEP);
	KT1_CHECK(l.engineLights.empty() && l.glows.items.empty());
	for (int step = 200000; step < 200100; step++) {     // about 1.9 hours in
		AddFlashes(l, c, shortLived, static_cast<float>(step) * STEP);
		ExpireLights(l, static_cast<float>(step + 4) * STEP);
		KT1_CHECK_EQ(l.glows.items.size(), 1u);
		ExpireLights(l, static_cast<float>(step + 5) * STEP);
		KT1_CHECK_EQ(l.glows.items.size(), 0u);
	}
}

KT1_CASE("FXL-IMPACT", "a blast big enough lights its surroundings, reaching further with its area") {
	const LightsConfig c;
	WeaponFx w = Weapon(WeaponType::Cannon);
	KT1_CHECK(!ImpactFlashOf(c, w, STEP).on);
	w.areaOfEffect = c.impact_area_min;
	const Flash small = ImpactFlashOf(c, w, STEP);
	w.areaOfEffect = c.impact_area_min * 4.0f;
	const Flash big = ImpactFlashOf(c, w, STEP);
	KT1_CHECK(small.on && big.on && big.radius > small.radius && big.radius <= c.radius_max && small.life > 0.0f);
}

KT1_RATE_CASE("FXL-SHOTS-RATE", "the shots looked at are the same number a second at both rates: a longer step looks at more") {
	const LightsConfig c;
	const LightList l = Lists(c);
	std::vector<PlannedLight> out;
	const int32_t most = 256 * 30 / testCase.StepsPerSecond();   // KT1 lint: allow frame-literal the rate the data's count was set at
	KT1_CHECK_EQ(PlanFlashes(c, l, Row(1000, 100.0f), 1000, {}, out), 1000 - most);
	KT1_CHECK_EQ(out.size(), static_cast<size_t>(most));
}
