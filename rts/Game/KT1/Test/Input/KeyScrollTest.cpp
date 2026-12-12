/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 19-014: edge and keyboard scrolling joined into one step.

#include <cmath>

#include "../KT1Test.h"
#include "Game/KT1/Core/Input/KeyScroll.h"

using namespace KT1::Core::Input;

KT1_CASE("CAMKEY-AXES", "19-014: keys and edge on one axis add to one push; opposites cancel; a diagonal is no faster") {
	const KeyScrollConfig cfg;
	const HeldTime none;
	ScrollInput in;
	in.keyRight = true;
	in.edgeRight = true;
	ScrollStep s = ScrollOf(in, none, none, cfg, 1.0f, 1.0f);
	KT1_CHECK_EQ(s.right, 1.0f);
	in = {};
	in.keyLeft = true;
	in.keyRight = true;
	KT1_CHECK_EQ(ScrollOf(in, none, none, cfg, 1.0f, 1.0f).right, 0.0f);
	in = {};
	in.keyRight = true;
	in.keyUp = true;
	s = ScrollOf(in, none, none, cfg, 1.0f, 1.0f);
	KT1_CHECK(std::fabs(std::sqrt(s.right * s.right + s.forward * s.forward) - 1.0f) < 1e-5f);
	KT1_CHECK(s.right > 0.0f && s.forward > 0.0f);
}

KT1_CASE("CAMKEY-ACCEL", "19-014: the longer a pan or turn is held the faster; the fast key doubles; letting go starts over") {
	const KeyScrollConfig cfg;
	ScrollInput in;
	in.keyUp = true;
	in.turnRight = true;
	HeldTime pan, turn;
	const ScrollStep first = ScrollOf(in, pan, turn, cfg, 1.0f, 1.0f);
	KT1_CHECK_EQ(first.forward, 1.0f);
	KT1_CHECK_EQ(first.turn, 1.0f);
	pan.Step(true, cfg.rampSeconds * 0.5f);
	turn.Step(true, cfg.rampSeconds * 0.5f);
	const ScrollStep mid = ScrollOf(in, pan, turn, cfg, 1.0f, 1.0f);
	KT1_CHECK(mid.forward > first.forward && mid.turn > first.turn);
	pan.Step(true, 10.0f);
	turn.Step(true, 10.0f);
	const ScrollStep full = ScrollOf(in, pan, turn, cfg, 1.0f, 1.0f);
	KT1_CHECK_EQ(full.forward, cfg.panBoost);
	KT1_CHECK_EQ(full.turn, cfg.turnBoost);
	in.fast = true;
	KT1_CHECK_EQ(ScrollOf(in, pan, turn, cfg, 1.0f, 1.0f).forward, cfg.panBoost * cfg.fastMult);
	pan.Step(false, 0.1f);
	KT1_CHECK_EQ(pan.seconds, 0.0f);
	in.turnRight = false;
	in.turnLeft = true;
	KT1_CHECK(ScrollOf(in, pan, turn, cfg, 1.0f, 2.0f).turn < 0.0f);
}

KT1_CASE("CAMKEY-SPEED", "19-014: the player's pan and turn speed scale the step; no input is no step") {
	const KeyScrollConfig cfg;
	const HeldTime none;
	ScrollInput in;
	KT1_CHECK(ScrollOf(in, none, none, cfg, 3.0f, 3.0f) == ScrollStep{});
	in.edgeDown = true;
	KT1_CHECK_EQ(ScrollOf(in, none, none, cfg, 0.5f, 1.0f).forward, -0.5f);
}
