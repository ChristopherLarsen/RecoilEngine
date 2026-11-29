/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Drop core cases (LUA-FREE S22): the cases of tools/test/cases/cmb_drop.lua (fixture SF-CMB-14b: carrier +x at 6 map
// units per second, 10 above flat ground, default_accel 5, salvo_time_step_factor 0.5, salvo_delay 0.4, target 18 ahead),
// and cmb_drop.lua's salvo count.

#include <cmath>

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
