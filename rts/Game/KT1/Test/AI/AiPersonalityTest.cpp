/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/AI/AiPersonality.h"
#include "Game/KT1/Test/KT1Test.h"
using namespace KT1::Core::AI::Personality;

KT1_CASE("AI-TYPE-RANDOM", "14-027: random picks one of the styles, the same for the same seed, and spreads") {
	const std::vector<std::string> s = {"standard", "hard", "tech", "defensive"};
	KT1_CHECK(PickRandom(s, 7) == PickRandom(s, 7));
	bool seen[4] = {};
	for (uint32_t i = 0; i < 64; ++i) for (int k = 0; k < 4; ++k) if (PickRandom(s, i) == s[k]) seen[k] = true;
	KT1_CHECK(seen[0] && seen[1] && seen[2] && seen[3]);
	KT1_CHECK(PickRandom({}, 1).empty());
}

KT1_CASE("AI-TYPE-ADAPT", "14-027: adaptive picks from the map; other types pass through") {
	MapInfo m;
	m.size = 256; KT1_CHECK(PickAdaptive(m) == "early attack");
	m.size = 512; KT1_CHECK(PickAdaptive(m) == "standard");
	m.size = 1024; KT1_CHECK(PickAdaptive(m) == "defensive");
	m.waterShare = 0.6f; KT1_CHECK(PickAdaptive(m) == "tech");
	KT1_CHECK(Resolve("hard", {}, m, 0) == "hard");
	KT1_CHECK(Resolve("adaptive", {}, m, 0) == "tech");
}
