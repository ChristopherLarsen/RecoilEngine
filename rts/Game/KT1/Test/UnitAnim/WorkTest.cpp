/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the work state of scripts/pm/work.lua WorkState and the saved work block.

#include <cmath>
#include <string>

#include "Game/KT1/Core/UnitAnim/FoldArm.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Core/UnitAnim/Work.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
struct StdMaths {
	float Sin(float v) const { return std::sin(v); }
	float Cos(float v) const { return std::cos(v); }
	float Asin(float v) const { return std::asin(v); }
	float Atan2(float y, float x) const { return std::atan2(y, x); }
};
}

KT1_CASE("ANM-WORK-01", "a new target is active for 0.35 s; a moving value keeps it active; a still one pauses; none is idle") {
	WorkTrack w;
	KT1_CHECK_EQ(Work::Step(w, false, false, 0, false, 0, 1, 0.0f), (int)WK_IDLE);
	KT1_CHECK_EQ(Work::Step(w, true, false, 7, true, 0.5f, 1, 1.0f), (int)WK_ACTIVE);
	KT1_CHECK_EQ(Work::Step(w, true, false, 7, true, 0.5f, 1, 1.3f), (int)WK_ACTIVE);
	KT1_CHECK_EQ(Work::Step(w, true, false, 7, true, 0.5f, 1, 1.4f), (int)WK_PAUSED);
	KT1_CHECK_EQ(Work::Step(w, true, false, 7, true, 0.6f, 1, 1.5f), (int)WK_ACTIVE);
	KT1_CHECK(w.hasChange && w.lastChange == 1.5f);
	KT1_CHECK_EQ(Work::Step(w, false, false, 0, false, 0, 1, 1.6f), (int)WK_IDLE);
	// The timestamp remains available for serialization, but the next order cannot borrow its active window.
	KT1_CHECK(!w.hasKey && !w.hasVal && !w.hasChange && w.lastChange == 1.5f);
	KT1_CHECK_EQ(Work::Step(w, true, true, 0, false, 0, 0, 1.7f), (int)WK_PAUSED);
}

KT1_CASE("ANM-WORK-02", "no value: build power above 0.001 counts as moving; a nil key equals a nil last key") {
	WorkTrack w;
	KT1_CHECK_EQ(Work::Step(w, true, true, 0, false, 0, 0, 2.0f), (int)WK_PAUSED);   // nil == nil: no new target, bp 0, no change yet
	KT1_CHECK_EQ(Work::Step(w, true, true, 0, false, 0, 0.5f, 3.0f), (int)WK_ACTIVE);
	KT1_CHECK_EQ(Work::Step(w, true, false, 4, false, 0, 0, 5.0f), (int)WK_ACTIVE);   // a new key
	KT1_CHECK_EQ(Work::Step(w, true, false, 4, true, 1, 0, 5.5f), (int)WK_PAUSED);    // a value now but none before: no change
}

KT1_CASE("ANM-WORK-READING", "a held repair begins reporting progress after the order acquired its target") {
	WorkTrack w;
	KT1_CHECK(Work::Step(w, true, false, 4, false, 0, 0, 0) == WK_ACTIVE);
	KT1_CHECK(Work::Step(w, true, false, 4, true, 1, 0, 1) == WK_PAUSED);
	KT1_CHECK(Work::Step(w, true, false, 4, true, 2, 0, 2) == WK_ACTIVE);
	KT1_CHECK(Work::Step(w, false, true, 0, false, 0, 0, 2) == WK_IDLE);
	KT1_CHECK(Work::Step(w, true, true, 0, false, 0, 0, 2) == WK_PAUSED);
}

KT1_CASE("ANM-BUILDER-ARC", "dual arm sweep stays inside each axis and reports actual alignment") {
	const auto pose = Work::ArmPose(0.5f, -0.25f, 0.125f, 0.125f, {0.5f, 0.25f});
	KT1_CHECK(pose.yaw == 0.5f && pose.secondYaw == 0.375f);
	KT1_CHECK(pose.pitch == -0.125f && pose.secondPitch == -0.25f);
	const float sweep = Work::TRACK_WEAVE_DEG * Work::ARM_PI / 180.0f;
	KT1_CHECK(Work::ArmAligned(sweep, sweep * 0.5f));
	KT1_CHECK(!Work::ArmAligned(Work::AIM_TOLERANCE, 0.0f));
	KT1_CHECK(Work::ArmPose(0, Work::ARM_PI, 0, 0).pitch == Work::ARM_PI * 0.5f);
}

