/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: per-unit AI fields (port 14-001).

#include "Game/KT1/Core/AI/AiUnitFields.h"

namespace KT1::Core::AI::UnitFields {

float ApproachAngle(const Fields& f)
{
	const float a = f.attackAngle < 0 ? -f.attackAngle : f.attackAngle;
	return a > 90 ? 90 : a;   // DESIGN: beyond square-on is not an approach
}

bool ShouldSurface(const Fields& f, bool submerged, bool targetInReach) { return f.surfaceToAttack && submerged && targetInReach; }

} // namespace KT1::Core::AI::UnitFields
