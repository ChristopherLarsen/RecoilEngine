/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 team colour strength by faction.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Draw/WorldLooks/FactionTeamColor.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

namespace {
namespace F = KT1::FactionTeamColor;
bool Near(float a, float b) { return std::fabs(a - b) <= 0.0001f; }
}

KT1_CASE("FTC-NAME", "the unit name's code gives the faction") {
	KT1_CHECK_EQ(F::FromUnit(Is("T2-BLD-TMD")), F::Uef);
	KT1_CHECK_EQ(F::FromUnit(Is("T2-BLD-TMD", Race::Arachnid)), F::Cybran);
	KT1_CHECK_EQ(F::FromUnit(Is("T1-BLD-AIRPAD", Race::Grey)), F::Aeon);
	KT1_CHECK_EQ(F::FromUnit(Is("T4-LAND-GIANT", Race::Hadean)), F::Seraphim);
	KT1_CHECK_EQ(F::FromUnit(Is("T0-LAND-CMD")), F::None);
	KT1_CHECK_EQ(F::FromUnit({}), F::None);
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

KT1_CASE("FTC-GHOST", "a remembered ghost's shader takes the per-faction blend in place of the plain one") {
	std::string shader = std::string("a\n\t") + F::PLAIN_BLEND + "\nb";
	KT1_CHECK(F::GhostBlend(shader));
	KT1_CHECK(shader.find(F::PLAIN_BLEND) == std::string::npos && shader.find("teamColor.rgb * kt1TcK, kt1TcW") != std::string::npos);
	KT1_CHECK(shader.starts_with("a\n\t") && shader.ends_with("\nb"));
	std::string other = "no blend here";
	KT1_CHECK(!F::GhostBlend(other) && other == "no blend here");   // older game data keeps its own look
}
