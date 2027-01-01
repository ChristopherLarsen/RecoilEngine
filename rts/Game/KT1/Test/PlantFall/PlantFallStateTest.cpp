/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rules PlantFall and PassHold (map_plants, mov_own_pass): by hand from the Lua.
#include "Game/KT1/Core/PassHold/PassHoldState.h"
#include "Game/KT1/Core/PlantFall/PlantFallState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

#include <algorithm>
#include <cmath>

namespace PF = KT1::Core::PlantFall;
namespace Registry = KT1::Core::Registry;

namespace {
template<class S> bool Back(S& s, S& t) {
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn b(r);
	b(t);
	return b.Ok();
}
}

KT1_CASE("PLANTFALL-RECLAIM", "breaking a cluster keeps zero natural reclaim, damage and partial reclaim on the new singles") {
	const auto empty = PF::InheritYield(6, 76.67f, 0, 0, 1);
	float mass = 0.5f, remaining = mass;
	empty.Apply(mass, remaining);
	KT1_CHECK_EQ(mass, 0.0f);
	KT1_CHECK_EQ(remaining, 0.0f);
	const auto damaged = PF::InheritYield(6, 76.67f, 3, 38.335f, 0.25f);
	mass = 0.5f;
	float energy = 5, left = energy;
	damaged.Apply(mass, remaining);
	damaged.Apply(energy, left);
	KT1_CHECK_EQ(mass, 0.25f);
	KT1_CHECK_EQ(remaining, 0.0625f);
	KT1_CHECK_EQ(energy, 2.5f);
	KT1_CHECK_EQ(left, 0.625f);
	KT1_CHECK_EQ(PF::InheritYield(0, 20, 0, 40, 1).scale, 2.0f);
	KT1_CHECK_EQ(PF::InheritYield(6, 76.67f, 6, 76.67f, 1).scale, 1.0f);
}

KT1_CASE("PLANTFALL-SHOTS-PASS", "MAP-002 R7, setting off (the default): a shot, a beam and a mover pass every plant, standing or fallen") {
	KT1_CHECK_EQ(PF::Values{}.blockShots, 0);
	for (const bool fallen : {false, true}) {
		const PF::Meets m = PF::MeetsOf(fallen, false);
		KT1_CHECK(!m.shots);
		KT1_CHECK(!m.rays);
		KT1_CHECK(!m.movers);
	}
}
KT1_CASE("PLANTFALL-SHOTS-STOP", "MAP-002 R7, setting on: a standing plant stops shots and rays, a fallen one does not; movers pass both") {
	const PF::Meets up = PF::MeetsOf(false, true);
	KT1_CHECK(up.shots);
	KT1_CHECK(up.rays);
	KT1_CHECK(!up.movers);
	const PF::Meets down = PF::MeetsOf(true, true);
	KT1_CHECK(!down.shots);
	KT1_CHECK(!down.rays);
	KT1_CHECK(!down.movers);
}
KT1_CASE("PLANTFALL-SHOTS-SAVE", "MAP-002 R7: the setting is part of the saved state, so a loaded match keeps the rule it began with") {
	PF::State s, t;
	s.values.blockShots = 1;
	KT1_CHECK(Back(s, t) && t.values.blockShots == 1);
}

