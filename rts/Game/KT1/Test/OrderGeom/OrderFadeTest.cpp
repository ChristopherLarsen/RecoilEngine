/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom OrderFade (playtest 1290 bug 26): a builder's line shows at a new order and is gone a quarter of a second later.

#include "../KT1Test.h"

#include "Game/KT1/Core/OrderGeom/OrderFade.h"

using KT1::Core::OrderGeom::OrderFade;

namespace {
float Ask(OrderFade& f, const std::vector<unsigned>& tags, float now) {
	f.Begin();
	const float s = f.Strength(7, tags, now);
	f.End();
	return s;
}
}

KT1_CASE("ORDERFADE-GONE", "full at the order, half an eighth of a second later, gone at a quarter and after") {
	OrderFade f;
	KT1_CHECK_EQ(Ask(f, {}, 1.0f), 0.0f);
	KT1_CHECK_EQ(Ask(f, {5}, 2.0f), 1.0f);
	KT1_CHECK_EQ(Ask(f, {5}, 2.125f), 0.5f);
	KT1_CHECK_EQ(Ask(f, {5}, 2.25f), 0.0f);
	KT1_CHECK_EQ(Ask(f, {5}, 60.0f), 0.0f);
}

KT1_CASE("ORDERFADE-QUEUE", "another order shows it again; the next queued job and a builder just selected do not") {
	OrderFade f;
	KT1_CHECK_EQ(Ask(f, {5, 6}, 1.0f), 0.0f);   // selected with work in its queue
	KT1_CHECK_EQ(Ask(f, {6}, 2.0f), 0.0f);      // on to the next job
	KT1_CHECK_EQ(Ask(f, {6, 7}, 3.0f), 1.0f);   // a new order behind it
	f.Begin();
	f.End();                                    // deselected
	KT1_CHECK_EQ(Ask(f, {6, 7}, 3.1f), 0.0f);
}
