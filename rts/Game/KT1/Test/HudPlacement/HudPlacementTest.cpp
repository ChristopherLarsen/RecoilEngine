/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudPlacement/Place.h"
#include "Game/KT1/Core/HudPlacement/SiteOrders.h"

using namespace KT1::Core::HudPlacement;
using KT1::Core::HudKit::Def;

KT1_CASE("HUD-PLACE-STAMP-HOLD", "Shift release ends a stamp only after placing a valid order") {
	StampHold hold;
	KT1_CHECK(hold.Keep(true, false, false) && hold.Keep(false, false, false));
	KT1_CHECK(hold.Keep(true, true, false) && hold.Keep(true, false, false));
	KT1_CHECK(!hold.Keep(false, false, false));
	hold = {};
	KT1_CHECK(hold.Keep(false, false, false) && !hold.Keep(false, true, false));
	KT1_CHECK(!hold.Keep(true, false, true));
}

KT1_CASE("HUD-PLACE-ROTATE", "stamp turns preserve saved offsets and rotate around the first structure") {
	const Point p{10, -32};
	const auto left = TurnOffset(p, 3);
	KT1_CHECK(left.x == 32 && left.z == 10);
	KT1_CHECK(TurnOffset(left, 1).x == p.x && TurnOffset(left, 1).z == p.z);
	KT1_CHECK(TurnOffset(p, 4).x == p.x && TurnOffset(p, 4).z == p.z);
	KT1_CHECK(TurnOffset({}, 2).x == 0 && TurnOffset({}, 2).z == 0);
}

KT1_CASE("HUD-PLACE-SIZE", "footprint, placement rectangle, skirt and row step, turned by the facing") {
	Def d;
	KT1_CHECK(Footprint(4, 6, 0).w == 32.0f && Footprint(4, 6, 1).w == 48.0f);
	KT1_CHECK(Place(d, 4, 6, 3).h == 32.0f);
	KT1_CHECK(Skirt(d, 4, 6, 1).w == 48.0f);
	d.params["place_x"] = "56";
	d.params["place_z"] = "72";
	KT1_CHECK(Place(d, 4, 6, 0).w == 56.0f && Place(d, 4, 6, 1).w == 72.0f);
	KT1_CHECK(Skirt(d, 4, 6, 0).w == 56.0f && Skirt(d, 4, 6, 1).w == 72.0f);
	KT1_CHECK(Pitch(d, 4, 6, 0, 16.0f).w == 72.0f);
	d.params["skirt_x"] = d.params["skirt_z"] = "48";
	KT1_CHECK(Skirt(d, 4, 6, 1).w == 48.0f && Pitch(d, 4, 6, 0, 0.0f).w == 48.0f);
}

KT1_CASE("HUD-PLACE-ROW", "a site every whole step; a row along the drag; a box, at most 60") {
	KT1_CHECK(SiteCount(0.0f, 48.0f) == 1 && SiteCount(40.0f, 48.0f) == 1 && SiteCount(48.0f, 48.0f) == 2 && SiteCount(-96.0f, 48.0f) == 3);
	const Size p{48.0f, 48.0f};
	const auto row = Layout({100, 100}, {4, 100}, false, p);
	KT1_CHECK(row.size() == 3 && row[1].x == 52.0f && row[1].z == 100.0f && row[2].x == 4.0f);
	const auto box = Layout({0, 0}, {48, 96}, true, p);
	KT1_CHECK(box.size() == 6 && box[1].x == 48.0f && box[2].x == 0.0f && box[2].z == 48.0f);
	KT1_CHECK(Layout({0, 0}, {4800, 4800}, true, p).size() == MAX_BOX_SITES);
}

