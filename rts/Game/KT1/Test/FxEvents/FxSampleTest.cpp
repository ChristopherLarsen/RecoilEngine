/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Engine-free tests of Core/FxEvents/FxSample* (LUA-FREE S30): the draw side's def rows against the start-up reads of
// the Lua draw files, and the per step choices. Every table here is made up for the tests.

#include "../KT1Test.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"

#include <array>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace KT1::Core::Fx;
using KT1::Core::Rate;

namespace {

struct Plan {
	FxEventsConfig config;
	FxFacts facts;
	FxDefsPlan plan;

	static FxFacts Facts() {
		FxFacts f;
		f.factions = {"hum", "arachnid", "gry", "hadean"};
		f.blastClasses = {"small_arms", "tank_shell", "artillery", "building_death", "experimental_death"};
		f.blastFamilies = {"cannon", "beam", "missile", "flak", "torpedo", "plasma", "flame"};
		f.slotLetters = {"a", "x", "y", "z"};
		f.familyOfClass = {{"beam", "beam"}};
		f.deathOfWeapon = {{"sp_death_structure", "structure"}};
		return f;
	}
	Plan() : facts(Facts()), plan(config, facts, FxModOptions{true, false, false}, {}) {}
};

FxWeaponFacts Weapon(const char* name, const char* type, FxTextMap params) {
	FxWeaponFacts w;
	w.name = name;
	w.type = type;
	w.params = std::move(params);
	w.damage = 400.0f;
	w.areaOfEffect = 24.0f;
	w.rgb[0] = 0.25f;
	w.rgb[1] = 0.5f;
	w.rgb[2] = 1.0f;
	return w;
}

bool Has(uint32_t flags, uint32_t bit) { return (flags & bit) != 0; }

} // namespace

KT1_CASE("FXSM-TYPE", "weapon types are told apart by the engine's name") {
	KT1_CHECK(WeaponTypeOf("Cannon") == WeaponType::Cannon);
	KT1_CHECK(WeaponTypeOf("BeamLaser") == WeaponType::BeamLaser);
	KT1_CHECK(WeaponTypeOf("StarburstLauncher") == WeaponType::StarburstLauncher);
	KT1_CHECK(WeaponTypeOf("Melee") == WeaponType::Melee);
	KT1_CHECK(WeaponTypeOf("Rifle") == WeaponType::Other);
	KT1_CHECK(WeaponTypeOf("") == WeaponType::Other);
}

KT1_CASE("FXSM-COLOUR", "fx_muzzle_color is three numbers anywhere in the text") {
	float c[3] = {9.0f, 9.0f, 9.0f};
	KT1_CHECK(!ReadMuzzleColour("1 2", c));
	KT1_CHECK(!ReadMuzzleColour("red", c));
	KT1_CHECK(!ReadMuzzleColour("1,2,3", c));
	KT1_CHECK_EQ(c[0], 9.0f);
	KT1_CHECK(ReadMuzzleColour("0.5 0.25  1", c));
	KT1_CHECK_EQ(c[0], 0.5f);
	KT1_CHECK_EQ(c[1], 0.25f);
	KT1_CHECK_EQ(c[2], 1.0f);
	KT1_CHECK(ReadMuzzleColour("7, then 1 0 0.5 end", c));
	KT1_CHECK_EQ(c[0], 1.0f);
	KT1_CHECK_EQ(c[2], 0.5f);
}

