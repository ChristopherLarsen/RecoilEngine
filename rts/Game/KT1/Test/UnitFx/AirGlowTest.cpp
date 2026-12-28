/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the drawn exhaust sockets are current even when the emission step is old.

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

namespace {

int32_t Nozzles(void*, int32_t, int32_t index, Vec3& at, int32_t& flags) {
	if (index == -1) return 2;
	if (index < 0 || index > 1) return 0;
	at = {100, 50, index == 0 ? 18.0f : 22.0f};
	flags = EXHAUST_IDLE | EXHAUST_CRUISE;
	return 2;
}

} // namespace

KT1_RATE_CASE("UFXW-GLOW-SOCKET", "two moving nozzle glows stay on the drawn sockets across a fractional frame and catch-up") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	Env e = rig.Ask();
	e.world.exhaust = Nozzles;
	std::vector<Seen> air{Seen(1, 100)};
	air[0].def.flags = Fx::UnitDefFlag::CanFly;
	air[0].view.pos.y = 50;
	air[0].sample.vel = {120.0f / hz, 0, 0};
	const int pulse = KT1::Core::Rate::Every(rig.config.trails.exhaust_every_s);
	const float fraction = 0.5f / hz;
	// One missed beat, then the latest one. Both see the same current socket from Gather.
	EmitExhaust(rig.s, rig.At(0), e, Views(air), 0.1f + fraction);
	EmitExhaust(rig.s, rig.At(pulse), e, Views(air), fraction);
	KT1_CHECK_EQ(rig.Total(), 4u);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 4u);
	const auto& slots = rig.P(Pool::Glow).slots;
	for (int i = 0; i < 4; ++i) {
		const auto& p = slots[i];
		const float age = 0.1f + fraction - p.posBirth[3];
		KT1_CHECK(Near(p.posBirth[3], i < 2 ? 0.0f : 0.1f));
		KT1_CHECK(p.velLife[3] >= 0.159f && p.velLife[3] <= 0.241f);
		KT1_CHECK(Near(p.velLife[0], 120) && Near(p.velLife[1], 0) && Near(p.velLife[2], 0));
		KT1_CHECK(Near(p.posBirth[0] + age * p.velLife[0], 100));
		KT1_CHECK(Near(p.posBirth[1], 50) && Near(p.posBirth[2], i % 2 == 0 ? 18 : 22));
		if (i >= 2) KT1_CHECK(Near(p.posBirth[0] + (age + 0.05f) * p.velLife[0], 106));
	}
	// A new beat after a climbing turn uses the current velocity, never the previous heading.
	air[0].sample.vel = {0, 12.0f / hz, -120.0f / hz};
	EmitExhaust(rig.s, rig.At(2 * pulse), e, Views(air), fraction);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 6u);
	const auto& turned = slots[4];
	KT1_CHECK(Near(turned.velLife[0], 0) && Near(turned.velLife[1], 12) && Near(turned.velLife[2], -120));
	KT1_CHECK(Near(turned.posBirth[1] + fraction * turned.velLife[1], 50));
	KT1_CHECK(Near(turned.posBirth[2] + fraction * turned.velLife[2], 18));
	air[0].sample.vel = {};
	EmitExhaust(rig.s, rig.At(3 * pulse), e, Views(air), fraction);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 8u);
	KT1_CHECK(Near(slots[6].velLife[0], 0) && Near(slots[6].velLife[1], 0) && Near(slots[6].velLife[2], 0));
	KT1_CHECK(slots[6].shape[0] < turned.shape[0]);
}

KT1_RATE_CASE("UFXW-GLOW-ISOLATION", "hull fallback, no-beam flags, visibility and exhaust budget still apply") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	Env e = rig.Ask();
	std::vector<Seen> air{Seen(1, 100)};
	air[0].def.flags = Fx::UnitDefFlag::CanFly;
	air[0].view.pos.y = 50;
	air[0].view.radius = 10;
	air[0].sample.vel = {120.0f / hz, 0, 0};
	const Frame f = rig.At(0);
	EmitExhaust(rig.s, f, e, Views(air), 0.04f);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 1u);
	const auto& hull = rig.P(Pool::Glow).slots[0];
	KT1_CHECK(Near(hull.posBirth[0], 92) && Near(hull.velLife[0], 0));
	e.world.exhaust = [](void*, int32_t, int32_t, Vec3&, int32_t& flags) -> int32_t { flags = 0; return 1; };
	EmitExhaust(rig.s, f, e, Views(air));
	e.world.exhaust = Nozzles;
	air[0].view.visible = false;
	EmitExhaust(rig.s, f, e, Views(air));
	air[0].view.visible = true;
	rig.config.trails.max_exhaust = 0;
	EmitExhaust(rig.s, f, e, Views(air));
	KT1_CHECK_EQ(rig.Total(), 1u);
}
