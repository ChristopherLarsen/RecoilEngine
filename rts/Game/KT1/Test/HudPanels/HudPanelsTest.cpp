/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudPanels/Fps.h"
#include "Game/KT1/Core/HudPanels/MapWindow.h"
#include "Game/KT1/Core/HudPanels/Pings.h"
#include "Game/KT1/Core/HudPanels/Tutorial.h"

using namespace KT1::Core::HudPanels;

KT1_CASE("HUD-PANELS-FPS", "the graph's top, the newest bar on the right, the least and the mean") {
	KT1_CHECK(FpsTop({}) == 60.0f && FpsTop({60}) == 60.0f && FpsTop({61}) == 90.0f && FpsTop({144}) == 150.0f);
	KT1_CHECK(FpsBars({30, 60}, 4, 60) == std::vector<int>({0, 0, 30, 60}) && FpsBars({10, 20, 30, 60}, 2, 60) == std::vector<int>({30, 60}));
	const auto r = LeastAndMean({10, 20, 60});
	KT1_CHECK(r && r->first == 10.0f && r->second == 30.0f && !LeastAndMean({}));
}
KT1_CASE("HUD-PANELS-QUIET", "the distance from a panel: none inside, straight and diagonal outside") {
	const Bounds b{10, 10, 30, 20};
	KT1_CHECK(Distance(15, 15, b) == 0.0f && Distance(0, 15, b) == 10.0f && Distance(33, 24, b) == 5.0f);
}
KT1_CASE("HUD-PANELS-MAPWINDOW", "moved and resized inside the screen, not while pinned, back to the skin") {
	MapWindow w;
	w.Move(10, 10, 1000, 800);
	KT1_CHECK(!w.place);
	w.place = MapWindow::Place{100, 100, 200, 200};
	w.Move(-500, 900, 1000, 800);
	KT1_CHECK(w.place->x == 0 && w.place->y == 600);
	w.Resize(-500, 10, 1000, 800);
	KT1_CHECK(w.place->w == 150 && w.place->h == 210 && w.place->y == 590);
	w.pinned = true;
	w.Move(50, 0, 1000, 800);
	KT1_CHECK(w.place->x == 0);
	w.Reset();
	KT1_CHECK(!w.place && !w.pinned && !w.closed);
}
KT1_CASE("HUD-PANELS-PINGS", "one ping a place, at most 24, the oldest first out; the arrow at the edge, turned behind the camera") {
	std::vector<EdgePing> list;
	for (int i = 0; i < 100; ++i) AddEdgePing(list, {500, 0, 500, i * 0.05f, {}});
	KT1_CHECK(list.size() == 1 && list[0].at > 4.9f);
	for (int i = 1; i <= 200; ++i) AddEdgePing(list, {i * 1000.0f, 0, 0, 6.0f, {}});
	KT1_CHECK(list.size() == 24 && list.front().x == 177000.0f && list.back().x == 200000.0f);
	const auto right = AtEdge(2000, 300, false, 800, 600, 28), behind = AtEdge(2000, 300, true, 800, 600, 28);
	KT1_CHECK(right.x == 772.0f && right.y == 300.0f && right.angle == 0.0f && behind.x == 28.0f);
	KT1_CHECK(TextPx(11, 1, "normal") == 12.0f && TextPx(20, 1, "large") == 23.0f && TextPx(20, 2, "larger") == 52.0f && ReclaimSize(1e9f) == 22.0f);
}
KT1_CASE("HUD-PANELS-TUTORIAL", "keys in the words, lines of a width, overlapping places") {
	KT1_CHECK(KeyWords("shift+f1") == "Shift+F1");
	KT1_CHECK(FillKeys("Press {key:fight} now {key:", [](const std::string& id) { return "<" + id + ">"; }) == "Press <fight> now {key:");
	const auto lines = WrapWords("one two  three", 7, [](const std::string& s) { return static_cast<float>(s.size()); });
	KT1_CHECK(lines == std::vector<std::string>({"one two", "three"}));
	KT1_CHECK(Overlap({0, 0, 10, 10}, {9, 9, 5, 5}) && !Overlap({0, 0, 10, 10}, {10, 0, 5, 5}));
}
