/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): upgrade, sensor, spinners and dock cranes of scripts/pm/work.lua.

#include <vector>

#include <cmath>

#include "Game/KT1/Core/UnitAnim/Misc.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
}

KT1_CASE("ANM-STRUCTURE-UPGRADE", "22-006 built factories use their own upgrade progress") {
	KT1_CHECK_EQ(Misc::UpgradeProgress(true, 0.25f, 0.0f), 0.25f);
	KT1_CHECK_EQ(Misc::UpgradeProgress(false, 1.0f, 0.0f), 0.0f);
	KT1_CHECK_EQ(Misc::UpgradeProgress(false, 1.0f, 0.75f), 0.75f);
}

KT1_CASE("ANM-MISC-01", "upgrade piece rises progress * h * 0.5 at 8; sensor spins, stops, or sweeps only while on") {
	std::vector<MiscCall> c;
	Misc::Upgrade(5, 0.5f, 10, c);
	KT1_CHECK(c.size() == 1 && c[0].op == MSC_MOVE && c[0].axis == 1 && c[0].dest == 0.5f * 10 * 0.5f && c[0].speed == 8);
	c.clear(); Misc::Upgrade(-1, 0.5f, 10, c); KT1_CHECK(c.empty());
	Misc::Sensor(3, true, true, 1.0f, 0, c);
	KT1_CHECK(c.size() == 1 && c[0].op == MSC_SPIN && c[0].dest == 1.0f && c[0].speed == 2);
	c.clear(); Misc::Sensor(3, true, false, 1.0f, 0, c);
	KT1_CHECK(c.size() == 1 && c[0].op == MSC_STOP_SPIN && c[0].speed == 2);
	c.clear(); Misc::Sensor(3, false, false, 1.0f, 0.4f, c); KT1_CHECK(c.empty());
	Misc::Sensor(3, false, true, 1.0f, 0.4f, c);
	KT1_CHECK(c.size() == 1 && c[0].op == MSC_TURN && c[0].dest == 0.4f && c[0].speed == 3);
}

KT1_CASE("ANM-MISC-02", "spinners issue on a change only, the first tick always; a missing piece is skipped") {
	int32_t st = -1;
	const std::vector<int32_t> p = {2, -1, 4}, ax = {1, 0, 2};
	const std::vector<float> r = {1.5f, 2, 3};
	std::vector<MiscCall> c;
	Misc::Spinners(st, false, p, ax, r, c);
	KT1_CHECK(c.size() == 2 && c[0].op == MSC_STOP_SPIN && c[1].piece == 4 && c[1].axis == 2 && st == 0);
	c.clear(); Misc::Spinners(st, false, p, ax, r, c); KT1_CHECK(c.empty());
	Misc::Spinners(st, true, p, ax, r, c);
	KT1_CHECK(c.size() == 2 && c[0].op == MSC_SPIN && c[0].dest == 1.5f && c[1].dest == 3 && st == 1);
}

KT1_CASE("ANM-MISC-03", "cranes: a busy slot turns out with the weave and droops by its side's axis and sign; idle ones rest") {
	const int32_t yaw[4] = {10, 11, -1, 13}, arm[4] = {20, 21, 22, 23};
	const Misc::CraneRad r{-0.8f, 0.1f, 0.2f, 0.4f, 0.5f};
	std::vector<MiscCall> c;
	Misc::Cranes(yaw, arm, 0b1011u, 0.5f, r, c);
	KT1_CHECK_EQ(c.size(), size_t(6));
	KT1_CHECK(c[0].piece == 10 && c[0].dest == -0.8f + 0.1f * 0.5f && c[0].speed == 0.4f);
	KT1_CHECK(c[1].piece == 20 && c[1].axis == 0 && c[1].dest == 0.2f && c[1].speed == 0.5f);
	KT1_CHECK(c[3].piece == 21 && c[3].axis == 2 && c[3].dest == -0.2f);
	KT1_CHECK(c[5].piece == 23 && c[5].axis == 2 && c[5].dest == 0.2f);
	c.clear(); Misc::Cranes(yaw, arm, 0u, 0.5f, r, c);
	KT1_CHECK(c[0].dest == 0 && c[1].dest == 0);
}

