/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// S37 Arachnid commander parity and rejection cases from scripts/ara_cmd_x.lua.
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitAnim/AraCommander.h"
#include "Game/KT1/Test/KT1Test.h"

namespace Ara = KT1::Core::UnitAnim::AraCommander;

KT1_CASE("ANM-ARA-01", "gait retains velocity phase and wraps heading at the signed seam") {
	Ara::Gait s;
	auto pose = Ara::StepGait(s, false, 0, 32767, 30, 1, 1);
	KT1_CHECK(!pose.turn && pose.weight == 0);
	pose = Ara::StepGait(s, false, 0, -32768, 30, 1, 1);
	KT1_CHECK(!pose.turn && pose.weight == 0); // one wrapped heading unit is below turn threshold at 30 Hz
	pose = Ara::StepGait(s, false, 0, -32600, 30, 1, 1);
	KT1_CHECK(pose.turn && pose.weight == 0.125f);
	const float heldTurn = s.turnPhase;
	pose = Ara::StepGait(s, true, 0.1f, -32600, 30, 1, 1);
	KT1_CHECK(!pose.turn && pose.weight == 0.125f && s.turnPhase == heldTurn);
	KT1_CHECK(std::abs(pose.phase - 1.0f / 30.0f) < 1e-6f);
	for (int i = 0; i < 7; ++i)
		pose = Ara::StepGait(s, true, 0.1f, -32600, 30, 1, 1);
	KT1_CHECK(!pose.turn && pose.weight == 1.0f);
	for (int i = 0; i < 8; ++i)
		pose = Ara::StepGait(s, true, 0.0f, -32600, 30, 1, 1);
	KT1_CHECK(!pose.turn && pose.weight == 0);
	const Ara::Key keys[] = {{0, -6}, {0.2f, 6}, {1, -6}};
	KT1_CHECK_EQ(Ara::Sample(keys, 0), -6.0f);
	KT1_CHECK_EQ(Ara::Sample(keys, 0.1f), 0.0f);
	KT1_CHECK_EQ(Ara::Sample(keys, 1.1f), -6.0f);
}

KT1_CASE("ANM-ARA-06", "authored travel advances and reverses across the signed heading seam") {
	Ara::Gait gait;
	const auto step = [&](bool moving, float speed, int heading) {
		return Ara::StepGait(gait, moving, speed, heading, 30, 1.8f, 1.2f, 8.4f, 24 * Ara::RADIANS);
	};
	step(false, 0, 32700);
	step(false, 0, -32580);
	const float advance = 256.0f / 65536 * 360 / 24 * 1.2f;
	KT1_CHECK(std::abs(gait.turnPhase - advance) < 1e-5f);
	step(false, 0, 32444);
	KT1_CHECK(std::abs(gait.turnPhase - (1.2f - advance)) < 1e-5f);
	step(true, 0.84f, 32444);
	KT1_CHECK(std::abs(gait.walkPhase - 0.18f) < 1e-5f);
}

KT1_CASE("ANM-ARA-09", "with the unit's own stride a walk cycle takes the original's time at full speed, and a turn cycle its own length") {
	constexpr int FPS = 30;
	constexpr float SPEED = 13.6f / FPS, STRIDE = 18.75f, WALK_S = 1.8f, TURN_S = 1.2f, RATE = 546.133f;   // T0-LAND-CMD-X
	const auto cycles = [&](float stride, float turn, float speed, int headings, int frames) {
		Ara::Gait gait;
		float walked = 0, turned = 0;
		Ara::StepGait(gait, false, 0, 0, FPS, WALK_S, TURN_S, stride, turn);
		for (int i = 1; i <= frames; ++i) {
			const float w = gait.walkPhase, t = gait.turnPhase;
			Ara::StepGait(gait, speed > 0, speed, (i * headings) & 65535, FPS, WALK_S, TURN_S, stride, turn);
			walked += std::fmod(gait.walkPhase - w + WALK_S, WALK_S) / WALK_S;
			turned += std::fmod(gait.turnPhase - t + TURN_S, TURN_S) / TURN_S;
		}
		return speed > 0 ? walked : turned;
	};
	const float full = Ara::TurnCycle(RATE, FPS, TURN_S);
	KT1_CHECK(std::abs(full - 108 * Ara::RADIANS) < 1e-2f);                          // 90 degrees a second for 1.2 s
	KT1_CHECK(std::abs(cycles(STRIDE, full, SPEED, 0, 300) - 10 / 1.379f) < 0.05f);  // PARITY: URL0001, 2.0 s clip at rate 1.45
	KT1_CHECK(cycles(2.4470337f, 24 * Ara::RADIANS, SPEED, 0, 300) > 50);            // what the clip's own travel gave: 5.6 a second
	KT1_CHECK(std::abs(cycles(STRIDE, full, SPEED / 2, 0, 300) - 5 / 1.379f) < 0.05f);   // half the speed, half the pace
	KT1_CHECK(std::abs(cycles(STRIDE, full, 0, 546, 300) - 10 / TURN_S) < 0.1f);
}

