/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudKit/SplitPieces.h"
#include "Game/KT1/Core/HudUnitDetail/Detail.h"

using namespace KT1::Core::HudUnitDetail;

KT1_CASE("HUD-DETAIL-ROWS", "weapons, regeneration, armour, economy and queue rows") {
	Def d;
	KT1_CHECK(WeaponsRml(d).empty() && Regen(d).empty());
	KT1::Core::HudKit::Weapon w;
	w.title = "gun";
	w.damage = 10.0f;
	w.reload = 2.0f;
	w.range = 160.0f;
	w.salvo = 3;
	d.weapons.push_back(w);
	w.shield = 500.0f;
	d.weapons.push_back(w);
	KT1_CHECK_EQ(KT1::Core::HudKit::CardWeapons(d).size(), size_t(1));
	KT1_CHECK(Regen(d).size() == 1 && Regen(d).front().second == "500");
	KT1_CHECK(WeaponsRml(d).find("Damage 10.0 x3, range 20, every 2.0s, 15.0/s") != std::string::npos);
	d.autoHeal = 2.0f;
	d.params = {{"shd_max_health", "500"}, {"shd_regen_rate", "0"}, {"eco_production_mass", "1.5"}, {"cmb_armour_class", "tank"}};
	KT1_CHECK(Regen(d).size() == 2 && Regen(d)[1].second == "500");
	KT1_CHECK(ArmourClass(d) == "tank" && ArmourLine({{"b", 0.5f}, {"a", 1.5f}, {"c", 1.0f}}) == "a 1.500x, b 0.500x");
	KT1_CHECK(EconomyRml(d).find("Material 1.500/s / Power 0/s") != std::string::npos);
	d.energyUpkeep = 3.0f;
	d.buildTime = 120.0f;
	KT1_CHECK(EconomyRml(d).find("Material 0/s / Power 3/s") != std::string::npos);
	KT1_CHECK(EconomyRml(d).find("Build work") != std::string::npos);
	d.params["eco_upkeep_energy"] = "0";
	KT1_CHECK(EconomyRml(d).find("Upkeep") == std::string::npos);
	KT1_CHECK(RowRml({"Cargo", "A & B"}).find("A &amp; B") != std::string::npos);
	const auto runs = Runs({-4, -4, 10, -5, -4});
	KT1_CHECK(runs.size() == 3 && runs[0].def == 4 && runs[0].count == 2);
	KT1_CHECK(runs[1].def == 5 && runs[2].def == 4 && runs[2].count == 1);
}

KT1_CASE("HUD-DETAIL-PIECES", "PARITY:lua ui/game/unitviewDetail.lua:612-617: a card's damage counts the pieces a shell splits into") {
	using KT1::Core::HudKit::SplitPieces;
	using Params = std::map<std::string, std::string>;
	KT1_CHECK_EQ(SplitPieces(Params{}), 1.0f);
	const Params light{{"impact_pattern", "burst_fragments"}, {"frag_count", "5"}};
	KT1_CHECK_EQ(SplitPieces(light), 5.0f);                                                                  // UEL0103, XSL0103
	KT1_CHECK_EQ(SplitPieces(Params{{"impact_pattern", "burst_fragments"}, {"frag_count", "6"}, {"frag2_count", "6"}}), 36.0f);   // XAB2307: 6, then 6 each
	KT1_CHECK_EQ(SplitPieces(Params{{"impact_pattern", "burst_fragments"}}), 1.0f);                          // T1-AIR-BOMB-X: no split of ours
	KT1_CHECK_EQ(SplitPieces(Params{{"impact_pattern", "split_on_water"}, {"split_count", "3"}}), 1.0f);     // a torpedo: no Fragments
	KT1_CHECK_EQ(SplitPieces(Params{{"impact_pattern", "burst_fragments"}, {"frag_count", "0"}}), 1.0f);
	Def d;
	KT1::Core::HudKit::Weapon w;
	w.title = "shell";
	w.damage = 100.0f * SplitPieces(light);
	w.reload = 5.0f;
	w.range = 240.0f;
	d.weapons.push_back(w);
	KT1_CHECK(WeaponsRml(d).find("Damage 500, range 30, every 5.0s, 100/s") != std::string::npos);
}

KT1_CASE("HUD-DETAIL-AMOUNTS", "full numbers with a comma, never K; each rate on a row of its own") {
	using namespace KT1::Core::HudKit;
	KT1_CHECK(Amount(999.4f) == "999" && Amount(12000.0f) == "12,000" && Amount(5000000.0f) == "5,000,000");
	KT1_CHECK(CardNumber(12250.0f) == "12,250" && CardNumber(22.0f) == "22.0" && InfoNumber(19000.0f) == "19,000" && InfoNumber(2.5f) == "2.500");
	KT1_CHECK(Distance(4000.0f) == "4,000" && Distance(22.5f) == "22.5");
	Def d;
	KT1_CHECK(RatesRml(d).empty());
	d.metalCost = 2000.0f;
	d.energyCost = 5000000.0f;
	d.buildTime = 6000000.0f;
	d.buildSpeed = 10.0f;
	d.reclaimSpeed = 1500.0f;
	KT1_CHECK(EconomyRml(d).find(RowRml({"Cost", "Material 2,000 / Power 5,000,000"}) + RowRml({"Build work", "6,000,000"})) != std::string::npos);
	KT1_CHECK(RatesRml(d).find(RowRml({"Build rate", "10/s"}) + RowRml({"Reclaim rate", "1,500/s"})) != std::string::npos);
}
