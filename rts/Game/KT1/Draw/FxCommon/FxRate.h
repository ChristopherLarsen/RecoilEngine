/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: Core/Projectiles/EffectRate.h at the engine's rate, for the stock particle classes. Draw only.
// What a particle class takes in its constructor is per step of the running rate: the caller turns it (Fx::Speed and the rest). A
// class turns only its own numbers and what an effect set (CExpGenSpawnable::FramesToSteps).
#pragma once

#include "Game/KT1/Core/Projectiles/EffectRate.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Misc/GlobalConstants.h"

namespace KT1::Fx {

namespace Rate = KT1::Core::Projectiles::EffectRate;

inline constexpr bool STOCK = Rate::AtSet(GAME_SPEED);   // 30 steps a second: every line is as stock has it
inline constexpr float FRAMES = static_cast<float>(Rate::FramesAStep(GAME_SPEED));   // of 30, in one step
static_assert(Rate::FramesAStep(GAME_SPEED) * GAME_SPEED == KT1::Core::PerStep::SET_AT, "the effects need a rate that divides 30");

// a way, a growth or a loss a frame, and a gravity a frame a frame
template<class T> constexpr T Speed(const T& aFrame) { return aFrame * FRAMES; }
template<class T> constexpr T Gravity(const T& aFrame) { return aFrame * (FRAMES * FRAMES); }
constexpr float Steps(float frames) { return Rate::Steps(frames, GAME_SPEED); }
constexpr int LifeSteps(int frames) { return Rate::LifeSteps(frames, GAME_SPEED); }
constexpr float Keep(float aFrame) { return KT1::Core::PerStep::Keep(aFrame, GAME_SPEED); }
constexpr float Ease(float share) { return Rate::Ease(share, GAME_SPEED); }

// the time drawn, in steps from the last step (EffectRate.h)
inline float Ahead() { return Rate::Ahead(globalRendering->timeOffset, GAME_SPEED); }
inline float Between() { return Rate::Between(globalRendering->timeOffset, GAME_SPEED); }

} // namespace KT1::Fx
