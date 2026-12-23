/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Drop core cases (LUA-FREE S22): the cases of tools/test/cases/cmb_drop.lua (fixture SF-CMB-14b: carrier +x at 6 map
// units per second, 10 above flat ground, default_accel 5, salvo_time_step_factor 0.5, salvo_delay 0.4, target 18 ahead),
// and cmb_drop.lua's salvo count.

#include <cmath>

#include "Game/KT1/Core/Ballistics/Ballistics.h"
#include "Game/KT1/Core/Drop/DropFit.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Drop;
bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }
const float DT = 1.0f / 30;
FitValues V() { FitValues v; v.fit = true; v.salvoDelay = 0.4f; v.factor = 0.5f; v.defaultAccel = 5; return v; }
} // namespace

KT1_CASE("DROP-FIT", "CMB-014-F, G, I: fitted fall lands on the target; unfitted or no target: default_accel") {
	const Release rel{0, 0, 10};
	const Carrier c{6, 0};
	const Target t{18, 0, 0, 0, false};
	FitResult r = Fit(rel, &c, &t, 1, 1, V());
	KT1_CHECK(r.landing && Near(r.t, 3, DT) && Near(r.accel, 20.0f / 9, 20.0f / 9 * 0.02f) && Near(r.lx, 18, 6 * DT));
	FitValues off = V();
	off.fit = false;
	r = Fit(rel, &c, &t, 1, 1, off);
	KT1_CHECK(r.accel == 5 && Near(r.t, 2, DT) && !r.landing);
	r = Fit(rel, &c, nullptr, 1, 1, V());
	KT1_CHECK(r.accel == 5);
}

KT1_CASE("DROP-SALVO", "CMB-014-H, J, H-NOTARGET: a salvo of 3 lands -1.2, 0, +1.2 from T; no steering; R8 time steps") {
	const Carrier c{6, 0};
	const Target t{18, 0, 0, 0, false};
	const float want[3] = {-1.2f, 0, 1.2f};
	for (int32_t k = 1; k <= 3; ++k) {
		const Release rel{6 * 0.4f * static_cast<float>(k - 1), 0, 10};
		const FitResult r = Fit(rel, &c, &t, k, 3, V());
		KT1_CHECK(Near(r.lx - 18, want[k - 1], 6 * DT));
	}
	const Target side{18, 0, 0, 3, true};
	const FitResult r = Fit(Release{0, 0, 10}, &c, &side, 1, 1, V());
	KT1_CHECK(r.lz == 0 && r.lx > 0);
	float land[3];
	for (int32_t k = 1; k <= 3; ++k)
		land[k - 1] = static_cast<float>(k - 1) * 0.4f + Fit(Release{0, 0, 10}, &c, nullptr, k, 3, V()).t;
	KT1_CHECK(Near(land[1] - land[0], 0.2f, 1e-5f) && Near(land[2] - land[1], 0.2f, 1e-5f));
}

KT1_CASE("DROP-OFFSETS", "a carrier's measured landing points; past the list the last spacing") {
	const std::vector<float> o{-2, 0, 3};
	KT1_CHECK_EQ(SalvoOffset(2, 4, 0.4f, 0.5f, 6, o), 0.0f);
	KT1_CHECK_EQ(SalvoOffset(5, 5, 0.4f, 0.5f, 6, o), 9.0f);
	KT1_CHECK(Near(SalvoOffset(1, 3, 0.4f, 0.5f, 6, {}), -1.2f, 1e-5f));
}

KT1_CASE("DROP-SALVO-COUNT", "cmb_drop: a release within floor(delay x rate + 0.5) + 2 steps is the next bomb, up to n") {
	Salvo s;
	KT1_CHECK(NextBomb(s, false, 100, 0.4f, 3, 30));
	KT1_CHECK_EQ(s.k, 1);
	KT1_CHECK(!NextBomb(s, true, 114, 0.4f, 3, 30));   // gap 12 + 2 = 14
	KT1_CHECK_EQ(s.k, 2);
	KT1_CHECK(NextBomb(s, true, 129, 0.4f, 3, 30));    // 15 > 14: a new salvo
	KT1_CHECK_EQ(s.k, 1);
	NextBomb(s, true, 130, 0.4f, 3, 30);
	NextBomb(s, true, 131, 0.4f, 3, 30);
	KT1_CHECK_EQ(s.k, 3);
	KT1_CHECK(NextBomb(s, true, 132, 0.4f, 3, 30));    // n reached: a new salvo
}

KT1_CASE("DROP-LEVEL-LAUNCH", "CO14: a bomb leaves level and straight at its aim point, so that its fitted fall ends there, whatever the carrier's climb, dive or course") {
	using KT1::Core::Ballistics::BombLaunch;
	using KT1::Core::Ballistics::Vec;
	const float height = 18.3f;                                   // map units above flat ground; steps of a thirtieth of a second
	struct Miss { float along, across; };
	// where the bomb comes down from the target when it leaves the origin with this velocity (map units a second)
	const auto miss = [&](const Vec& v, const Target& t) {
		const Release rel{0, 0, height};
		const Carrier c{v.x, v.z};
		const FitResult r = Fit(rel, &c, &t, 1, 1, V());
		float x = 0, z = 0, y = height, vy = v.y;
		for (int i = 0; i < 3000 && y > 0; ++i) {
			vy -= r.accel * DT;
			x += v.x * DT;
			z += v.z * DT;
			y += vy * DT;
		}
		return Miss{x - t.x, z - t.z};
	};
	const auto launched = [&](const Vec& v, const Target& t) { return miss(BombLaunch(v, Vec{0, height, 0}, Vec{t.x, 0, t.z}), t); };
	const auto on = [](const Miss& m) { return std::fabs(m.along) < 1 && std::fabs(m.across) < 1; };

	// the first pass of the T3 bomber in L21618: let go 63.3 short in a dive of 7. The velocity it left with then (its own with
	// one elmo a step towards the target, partly upwards) brings it down about 21.9 short, as measured
	const Target first{63.3f, 0, 0, 0, false};
	const Miss old = miss(Vec{14.95f, -3.69f, 0}, first);
	KT1_CHECK(old.along < -20 && old.along > -23);
	KT1_CHECK(on(launched(Vec{13.2f, -7, 0}, first)));
	KT1_CHECK(on(launched(Vec{13.2f, 7, 0}, first)));
	KT1_CHECK(on(launched(Vec{17, 0, 0}, Target{46, 0, 0, 0, false})));     // level and straight: as before
	KT1_CHECK(on(launched(Vec{17, 0, 0}, Target{37.3f, 13, 0, 0, false})));  // 13 aside, the last pass there: no miss is left

	const Vec o{0, 0, 0};
	const Vec b = BombLaunch(Vec{3, 12, -4}, o, Vec{-30, 0, 40});  // the whole speed towards the aim point, no limit to the angle
	KT1_CHECK(Near(b.x, -7.8f, 1e-5f) && b.y == 0 && Near(b.z, 10.4f, 1e-5f));
	const Vec above = BombLaunch(Vec{3, 12, -4}, o, Vec{0, -9, 0});   // right above it: along the course
	KT1_CHECK(Near(above.x, 7.8f, 1e-5f) && above.y == 0 && Near(above.z, -10.4f, 1e-5f));
	const Vec up = BombLaunch(Vec{0, 2, 0}, o, o);                    // no course either: as it is
	KT1_CHECK(up.x == 0 && up.y == 2 && up.z == 0);
}
