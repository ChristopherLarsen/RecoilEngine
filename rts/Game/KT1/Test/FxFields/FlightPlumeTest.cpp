/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: a strategic missile's trail and flame (owner 2026-12-31, bug 22; FlightPlume.h)

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Draw/FxFields/FlightPlume.h"
#include "Game/KT1/Draw/FxFields/LargeLook.h"
#include "../KT1Test.h"

using namespace KT1::FxFields;
using KT1::Core::Fx::Vec3;

namespace {

// a level flight along x at 240 elmos a second, seen from above
std::vector<PlumePoint> Flight(float now, float seconds, int perSecond) {
	std::vector<PlumePoint> out;
	for (int i = static_cast<int>(seconds * perSecond); i >= 1; --i) {
		const float t = now - static_cast<float>(i) / perSecond;
		out.push_back({{240.0f * t, 400.0f, 0.0f}, t});
	}
	return out;
}
const Vec3 EYE{0.0f, 2000.0f, -400.0f};

struct Band { float young = 0.0f, old = 0.0f, alphaYoung = 0.0f, alphaOld = 0.0f, lastX = -1e9f; };
Band Measure(const PlumeMesh& m, float now, float life) {
	Band b;
	for (const PlumeVertex& v: m) {
		const float age = now - v.at.x / 240.0f;
		b.lastX = std::max(b.lastX, v.at.x);
		if (age < 0.15f * life) b.young = std::max(b.young, std::fabs(v.at.z)), b.alphaYoung = std::max(b.alphaYoung, v.rgba[3]);
		if (age > 0.8f * life) b.old = std::max(b.old, std::fabs(v.at.z)), b.alphaOld = std::max(b.alphaOld, v.rgba[3]);
	}
	return b;
}

} // namespace

KT1_CASE("PLUME-BAND", "the trail is a band that widens and fades with age, has soft edges and ends at the tail") {
	const float now = 20.0f;
	FlightClass c;
	c.beam = true;
	const PlumeLook look = PlumeOf(c, 3.0f, 1.0f);
	const auto points = Flight(now, 2.9f, 10);
	PlumeMesh smoke, hot;
	const Vec3 tail{240.0f * now - 10.0f, 400.0f, 0.0f};
	PlumeBand(points, tail, true, now, EYE, look, smoke, hot);
	KT1_CHECK(!smoke.empty() && smoke.size() % 3 == 0 && !hot.empty() && hot.size() < smoke.size());
	const Band b = Measure(smoke, now, look.life);
	KT1_CHECK(b.young >= 2.0f && b.old > 1.8f * b.young);
	KT1_CHECK(b.alphaYoung > 0.3f && b.alphaOld < 0.1f);
	KT1_CHECK(std::fabs(b.lastX - tail.x) < 0.5f);
	bool clear = false, finite = true;
	for (const PlumeVertex& v: smoke) {
		clear |= v.rgba[3] == 0.0f;
		finite &= std::isfinite(v.at.x + v.at.y + v.at.z + v.rgba[3]);
	}
	KT1_CHECK(clear && finite);
	// its cost: the whole trail of one missile
	KT1_CHECK(smoke.size() + hot.size() <= 30u * 24u * 2u);
}

KT1_CASE("PLUME-STAYS", "a lump of smoke stays where it is as the missile flies on, and the flame points away from the way it flies") {
	FlightClass c;
	c.beam = true;
	const PlumeLook look = PlumeOf(c, 3.0f, 1.0f);
	const std::vector<PlumePoint> three = {{{0, 0, 0}, 1.0f}, {{24, 0, 0}, 1.1f}, {{48, 0, 0}, 1.2f}};
	PlumeMesh a, b, hot;
	PlumeBand(three, {}, false, 2.5f, EYE, look, a, hot);
	PlumeBand(three, {}, false, 2.6f, EYE, look, b, hot);
	KT1_CHECK(a.size() == b.size() && a[0].rgba[0] == b[0].rgba[0] && a[0].at.x == b[0].at.x);
	PlumeMesh flame;
	PlumeFlame({100, 400, 0}, {1, 0, 0}, 3.0f, EYE, look, flame);
	KT1_CHECK(!flame.empty() && std::all_of(flame.begin(), flame.end(), [](const PlumeVertex& v) { return v.at.x <= 100.01f && v.at.x > 60.0f; }));
	PlumeMesh none, none2;
	PlumeBand({}, {}, false, 2.5f, EYE, look, none, none2);
	KT1_CHECK(none.empty() && none2.empty());
}

KT1_CASE("PLUME-HUE", "the class's own colour where it has one, violet without a hot strip, else a rocket's orange; a small missile's trail is thinner") {
	FlightClass c;
	c.beam = true;
	KT1_CHECK(PlumeOf(c, 3.0f, 1.0f).flame[0] == 1.0f && PlumeOf(c, 3.0f, 1.0f).flame[2] < 0.4f);
	c.beam = false;
	KT1_CHECK(PlumeOf(c, 3.0f, 1.0f).flame[2] == 1.0f);
	c.rgb[0] = 0.3f, c.rgb[1] = 0.92f, c.rgb[2] = 0.26f;
	KT1_CHECK(PlumeOf(c, 3.0f, 1.0f).flame[1] == 1.0f);
	KT1_CHECK(PlumeOf(c, 3.0f, 0.3f).width1 < PlumeOf(c, 3.0f, 1.0f).width1);
}
