/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: engine pods, flaps, guns that follow another, dishes and crawler runs (MovingParts.h).

#include <cmath>
#include <map>

#include "Game/KT1/Core/UnitScript/MovingParts.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
namespace US = KT1::Core::UnitScript;
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

KT1_CASE("FLIGHT-PARTS-PODS", "pods stand in the hover pose on the ground and in slow or backward flight, and are right round at half speed") {
	KT1_CHECK(US::PodShare(false, 100, 100) == 0);
	KT1_CHECK(US::PodShare(true, 0, 100) == 0 && US::PodShare(true, 10, 100) == 0 && US::PodShare(true, -60, 100) == 0);
	KT1_CHECK(Near(US::PodShare(true, 30, 100), 0.5f));
	KT1_CHECK(US::PodShare(true, 50, 100) == 1 && US::PodShare(true, 200, 100) == 1);
	KT1_CHECK(US::PodShare(true, 50, 0) == 0);   // a description without a top speed
}

KT1_CASE("FLIGHT-PARTS-FLAPS", "both trailing edges rise in a climb, the inner one rises and the outer one drops in a turn, within the limit") {
	KT1_CHECK(US::FlapDegrees(false, 1, 1, 1) == 0);
	KT1_CHECK(US::FlapDegrees(true, 1, 0, 0) == 0);
	KT1_CHECK(US::FlapDegrees(true, 1, 0, 0.2f) > 0 && Near(US::FlapDegrees(true, 1, 0, 0.2f), US::FlapDegrees(true, -1, 0, 0.2f)));
	KT1_CHECK(US::FlapDegrees(true, 1, 0.5f, 0) > 0 && Near(US::FlapDegrees(true, 1, 0.5f, 0), -US::FlapDegrees(true, -1, 0.5f, 0)));
	KT1_CHECK(Near(US::FlapDegrees(true, 1, 9, 9), -US::FlapDegrees(true, -1, 9, -9)));
	const auto flaps = US::ReadFlaps("elevon_in_l:0.58:0:0.82,wing_l:1:0,bad:a:0:0");
	KT1_CHECK(flaps.size() == 1 && flaps[0].name == "elevon_in_l" && Near(flaps[0].axis[0], 0.58f) && flaps[0].axis[1] == 0 && Near(flaps[0].axis[2], 0.82f));
}

KT1_CASE("FLIGHT-PARTS-FOLLOW", "a following gun names whose yaw and whose pitch it takes; a dash is none") {
	const auto f = US::ReadFollows("launcher_01:turret1:barrel1,turret10:turret9:-,barrel10:-:barrel9,short:turret1,:a:b");
	KT1_CHECK(f.size() == 3);
	KT1_CHECK(f[0].name == "launcher_01" && f[0].yaw == "turret1" && f[0].pitch == "barrel1");
	KT1_CHECK(f[1].yaw == "turret9" && f[1].pitch.empty());
	KT1_CHECK(f[2].yaw.empty() && f[2].pitch == "barrel9");
}

KT1_CASE("FLIGHT-PARTS-DISHES", "turning pieces with a name of their own are read with axis and speed") {
	const auto s = US::ReadSpinParts("radar:y:60,dish:x:-30,bad:y:fast,radar_head:y");
	KT1_CHECK(s.size() == 2);
	KT1_CHECK(s[0].name == "radar" && s[0].axis == 1 && s[0].dps == 60);
	KT1_CHECK(s[1].name == "dish" && s[1].axis == 0 && s[1].dps == -30);
}

KT1_CASE("FLIGHT-PARTS-CRAWLERS", "every crawler run with all its pieces moves, a third one too; a single one is none") {
	std::map<std::string, int> pieces;
	const auto add = [&](int n) { for (const char* part : {"lower", "upper", "front", "back"}) pieces["crawler_" + std::string(part) + std::to_string(n)] = static_cast<int>(pieces.size()); };
	const auto of = [&](const std::string& n) { const auto it = pieces.find(n); return it != pieces.end() ? it->second : -1; };
	KT1_CHECK(US::CrawlerRuns(of).empty());
	add(1);
	KT1_CHECK(US::CrawlerRuns(of).empty());
	add(2);
	KT1_CHECK(US::CrawlerRuns(of).size() == 2);
	add(3);
	KT1_CHECK(US::CrawlerRuns(of).size() == 3 && US::CrawlerRuns(of)[2].front == of("crawler_front3"));
	pieces.erase("crawler_back3");
	KT1_CHECK(US::CrawlerRuns(of).size() == 2);
}

KT1_CASE("FLIGHT-PARTS-HEAD-HOME", "a dying mast's head turns the short way to its rest or half a turn from it, in the same time from anywhere") {
	constexpr float HALF = 3.14159265f;
	for (int i = 0; i < 200; ++i) {
		const float now = 2.0f * HALF * static_cast<float>(i) / 200.0f;
		const auto [to, speed] = US::HeadHome(now);
		KT1_CHECK(Near(to, 0.0f) || Near(to, HALF) || Near(to, 2.0f * HALF));
		KT1_CHECK(std::fabs(to - now) <= 0.5f * HALF + 1e-4f);
		KT1_CHECK(Near(speed * 0.6f, std::fabs(to - now)));
	}
	KT1_CHECK(US::HeadHome(0.0f).speed == 0.0f);
}
