/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases: the raised build arms of The Grey's land factories (Core/UnitAnim/RaisedArm.h).

#include <array>
#include <cmath>

#include "Game/KT1/Core/UnitAnim/RaisedArm.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
struct StdMaths {
	float Sin(float v) const { return std::sin(v); }
	float Cos(float v) const { return std::cos(v); }
	float Asin(float v) const { return std::asin(v); }
	float Atan2(float y, float x) const { return std::atan2(y, x); }
};
struct Point { float x, y, z; };

// CQuaternion::FromEulerYPR: about z, then x, then y of the piece's own axes, the last one nearest to the vertex
Point Turned(const RaisedArm::Angles& a, Point p) {
	const float cy = std::cos(a.y), sy = std::sin(a.y), cx = std::cos(a.x), sx = std::sin(a.x), cz = std::cos(a.z), sz = std::sin(a.z);
	p = {p.x * cz - p.y * sz, p.x * sz + p.y * cz, p.z};
	p = {p.x, p.y * cx - p.z * sx, p.y * sx + p.z * cx};
	return {p.x * cy + p.z * sy, p.y, p.z * cy - p.x * sy};
}

// the joints of an arm from its foot to the nozzle: out from the middle of the pad along each of x and z, and up (the models' pieces)
using Chain = std::array<std::array<float, 2>, 6>;
constexpr Chain ONE = {{{14.2f, 4.93f}, {14.04f, 7.16f}, {15.91f, 13.72f}, {7.97f, 18.44f}, {0, 13.02f}, {0, 8.6f}}};
constexpr Chain FOUR = {{{14.2f, 4.93f}, {14.04f, 7.16f}, {15.79f, 13.65f}, {9.49f, 18.44f}, {3.15f, 13.37f}, {3.15f, 8.98f}}};

std::array<Point, 6> Stand(const Chain& chain, const RaisedArm::Track& t, bool one, float sideX, float sideZ) {
	std::array<Point, 6> at;
	for (int end = 0; end < 6; ++end) {   // the end of each bone, turned by every joint before it
		Point p{0, 0, 0};
		for (int k = end; k > 0; --k) {
			const float out = chain[k][0] - chain[k - 1][0];
			p = {p.x + out * sideX, p.y + chain[k][1] - chain[k - 1][1], p.z + out * sideZ};
			p = Turned(RaisedArm::Pose(t, k - 1, one, sideX, sideZ, StdMaths{}), p);
		}
		at[end] = {p.x + chain[0][0] * sideX, p.y + chain[0][1], p.z + chain[0][0] * sideZ};
	}
	return at;
}
constexpr float SIDES[4][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
}

KT1_CASE("ANM-RAISED-ARM-CLEAR", "raised, the nozzle stands up and back over its own corner through the whole swing, and points down at the pad") {
	for (const bool one : {true, false}) {
		const Chain& chain = one ? ONE : FOUR;
		for (const auto& side : SIDES) {
			const auto rest = Stand(chain, {0, 1}, one, side[0], side[1]);
			KT1_CHECK(std::fabs(rest[5].y - chain[5][1]) < 0.001f && std::fabs(rest[5].x - chain[5][0] * side[0]) < 0.001f);
			for (float phase = 0; phase < 2 * RaisedArm::PI; phase += 0.1f) {
				const auto at = Stand(chain, {1, phase}, one, side[0], side[1]);
				const Point tip = at[5], wrist = at[4];
				KT1_CHECK(tip.y > 13.5f && wrist.y > tip.y + 2.0f);                        // over the tallest product (10.2)
				KT1_CHECK(tip.x * side[0] > 3.0f && tip.z * side[1] > 3.0f);               // on its own side
				KT1_CHECK(tip.x * side[0] < 8.0f && tip.z * side[1] < 8.0f);
				// the line of the nozzle meets the product's middle height near the middle of the pad
				const float way = (tip.y - 7.0f) / (wrist.y - tip.y);
				KT1_CHECK(std::hypot(tip.x + (tip.x - wrist.x) * way, tip.z + (tip.z - wrist.z) * way) < 4.0f);
			}
		}
	}
}

KT1_CASE("ANM-RAISED-ARM-MIRROR", "the arms of one factory stand and swing as mirror images") {
	const RaisedArm::Track t{1, 1.2f};
	const auto first = Stand(FOUR, t, false, -1, -1);
	for (const auto& side : SIDES) {
		const auto at = Stand(FOUR, t, false, side[0], side[1]);
		for (int k = 0; k < 6; ++k) {
			KT1_CHECK(std::fabs(at[k].x * side[0] + first[k].x) < 0.001f && std::fabs(at[k].z * side[1] + first[k].z) < 0.001f);
			KT1_CHECK(std::fabs(at[k].y - first[k].y) < 0.001f);
		}
	}
}

KT1_CASE("ANM-RAISED-ARM-RAM", "the T1 cylinder's rod stays on the forearm, and the two halves still overlap") {
	using RaisedArm::Spot;
	const float root = std::sqrt(2.0f);
	const Spot body{14.33f * root, 12.0f}, rod{8.62f * root, 15.39f}, arm3{7.97f * root, 18.44f};
	const StdMaths m;
	const auto still = RaisedArm::Cylinder(body, rod, arm3, 0, m);
	KT1_CHECK(std::fabs(still.rod.out - rod.out) < 0.001f && std::fabs(still.rod.up - rod.up) < 0.001f && std::fabs(still.turn) < 0.001f);
	for (float deg = 0; deg <= 45; deg += 1) {
		const auto ram = RaisedArm::Cylinder(body, rod, arm3, deg * RaisedArm::RAD, m);
		KT1_CHECK(std::fabs(std::hypot(ram.rod.out - arm3.out, ram.rod.up - arm3.up) - std::hypot(rod.out - arm3.out, rod.up - arm3.up)) < 0.001f);
		const float length = std::hypot(ram.rod.out - body.out, ram.rod.up - body.up);
		KT1_CHECK(length > 6.5f && length < 9.0f);
	}
}

KT1_RATE_CASE("ANM-RAISED-ARM-TIME", "the arms are up, or down for an upgrade, in half a second; they swing only while the work moves") {
	const float fps = testCase.StepsPerSecond();
	RaisedArm::Track t;
	int steps = 0;
	for (; t.open < 1 && steps < 10 * fps; ++steps) {
		KT1_CHECK_EQ(t.phase, 0.0f);
		RaisedArm::Step(t, true, false, 0.1f, fps);
	}
	KT1_CHECK(std::fabs(steps / fps - RaisedArm::RAISE_S) < 1.5f / fps);
	RaisedArm::Step(t, true, false, 0.1f, fps);
	KT1_CHECK(t.open == 1.0f && t.phase == 0.0f);   // nothing to build: it stands still, and stays up
	RaisedArm::Step(t, true, true, 0.1f, fps);
	KT1_CHECK(t.phase > 0.0f);
	for (steps = 0; t.open > 0 && steps < 10 * fps; ++steps) RaisedArm::Step(t, false, true, 0.1f, fps);
	KT1_CHECK(steps / fps < 0.62f && t.phase == 0.0f);   // before the Upgrade clips move an arm
}