KT1_CASE("ANM-ARA-SAVE", "an armed special shot keeps its remaining launch delay through a save") {
	namespace Save = KT1::Core::Registry;
	struct Out { Save::Writer& w; void I(int v) { w.I32(v); } };
	struct In { Save::Reader& r; void I(int& v) { v = r.I32(); } };
	const auto reload = [&testCase](Ara::Charge from) {
		Save::Writer w;
		Out out{w};
		Ara::Walk(out, from);
		Save::Reader r(w.Bytes());
		In in{r};
		Ara::Charge to{99, 99};
		Ara::Walk(in, to);
		KT1_CHECK(r.Ok() && r.AtEnd());
		return to;
	};
	Ara::ShotInput ready;
	ready.energy = 100;
	Ara::Charge s;
	KT1_CHECK(Ara::AimShot(s, ready, 100, 12, 3) && Ara::AimShot(s, ready, 100, 14, 3));
	Ara::Charge t = reload(s);
	KT1_CHECK(t.armedAt == 12 && t.lastAim == 14);
	KT1_CHECK(Ara::BlockShot(t, ready, 100, 17, 6));    // the delay runs from the arming before the save
	KT1_CHECK(!Ara::BlockShot(t, ready, 100, 18, 6));
	KT1_CHECK(Ara::AimShot(t, ready, 100, 16, 3) && t.armedAt == 12);    // aiming on does not arm it again
	KT1_CHECK(!Ara::BlockShot({}, ready, 100, 17, 6));  // a lost charge would let it go at once
	t = reload({});
	KT1_CHECK(t.armedAt == -1 && t.lastAim == -1);
}

KT1_CASE("ANM-ARA-02", "gun tracks work but blocks shots, verifies horizontal range and mechanical elevation") {
	Ara::GunInput in;
	KT1_CHECK(!Ara::Working(false, true, true));
	KT1_CHECK(Ara::Working(false, false, true) && Ara::Working(true, true, false));
	KT1_CHECK(Ara::AimGun(in) == Ara::GunAim::Aim);
	KT1_CHECK(!Ara::BlockGun(in, false, 0, 0, 8, 40));
	KT1_CHECK(Ara::BlockGun(in, true, 0, 0, 8, 40));
	KT1_CHECK(!Ara::BlockGun(in, true, 0, 8, 8, 40));
	KT1_CHECK(!Ara::BlockGun(in, true, 24, 32, 8, 40));
	KT1_CHECK(Ara::BlockGun(in, true, 24, 33, 8, 40));
	in.holdFire = true;
	KT1_CHECK(Ara::AimGun(in) == Ara::GunAim::Aim);
	KT1_CHECK(Ara::BlockGun(in, false, 0, 0, 8, 40));
	for (bool Ara::GunInput::* gate : {&Ara::GunInput::manualFire, &Ara::GunInput::arriving}) {
		in = {};
		in.*gate = true;
		KT1_CHECK(Ara::AimGun(in) == Ara::GunAim::Reject);
		KT1_CHECK(Ara::BlockGun(in, false, 0, 0, 8, 40));
	}
	in.working = true;
	KT1_CHECK(Ara::AimGun(in) == Ara::GunAim::TrackWork);
	KT1_CHECK(Ara::BlockGun(in, false, 0, 0, 8, 40));
	KT1_CHECK_EQ(Ara::BarrelPitch(Ara::PITCH_MAX + 1), -Ara::PITCH_MAX);
	KT1_CHECK_EQ(Ara::BarrelPitch(Ara::PITCH_MIN - 1), -Ara::PITCH_MIN);
	KT1_CHECK(Ara::GunPitchReady(Ara::PITCH_MAX + 0.0009f));
	KT1_CHECK(!Ara::GunPitchReady(Ara::PITCH_MIN - 0.0011f));
	// a tank 4 map units in front, from the gun's pivot: about 11 degrees down
	KT1_CHECK(Ara::GunPitchReady(std::atan2(1.8f - 8.3f, 32.0f)));
}

