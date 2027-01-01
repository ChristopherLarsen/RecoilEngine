/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/HudKit/CardFacts.h"

namespace HK = KT1::Core::HudKit;

namespace {
HK::Weapon Gun(const char* title, const char* category, float damage, float reload) {
	HK::Weapon w;
	w.title = title;
	w.category = category;
	w.damage = damage;
	w.reload = reload;
	w.range = 160.0f;
	return w;
}
std::string All(const std::vector<HK::CardLine>& lines) {
	std::string out;
	for (const auto& l: lines) out += l.text + "\n";
	return out;
}
std::string Joined(const std::vector<std::string>& lines) {
	std::string out;
	for (const auto& l: lines) out += l + "\n";
	return out;
}
const auto PLAIN = [](const std::string&, const std::string& fallback) { return fallback; };
} // namespace

KT1_CASE("HUD-CARD-WEAPON", "UI14: category, manual-fire tag, damage with pulses, splash, minimum and maximum range, alike weapons on one line") {
	HK::Def d;
	auto w = Gun("Cannon", "direct", 10.0f, 2.0f);
	w.splash = 16.0f;
	w.minRange = 8.0f;
	w.salvo = 3;
	w.pulses = 2.0f;
	w.initialDamage = 5.0f;
	d.weapons = {w, w};
	const auto text = All(HK::WeaponLines(d));
	KT1_CHECK(text.find("Cannon (Direct fire) x2\nDamage 25.0 x3, splash 2, range 1-20, every 2.0s, 37.5/s") != std::string::npos);
	KT1_CHECK(text.find("Direct fire damage a second: 75.0") != std::string::npos);
	d.weapons = {w};
	w.splash = 4.0f;          // the engine's radius for no area
	d.weapons = {w};
	KT1_CHECK(All(HK::WeaponLines(d)).find("splash") == std::string::npos);
	KT1_CHECK(All(HK::WeaponLines(d)).find("damage a second") == std::string::npos);
}

KT1_CASE("HUD-CARD-DPS", "UI14: totals by kind; manual-fire, defence, self-destruct and upgrade weapons add nothing") {
	HK::Def d;
	auto manual = Gun("Launcher", "indirect", 100.0f, 1.0f);
	manual.manualFire = true;
	auto upgrade = Gun("Tube", "antinaval", 50.0f, 1.0f);
	upgrade.upgrade = "TORP";
	d.weapons = {Gun("A", "direct", 10.0f, 1.0f), Gun("B", "indirect", 20.0f, 1.0f), Gun("C", "bomb", 30.0f, 1.0f), Gun("D", "antiair", 40.0f, 1.0f),
		Gun("E", "defence", 60.0f, 1.0f), Gun("F", "kamikaze", 70.0f, 1.0f), manual, upgrade};
	const auto t = HK::TotalsOf(HK::CardWeapons(d), 0);
	KT1_CHECK(t.direct == 10.0f && t.indirect == 50.0f && t.air == 40.0f && t.naval == 0.0f);
	const auto text = All(HK::WeaponLines(d));
	KT1_CHECK(text.find("Launcher (Indirect fire, manual fire)\nDamage 100, range 20, every 1.0s\n") != std::string::npos);
	KT1_CHECK(text.find("With upgrades:\nTube (Anti-naval)") != std::string::npos);
	KT1_CHECK(text.find("Indirect fire damage a second: 50.0") < text.find("With upgrades:"));
}

KT1_CASE("HUD-CARD-TOTALS-COUNT", "UI14: one gun has a total when the unit has a death weapon or an upgrade's weapon as well") {
	const auto totals = [](const HK::Def& d) { return All(HK::WeaponLines(d)).find("Direct fire damage a second: 10.0") != std::string::npos; };
	HK::Def d;
	d.weapons = {Gun("A", "direct", 20.0f, 2.0f)};
	KT1_CHECK(!totals(d));
	d.deaths = {{400.0f, 48.0f, 0.0f, 0.0f}};
	KT1_CHECK(totals(d));
	d.deaths.clear();
	d.weapons.push_back(Gun("Tube", "antinaval", 50.0f, 1.0f));
	d.weapons.back().upgrade = "TORP";
	KT1_CHECK(totals(d));
	KT1_CHECK(All(HK::WeaponLines(d)).find("Anti-naval damage a second") == std::string::npos);
	d.weapons.back() = Gun("Shield", "", 0.0f, 1.0f);       // a shield is no weapon
	d.weapons.back().shield = 100.0f;
	KT1_CHECK(!totals(d));
}

