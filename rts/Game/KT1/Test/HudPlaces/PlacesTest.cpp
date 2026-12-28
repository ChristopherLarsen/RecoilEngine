/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// STARTS and DROPS are the approved mock-up's own numbers: starts() and settle() of docs/ui/concepts/src/bulkhead.js (game
// repository), run for these screens. STARTS: 1280x720, 1920x1080, 2560x1440, 3440x1440 and 5120x1440 at the automatic size, 100,
// 125 and 150 %, playing and watching, the new and the classic resources.

#include "../KT1Test.h"

#include "Game/KT1/Core/Front/Profile.h"
#include "Game/KT1/Core/HudPanels/MapWindow.h"
#include "Game/KT1/Core/HudPlaces/MapFace.h"
#include "Game/KT1/Core/HudPlaces/Places.h"

using namespace KT1::Core::HudPlaces;

namespace {

struct Screen { float w, h; bool replay, classic; const char* boxes; };
const Screen STARTS[] = {
	{1280, 720, false, false, "clk:566,0,148,38 eco:0,0,332,104 bars:232,112,44,464 score:1036,0,244,34 map:0,400,216,216 chat:8,326,70,28 unit:78,616,250,104 ord:328,616,368,104 ping:0,358,184,42 right:696,616,502,104 groups:1051,44,221,114"},
	{1280, 720, false, true, "clk:566,0,148,38 eco:0,0,448,134 score:1036,0,244,34 map:0,400,216,216 chat:8,326,70,28 unit:78,616,250,104 ord:328,616,368,104 ping:0,358,184,42 right:696,616,502,104 groups:1051,44,221,114"},
	{1280, 720, true, false, "res:260,0,760,84 score:1036,0,244,34 map:0,400,216,216 chat:8,326,70,28 unit:10,616,250,104 tape:260,664,868,56"},
	{1280, 720, true, true, "res:260,0,760,84 score:1036,0,244,34 map:0,400,216,216 chat:8,326,70,28 unit:10,616,250,104 tape:260,664,868,56"},
	{1536, 864, false, false, "clk:694,0,148,38 eco:0,0,332,104 bars:4,112,44,416 score:1228,0,308,34 map:0,648,216,216 chat:8,574,70,28 unit:222,760,250,104 ord:472,760,368,104 ping:0,606,184,42 right:840,760,502,104 groups:1358,700,176,156"},
	{1536, 864, false, true, "clk:694,0,148,38 eco:0,0,448,134 score:1228,0,308,34 map:0,648,216,216 chat:8,574,70,28 unit:222,760,250,104 ord:472,760,368,104 ping:0,606,184,42 right:840,760,502,104 groups:1358,700,176,156"},
	{1536, 864, true, false, "res:388,0,760,84 score:1228,0,308,34 map:0,648,216,216 chat:8,574,70,28 unit:232,760,250,104 tape:482,808,868,56"},
	{1536, 864, true, true, "res:388,0,760,84 score:1228,0,308,34 map:0,648,216,216 chat:8,574,70,28 unit:232,760,250,104 tape:482,808,868,56"},
	{1720, 720, false, false, "clk:786,0,148,38 eco:0,0,332,104 bars:232,112,44,464 score:1412,0,308,34 map:0,504,216,216 chat:8,430,70,28 unit:300,616,250,104 ord:550,616,368,104 ping:0,462,184,42 right:918,616,502,104 groups:1436,598,221,114"},
	{1720, 720, false, true, "clk:786,0,148,38 eco:0,0,448,134 score:1412,0,308,34 map:0,504,216,216 chat:8,430,70,28 unit:300,616,250,104 ord:550,616,368,104 ping:0,462,184,42 right:918,616,502,104 groups:1436,598,221,114"},
	{1720, 720, true, false, "res:480,0,760,84 score:1412,0,308,34 map:0,504,216,216 chat:8,430,70,28 unit:232,616,250,104 tape:482,664,868,56"},
	{1720, 720, true, true, "res:480,0,760,84 score:1412,0,308,34 map:0,504,216,216 chat:8,430,70,28 unit:232,616,250,104 tape:482,664,868,56"},
	{1920, 1080, false, false, "clk:886,0,148,38 eco:0,0,332,104 bars:4,112,44,464 score:1612,0,308,34 map:0,864,216,216 chat:8,790,70,28 unit:400,976,250,104 ord:650,976,368,104 ping:0,822,184,42 right:1018,976,502,104 groups:1536,958,221,114"},
	{1920, 1080, false, true, "clk:886,0,148,38 eco:0,0,448,134 score:1612,0,308,34 map:0,864,216,216 chat:8,790,70,28 unit:400,976,250,104 ord:650,976,368,104 ping:0,822,184,42 right:1018,976,502,104 groups:1536,958,221,114"},
	{1920, 1080, true, false, "res:580,0,760,84 score:1612,0,308,34 map:0,864,216,216 chat:8,790,70,28 unit:276,976,250,104 tape:526,1024,868,56"},
	{1920, 1080, true, true, "res:580,0,760,84 score:1612,0,308,34 map:0,864,216,216 chat:8,790,70,28 unit:276,976,250,104 tape:526,1024,868,56"},
	{2064, 864, false, false, "clk:958,0,148,38 eco:32,32,332,104 bars:36,144,44,352 score:1724,32,308,34 map:32,616,216,216 chat:32,542,70,28 unit:472,760,250,104 ord:722,760,368,104 ping:32,574,184,42 right:1090,760,502,104 groups:1608,742,221,114"},
	{2064, 864, false, true, "clk:958,0,148,38 eco:32,32,448,134 score:1724,32,308,34 map:32,616,216,216 chat:32,542,70,28 unit:472,760,250,104 ord:722,760,368,104 ping:32,574,184,42 right:1090,760,502,104 groups:1608,742,221,114"},
	{2064, 864, true, false, "res:652,0,760,84 score:1724,32,308,34 map:32,616,216,216 chat:32,542,70,28 unit:348,760,250,104 tape:598,808,868,56"},
	{2064, 864, true, true, "res:652,0,760,84 score:1724,32,308,34 map:32,616,216,216 chat:32,542,70,28 unit:348,760,250,104 tape:598,808,868,56"},
	{2560, 720, false, false, "clk:1206,0,148,38 eco:32,32,332,104 bars:264,144,44,460 score:2220,32,308,34 map:32,472,216,216 chat:32,398,70,28 unit:720,616,250,104 ord:970,616,368,104 ping:32,430,184,42 right:1338,616,502,104 groups:1856,598,221,114"},
	{2560, 720, false, true, "clk:1206,0,148,38 eco:32,32,448,134 score:2220,32,308,34 map:32,472,216,216 chat:32,398,70,28 unit:720,616,250,104 ord:970,616,368,104 ping:32,430,184,42 right:1338,616,502,104 groups:1856,598,221,114"},
	{2560, 720, true, false, "res:900,0,760,84 score:2220,32,308,34 map:32,472,216,216 chat:32,398,70,28 unit:596,616,250,104 tape:846,664,868,56"},
	{2560, 720, true, true, "res:900,0,760,84 score:2220,32,308,34 map:32,472,216,216 chat:32,398,70,28 unit:596,616,250,104 tape:846,664,868,56"},
	{2580, 1080, false, false, "clk:1216,0,148,38 eco:32,32,332,104 bars:36,144,44,464 score:2240,32,308,34 map:32,832,216,216 chat:32,758,70,28 unit:730,976,250,104 ord:980,976,368,104 ping:32,790,184,42 right:1348,976,502,104 groups:1866,958,221,114"},
	{2580, 1080, false, true, "clk:1216,0,148,38 eco:32,32,448,134 score:2240,32,308,34 map:32,832,216,216 chat:32,758,70,28 unit:730,976,250,104 ord:980,976,368,104 ping:32,790,184,42 right:1348,976,502,104 groups:1866,958,221,114"},
	{2580, 1080, true, false, "res:910,0,760,84 score:2240,32,308,34 map:32,832,216,216 chat:32,758,70,28 unit:606,976,250,104 tape:856,1024,868,56"},
	{2580, 1080, true, true, "res:910,0,760,84 score:2240,32,308,34 map:32,832,216,216 chat:32,758,70,28 unit:606,976,250,104 tape:856,1024,868,56"},
	{3072, 864, false, false, "clk:1462,0,148,38 eco:32,32,332,104 bars:36,144,44,352 score:2732,32,308,34 map:32,616,216,216 chat:32,542,70,28 unit:976,760,250,104 ord:1226,760,368,104 ping:32,574,184,42 right:1594,760,502,104 groups:2112,742,221,114"},
	{3072, 864, false, true, "clk:1462,0,148,38 eco:32,32,448,134 score:2732,32,308,34 map:32,616,216,216 chat:32,542,70,28 unit:976,760,250,104 ord:1226,760,368,104 ping:32,574,184,42 right:1594,760,502,104 groups:2112,742,221,114"},
	{3072, 864, true, false, "res:1156,0,760,84 score:2732,32,308,34 map:32,616,216,216 chat:32,542,70,28 unit:852,760,250,104 tape:1102,808,868,56"},
	{3072, 864, true, true, "res:1156,0,760,84 score:2732,32,308,34 map:32,616,216,216 chat:32,542,70,28 unit:852,760,250,104 tape:1102,808,868,56"},
	{3840, 1080, false, false, "clk:1846,0,148,38 eco:32,32,332,104 bars:36,144,44,464 score:3500,32,308,34 map:32,832,216,216 chat:32,758,70,28 unit:1360,976,250,104 ord:1610,976,368,104 ping:32,790,184,42 right:1978,976,502,104 groups:2496,958,221,114"},
	{3840, 1080, false, true, "clk:1846,0,148,38 eco:32,32,448,134 score:3500,32,308,34 map:32,832,216,216 chat:32,758,70,28 unit:1360,976,250,104 ord:1610,976,368,104 ping:32,790,184,42 right:1978,976,502,104 groups:2496,958,221,114"},
	{3840, 1080, true, false, "res:1540,0,760,84 score:3500,32,308,34 map:32,832,216,216 chat:32,758,70,28 unit:1236,976,250,104 tape:1486,1024,868,56"},
	{3840, 1080, true, true, "res:1540,0,760,84 score:3500,32,308,34 map:32,832,216,216 chat:32,758,70,28 unit:1236,976,250,104 tape:1486,1024,868,56"},
};

struct Drops { float w, h; bool replay; const char* steps; };   // panel:dropped at>where it lands, one after the other
const Drops DROPS[] = {
	{1536, 864, false, "unit:459,468>472,470 groups:1032,457>1032,450 right:1405,64>1034,64"},
	{1536, 864, false, "groups:321,167>332,167 groups:90,331>78,331 clk:110,582>110,568"},
	{1536, 864, false, "groups:1243,640>1243,604 clk:949,428>949,428 bars:1370,59>1375,50"},
	{1536, 864, false, "ping:224,23>224,104 ord:1134,745>1134,596 ping:1283,641>1283,554"},
	{1536, 864, false, "clk:520,129>520,129 ord:588,258>588,258 ping:480,755>484,760"},
	{1536, 864, false, "unit:308,399>308,399 unit:637,257>637,257 right:922,305>922,305"},
	{1536, 864, true, "unit:901,345>898,345 chat:364,74>364,84 chat:806,392>806,392"},
	{1536, 864, true, "score:694,68>694,84 unit:310,104>310,104 tape:927,533>668,546"},
	{1536, 864, true, "tape:381,415>388,415 map:970,587,220>970,574,220 score:948,0>948,84"},
	{1536, 864, true, "score:1193,662>1193,662 map:563,440,226>563,440,226 score:1295,244>1228,244"},
	{1536, 864, true, "chat:90,756>216,732 unit:688,150>688,150 unit:442,191>442,191"},
	{1536, 864, true, "map:1190,314,160>1178,314,160 map:166,855,232>166,516,232 chat:910,776>910,780"},
	{1920, 1080, false, "ord:1870,277>1552,277 bars:951,425>951,425 ping:972,1019>972,934"},
	{1920, 1080, false, "ping:967,988>967,934 map:1121,959,280>1151,684,280 score:1428,970>1443,924"},
	{1920, 1080, false, "right:346,265>346,265 score:94,147>92,147 ord:1565,254>1552,265"},
	{1920, 1080, false, "unit:548,200>548,200 unit:1234,990>1234,872 groups:470,735>470,735"},
	{1920, 1080, false, "eco:1580,361>1588,361 score:1331,119>1331,112 right:681,297>681,297"},
	{1920, 1080, false, "unit:908,600>908,600 groups:863,1061>863,862 clk:1122,702>1122,704"},
	{1920, 1080, true, "res:1167,828>1160,818 chat:98,967>216,948 map:832,891,356>792,656,356"},
	{1920, 1080, true, "res:1726,350>1160,350 res:420,68>420,68 unit:1470,624>1470,624"},
	{1920, 1080, true, "res:780,880>780,892 map:351,237,201>351,237,201 chat:1116,336>1116,336"},
	{1920, 1080, true, "chat:237,922>237,922 res:1901,151>1160,151 score:172,745>172,745"},
	{1920, 1080, true, "map:1302,34,175>1340,34,175 res:230,532>230,532 res:1894,338>1160,338"},
	{1920, 1080, true, "res:408,349>408,349 map:985,1058,344>985,668,344 chat:302,305>302,305"},
	{1280, 720, false, "ping:961,358>961,358 clk:929,535>929,538 clk:144,229>84,229"},
	{1280, 720, false, "bars:333,458>333,152 unit:1094,389>1030,400 right:649,94>649,158"},
	{1280, 720, false, "ord:656,381>668,381 ping:1263,446>1096,443 ord:1126,235>912,222"},
	{1280, 720, false, "groups:638,631>638,502 groups:1196,623>1059,502 unit:47,507>47,616"},
	{1280, 720, false, "clk:773,25>773,34 groups:15,611>276,502 right:56,315>276,315"},
	{1280, 720, false, "eco:660,36>660,38 score:269,304>276,292 ping:996,666>996,574"},
	{1280, 720, true, "map:1050,390,293>975,359,293 res:734,379>520,275 res:345,7>345,34"},
	{1280, 720, true, "score:405,219>405,219 chat:1261,382>1210,372 chat:1162,670>1162,664"},
	{1280, 720, true, "tape:716,534>412,534 res:194,340>216,340 tape:832,14>412,34"},
	{1280, 720, true, "score:961,565>961,565 unit:1012,294>1020,296 res:278,482>278,481"},
	{1280, 720, true, "unit:572,444>572,444 score:373,9>373,84 tape:1201,70>412,118"},
	{1280, 720, true, "map:426,554,389>426,263,389 res:265,79>260,79 unit:405,366>176,366"},
	{2580, 1080, false, "groups:638,736>638,736 groups:2489,699>2359,699 ord:1501,902>1501,872"},
	{2580, 1080, false, "ord:1412,856>1412,854 chat:275,303>275,303 groups:2224,1077>2224,966"},
	{2580, 1080, false, "ord:382,716>382,728 bars:2565,685>2536,616 bars:2450,558>2450,558"},
	{2580, 1080, false, "eco:1944,43>1944,66 clk:928,743>928,748 ping:324,625>324,625"},
	{2580, 1080, false, "unit:1415,170>1415,170 chat:960,166>960,170 ord:765,154>765,198"},
	{2580, 1080, false, "eco:2176,551>2176,551 right:2259,1018>2078,854 bars:2475,206>2508,206"},
	{2580, 1080, true, "map:778,640,185>778,640,185 res:1143,182>1143,182 tape:1697,737>1697,730"},
	{2580, 1080, true, "res:1550,495>1550,495 score:336,691>336,691 res:1564,925>1564,925"},
	{2580, 1080, true, "chat:1452,140>1452,140 score:266,115>266,106 res:83,611>96,611"},
	{2580, 1080, true, "res:1176,39>1176,32 tape:395,361>395,361 res:2569,815>1820,815"},
	{2580, 1080, true, "res:1140,901>1140,892 score:515,999>515,942 tape:1239,819>1239,832"},
	{2580, 1080, true, "chat:2145,721>2145,721 unit:925,855>925,855 res:942,1060>942,771"},
	{3072, 864, false, "groups:886,141>886,144 score:1738,603>1738,616 map:2064,773,317>2096,535,317"},
	{3072, 864, false, "right:2078,407>2078,407 eco:2779,347>2740,347 score:392,243>392,243"},
	{3072, 864, false, "ping:2773,512>2773,500 ord:2405,226>2405,226 right:1683,354>1683,354"},
	{3072, 864, false, "clk:759,439>759,439 map:2081,817,238>2081,492,238 clk:1215,8>1226,0"},
	{3072, 864, false, "score:185,127>185,136 ping:495,136>493,136 unit:507,542>507,542"},
	{3072, 864, false, "groups:2817,633>2819,646 map:1891,599,331>1891,417,331 ord:2232,22>2234,32"},
	{3072, 864, true, "res:84,334>92,334 score:2915,248>2764,248 tape:2742,319>2204,319"},
	{3072, 864, true, "chat:583,279>583,279 tape:2223,480>2204,480 chat:1593,334>1593,334"},
	{3072, 864, true, "score:1077,858>1102,774 res:1254,660>1254,660 res:2850,633>2312,633"},
	{3072, 864, true, "unit:1239,62>1239,84 chat:1377,108>1377,188 map:460,228,377>460,216,377"},
	{3072, 864, true, "tape:915,140>915,140 score:211,616>211,582 chat:2068,289>2068,289"},
	{3072, 864, true, "chat:108,418>108,418 chat:1077,5>1086,4 unit:1240,131>1240,131"},
};

std::string Shown(const std::vector<float>& numbers) {
	std::string out;
	for (const float n: numbers) {
		char text[32];
		std::snprintf(text, sizeof(text), "%g", n);
		if (!out.empty()) out += ',';
		out += text;
	}
	return out;
}
std::string Boxes(const Layout& layout) {
	std::string out;
	layout.Each([&](Id id) {
		const Box b = layout.BoxOf(id);
		if (!out.empty()) out += ' ';
		out += std::string(NAMES[At(id)]) + ':' + Shown({b.x, b.y, b.w, b.h});
	});
	return out;
}
bool Clear(const Layout& layout) {       // every panel on the screen, none on another
	bool good = true;
	layout.Each([&](Id id) {
		const Box b = layout.BoxOf(id);
		if (b.x < 0 || b.y < 0 || b.x + b.w > layout.Width() || b.y + b.h > layout.Height()) good = false;
		for (const Box& o: layout.Others(id)) if (Meet(o, b)) good = false;
	});
	return good;
}

} // namespace

