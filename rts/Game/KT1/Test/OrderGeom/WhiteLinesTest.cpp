/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom WhiteLines (bug 27): segments a HUD system lists are read by the ribbon draw, and dropped once not renewed.

#include "../KT1Test.h"

#include "Game/KT1/Core/OrderGeom/WhiteLines.h"

using namespace KT1::Core::OrderGeom;

KT1_CASE("WHITELINES-STALE", "a listed segment is drawn each frame until the list goes unrenewed for STALE frames") {
	WhiteLines w;
	KT1_CHECK(w.Frame().empty());                     // nothing listed yet
	w.Begin();
	w.Add(1, 2, 3, 4, 0.5f);
	KT1_CHECK(w.Frame().empty());                     // not shown before End
	w.End();
	for (int i = 0; i < WhiteLines::STALE; ++i) KT1_CHECK_EQ(static_cast<int>(w.Frame().size()), 1);
	KT1_CHECK(w.Frame().empty());                     // the system stopped listing: the line goes
	w.Begin();
	w.End();
	KT1_CHECK(w.Frame().empty());                     // an empty renewal clears at once
}

KT1_CASE("WHITELINES-MAX", "a frame's list is capped at MAX segments") {
	WhiteLines w;
	w.Begin();
	for (int i = 0; i < WhiteLines::MAX + 10; ++i) w.Add(0, 0, 1, 1, 1.0f);
	w.End();
	const auto& f = w.Frame();
	KT1_CHECK_EQ(static_cast<int>(f.size()), WhiteLines::MAX);
	KT1_CHECK_EQ(f[0].bx, 1.0f);
}