KT1_CASE("HUD-CARD-CATEGORY", "UI14: the card's kind of a weapon is its own category; one without is not on the card, two modes of a gun have no total") {
	HK::Def d;
	auto tubes = Gun("Charges", "indirect", 30.0f, 1.0f), claw = Gun("Claw", "indirect", 40.0f, 1.0f), finder = Gun("Finder", "direct", 50.0f, 1.0f);
	HK::SetCardCategory(tubes, "antinaval", "");
	HK::SetCardCategory(claw, "other", "");
	HK::SetCardCategory(finder, "none", "");
	d.weapons = {Gun("A", "direct", 10.0f, 1.0f), tubes, claw, finder};
	const auto text = All(HK::WeaponLines(d));
	KT1_CHECK(text.find("Charges (Anti-naval)") != std::string::npos && text.find("Claw\n") != std::string::npos && text.find("Finder") == std::string::npos);
	KT1_CHECK(text.find("Direct fire damage a second: 10.0\nAnti-naval damage a second: 30.0") != std::string::npos);
	KT1_CHECK(text.find("Indirect fire damage a second") == std::string::npos);
	d.weapons = {Gun("A", "direct", 10.0f, 1.0f), finder};       // the one it leaves out is not counted
	KT1_CHECK(All(HK::WeaponLines(d)).find("damage a second") == std::string::npos);
	auto rifle = Gun("Rifle", "direct", 10.0f, 1.0f), aimed = Gun("Rifle, aimed", "indirect", 40.0f, 4.0f), plain = Gun("Plain", "antiair", 5.0f, 1.0f);
	HK::SetCardCategory(rifle, "", "0");
	HK::SetCardCategory(aimed, "direct", "0");
	HK::SetCardCategory(plain, "", "");
	KT1_CHECK(rifle.category == "direct" && aimed.category == "direct" && plain.category == "antiair" && !plain.apart);
	d.weapons = {rifle, aimed};
	KT1_CHECK(All(HK::WeaponLines(d)).find("damage a second") == std::string::npos);
}

KT1_CASE("HUD-CARD-MISSILE", "UI14: a launcher states its rings, missile ranges and cost; a charged weapon its energy") {
	HK::Def d;
	auto w = Gun("Silo", "indirect", 0.0f, 1.0f);
	w.manualFire = true;
	w.range = 160000.0f;
	d.weapons = {w};
	d.params = {{"spc_silo_kind", "strategic missile"}, {"spc_silo_ring_inner_damage", "70000"}, {"spc_silo_ring_inner_radius", "30"},
		{"spc_silo_ring_outer_damage", "500"}, {"spc_silo_ring_outer_radius", "40"}, {"spc_silo_missile_cost_mass", "12000"},
		{"spc_silo_missile_cost_energy", "1500000"}, {"spc_silo_missile_work", "450000"}, {"spc_silo_range_max", "20000"}};
	auto text = All(HK::WeaponLines(d));
	KT1_CHECK(text.find("Damage 70,500 within 30, 500 out to 40, range 20,000\nMissile cost: Material 12,000, Power 1,500,000, work 450,000") != std::string::npos);
	d.weapons.clear();
	KT1_CHECK(All(HK::WeaponLines(d)).find("Nuclear missile (manual fire)\nDamage 70,500") != std::string::npos);
	d.params.clear();
	auto charged = Gun("Beam", "direct", 100.0f, 5.0f);
	charged.chargeEnergy = 1150.0f;
	charged.chargeDrain = 145.0f;
	d.weapons = {charged};
	KT1_CHECK(All(HK::WeaponLines(d)).find("Charge cost: Power 1,150 (145/s)") != std::string::npos);
}

