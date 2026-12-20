/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Cues: the dive and surface rows, DS-000062.

#include "../KT1Test.h"

#include "Game/KT1/Core/Cues/CueRow.h"
#include "Game/KT1/Core/Cues/CueState.h"

using namespace KT1::Core::Cues;

namespace {
	const CueRow* Find(const CueConfig& c, const char* on) {
		for (const CueRow& r : c.rows) if (RowFits(r, on, "", "")) return &r;
		return nullptr;
	}
}

KT1_CASE("CUES-DS62-DIVE-SURFACE-ROWS", "a layer step to or from sub finds a dive or surface row") {
	const CueConfig c;
	const CueRow* dive = Find(c, "dive");
	const CueRow* surface = Find(c, "surface");
	KT1_CHECK(dive != nullptr);
	KT1_CHECK(surface != nullptr);
	if (dive != nullptr) KT1_CHECK_EQ(dive->cue, std::string("dive"));
	if (surface != nullptr) KT1_CHECK_EQ(surface->cue, std::string("surface"));
	const CueRow* move = Find(c, "move_start");   // control: the old rows stay
	KT1_CHECK(move != nullptr);
}
