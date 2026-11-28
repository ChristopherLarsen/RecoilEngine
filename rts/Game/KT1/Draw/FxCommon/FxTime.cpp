/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the effect clock of FxRandom.h, the half that reads FrameFacts (LUA-FREE D03). As the Lua effects'
// Now(): the sim's seconds plus the drawn frame's share of the step.

#include "Game/KT1/Draw/FxCommon/FxRandom.h"

#include <algorithm>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/Common/FrameFacts.h"

namespace KT1::FxDraw {

FxTime TimeOf(const FrameFacts& facts, const FxTime& previous) {
	FxTime t;
	t.step = facts.Step();
	t.frame = facts.Frame();
	if (!Core::Rate::IsSet()) return t;
	const float stepS = Core::Rate::StepSeconds();
	t.simNow = static_cast<float>(t.step) * stepS;
	t.now = (static_cast<float>(t.step) + facts.StepFraction()) * stepS;
	if (previous.frame != 0) t.delta = std::max(t.now - previous.now, 0.0f);
	return t;
}

} // namespace KT1::FxDraw