KT1_CASE("ANM-BUILDER-ARMS", "22-017 two arms sweep about the same target and hold on pause") {
	const auto active = Work::ArmPose(1.0f, -0.5f, 0.125f, 0.25f);
	KT1_CHECK(active.yaw == 1.125f && active.secondYaw == 0.875f);
	KT1_CHECK(active.pitch == -0.25f && active.secondPitch == -0.75f);
	const auto still = Work::ArmPose(1.0f, -0.5f, 0.0f, 0.0f);
	KT1_CHECK(still.yaw == still.secondYaw && still.pitch == still.secondPitch);
}

KT1_CASE("ANM-FACTORY-RELEASE", "22-004 a release ends with its hold or when the next product takes the pad") {
	WorkTrack w;
	w.hasRel = true; w.relT0 = 140;
	KT1_CHECK(Work::ReleaseActive(w, 157, 18));
	KT1_CHECK(!Work::ReleaseActive(w, 158, 18) && !w.hasRel);
	w.hasRel = true; w.relT0 = 170; w.hasProduct = true;
	KT1_CHECK(!Work::ReleaseActive(w, 171, 18) && !w.hasRel);
}

KT1_CASE("ANM-WORK-03", "a work block in the saved part reads back the same; version 5 has none") {
	Saved a;
	WorkSaved m;
	m.armYaw = 3; m.kind = WKD_PAD; m.prel = true; m.h = 9;
	m.w.hasKey = true; m.w.key = 12; m.w.hasRel = true; m.w.relT0 = 300; m.w.prodYaw = 1.25f; m.w.state = WK_PAUSED;
	a.workIds = {12, 30};
	a.works = {m, WorkSaved()};
	KT1::Core::Registry::Writer w;
	Save(a, w);
	KT1::Core::Registry::Reader rd(w.Bytes());
	Saved b;
	KT1_CHECK(Load(b, rd, 100, SAVE_VERSION) && rd.AtEnd());
	KT1_CHECK(b.workIds == a.workIds && b.works[0].armYaw == 3 && b.works[0].kind == WKD_PAD && b.works[0].prel);
	KT1_CHECK(b.works[0].w.key == 12 && b.works[0].w.relT0 == 300 && b.works[0].w.prodYaw == 1.25f && b.works[0].w.state == WK_PAUSED);
	KT1::Core::Registry::Writer w2;
	Save(b, w2);
	KT1_CHECK(w2.Bytes() == w.Bytes());
	Saved none;
	KT1::Core::Registry::Writer w1;
	Save(none, w1);
	const std::string v5 = w1.Bytes().substr(0, w1.Bytes().size() - 4);   // without the work count
	KT1::Core::Registry::Reader r5(v5);
	Saved c5;
	KT1_CHECK(Load(c5, r5, 100, 5) && r5.AtEnd() && c5.workIds.empty());
}

KT1_CASE("ANM-HATCHERY-ARC", "Hatchery clamps both axes after the work sweep and preserves tighter stops") {
	const auto limits = Work::HatcheryLimits();
	const float stop = Work::ARM_PI / 36.0f;
	for (float sign: {-1.0f, 1.0f}) {
		const auto pose = Work::ArmPose(sign * Work::ARM_PI, -sign, sign, -sign, limits);
		KT1_CHECK(std::fabs(pose.yaw - sign * stop) < 0.000001f);
		KT1_CHECK(std::fabs(pose.pitch + sign * stop) < 0.000001f);
	}
	const auto sweep = Work::ArmPose(0, 0, 0.04f, -0.03f, limits);
	KT1_CHECK_EQ(sweep.yaw, 0.04f);
	KT1_CHECK_EQ(sweep.pitch, -0.03f);
	KT1_CHECK_EQ(Work::HatcheryLimits({0.01f, 0}).yaw, 0.01f);
	KT1_CHECK_EQ(Work::HatcheryLimits({0.01f, 0}).pitch, 0.0f);
}

KT1_CASE("ANM-HATCHERY-SWEEP", "both arms sweep whichever way the factory faces, and stay inside their stops") {
	const auto limits = Work::HatcheryLimits();
	const float sweep = Work::TRACK_WEAVE_DEG * Work::ARM_PI / 180.0f;
	for (const float facing : {0.0f, 0.5f, 1.0f, -0.5f}) {
		const float yaw = Work::SweepBase(facing * Work::ARM_PI, sweep, limits.yaw);
		const auto left = Work::ArmPose(yaw, 0, sweep, 0, limits), right = Work::ArmPose(yaw, 0, -sweep, 0, limits);
		KT1_CHECK(std::fabs(left.yaw - right.yaw - 2 * sweep) < 0.00001f);
		KT1_CHECK(std::fabs(left.secondYaw - right.secondYaw + 2 * sweep) < 0.00001f);
		for (const float v : {left.yaw, right.yaw, left.secondYaw, right.secondYaw}) KT1_CHECK(std::fabs(v) <= limits.yaw);
	}
	KT1_CHECK_EQ(Work::SweepBase(1, 2, 1), 0.0f);   // a sweep wider than the stop: from the middle
}

