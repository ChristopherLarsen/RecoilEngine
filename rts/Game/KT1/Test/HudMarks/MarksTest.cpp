/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HudMarks rules, engine-free: deposit stages, adjacency links, combat cells. Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only MARKS-

#include "../KT1Test.h"

#include "Game/KT1/Core/HudMarks/Contours.h"
#include "Game/KT1/Core/HudMarks/CrystalOutcrop.h"
#include "Game/KT1/Core/HudMarks/MarkHeight.h"
#include "Game/KT1/Core/HudMarks/MarkSize.h"
#include "Game/KT1/Core/HudMarks/Marks.h"

using namespace KT1::Core::HudMarks;

namespace {

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
Structure At(int id, float x, const Adjacent& info, int team = 0) { return {id, team, x, 0.0f, info}; }

} // namespace

// The brackets on the target are drawn from this answer. The line part of D is open in the requirement. In a match: fac_assist=1
KT1_CASE("UI-153-D", "UI-153 v12 R17: a factory selected alone that guards a second factory marks it, and only then") {
	struct Order { int guards; };
	const std::map<int, std::vector<Order>> orders{{0, {Order{-1}, Order{7}, Order{5}, Order{6}}}, {5, {}}, {7, {Order{0}}}};
	const auto factory = [](int unit) { return unit == 0 || unit == 5 || unit == 6; };       // 7 is a tank
	const auto target = [&](const std::vector<int>& selection) {
		return AssistTarget(selection, factory, [&](int unit) { return orders.at(unit); }, [](const Order& o) { return o.guards; }, factory);
	};
	KT1_CHECK_EQ(target({0}), 5);           // past a move and a guarded tank, the first factory
	KT1_CHECK_EQ(target({5}), -1);          // no guard order
	KT1_CHECK_EQ(target({7}), -1);          // a tank guarding a factory
	KT1_CHECK_EQ(target({0, 5}), -1);       // not alone
	KT1_CHECK_EQ(target({}), -1);
}

KT1_CASE("MARKS-WATER-HEIGHT", "pings, markers, waypoints and previews stand on the water surface, on land on the ground") {
	KT1_CHECK(MarkHeight(-120.0f) == 0.0f && MarkHeight(0.0f) == 0.0f && MarkHeight(35.0f) == 35.0f);
}

KT1_CASE("MARKS-SITE-HEIGHT", "a floating structure's site stands on the water surface, a sea-bed structure's on the floor") {
	KT1_CHECK(SiteHeight(-120.0f, true) == 0.0f && SiteHeight(-120.0f, false) == -120.0f);
	KT1_CHECK(SiteHeight(35.0f, true) == 35.0f && SiteHeight(35.0f, false) == 35.0f);
}

// model boxes at rest, elmos (synthetic, near the real ones)
KT1_CASE("MARKS-SIZE-CORNERS", "owner 2027-01-01: the selection corners fit the drawn unit: no smallest size of 6, no height counted as width") {
	const Drawn engineer = DrawnOf({-2.4f, 0, -3.2f}, {2.4f, 2.9f, 3.8f}), tower{3.3f, 3.3f, 13.4f}, ship{60, 12, 23};
	KT1_CHECK(Near(engineer.ahead, 3.8f) && Near(engineer.aside, 2.4f) && Near(engineer.top, 2.9f));
	KT1_CHECK(ReticleHalf(engineer, 0) > engineer.Long() && ReticleHalf(engineer, 0) < 1.2f * engineer.Long());
	KT1_CHECK(Near(ReticleHalf(tower, 4), 4.6f));       // a structure's corners go round its ground
	KT1_CHECK(Near(ReticleHalf(ship, 0), 48 * 1.15f));
	KT1_CHECK(ReticleHalf(Drawn{}, 0) > 0 && ReticleHalf(DrawnOf({1e4f, 1e4f, 1e4f}, {-1e4f, -1e4f, -1e4f}), 0) < 3);   // no model
}

