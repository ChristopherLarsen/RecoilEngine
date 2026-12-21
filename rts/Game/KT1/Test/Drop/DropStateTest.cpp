/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Drop core cases (LUA-FREE S22): cmb_drop.lua's release, salvo target and refit, and the saved state.

#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Drop/DropState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Drop;

class Sky final : public World {
public:
	std::map<int32_t, float> gravity;
	Target target;
	bool hasTarget = true, gone = false;
	bool ShotPosition(int32_t, float (&p)[3]) override { p[0] = 0; p[1] = 80; p[2] = 0; return !gone; }
	bool ShotVelocity(int32_t, float& vx, float& vz) override { vx = 1.6f; vz = 0; return true; }   // 6 map units a second
	bool UnitVelocity(int32_t, float&, float&) override { return false; }
	bool TargetOf(int32_t, int32_t, Target& t) override { t = target; return hasTarget; }
	float Ground(float, float) override { return 0; }
	std::vector<float> Offsets(int32_t) override { return {}; }
	void SetShotGravity(int32_t pro, float g) override { gravity[pro] = g; }
};

DropState Make() {
	DropState s;
	s.values = DropValues{8, 30, 0.5f, 5};
	s.bombs.resize(3);
	s.bombs[2] = BombDef{true, 3, 0.4f};
	return s;
}
} // namespace

KT1_CASE("DROP-RELEASE", "a release sets the fitted fall at once and again on the next step; other weapons are left alone") {
	DropState s = Make();
	Sky w;
	w.target = Target{144, 0, 0, 0, true};
	KT1_CHECK(!s.Created(7, 1, 1, 100, w).made);
	const DropRecord d = s.Created(7, 1, 2, 100, w);
	KT1_CHECK(d.made && d.k == 1 && d.n == 3 && d.fit.landing && d.hasTarget);
	const float g = -d.fit.accel * 8 / 900;
	KT1_CHECK_EQ(w.gravity[7], g);
	w.gravity[7] = 0;
	s.GameFrame(w);
	KT1_CHECK_EQ(w.gravity[7], g);
	w.gravity[7] = 0;
	s.GameFrame(w);
	KT1_CHECK_EQ(w.gravity[7], 0.0f);
}

KT1_CASE("DROP-SALVO-TARGET", "a target lost within the salvo: the place it was predicted at; a new salvo has none; a dead carrier's is dropped") {
	DropState s = Make();
	Sky w;
	w.target = Target{144, 0, 0, 0.8f, true};   // 18 map units ahead, 3 a second across
	const DropRecord a = s.Created(7, 1, 2, 100, w);
	w.hasTarget = false;
	const DropRecord b = s.Created(8, 1, 2, 112, w);
	KT1_CHECK(b.k == 2 && b.hasTarget && !b.target.moving);
	KT1_CHECK(b.target.z > 8.2f && b.target.z < 8.6f && a.target.moving);   // 2.8 s (the first of three lands 1.2 short) at 3 a second
	const DropRecord c = s.Created(9, 1, 2, 200, w);
	KT1_CHECK(c.k == 1 && !c.hasTarget && !c.fit.landing);
	w.gone = true;
	KT1_CHECK(!s.Created(10, 1, 2, 210, w).made);
	KT1_CHECK_EQ(s.salvos.begin()->second.k, 2);
	s.UnitDestroyed(1);
	KT1_CHECK(s.salvos.empty());
}

KT1_CASE("DROP-CARPET", "a carpet salvo's later bombs fall about the place the first was aimed at; any other salvo follows the unit") {
	for (const bool carpet : {true, false}) {
		DropState s = Make();
		s.bombs[2].carpet = carpet;
		Sky w;
		w.target = Target{144, 0, 0, 0.8f, true};   // 18 map units ahead: 3 s away, 3 a second across
		const DropRecord a = s.Created(7, 1, 2, 100, w);
		KT1_CHECK(a.k == 1 && a.target.moving);
		for (int32_t k = 2; k <= 3; ++k) {
			w.target = Target{144, 200.0f * k, 0, -0.8f, true};   // it turns back
			const DropRecord b = s.Created(6 + k, 1, 2, 100 + 12 * (k - 1), w);
			KT1_CHECK(b.k == k && b.hasTarget);
			KT1_CHECK(b.target.moving == !carpet);
			if (carpet) KT1_CHECK(b.target.x > 17.99f && b.target.x < 18.01f && b.target.z > 8.99f && b.target.z < 9.01f);
			else KT1_CHECK(b.target.z > 25.0f * k - 0.01f && b.target.z < 25.0f * k + 0.01f);
		}
		w.target = Target{144, 80, 0, 0, true};
		const DropRecord c = s.Created(20, 1, 2, 400, w);   // the next salvo aims at the unit again
		KT1_CHECK(c.k == 1 && c.target.moving && c.target.z > 9.9f);
	}
	DropState s = Make();   // an attack on the ground: the same place for all
	s.bombs[2].carpet = true;
	Sky w;
	w.target = Target{144, 40, 0, 0, false};
	s.Created(7, 1, 2, 100, w);
	KT1_CHECK_EQ(s.Created(8, 1, 2, 112, w).target.z, 5.0f);
}

KT1_CASE("DROP-SAVE", "the salvos and refits come back; a salvo of another def and a cut chunk are refused") {
	DropState s = Make();
	Sky w;
	w.target = Target{144, 0, 0, 0, true};
	s.Created(7, 1, 2, 100, w);
	s.Created(8, 4, 2, 101, w);
	KT1::Core::Registry::Writer out;
	SaveDrop(s, out);
	const std::string bytes = out.Bytes();
	DropState o = Make();
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(LoadDrop(o, r) && r.Ok() && r.AtEnd());
	KT1::Core::Registry::Writer again;
	SaveDrop(o, again);
	KT1_CHECK(again.Bytes() == bytes && o.salvos.size() == 2 && o.refit.size() == 2);
	DropState none = Make();
	none.bombs[2].known = false;
	KT1::Core::Registry::Reader rn(bytes);
	KT1_CHECK(!LoadDrop(none, rn));
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		const std::string part = bytes.substr(0, cut);
		KT1::Core::Registry::Reader rc(part);
		DropState x = Make();
		KT1_CHECK(!(LoadDrop(x, rc) && rc.Ok() && rc.AtEnd()));
	}
}
