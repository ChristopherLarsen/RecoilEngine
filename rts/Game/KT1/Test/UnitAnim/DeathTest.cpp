/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the animation part of scripts/pm/death.lua Killed: spins stop, each class poses as the
// Lua's M.Play in its order and values, and M.Throw's pieces explode and hide last.

#include <string>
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

KT1_CASE("ANM-DEATH-POSE", "the animated body stays attached while other debris keeps its throw order") {
	for (const auto cls: {DC_TOPPLE, DC_COLLAPSE}) {
		DeathIn in;
		in.cls = cls; in.base = 2; in.delay = 1; in.h = 10;
		in.thrown = {4, 2, 3}; in.throwFlags = 1; in.attachedFlag = 8;
		std::vector<DeathCall> calls;
		Death::Play(in, calls);
		KT1_CHECK(calls.size() == 7);
		KT1_CHECK(calls[2].op == DTH_EXPLODE && calls[2].piece == 4 && calls[2].flags == 1 && calls[3].op == DTH_HIDE);
		KT1_CHECK(calls[4].op == DTH_EXPLODE && calls[4].piece == 2 && calls[4].flags == 9);
		KT1_CHECK(calls[5].op == DTH_EXPLODE && calls[5].piece == 3 && calls[5].flags == 1 && calls[6].op == DTH_HIDE);
	}
}

KT1_CASE("ANM-DEATH-DS141-THROWN", "DS-000141: a ground death throws 1, 2, 3 or 5 pieces, turret first, never the base; a burst, crash or sink throws none") {
	const std::vector<std::string> names = {"wheel1", "base", "leg1", "Barrel1", "hull", "turret1", "gun1", "arm1"};
	using List = std::vector<int32_t>;
	KT1_CHECK((Death::Thrown(DC_TOPPLE, names, 1, 9.9f) == List{5}));
	KT1_CHECK((Death::Thrown(DC_TOPPLE, names, 1, 10.0f) == List{5, 3}));
	KT1_CHECK((Death::Thrown(DC_COLLAPSE, names, 1, 22.0f) == List{5, 3, 6}));
	KT1_CHECK((Death::Thrown(DC_COLLAPSE, names, 1, 44.0f) == List{5, 3, 6, 2, 7}));
	KT1_CHECK(Death::Thrown(DC_BURST, names, 1, 44.0f).empty());
	KT1_CHECK(Death::Thrown(DC_CRASH, names, 1, 44.0f).empty());
	KT1_CHECK(Death::Thrown(DC_SINK, names, 1, 44.0f).empty());
	KT1_CHECK((Death::Thrown(DC_TOPPLE, {"base", "turret2", "turret1"}, 0, 44.0f) == List{2, 1}));   // only what the model has, by name
	KT1_CHECK((Death::Thrown(DC_TOPPLE, {"root", "hull"}, 0, 44.0f) == List{1}));                     // the base by its number
	KT1_CHECK(Death::Thrown(DC_TOPPLE, {"base"}, -1, 44.0f).empty());
	KT1_CHECK((Death::THROW_FLAGS & Death::NO_HEAT) != 0 && (Death::THROW_FLAGS & Death::NO_TRAIL) != 0);
}

KT1_CASE("ANM-DEATH-SINK-WATER", "only a sinking unit over water is held for the slow sink") {
	KT1_CHECK_EQ(Death::Duration(DC_SINK, true, 0.3f, 4.0f), 8.0f);    // scale 0.5 clamps to 2: 8 s
	KT1_CHECK_EQ(Death::Duration(DC_SINK, true, 0.3f, 100.0f), 28.0f);  // clamps to 7: 28 s
	KT1_CHECK_EQ(Death::Duration(DC_SINK, false, 0.3f, 4.0f), 0.3f);
	KT1_CHECK_EQ(Death::Duration(DC_TOPPLE, true, 0.3f, 4.0f), 0.3f);
	KT1_CHECK_EQ(Death::Duration(DC_SINK, true, 40.0f, 4.0f), 40.0f);
}

KT1_CASE("ANM-DEATH-SINK-FLOOR", "recheck 02-082: over water a floating unit sinks whatever its class, to the sea floor, held until its wreck is due") {
	KT1_CHECK_EQ(Death::ClassNow(DC_BURST, true, true), int32_t(DC_SINK));     // hover or floating amphibious over water
	KT1_CHECK_EQ(Death::ClassNow(DC_BURST, false, true), int32_t(DC_BURST));   // the same unit on land
	KT1_CHECK_EQ(Death::ClassNow(DC_TOPPLE, true, false), int32_t(DC_TOPPLE)); // a non-floating unit keeps its class
	KT1_CHECK_EQ(Death::SinkDrop(10.0f, 0.0f), 12.0f);    // no depth: SINK_DROP share of the height
	KT1_CHECK_EQ(Death::SinkDrop(10.0f, 60.0f), 60.0f);   // over water: all the way to the floor
	KT1_CHECK_EQ(Death::HoldSeconds(8.0f, true, 21.0f), 21.0f);   // the hull is not removed before the wreck appears
	KT1_CHECK_EQ(Death::HoldSeconds(28.0f, true, 21.0f), 28.0f);
	KT1_CHECK_EQ(Death::HoldSeconds(0.3f, false, 21.0f), 0.3f);   // a land death is not held
	DeathIn in;
	in.pieces = {0}; in.base = 0; in.h = 10; in.delay = 20; in.cls = DC_SINK; in.depth = 60;
	std::vector<DeathCall> c;
	Death::Play(in, c);
	KT1_CHECK(c.size() == 3 && c[2].op == DTH_MOVE && c[2].dest == -60.0f && c[2].speed == 3.0f);
}
