/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/UnitScript/Burster.h"
#include "Game/KT1/Test/KT1Test.h"

namespace B = KT1::Core::UnitScript::Burster;
static const B::Trig TRIG{std::sin, std::cos, std::asin, std::acos, std::atan2};

namespace {
bool Close(float a, float b) { return std::fabs(a - b) < 0.00002f; }
struct Point { float x, y, z; };

// Forward kinematics from the released neutral offsets, including the
// 0.512 elmo ankle-to-sole drop. The script rotates Y-X-Z in model space.
Point Rotate(B::Angles a, Point p) {
	const auto c = [](float r) { return std::cos(r); };
	const auto s = [](float r) { return std::sin(r); };
	const float x = c(a.z)*p.x - s(a.z)*p.y;
	const float y = s(a.z)*p.x + c(a.z)*p.y;
	const float z = s(a.x)*y + c(a.x)*p.z;
	return {c(a.y)*x + s(a.y)*z, c(a.x)*y - s(a.x)*p.z, c(a.y)*z - s(a.y)*x};
}

Point Sole(const B::Pose& p, int i, float toe) {
	const auto& l = p.legs[i];
	const Point a = Rotate(l.ankle, {0, -0.512f, toe});
	const Point k = Rotate({l.knee, 0, 0}, {a.x, a.y - 2.362f, a.z + 1.523f});
	const Point h = Rotate(l.hip, {k.x, k.y + 0.622f, k.z - 2.136f});
	return {h.x + p.x + (i == 0 ? 1.571f : -1.571f), h.y + p.y + 2.252f, h.z - 0.58f};
}
}

KT1_CASE("BURSTER-RIG", "A missing actuator or sole leaves the legacy gait alone") {
	KT1_CHECK(!B::Bind([](const std::string& name) { return name == "sole1" ? -1 : 1; }).active);
	KT1_CHECK(!B::Bind([](const std::string& name) { return name == "ram2" ? -1 : 1; }).active);
	KT1_CHECK(B::Bind([](const std::string&) { return 1; }).active);
}

KT1_RATE_CASE("BURSTER-STRIDE", "Walk, sprint and reverse follow distance. A pivot follows absolute yaw") {
	const float dt = 1.0f / testCase.StepsPerSecond();
	for (const float v : {9.964444f, 30.4f, -12.16f}) {
		const auto m = B::Drive(v, 0);
		KT1_CHECK(Close(m.rate*dt*m.travel, v*dt));
		KT1_CHECK(Close(std::fabs(m.travel), 5.97866667f));
	}
	for (const float w : {3.49f, -3.49f}) {
		const auto m = B::Drive(0, w);
		KT1_CHECK(Close(m.rate*dt*m.yaw, w*dt));
		KT1_CHECK(Close(std::fabs(m.yaw), B::PI / 6));
	}
}

KT1_CASE("BURSTER-PLANT", "Heel and toe hold position through the loaded half of each stride in both directions") {
	for (const auto m : {B::Drive(30.4f, 0), B::Drive(-12.16f, 0), B::Drive(0, 3.49f), B::Drive(0, -3.49f), B::Drive(30.4f, -3.49f)}) {
		for (int i = 0; i < 2; ++i) {
			for (int k = -18; k <= 18; ++k) {
				const float delta = k / 72.0f;
				const float t = std::fmod(0.5f + 0.5f*i + delta, 1.0f);
				const auto p = B::Sample(TRIG, m, t);
				const auto& leg = p.legs[i];
				KT1_CHECK(Close(leg.sleeve - leg.ram, leg.knee));
				const float a = m.yaw*delta;
				const float radius = m.yaw != 0 ? m.travel / m.yaw : 0;
				for (const float toe : {-0.12f, 1.56f}) {
					const Point foot = Rotate({0, a, 0}, Sole(p, i, toe));
					KT1_CHECK(Close(foot.x + radius*(1 - std::cos(a)), i == 0 ? 1.571f : -1.571f));
					KT1_CHECK(Close(foot.y, 0.00004f));
					KT1_CHECK(Close(foot.z + (m.yaw == 0 ? delta*m.travel : radius*std::sin(a)), toe - 1.193f));
				}
			}
			KT1_CHECK(Sole(B::Sample(TRIG, m, 0.5f*i), i, 0.57f).y > 0.22f);
		}
	}
}

KT1_CASE("BURSTER-REST", "A stop returns both feet, jacks and the body to neutral at every phase") {
	const auto p = B::Sample(TRIG, B::Drive(0, 0), 0.83f);
	KT1_CHECK(p.x == 0 && p.y == 0);
	for (int i = 0; i < 2; ++i) {
		const auto& l = p.legs[i];
		KT1_CHECK(l.stageY == 0 && l.stageZ == 0 && l.ram == 0 && l.sleeve == 0);
		KT1_CHECK(Close(Sole(p, i, 0.57f).y, 0));
	}
}
