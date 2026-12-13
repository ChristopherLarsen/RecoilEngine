/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the animation part of scripts/pm/death.lua Killed: spins stop, each class poses as the
// Lua's M.Play in its order and values, and M.Throw's pieces explode and hide last.

#include <vector>

#include "Game/KT1/Core/UnitAnim/Death.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
}

KT1_CASE("ANM-DEATH-01", "burst: every spin stops, then each piece shatters (criteria off) and hides, in the given order") {
	DeathIn in;
	in.pieces = {4, 1, 7}; in.crit = false; in.shatterFlags = 9; in.delay = 0.2f;
	std::vector<DeathCall> c;
	Death::Play(in, c);
	KT1_CHECK_EQ(c.size(), size_t(9));
	KT1_CHECK(c[0].op == DTH_STOP_SPIN && c[0].piece == 4 && c[0].axis == 1 && c[0].speed == 5 && c[2].piece == 7);
	KT1_CHECK(c[3].op == DTH_EXPLODE && c[3].piece == 4 && c[3].flags == 9 && c[4].op == DTH_HIDE && c[4].piece == 4);
	in.crit = true;
	c.clear(); Death::Play(in, c);
	KT1_CHECK(c.size() == 6 && c[3].op == DTH_HIDE && c[5].op == DTH_HIDE);
}

KT1_CASE("ANM-DEATH-02", "topple, collapse and sink move the base by the variant over the delay; no base, no pose") {
	DeathIn in;
	in.base = 0; in.h = 10; in.delay = 0.5f; in.cls = DC_TOPPLE; in.variant = 3;
	std::vector<DeathCall> c;
	Death::Play(in, c);
	KT1_CHECK(c.size() == 2 && c[0].op == DTH_TURN && c[0].axis == 2 && c[0].dest == -1.4f && c[0].speed == 1.4f / 0.5f);
	KT1_CHECK(c[1].op == DTH_MOVE && c[1].axis == 1 && c[1].dest == -10 * 0.2f && c[1].speed == 10 * 0.2f / 0.5f);
	in.cls = DC_COLLAPSE; in.variant = 0;
	c.clear(); Death::Play(in, c);
	KT1_CHECK(c[0].op == DTH_MOVE && c[0].dest == -10 * 0.7f && c[1].op == DTH_TURN && c[1].axis == 2 && c[1].dest == 0.08f && c[1].speed == 0.1f);
	in.cls = DC_SINK; in.variant = 1;
	c.clear(); Death::Play(in, c);
	KT1_CHECK(c[0].op == DTH_TURN && c[0].dest == -0.5f && c[0].speed == 0.5f / 0.5f && c[1].dest == -10 * 1.2f);
	in.base = -1;
	c.clear(); Death::Play(in, c);
	KT1_CHECK(c.empty());
	in.thrown = {6}; in.throwFlags = 3;
	c.clear(); Death::Play(in, c);
	KT1_CHECK(c.size() == 2 && c[0].op == DTH_EXPLODE && c[0].flags == 3 && c[1].op == DTH_HIDE && c[1].piece == 6);
}

KT1_CASE("ANM-DEATH-SINK-WATER", "only a sinking unit over water is held for the slow sink") {
	KT1_CHECK_EQ(Death::Duration(DC_SINK, true, 0.3f, 4.0f), 8.0f);    // scale 0.5 clamps to 2: 8 s
	KT1_CHECK_EQ(Death::Duration(DC_SINK, true, 0.3f, 100.0f), 28.0f);  // clamps to 7: 28 s
	KT1_CHECK_EQ(Death::Duration(DC_SINK, false, 0.3f, 4.0f), 0.3f);
	KT1_CHECK_EQ(Death::Duration(DC_TOPPLE, true, 0.3f, 4.0f), 0.3f);
	KT1_CHECK_EQ(Death::Duration(DC_SINK, true, 40.0f, 4.0f), 40.0f);
}
