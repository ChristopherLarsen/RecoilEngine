/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the work state of scripts/pm/work.lua WorkState and the saved work block.

#include <string>

#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Core/UnitAnim/Work.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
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

KT1_RATE_CASE("ANM-WORK-BUILD-S", "a build cycle lasts the unit's own a_build_s; without one the shared rates stay") {
	const float fps = testCase.StepsPerSecond();
	KT1_CHECK_EQ(Work::WeaveRate(0, fps), Work::WEAVE_RATE);
	KT1_CHECK_EQ(Work::CycleSpeed(0), Work::WCYC_SPEED);
	for (const float secs : {1.5f, 3.333f, 14.367f}) {
		// one build clip is one full weave of the arm and one full turn of the spinner
		KT1_CHECK(std::fabs(Work::WeaveRate(secs, fps) * secs * fps - 2 * Work::ARM_PI) < 0.0001f);
		KT1_CHECK(std::fabs(Work::CycleSpeed(secs) * secs - 2 * Work::ARM_PI) < 0.0001f);
	}
}
