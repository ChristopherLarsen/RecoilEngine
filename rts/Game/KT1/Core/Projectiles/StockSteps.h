/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: what the engine's own weapons and shots count or do once a step, for another rate (SIM-10HZ-PLAN step 1b).
// Their numbers were set at 30 steps a second. Counts go through Rate::Of30, ways, turns and shares through Common/PerStep.h; here is
//   the rest. The rate is given by the caller (GAME_SPEED), so all of it is known when the engine is built and every answer at 30 is
//   the one of before, to the last bit.
// No engine include, no allocation.

#ifndef KT1_CORE_PROJECTILES_STOCK_STEPS_H
#define KT1_CORE_PROJECTILES_STOCK_STEPS_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Projectiles::StockSteps {

// a life counted in steps of 1/30 s, not rounded
constexpr float Life(float steps, int32_t stepsPerSecond) {
	return steps * (static_cast<float>(stepsPerSecond) / static_cast<float>(PerStep::SET_AT));
}

// how many steps of 1/30 s one step holds: what must happen that often (a random walk, a puff of a trail) is done so many times a step
constexpr int32_t Repeats(int32_t stepsPerSecond) { return std::max<int32_t>(1, PerStep::SET_AT / stepsPerSecond); }
// how far back in the step the i-th of them lies: 0 is its end, where the shot is now
constexpr float Back(int32_t i, int32_t stepsPerSecond) { return static_cast<float>(i) / static_cast<float>(Repeats(stepsPerSecond)); }

// seconds of a weapon's data to steps: cut off at 30, as the engine always did; else the nearest, as the original counts its ticks
constexpr int32_t Steps(float seconds, int32_t stepsPerSecond) {
	const float steps = seconds * stepsPerSecond;
	return static_cast<int32_t>(stepsPerSecond == PerStep::SET_AT || steps < 0 ? steps : steps + 0.5f);
}
// a shot's life: the same, but a life that is given never becomes 0, which means "none given"
constexpr int32_t LifeSteps(float seconds, int32_t stepsPerSecond) {
	const int32_t steps = Steps(seconds, stepsPerSecond);
	return stepsPerSecond != PerStep::SET_AT && seconds > 0 ? std::max<int32_t>(1, steps) : steps;
}

// a bomb leaves while its fall ends behind the target by no more than 1/15 s of flight, or a step and a half where that is longer: one
// step alone lets a target that drives towards the carrier slip through between two looks. It leaves at the first look behind the
// target, so the room at the back costs no aim. along: how far the target lies ahead of where the bomb would land; step: the
// carrier's way a step
constexpr bool InBombWindow(float along, float step, int32_t stepsPerSecond) {
	return along <= 0.0f && along >= -std::max(Life(2.0f, stepsPerSecond), 1.5f) * step;
}

// a missile's arc is looked at in 8 parts; under 1/30 s a part the straight line does. partSteps: the length of a part in steps
constexpr bool ArcTooShort(float partSteps, int32_t stepsPerSecond) { return partSteps * PerStep::Speed(1.0f, stepsPerSecond) < 1.0f; }

// debris takes its unit's speed along, but of what is over 3 elmos in 1/30 s only the root. way: the unit's way a step, over that limit
inline float DebrisCarried(float way, int32_t stepsPerSecond) {
	return PerStep::Speed(3.0f + std::sqrt(way / PerStep::Speed(1.0f, stepsPerSecond) - 3.0f), stepsPerSecond);
}

// a missile with a trajectoryHeight, behind the top of its arc: the height of its direction after 1/30 s of easing towards its target's.
// ratio: how steep the way to the target is; under: it flies lower than its target. Done Repeats times a step
inline float EaseBehindApex(float dirY, float targetDirY, float ratio, bool under) {
	const float turn = std::fabs(targetDirY - dirY) * ratio;
	return ((targetDirY - dirY) > 0.0f && under) ? dirY + turn : dirY - turn;
}

} // namespace KT1::Core::Projectiles::StockSteps

#endif