KT1_CASE("FXSM-WEAPON", "a weapon's row carries its look facts and flags") {
	Plan p;
	const WeaponFx w = p.plan.SampleWeapon(Weapon("had_nav_rail", "LaserCannon", {{"fx_class", "rail"}, {"fx_scale", "xl"},
		{"fx_faction", "hadean"}, {"fx_variant", "heavy"}, {"shot_cost_energy", "50"}, {"fx_muzzle_color", "1 0 0"}}));
	KT1_CHECK(std::string(w.fxClass) == "rail");
	KT1_CHECK(std::string(w.fxVariant) == "heavy");
	KT1_CHECK_EQ(w.look, NO_KEY);
	KT1_CHECK(w.type == WeaponType::LaserCannon);
	KT1_CHECK(w.faction == Faction::Hadean);
	KT1_CHECK(w.tier == Tier::Xl);
	KT1_CHECK(w.blastClass == BlastClass::SmallArms);        // a rail hit is small at every tier
	KT1_CHECK(w.blastFamily == BlastFamily::Cannon);
	KT1_CHECK(Has(w.flags, WeaponFlag::Charged));
	KT1_CHECK(Has(w.flags, WeaponFlag::Gauss));
	KT1_CHECK(Has(w.flags, WeaponFlag::MuzzleColour));
	KT1_CHECK(Has(w.flags, WeaponFlag::BeamColour));
	KT1_CHECK(!Has(w.flags, WeaponFlag::XlBeam | WeaponFlag::Pooled | WeaponFlag::MuzzleOff | WeaponFlag::Bomb));
	KT1_CHECK_EQ(w.damage, 400.0f);
	KT1_CHECK_EQ(w.damageAreaOfEffect, 24.0f);
	KT1_CHECK_EQ(w.areaOfEffect, 24.0f);
	KT1_CHECK_EQ(w.muzzleRgb[0], 1.0f);
	KT1_CHECK_EQ(w.beamRgb[2], 1.0f);
}

KT1_CASE("FXSM-WEAPON2", "defaults, a death weapon, an orbital beam and a hit owned elsewhere") {
	Plan p;
	const WeaponFx plain = p.plan.SampleWeapon(Weapon("gun", "Cannon", {}));
	KT1_CHECK(plain.faction == Faction::Human);
	KT1_CHECK(plain.tier == Tier::S);
	KT1_CHECK(plain.blastClass == BlastClass::None);
	KT1_CHECK_EQ(plain.flags, WeaponFlag::BeamColour);
	const WeaponFx death = p.plan.SampleWeapon(Weapon("sp_death_structure", "Cannon", {}));
	KT1_CHECK(Has(death.flags, WeaponFlag::DeathWeapon));
	KT1_CHECK(death.blastClass == BlastClass::BuildingDeath);
	// the row says what the weapon is even where the synced side raises no blast (this plan is a front end's)
	const WeaponFx beam = p.plan.SampleWeapon(Weapon("sky", "BeamLaser", {{"fx_class", "beam"}, {"fx_variant", "orbital"},
		{"fx_hit_owner", "strategic"}, {"fx_pooled", "1"}, {"fx_muzzle", "0"}}));
	KT1_CHECK(Has(beam.flags, WeaponFlag::XlBeam));
	KT1_CHECK(Has(beam.flags, WeaponFlag::OwnedElsewhere));
	KT1_CHECK(Has(beam.flags, WeaponFlag::Pooled));
	KT1_CHECK(Has(beam.flags, WeaponFlag::MuzzleOff));
	KT1_CHECK(!Has(beam.flags, WeaponFlag::Gauss));
	KT1_CHECK(beam.blastFamily == BlastFamily::Beam);
	const WeaponFx bomb = p.plan.SampleWeapon(Weapon("b", "AircraftBomb", {{"fx_class", "bomb"}, {"fx_scale", "l"}}));
	KT1_CHECK(Has(bomb.flags, WeaponFlag::Bomb));
	KT1_CHECK(bomb.blastClass == BlastClass::Artillery);
	KT1_CHECK(!Has(bomb.flags, WeaponFlag::BallOff));
	KT1_CHECK(Has(p.plan.SampleWeapon(Weapon("n", "Cannon", {{"fx_hit_ball", "0"}})).flags, WeaponFlag::BallOff));
	const WeaponFx depth = p.plan.SampleWeapon(Weapon("d", "TorpedoLauncher", {{"fx_class", "depth"}}));
	KT1_CHECK(Has(depth.flags, WeaponFlag::Depth));
}

