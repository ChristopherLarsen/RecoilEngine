/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The commanders' carrier ships: when their engines burn, the dust and the mark under them, and their flames.
#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/FxFields/CarrierFlames.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;
namespace CO = KT1::Core::Commander;

namespace {
CO::LongPlan Plan() { return CO::LongPlan::Of(*CO::Beats::Of({8.8f, 3.5f, 2.0f, 2.0f, 3.7f, 2.1f, 1.6f, 1.2f, 0.6f, 3.8f, 0.8f}), 30); }
int Alive(const UnitFxState& s, float now) {
	const auto& ends = s.pools[static_cast<int>(Pool::SpriteDust)].ends;
	return static_cast<int>(std::count_if(ends.begin(), ends.end(), [now](float end) { return end > now; }));
}
}

KT1_CASE("CARRIER-THRUST", "the engines burn from the first sight to the last and never go out: full for the landing, idle on the ground, full to leave") {
	const CO::LongPlan p = Plan();
	KT1_CHECK(CO::ThrustAt(p, 0, 30) == 0 && std::fabs(CO::ThrustAt(p, p.start, 30) - 0.45f) < 1e-4f);
	KT1_CHECK(CO::ThrustAt(p, p.land - 1, 30) == 1 && CO::ThrustAt(p, p.land, 30) == 1);
	for (int age = p.idle; age <= p.spool; ++age) KT1_CHECK(std::fabs(CO::ThrustAt(p, age, 30) - CO::ENGINE_IDLE) < 1e-4f);
	KT1_CHECK(std::fabs(CO::ThrustAt(p, p.takeoff, 30) - 1) < 1e-4f && CO::ThrustAt(p, p.lifted + 60, 30) == 1);
	for (int age = p.start + 1; age < p.lifted; ++age) KT1_CHECK(CO::ThrustAt(p, age, 30) > 0.3f && std::fabs(CO::ThrustAt(p, age, 30) - CO::ThrustAt(p, age - 1, 30)) < 0.05f);
	KT1_CHECK(CO::HeatAt(p, p.land, 30) == 1 && CO::HeatAt(p, p.lifted, 30) < 0.05f && CO::HeatAt(p, p.land - 1, 30) == 0);
}

KT1_CASE("CARRIER-DUST-BEATS", "the dust grows with the landing, falls to half while the engines idle, blooms at lift-off, tapers off and ends") {
	const CO::LongPlan p = Plan();
	const auto dust = [&](int age) { return CO::DustAt(p, age, p.Height(age, 600, 600)); };
	KT1_CHECK(dust(p.start) == 0 && dust(p.brake) < 0.35f && dust(p.land - 1) > 0.95f && dust(p.land) == 1);
	for (int age = p.start + 1; age <= p.land; ++age) KT1_CHECK(dust(age) >= dust(age - 1));
	for (int age = p.idle; age <= p.spool; ++age) KT1_CHECK(std::fabs(dust(age) - 0.5f) < 1e-4f);
	KT1_CHECK(std::fabs(dust(p.takeoff) - CO::BLOOM) < 1e-3f && CO::BLOOM > 2);
	for (int age = p.takeoff + 1; age <= p.lifted; ++age) KT1_CHECK(dust(age) <= dust(age - 1));
	KT1_CHECK(dust(p.lifted) == 0);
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
	c.dust = 0.9f;
	for (int k = hz + 1; k <= 2 * hz; ++k) EmitCarrier(rig.s, rig.At(k), e, c, seen, out);
	const int rolling = Alive(rig.s, 2.0f);
	KT1_CHECK(rolling > 110 && rolling < 240);                    // the same a second at either rate
	KT1_CHECK_EQ(static_cast<int>(out.wanted.size()), 1);
	c.height = 0.0f;
	EmitCarrier(rig.s, rig.At(2 * hz + 1), e, c, seen, out);
	KT1_CHECK(Alive(rig.s, 2.0f) >= rolling + 50);
	c.dust = 0.0f;
	const int still = Alive(rig.s, 2.0f);
	EmitCarrier(rig.s, rig.At(2 * hz + 2), e, c, seen, out);
	KT1_CHECK(Alive(rig.s, 2.0f) == still && out.wanted.size() == 1);
}

KT1_RATE_CASE("CARRIER-DUST-EIGHT", "eight ships that leave at once fit the dust pool of the game") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 8192;   // game data kt1/unitfx.json, sprite_dust
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::SpriteDust), cfg);
	rig.scene.groundY = 20.0f;
	rig.scene.sees = true;
	const Env e = rig.Ask();
	const CO::LongPlan p = Plan();
	std::vector<CarrierSeen> seen(8);
	DecalOut out;
	int most = 0;
	for (int k = 1; k <= 25 * hz; ++k) {
		const int age = k * 30 / hz;
		for (int i = 0; i < 8; ++i) {
			CO::Carrier c;
			c.unit = seen[i].unit = i + 1;
			c.span = 60.0f;
			c.ground = {100.0f + 300.0f * static_cast<float>(i), 20.0f, 100.0f};
			c.faction = Faction::Human;            // raises most
			c.height = p.Height(age, 600, 600);
			c.thrust = CO::ThrustAt(p, age, 30);
			c.dust = CO::DustAt(p, age, c.height);
			EmitCarrier(rig.s, rig.At(k), e, c, seen[i], out);
		}
		most = std::max(most, Alive(rig.s, static_cast<float>(k) / static_cast<float>(hz)));
	}
	KT1_CHECK(most > 3500);
	KT1_CHECK(most < 7600);
	KT1_CHECK(Alive(rig.s, 25.0f) == 0);               // and the last of it is gone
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

KT1_CASE("CARRIER-COLOUR", "a ship's own flame colour stands before its race's; one that cannot be read does not") {
	using namespace KT1::FxFields;
	const CarrierLook race = CarrierLookOf(Faction::Hadean), own = CarrierLookOf(Faction::Hadean, "0.27,0.85,1.0"), bad = CarrierLookOf(Faction::Hadean, "blue");
	KT1_CHECK(race.flame[0] > race.flame[2]);
	KT1_CHECK(own.flame[0] == 0.27f && own.flame[1] == 0.85f && own.flame[2] == 1.0f);
	KT1_CHECK(own.length == race.length && own.heat == race.heat);
	KT1_CHECK(bad.flame[0] == race.flame[0] && bad.flame[1] == race.flame[1] && bad.flame[2] == race.flame[2]);
}
