/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000186: the overview map's zoom belongs to one match.
#include "../KT1Test.h"
#include "Game/KT1/Core/Input/SupComMiniMapZoomView.h"

KT1_CASE("INPUT-MINIMAP-ZOOM-RESET", "a zoomed region of a large map is gone after the reset a new match does: the next, smaller map shows whole and centred, and zooms as usual") {
	constexpr float LARGE = 4096.0f, SMALL = 2048.0f;
	SupComMiniMapZoomView view;
	view.Set(LARGE, LARGE, 4.0f, LARGE, LARGE);
	KT1_CHECK(view.Zoomed());
	KT1_CHECK_EQ(view.CentreX(LARGE), 3584.0f);   // held on the map
	KT1_CHECK(view.CentreX(SMALL) > SMALL);       // the fault: off the next map

	view.Reset();
	KT1_CHECK(!view.Zoomed());
	KT1_CHECK_EQ(view.zoom, 1.0f);
	KT1_CHECK_EQ(view.CentreX(SMALL), SMALL * 0.5f);
	KT1_CHECK_EQ(view.CentreZ(SMALL), SMALL * 0.5f);

	view.Set(0.0f, SMALL, 2.0f, SMALL, SMALL);
	KT1_CHECK_EQ(view.zoom, 2.0f);
	KT1_CHECK_EQ(view.CentreX(SMALL), 512.0f);
	KT1_CHECK_EQ(view.CentreZ(SMALL), 1536.0f);
}