KT1_CASE("MARKS-SIZE-BAR", "owner 2027-01-01: the bar hangs close under the unit, clear of its model, and is as wide as the unit") {
	const Drawn tank{5.2f, 3.5f, 5.2f}, walker{9.6f, 18, 43};
	const float above = BarDrop(tank, 0, 0.35f), tilted = BarDrop(tank, 0.5f, 0.35f);
	KT1_CHECK(above > tank.Reach() && above < tank.Long() + 1);
	KT1_CHECK(tilted < above);                          // the ground is seen foreshortened
	KT1_CHECK(BarDrop(walker, -0.3f, 0.5f) > 0.3f * 43);   // at the foot of the screen a tall model leans over its feet
	KT1_CHECK(Near(BarWidth(tank, 6), 7) && Near(BarWidth(tank, 12), 12));
	KT1_CHECK(Near(BarHeight(7, 0.6f), 0.7f) && Near(BarHeight(36, 0.6f), 1) && Near(BarHeight(36, 1.5f), 1.5f));
}

KT1_CASE("MARKS-BRACKETS", "20-063: hover stroke respects its pixel floor, rotation and line width cap") {
	const auto width = [](float x, float y, float height) { return BracketWidth(x, y, height, 3.0f, 0.2f, 0.3f); };
	KT1_CHECK(Near(width(10, 0, 720), 3) && Near(width(10, 0, 2160), 6));
	KT1_CHECK(Near(width(300, 0, 1080), 4.5f) && Near(width(0, 300, 1080), 4.5f));
	KT1_CHECK(Near(width(180, 240, 1080), 4.5f) && Near(width(1000, 0, 1080), 12));
}

KT1_CASE("MARKS-BRACKET-LIFT", "UI-GAP-028: the pack's 0.12 map units above the ground are 0.96 elmos") {
	KT1_CHECK(Near(BracketLift(0.12f), 0.96f) && BracketLift(0.0f) == 0.0f);
}

// The brackets take no zoom at all (KT1UnitMarks Set: selected units, every frame); what the zoom changes is their size on screen
KT1_CASE("RND-006-I2", "RND-006 v5: at the farthest zoom a selected unit's corner marks keep their least width in pixels") {
	constexpr float LEAST = 3.0f;     // PARITY (ren_SelectBracketMinPixelSize; uihover_roster thickness_min_px)
	for (const float sidePx: {200.0f, 20.0f, 2.0f, 0.1f, 0.0f})
		for (const float height: {720.0f, 1080.0f, 2160.0f}) KT1_CHECK(BracketWidth(sidePx, 0.0f, height, LEAST, 0.2f, 0.3f) >= LEAST);
}

KT1_CASE("MARKS-STAGES", "the badge fades first, the prop and the far icon cross-fade") {
	KT1_CHECK(Near(StageAt(500.0f).badge, 1.0f) && Near(StageAt(500.0f).prop, 1.0f) && Near(StageAt(500.0f).icon, 0.0f));
	KT1_CHECK(Near(StageAt(1500.0f).badge, 0.0f) && Near(StageAt(1500.0f).prop, 1.0f));
	for (const float d: {1700.0f, 1900.0f, 2000.0f, 2300.0f}) KT1_CHECK(Near(StageAt(d).prop + StageAt(d).icon, 1.0f));
	KT1_CHECK(Near(StageAt(2000.0f).icon, 0.5f));
	for (const float d: {500.0f, 1300.0f, 1500.0f, 1700.0f, 2000.0f, 2300.0f}) {
		const auto hydro = StageAt(d, true);
		KT1_CHECK(hydro.prop == 0.0f && Near(hydro.badge + hydro.icon, 1.0f));
	}
	KT1_CHECK(DepositScale("1.5") == 1.5f && DepositScale("0") == 0.0f);
	for (const auto* bad: {"", "-2", "foo", "1.2z", "nan", "inf"}) KT1_CHECK(DepositScale(bad) == 1.0f);
}

KT1_CASE("MARKS-OUTCROP", "bug 23: the deposit's crystals stand twice as tall as the old spikes (1), no wider (0.77), and cheap to draw") {
	constexpr float OLD_HEIGHT = 1.0f, OLD_REACH = 0.77f, SLACK = 1e-3f;
	for (int turn = 0; turn < Outcrop::TURNS; ++turn) {
		const auto model = Outcrop::Build(turn, {0.616f, 0.559f, 0.555f});
		KT1_CHECK(!model.empty() && model.size() % 3 == 0 && model.size() / 3 <= 160);
		float top = 0.0f, reach = 0.0f;
		for (const auto& v: model) {
			top = std::max(top, v.pos[1]);
			reach = std::max(reach, std::hypot(v.pos[0], v.pos[2]));
			for (const float c: v.colour) KT1_CHECK(c >= 0.0f && c <= 1.0f);
		}
		KT1_CHECK(Near(top, 2.0f * OLD_HEIGHT));
		KT1_CHECK(reach <= OLD_REACH + SLACK);
	}
	KT1_CHECK(Outcrop::TurnOf(0.0f) == 0 && Outcrop::TurnOf(359.0f) == 0 && Outcrop::TurnOf(90.0f) == 4);
}