KT1_CASE("HUD-CARD-DEATH", "UI14: death weapons are listed apart, one area or two") {
	HK::Def d;
	KT1_CHECK(HK::DeathLines(d).empty());
	d.deaths = {{400.0f, 48.0f, 0.0f, 0.0f}, {250.0f, 200.0f, 2000.0f, 80.0f}, {0.0f, 48.0f, 0.0f, 0.0f}};
	const auto text = Joined(HK::DeathLines(d));
	KT1_CHECK(HK::DeathLines(d).size() == 2);
	KT1_CHECK(text.find("On death: damage 400, splash 6\nOn death: damage 2,250 within 10, 250 out to 25") != std::string::npos);
}

KT1_CASE("HUD-CARD-ABILITY", "UI14: one line an ability with its numbers; facts the list leaves out are added once") {
	HK::Def d;
	d.radar = 800;
	d.params = {{"abilities", "radar,area_shield"}, {"shd_max_health", "5000"}, {"shd_radius", "10"}, {"shd_regen_rate", "60"},
		{"shd_recharge_time", "45"}, {"int_omni", "24"}};
	const auto text = Joined(HK::AbilityLines(d, PLAIN));
	KT1_CHECK(text.find("radar - radius 100\narea shield - radius 10, strength 5,000, regeneration 60.0/s, recharge 45.0 s\ndeep sensor - radius 24") == 0);
	KT1_CHECK(text.find("radar", 5) == std::string::npos);
	d.params["shd_by_upgrade"] = "1";
	d.params["abilities"] = "";
	KT1_CHECK(Joined(HK::AbilityLines(d, PLAIN)).find("shield") == std::string::npos);
}

KT1_CASE("HUD-CARD-ENGINEER", "UI14: build rate, radius and orders; reverse speed, acceleration, turn rate and the transport slow-down") {
	HK::Def d;
	KT1_CHECK(HK::EngineeringLines(d).empty() && HK::MoveLines(d).empty());
	d.builder = true;
	d.buildSpeed = 10.0f;
	d.buildDistance = 80.0f;
	d.options = 3;
	d.repairSpeed = 10.0f;
	d.reclaimSpeed = 10.0f;
	const auto eng = HK::EngineeringLines(d);
	KT1_CHECK(eng.size() == 2 && eng[0] == "Engineering - build rate 10.0, radius 10" && eng[1] == "Assist, Build, Repair, Reclaim");
	d.factory = true;
	KT1_CHECK(HK::EngineeringLines(d).empty());
	d.speed = 24.0f;
	d.reverseSpeed = 16.0f;
	d.acceleration = 12.0f;
	d.turnRate = 90.0f;
	d.transportSlow = 1.2f;
	const auto move = HK::MoveLines(d);
	KT1_CHECK(move.size() == 2 && move[0] == "speed 3.0, reverse 2.0, acceleration 1.5, turn rate 90" && move[1] == "Slows its transport by 0.15");
	d.canFly = true;
	KT1_CHECK(HK::MoveLines(d)[0] == "speed 3.0");
}

KT1_CASE("HUD-CARD-BUILD-ARMOUR", "UI14: the build card shows armour and damage taken with the armament, a preset its upgrades") {
	HK::Def d;
	d.title = "Frame";
	d.radar = 80;
	KT1::Core::HudBuild::CardContext c;
	c.armourKind = "tank";
	c.armourLine = "kinetic 0.500x";
	auto rml = KT1::Core::HudBuild::Card(d, c);
	KT1_CHECK(rml.find("Armour: tank") != std::string::npos && rml.find("Damage taken: kinetic 0.500x") != std::string::npos);
	KT1_CHECK(rml.find("dc-ability\">radar - radius 10") != std::string::npos);
	c.armament = false;
	c.presetUpgrades = "Shield, Sensor";
	rml = KT1::Core::HudBuild::Card(d, c);
	KT1_CHECK(rml.find("Armour") == std::string::npos && rml.find("Upgrades: Shield, Sensor") != std::string::npos && rml.find("dc-ability") == std::string::npos);
}

