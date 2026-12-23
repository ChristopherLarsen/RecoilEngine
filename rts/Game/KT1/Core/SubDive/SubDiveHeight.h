/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: submarine dive height (03-119), engine-free and tested in Test/SubDive. A normal submarine holds its
// dive depth (normalY) and is lifted only to floor + clearance in shallows, never above the surface. The two giants'
// hulls follow the sea floor besides (HullShift): the model moves, the unit does not.

#ifndef KT1_CORE_SUBDIVE_SUBDIVE_HEIGHT_H
#define KT1_CORE_SUBDIVE_SUBDIVE_HEIGHT_H

namespace KT1::Core::SubDive {

// maxDrop: how far below normalY the floor may draw the unit; zero for every submarine of the game.
inline float TargetHeight(float floorY, float normalY, float clearance, float maxDrop)
{
	const float aboveFloor = floorY + clearance;

	const float lowest = normalY - maxDrop;
	const float lifted = (aboveFloor > lowest) ? aboveFloor : lowest;
	return (lifted < 0.0f) ? lifted : 0.0f;
}

// PARITY:UAS0401_script.lua:134-152, UES0401_script.lua:92-110 (row MO6): while such a giant is fully down, its hull slides to
// floor + clearance, at most maxDrop below the unit; over a shallow floor it stands higher than the unit, with no other limit.
// Else it slides back to the unit's own height.
inline float HullShift(bool down, float floorY, float unitY, float clearance, float maxDrop)
{
	if (!down) return 0.0f;
	const float shift = floorY + clearance - unitY;
	return (shift > -maxDrop) ? shift : -maxDrop;
}

// PARITY:UES0401_script.lua:86,109, UAS0401_script.lua:114,151: the script's thread variable stays set after its thread has ended, so
// no later dive starts it again: the hull follows the floor on the unit's first dive only. Saved with the unit's script.
struct HullDive {
	bool following = false, spent = false;
	// a look at the unit: does the hull follow the floor now?
	bool Follows(bool down) {
		if (following && !down) spent = true;
		following = down && !spent;
		return following;
	}
};

constexpr float HULL_SPEED = 8.0f;   // PARITY:UAS0401_script.lua:143 one map unit a second, in elmos

} // namespace KT1::Core::SubDive

#endif