KT1_CASE("MARKS-HEADING", "a site's heading is fixed by its cell, 0 to 359 whole degrees") {
	KT1_CHECK(Near(Heading(5944.0f, 1320.0f, 16.0f), Heading(5950.0f, 1325.0f, 16.0f)));
	KT1_CHECK(Near(Heading(16.0f, 32.0f, 16.0f), std::fmod(7919.0f + 2.0f * 104729.0f + 62.0f, 360.0f)));
	for (int k = 0; k < 500; ++k) {
		const float h = Heading(static_cast<float>(k) * 16.0f, static_cast<float>(499 - k) * 16.0f, 16.0f);
		KT1_CHECK(h >= 0.0f && h < 360.0f && Near(h, std::floor(h)));
	}
}

KT1_CASE("MARKS-MINIMAP", "the minimap mark is the cell, at least one pixel") {
	KT1_CHECK(Near(MinimapHalf(16.0f, 8192.0f, 256.0f), 0.5f));
	KT1_CHECK(Near(MinimapHalf(16.0f, 8192.0f, 2048.0f), 2.0f));
}

KT1_CASE("MARKS-LINKS", "a giver links to what takes its bonus, touching and of its army") {
	Adjacent power, user;
	power.productionEnergy = 1;
	power.gives.upkeep = 0.2f;
	user.upkeepEnergy = 5.0f;
	power.width = power.depth = user.width = user.depth = 2;
	KT1_CHECK_EQ(Links({At(1, 0.0f, power), At(2, 2.0f, user)}, 1.0f).size(), 1u);
	KT1_CHECK_EQ(Links({At(1, 0.0f, power), At(2, 3.0f, user)}, 1.0f).size(), 0u);
	KT1_CHECK_EQ(Links({At(1, 0.0f, power), At(2, 3.5f, user)}, 1.0f).size(), 0u);
	KT1_CHECK_EQ(Links({At(1, 0.0f, power), At(2, 2.0f, user, 1)}, 1.0f).size(), 0u);
	auto corner = At(2, 2.0f, user);
	corner.z = 2.0f;
	KT1_CHECK_EQ(Links({At(1, 0.0f, power), corner}, 1.0f).size(), 0u);
	const auto both = Links({At(10, 0.0f, power), At(2, 2.0f, user), At(-1, -2.0f, power), At(9, -4.0f, user)}, 1.0f);
	KT1_CHECK_EQ(both.size(), 2u);
	KT1_CHECK(both[0].from == 10 && both[1].from == -1);
}

KT1_CASE("MARKS-ADJ-STATION", "09-001: a station with build power alone accepts the same discount as a factory") {
	Adjacent plant, station;
	plant.width = plant.depth = 2;
	plant.gives.buildEnergy = 0.125f;
	station.width = station.depth = 4;
	station.builds = true;
	for (int id : {-1, 2}) {
		const auto links = Links({At(1, 0, plant), At(id, 3, station)}, 1);
		KT1_CHECK(links.size() == 1 && links[0].to == id && links[0].kind == LinkKind::Energy);
	}
	station.builds = false;
	KT1_CHECK(Links({At(1, 0, plant), At(2, 3, station)}, 1).empty());
}

KT1_CASE("MARKS-ADJ-SIZES", "links read the applicable size from roster bonus lists") {
	Adjacent storage, plant;
	storage.gives.energy = KT1::Core::EconomyRules::Adjacency::ReadSizes("0.25,0,0.1");
	storage.width = storage.depth = 4;
	plant.productionEnergy = 1;
	plant.width = plant.depth = 2;
	KT1_CHECK_EQ(Links({At(1, 0, storage), At(2, 3.5f, plant)}, 1).size(), 1u);
	auto partial = At(2, 3.5f, plant);
	partial.z = 1.5f;
	KT1_CHECK(Links({At(1, 0, storage), partial}, 1).empty());
	plant.width = plant.depth = 4;
	KT1_CHECK(Links({At(1, 0, storage), At(2, 4, plant)}, 1).empty());
}