KT1_CASE("ANM-MISC-CRANE-WAY", "an air pad's crane turns to its own pad and lowers its arm, whichever way the model lays it out") {
	const auto atan2 = [](float y, float x) { return std::atan2(y, x); };
	const auto near = [](float a, float b) { return std::fabs(a - b) < 0.02f; };
	const auto human = Misc::WayOf(0, 16.3f, 12.7f, 11.4f, atan2);       // the arm ahead, the pad beside it at +x
	KT1_CHECK(near(human.out, 0.838f) && human.axis == 0 && human.down == 1);
	const auto arachnid = Misc::WayOf(12.2f, 0, 14.8f, 0, atan2);        // already over its pad
	KT1_CHECK(near(arachnid.out, 0) && arachnid.axis == 2 && arachnid.down == -1);
	const auto grey = Misc::WayOf(0, -6.7f, 4.2f, -4.2f, atan2);
	KT1_CHECK(near(grey.out, -0.785f) && grey.axis == 0 && grey.down == -1);
	// turned as the engine turns a piece (CQuaternion::FromEulerYPR is CMatrix44f::RotateEulerYXZ of minus the turn), the arm points at the pad
	const auto over = [](const Misc::CraneWay& w, float armX, float armZ, float padX, float padZ) {
		const float s = std::sin(w.out), c = std::cos(w.out), x = c * armX + s * armZ, z = c * armZ - s * armX;
		return std::fabs(x * padZ - z * padX) < 0.01f * std::hypot(x, z) * std::hypot(padX, padZ) && x * padX + z * padZ > 0;
	};
	KT1_CHECK(over(human, 0, 16.3f, 12.7f, 11.4f) && over(grey, 0, -6.7f, 4.2f, -4.2f) && over(arachnid, 12.2f, 0, 14.8f, 0));
	KT1_CHECK(over(Misc::WayOf(0, -3.8f, 4.9f, -1.7f, atan2), 0, -3.8f, 4.9f, -1.7f));
	const Misc::CraneWay ways[4] = {human, arachnid, grey, arachnid};
	const int32_t yaw[4] = {10, 11, 12, 13}, arm[4] = {20, 21, 22, 23};
	std::vector<MiscCall> c;
	Misc::Cranes(yaw, arm, 0b0010u, 0.0f, {-0.8f, 0.1f, 0.2f, 0.4f, 0.5f}, c, ways);
	KT1_CHECK(c[2].piece == 11 && near(c[2].dest, 0) && c[3].piece == 21 && c[3].axis == 2 && c[3].dest == -0.2f);
	KT1_CHECK(c[0].dest == 0 && c[1].dest == 0);
}

KT1_CASE("ANM-PARTS", "V19 mex, shield, radar: what stops a unit's moving parts, by what the unit is") {
	using Misc::Parts;
	Misc::PartsFacts f;
	f.operating = false;   // switched off, or stalled
	KT1_CHECK(!Misc::PartsRun(Parts::Plain, f, false));             // a mass fabricator, a generator
	KT1_CHECK(Misc::PartsRun(Parts::Extractor, f, true));           // T1-MEX in an energy stall keeps running
	f.switchedOn = false;
	KT1_CHECK(!Misc::PartsRun(Parts::Extractor, f, true));
	f.switchedOn = true;
	f.upgrading = true;
	KT1_CHECK(!Misc::PartsRun(Parts::Extractor, f, true));          // Human, Grey, Hadean extractors
	KT1_CHECK(Misc::PartsRun(Parts::Extractor, f, false));          // the Arachnid one
	KT1_CHECK(!Misc::PartsRun(Parts::Shield, f, false));            // down: switched off or collapsed
	f.shieldUp = true;
	KT1_CHECK(Misc::PartsRun(Parts::Shield, f, false));
	KT1_CHECK(Misc::PartsRun(Parts::Intel, f, false));
	f.starved = true;
	KT1_CHECK(!Misc::PartsRun(Parts::Intel, f, false));
	f.starved = false; f.switchedOn = false;
	KT1_CHECK(!Misc::PartsRun(Parts::Intel, f, false));
	f.built = false;
	for (const Parts kind : {Parts::Plain, Parts::Extractor, Parts::Shield, Parts::Intel}) KT1_CHECK(!Misc::PartsRun(kind, f, false));
}