KT1_CASE("HUDPLACES-START", "the start places are the mock-up's on every screen and size, and no two panels overlap") {
	for (const Screen& s: STARTS) {
		const Layout layout(s.w, s.h, s.replay, s.classic);
		KT1_CHECK_EQ(Boxes(layout), std::string(s.boxes));
		KT1_CHECK(Clear(layout));
	}
}

KT1_CASE("HUDPLACES-GROUPS-EDGE", "groups fit beside the deck from 1526dp, even while its left edge is clamped") {
	for (const bool classic: {false, true}) {
		for (int width = 1525; width <= 1536; ++width) {
			const Layout layout(static_cast<float>(width), 864, false, classic);
			const Box groups = layout.BoxOf(Id::Groups), deck = layout.BoxOf(Id::Right);
			KT1_CHECK(Clear(layout));
			if (width < 1526) {
				KT1_CHECK_EQ(groups.y, 44.0f);
			} else {
				KT1_CHECK_EQ(groups.w, 176.0f);
				KT1_CHECK(groups.x + groups.w == std::min(layout.Width(), 1534.0f));
				KT1_CHECK(groups.x >= deck.x + deck.w + 8);
			}
		}
	}
}

KT1_CASE("HUDPLACES-DROP", "a dropped panel lands where the mock-up puts it: snapped, on the screen and never on another panel") {
	for (const Drops& d: DROPS) {
		Layout layout(d.w, d.h, d.replay, false);
		std::string_view rest = d.steps;
		while (!rest.empty()) {
			const auto space = rest.find(' ');
			const std::string one(rest.substr(0, space));
			rest.remove_prefix(space == std::string_view::npos ? rest.size() : space + 1);
			const auto colon = one.find(':'), arrow = one.find('>');
			const Id id = *IdOf(std::string_view(one).substr(0, colon));
			Place at;
			std::sscanf(one.c_str() + colon + 1, "%f,%f,%f", &at.x, &at.y, &at.side);
			const auto to = layout.Settle(id, at);
			const std::string got = !to ? "none" : id == Id::Map ? Shown({to->x, to->y, to->side}) : Shown({to->x, to->y});
			KT1_CHECK_EQ(one.substr(0, arrow + 1) + got, one);
			if (to) layout.Drop(id, *to);
			KT1_CHECK(Clear(layout));
		}
	}
}

