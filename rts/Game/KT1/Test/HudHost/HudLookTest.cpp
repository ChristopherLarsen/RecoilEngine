/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"

#include "Game/KT1/Core/HudHost/HudLook.h"

#include <cmath>
#include <string>
#include <vector>

using namespace KT1::Core::HudHost;

namespace {
bool Near(float a, float b) { return std::abs(a - b) < 1e-5f; }
}

KT1_CASE("HUDHOST-LOOK-CHOICE", "Bulkhead is the look of every profile that does not say glass") {
	KT1_CHECK(LookOf("glass") == Look::Glass);
	for (const char* other: {"", "bulkhead", "Glass", "glass ", "true", "2"}) KT1_CHECK(LookOf(other) == Look::Bulkhead);
	KT1_CHECK_EQ(std::string(DocumentPath(Look::Glass)), std::string("LuaUI/hud/hud.rml"));
	KT1_CHECK_EQ(std::string(DocumentPath(Look::Bulkhead)), std::string("LuaUI/hud/bulkhead.rml"));
}

KT1_CASE("HUDHOST-LOOK-FALLBACK", "a Bulkhead document that does not open gives the glass one; the glass one has no fallback") {
	std::vector<Look> tried;
	const auto opens = [&](bool bulkhead, bool glass) {
		return [&tried, bulkhead, glass](Look look) {
			tried.push_back(look);
			return look == Look::Bulkhead ? bulkhead : glass;
		};
	};
	KT1_CHECK(OpenLook(Look::Bulkhead, opens(true, true)) == Look::Bulkhead);
	KT1_CHECK_EQ(tried.size(), std::size_t(1));
	KT1_CHECK(OpenLook(Look::Bulkhead, opens(false, true)) == Look::Glass);
	KT1_CHECK(OpenLook(Look::Bulkhead, opens(false, false)) == std::nullopt);
	tried.clear();
	KT1_CHECK(OpenLook(Look::Glass, opens(true, false)) == std::nullopt);
	KT1_CHECK_EQ(tried.size(), std::size_t(1));
}

KT1_CASE("HUDHOST-LOOK-SCALE", "Bulkhead has no 0.75 floor, keeps 1280 x 720 dp and the display-scale floor") {
	const auto rules = RulesOf(Look::Bulkhead);
	const auto ratio = [&](float w, float h, float percent, float display = 0.0f) {
		ScaleInputs in;
		in.vsx = w;
		in.vsy = h;
		in.uiscale = percent;
		in.displayScale = display;
		return DpRatio(rules, in);
	};
	KT1_CHECK(Near(ratio(1280, 720, 0), 1280.0f / 1536.0f));   // the mock-up's 1536 x 864
	KT1_CHECK(Near(ratio(1920, 1080, 0), 1.0f));
	KT1_CHECK(Near(ratio(1920, 1080, 150), 1.5f));
	KT1_CHECK(Near(ratio(1920, 1080, 200), 1.5f));             // held at 1280 x 720 dp
	KT1_CHECK(Near(ratio(1280, 720, 150), 1.0f));
	KT1_CHECK(Near(ratio(1280, 720, 50, 1.25f), 0.9375f));     // 0.75 of the display's 125 %
	ScaleInputs in;
	in.vsx = 1280;
	in.vsy = 720;
	KT1_CHECK(Near(DpRatio(RulesOf(Look::Glass), in), 0.9375f));   // the glass look as before
}