KT1_CASE("HUD-PLACE-LONG-ROW", "UI-GAP-003 v9 Q, R, BP1c, BP1d: a drag along the whole of the largest map lays every step of a row and every copy of a template, and each valid site gets its order") {
	constexpr float MAP = 32768 - 8;   // the largest map, 4096 cells, from its first cell to its last
	struct Site { int def, facing; float x, z; Verdict verdict = {}; };
	const auto orders = [](const std::vector<Point>& places, float half) {
		Reservations kept;
		std::vector<Site> sites;
		for (const auto& p: places) {
			sites.push_back({7, 0, p.x, p.z});
			const auto at = KT1::Core::Placement::Around(p.x, p.z, {half, half});
			if (!kept.Keep(at, at)) sites.back().verdict.reason = "overlaps structure";
		}
		size_t given = 0, first = 0;
		IssueSites(sites, {1}, false, [](int, int) { return true; }, [&](const std::vector<int>&, const Site&, bool shift) { ++given; first += shift ? 0 : 1; });
		return first == 1 ? given : 0;
	};
	const auto wall = Layout({4, 4}, {4 + MAP, 4}, false, {8, 8});
	KT1_CHECK_EQ(wall.size(), size_t(4096));
	KT1_CHECK(wall[60].x == 484.0f && wall.back().x == 4 + MAP && wall.back().z == 4);
	KT1_CHECK_EQ(orders(wall, 4), size_t(4096));
	const auto slant = Layout({4, 4}, {4 + MAP, 4 + MAP}, false, {8, 8});
	KT1_CHECK(slant.size() == 4096 && slant.back().x == slant.back().z);
	const auto copies = TemplateCopies({0, 0}, {0, 8000}, {64, 80});
	KT1_CHECK(copies.size() == 101 && copies.back().z == 8000.0f);
	KT1_CHECK_EQ(orders(copies, 32), size_t(101));
}

KT1_CASE("HUD-PLACE-SLANT", "UI-GAP-003 v8 O, P, G, H: a slanting drag gives a slanting row, whole steps only") {
	const Size cell{8, 8};
	const auto slant = Layout({0, 0}, {32, -16}, false, cell);
	KT1_CHECK(slant.size() == 5);
	for (size_t i = 0; i < slant.size(); ++i) KT1_CHECK(slant[i].x == 8.0f * static_cast<float>(i) && slant[i].z == -4.0f * static_cast<float>(i));
	const Size two{16, 16};
	KT1_CHECK(Layout({0, 0}, {24, 0}, false, two).size() == 2 && Layout({0, 0}, {32, 0}, false, two).size() == 3);
	KT1_CHECK(Layout({0, 0}, {40, 0}, false, two).size() == 3 && Layout({0, 0}, {48, 0}, false, two).size() == 4);
	// one cell by two: a step is the side along the drag (owner 2026-12-26, bug 30)
	const Size narrow{8, 16};
	const auto east = Layout({0, 0}, {32, 0}, false, narrow), south = Layout({0, 0}, {0, 32}, false, narrow);
	KT1_CHECK(east.size() == 5 && east[1].x == 8.0f && south.size() == 3 && south[1].z == 16.0f);
	KT1_CHECK(Layout({0, 0}, {32, 0}, true, narrow).size() == 5);   // a filled rectangle keeps each axis's own side
	KT1_CHECK(Layout({5, 7}, {5, 7}, false, cell).size() == 1);     // the pointer still in the press cell
}

KT1_CASE("HUD-PLACE-SLANT-WALL", "BP1c: walls dragged 6 right and 4 down give 7 on the slant, snapped 0 1 1 2 3 3 4 down") {
	const Size wall{8, 8};
	const auto line = Layout({4, 4}, {52, 36}, false, wall);
	KT1_CHECK(line.size() == 7);
	const int down[] = {0, 1, 1, 2, 3, 3, 4};
	for (size_t i = 0; i < line.size() && i < 7; ++i) {
		KT1_CHECK(line[i].x == 4.0f + 8.0f * static_cast<float>(i));
		KT1_CHECK_EQ(static_cast<int>(std::floor(line[i].z / 8.0f)), down[i]);
	}
	const auto up = Layout({4, 4}, {4, -28}, false, wall);              // along z, no slant
	KT1_CHECK(up.size() == 5 && up[4].x == 4.0f && up[4].z == -28.0f);
	KT1_CHECK(Layout({4, 4}, {4, 4}, false, wall).size() == 1);
	const auto oblong = Layout({0, 0}, {0, 100}, false, {80, 48});      // the side along the drag is the step
	KT1_CHECK(oblong.size() == 3 && oblong[1].z == 48.0f);
}

