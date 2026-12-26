/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: an effect given in frames of 30, at 30 and at 10 steps a second (SIM-10HZ-PLAN 1f, sim-10hz-sites D31, D53-D55).
// Each case plays the stock rule once a frame and the turned values once a step, and compares them where a step ends.

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/Projectiles/EffectRate.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core;
using namespace KT1::Core::Projectiles;
namespace ER = KT1::Core::Projectiles::EffectRate;

namespace {

bool Close(float a, float b, float by) { return std::fabs(a - b) <= by; }

struct Mover { float x = 0.0f, v = 0.0f; };
void Step(Mover& m, float g, float drag) { m.x += m.v; m.v += g; m.v *= drag; }   // CSimpleParticleSystem::Update

// drags of the parity effects: 0.67 to 1; and 0, which the class starts with
constexpr float DRAGS[] = {1.0f, 0.99f, 0.95f, 0.9f, 0.8f, 0.67f};

} // namespace

KT1_CASE("FXRATE-30", "at 30 steps a second every value is the one the effect gave, bit for bit") {
	for (const float v : {0.0f, 0.02f, 0.07f, 0.2f, 0.3f, 0.7f, 0.95f, 0.999f, 1.0f, 3.7f, 45.0f}) {
		KT1_CHECK(ER::Steps(v, 30) == v && ER::Ease(v, 30) == v && PerStep::Speed(v, 30) == v && PerStep::Keep(v, 30) == v);
		const ER::Drag d = ER::DragOf(v, 30);
		KT1_CHECK(d.keep == v && d.way == 1.0f && d.gravityWay == 0.0f && d.gravity == 1.0f);
		const ER::Growth g = ER::GrowthOf(v, 30);
		KT1_CHECK(g.mod == v && g.growth == 1.0f);
		KT1_CHECK(ER::Ahead(v, 30) == v && ER::Between(v, 30) == 0.0f && 5.0f + ER::FallFirst(v, 30) == 5.0f);
	}
	for (int32_t n = -1; n < 100; ++n)
		KT1_CHECK(ER::WaitSteps(n, 30) == n && ER::LifeSteps(n, 30) == n);
}

KT1_RATE_CASE("FXRATE-PATH", "a particle stands where stock has it whenever a step ends, whatever its drag and gravity") {
	const int32_t S = testCase.StepsPerSecond(), n = ER::FramesAStep(S);
	for (const float drag : DRAGS) for (const float g : {0.0f, -0.1f, 0.25f}) {
		const ER::Drag d = ER::DragOf(drag, S);
		Mover stock = {0.0f, 4.0f}, ours = {0.0f, 4.0f * d.way + g * d.gravityWay};
		for (int32_t step = 0; step < 2 * S; ++step) {
			for (int32_t i = 0; i < n; ++i) Step(stock, g, drag);
			const Mover before = ours;
			Step(ours, g * d.gravity, d.keep);
			KT1_CHECK(Close(ours.x, stock.x, 1e-3f * (1.0f + std::fabs(stock.x))));
			// the draw goes back to where the step began
			KT1_CHECK(Close(ours.x - ER::SpeedBefore(ours.v, g * d.gravity, d.keep), before.x, 1e-3f * (1.0f + std::fabs(before.x))));
		}
	}
}

KT1_RATE_CASE("FXRATE-STOP", "a drag of 0 stops a particle after its first frame, at any rate") {
	const int32_t S = testCase.StepsPerSecond();
	const ER::Drag d = ER::DragOf(0.0f, S);
	Mover m = {0.0f, 4.0f * d.way + 2.0f * d.gravityWay};
	for (int32_t step = 0; step < S; ++step) Step(m, 2.0f * d.gravity, d.keep);
	KT1_CHECK(m.x == 4.0f && m.v == 0.0f);
}

KT1_RATE_CASE("FXRATE-FALL", "a part that falls before it moves is as low as stock's, and a turn that speeds up is as far round") {
	const int32_t S = testCase.StepsPerSecond(), n = ER::FramesAStep(S);
	constexpr float G = -0.13f;
	const float gStep = G * static_cast<float>(n * n);
	float stockV = 5.0f, stockY = 0.0f, v = 5.0f * n + ER::FallFirst(gStep, S), y = 0.0f;
	float stockW = 1.0f, stockA = 0.0f, w = 1.0f * n - ER::FallFirst(gStep, S), a = 0.0f;
	for (int32_t step = 0; step < 2 * S; ++step) {
		for (int32_t i = 0; i < n; ++i) { stockV += G; stockY += stockV; stockA += stockW; stockW += G; }
		v += gStep; y += v; a += w; w += gStep;
		KT1_CHECK(Close(y, stockY, 2e-3f * (1.0f + std::fabs(stockY))) && Close(a, stockA, 2e-3f * (1.0f + std::fabs(stockA))));
	}
}

KT1_RATE_CASE("FXRATE-SIZE", "a particle is as large as stock's whenever a step ends, and its draw knows the size before") {
	const int32_t S = testCase.StepsPerSecond(), n = ER::FramesAStep(S);
	for (const float mod : {1.0f, 0.97f, 0.5f}) {
		const ER::Growth g = ER::GrowthOf(mod, S);
		float stock = 2.0f, ours = 2.0f;
		for (int32_t step = 0; step < S; ++step) {
			for (int32_t i = 0; i < n; ++i) stock = stock * mod + 0.4f;
			const float before = ours;
			ours = ours * g.mod + 0.4f * g.growth;
			KT1_CHECK(Close(ours, stock, 1e-3f * (1.0f + stock)) && Close(ER::SizeBefore(ours, 0.4f * g.growth, g.mod), before, 1e-2f));
		}
	}
	KT1_CHECK(ER::SizeBefore(7.0f, 7.0f, 0.0f) == 7.0f);   // sizeMod 0: always the growth
}