KT1_CASE("HUD-CARD-WEAPON-TITLE", "owner 2027-01-01: a weapon goes by what it is, never by its code") {
	const auto title = [](const char* look, const char* targets, const char* category = "", const char* type = "Cannon") {
		HK::WeaponKind k;
		k.look = look; k.targets = targets; k.category = category; k.engineType = type;
		return HK::WeaponTitle(k);
	};
	const char* GROUND = "land,sea floor,water surface";
	KT1_CHECK_EQ(title("dart", GROUND, "direct"), "Machine gun");
	KT1_CHECK_EQ(title("shell", GROUND, "direct"), "Cannon");
	KT1_CHECK_EQ(title("shell", "land,water surface", "indirect"), "Artillery");
	KT1_CHECK_EQ(title("rail", GROUND), "Rail gun");
	KT1_CHECK_EQ(title("plasma", GROUND), "Plasma gun");
	KT1_CHECK_EQ(title("bolt", GROUND), "Energy gun");
	KT1_CHECK_EQ(title("beam", GROUND), "Beam");
	KT1_CHECK_EQ(title("beam", "air"), "Anti-air beam");
	KT1_CHECK_EQ(title("plasma", "air"), "Anti-air gun");
	KT1_CHECK_EQ(title("flak", "air"), "Flak gun");
	KT1_CHECK_EQ(title("missile", "air"), "Anti-air missiles");
	KT1_CHECK_EQ(title("missile", GROUND), "Missiles");
	KT1_CHECK_EQ(title("missile", "incoming strategic rocket"), "Nuclear missile defence");
	KT1_CHECK_EQ(title("beam", "incoming rocket,incoming strategic rocket"), "Missile defence");
	KT1_CHECK_EQ(title("torpedo", "under water"), "Torpedoes");
	KT1_CHECK_EQ(title("depth", "water surface,under water"), "Depth charges");
	KT1_CHECK_EQ(title("bomb", "land,water surface"), "Bombs");
	KT1_CHECK_EQ(title("cmdbolt", ""), "Main gun");
	KT1_CHECK_EQ(title("plasma", GROUND, "kamikaze"), "Self-destruct charge");
	KT1_CHECK_EQ(title("", "", "direct", "BeamLaser"), "Beam");     // the commander's upgrade beam states no look
	KT1_CHECK_EQ(title("", ""), "Gun");
	// the effect families the units' data names with a class letter (1295: a missile launcher read "Gun")
	KT1_CHECK_EQ(title("tms_f", GROUND, "indirect", "LaserCannon"), "Missiles");      // t2_land_mml_a
	KT1_CHECK_EQ(title("art_a", GROUND, "indirect"), "Artillery");                    // t1_land_arty_a
	KT1_CHECK_EQ(title("sonic", GROUND, "indirect"), "Artillery");                    // t3_arty_y
	KT1_CHECK_EQ(title("sonic", GROUND, "direct"), "Sonic gun");
	KT1_CHECK_EQ(title("sonic", "air", "antiair"), "Anti-air gun");
	KT1_CHECK_EQ(title("aa_f1", "air", "antiair"), "Flak gun");                       // t2_aa_a
	KT1_CHECK_EQ(title("aa_m3", "air", "antiair", "LaserCannon"), "Anti-air missiles");   // t3_aa_x
	KT1_CHECK_EQ(title("pls_k", GROUND, "direct"), "Energy gun");
	KT1_CHECK_EQ(title("pls_aa", "air", "antiair"), "Anti-air gun");
	KT1_CHECK_EQ(title("las_d", GROUND, "direct"), "Plasma gun");
	KT1_CHECK_EQ(title("beam_d", GROUND, "direct", "BeamLaser"), "Beam");
	KT1_CHECK_EQ(title("beam_j", "incoming rocket", "defence", "BeamLaser"), "Missile defence");
	KT1_CHECK_EQ(title("amd_b", "incoming rocket", "defence"), "Missile defence");
	KT1_CHECK_EQ(title("stm_i", "incoming strategic rocket", "defence"), "Nuclear missile defence");
	KT1_CHECK_EQ(title("depth", "incoming torpedo", "defence"), "Torpedo defence");
	KT1_CHECK_EQ(title("rkt_e", GROUND, "direct"), "Rockets");
	KT1_CHECK_EQ(title("bmb_a", GROUND, "none", "AircraftBomb"), "Bombs");
	KT1_CHECK_EQ(title("trp_h", "under water", "antinaval", "TorpedoLauncher"), "Torpedoes");
	KT1_CHECK_EQ(title("corrosive", "under water", "antinaval", "TorpedoLauncher"), "Torpedoes");
	KT1_CHECK_EQ(title("corrosive", GROUND, "direct"), "Corrosive gun");
	KT1_CHECK_EQ(title("charged", GROUND, "direct", "LaserCannon"), "Charged gun");
	KT1_CHECK_EQ(title("gravity", GROUND, "direct"), "Gravity gun");
	KT1_CHECK_EQ(title("shieldbreaker", GROUND, "direct"), "Shield breaker");
	KT1_CHECK_EQ(title("sui_a", GROUND, "none"), "Self-destruct charge");
	KT1_CHECK_EQ(title("t1d_a", GROUND, "direct"), "Gun");
	KT1_CHECK_EQ(title("t2d_a", GROUND, "direct"), "Cannon");
	KT1_CHECK_EQ(title("new_a", GROUND, "direct"), "Gun");                            // a family not known here: never its code
	HK::WeaponKind k;
	k.look = "cmdbolt"; k.overcharge = true;
	KT1_CHECK_EQ(HK::WeaponTitle(k), "Overcharge");
	k = {}; k.look = "missile"; k.silo = "strategic missile";
	KT1_CHECK_EQ(HK::WeaponTitle(k), "Nuclear missile");
	k.silo = "tactical missile";
	KT1_CHECK_EQ(HK::WeaponTitle(k), "Tactical missile");
}

