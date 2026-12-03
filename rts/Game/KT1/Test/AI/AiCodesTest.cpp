/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core cases: the texts the rule reads.

#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/AI/AiCodes.h"
#include "Game/KT1/Core/AI/AiTypes.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::AI;
}

KT1_CASE("AI-CODES", "a code's tier and family; the test options' lists, read as the Lua's patterns did") {
	const auto Family = [](const char* code) { const auto p = ParseCode(code); return p ? std::to_string(p->tier) + p->family : "none"; };
	KT1_CHECK(Family("T2-NAV-DEST-X") == "2NAV-DEST" && Family("T1-LAND-TANK") == "1LAND-TANK" && Family("T3-AIR-FB-A-B") == "3AIR-FB");
	KT1_CHECK(Family("kt_cmd") == "none" && Family("T2-") == "none" && Family("T4-A") == "4A");
	using Pairs = std::vector<std::pair<std::string, std::string>>;
	KT1_CHECK((OptionPairs("wave_min=3; x=-1.5,bad=,=2", '=', NUMBER_TEXT) == Pairs{{"wave_min", "3"}, {"x", "-1.5"}}));
	KT1_CHECK((OptionPairs("1:level_low,a2:hard", ':', WORD_TEXT) == Pairs{{"1", "level_low"}, {"2", "hard"}}));
	KT1_CHECK((OptionNumbers("0, 12;x3") == std::vector<int>{0, 12, 3}) && OptionNumbers("").empty());
	Event e;
	e.kind = "wave";
	e.team = 1;
	e.frame = 30;
	e.fields = {Field{Field::Type::Number, "units", 4, false, ""}, Field{Field::Type::Text, "at", 0, false, "b"}};
	KT1_CHECK(LogText(e) == "[AI] f=30 team 1 wave at=b units=4");
}