KT1_RATE_CASE("ANM-FOLD-ARM-TIME", "the third arm opens in its clip's time and is folded within 0.2 s of the product's last step, from any point of the swing") {
	const float fps = testCase.StepsPerSecond();
	FoldArm::Track t;
	int steps = 0;
	for (; t.open < 1; ++steps) {
		KT1_CHECK_EQ(t.phase, 0.0f);
		FoldArm::Step(t, true, true, 0.1f, fps);
		if (steps > 10 * fps) break;
	}
	KT1_CHECK(std::fabs(steps / fps - FoldArm::OPEN_S) < 1.5f / fps);
	const float before = t.phase;
	FoldArm::Step(t, true, false, 0.1f, fps);
	KT1_CHECK(t.phase == before && t.open == 1.0f);   // paused: it waits open
	for (int i = 0; i < 25; ++i) FoldArm::Step(t, true, true, 0.1f, fps);
	KT1_CHECK(t.phase > before);
	const FoldArm::Track saved = t;
	for (steps = 0; t.open > 0 && steps <= fps; ++steps) FoldArm::Step(t, false, false, 0.1f, fps);
	KT1_CHECK(steps <= std::ceil(0.2f * fps));
	KT1_CHECK_EQ(t.phase, 0.0f);
	// folding again from a half fold goes on from there
	FoldArm::Track half = saved;
	FoldArm::Step(half, false, false, 0.1f, fps);
	FoldArm::Track loaded{half.open, half.phase};
	FoldArm::Step(half, false, false, 0.1f, fps);
	FoldArm::Step(loaded, false, false, 0.1f, fps);
	KT1_CHECK(half.open == loaded.open && half.phase == loaded.phase);
}

KT1_CASE("ANM-FOLD-ARM-HINGE", "the piece angles make the turn about the slanted hinge, in the engine's yaw, pitch, roll order") {
	const StdMaths m;
	for (float deg = -45; deg <= 45; deg += 1.5f) {
		const float half = deg * FoldArm::RAD * 0.5f;
		const auto a = FoldArm::Hinge(deg * FoldArm::RAD, m);
		// CQuaternion::FromEulerYPR
		const float sp = std::sin(a.x / 2), cp = std::cos(a.x / 2), sy = std::sin(a.y / 2), cy = std::cos(a.y / 2), sr = std::sin(a.z / 2), cr = std::cos(a.z / 2);
		KT1_CHECK(std::fabs(cr * cy * sp + cp * sr * sy - FoldArm::HINGE_X * std::sin(half)) < 0.0001f);
		KT1_CHECK(std::fabs(cp * cr * sy - cy * sp * sr) < 0.0001f);
		KT1_CHECK(std::fabs(cp * cy * sr - cr * sp * sy - FoldArm::HINGE_Z * std::sin(half)) < 0.0001f);
		KT1_CHECK(std::fabs(cp * cr * cy + sp * sr * sy - std::cos(half)) < 0.0001f);
	}
	for (int k = 0; k < FoldArm::N_PIECE; ++k) {
		const auto rest = FoldArm::Pose({0, 1}, k, m);
		KT1_CHECK(rest.x == 0 && rest.y == 0 && rest.z == 0);   // folded: the model's own pose
	}
	const auto yaw = FoldArm::Pose({1, FoldArm::PI / 2}, FoldArm::YAW, m);
	KT1_CHECK(yaw.x == 0 && yaw.z == 0 && std::fabs(yaw.y - 7 * FoldArm::RAD) < 0.00001f);
}

KT1_RATE_CASE("ANM-WORK-BUILD-S", "a build cycle lasts the unit's own a_build_s; without one the shared rates stay") {
	const float fps = testCase.StepsPerSecond();
	KT1_CHECK(std::fabs(Work::WeaveRate(0, fps) * fps - 1.5f) < 0.0001f);   // radians a second, at both rates
	KT1_CHECK_EQ(Work::CycleSpeed(0), Work::WCYC_SPEED);
	for (const float secs : {1.5f, 3.333f, 14.367f}) {
		// one build clip is one full weave of the arm and one full turn of the spinner
		KT1_CHECK(std::fabs(Work::WeaveRate(secs, fps) * secs * fps - 2 * Work::ARM_PI) < 0.0001f);
		KT1_CHECK(std::fabs(Work::CycleSpeed(secs) * secs - 2 * Work::ARM_PI) < 0.0001f);
	}
}