KT1_CASE("HUDPLACES-MAP-LIVE", "each drag or resize uses the current frame pixels, including fractional scales and an odd screen edge") {
	const Layout layout(1536, 864, false, false);
	const auto moved = [&](const Place& p) {
		return MapPixels(layout.Pixels(layout.BoxAt(Id::Map, p), 1.25f, 1920, 1080), 1.25f);
	};
	using Rect = std::array<int, 4>;
	for (const int dx: {0, 8, 16, 24, 32, 40, 48, 48, 320, 321, 0}) {
		const float x = dx / 1.25f;
		KT1_CHECK(moved({x, 200, 204}) == (Rect{dx + 7, 257, 256, 256}));
		KT1_CHECK(moved({200, x, 204}) == (Rect{257, dx + 7, 256, 256}));
	}
	KT1_CHECK(moved({0, 648, 204}) == (Rect{7, 817, 256, 256}));
	KT1_CHECK(moved({0, 432, 420}) == (Rect{7, 547, 526, 526}));
	const Layout odd(1919 / 2.0f, 1079 / 2.0f, false, false);
	const auto edge = odd.Pixels({744, 324, 216, 216}, 2, 1919, 1079);
	KT1_CHECK(MapPixels(edge, 2) == (Rect{1500, 660, 407, 407}));
}

