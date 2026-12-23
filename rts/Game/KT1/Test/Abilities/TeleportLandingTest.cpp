/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 teleport landing cases (port 13-064).

#include <cmath>
#include <limits>
#include <vector>

#include "Game/KT1/Core/Abilities/TeleportLanding.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;

KT1_CASE("13-061", "a queued teleport uses the last move or jump before it, ignoring client-supplied cost and incidental movement") {
	struct Cmd {
		int id;
		std::vector<float> p;
		bool internal = false;
		int GetID() const { return id; }
		bool IsInternalOrder() const { return internal; }
		unsigned int GetNumParams() const { return static_cast<unsigned int>(p.size()); }
		float GetParam(unsigned int i) const { return p.at(i); }
		void SetParam(unsigned int i, float v) { p.at(i) = v; }
		void PushParam(float v) { p.push_back(v); }
	};
	const int move = 10;
	const std::vector<Cmd> route = {{move, {3, 0, 4}}, {5, {}}, {move, {6, 0, 8}, true}, {TELEPORT_ORDER, {6, 5, 8}}};
	Cmd jump{TELEPORT_ORDER, {0, 0, 0}};
	PriceQueuedTeleport(jump, route.begin(), route.end() - 1, move);
	KT1_CHECK(jump.p.size() == 4 && jump.p[LEG_DISTANCE] == 5);
	jump.p[LEG_DISTANCE] = 0;
	PriceQueuedTeleport(jump, route.begin(), route.end(), move);
	KT1_CHECK(std::fabs(jump.p[LEG_DISTANCE] - std::sqrt(125.0f)) < 1e-4f);   // 3D: height counts (6, 5, 8)
	PriceQueuedTeleport(jump, route.begin(), route.begin(), move);
	KT1_CHECK(jump.p[LEG_DISTANCE] < 0);
}

KT1_CASE("13-064", "a free asked spot is used as given") {
	const Landing l = FindLanding(100, 200, [](float, float) { return true; });
	KT1_CHECK(l.found);
	KT1_CHECK_EQ(l.x, 100.0f);
	KT1_CHECK_EQ(l.z, 200.0f);
}

KT1_CASE("13-064-B", "a blocked spot moves to the nearest free ring, never onto the block") {
	const auto free = [](float x, float z) { return std::fabs(x - 100) > 12 || std::fabs(z - 100) > 12; };   // 3x3 squares blocked
	const Landing l = FindLanding(100, 100, free);
	KT1_CHECK(l.found);
	KT1_CHECK(free(l.x, l.z));
	KT1_CHECK(std::fabs(l.x - 100) <= 16 && std::fabs(l.z - 100) <= 16);   // ring 2
}

KT1_CASE("13-064-C", "the search is the same every time and stops after the probe limit") {
	int calls = 0;
	const Landing none = FindLanding(0, 0, [&](float, float) { ++calls; return false; });
	KT1_CHECK(!none.found);
	KT1_CHECK_EQ(calls, LANDING_PROBES);
	const auto edge = [](float x, float) { return x >= 30; };
	const Landing a = FindLanding(0, 0, edge), b = FindLanding(0, 0, edge);
	KT1_CHECK(a.found && a.x == b.x && a.z == b.z);
}

KT1_CASE("13-064-BOUNDS", "landing probes keep every occupied square inside scripted map limits") {
	const KT1::Core::TerrainTypes::PlayableRect area{true, 32, 32, 96, 96};
	const auto fits = [&](float x, float z) { return LandingInBounds(area, x, z, 2, 1, 1, 1, 8); };
	KT1_CHECK(!fits(40, 40) && fits(48, 40));
	KT1_CHECK(!fits(80, 88) && !fits(88, 80));
	KT1_CHECK(!LandingInBounds(area, 96, 64, 0, 0, 0, 0, 8));
	const Landing l = FindLanding(40, 48, fits);
	KT1_CHECK(l.found && l.x == 48 && fits(l.x, l.z));
	KT1_CHECK(!FindLanding(40, 48, fits, 1).found);
	KT1_CHECK(LandingInBounds({}, 40, 40, 2, 1, 1, 1, 8));
}

KT1_CASE("13-064-EDGE", "reject clipped footprints and do not pass invalid points to a terrain query") {
	KT1_CHECK(!LandingAxisFits(0, 16, 1, 1, 8));
	KT1_CHECK(LandingAxisFits(8, 16, 1, 1, 8));
	KT1_CHECK(!LandingAxisFits(120, 16, 1, 1, 8));
	KT1_CHECK(LandingAxisFits(120, 16, 1, 0, 8));
	KT1_CHECK(!LandingAxisFits(128, 16, 0, 0, 8));
	int calls = 0;
	const auto free = [&](float, float) { ++calls; return true; };
	KT1_CHECK(!FindLanding(std::numeric_limits<float>::infinity(), 1, free).found);
	KT1_CHECK_EQ(calls, 0);
}

KT1_CASE("MO14-D", "a structure finished on the place during the charge does not move the landing; a save from before 11 is searched at the end") {
	bool built = false;
	const auto free = [&](float x, float z) { return !built || std::fabs(x - 100) > 12 || std::fabs(z - 100) > 12; };
	const Landing start = FindLanding(100, 100, free);
	KT1_CHECK(start.found && start.x == 100 && start.z == 100);
	built = true;
	const Landing end = EndLanding(true, start.x, start.z, free);
	KT1_CHECK(end.found && end.x == 100 && end.z == 100);
	const Landing old = EndLanding(false, 100, 100, free);
	KT1_CHECK(old.found && free(old.x, old.z));
}

KT1_CASE("MO14-F", "a place less than 1 mu inside the map's low edges or the playable area's high ones is refused (lua sim/Unit.lua:4769-4776)") {
	const KT1::Core::TerrainTypes::PlayableRect whole{}, area{true, 32, 32, 96, 96};
	KT1_CHECK(!GoalInPlay(whole, 4, 64, 128, 128, 8) && !GoalInPlay(whole, 64, 124, 128, 128, 8));
	KT1_CHECK(GoalInPlay(whole, 8, 120, 128, 128, 8));
	KT1_CHECK(!GoalInPlay(area, 92, 64, 128, 128, 8) && !GoalInPlay(area, 64, 92, 128, 128, 8) && !GoalInPlay(area, 4, 64, 128, 128, 8));
	KT1_CHECK(GoalInPlay(area, 36, 64, 128, 128, 8) && GoalInPlay(area, 8, 64, 128, 128, 8));   // location < 1, not < the area's edge + 1
	KT1_CHECK(GoalInPlay(area, 40, 88, 128, 128, 8));
	KT1_CHECK(!GoalInPlay(whole, NAN, 64, 128, 128, 8));
}

KT1_CASE("MO14-PRICE", "a goal on a structure is priced to the place found beside it (faf-re CUnitCallTeleport.cpp:624, 645-648)") {
	const auto free = [](float x, float z) { return std::fabs(x - 100) > 12 || std::fabs(z - 100) > 12; };
	const Landing land = FindLanding(100, 100, free);
	KT1_CHECK(land.found && (land.x != 100 || land.z != 100));
	const float paid = JumpDistance(0, 0, 0, land.x, 0, land.z);
	KT1_CHECK(std::fabs(paid - std::sqrt(land.x * land.x + land.z * land.z)) < 1e-3f);
	KT1_CHECK(std::fabs(paid - JumpDistance(0, 0, 0, 100, 0, 100)) > 1.0f);
}

}
