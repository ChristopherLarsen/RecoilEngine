/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudPanels/Fps.h"
#include "Game/KT1/Core/HudPanels/MapWindow.h"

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
