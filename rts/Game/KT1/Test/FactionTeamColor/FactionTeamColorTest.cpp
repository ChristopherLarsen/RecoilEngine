/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 team colour strength by faction.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Draw/WorldLooks/FactionTeamColor.h"

namespace {
namespace F = KT1::FactionTeamColor;
bool Near(float a, float b) { return std::fabs(a - b) <= 0.0001f; }
}

KT1_CASE("FTC-NAME", "the unit name's code gives the faction") {
	KT1_CHECK_EQ(F::FromName("t2_abm_a"), F::Uef);
	KT1_CHECK_EQ(F::FromName("t2_abm_x"), F::Cybran);
	KT1_CHECK_EQ(F::FromName("t1_airpad_y"), F::Aeon);
	KT1_CHECK_EQ(F::FromName("t4_land_mega_z"), F::Seraphim);
	KT1_CHECK_EQ(F::FromName("commander"), F::None);
	KT1_CHECK_EQ(F::FromName("t1_b"), F::None);
}

KT1_CASE("FTC-BLEND", "per-faction weight and team colour scale, as the original") {
	F::Blend u = F::Of(F::Uef, 1.0f, 0.5f);
	KT1_CHECK(Near(u.weight, 1.0f) && Near(u.scale, 0.6f));
	F::Blend a = F::Of(F::Aeon, 0.2f, 0.5f);
	KT1_CHECK(Near(a.weight, 0.5f) && Near(a.scale, 0.08f));
	KT1_CHECK(Near(F::Of(F::Aeon, 0.8f, 0.0f).weight, 1.0f));
	F::Blend c = F::Of(F::Cybran, 0.7f, 0.1f);
	KT1_CHECK(Near(c.weight, 0.7f) && Near(c.scale, 1.0f));
	F::Blend s = F::Of(F::Seraphim, 1.0f, 0.3f);
	KT1_CHECK(Near(s.weight, 1.0f) && Near(s.scale, 0.3f));
	F::Blend n = F::Of(F::None, 0.4f, 0.3f);
	KT1_CHECK(Near(n.weight, 0.4f) && Near(n.scale, 1.0f));
}