KT1_CASE("HUD-CARD-WEAPON-NUMBER", "owner 2027-01-01: unlike weapons of one title are numbered, alike ones share a line, and no kind is said twice") {
	HK::Def d;
	auto fitted = Gun("Cannon", "direct", 30.0f, 1.0f);
	fitted.upgrade = "GUN";
	d.weapons = {Gun("Cannon", "direct", 10.0f, 1.0f), Gun("Cannon", "direct", 20.0f, 1.0f), Gun("Cannon", "direct", 20.0f, 1.0f),
		Gun("Anti-air gun", "antiair", 5.0f, 1.0f), fitted};
	const auto text = All(HK::WeaponLines(d));
	KT1_CHECK(text.find("Cannon 1 (Direct fire)\n") != std::string::npos);
	KT1_CHECK(text.find("Cannon 2 (Direct fire) x2\n") != std::string::npos);
	KT1_CHECK(text.find("With upgrades:\nCannon 3 (Direct fire)\n") != std::string::npos);
	KT1_CHECK(text.find("Anti-air gun\n") != std::string::npos);
	d.weapons.clear();
	d.params["spc_silo_kind"] = "strategic missile";
	d.params["spc_silo_damage"] = "100";
	KT1_CHECK(All(HK::WeaponLines(d)).starts_with("Nuclear missile (manual fire)\n"));
	d.weapons = {Gun("Nuclear missile defence", "defence", 0.0f, 1.0f)};      // the interceptor's own weapon takes its missile's facts
	d.params = {{"spc_silo_kind", "missile interceptor"}, {"spc_silo_missile_cost_mass", "90"}};
	const auto guard = All(HK::WeaponLines(d));
	KT1_CHECK(guard.starts_with("Nuclear missile defence\n") && guard.find("Missile cost: Material 90") != std::string::npos);
	KT1_CHECK(guard.find("manual fire") == std::string::npos && guard.find("defence 2") == std::string::npos);
}