KT1_CASE("HUDPLACES-MAP", "a larger map lifts the pings and the chat, stops at another panel, and leaves them when it is moved") {
	Layout layout(1920, 1080, false, false);
	const Place map = layout.PlaceOf(Id::Map), ping = layout.PlaceOf(Id::Ping), chat = layout.PlaceOf(Id::Chat);
	KT1_CHECK(layout.HandleAt() == (std::array<bool, 2>{true, true}));
	const Place larger = layout.Resize(map, 30, 0);
	KT1_CHECK(larger == (Place{map.x, map.y - 30, 234}));
	layout.Drop(Id::Map, larger);
	KT1_CHECK_EQ(layout.PlaceOf(Id::Ping).y, ping.y - 30);
	KT1_CHECK_EQ(layout.PlaceOf(Id::Chat).y, chat.y - 30);
	KT1_CHECK(!layout.Moved(Id::Ping) && Clear(layout));
	// it cannot grow into the levels above, nor over 420, nor under 160
	const Place most = layout.Resize(layout.PlaceOf(Id::Map), 900, 0);
	layout.Drop(Id::Map, most);
	KT1_CHECK(most.side > 234 && most.side <= 420 && Clear(layout));
	KT1_CHECK_EQ(layout.Resize(most, -900, 900).side, 160.0f);
	// away from its corner: the pings and the chat stay where they were
	const Place held = layout.PlaceOf(Id::Ping), said = layout.PlaceOf(Id::Chat);
	layout.Drop(Id::Map, *layout.Settle(Id::Map, {900, 400, most.side}));
	KT1_CHECK(layout.PlaceOf(Id::Ping) == held && layout.PlaceOf(Id::Chat) == said && Clear(layout));
}