KT1_CASE("ANM-ARA-03", "special aim arms at the energy threshold and a 31-frame gap starts a fresh charge") {
	constexpr int rearmGapFrames = 30; // Matches the fixed frame count of the legacy script.
	Ara::Charge charge;
	Ara::ShotInput in{.energy = 100};
	for (bool Ara::ShotInput::* gate : {&Ara::ShotInput::building, &Ara::ShotInput::upgrading,
		&Ara::ShotInput::submerged, &Ara::ShotInput::arriving}) {
		in.*gate = true;
		KT1_CHECK(!Ara::AimShot(charge, in, 100, 10, rearmGapFrames));
		in.energy = 99;
		KT1_CHECK(!Ara::AimShot(charge, in, 100, 10, rearmGapFrames));   // short of energy as well: still no aim
		in.energy = 100;
		KT1_CHECK(Ara::BlockShot(charge, in, 100, 10, 6));
		in.*gate = false;
	}
	in.energy = 99;
	KT1_CHECK(Ara::AimShot(charge, in, 100, 11, rearmGapFrames));    // it aims without arming (OverchargeWeapon.lua:171-206)
	KT1_CHECK(Ara::BlockShot(charge, in, 100, 11, 6));               // and does not fire
	KT1_CHECK_EQ(charge.armedAt, -1);
	KT1_CHECK_EQ(charge.lastAim, -1);
	in.energy = 100;
	KT1_CHECK(!Ara::BlockShot(charge, in, 100, 12, 6)); // BlockShot does not create an arm
	KT1_CHECK(Ara::AimShot(charge, in, 100, 12, rearmGapFrames));
	KT1_CHECK(Ara::BlockShot(charge, in, 100, 17, 6));
	KT1_CHECK(!Ara::BlockShot(charge, in, 100, 18, 6));
	KT1_CHECK(Ara::AimShot(charge, in, 100, 42, rearmGapFrames));
	KT1_CHECK_EQ(charge.armedAt, 12);
	KT1_CHECK(Ara::AimShot(charge, in, 100, 73, rearmGapFrames));
	KT1_CHECK_EQ(charge.armedAt, 73);
	KT1_CHECK(Ara::BlockShot(charge, in, 100, 73, 6));
	charge.armedAt = -1; // FireWeapon2 consumes the charge
	KT1_CHECK(Ara::AimShot(charge, in, 100, 74, rearmGapFrames));
	KT1_CHECK_EQ(charge.armedAt, 74);
}

KT1_RATE_CASE("ANM-ARA-REARM", "the overcharge arms anew after more than a second without an aim, at any rate") {
	const int sps = testCase.StepsPerSecond();
	Ara::ShotInput in{.energy = 100};
	Ara::Charge charge;
	KT1_CHECK(Ara::AimShot(charge, in, 100, 0, Ara::RearmSteps()));
	KT1_CHECK(Ara::AimShot(charge, in, 100, sps, Ara::RearmSteps()) && charge.armedAt == 0);
	KT1_CHECK(Ara::AimShot(charge, in, 100, 2 * sps + 1, Ara::RearmSteps()) && charge.armedAt == 2 * sps + 1);
}

KT1_CASE("ANM-ARA-04", "recoil and the flash and death sleeps retain Lua's sim-rate rounding") {
	KT1_CHECK_EQ(Ara::RecoilDistance(1), 2 * Ara::RecoilDistance(0));
	KT1_CHECK_EQ(Ara::SleepFrames(Ara::FLASH_MS, 30), 2);
	KT1_CHECK_EQ(Ara::SleepFrames(Ara::FLASH_MS, 10), 1);
	KT1_CHECK_EQ(Ara::SleepFrames(0, 30), 1);
	KT1_CHECK_EQ(Ara::DeathMillis(0.5f, 0.2f, 0.75f), 650);
	KT1_CHECK_EQ(Ara::SleepFrames(Ara::DeathMillis(0.5f, 0.2f, 0.75f), 30), 19);
	KT1_CHECK_EQ(Ara::SleepFrames(Ara::DeathMillis(0.5f, 0.2f, 0.75f), 10), 6);
}

