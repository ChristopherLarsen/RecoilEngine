/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudUnitDetail/Detail.h"

using namespace KT1::Core::HudUnitDetail;

KT1_CASE("HUD-DETAIL-ROWS", "weapons, regeneration, armour, economy and queue rows") {
	Def d;
	KT1_CHECK(WeaponsRml(d).empty() && Regen(d).empty());
	KT1::Core::HudKit::Weapon w;
	w.name = "gun";
	w.damage = 10.0f;
	w.reload = 2.0f;
	w.range = 160.0f;
	w.salvo = 3;
	d.weapons.push_back(w);
	w.shield = 500.0f;
	d.weapons.push_back(w);
	KT1_CHECK_EQ(Weapons(d).size(), size_t(1));
	KT1_CHECK(Regen(d).size() == 1 && Regen(d).front().second == "500");
	KT1_CHECK(WeaponsRml(d).find("Damage 10 x 3, reload 2s, range 20, kinetic, 15 dps") != std::string::npos);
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