KT1_CASE("HUD-PLACE-YARDS", "bug 30: naval factories (site 12 by 15 map units) dragged in a row or a column touch, and the site turns with the yard") {
	Def d;
	d.params["place_x"] = "96";
	d.params["place_z"] = "120";
	d.params["place_shift_x"] = "-24";
	d.params["place_shift_z"] = "12";
	const auto row = Layout({0, 0}, {200, 8}, false, Pitch(d, 4, 10, 0, 0.0f)), column = Layout({0, 0}, {0, 250}, false, Pitch(d, 4, 10, 0, 0.0f));
	KT1_CHECK(row.size() == 3 && row[1].x == 96.0f && row[2].x == 192.0f);
	KT1_CHECK(column.size() == 3 && column[1].z == 120.0f && column[2].z == 240.0f);
	KT1_CHECK(Layout({0, 0}, {250, 0}, false, Pitch(d, 4, 10, 1, 0.0f)).size() == 3);   // turned a quarter: 120 along x
	const auto south = SiteCentre(d, 100, 100, 0), east = SiteCentre(d, 100, 100, 1), north = SiteCentre(d, 100, 100, 2);
	KT1_CHECK(south.x == 76 && south.z == 112 && east.x == 112 && east.z == 124 && north.x == 124 && north.z == 88);
	KT1_CHECK(SiteCentre(Def{}, 5, 7, 1).x == 5 && SiteCentre(Def{}, 5, 7, 1).z == 7);
}

KT1_CASE("HUD-PLACE-TEMPLATE-COPIES", "BP1d: a dragged template is repeated whole, by its own size along the longer axis, and the rest stays empty") {
	// 13 by 7 map units with the skirts: 6 by 6, 2 by 2 and 1 by 1, as BP1D-TEMPLATE-DRAG saves them
	const std::vector<Spot> parts{{{0, 0}, {48, 48}}, {{48, 8}, {16, 16}}, {{-44, 28}, {8, 8}}};
	const auto box = Bounds(parts);
	KT1_CHECK(box.w == 104.0f && box.h == 56.0f);
	const auto east = TemplateCopies({100, 40}, {420, 40}, box);        // 320 of 104: three steps and a rest of 8
	KT1_CHECK(east.size() == 4 && east[1].x == 204.0f && east[3].x == 412.0f && east[3].z == 40.0f);
	KT1_CHECK(TemplateCopies({0, 0}, {96, 0}, box).size() == 1 && TemplateCopies({0, 0}, {104, 0}, box).size() == 2);
	KT1_CHECK(TemplateCopies({0, 0}, {-104, 0}, box).back().x == -104.0f);
	const auto south = TemplateCopies({0, 0}, {0, 200}, box);           // the other side is the step
	KT1_CHECK(south.size() == 4 && south[3].z == 168.0f);
	const auto slant = TemplateCopies({0, 0}, {208, 128}, box);         // the other axis in proportion
	KT1_CHECK(slant.size() == 3 && slant[1].x == 104.0f && slant[1].z == 64.0f && slant[2].z == 128.0f);
	for (const float s: {1.0f, -1.0f}) {                                 // exactly 45 degrees: the Z side, 56, on both axes
		const auto even = TemplateCopies({0, 0}, {112, 112 * s}, box);
		KT1_CHECK(even.size() == 3 && even[1].x == 56.0f && even[1].z == 56.0f * s && even[2].x == 112.0f);
	}
	KT1_CHECK(TemplateCopies({5, 7}, {5, 7}, box).size() == 1);         // a click
	KT1_CHECK(TemplateCopies({5, 7}, {500, 7}, Bounds({})).size() == 1);
	std::vector<Spot> turned;
	for (const auto& t: parts) turned.push_back({TurnOffset(t.at, 1), Turn(t.size, 1)});
	KT1_CHECK(Bounds(turned).w == box.h && Bounds(turned).h == box.w);  // turned with the template
}