KT1_RATE_CASE("FXRATE-EASE", "a size that nears its start size is as near it after a second") {
	const int32_t S = testCase.StepsPerSecond();
	for (const float share : {0.02f, 0.07f, 0.1f, 0.2f}) {
		float left = 1.0f, stock = 1.0f;
		for (int32_t i = 0; i < PerStep::SET_AT; ++i) stock -= stock * share;
		for (int32_t i = 0; i < S; ++i) left -= left * ER::Ease(share, S);
		KT1_CHECK(Close(left, stock, 1e-4f));
	}
}

// The commonest lives of the parity effects are 6, 4.5 and 3 frames; at 10 steps a second those are 2, 1.5 and 1 step.
KT1_RATE_CASE("FXRATE-SEEN", "a particle of a few frames is drawn from its start to its end, for its own time, at any rate") {
	const int32_t S = testCase.StepsPerSecond();
	constexpr int32_t DRAWS = 20;   // a step
	for (const float frames : {2.0f, 3.0f, 4.5f, 6.0f, 9.0f, 31.0f}) {
		const float decay = 1.0f / ER::Steps(frames, S);
		float life = 0.0f, first = 2.0f, last = -1.0f;
		int32_t drawn = 0;
		bool ended = false;
		for (int32_t step = 0; step < 2 * S; ++step) {
			if (life < 1.0f || S != PerStep::SET_AT) life += decay;   // CSimpleParticleSystem::Update
			for (int32_t i = 0; i < DRAWS; ++i) {
				const float shown = life + decay * ER::Between(static_cast<float>(i) / DRAWS, S);
				if (shown >= 1.0f) { ended = true; continue; }
				KT1_CHECK(!ended);   // its last step is not drawn again
				first = std::min(first, shown); last = std::max(last, shown);
				++drawn;
			}
		}
		const float seconds = static_cast<float>(drawn) / (DRAWS * S), told = frames / PerStep::SET_AT;
		KT1_CHECK(drawn > 0 && ended);
		if (S == PerStep::SET_AT) continue;   // stock: never the first frame, and only whole steps
		KT1_CHECK(Close(seconds, told, 1.5f / (DRAWS * S)) && first < 0.01f && last > 1.0f - 2.0f * decay / DRAWS);
	}
}

// A hit's effects are made after the step's update. Without a step of their own they were drawn at an age below 0 for one step, and a
// colour below 0 comes out white (the X commander's upgrade beam at 10 steps a second, 2026-12-25).
KT1_CASE("FXRATE-NEW", "an effect made after the update has its first step at once, and no effect has two in one step") {
	std::vector<int32_t> steps(5, 1);   // five that the update has moved
	std::size_t done = steps.size();
	const auto size = [&] { return steps.size(); };
	const auto step = [&](std::size_t from, std::size_t to) {
		for (std::size_t i = from; i < to; ++i) {
			++steps[i];
			if (i == 6) steps.push_back(0);   // a spawner's child
		}
	};
	ER::StepNew(done, size, step);
	KT1_CHECK(done == 5 && steps == std::vector<int32_t>(5, 1));
	steps.resize(8, 0);
	ER::StepNew(done, size, step);
	KT1_CHECK(done == 9 && steps == std::vector<int32_t>(9, 1));
	ER::StepNew(done, size, step);   // the next drawn frame of the same step
	KT1_CHECK(steps == std::vector<int32_t>(9, 1));
	// one that makes another each time does not hold the frame up
	std::vector<int32_t> endless(1, 0);
	done = 0;
	ER::StepNew(done, [&] { return endless.size(); }, [&](std::size_t, std::size_t) { endless.push_back(0); });
	KT1_CHECK(done < endless.size() && endless.size() < 10);
}

KT1_RATE_CASE("FXRATE-FLAME", "a muzzle flame of 1 to 9 frames burns as long as stock's and is gone after") {
	const int32_t S = testCase.StepsPerSecond();
	constexpr int32_t DRAWS = 30;   // a step: whole parts of a frame at both rates
	for (int32_t ttl = 1; ttl <= 9; ++ttl) {
		int32_t drawn = 0, over = -1;
		for (int32_t step = 0; over < 0; ++step) {   // CBitmapMuzzleFlame: Update, then the draws; deleted before the next Update
			if (ER::FlameOver(step, ttl, S)) over = step;
			for (int32_t i = 0; i < DRAWS; ++i) drawn += ER::FlameLit(ER::FlameFrames(step, static_cast<float>(i) / DRAWS, S), ttl);
			KT1_CHECK(step < S);
		}
		KT1_CHECK(Close(static_cast<float>(drawn) / (DRAWS * S), static_cast<float>(ttl + 1) / PerStep::SET_AT, 1.01f / (DRAWS * S)));
		if (S == PerStep::SET_AT) KT1_CHECK_EQ(over, ttl);   // stock: deleteMe |= (ttl-- == 0)
	}
}

KT1_RATE_CASE("FXRATE-WAIT", "a layer that waits starts within half a step of its time, and one that does not wait does not") {
	const int32_t S = testCase.StepsPerSecond();
	KT1_CHECK_EQ(ER::WaitSteps(0, S), 0);
	for (int32_t frames = 1; frames < 200; ++frames) {
		const float at = static_cast<float>(ER::WaitSteps(frames, S)) / S;
		KT1_CHECK(Close(at, static_cast<float>(frames) / PerStep::SET_AT, 0.5f / S + 1e-5f));
		const int32_t life = ER::LifeSteps(frames, S);
		KT1_CHECK(life >= 1 && life * PerStep::SET_AT >= frames * S && (life - 1) * PerStep::SET_AT < frames * S);
	}
}
