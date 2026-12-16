/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY-VALUES
// KT1 AI core: the per-unit AI fields the original's unit definitions carry and ours lacked (port 14-001): the mode a
// unit starts in under AI control, whether a submersible surfaces to attack, and the approach angle for attack runs.
#pragma once

#include <string_view>

namespace KT1::Core::AI::UnitFields {

enum class StartMode { Default, HoldFire, ReturnFire, FireAtWill, Ground };

struct Fields {
	StartMode startMode = StartMode::Default;   // PARITY:14-001 none set means the unit's normal default
	bool hasSurfaceOverride = false;
	bool surfaceToAttack = false;               // PARITY:14-001 off unless the definition says so
	float attackAngle = 0;                      // PARITY:14-001 degrees off the direct line; 0 means straight in
};

// Explicit AI overrides only. An absent field leaves the game's unit default in place.
Fields Read(std::string_view mode, std::string_view surface, float angle, bool submarine);

// the angle in degrees the AI uses for this unit's attack approach, clamped to 0..90
float ApproachAngle(const Fields& f);
// a submerged unit with a target in reach surfaces only when its field says so
bool ShouldSurface(const Fields& f, bool submerged, bool targetInReach);

} // namespace KT1::Core::AI::UnitFields