KT1_CASE("ANM-ARA-07", "the chest beam turns on its own mount, 30 degrees each way of the torso, and is ready within 1 degree") {
	constexpr float R = Ara::RADIANS;
	const auto after = [](int frames, float heading, float torso) {
		Ara::Mount m;
		for (int i = 0; i < frames; ++i) m = Ara::StepLaser(m, heading, 0, torso, 30);
		return m;
	};
	// 20 degrees at 110 a second: 5.18 frames to within a degree
	KT1_CHECK(!Ara::LaserReady(after(5, 20 * R, 0), 20 * R, 0, 0));
	KT1_CHECK(Ara::LaserReady(after(6, 20 * R, 0), 20 * R, 0, 0));
	// outside the arc: held at its edge, never ready, until the torso comes round
	const auto edge = after(60, 40 * R, 0);
	KT1_CHECK(std::abs(edge.yaw - Ara::LASER_YAW_HALF) < 1e-5f);
	KT1_CHECK(!Ara::LaserReady(edge, 40 * R, 0, 0));
	KT1_CHECK(Ara::LaserReady(after(60, 40 * R, 15 * R), 40 * R, 0, 15 * R));
	// a torso turned away takes the beam off its target
	KT1_CHECK(!Ara::LaserReady(after(60, 0, 0), 0, 0, 5 * R));
	// torso and target on either side of the seam behind the hull
	KT1_CHECK(Ara::LaserReady(after(60, -175 * R, 175 * R), -175 * R, 0, 175 * R));
	// elevation, and its limit
	Ara::Mount up;
	for (int i = 0; i < 60; ++i) up = Ara::StepLaser(up, 0, 85 * R, 0, 30);
	KT1_CHECK(!Ara::LaserReady(up, 0, 85 * R, 0) && Ara::LaserReady(up, 0, 80 * R, 0));
	// a target crossing at 30 degrees a second stays inside the tolerance
	Ara::Mount m;
	bool held = true;
	for (int i = 1; i <= 25; ++i) {
		m = Ara::StepLaser(m, i * R, 0, 0, 30);
		held = held && Ara::LaserReady(m, i * R, 0, 0);
	}
	KT1_CHECK(held);
}

KT1_CASE("ANM-ARA-08", "the special shot pitches at the Arachnid's own rate where the config gives one, else at the shared one") {
	constexpr float SHARED = 30 * Ara::RADIANS, OWN = 90 * Ara::RADIANS;   // UEL0001_unit.bp:860, URL0001_unit.bp:830
	KT1_CHECK_EQ(Ara::ShotPitchRate(OWN, SHARED), OWN);
	KT1_CHECK_EQ(Ara::ShotPitchRate(std::nullopt, SHARED), SHARED);
}
KT1_CASE("ANM-ARA-05", "retired marked packages require native ownership and legacy packages honor overrides") {
	const std::optional<std::string_view> omitted, off{"0"}, on{"1"}, empty{""};
	KT1_CHECK(!Ara::SelectNative(omitted, false, true));
	KT1_CHECK(!Ara::SelectNative(off, false, true));
	KT1_CHECK(Ara::SelectNative(on, false, true));
	KT1_CHECK(Ara::SelectNative(omitted, true, true));
	KT1_CHECK(!Ara::SelectNative(off, true, true));
	KT1_CHECK(Ara::SelectNative(on, true, true));
	KT1_CHECK(!Ara::SelectNative(empty, true, true));
	KT1_CHECK(Ara::SelectNative(omitted, true, false));
	KT1_CHECK(Ara::SelectNative(off, true, false));
	KT1_CHECK(Ara::SelectNative(on, true, false));
	KT1_CHECK(Ara::SelectNative(empty, true, false));
	KT1_CHECK(!Ara::SelectNative(omitted, false, false));
	KT1_CHECK(!Ara::SelectNative(off, false, false));
	KT1_CHECK(Ara::SelectNative(on, false, false));
}