KT1_CASE("FXSM-FACTION", "the eco code's letter, else the name's prefix, else Human") {
	KT1_CHECK(UnitFactionOf("T1-LAND-TANK-C", true, "x") == Faction::Human);
	KT1_CHECK(UnitFactionOf("T1-LAND-TANK-X", true, "hum_a") == Faction::Arachnid);
	KT1_CHECK(UnitFactionOf("T1-LAND-TANK-Y", true, "x") == Faction::Grey);
	KT1_CHECK(UnitFactionOf("T1-LAND-TANK-Z", true, "x") == Faction::Hadean);
	KT1_CHECK(UnitFactionOf("T1-LAND-TANK-Q", true, "had_cmd") == Faction::Human);   // a letter wins, known or not
	KT1_CHECK(UnitFactionOf("odd", true, "had_cmd") == Faction::Hadean);
	KT1_CHECK(UnitFactionOf("", false, "grey_cmd_01") == Faction::Grey);
	KT1_CHECK(UnitFactionOf("", false, "arachnid_cmd") == Faction::Arachnid);
	KT1_CHECK(UnitFactionOf("", false, "y_cmd") == Faction::Human);
	KT1_CHECK(UnitFactionOf("", false, "gry") == Faction::Human);
}

KT1_CASE("FXSM-AMBIENT", "a jammer, else a power plant or an extractor by the code's class") {
	KT1_CHECK(AmbientKindOf("T1-PGEN-A", true) == AmbientKind::Jammer);
	KT1_CHECK(AmbientKindOf("T1-PGEN-A", false) == AmbientKind::Power);
	KT1_CHECK(AmbientKindOf("T2-LAND-STEALTH-X", false, true) == AmbientKind::Stealth);
	KT1_CHECK(AmbientKindOf("T2-LAND-STEALTH-X", true, true) == AmbientKind::Jammer);
	KT1_CHECK(AmbientKindOf("T12-HYDRO-A", false) == AmbientKind::Power);
	KT1_CHECK(AmbientKindOf("T2-MEX-X", false) == AmbientKind::Extract);
	KT1_CHECK(AmbientKindOf("T1-LAND-TANK-A", false) == AmbientKind::None);
	KT1_CHECK(AmbientKindOf("T-MEX-X", false) == AmbientKind::None);
	KT1_CHECK(AmbientKindOf("", false) == AmbientKind::None);
	KT1_CHECK(AmbientTierOf("T1-PGEN-A") == 1 && AmbientTierOf("T2-MEX-X") == 2 && AmbientTierOf("T3-PGEN-Y") == 3);
	KT1_CHECK(AmbientTierOf("T1-HYDRO-A") == 4 && AmbientTierOf("T1-LAND-TANK-A") == 0 && AmbientTierOf("") == 0);
	KT1_CHECK(AmbientKindOf("T2-LAND-STEALTH-X", false, true) == AmbientKind::Stealth);   // a stealth field shows the field ambient
	KT1_CHECK(AmbientKindOf("T2-COUNTER-Y", true, true) == AmbientKind::Jammer);         // a jammer stays a jammer
	KT1_CHECK(AmbientKindOf("T2-LAND-STEALTH-X", false, false) == AmbientKind::None);
}

KT1_CASE("FXSM-DESC", "the movement descriptor gives the locomotion, the legs and the track values") {
	UnitDefFx d;
	ReadMoveDesc("fac=had;a_loco=legs;a_legs=6;legs=4;nparts=17;w=20;l=30.5;vmax=40;gait=0.5;stride=12;a_dclass=topple", d);
	KT1_CHECK(d.loco == Locomotion::Legs);
	KT1_CHECK_EQ(d.legs, 6);
	KT1_CHECK_EQ(d.parts, 17);
	KT1_CHECK_EQ(d.descW, 20.0f);
	KT1_CHECK_EQ(d.descL, 30.5f);
	KT1_CHECK_EQ(d.descVmax, 40.0f);
	KT1_CHECK_EQ(d.descGait, 0.5f);
	KT1_CHECK_EQ(d.descStride, 12.0f);
	KT1_CHECK(Has(d.flags, UnitDefFlag::AnimatedDeath));
	KT1_CHECK(!Has(d.flags, UnitDefFlag::TreadMarks));
	UnitDefFx t;
	ReadMoveDesc("a_loco=treads;a_trail=dust|tread_marks;legs=2;a_dclass=burst", t);
	KT1_CHECK(t.loco == Locomotion::Treads);
	KT1_CHECK_EQ(t.legs, 2);
	KT1_CHECK(Has(t.flags, UnitDefFlag::TreadMarks));
	KT1_CHECK(!Has(t.flags, UnitDefFlag::AnimatedDeath));
	UnitDefFx none;
	ReadMoveDesc("", none);
	KT1_CHECK(none.loco == Locomotion::Fixed);
	KT1_CHECK_EQ(none.legs, 0);
	KT1_CHECK_EQ(none.parts, 0);
	KT1_CHECK_EQ(none.descW, 0.0f);
	KT1_CHECK_EQ(none.descGait, 1.0f);
	KT1_CHECK_EQ(none.flags, 0u);
}