KT1_CASE("MARKS-ADJ-BUILD", "placement and finished links use receiver size and actual build discounts") {
	Adjacent plant, fabricator, factory;
	plant.width = plant.depth = 2;
	fabricator.width = fabricator.depth = 4;
	factory.width = factory.depth = 8;
	plant.gives.buildEnergy = KT1::Core::EconomyRules::Adjacency::ReadSizes("0,0,0,0.01563");
	fabricator.gives.buildMass = 0.0125f;
	KT1_CHECK(Links({At(1, -5, plant), At(-1, 0, factory), At(2, 6, fabricator)}, 1).empty());
	factory.builds = true;
	for (int id: {-1, 3}) {
		const auto links = Links({At(1, -5, plant), At(id, 0, factory), At(2, 6, fabricator)}, 1);
		KT1_CHECK_EQ(links.size(), 2u);
		KT1_CHECK(links[0].from == 1 && links[0].to == id && links[0].kind == LinkKind::Energy);
		KT1_CHECK(links[1].from == 2 && links[1].to == id && links[1].kind == LinkKind::Mass);
	}
	const auto preview = At(-1, 0, factory);
	const auto generator = At(-1, -5, plant);
	KT1_CHECK_EQ(Links({At(1, -5, plant), At(2, 6, fabricator), At(3, -10, factory)}, 1, &preview).size(), 2u);
	const auto reverse = Links({At(3, 0, factory)}, 1, &generator);
	KT1_CHECK(reverse.size() == 1 && reverse[0].from == -1 && reverse[0].to == 3);
	factory.width = factory.depth = 2;
	KT1_CHECK(Links({At(1, -2, plant), At(-1, 0, factory)}, 1).empty());
}

KT1_CASE("MARKS-COMBAT", "a cell's heat rises to 1 and fades to nothing over its life") {
	CombatCells cells(512.0f, 100.0f);
	cells.Hit(100.0f, 100.0f, 0.0f, 10.0f);
	KT1_CHECK(Near(cells.Active(0.0f)[0].heat, 0.1f) && Near(cells.Active(50.0f)[0].heat, 0.05f));
	KT1_CHECK(Near(cells.Active(0.0f)[0].x, 256.0f));
	for (int i = 0; i < 20; ++i) cells.Hit(100.0f, 100.0f, 0.0f, 10.0f);
	KT1_CHECK(Near(cells.Active(0.0f)[0].heat, 1.0f));
	KT1_CHECK(cells.Active(100.0f).empty() && cells.Empty());
}

KT1_CASE("MARKS-CONTOURS", "a line at the water and six above it; a level crosses a slope once a cell") {
	const auto levels = LevelsOf(-10.0f, 70.0f);
	KT1_CHECK(levels.size() == 7 && levels[0].shore && Near(levels[1].height, 10.0f) && Near(levels[6].height, 60.0f));
	KT1_CHECK(LevelsOf(5.0f, 20.0f).empty());
	const Grid slope{2, 1, 64.0f, {0.0f, 10.0f, 20.0f, 0.0f, 10.0f, 20.0f}};
	const auto lines = Trace(slope, 5.0f);
	KT1_CHECK(lines.size() == 1 && Near(lines[0].x1, 32.0f) && Near(lines[0].x2, 32.0f));
}

KT1_CASE("RND-006-I2-R10", "R10: a selected unit's corner marks are never under the pixel floor, at the farthest zoom (tiny box) and every screen height") {
	const float least = 3.0f;     // the floor of the 20-063 case; the pack's bracket_min_px is this argument
	for (const float height: {720.0f, 1080.0f, 1440.0f, 2160.0f}) {
		const float floor = least * std::max(1.0f, height / 1080.0f);
		for (const float box: {0.0f, 1.0f, 4.0f, 10.0f, 40.0f, 400.0f})
			KT1_CHECK(BracketWidth(box, box, height, least, 0.2f, 0.3f) >= floor - 1e-4f);
		KT1_CHECK(Near(BracketWidth(0.0f, 0.0f, height, least, 0.2f, 0.3f), floor));
	}
}
