/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudPlacement/Place.h"

using namespace KT1::Core::HudPlacement;
using KT1::Core::HudKit::Def;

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

KT1_CASE("HUD-PLACE-ROW", "a site every step from half a step on; a row along the longer axis, a box, at most 60") {
	KT1_CHECK(SiteCount(0.0f, 48.0f) == 1 && SiteCount(23.0f, 48.0f) == 1 && SiteCount(24.0f, 48.0f) == 2 && SiteCount(-96.0f, 48.0f) == 3);
	const Size p{48.0f, 48.0f};
	const auto row = Layout({100, 100}, {98, 98}, {0, 60}, false, p);
	KT1_CHECK(row.size() == 3 && row[1].x == 52.0f && row[1].z == 100.0f && row[2].x == 4.0f);
	const auto box = Layout({0, 0}, {0, 0}, {48, 96}, true, p);
	KT1_CHECK(box.size() == 6 && box[1].x == 48.0f && box[2].x == 0.0f && box[2].z == 48.0f);
	KT1_CHECK(Layout({0, 0}, {0, 0}, {4800, 4800}, true, p).size() == MAX_SITES);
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
	f.outside = true;
	KT1_CHECK(Judge(f).reason == "outside map");
	f.listed = false;
	KT1_CHECK(Judge(f).reason == "not in build list");
}

KT1_CASE("HUD-PLACE-REACH", "the footprint within the build distance; nobody has nothing to say") {
	KT1_CHECK(InReach({0, 0}, {32, 32}, {}));
	KT1_CHECK(InReach({0, 0}, {32, 32}, {{116, 0, 100}}));
	KT1_CHECK(!InReach({0, 0}, {32, 32}, {{117, 0, 100}}));
}

KT1_CASE("HUD-PLACE-TIMES", "the walk through the earlier sites plus their work") {
	const auto t = StartTimes(0, 0, 10, 5, {{100, 0, 50}, {100, 100, 5}});
	KT1_CHECK(t.size() == 2 && t[0] == 10.0f && t[1] == 30.0f);
	KT1_CHECK(StartLabel(0.4f) == "now" && StartLabel(12.2f) == "0:12" && StartLabel(65.0f) == "1:05");
	KT1_CHECK(Path(0, 0, {32, 16}).size() == 12);
}