KT1_CASE("PLANTFALL-DRAW", "MAP-002 R4b: the draw stays in its range and depends on the id only") {
	for (int32_t id = 0; id < 500; ++id) {
		const float v = PF::Draw(id, 1, 20, 30);
		KT1_CHECK(v >= 19 && v <= 31 && v == PF::Draw(id, 1, 20, 30));   // float rounds the hash past its range by a little
	}
}
// lua/proptree.lua:165, 168: SinkAway(-0.1), then 100 ticks until it is removed; faf-re moho/entity/MotorSinkAway.cpp:284-289 moves it by
// -0.1 x 0.1 map units each tick. The original asks for no size, and neither does SinkY.
KT1_CASE("PLANTFALL-SINK", "MAP-002 R4b: a fallen tree sinks 0.8 elmos a second, 8 in the 10 s until it is removed") {
	constexpr float DEPTH = 100 * 0.1f * 0.1f * 8;                         // ticks, the call's number, map units a tick, elmos: plantfall.lua depth
	constexpr int32_t SINKS = 1000, GONE = SINKS + 300;                    // steps, 30 a second
	const auto y = [](int32_t f) { return PF::SinkY(100, DEPTH, f, SINKS, GONE); };
	KT1_CHECK(y(SINKS) == 100);
	for (int32_t s = 0; s < 10; ++s) KT1_CHECK(std::fabs(y(SINKS + 30 * s) - y(SINKS + 30 * (s + 1)) - 0.8f) < 1e-3f);
	KT1_CHECK(std::fabs(y(GONE) - 92) < 1e-3f);
}
KT1_CASE("PLANTFALL-FELLDRAW", "MAP-002 R3b, case M: felling draws lie in [0, 1); 1000 at chance 0.1 pass 72 to 128 times") {
	int pass = 0;
	for (uint32_t n = 0; n < 1000; ++n) {
		const float u = PF::FellDraw(n);
		KT1_CHECK(u >= 0.0f && u < 1.0f && u == PF::FellDraw(n));
		if (u < 0.1f) ++pass;
	}
	KT1_CHECK(pass >= 72 && pass <= 128);
}
KT1_CASE("PLANTFALL-FELLSAVE", "R3b: the last felling impact and the draw count are saved") {
	PF::State s, t;
	s.lastFellX = 100;
	s.lastFellZ = 200;
	s.fellDraws = 7;
	s.values.fellFraction = 0.75f;
	KT1_CHECK(Back(s, t) && t.lastFellX == 100 && t.lastFellZ == 200 && t.fellDraws == 7 && t.values.fellFraction == 0.75f);
}
KT1_CASE("PLANTFALL-AWAY", "R4: it falls away from the toucher; at the centre along x by parity") {
	float x = 0, z = 0;
	PF::Direction(10, 0, 5, 0, 3, x, z);
	KT1_CHECK(x == 1 && z == 0);
	PF::Direction(5, 5, 5, 5, 3, x, z);
	KT1_CHECK(x == -1 && z == 0);
	PF::Direction(5, 5, 5, 5, 4, x, z);
	KT1_CHECK(x == 1);
}
KT1_CASE("PLANTFALL-PIECES", "02-049/055: resolve numbered child pieces without altering embedded numbers") {
	KT1_CHECK(PF::UnnumberedPiece("plant2_tall_03") == "plant2_tall");
	KT1_CHECK(PF::UnnumberedPiece("fern12") == "fern");
	KT1_CHECK(PF::UnnumberedPiece("fir_") == "fir_");
	KT1_CHECK(PF::UnnumberedPiece("001").empty());
}

KT1_CASE("PLANTFALL-BODY", "PARITY MO13a: a T1 tank 0.7 x 1.1 map units fells the tree 0.3 from its line, not the one 0.9 beside it; it turns with the unit") {
	KT1_CHECK(PF::BodyOverTree(2.4f, 0, 0, 1, 2.8f, 4.4f) > 0);
	KT1_CHECK(PF::BodyOverTree(7.2f, 0, 0, 1, 2.8f, 4.4f) <= 0);
	KT1_CHECK(PF::BodyOverTree(0, 4.0f, 0, 1, 2.8f, 4.4f) > 0);
	KT1_CHECK(PF::BodyOverTree(0, 4.0f, 1, 0, 2.8f, 4.4f) <= 0);
}

KT1_CASE("PLANTFALL-CLUSTER-END", "bug 24: a tank over the end tree of a wide cluster touches it, far from the cluster's middle; between the trees and beside it, it does not") {
	const std::vector<PF::Stem> stems = {{100, 200}, {80, 200}, {122, 204}};   // TEST-ONLY: 42 elmos long, its middle at (100, 200)
	KT1_CHECK(PF::AnyStemWithin(stems, 128, 204, 10));
	KT1_CHECK(!PF::StemWithin(100 - 128, 200 - 204, 10));   // the old test, by the middle alone
	KT1_CHECK(!PF::AnyStemWithin(stems, 140, 204, 10));
	KT1_CHECK(!PF::AnyStemWithin({}, 100, 200, 10));
}