KT1_CASE("FXSM-HIDING-SCOUT", "stationary scouts sample their live cloak without a permanent cloak") {
	Plan p;
	FxUnitFacts scout;
	scout.params = {{"kt1_stillhide_on", "1"}};
	const UnitDefFx d = p.plan.SampleUnit(scout);
	KT1_CHECK(NeedOf(d).mayCloak && !Has(d.flags, UnitDefFlag::CloakByDef));
	scout.params = {{"kt1_stillhide_on", "0"}};
	KT1_CHECK(!NeedOf(p.plan.SampleUnit(scout)).mayCloak);
}

KT1_CASE("FXSM-UNIT", "a unit def's row and what its units need each step") {
	Rate::SetStepsPerSecond(30);   // DESIGN
	Plan p;
	FxUnitFacts u;
	u.name = "t3_land_walker_with_a_long_name_x";
	u.params = {{"eco_code", "T4-LAND-WALK-X"}, {"eco_tier", "4"}, {"command_unit", "1"}, {"int_cloak", "1"},
		{"pm_desc", "a_loco=legs;a_legs=12"}, {"kt1_footfall_shake_reach", "21"}, {"kt1_footfall_shake_max", "0.32"},
		{"kt1_footfall_shake_time", "0.26"}, {"kt1_footfall_shake_min", "0.05"},
		{"kt1_death_shake_3_reach", "75"}, {"kt1_death_shake_3_max", "3"}, {"kt1_death_shake_3_min", "0"}, {"kt1_death_shake_3_time", "10"},
		{"kt1_death_shake_3_delay", "4.6"},
		{"kt1_death_shake_2_reach", "40"}, {"kt1_death_shake_2_max", "4"}, {"kt1_death_shake_2_min", "1"}, {"kt1_death_shake_2_time", "3.8"}};
	u.canMove = u.builds = true;
	u.speed = 30.0f;
	u.radius = 40.0f;
	u.height = 55.0f;
	u.buildDistance = 128.0f;
	u.xsize = 6;
	u.zsize = 8;
	const UnitDefFx d = p.plan.SampleUnit(u);
	KT1_CHECK_EQ(std::string(d.name).size(), static_cast<size_t>(NAME_LEN - 1));
	KT1_CHECK(std::string(d.name) == u.name.substr(0, NAME_LEN - 1));
	KT1_CHECK_EQ(d.flags, UnitDefFlag::CanMove | UnitDefFlag::Command | UnitDefFlag::Builder | UnitDefFlag::CanCloak
		| UnitDefFlag::CloakByDef | UnitDefFlag::Giant);
	KT1_CHECK(d.faction == Faction::Arachnid);
	KT1_CHECK(d.deathKind == DeathKind::Command);
	KT1_CHECK_EQ(d.buildSlot, 2);
	KT1_CHECK_EQ(d.radius, 40.0f);
	KT1_CHECK_EQ(d.height, 55.0f);
	KT1_CHECK_EQ(d.speed, 30.0f);
	KT1_CHECK_EQ(d.xsize, 6);
	KT1_CHECK_EQ(d.zsize, 8);
	KT1_CHECK_EQ(d.footShakeReachMu, 21.0f);
	KT1_CHECK_EQ(d.footShakeMax, 0.32f);
	KT1_CHECK_EQ(d.footShakeTimeS, 0.26f);
	KT1_CHECK_EQ(d.footShakeMin, 0.05f);
	KT1_CHECK_EQ(d.deathShake[0].reachMu, 0.0f);
	KT1_CHECK_EQ(d.deathShake[1].reachMu, 40.0f);
	KT1_CHECK_EQ(d.deathShake[1].min, 1.0f);
	KT1_CHECK_EQ(d.deathShake[1].timeS, 3.8f);
	KT1_CHECK_EQ(d.deathShake[1].delayS, 0.0f);
	KT1_CHECK_EQ(d.deathShake[2].reachMu, 75.0f);
	KT1_CHECK_EQ(d.deathShake[2].delayS, 4.6f);
	const UnitNeed need = NeedOf(d);
	KT1_CHECK(need.builder && need.mayCloak && !need.charged);
	KT1_CHECK_EQ(need.legs, TRACK_FEET);
	KT1_CHECK_EQ(need.buildDistance, 128.0f);
	const UnitNeed idle = NeedOf(p.plan.SampleUnit(FxUnitFacts{}));
	KT1_CHECK(!idle.builder && !idle.mayCloak);
	KT1_CHECK_EQ(idle.legs, 0);
}