KT1_CASE("HUD-PLACE-TEMPLATE-ORDERS", "BP1d: copy by copy in the template's own order, and only the first order clears the queue") {
	struct Site { int def, facing; float x, z; Verdict verdict; };
	std::vector<Site> sites;
	for (const auto& at: TemplateCopies({0, 0}, {128, 0}, {128, 64}))
		for (const int def: {7, 3}) sites.push_back({def, 0, at.x + static_cast<float>(def), at.z, {}});
	std::vector<std::array<int, 3>> orders;   // the kind, its x, added to the queue
	const auto can = [](int, int) { return true; };
	const auto give = [&](const std::vector<int>&, const Site& s, bool shift) { orders.push_back({s.def, static_cast<int>(s.x), shift}); };
	KT1_CHECK(IssueSites(sites, {1}, false, can, give));
	const std::vector<std::array<int, 3>> want{{7, 7, 0}, {3, 3, 1}, {7, 135, 1}, {3, 131, 1}};
	KT1_CHECK(orders == want);
	orders.clear();
	KT1_CHECK(IssueSites(sites, {1}, true, can, give) && orders.size() == 4 && orders[0][2] == 1);
}

KT1_CASE("HUD-PLACE-SENSORS", "17-023, BP1c: kinds without the original's DRAGBUILD mark place one site for row and rectangle gestures") {
	Def d;
	d.radar = d.sonar = 100;
	d.params["eco_code"] = "T2-FACTORY-X";
	KT1_CHECK(RowAllowed(d));
	for (const auto* code: {"T1-RADAR-A", "T2-SONAR-Y", "T1-HYDRO-X", "T3-OMNI-Z", "T2-COUNTER-A", "T3-OPTICS-Y"}) {
		d.params["eco_code"] = code;
		for (const bool rect: {false, true}) {
			const auto sites = Layout({80, 48}, {320, 160}, rect, {32, 32}, RowAllowed(d));
			KT1_CHECK(sites.size() == 1 && sites.front().x == 80 && sites.front().z == 48);
		}
	}
}

KT1_CASE("HUD-PLACE-DRAG-SKIP", "a dragged wall gives no order for a step that cannot be built and keeps the rest in order") {
	// a wall of six steps, 16 apart, drawn over a building that covers x 24 to 56
	const auto wall = Layout({0, 0}, {80, 0}, false, {16, 16});
	KT1_CHECK(wall.size() == 6);
	const auto over = [](const Point& p) { return p.x > 24 && p.x < 56; };
	auto sites = wall;
	DropRefused(sites, over);
	KT1_CHECK(sites.size() == 4);
	KT1_CHECK(sites[0].x == 0 && sites[1].x == 16 && sites[2].x == 64 && sites[3].x == 80);
	// the last step is refused: the order before it becomes the last one
	sites = wall;
	DropRefused(sites, [](const Point& p) { return p.x == 80; });
	KT1_CHECK(sites.size() == 5 && sites.back().x == 64);
	// nothing can be built, for the wall or for one site: no order at all
	DropRefused(sites, [](const Point&) { return true; });
	KT1_CHECK(sites.empty());
	std::vector<Point> one{{40, 0}};
	DropRefused(one, over);
	KT1_CHECK(one.empty());
}

KT1_CASE("HUD-PLACE-RESERVE", "a blocked part never blocks the next valid part of a stamp") {
	using namespace KT1::Core::Placement;
	Reservations kept;
	const auto add = [&](float x) {
		return kept.Keep(Around(x, 0, {8, 8}), Around(x, 0, {12, 12}));
	};
	KT1_CHECK(add(0));
	KT1_CHECK(!add(12));
	KT1_CHECK(!add(20));   // PARITY: skirts may not overlap (SiteClash): by 4 here, though the blocking only touches
	KT1_CHECK(add(24));    // flush with the part at 0; the refused parts at 12 and 20 would have blocked it
	KT1_CHECK(!add(24));
}

