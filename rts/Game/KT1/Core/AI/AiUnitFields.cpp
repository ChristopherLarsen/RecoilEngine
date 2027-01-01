/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: per-unit AI fields (port 14-001).

#include "Game/KT1/Core/AI/AiUnitFields.h"

namespace KT1::Core::AI::UnitFields {

Fields Read(std::string_view mode, std::string_view surface, float angle, bool submarine)
{
	Fields f;
	if (mode == "hold_fire" || mode == "hold") f.startMode = StartMode::HoldFire;
	else if (mode == "return_fire") f.startMode = StartMode::ReturnFire;
	else if (mode == "fire_at_will" || mode == "free") f.startMode = StartMode::FireAtWill;
	else if (mode == "ground") f.startMode = StartMode::Ground;
	f.surfaceToAttack = submarine && (surface == "1" || surface == "true");
	f.hasSurfaceOverride = f.surfaceToAttack || (submarine && (surface == "0" || surface == "false"));
	f.attackAngle = angle;
	return f;
}

bool DivesInFleet(const Ident::Unit& is, bool submarine) {
	return submarine && !(is.Is(Ident::Domain::Naval, Ident::Role::Giant) && is.race == Ident::Race::Human);
}

float ApproachAngle(const Fields& f)
{
	const float a = f.attackAngle < 0 ? -f.attackAngle : f.attackAngle;
	return a > 90 ? 90 : a;   // DESIGN: beyond square-on is not an approach
}

bool ShouldSurface(const Fields& f, bool submerged, bool targetInReach) { return f.surfaceToAttack && submerged && targetInReach; }

} // namespace KT1::Core::AI::UnitFields