KT1_CASE("HUDPLACES-HOME", "a double click puts one panel back, Reset all of them, and Undo brings them back") {
	Layout layout(1920, 1080, false, false);
	const Place start = layout.PlaceOf(Id::Clk);
	layout.Drop(Id::Clk, *layout.Settle(Id::Clk, {500, 500}));
	layout.Drop(Id::Score, *layout.Settle(Id::Score, {1200, 300}));
	KT1_CHECK(layout.Moved(Id::Clk) && layout.Moved(Id::Score));
	layout.Home(Id::Clk);
	KT1_CHECK(!layout.Moved(Id::Clk) && layout.PlaceOf(Id::Clk) == start);
	const std::string before = layout.Save();
	layout.Reset();
	KT1_CHECK(layout.Save().empty() && layout.CanUndo());
	layout.Undo();
	KT1_CHECK_EQ(layout.Save(), before);
	KT1_CHECK(!layout.CanUndo());
	// its start is taken: the nearest free place
	layout.Drop(Id::Clk, *layout.Settle(Id::Clk, {500, 500}));
	layout.Drop(Id::Score, *layout.Settle(Id::Score, {start.x, start.y}));
	layout.Home(Id::Clk);
	KT1_CHECK(layout.Moved(Id::Clk) && Clear(layout));
	// dragged back by hand it is not a moved panel any more
	layout.Drop(Id::Score, layout.Start(Id::Score));
	KT1_CHECK(!layout.Moved(Id::Score));
}

KT1_CASE("HUDPLACES-PROFILE-RELEASE", "automatic levels return when the clock leaves, explicit positions survive") {
	for (const Screen& screen: STARTS) {
		if (screen.replay || screen.classic) continue;
		Layout fresh(screen.w, screen.h, false, false), classic(screen.w, screen.h, false, true);
		const auto home = fresh.Start(Id::Bars);
		classic.Drop(Id::Clk, {home.x, 200});
		KT1_CHECK(Clear(classic));
		const auto saved = classic.Save();
		fresh.Load(saved);
		KT1_CHECK(Clear(fresh) && fresh.Moved(Id::Bars));
		const auto displaced = Boxes(fresh);
		fresh.Home(Id::Chat);  // no-op
		KT1_CHECK_EQ(Boxes(fresh), displaced);
		fresh.Reset();
		fresh.Undo();
		KT1_CHECK_EQ(Boxes(fresh), displaced);
		KT1_CHECK_EQ(fresh.Save(), saved);
		fresh.Drop(Id::Clk, fresh.Start(Id::Clk));
		KT1_CHECK_EQ(Boxes(fresh), std::string(screen.boxes));
		KT1_CHECK(fresh.Save().empty());
		fresh.Load(saved);
		fresh.Home(Id::Clk);
		fresh.Home(Id::Clk);
		KT1_CHECK_EQ(Boxes(fresh), std::string(screen.boxes));
		KT1_CHECK(fresh.Save().empty());
	}
	Layout placed(1280, 720, false, false);
	placed.Load("clk:232,200;bars:696,152");
	placed.Home(Id::Clk);
	KT1_CHECK(placed.PlaceOf(Id::Bars) == (Place{696,152}));
	KT1_CHECK_EQ(placed.Save(), std::string("bars:696,152"));
}

KT1_CASE("HUDPLACES-PROFILE-CLEARANCE", "the last obstacle must clear, and moving a map still pins its controls") {
	Layout layout(1280, 720, false, true);
	layout.Load("bars:696,152;map:0,184,420");
	const auto fitted = layout.PlaceOf(Id::Chat);
	// A 400 dp picture leaves Chat at y=130, still four dp inside the Classic card.
	layout.Drop(Id::Map, layout.Resize(layout.PlaceOf(Id::Map), -20, 20));
	KT1_CHECK(layout.PlaceOf(Id::Map).side == 400 && layout.Moved(Id::Chat) && Clear(layout));
	layout.Drop(Id::Map, layout.Resize(layout.PlaceOf(Id::Map), -4, 4));
	KT1_CHECK(layout.PlaceOf(Id::Chat) == (Place{8,134}) && !layout.Moved(Id::Chat) && Clear(layout));
	const auto before = Boxes(layout);
	layout.Reset();
	layout.Undo();
	KT1_CHECK_EQ(Boxes(layout), before);
	layout.Load(layout.Save());
	KT1_CHECK_EQ(Boxes(layout), before);
	layout.Load("bars:696,152;map:0,184,420;chat:500,220");
	layout.Home(Id::Map);
	KT1_CHECK(layout.PlaceOf(Id::Chat) == (Place{500,220}) && Clear(layout));
	KT1_CHECK_EQ(layout.Save(), std::string("bars:696,152;chat:500,220"));
	layout.Load("bars:696,152;map:0,184,420");
	const auto ping = layout.PlaceOf(Id::Ping);
	layout.Drop(Id::Map, {500,184,420});
	KT1_CHECK(layout.PlaceOf(Id::Chat) == fitted && layout.PlaceOf(Id::Ping) == ping && Clear(layout));
	const auto pinned = Boxes(layout);
	layout.Load(layout.Save());
	KT1_CHECK_EQ(Boxes(layout), pinned);
}

KT1_CASE("HUDPLACES-PROFILE-SNAPBACK", "a drag back onto a fit is not a profile change and does not dismiss Undo") {
	Layout classic(1280, 720, false, true);
	for (const bool explicitChat: {false, true}) {
		const auto original = std::string("bars:696,152;map:0,184,420") + (explicitChat ? ";chat:80,110" : "");
		classic.Load(original);
		const auto fitted = classic.PlaceOf(Id::Chat);
		const auto to = classic.Settle(Id::Chat, fitted);
		KT1_CHECK(to && *to == fitted);
		if (!to) return;
		KT1_CHECK(!classic.Drop(Id::Chat, *to));
		KT1_CHECK_EQ(classic.Save(), original);
		classic.Reset();
		KT1_CHECK(!classic.Drop(Id::Map, classic.PlaceOf(Id::Map)));
		KT1_CHECK(classic.CanUndo());
		classic.Undo();
		KT1_CHECK_EQ(classic.Save(), original);
		KT1_CHECK(classic.PlaceOf(Id::Chat) == fitted && Clear(classic));
	}
}