KT1_CASE("FXSM-FEATURE", "plants and unit wrecks are sampled") {
	Plan p;
	const FeatureDefFx tree = p.plan.SampleFeature({{"prop_class", "knockable_single"}}, 20.0f, 40.0f);
	const FeatureDefFx wood = p.plan.SampleFeature({{"prop_class", "knockable_cluster"}}, 0.0f, 0.0f);
	const FeatureDefFx wreck = p.plan.SampleFeature({{"pm_unit_wreck", "1"}}, 12.0f, 6.0f);
	const FeatureDefFx rock = p.plan.SampleFeature({{"prop_class", "boulder_medium"}}, 0.0f, 0.0f);
	KT1_CHECK_EQ(tree.treePoints, 1);
	KT1_CHECK_EQ(wood.treePoints, 3);
	KT1_CHECK_EQ(tree.height, 40.0f);
	KT1_CHECK(Has(wreck.flags, FeatureDefFlag::UnitWreck));
	KT1_CHECK(FeatureSampled(tree) && FeatureSampled(wood) && FeatureSampled(wreck));
	KT1_CHECK(!FeatureSampled(rock));
}

KT1_CASE("FXSM-MOVING", "a moving builder is the same speed at 30 and 10 steps per second") {
	for (const int sps : {30, 10}) {
		Rate::SetStepsPerSecond(sps);
		const float step = Rate::StepSeconds();
		KT1_CHECK(!BuilderMoving(1.4f * step, 0.0f, step));
		KT1_CHECK(BuilderMoving(1.6f * step, 0.0f, step));
		KT1_CHECK(BuilderMoving(1.2f * step, -1.2f * step, step));
		KT1_CHECK(!BuilderMoving(0.0f, 0.0f, step));
	}
	Rate::SetStepsPerSecond(30);   // DESIGN
}

KT1_CASE("FXSM-AIM", "the source above a builder, the aim above a feature, welds on units only") {
	KT1_CHECK_EQ(BuilderTop({1.0f, 2.0f, 3.0f}, 40.0f).y, 32.0f);
	KT1_CHECK_EQ(FeatureAim({1.0f, 2.0f, 3.0f}).y, 8.0f);
	KT1_CHECK(WantsTargetPieces(BuildWork::Build, false));
	KT1_CHECK(WantsTargetPieces(BuildWork::Repair, false));
	KT1_CHECK(!WantsTargetPieces(BuildWork::Reclaim, false));
	KT1_CHECK(!WantsTargetPieces(BuildWork::Capture, false));
	KT1_CHECK(!WantsTargetPieces(BuildWork::Repair, true));
}