KT1_CASE("PLANTFALL-CONTACT", "02-043/050: stem contact fells once, a nearby canopy only sways") {
	KT1_CHECK(PF::StemWithin(3, -4, 5));
	KT1_CHECK(!PF::StemWithin(4, -4, 5));
	PF::State s;
	auto& bend = s.swaying[12];
	PF::Whack(bend, 0, 1, 0.052f, false, 0);
	PF::StepFall(bend, s.values);
	const auto before = bend;
	auto broken = s.TakeSway(12);
	PF::Whack(broken, 1, 0, 0.01f, true, 1.57f);
	KT1_CHECK(s.swaying.empty() && broken.broken);
	KT1_CHECK_EQ(broken.fallAngle, before.fallAngle);
	KT1_CHECK_EQ(broken.angVel, before.angVel + 0.01f);
	KT1_CHECK_EQ(s.TakeSway(12).fallAngle, 0.0f);
}

KT1_CASE("PLANTFALL-RECYCLE", "02-049/054: a new feature cannot inherit pending splits or sink ticks") {
	PF::State s;
	s.toBreak = {7, 3, 7};
	s.fallen[7].flat = true;
	s.sinking = {4, 7};
	s.burning[7] = 23;
	s.Forget(7);
	KT1_CHECK(s.toBreak.size() == 1 && s.toBreak.front() == 3);
	KT1_CHECK(s.sinking.size() == 1 && s.sinking.front() == 4);
	KT1_CHECK(s.fallen.empty() && s.burning.empty());
}