KT1_CASE("HUDPLACES-PROFILE-PARTIAL", "a partially obstructed automatic position matches a fresh load after shrink") {
	for (int side = 395; side <= 402; ++side) {
		Layout live(1280, 720, false, true), reload(1280, 720, false, true);
		live.Load("bars:696,152;map:0,184,420");
		const float step = 420.0f - side;
		const auto at = live.Resize(live.PlaceOf(Id::Map), -step, step);
		KT1_CHECK(live.Drop(Id::Map, at));
		KT1_CHECK(live.PlaceOf(Id::Map).side == side);
		const auto text = live.Save();
		KT1_CHECK(text.find("chat:") == std::string::npos && text.find("ping:") == std::string::npos);
		reload.Load(text);
		KT1_CHECK(Clear(live) && Clear(reload));
		KT1_CHECK_EQ(Boxes(live), Boxes(reload));
		if (side >= 397 && side <= 400) KT1_CHECK(live.PlaceOf(Id::Chat) == (Place{8,134}));
		KT1_CHECK(!live.Drop(Id::Map, live.PlaceOf(Id::Map)));
		live.Reset();
		live.Undo();
		KT1_CHECK_EQ(Boxes(live), Boxes(reload));
		const auto grow = live.Resize(live.PlaceOf(Id::Map), 30, -30);
		KT1_CHECK(grow == reload.Resize(reload.PlaceOf(Id::Map), 30, -30));
	}
}

KT1_CASE("HUDPLACES-SAVE", "only moved panels are saved, each screen has its own key, and a bad entry is ignored") {
	Layout layout(1920, 1080, false, false);
	KT1_CHECK_EQ(layout.Key(), std::string("play-1920x1080"));
	KT1_CHECK_EQ(Layout(3440.4f, 1440, true, false).Key(), std::string("replay-3440x1440"));
	KT1_CHECK(layout.Save().empty());
	layout.Drop(Id::Clk, *layout.Settle(Id::Clk, {500, 500}));
	layout.Drop(Id::Map, layout.Resize(layout.PlaceOf(Id::Map), 26, 0));
	const std::string saved = layout.Save();
	Layout again(1920, 1080, false, false);
	again.Load(saved);
	KT1_CHECK_EQ(again.Save(), saved);
	for (const Id id: {Id::Clk, Id::Map, Id::Ping}) KT1_CHECK(again.PlaceOf(id) == layout.PlaceOf(id));
	for (const char* bad: {"clk", "clk:", "clk:a,b", "clk:1", "clk:1,2,3", "clk:1e9,2", "clk:nan,1", "clk:99999999999999,1", "what:1,2", ";;:,", "map:1,2", "clk:1,--2"}) {
		again.Load(bad);
		KT1_CHECK_MSG(again.Save().empty(), bad);
	}
	again.Load("junk;clk:700.5,300;map:x");   // the good entry between two bad ones stays
	KT1_CHECK_EQ(again.Save(), std::string("clk:700.5,300"));
	again.Load("clk:5000,-40;score:0,0;eco:0,0;map:0,0,9000");   // off the screen and on one another: moved to where they fit
	KT1_CHECK(Clear(again));
}

KT1_CASE("HUDPLACES-CLASSIC", "a panel put in the levels' place under the classic resources keeps it; the levels step aside") {
	Layout classic(1920, 1080, false, true);
	classic.Drop(Id::Clk, *classic.Settle(Id::Clk, {4, 200}));
	Layout fresh(1920, 1080, false, false);
	fresh.Load(classic.Save());
	KT1_CHECK(fresh.PlaceOf(Id::Clk) == classic.PlaceOf(Id::Clk));
	KT1_CHECK(fresh.Moved(Id::Bars) && Clear(fresh));
}

KT1_CASE("HUDPLACES-CLASSIC-MAP", "changing resource cards keeps lifted controls clear and preserves the saved New layout") {
	Layout fresh(1280, 720, false, false);
	const auto bars = fresh.Settle(Id::Bars, {696, 152});
	KT1_CHECK(bars.has_value());
	if (!bars) return;
	fresh.Drop(Id::Bars, *bars);
	fresh.Drop(Id::Map, fresh.Resize(fresh.PlaceOf(Id::Map), 216, 0));
	KT1_CHECK(Clear(fresh));
	const std::string saved = fresh.Save();
	KT1_CHECK_EQ(saved, std::string("bars:696,152;map:0,184,420"));
	Layout classic(1280, 720, false, true);
	KT1_CHECK_EQ(classic.Key(), fresh.Key());
	classic.Load(saved);
	KT1_CHECK(Clear(classic));
	KT1_CHECK(classic.PlaceOf(Id::Map) == fresh.PlaceOf(Id::Map));
	KT1_CHECK(classic.PlaceOf(Id::Ping) == fresh.PlaceOf(Id::Ping));
	KT1_CHECK(classic.PlaceOf(Id::Chat) != fresh.PlaceOf(Id::Chat));
	Layout back(1280, 720, false, false);
	back.Load(saved);    // Fit reads the original entry again until the player edits it
	KT1_CHECK(Clear(back));
	KT1_CHECK_EQ(Boxes(back), Boxes(fresh));
	KT1_CHECK_EQ(back.Save(), saved);
	// Explicit positions beat the default levels panel when returning to New.
	back.Load("chat:232,112;ping:232,140");
	KT1_CHECK(Clear(back) && back.Moved(Id::Bars));
	KT1_CHECK(back.PlaceOf(Id::Chat) == (Place{232, 112}));
	KT1_CHECK(back.PlaceOf(Id::Ping) == (Place{232, 140}));
}

KT1_CASE("HUDPLACES-LOAD-OVERLAP", "ignoring the default bars never ignores a second saved panel at their origin") {
	Layout layout(1920, 1080, false, false);
	for (const char* text: {"clk:4,112;chat:4,112", "clk:4,112;bars:4,112;chat:4,112"}) {
		layout.Load(text);
		KT1_CHECK(Clear(layout));
		KT1_CHECK(layout.Moved(Id::Clk) && layout.Moved(Id::Chat));
	}
}