KT1_CASE("HUD-PLACE-RESERVE-GRID", "the grid of kept sites gives the answers of a comparison with every one of them: sizes from a wall to one over many cells, on both sides of 0") {
	using namespace KT1::Core::Placement;
	struct Pair { Rect block, place; };
	constexpr float HALVES[] = {4, 8, 24, 40, 200};
	uint32_t seed = 1;
	const auto draw = [&](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
	Reservations grid;
	SiteGrid others;
	std::vector<Pair> all, any;
	size_t refused = 0;
	for (int i = 0; i < 6000; ++i) {
		const float half = HALVES[draw(100) == 0 ? 4 : draw(4)], skirt = half + 8 * static_cast<float>(draw(3));
		const float x = 8 * static_cast<float>(draw(800)) - 3200, z = 8 * static_cast<float>(draw(800)) - 3200;   // edges on the cells' own, too
		// now and then a place smaller than the footprint
		const Pair site{Around(x, z, {half, half}), draw(10) == 0 ? Around(x, z, {4, 4}) : Around(x, z, {skirt, half})};
		const bool free = std::none_of(all.begin(), all.end(), [&](const Pair& o) { return SiteClash(site.block, site.place, o.block, o.place); });
		KT1_CHECK_EQ(others.Clash(site.block, site.place), std::any_of(any.begin(), any.end(), [&](const Pair& o) { return SiteClash(site.block, site.place, o.block, o.place); }));
		if (i % 20 == 0) { others.Add(site.block, site.place); any.push_back(site); }   // a queue's sites may overlap each other
		if (free) all.push_back(site); else ++refused;
		KT1_CHECK_EQ(grid.Keep(site.block, site.place), free);
	}
	KT1_CHECK(all.size() > 500 && refused > 500);
}

KT1_CASE("HUD-PLACE-RANGE", "stationary builders cannot reach a remote site while a mobile builder can approach") {
	Verdict anchored, mixed;
	const Builder station{0, 0, 20, false}, mobile{0, 0, 20, true};
	CheckReach(anchored, {64, 0}, {32, 32}, {station});
	CheckReach(mixed, {64, 0}, {32, 32}, {station, mobile});
	KT1_CHECK(anchored.reason == "out of build range");
	KT1_CHECK(mixed.reason.empty() && mixed.note == "builder must move");
	KT1_CHECK(NearbySkirt({0, 0}, {32, 32}, {32, 0}, {16, 16}));
	KT1_CHECK(!NearbySkirt({0, 0}, {32, 32}, {33, 0}, {16, 16}));
}

KT1_CASE("HUD-PLACE-TEMPLATE-RANGE", "BP1d: a template has no range test, a row out of an immobile builder's range is skipped") {
	const std::vector<Builder> station{{0, 0, 20, false}};
	Verdict row, stamp, blocked{"blocked", {}};
	CheckReach(row, {64, 0}, {32, 32}, station, Laid::BY_KIND);
	CheckReach(stamp, {64, 0}, {32, 32}, station, Laid::AS_TEMPLATE);
	CheckReach(blocked, {64, 0}, {32, 32}, station, Laid::AS_TEMPLATE);
	KT1_CHECK(row.reason == "out of build range");
	KT1_CHECK(stamp.reason.empty() && stamp.note.empty());
	KT1_CHECK(blocked.reason == "blocked");   // a spot that cannot be built is still skipped (8713-8717)
	struct Site { int def, facing; float x, z; Verdict verdict; };
	int given = 0;
	KT1_CHECK(IssueSites(std::vector<Site>{{7, 0, 64, 0, row}, {7, 0, 96, 0, stamp}, {7, 0, 128, 0, blocked}}, {1}, false,
		[](int, int) { return true; }, [&](const std::vector<int>&, const Site& s, bool) { given += static_cast<int>(s.x); }));
	KT1_CHECK_EQ(given, 96);
}

KT1_CASE("HUD-PLACE-JUDGE", "one reason, the first that applies; notes are no refusals") {
	Found f;
	f.unit = f.prop = true;
	KT1_CHECK(Judge(f).reason.empty() && Judge(f).note == "unit in the way");
	f.unit = false;
	KT1_CHECK(Judge(f).note == "cleared on start");
	f.blocked = true;
	KT1_CHECK(Judge(f).reason.empty());
	f.prop = false;
	KT1_CHECK(Judge(f).reason == "too steep");
	f.wet = true;
	KT1_CHECK(Judge(f).reason == "wrong terrain");
	f.structure = f.foe = true;
	KT1_CHECK(Judge(f).reason == "overlaps structure");
	f.structure = f.blocked = false;
	KT1_CHECK(Judge(f).reason == "blocked by unit");
	f.foe = false;
	f.needsPoint = true;
	f.deposit = false;
	KT1_CHECK(Judge(f).reason == "no deposit");
	f.needsPoint = false;
	f.onDeposit = true;
	KT1_CHECK(Judge(f).reason == "on a deposit");
	f.structure = true;
	f.ground = "too steep";                    // the placement rule's answer comes before a structure in the way (BLD-004 R6)
	KT1_CHECK(Judge(f).reason == "too steep");
	f.outside = true;
	KT1_CHECK(Judge(f).reason == "outside map");
	f.listed = false;
	KT1_CHECK(Judge(f).reason == "not in build list");
}

KT1_CASE("HUD-PLACE-REACH", "the footprint within the build distance; nobody has nothing to say") {
	KT1_CHECK(InReach({0, 0}, {32, 32}, {}));
	KT1_CHECK(InReach({0, 0}, {32, 32}, {{116, 0, 100}}));
	KT1_CHECK(!InReach({0, 0}, {32, 32}, {{117, 0, 100}}));
	Def d;
	d.params["place_x"] = "64";
	d.params["place_z"] = "32";
	KT1_CHECK(InReach({0, 0}, Place(d, 4, 4, 0), {{132, 0, 100}}));
	KT1_CHECK(!InReach({0, 0}, Place(d, 4, 4, 1), {{132, 0, 100}}));
}

KT1_CASE("HUD-PLACE-ORDERS", "rings and stamps skip blocked or duplicate sites and start each builder's own queue") {
	struct Site { int def; float x; Verdict verdict = {}; float z = 0; int facing = 0; };
	const std::vector<Site> sites = {{1, 0, {"already queued", {}}}, {1, 16}, {1, 16}, {2, 32}, {1, 48, {{}, "cleared on start"}}};
	const auto can = [](int u, int def) { return u == def || u == 3; };
	std::vector<std::array<int, 3>> orders;
	const auto send = [&](const std::vector<int>& units, const Site& s, bool shift) {
		for (const int u: units) orders.push_back({u, static_cast<int>(s.x), shift ? 1 : 0});
	};
	KT1_CHECK(IssueSites(sites, {1, 2, 3, 4}, false, can, send));
	const std::vector<std::array<int, 3>> expected = {{1, 16, 0}, {3, 16, 0}, {2, 32, 0}, {3, 32, 1}, {1, 48, 1}, {3, 48, 1}};
	KT1_CHECK(orders == expected);
	orders.clear();
	KT1_CHECK(!IssueSites(std::vector<Site>{sites.front()}, {1}, false, can, send));
	KT1_CHECK(!IssueSites(sites, {4}, false, can, send) && orders.empty());
	KT1_CHECK(IssueSites(sites, {1}, true, can, send) && orders.size() == 2 && orders[0][2] == 1 && orders[1][2] == 1);
}

KT1_CASE("HUD-PLACE-TIMES", "the walk through the earlier sites plus their work") {
	const auto t = StartTimes(0, 0, 10, 5, {{100, 0, 50}, {100, 100, 5}});
	KT1_CHECK(t.size() == 2 && t[0] == 10.0f && t[1] == 30.0f);
	KT1_CHECK(StartLabel(0.4f) == "now" && StartLabel(12.2f) == "0:12" && StartLabel(65.0f) == "1:05");
	KT1_CHECK(Path(0, 0, {32, 16}).size() == 12);
}