KT1_CASE("PLANTFALL-SWING", "16-053: a broken whack reaches lying flat over several ticks, not one") {
	PF::Fall f;
	PF::Values v;
	PF::Whack(f, 1.0f, 0.0f, 0.01f, true, std::atan2(1.0f, 0.0f));
	KT1_CHECK(f.broken && f.hit && f.angVel == 0.01f);
	KT1_CHECK(std::fabs(f.fallDir - std::atan2(1.0f, 0.0f)) < 1e-6f);
	PF::StepFall(f, v);
	KT1_CHECK(f.fallAngle > 0.0f && f.fallAngle < 1.57f);   // not flat in one tick
	int ticks = 1;
	while (f.fallAngle < 1.57f && ticks < 1000) {
		PF::StepFall(f, v);
		++ticks;
	}
	KT1_CHECK(ticks > 1 && ticks < 1000 && f.fallAngle >= 1.57f && f.fallAngle <= 1.5708f && f.angVel == 0.0f);
}
KT1_CASE("PLANTFALL-TILT", "recheck 02-043: during a broken swing the plant leans toward the whack tick by tick, never away, never in one snap") {
	PF::Fall f;
	PF::Values v;
	const float nx = 0.6f, nz = 0.8f;                        // the whack's way (unit length)
	PF::Whack(f, nx, nz, 0.01f, true, std::atan2(nx, nz));
	float lastLean = 0.0f, lastY = 1.0f;
	int mid = 0, ticks = 0;
	while (f.fallAngle < 1.57f && ticks < 1000) {
		PF::StepFall(f, v);
		++ticks;
		float x = 0, y = 0, z = 0;
		PF::TiltUp(std::sin(f.fallAngle), std::cos(f.fallAngle), std::sin(f.fallDir), std::cos(f.fallDir), x, y, z);
		const float lean = x * nx + z * nz;                  // how far the up vector leans along the whack
		KT1_CHECK(lean >= lastLean - 1e-6f && y <= lastY + 1e-6f);   // monotone toward the fall
		KT1_CHECK(std::fabs(x * nz - z * nx) < 1e-4f);       // no sideways lean: the tip axis is the whack's
		KT1_CHECK(std::fabs(x * x + y * y + z * z - 1.0f) < 1e-4f);
		if (lean > 0.05f && lean < 0.95f) ++mid;             // a sample part-way down
		lastLean = lean;
		lastY = y;
	}
	KT1_CHECK(mid >= 2 && lastLean > 0.999f && lastY < 0.01f);   // several tilted frames, then flat along the whack
}
KT1_CASE("PLANTFALL-SWAY", "16-053: an unbroken small whack swings back toward upright") {
	PF::Fall f;
	PF::Values v;
	PF::Whack(f, 0.0f, 1.0f, 0.05f, false, std::atan2(0.0f, 1.0f));
	KT1_CHECK(!f.broken && f.hit);
	float peak = 0.0f;
	for (int i = 0; i < 30; ++i) {
		PF::StepFall(f, v);
		if (f.fallAngle > peak) peak = f.fallAngle;
	}
	KT1_CHECK(peak > 0.0f && f.fallAngle < peak);
}
KT1_CASE("PLANTFALL-FLIP", "16-053: a negative angle flips the swing and turns the fall direction") {
	PF::Fall f;
	PF::Values v;
	f.broken = true;
	f.fallAngle = -0.1f;
	f.angVel = -0.1f;
	f.fallDir = 0.5f;
	PF::StepFall(f, v);
	KT1_CHECK(f.fallAngle > 0.0f && f.angVel > 0.0f);
	KT1_CHECK(std::fabs(f.fallDir - (0.5f + 3.14159265f)) < 1e-4f);
}
KT1_CASE("PLANTFALL-SWAY-SETTLE", "20-002: a brush at the sway kick peaks near it and settles upright, unbroken, within 60 ticks") {
	PF::Fall f;
	PF::Values v;
	PF::Whack(f, 0.0f, 1.0f, 0.052f, false, std::atan2(0.0f, 1.0f));
	KT1_CHECK(!f.broken && f.hit && !PF::Settled(f));
	float peak = 0.0f;
	int ticks = 0;
	while (!PF::Settled(f) && ticks < 60) {
		PF::StepFall(f, v);
		++ticks;
		if (f.fallAngle > peak) peak = f.fallAngle;
	}
	KT1_CHECK(PF::Settled(f) && ticks <= 60 && peak > 0.04f && peak < 0.06f && !f.broken && std::fabs(f.fallAngle) < 0.002f);
}
KT1_CASE("PLANTFALL-SWAY-LATCH", "20-002: until broken a whack re-aims and sets the latch; once broken only the kick adds") {
	PF::Fall f;
	const float dirA = std::atan2(0.0f, 1.0f);
	const float dirB = std::atan2(1.0f, 0.0f);
	const float dirC = std::atan2(0.0f, -1.0f);
	PF::Whack(f, 0.0f, 1.0f, 0.02f, false, dirA);
	KT1_CHECK(!f.broken && f.hit && std::fabs(f.fallDir - dirA) < 1e-6f && std::fabs(f.angVel - 0.02f) < 1e-6f);
	PF::Whack(f, 1.0f, 0.0f, 0.03f, true, dirB);
	KT1_CHECK(f.broken && f.hit && std::fabs(f.fallDir - dirB) < 1e-6f && std::fabs(f.angVel - 0.05f) < 1e-5f);
	PF::Whack(f, 0.0f, -1.0f, 0.04f, true, dirC);
	KT1_CHECK(f.broken && std::fabs(f.fallDir - dirB) < 1e-6f && std::fabs(f.angVel - 0.09f) < 1e-5f);
}
KT1_CASE("PLANTFALL-SWAY-SAVE", "20-002: a swaying plant round-trips through the save walker") {
	PF::State s, t;
	PF::Fall sway;
	sway.fallAngle = 0.03f;
	sway.angVel = -0.01f;
	sway.fallDir = 0.5f;
	sway.broken = false;
	sway.hit = true;
	s.swaying[7] = sway;
	KT1_CHECK(Back(s, t) && t.swaying.size() == 1 && t.swaying[7].fallAngle == 0.03f && t.swaying[7].angVel == -0.01f && t.swaying[7].fallDir == 0.5f && !t.swaying[7].broken && t.swaying[7].hit);
}
KT1_CASE("PLANTFALL-SINGLES", "a cluster breaks into its biome's single plants, else any") {
	PF::State s, t;
	s.singlesOf.push_back({"a", {4, 5}});
	s.anySingles = {6};
	KT1_CHECK(s.Singles("a").size() == 2 && s.Singles("b")[0] == 6);
	s.fallen[8] = {1, 2, 3, 4, 5, 6, 0, 1, true};
	s.sinking = {8};
	s.defs[2].biome = "a";
	KT1_CHECK(Back(s, t) && t.fallen[8].noFire && t.fallen[8].goneAt == 4 && t.DefOf(2)->biome == "a" && t.sinking.size() == 1 && t.Singles("a")[1] == 5);
}
KT1_CASE("PASSHOLD-SAVE", "the saved holds come back") {
	KT1::Core::PassHold::State s, t;
	s.open[4] = {9, true, false};
	s.sent[9] = 77;
	s.sizes[1] = 12;
	KT1_CHECK(Back(s, t) && t.open[4].heavy == 9 && t.open[4].blocking && !t.open[4].solid && t.sizes[1] == 12 && t.sent[9] == 77);
}