KT1_CASE("HUDPLACES-REFIT-STORE", "a resource switch keeps collision fits out of the shared profile after an edit or Reset and Undo") {
	const std::string lifted = "bars:696,152;map:0,184,420";
	Layout classic(1280, 720, false, true), fresh(1280, 720, false, false);
	// Model the shared places entry that Changed writes through Store after each edit.
	std::optional<std::string> entry;
	const auto store = [&](const Layout& layout) {
		KT1_CHECK_EQ(layout.Key(), std::string("play-1280x720"));
		KT1_CHECK(Clear(layout));
		entry = layout.Save();
		if (entry->empty()) entry.reset();
	};
	for (const bool explicitChat: {false, true}) {
		const std::string original = lifted + (explicitChat ? ";chat:80,110" : "");
		fresh.Load(original);
		store(fresh);
		const auto before = Boxes(fresh);
		const auto chat = fresh.PlaceOf(Id::Chat);
		classic.Load(entry.value_or(""));
		const auto fitted = Boxes(classic);
		KT1_CHECK(classic.PlaceOf(Id::Chat) != chat);
		classic.Reset();
		store(classic);
		KT1_CHECK(!entry && classic.CanUndo());
		classic.Undo();
		store(classic);
		KT1_CHECK_EQ(Boxes(classic), fitted);
		KT1_CHECK_EQ(entry.value_or(""), original);
		fresh.Load(entry.value_or(""));
		KT1_CHECK_EQ(Boxes(fresh), before);
		const auto clock = classic.Settle(Id::Clk, {820, 300});
		KT1_CHECK(clock.has_value());
		if (!clock) return;
		classic.Drop(Id::Clk, *clock);
		store(classic);
		fresh.Load(entry.value_or(""));
		KT1_CHECK(Clear(fresh) && fresh.PlaceOf(Id::Clk) == *clock);
		KT1_CHECK(fresh.Moved(Id::Chat) == explicitChat && fresh.PlaceOf(Id::Chat) == chat);
		KT1_CHECK(!fresh.Moved(Id::Ping));
	}
	const auto drag = classic.Settle(Id::Chat, {500, 220});
	KT1_CHECK(drag.has_value());
	if (!drag) return;
	classic.Drop(Id::Chat, *drag);
	store(classic);
	fresh.Load(entry.value_or(""));
	KT1_CHECK(Clear(fresh) && fresh.Moved(Id::Chat) && fresh.PlaceOf(Id::Chat) == *drag);
	classic.Home(Id::Chat);   // fitted again until New has room at the default
	store(classic);
	fresh.Load(entry.value_or(""));
	KT1_CHECK(Clear(fresh) && !fresh.Moved(Id::Chat));
	// The other direction: Classic's clock displaces default New bars only for this fit.
	fresh.Load("clk:232,200");
	KT1_CHECK(fresh.Moved(Id::Bars));
	fresh.Reset();
	store(fresh);
	fresh.Undo();
	store(fresh);
	KT1_CHECK_EQ(entry.value_or(""), std::string("clk:232,200"));
	classic.Load(entry.value_or(""));
	KT1_CHECK(Clear(classic) && !classic.Moved(Id::Bars));
}

KT1_CASE("HUDPLACES-CORNERS", "corners are cut where a panel stands free, square at the screen's edge and against another panel") {
	using Cut = std::array<bool, 4>;
	const std::vector<Box> none;
	KT1_CHECK(CutCorners({0, 864, 216, 216}, none, 1920, 1080) == (Cut{false, true, false, false}));   // bottom left
	KT1_CHECK(CutCorners({886, 0, 148, 38}, none, 1920, 1080) == (Cut{false, false, true, true}));     // top middle
	KT1_CHECK(CutCorners({300, 300, 100, 50}, none, 1920, 1080) == (Cut{true, false, true, false}));   // free, upper left: towards the middle and across
	KT1_CHECK(CutCorners({300, 800, 100, 50}, none, 1920, 1080) == (Cut{false, true, false, true}));
	KT1_CHECK(CutCorners({300, 300, 44, 400}, none, 1920, 1080, true) == (Cut{true, true, true, true}));
	const Box unit{400, 976, 250, 104}, orders{650, 976, 368, 104}, right{1018, 976, 502, 104};
	KT1_CHECK(CutCorners(unit, {orders, right}, 1920, 1080) == (Cut{true, false, false, false}));
	KT1_CHECK(CutCorners(orders, {unit, right}, 1920, 1080) == Cut{});
	KT1_CHECK(SharesLeft(orders, {unit, right}) && SharesLeft(right, {unit, orders}) && !SharesLeft(unit, {orders, right}));
}

KT1_CASE("HUDPLACES-EDITBAR", "the bar that ends edit mode is on the screen and on no panel's grip") {
	for (const Screen& s: STARTS) {
		const Layout layout(s.w, s.h, s.replay, s.classic);
		const Box bar = EditBar(layout);
		KT1_CHECK(bar.x >= 0 && bar.y >= 0 && bar.x + bar.w <= s.w && bar.y + bar.h <= s.h);
		layout.Each([&](Id id) { KT1_CHECK(!Meet(layout.BoxOf(id), bar)); });
	}
}

KT1_CASE("HUDPLACES-MAPFACE", "the engine's map covers its whole frame but the corners cut off it, at every size") {
	const auto covered = [](const MapFace& face, float side) {
		float out = 0;
		for (const auto& q: face.Strips(side, side)) for (std::size_t i = 0; i < q.size(); ++i) {
			const auto &a = q[i], &b = q[(i + 1) % q.size()];
			out += (a[0] * b[1] - b[0] * a[1]) / 2;
		}
		return out * side * side;
	};
	for (const float side: {160.0f, 204.0f, 420.0f}) {
		KT1_CHECK(std::abs(covered({}, side) - (side * side)) < 1.0f);
		KT1_CHECK(std::abs(covered({{false, true, false, false}, MAP_CUT}, side) - (side * side - MAP_CUT * MAP_CUT / 2)) < 1.0f);
		KT1_CHECK(std::abs(covered({{true, false, true, false}, MAP_CUT}, side) - (side * side - MAP_CUT * MAP_CUT)) < 1.0f);
	}
	const auto top = MapFace{{false, true, false, false}, 10}.Strips(100, 200)[2];   // y goes up: the last strip is the top one
	KT1_CHECK(top[2][1] == 1.0f && top[2][0] == 0.9f && top[3][0] == 0.0f && top[1][1] == 0.95f);
}

