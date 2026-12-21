/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/UnitScript/CraneBattery.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>
#include <string_view>

namespace Crane = KT1::Core::UnitScript::CraneBattery;

KT1_CASE("UNITSCRIPT-CRANE-RIG", "only a complete paired launcher enables the Crane linkage") {
	const auto find = [](std::string_view omit) {
		return Crane::Bind([&](std::string_view name) { return name == omit ? -1 : 7; });
	};
	KT1_CHECK(find("").Active());
	for (auto missing : {"barrel1", "muzzle1", "muzzle1b", "glow1", "glow1b", "lid1", "lid1b",
	                     "lift1", "stage1", "rod1", "lift2", "stage2", "rod2"})
		KT1_CHECK(!find(missing).Active());
}

KT1_CASE("UNITSCRIPT-CRANE-SHOT", "two salvos, interrupted burst, repeated queries and saved shot count") {
	KT1::Core::UnitScript::ShotState s;
	KT1_CHECK_EQ(Crane::Tube(s.shots), 0);
	for (const int expected : {0, 1, 0, 1, 0}) {
		++s.shots;
		KT1_CHECK_EQ(Crane::Tube(s.shots), expected);
		KT1_CHECK_EQ(Crane::Tube(s.shots), expected);
	}
	auto resumed = s; // no Shot callback for the lost second round
	KT1_CHECK_EQ(Crane::Tube(++resumed.shots), 1);
	KT1_CHECK_EQ(Crane::Tube(++resumed.shots), 0);
}

KT1_CASE("UNITSCRIPT-CRANE-LIFT", "two equal strokes place each rod end on the rotating pin through lift and return") {
	KT1_CHECK(std::abs(Crane::LaunchPitch(0) - 2 * std::atan(2.0f / 4.4f)) < 1e-6f);
	KT1_CHECK_EQ(Crane::LaunchPitch(1.5f), Crane::MAX_PITCH);
	KT1_CHECK_EQ(Crane::LaunchPitch(1.0f), 1.0f);
	for (int step = 0; step <= 1400; ++step) {
		const float pitch = Crane::MAX_PITCH * float(700 - std::abs(700 - step)) / 700;
		const auto pose = Crane::Hydraulics(std::sin(pitch), std::cos(pitch),
			[](float v) { return std::sqrt(v); }, [](float y, float z) { return std::atan2(y, z); });
		const float y = 0.291f + 2 * pose.y, z = 1.68f + 2 * pose.z;
		const float sn = std::sin(pose.rotation), cs = std::cos(pose.rotation);
		const float pinY = 3.55f - 0.87f * std::cos(pitch) + 2.73f * std::sin(pitch);
		const float pinZ = -5.39f + 0.87f * std::sin(pitch) + 2.73f * std::cos(pitch);
		KT1_CHECK(std::abs(2.389f + y * cs - z * sn - pinY) < 0.00001f);
		KT1_CHECK(std::abs(-4.34f + y * sn + z * cs - pinZ) < 0.00001f);
	}
}
