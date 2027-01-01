/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the text of SiteFloorShaders.h, engine-free

#include <set>
#include <string>
#include <string_view>

#include "../KT1Test.h"

#include "Game/KT1/Draw/FxBuild/SiteFloorShaders.h"

// GLSL leaves pow(x, y) undefined for x < 0, also for y = 2: a driver may give "not a number", and the glow pass would spread it
// over the picture. Every base in the shader is therefore named here with the reason why it is never below 0.
KT1_CASE("FXB-FLOOR-POW", "the site floor's shader raises nothing to a power that can be below 0") {
	const std::set<std::string_view> known = {
		"pow(h, 6.0)",                                    // h is clamped to 0..1 in the line before
		"pow(max(1.0 - d / (wide * 5.0), 0.0), 3.0)",
		"pow(vInk.rgb, vec3(2.7))",                       // a colour
		"pow(1.0 - exp(-0.8 * light), vec3(1.0 / 2.2))",  // light is a sum of lights
	};
	const std::string_view text = KT1::FxBuild::SITE_FLOOR_FS;
	size_t seen = 0;
	for (size_t at = text.find("pow("); at != text.npos; at = text.find("pow(", at + 1)) {
		size_t end = at + 4, depth = 1;
		while (end < text.size() && depth > 0) {
			if (text[end] == '(') ++depth;
			if (text[end] == ')') --depth;
			++end;
		}
		KT1_CHECK(known.contains(text.substr(at, end - at)));
		++seen;
	}
	KT1_CHECK_EQ(seen, known.size());
}
