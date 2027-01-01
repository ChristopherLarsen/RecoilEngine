/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The commanders' carrier ships: when their engines burn, the dust and the mark under them, and their flames.
#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/FxFields/CarrierFlames.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;
namespace CO = KT1::Core::Commander;

namespace {
CO::LongPlan Plan() { return CO::LongPlan::Of(*CO::Beats::Of({5.0f, 2.5f, 0.8f, 1.6f, 1.4f, 3.7f, 1.2f, 1.3f, 1.2f, 3.8f}), 30); }
int Alive(const UnitFxState& s, float now) {
	const auto& ends = s.pools[static_cast<int>(Pool::SpriteDust)].ends;
	return static_cast<int>(std::count_if(ends.begin(), ends.end(), [now](float end) { return end > now; }));
}
}

KT1_CASE("CARRIER-THRUST", "the engines idle, brake at full, die after touchdown, stay off while it stands, wind up and burn as it leaves") {
	const CO::LongPlan p = Plan();
	KT1_CHECK(CO::ThrustAt(p, 0, 30) == 0 && std::fabs(CO::ThrustAt(p, p.start, 30) - 0.3f) < 1e-4f);
	KT1_CHECK(CO::ThrustAt(p, p.land - 1, 30) == 1 && CO::ThrustAt(p, p.land, 30) == 1);
	KT1_CHECK(CO::ThrustAt(p, p.hatch, 30) == 0 && CO::ThrustAt(p, p.release, 30) == 0 && CO::ThrustAt(p, p.shut, 30) == 0);
	KT1_CHECK(std::fabs(CO::ThrustAt(p, p.takeoff, 30) - 0.8f) < 1e-4f && CO::ThrustAt(p, p.lifted, 30) == 1);
	for (int age = 1; age < p.lifted; ++age) KT1_CHECK(std::fabs(CO::ThrustAt(p, age, 30) - CO::ThrustAt(p, age - 1, 30)) < 0.31f);   // no jump but the first light
	KT1_CHECK(CO::HeatAt(p, p.land, 30) == 1 && CO::HeatAt(p, p.shut, 30) < 0.05f && CO::HeatAt(p, p.land - 1, 30) == 0);
}

KT1_RATE_CASE("CARRIER-DUST", "dust starts as the ship comes near the ground, bursts at touchdown, and one mark is burnt") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 4096;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::SpriteDust), cfg);
	rig.scene.groundY = 20.0f;
	rig.scene.sees = true;
	rig.scene.scars = {"scar"};
	const Env e = rig.Ask();
	CO::Carrier c;
	c.unit = 7;
	c.span = 60.0f;
	c.ground = {100.0f, 20.0f, 100.0f};
	c.thrust = 1.0f;
	CarrierSeen seen{7};
	DecalOut out;
	c.height = 400.0f;
	for (int k = 1; k <= hz; ++k) EmitCarrier(rig.s, rig.At(k), e, c, seen, out);
	KT1_CHECK(Alive(rig.s, 1.0f) == 0 && out.wanted.empty());
	c.height = 20.0f;
	for (int k = hz + 1; k <= 2 * hz; ++k) EmitCarrier(rig.s, rig.At(k), e, c, seen, out);
	const int rolling = Alive(rig.s, 2.0f);
	KT1_CHECK(rolling > 60 && rolling < 220);                     // the same a second at either rate
	KT1_CHECK_EQ(static_cast<int>(out.wanted.size()), 1);
	c.height = 0.0f;
	EmitCarrier(rig.s, rig.At(2 * hz + 1), e, c, seen, out);
	KT1_CHECK(Alive(rig.s, 2.0f) >= rolling + 26);
	c.thrust = 0.0f;
	const int still = Alive(rig.s, 2.0f);
	EmitCarrier(rig.s, rig.At(2 * hz + 2), e, c, seen, out);
	KT1_CHECK(Alive(rig.s, 2.0f) == still && out.wanted.size() == 1);
}

KT1_CASE("CARRIER-FLAME", "a flame grows with the thrust, points the way the nozzle does and ends at the ground") {
	using namespace KT1::FxFields;
	const Vec3 eye{0.0f, 300.0f, -500.0f};
	const auto low = [&](float height, float thrust) {
		PlumeMesh m;
		CarrierFlame({{0.0f, height, 0.0f}, {0.0f, -1.0f, 0.0f}}, 4.0f, thrust, 0.0f, 1.0f, eye, CarrierLookOf(Faction::Human), m);
		float y = height;
		for (const PlumeVertex& v: m) y = std::min(y, v.at.y);
		return y;
	};
	KT1_CHECK(low(300.0f, 0.0f) == 300.0f);
	KT1_CHECK(low(300.0f, 1.0f) < low(300.0f, 0.3f) && low(300.0f, 1.0f) > 230.0f);
	KT1_CHECK(low(10.0f, 1.0f) > -25.0f);                         // the soft light at its foot reaches a little under the ground, no flame does
}