// QA fragment for PlacesTest.cpp. Exercise the native profile codec in memory only.
KT1_CASE("HUDPLACES-PROFILE-FLAGS", "Glass and Bulkhead keep separate map choices after serialization") {
	using KT1::Core::Front::Profile;
	using KT1::Core::Front::Value;
	using KT1::Core::HudPanels::MapWindow;
	const auto flag = [](const Value& v) -> std::optional<bool> {
		if (v.kind == Value::Kind::Bool) return v.b;
		return std::nullopt;
	};
	// A profile with no window table yet and no old visibility flag defaults to closed Glass.
	auto blank = Profile::Read("return {}");
	KT1_CHECK(blank.data.At("mmwin").IsNil());
	MapWindow first;
	const auto saved = first.LoadClosed(true, std::nullopt, true, false);
	KT1_CHECK(!first.closed && saved.value_or(false));
	auto created = Value::Table();
	if (saved) created.Set("closed", *saved);
	blank.data.Set("mmwin", created);
	blank.data.Set("minimapHidden", false);
	blank = Profile::Read(blank.Write());
	MapWindow back;
	back.LoadClosed(false, flag(blank.data.At("mmwin").At("closed")), false, false);
	KT1_CHECK(!blank.keep && back.closed);
	for (const Value& old: {Value(), Value(false), Value(true), Value("false")})
	for (const Value& closed: {Value(), Value(false), Value(true), Value(0)})
	for (const Value& away: {Value(), Value(false), Value(true), Value("true")})
	for (bool toggle: {false, true}) {
		Profile p;
		Value mm = Value::Table();
		mm.Set("x", 77);
		mm.Set("expanded", true);
		mm.Set("closed", closed);
		mm.Set("away", away);
		p.data.Set("mmwin", mm);
		p.data.Set("minimapHidden", old);
		const bool glass = closed.kind == Value::Kind::Bool ? closed.b : old != Value(false);
		const bool bulk = away == Value(true);
		const auto visit = [&](bool isBulk, bool flip) {
			p.data.Set("hudlook", isBulk ? "bulkhead" : "glass");
			p = Profile::Read(p.Write());
			KT1_CHECK(!p.keep);
			auto table = p.data.At("mmwin");
			MapWindow w;
			const auto remember = w.LoadClosed(isBulk, flag(table.At("closed")), p.data.At("minimapHidden") != Value(false), flag(table.At("away")).value_or(false));
			if (remember) table.Set("closed", *remember);
			if (flip) {
				w.SetClosed(!w.closed, false);
				table.Set("away", w.closed);
			}
			p.data.Set("mmwin", table);
			p.data.Set("minimapHidden", w.closed);
			return w.closed;
		};
		KT1_CHECK(visit(false, false) == glass);
		KT1_CHECK(visit(true, toggle) == (bulk != toggle));
		KT1_CHECK(visit(false, false) == glass);
		KT1_CHECK(visit(true, false) == (bulk != toggle));
		KT1_CHECK(p.data.At("mmwin").At("closed") == Value(glass));
		KT1_CHECK(p.data.At("mmwin").At("x") == Value(77));
		KT1_CHECK(p.data.At("mmwin").At("expanded") == Value(true));
	}
}

KT1_CASE("HUDPLACES-PROFILE-ROLE", "Reset and Undo round trip one play layout without touching replay, other sizes or unknown data") {
	using KT1::Core::Front::Profile;
	using KT1::Core::Front::Value;
	Layout replay(1280, 720, true, false), large(1920, 1080, false, false);
	KT1_CHECK_EQ(replay.Key(), std::string("replay-1280x720"));
	KT1_CHECK_EQ(large.Key(), std::string("play-1920x1080"));
	for (const bool explicitChat: {false, true}) {
		const std::string initial = std::string("bars:696,152;map:0,184,420") + (explicitChat ? ";chat:80,110" : "");
		auto p = Profile::Read(R"(return {_v=2, future={keep=17}, places={["replay-1280x720"]="unit:260,260",["play-1920x1080"]="clk:500,500"}})");
		const auto write = [&](const Layout& at) {
			auto places = p.data.At("places");
			places.Set(at.Key(), at.Save().empty() ? Value() : Value(at.Save()));
			p.data.Set("places", places);
			p = Profile::Read(p.Write());
			KT1_CHECK(!p.keep);
			KT1_CHECK(p.data.At("future").At("keep") == Value(17));
			KT1_CHECK(p.data.At("places").At(replay.Key()) == Value("unit:260,260"));
			KT1_CHECK(p.data.At("places").At(large.Key()) == Value("clk:500,500"));
			return p.data.At("places").At(at.Key());
		};
		Layout fresh(1280, 720, false, false), classic(1280, 720, false, true);
		KT1_CHECK_EQ(fresh.Key(), std::string("play-1280x720"));
		KT1_CHECK_EQ(fresh.Key(), classic.Key());
		fresh.Load(initial);
		const auto before = Boxes(fresh);
		const auto saved = write(fresh);
		KT1_CHECK(saved == Value(initial));
		classic.Load(saved.s);
		KT1_CHECK(Clear(classic) && classic.PlaceOf(Id::Chat) == (Place{184,134}));
		classic.Reset();
		KT1_CHECK(write(classic).IsNil() && classic.CanUndo());
		classic.Undo();
		const auto restored = write(classic);
		KT1_CHECK(restored == Value(initial));
		fresh.Load(restored.s);
		KT1_CHECK_EQ(Boxes(fresh), before);
	}
}

KT1_CASE("HUDPLACES-PROFILE-REFLOW", "returning a map or clock home must look the same before and after reload") {
	for (const bool resize: {false, true}) {
		Layout live(1280, 720, false, true), reload(1280, 720, false, true);
		live.Load("bars:696,152;map:0,184,420");
		KT1_CHECK(Clear(live) && live.PlaceOf(Id::Chat) == (Place{184,134}));
		if (resize) live.Drop(Id::Map, live.Resize(live.PlaceOf(Id::Map), -216, 216));
		else live.Home(Id::Map);
		KT1_CHECK_EQ(live.Save(), std::string("bars:696,152"));
		reload.Load(live.Save());
		KT1_CHECK(Clear(live) && Clear(reload));
		KT1_CHECK(reload.PlaceOf(Id::Chat) == (Place{8,326}));
		KT1_CHECK_EQ(Boxes(live), Boxes(reload));
	}
	Layout live(1280, 720, false, false), reload(1280, 720, false, false);
	live.Load("clk:232,200");
	KT1_CHECK(live.PlaceOf(Id::Bars) == (Place{380,112}));
	live.Home(Id::Clk);
	KT1_CHECK(live.Save().empty());
	reload.Load(live.Save());
	KT1_CHECK(reload.PlaceOf(Id::Bars) == (Place{232,112}));
	KT1_CHECK_EQ(Boxes(live), Boxes(reload));
}
