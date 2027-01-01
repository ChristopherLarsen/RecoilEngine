/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases: the build arms of a factory (Core/UnitAnim/FactoryArm.h, and the clips that bring them out and home).
// The places are measured on the models; where a tool ends up is worked out as the engine turns a piece.

#include <cmath>

#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"
#include "Game/KT1/Core/UnitAnim/FactoryArm.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
namespace CP = ClipPlayer;

CP::Clip Arms(float from, float to, float seconds = 1.2f) {
	CP::Clip c;
	c.seconds = seconds;
	c.tracks.push_back({3, 1, true, {{0.0f, from}, {seconds, to}}});
	return c;
}
CP::Set HumanAir() {   // T1-FAC-AIR-A: the loop keeps the arm 81 degrees round
	CP::Set set;
	set.clips[CP::BUILD_LOOP] = Arms(81.0f, 81.0f, 4.0f);
	set.clips[CP::ARMS_DEPLOY] = Arms(0.0f, 81.0f);
	set.clips[CP::ARMS_STOW] = Arms(81.0f, 0.0f);
	return set;
}
} // namespace

KT1_CASE("ANM-FACTORY-ARM", "every arm of a factory turns to the pad from its own corner, clears the product and sweeps against its neighbour") {
	const auto atan2 = [](float y, float x) { return std::atan2(y, x); };
	// by the engine's own turn about y: +z goes towards +x
	const auto beside = [](const FactoryArm::Arm& a, float toolX, float toolZ, float padX, float padZ) {
		const float s = std::sin(a.turn), c = std::cos(a.turn), x = c * toolX + s * toolZ, z = c * toolZ - s * toolX;
		return std::fabs(std::atan2(x * padZ - z * padX, x * padX + z * padZ));
	};
	struct Place { float toolX, toolZ, padX, padZ; };
	for (const Place& p : {Place{-2.6f, 16.0f, 12.0f, 12.0f}, {2.6f, 16.0f, -12.0f, 12.0f}, {0, 9.0f, 0, 18.0f},   // T3-FAC-AIR-Y
	                       {0, 8.0f, -13.0f, 11.0f}, {0, -8.0f, 13.0f, -5.5f}, {0, -8.0f, -13.0f, -5.5f},           // T3-FAC-AIR-Z
	                       {4.9f, -1.0f, -14.0f, 14.0f}, {-1.0f, 4.9f, 14.0f, -14.0f}})                             // T2-FAC-LAND-Z
		KT1_CHECK(beside(FactoryArm::Of(1, 2, p.toolX, p.toolZ, p.padX, p.padZ, atan2), p.toolX, p.toolZ, p.padX, p.padZ) < 0.001f);
	// a turn about x lowers +z, so an arm ahead is lifted by a negative one and an arm behind by a positive one
	const FactoryArm::Arm ahead = FactoryArm::Of(1, 2, 0, 8, 0, 9, atan2), behind = FactoryArm::Of(1, 2, 0, -8, 0, -9, atan2);
	KT1_CHECK(ahead.lift == -FactoryArm::LIFT && behind.lift == FactoryArm::LIFT);
	KT1_CHECK(ahead.axis == 0 && behind.axis == 0);
	// one that reaches along x is lifted by a turn about z, which raises +x: the land factories of the Hadean
	const FactoryArm::Arm left = FactoryArm::Of(1, 2, 8, 0, 9, 0, atan2), right = FactoryArm::Of(1, 2, -8, 0, -9, 0, atan2);
	KT1_CHECK(left.axis == 2 && right.axis == 2 && left.lift == FactoryArm::LIFT && right.lift == -FactoryArm::LIFT);
	KT1_CHECK(FactoryArm::Of(1, 2, 2.3f, -0.5f, -15.3f, 15.3f, atan2).nod > ahead.nod);   // a short reach nods further
	KT1_CHECK(FactoryArm::NOD_SHORT < FactoryArm::LIFT);                                   // and never below its rest
	const FactoryArm::Pose a = FactoryArm::At(ahead, 0, true, 1.0f, -1.0f), b = FactoryArm::At(ahead, 1, true, 1.0f, -1.0f);
	KT1_CHECK(a.yaw == FactoryArm::SWEEP && b.yaw == -FactoryArm::SWEEP);
	const FactoryArm::Pose still = FactoryArm::At(ahead, 1, false, 1.0f, -1.0f);   // paused or stalled: over the pad, at rest there
	KT1_CHECK(still.yaw == ahead.turn && still.pitch == ahead.lift);
}

KT1_CASE("ANM-CLIP-ARMS-FIT", "a build loop away from rest plays only with the clips that lead to it and home") {
	KT1_CHECK(CP::ArmsFit(HumanAir()));
	CP::Set set = HumanAir();
	set.clips[CP::ARMS_STOW] = {};
	KT1_CHECK(!CP::ArmsFit(set));
	set = HumanAir();
	set.clips[CP::ARMS_DEPLOY] = Arms(0.0f, 60.0f);   // ends short of the loop
	KT1_CHECK(!CP::ArmsFit(set));
	set = HumanAir();
	set.clips[CP::ARMS_STOW] = Arms(81.0f, 20.0f);    // not home
	KT1_CHECK(!CP::ArmsFit(set));
	set = HumanAir();
	set.clips[CP::ARMS_DEPLOY].tracks[0].piece = 4;
	KT1_CHECK(!CP::ArmsFit(set));
}

KT1_RATE_CASE("ANM-CLIP-ARMS", "the arms go out, work, and come home from wherever the loop stood, without a jump") {
	const float step = 1.0f / testCase.StepsPerSecond();
	CP::Set set = HumanAir();
	set.clips[CP::BUILD_LOOP].tracks[0].keys = {{0.0f, 81.0f}, {2.0f, 91.0f}, {4.0f, 81.0f}};
	CP::Head h;
	float shown = 0, most = 0;
	int homeAt = -1;
	const int stopAt = static_cast<int>(3.2f / step + 0.5f), all = static_cast<int>(6.0f / step + 0.5f);
	bool worked = false;
	for (int i = 0; i < all; ++i) {
		const bool work = i < stopAt;
		const CP::Role role = CP::ArmsRole(h, set, work);
		if (role == CP::ARMS_STOW && h.role == CP::BUILD_LOOP) CP::StartFrom(h, role, set.clips[role], {shown});
		else if (role != h.role) CP::Start(h, role);
		const CP::Clip& clip = set.clips[role];
		if (role == CP::BUILD_LOOP) { CP::StepLoop(h, clip, step, true); worked = true; }
		else if (role == CP::ARMS_STOW || work || h.time > 0) CP::StepOnce(h, clip, step, role == CP::ARMS_STOW || work);
		const float now = CP::Shown(h, clip, 0, h.time);
		most = std::max(most, std::fabs(now - shown));
		shown = now;
		if (!work && homeAt < 0 && std::fabs(now) < 0.01f) homeAt = i;
	}
	KT1_CHECK(worked && homeAt > 0 && (homeAt - stopAt) * step < 1.4f && std::fabs(shown) < 0.01f);
	KT1_CHECK(most < 140.0f * step);   // 81 degrees in 1.2 s, and the fade
	// work that ends on the way out goes back the way it came
	CP::Start(h, CP::ArmsRole(CP::Head{}, set, true));
	KT1_CHECK(h.role == CP::ARMS_DEPLOY && CP::ArmsRole(h, set, false) == CP::ARMS_DEPLOY);
}
