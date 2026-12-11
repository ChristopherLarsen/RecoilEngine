/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move ElevationControl: the height an aircraft wants while engaging a target (MOV-013 v4).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/ElevationControl.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-ELEVATION", "ground: the attack height only in the aligned combat state; air: the target's cruise, floored at 0.49 of the own; otherwise the cruise lane") {
	const float cruiseDef = 16.5f;
	const float attack = 0.52f;

	KT1_CHECK_EQ(DesiredHeight(cruiseDef, cruiseDef, attack, -1.0f, COMBAT_STATE_ATTACK), attack);
	KT1_CHECK_EQ(DesiredHeight(cruiseDef, cruiseDef, attack, -1.0f, 0), cruiseDef);
	KT1_CHECK_EQ(DesiredHeight(cruiseDef, cruiseDef, attack, -1.0f, 2), cruiseDef);
	KT1_CHECK_EQ(DesiredHeight(cruiseDef, cruiseDef, attack, -1.0f, 5), cruiseDef);

	// an air target: its own cruise, never below about half of the attacker's (12.5 x 0.49 = 6.125), in any state
	const float airFloor = 12.5f * AIR_HEIGHT_FLOOR;

	KT1_CHECK_EQ(DesiredHeight(12.5f, 12.5f, attack, 20.5f, 0), 20.5f);
	KT1_CHECK_EQ(DesiredHeight(12.5f, 12.5f, attack, 4.6f, 0), airFloor);
	KT1_CHECK_EQ(DesiredHeight(12.5f, 12.5f, attack, 4.6f, COMBAT_STATE_ATTACK + 1), airFloor);

	// the script lane (8.52 + jitter 7.84 = 16.36) moves the cruise only: the ground dip and the air floor keep
	// reading the def's lanes
	const float scripted = 8.52f + 7.84f;

	KT1_CHECK_EQ(scripted, 16.36f);
	KT1_CHECK_EQ(DesiredHeight(12.5f, scripted, attack, -1.0f, 0), scripted);
	KT1_CHECK_EQ(DesiredHeight(12.5f, scripted, attack, -1.0f, COMBAT_STATE_ATTACK), attack);
	KT1_CHECK_EQ(DesiredHeight(12.5f, scripted, attack, 4.6f, 0), airFloor);
}
