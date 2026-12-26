/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Projectiles: EffectRate - what an effect holds in frames of 30, for another number of steps a second (SIM-10HZ-PLAN 1f).
// The effect data (explosion generators) stays in frames of 30 at every rate. The engine turns it into steps once, when an effect is
//   made (CExpGenSpawnable::FramesToSteps); a particle class turns its own numbers with the same functions. Nothing is turned at 30.
// A particle moves by whole steps, so a step of the slower rate must end where the frames it stands for end. Drag and growth are
//   powers and their sums, worked out by playing those frames once (the rate must divide 30, as PerStep::Keep). For the same reason
//   an effect of a few frames lives for one or two steps: at another rate than 30 it is drawn between its last two steps, on the
//   clock the units are drawn on, so it starts at its first moment and ends inside a step.
// No engine include, no allocation.

#ifndef KT1_CORE_PROJECTILES_EFFECT_RATE_H
#define KT1_CORE_PROJECTILES_EFFECT_RATE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::Projectiles::EffectRate {

constexpr bool AtSet(int32_t stepsPerSecond) { return stepsPerSecond == PerStep::SET_AT; }
constexpr int32_t FramesAStep(int32_t stepsPerSecond) { return PerStep::SET_AT / stepsPerSecond; }

// a life or an age in frames, in steps; not rounded
constexpr float Steps(float frames, int32_t stepsPerSecond) {
	return AtSet(stepsPerSecond) ? frames : frames * (static_cast<float>(stepsPerSecond) / static_cast<float>(PerStep::SET_AT));
}
// a wait in whole frames: the nearest step, and none may be left of it (Rate::Of30 keeps at least one)
constexpr int32_t WaitSteps(int32_t frames, int32_t stepsPerSecond) {
	if (AtSet(stepsPerSecond) || frames <= 0) return frames;
	return (frames * stepsPerSecond + PerStep::SET_AT / 2) / PerStep::SET_AT;
}
// a life in whole frames: the steps that hold all of it, at least one; what is drawn ends inside the last one
constexpr int32_t LifeSteps(int32_t frames, int32_t stepsPerSecond) {
	if (AtSet(stepsPerSecond) || frames <= 0) return frames;
	return std::max<int32_t>(1, (frames * stepsPerSecond + PerStep::SET_AT - 1) / PerStep::SET_AT);
}

// a share of the way left that is gone each frame (x += (to - x) * share)
constexpr float Ease(float share, int32_t stepsPerSecond) {
	return AtSet(stepsPerSecond) ? share : 1.0f - PerStep::Keep(1.0f - share, stepsPerSecond);
}

// x += v; v = (v + g) * drag, once a frame: what a step needs so that every step ends where its frames end
struct Drag {
	float keep = 1.0f;          // of the speed, a step: v = (v + g * gravity) * keep
	float way = 1.0f;           // the first step's speed: v0 * way + g * gravityWay
	float gravityWay = 0.0f;
	float gravity = 1.0f;
};
constexpr Drag DragOf(float drag, int32_t stepsPerSecond) {
	if (AtSet(stepsPerSecond)) return {drag, 1.0f, 0.0f, 1.0f};
	Drag d = {1.0f, 0.0f, 0.0f, 0.0f};
	float fall = 0.0f;   // the speed gravity alone has given
	for (int32_t i = FramesAStep(stepsPerSecond); i > 0; --i) {
		d.way += d.keep;
		d.keep *= drag;
		d.gravityWay += fall;
		fall = (fall + 1.0f) * drag;
	}
	if (d.keep != 0.0f)
		d.gravity = (fall * d.way + d.gravityWay * (1.0f - d.keep)) / d.keep;
	return d;
}

// v = v + g; x += v, once a frame, with the g of a step already: a step's fall is a little deeper than its frames' and the first speed
// makes up for it. The same for an angle that turns faster each frame, whose order is the other way round (minus this)
constexpr float FallFirst(float gravityAStep, int32_t stepsPerSecond) {
	const float n = static_cast<float>(FramesAStep(stepsPerSecond));
	return -gravityAStep * (n - 1.0f) / (2.0f * n);
}

// size = size * mod + growth, once a frame
struct Growth { float mod = 1.0f; float growth = 1.0f; };   // growth: times the growth a frame
constexpr Growth GrowthOf(float mod, int32_t stepsPerSecond) {
	if (AtSet(stepsPerSecond)) return {mod, 1.0f};
	Growth g = {1.0f, 0.0f};
	for (int32_t i = FramesAStep(stepsPerSecond); i > 0; --i) {
		g.growth += g.mod;
		g.mod *= mod;
	}
	return g;
}

// The time drawn, in steps from the last step, at `offset` of the way to the next one.
// Ahead: a value that stock draws ahead of its last step. Between: one that stock draws as the last step left it.
constexpr float Ahead(float offset, int32_t stepsPerSecond) { return AtSet(stepsPerSecond) ? offset : offset - 1.0f; }
constexpr float Between(float offset, int32_t stepsPerSecond) { return AtSet(stepsPerSecond) ? 0.0f : offset - 1.0f; }

// An effect made after a step's effects have moved (a hit's is made when the frame is drawn) has had no step yet, and between its last
// two steps it would have an age below 0: such an effect gets its first step at once. `done`: how many of the list have had theirs;
// new ones stand at its end. step(from, to) may add more (a spawner's); a chain that never ends is left to the next steps.
template<class Size, class Step> constexpr void StepNew(std::size_t& done, Size size, Step step) {
	constexpr int32_t ROUNDS = 4;   // DESIGN
	for (int32_t i = 0; i < ROUNDS && done < size(); ++i) {
		const std::size_t from = done, to = size();
		done = to;
		step(from, to);
	}
}

// what a particle had a step before: undoes one step
constexpr float SpeedBefore(float speed, float gravity, float keep) { return keep != 0.0f ? speed / keep - gravity : 0.0f; }
constexpr float SizeBefore(float size, float growth, float mod) { return mod != 0.0f ? (size - growth) / mod : size; }

// a flame (CBitmapMuzzleFlame) of `ttl` frames made in step 0 and drawn `offset` past step `step`: stock draws it for ttl + 1 frames
constexpr float FlameFrames(int32_t step, float offset, int32_t stepsPerSecond) {
	return (static_cast<float>(step) + offset) * static_cast<float>(FramesAStep(stepsPerSecond));
}
constexpr bool FlameLit(float frames, int32_t ttl) { return frames < static_cast<float>(ttl + 1); }
// its last step: nothing of it is left to draw after this one
constexpr bool FlameOver(int32_t step, int32_t ttl, int32_t stepsPerSecond) { return !FlameLit(FlameFrames(step + 1, 0.0f, stepsPerSecond), ttl); }

} // namespace KT1::Core::Projectiles::EffectRate

#endif
