/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FarView: its config (19-045): the cartographic defaults and the contour band minimum, near the original's density.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Draw/FarView/FarViewConfig.h"

namespace {
bool Near(float a, float b, float eps = 0.001f) { return std::fabs(a - b) <= eps; }
}

KT1_CASE("FARVIEW-DEFAULT", "an empty file keeps the cartographic look, 21 contour bands and the retuned edge gain") {
	KT1::FarViewConfig c;
	KT1_CHECK(KT1::Data::ParseInto("{}", KT1::Data::Strictness::Dev, c).accepted);
	KT1_CHECK(c.carto);
	KT1_CHECK_EQ(static_cast<int>(std::round(1.0f / c.contourStep)), 21);
	KT1_CHECK(Near(c.edgeGain, 16.8f));
}

KT1_CASE("FARVIEW-BANDMIN", "a contour step under the minimum rejects the file in dev and leaves the config; the minimum itself is accepted") {
	KT1::FarViewConfig c;
	const float before = c.contourStep;
	KT1_CHECK(!KT1::Data::ParseInto(R"({"contour_step": 0.001})", KT1::Data::Strictness::Dev, c).accepted);
	KT1_CHECK_EQ(c.contourStep, before);
	KT1_CHECK(KT1::Data::ParseInto(R"({"contour_step": 0.0098})", KT1::Data::Strictness::Dev, c).accepted);
	KT1_CHECK(Near(c.contourStep, 0.0098f, 0.0001f));
}

KT1_CASE("FARVIEW-PARSE", "cartographic, both ramp ends and the edge gain are applied as written") {
	KT1::FarViewConfig c;
	KT1_CHECK(KT1::Data::ParseInto(R"({"cartographic":false,"ramp_dark":[0.1,0.2,0.3],"ramp_light":[0.9,0.8,0.7],"contour_edge_gain":20})", KT1::Data::Strictness::Dev, c).accepted);
	KT1_CHECK(!c.carto);
	KT1_CHECK(Near(c.rampDark[0], 0.1f) && Near(c.rampDark[1], 0.2f) && Near(c.rampDark[2], 0.3f));
	KT1_CHECK(Near(c.rampLight[0], 0.9f) && Near(c.rampLight[1], 0.8f) && Near(c.rampLight[2], 0.7f));
	KT1_CHECK_EQ(c.edgeGain, 20.0f);
}
