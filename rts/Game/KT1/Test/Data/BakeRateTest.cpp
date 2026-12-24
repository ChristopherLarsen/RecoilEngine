/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data cases: a baked file is read only by an engine of the rate it was made for (SIM-10HZ-PLAN step 2a), and the data
// keys that were counts of frames are the same time at both rates.

#include "../KT1Test.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/BakeRate.h"

#include <string>

using namespace KT1::Data;
using KT1::Core::Rate;

namespace {
bool Reads(const std::string& text, const char* parser, int32_t stepsPerSecond, std::string& error) {
	Node root;
	return ReadObject(text, root, error) && BakeRate::Fits(root, BakeRate::Of(parser, stepsPerSecond), error);
}
}

KT1_RATE_CASE("DATA-BAKE-RATE", "a file made for this rate is read, one made for another is refused with both rates named") {
	const int32_t sps = testCase.StepsPerSecond(), other = sps == 30 ? 10 : 30;
	std::string error;
	KT1_CHECK(Reads("{\"#rate\":" + std::to_string(sps) + ",\"unitdefs\":{}}", "gamedata/defs.lua", sps, error));
	KT1_CHECK(error.empty());
	KT1_CHECK(!Reads("{\"#rate\":" + std::to_string(other) + ",\"unitdefs\":{}}", "gamedata/defs.lua", sps, error));
	KT1_CHECK(error.find("for " + std::to_string(other) + " ") != std::string::npos);
	KT1_CHECK(error.find("needs " + std::to_string(sps) + ":") != std::string::npos);
}

KT1_RATE_CASE("DATA-BAKE-RATE-OLD", "a file that names no rate is of 30") {
	std::string error;
	KT1_CHECK_EQ(Reads("{\"unitdefs\":{}}", "gamedata/defs.lua", testCase.StepsPerSecond(), error), testCase.StepsPerSecond() == 30);
}

KT1_RATE_CASE("DATA-BAKE-RATE-EFFECTS", "effect data is in frames of 1/30 s and read at both rates; so is what holds no steps") {
	std::string error;
	for (const char* parser : {"gamedata/explosions.lua", "gamedata/fx_move.lua", "gamedata/sounds.lua"}) {
		KT1_CHECK(Reads("{\"#rate\":30}", parser, testCase.StepsPerSecond(), error));
		KT1_CHECK(Reads("{}", parser, testCase.StepsPerSecond(), error));
		KT1_CHECK(!Reads("{\"#rate\":10}", parser, testCase.StepsPerSecond(), error));
	}
}

KT1_CASE("DATA-BAKE-RATE-BAD", "a rate that is no number, or no whole one, is refused") {
	std::string error;
	KT1_CHECK(!Reads("{\"#rate\":\"30\"}", "gamedata/defs.lua", 30, error));
	KT1_CHECK(!Reads("{\"#rate\":30.5}", "gamedata/defs.lua", 30, error));
}

// {seconds now, the frames of 1/30 s they were}: ecoframe.lua and plantfall.lua
KT1_RATE_CASE("DATA-SECONDS-KEYS", "a wait given in seconds is the count it was, and the old count is the same time") {
	const std::pair<float, int32_t> KEYS[] = {{0.1f, 3}, {0.2f, 6}, {3.0f, 90}, {1.0f / 15.0f, 2}};
	for (const auto& [seconds, frames] : KEYS) {
		KT1_CHECK_EQ(Rate::Steps(seconds), Rate::Of30(frames));
		if (testCase.StepsPerSecond() == 30) KT1_CHECK_EQ(Rate::Steps(seconds), frames);
	}
}