KT1_CASE("FXSM-SPREAD", "different pieces each step, and every piece within a few steps") {
	std::array<int32_t, BUILD_POINTS> picks{};
	KT1_CHECK_EQ(SpreadPieces(0, 5, picks), 0);
	for (int32_t pieces = 1; pieces <= 70; ++pieces) {
		const int32_t gap = (pieces + BUILD_POINTS - 1) / BUILD_POINTS;
		std::set<int32_t> seen;
		for (int32_t step = 100; step < 100 + gap; ++step) {
			const int32_t n = SpreadPieces(pieces, step, picks);
			KT1_CHECK_EQ(n, pieces < BUILD_POINTS ? pieces : BUILD_POINTS);
			std::set<int32_t> now(picks.begin(), picks.begin() + n);
			KT1_CHECK_EQ(static_cast<int32_t>(now.size()), n);
			KT1_CHECK(*now.begin() >= 0 && *now.rbegin() < pieces);
			seen.insert(now.begin(), now.end());
		}
		KT1_CHECK_MSG(static_cast<int32_t>(seen.size()) == pieces, "a piece is never picked");
	}
	KT1_CHECK_EQ(SpreadPieces(20, -1, picks), BUILD_POINTS);   // before the first step
}

KT1_CASE("FXSM-FEET", "a leg's piece is its sole, else its foot, else its leg") {
	const std::vector<std::string_view> names = {"base", "leg1", "sole1", "foot2", "leg2", "leg3", "leg10", "foot4x"};
	std::array<int32_t, TRACK_FEET> out{};
	KT1_CHECK_EQ(FootPieces(names, 4, out), 3);
	KT1_CHECK_EQ(out[0], 2);
	KT1_CHECK_EQ(out[1], 3);
	KT1_CHECK_EQ(out[2], 5);
	KT1_CHECK_EQ(out[3], -1);
	const std::vector<std::string_view> gap = {"leg2", "leg3", "foot2", "foot2"};
	KT1_CHECK_EQ(FootPieces(gap, 3, out), 0);                  // leg 1 has none: no feet can be published
	KT1_CHECK_EQ(out[1], 3);                                   // the later piece of a name
	KT1_CHECK_EQ(FootPieces(names, 0, out), 0);
	std::vector<std::string> many;
	for (int i = 1; i <= 12; ++i) many.push_back("sole" + std::to_string(i));
	const std::vector<std::string_view> views(many.begin(), many.end());
	KT1_CHECK_EQ(FootPieces(views, 12, out), TRACK_FEET);
}

KT1_CASE("FX-CONTRAIL-PIECES", "a flying def's contrail pieces are those named contrail..., in model order, at most four") {
	const std::vector<std::string_view> names{"base", "Contrail_Left", "wing", "contrail_right", "cont", "CONTRAIL3",
		"contrail4", "contrail5"};
	std::array<int32_t, CONTRAIL_POINTS> out{};
	KT1_CHECK_EQ(ContrailPieces(names, out), 4);
	KT1_CHECK(out[0] == 1 && out[1] == 3 && out[2] == 5 && out[3] == 6);
	const std::vector<std::string_view> none{"base", "exhaust"};
	KT1_CHECK_EQ(ContrailPieces(none, out), 0);
	KT1_CHECK_EQ(out[0], -1);
	UnitDefFx air;
	air.flags = UnitDefFlag::CanFly;
	KT1_CHECK(NeedOf(air).contrail && !NeedOf(UnitDefFx{}).contrail);
}

KT1_CASE("FXSM-MUZZLE", "the first charged weapons of a unit, by their number from 1") {
	MuzzleSample s;
	for (int i = 0; i < CHARGE_WEAPONS; ++i)
		KT1_CHECK(AddMuzzle(s, 2 * i, {static_cast<float>(i), 0.0f, 0.0f}));
	KT1_CHECK(!AddMuzzle(s, 9, {}));
	KT1_CHECK_EQ(s.count, CHARGE_WEAPONS);
	KT1_CHECK_EQ(s.weapon[0], 1);
	KT1_CHECK_EQ(s.weapon[3], 7);
	KT1_CHECK_EQ(s.muzzle[3].x, 3.0f);
}
