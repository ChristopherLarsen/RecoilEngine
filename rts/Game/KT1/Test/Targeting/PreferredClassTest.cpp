/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: the player's preferred class (ports 17-199, 06-061).

#include "Game/KT1/Core/Targeting/PreferredClass.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;

UnitTargets Mobile() { UnitTargets u; u.mobile = true; return u; }
UnitTargets Tower() { UnitTargets u; u.defence = true; return u; }
UnitTargets Boss() { UnitTargets u; u.command = true; u.mobile = true; return u; }
}

KT1_CASE("TGT-PREF-CLASSOF", "a type stands for its first class in the fixed order; a type with none stands for none") {
	KT1_CHECK(ClassOf(Boss()) == PreferredClass::Command);
	KT1_CHECK(ClassOf(Tower()) == PreferredClass::Defence);
	KT1_CHECK(ClassOf(Mobile()) == PreferredClass::Mobile);
	UnitTargets air; air.air = true; air.mobile = true;
	KT1_CHECK(ClassOf(air) == PreferredClass::Air);
	KT1_CHECK(ClassOf(UnitTargets{}) == PreferredClass::None);
	KT1_CHECK(InClass(PreferredClass::Mobile, Boss()));    // a type is in every class it has
	KT1_CHECK(!InClass(PreferredClass::None, Boss()));
}

KT1_CASE("TGT-PREF-RANK", "a target of the class ranks first; the others keep their order behind it; 0 and no class are untouched") {
	std::vector<UnitTargets> defs{Mobile(), Tower(), Boss()};
	const auto masks = BuildClassMasks(defs);
	const uint8_t defence = static_cast<uint8_t>(PreferredClass::Defence);
	KT1_CHECK_EQ(PreferredRank(defence, masks[1], 5), 1);
	KT1_CHECK_EQ(PreferredRank(defence, masks[0], 5), 6);
	KT1_CHECK_EQ(PreferredRank(defence, masks[0], 1), 2);   // still behind the preferred
	KT1_CHECK_EQ(PreferredRank(defence, masks[0], 255), 255);
	KT1_CHECK_EQ(PreferredRank(defence, masks[1], 0), 0);   // a weapon that may not take it keeps that
	KT1_CHECK_EQ(PreferredRank(0, masks[1], 5), 5);         // no class: default
	KT1_CHECK_EQ(PreferredRank(200, masks[1], 5), 5);       // unknown class: default
	KT1_CHECK_EQ(PreferredRank(static_cast<uint8_t>(PreferredClass::Command), masks[2], 3), 1);
}

KT1_CASE("TGT-WALL", "PARITY:CAiAttackerImpl.cpp:827, 881 (BENIGN): no gun picks a wall by itself, unless its player prefers walls") {
	UnitTargets wall; wall.barrier = true;
	UnitTargets armedWall = wall; armedWall.defence = true;
	const auto masks = BuildClassMasks({wall, armedWall, Tower(), Mobile(), UnitTargets{}});
	const uint8_t walls = static_cast<uint8_t>(PreferredClass::Barrier), defence = static_cast<uint8_t>(PreferredClass::Defence);
	KT1_CHECK(!WallOpen(masks[0], 0) && !WallOpen(masks[1], 0));
	KT1_CHECK(!WallOpen(masks[1], defence));              // another class preferred opens no wall
	KT1_CHECK(WallOpen(masks[0], walls));
	KT1_CHECK(WallOpen(masks[2], 0) && WallOpen(masks[3], 0) && WallOpen(masks[4], 0) && WallOpen(0, 0));
}

KT1_CASE("TGT-PREF-ORDER", "the order's parameters: mode 2 with a class sets it; a bad class or mode 0 resets") {
	auto o = ParsePriorityOrder(2, 2.0f, 4.0f);
	KT1_CHECK_EQ(o.mode, 2); KT1_CHECK_EQ(o.cls, 4);
	o = ParsePriorityOrder(2, 2.0f, 0.0f);
	KT1_CHECK_EQ(o.mode, 0); KT1_CHECK_EQ(o.cls, 0);
	o = ParsePriorityOrder(2, 2.0f, 99.0f);
	KT1_CHECK_EQ(o.mode, 0);
	o = ParsePriorityOrder(1, 1.0f, 0.0f);   // the existing snipe order is unchanged
	KT1_CHECK_EQ(o.mode, 1);
	o = ParsePriorityOrder(0, 0.0f, 0.0f);
	KT1_CHECK_EQ(o.mode, 0);
}