KT1_CASE("PASS-GIVES-UP", "a heavy unit has its steps for all its trips off light ones, counted from the first") {
	namespace PH = KT1::Core::PassHold;
	KT1_CHECK(!PH::GivesUp(1000, 1000, 90) && !PH::GivesUp(1000, 1089, 90));
	KT1_CHECK(PH::GivesUp(1000, 1090, 90) && PH::GivesUp(1000, 5000, 90));
	KT1_CHECK(!PH::GivesUp(PH::GAVE_UP, 5000, 90));   // once
}

KT1_CASE("PLANT-SWAY-SPRING", "20-002: a bend under the threshold springs back: it leans, swings back toward upright, overshoots less each time, and settles upright unbroken") {
	PF::Fall f;
	PF::Values v;
	KT1_CHECK(PF::Push(f, 1.0f, 0.0f, 0.052f, std::atan2(1.0f, 0.0f), 0.07f));
	KT1_CHECK(!f.broken && f.hit);
	float peak = 0.0f;
	int ticks = 0;
	while (!PF::Settled(f) && ticks < 200) {
		PF::StepFall(f, v);
		++ticks;
		KT1_CHECK(f.fallAngle >= 0.0f && f.fallAngle < 0.2f && !f.broken);
		peak = std::max(peak, f.fallAngle);
	}
	KT1_CHECK(peak > 0.03f && ticks > 1 && ticks < 60 && PF::Settled(f));
}
KT1_CASE("PLANT-SWAY-UPROOT", "20-002: one brush bends, a push held into the next tick crosses the uproot threshold; a hard push uproots at once") {
	PF::Fall f;
	PF::Values v;
	const float dir = std::atan2(0.0f, 1.0f);
	KT1_CHECK(PF::Push(f, 0.0f, 1.0f, 0.052f, dir, 0.07f));   // under: bends
	PF::StepFall(f, v);
	const PF::Fall before = f;
	KT1_CHECK(!PF::Push(f, 0.0f, 1.0f, 0.052f, dir, 0.07f));  // over: uprooted, the bend left as it was
	KT1_CHECK(f.angVel == before.angVel && f.fallAngle == before.fallAngle && !f.broken);
	PF::Fall g;
	KT1_CHECK(!PF::Push(g, 0.0f, 1.0f, 0.08f, dir, 0.07f) && !g.hit);   // one push over the threshold
	PF::Fall h;                                                          // a settled plant takes a brush again
	KT1_CHECK(PF::Push(h, 0.0f, 1.0f, 0.052f, dir, 0.07f));
	for (int i = 0; i < 100 && !PF::Settled(h); ++i) PF::StepFall(h, v);
	KT1_CHECK(PF::Settled(h) && PF::Push(h, 0.0f, 1.0f, 0.052f, dir, 0.07f));
}
KT1_CASE("PLANTFALL-MOTOR-RATE", "the fall motor matches the original: accel 0.1, spring 0.5, damp 0.5, uproot 0.1, stepped every third 30 Hz frame (10 Hz)") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	const PF::Values v;
	KT1_CHECK(v.accel == 0.1f && v.spring == 0.5f && v.damp == 0.5f && v.uproot == 0.1f);
	KT1_CHECK(KT1::Core::Rate::Every(PF::FALL_STEP_S) == 3);
}

KT1_RATE_CASE("PLANTFALL-MOTOR-STEPS", "RR-27: the fall motor steps ten times a second, whatever the steps a second") {
	const int sps = testCase.StepsPerSecond();
	int steps = 0;
	for (int f = 1; f <= sps; ++f) steps += f % KT1::Core::Rate::Every(PF::FALL_STEP_S) == 0;
	KT1_CHECK_EQ(steps, 10);
}
