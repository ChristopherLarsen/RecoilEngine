/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/UnitScript/SonarBall.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>

namespace Ball = KT1::Core::UnitScript::SonarBall;

KT1_CASE("UNITSCRIPT-SONAR-BALL", "the sonar ball rises eased under way, sinks when the ship stops and turns back half way") {
	constexpr float DT = 1.0f / 30;
	const auto step = [](float y, bool underWay) { return Ball::Step([](float v) { return std::sqrt(v); }, y, underWay, DT); };
	KT1_CHECK_EQ(step(0, false), 0.0f);            // at rest it stays
	KT1_CHECK_EQ(step(Ball::RISE, true), Ball::RISE);
	for (const bool up : {true, false}) {
		const float from = up ? 0.0f : Ball::RISE, to = up ? Ball::RISE : 0.0f;
		float y = from, first = 0, fastest = 0, last = 0;
		int steps = 0;
		for (; y != to && steps < 300; ++steps) {
			const float next = step(y, up), way = up ? next - y : y - next;
			KT1_CHECK(way > 0 && next >= 0 && next <= Ball::RISE);
			if (steps == 0) first = way;
			fastest = std::fmax(fastest, way);
			last = way;
			y = next;
		}
		KT1_CHECK_EQ(y, to);                       // it gets there, in about the time stated
		KT1_CHECK(std::fabs(steps * DT - Ball::SECONDS) < 0.4f);
		KT1_CHECK(first < fastest / 4 && last < fastest / 4);   // slow at both ends
	}
	float y = 0;
	for (int i = 0; i < 25; ++i) y = step(y, true);
	KT1_CHECK(y > 0.2f && y < Ball::RISE - 0.2f);
	KT1_CHECK(step(y, false) < y);                 // stopped half way: back from there, no jump
	KT1_CHECK(y - step(y, false) < 0.15f);
}
