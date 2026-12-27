/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of a plane that never stands still in the air (playtest bug 39), flown step by step with the rules the engine uses.
#include <algorithm>
#include <cmath>
#include "Game/KT1/Core/AirMove/KeepFlying.h"
#include "Game/KT1/Test/KT1Test.h"

namespace AM = KT1::Core::AirMove;

namespace {
constexpr float FULL = 6.2831853f;
// least speed (elmos a second) and turn (radians a second): T1 bomber, T1 fighter, T1 scout, T3 scout, T3 bomber, Ahwassa
constexpr float CRAFT[][2] = {{80, 1.5f}, {80, 1.7f}, {136, 0.8f}, {200, 0.8f}, {120, 1.2f}, {128, 0.9f}};

struct Plane {
	float least, turn, x = 0, z = 0, nose = 0, speed = 0;   // a second
	int sps;
	Plane(const float* c, int sps): least(c[0]), turn(c[1]), speed(c[0]), sps(sps) {}
	float Dist() const { return std::hypot(x, z); }          // the point is at 0, 0
	AM::FlatWay To() const { return {-x, -z}; }
	AM::FlatWay Nose() const { return {std::sin(nose), std::cos(nose)}; }
	float Align() const { return Dist() > 0 ? (To().x * Nose().x + To().z * Nose().z) / Dist() : 1; }
	void Step(AM::FlatWay want) {
		nose += std::clamp(std::remainder(std::atan2(want.x, want.z) - nose, FULL), -turn / sps, turn / sps);
		x += std::sin(nose) * speed / sps;
		z += std::cos(nose) * speed / sps;
	}
};
} // namespace

KT1_RATE_CASE("AIRMOVE-LOITER", "bug 39: with nowhere to go a plane settles into a circle round its point, from any side, at its least speed") {
	for (const auto& c : CRAFT) {
		const float ring = AM::LoiterRadius(c[0], c[1]);
		for (int side = 0; side < 8; ++side) {
			Plane p(c, testCase.StepsPerSecond());
			p.x = 100 * std::cos(side * 0.785398f);
			p.z = 100 * std::sin(side * 0.785398f);
			float in = 1e9f, out = 0;
			for (int i = 0; i < 60 * p.sps; ++i) {
				p.Step(AM::LoiterWay(p.To(), p.Dist(), p.Nose(), ring));
				if (i < 30 * p.sps) continue;
				in = std::min(in, p.Dist());
				out = std::max(out, p.Dist());
			}
			KT1_CHECK(in > 0.8f * ring && out < 1.25f * ring);
		}
	}
}

KT1_RATE_CASE("AIRMOVE-REACHES-CLOSE-POINT", "bug 39: a point inside its turning circle is reached by flying on and coming round, not circled for good") {
	for (const auto& c : CRAFT) {
		const float circle = AM::TightestTurn(c[0], c[1]);
		for (int side = 0; side < 16; ++side) {
			Plane p(c, testCase.StepsPerSecond());
			p.x = 0.8f * circle * std::cos(side * 0.392699f);
			p.z = 0.8f * circle * std::sin(side * 0.392699f);
			int i = 0;
			while (i < 30 * p.sps && p.Dist() > c[0] / p.sps + 4) {
				p.Step(AM::PointWay(p.To(), p.Nose(), circle, 0));
				++i;
			}
			KT1_CHECK(i < 1.5f * FULL / c[1] * p.sps);
		}
	}
}

KT1_RATE_CASE("AIRMOVE-GLIDE", "bug 39: from its circle a plane lines up and glides onto its spot, nose first, its speed no lower than its height allows") {
	for (const auto& c : CRAFT) {
		for (int side = 0; side < 8; ++side) {
			Plane p(c, testCase.StepsPerSecond());
			const float ring = AM::LoiterRadius(c[0], c[1]), run = c[0] * AM::GLIDE_SECONDS;
			p.x = ring;
			p.nose = side * 0.785398f;
			int lineUp = 0, glide = 0;
			while (lineUp < 60 * p.sps && !AM::GlideStarts(p.Dist(), p.Align(), run)) {
				p.Step(AM::PointWay(p.To(), p.Nose(), AM::TightestTurn(c[0], c[1]), run));
				++lineUp;
			}
			KT1_CHECK(lineUp < 25 * p.sps);
			const float from = p.Dist();
			float height = 1;
			while (glide < 20 * p.sps && AM::GlideShare(p.Dist(), from) > 0) {
				const float cosine = p.Align(), sine = cosine > 0 ? std::sqrt(std::max(0.0f, 1 - cosine * cosine)) : 1;
				const float was = p.speed;
				p.speed = std::min(was, p.sps * AM::GlideSpeed(c[0] / p.sps, AM::GlideShare(p.Dist(), from), p.Dist(), sine, c[1] / p.sps));
				p.Step(p.To());
				height = std::min(height, AM::GlideShare(p.Dist(), from));
				if (height > 0.05f) KT1_CHECK(p.speed > 0.75f * height * c[0]);
				++glide;
			}
			KT1_CHECK(p.Dist() < 4);                                       // on the spot
			KT1_CHECK(glide > 3 * p.sps && glide < 10 * p.sps);            // and down in some seconds
		}
	}
}

KT1_CASE("AIRMOVE-KEEP-FLYING-EDGES", "bug 39: on the point itself, and right behind it") {
	const AM::FlatWay ahead{0, 1};
	KT1_CHECK(AM::LoiterWay({0, 0}, 0, ahead, 50).z == 1);             // over its point: straight on
	KT1_CHECK(AM::PointWay({0, -30}, ahead, 50, 0).z == 1);            // close behind it: it flies out first
	KT1_CHECK(AM::PointWay({0, -120}, ahead, 50, 0).z == -120);        // then turns
	KT1_CHECK(AM::PointWay({0, -120}, ahead, 50, 100).z == 1);         // to land it flies out further
	KT1_CHECK(AM::PointWay({30, 0}, ahead, 50, 0).z == 1);             // beside it, inside its circle: straight on
	KT1_CHECK(AM::GlideShare(50, 0) == 0 && AM::GlideShare(200, 100) == 1);
	KT1_CHECK(AM::GlideSpeed(10, 0.5f, 0, 0, 0.1f) == 0);
}
