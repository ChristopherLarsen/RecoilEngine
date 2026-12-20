/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sky horizon band (SFL-02): off by default, parses from a map row object, and the weight the sky shader mirrors.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Draw/WorldLooks/SkyHorizon.h"

namespace {
bool Near(float a, float b, float eps = 0.0001f) { return std::fabs(a - b) <= eps; }
}

KT1_CASE("SKYHZ-OFF", "no horizon object, or a colour below 0, is off: weight 0 everywhere, the sky as before") {
	KT1::SkyHorizon h;
	KT1_CHECK(KT1::Data::ParseInto("{}", KT1::Data::Strictness::Dev, h).accepted);
	KT1_CHECK(!h.On());
	KT1_CHECK_EQ(h.Weight(-0.5f), 0.0f);
	KT1_CHECK_EQ(h.Weight(0.0f), 0.0f);
	KT1_CHECK_EQ(h.Weight(0.9f), 0.0f);
}

KT1_CASE("SKYHZ-PARSE", "colour, band and strength are read as written; an end not above begin is off") {
	KT1::SkyHorizon h;
	KT1_CHECK(KT1::Data::ParseInto(R"({"color":[0.7,0.75,0.8],"begin":-0.05,"end":0.3,"strength":0.8})", KT1::Data::Strictness::Dev, h).accepted);
	KT1_CHECK(h.On());
	KT1_CHECK(Near(h.color[0], 0.7f) && Near(h.color[1], 0.75f) && Near(h.color[2], 0.8f));
	KT1_CHECK(Near(h.begin, -0.05f) && Near(h.end, 0.3f) && Near(h.strength, 0.8f));
	KT1::SkyHorizon flat;
	KT1_CHECK(KT1::Data::ParseInto(R"({"color":[1,1,1],"begin":0.3,"end":0.3})", KT1::Data::Strictness::Dev, flat).accepted);
	KT1_CHECK(!flat.On());
	KT1::SkyHorizon range;
	KT1_CHECK(!KT1::Data::ParseInto(R"({"begin":2})", KT1::Data::Strictness::Dev, range).accepted);
}

KT1_CASE("SKYHZ-WEIGHT", "full strength at and below begin, linear to 0 at end, 0 above") {
	KT1::SkyHorizon h;
	h.color[0] = h.color[1] = h.color[2] = 0.5f;
	h.begin = 0.0f; h.end = 0.25f; h.strength = 0.8f;
	KT1_CHECK(Near(h.Weight(-0.3f), 0.8f));
	KT1_CHECK(Near(h.Weight(0.0f), 0.8f));
	KT1_CHECK(Near(h.Weight(0.125f), 0.4f));
	KT1_CHECK(Near(h.Weight(0.25f), 0.0f));
	KT1_CHECK_EQ(h.Weight(0.9f), 0.0f);
}
