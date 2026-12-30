/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "PosePause.h"

#include <array>
#include <limits>

#include "Game/Camera.h"
#include "Game/KT1/Core/DrawHost/PosePause.h"
#include "Game/KT1/Host/PictureCuts.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "System/Config/ConfigHandler.h"

CONFIG(bool, KT1PosePauseHidden).defaultValue(false).description("Don't keep the pose of the step before for units that aren't drawn; it only smooths the picture.");
CONFIG(float, KT1PosePausePixels).defaultValue(0.0f).minimumValue(0.0f).description("Units shorter than this many pixels on screen don't move their legs, wheels, rotors, wings, lamps and spinners. 0: they always move.");

namespace KT1::PosePause {

namespace {

namespace Core = KT1::Core::DrawHost::PosePause;

struct Unit {
	int kept = std::numeric_limits<int>::lowest();   // the step whose earlier pose was kept
	bool still = false;
	bool drawn = true;
};
std::array<Unit, MAX_UNITS> units;   // by unit id; each task of the step and of the drawer touches its own unit only

bool hidden = false;
float limit = 0.0f;

bool Small(const CUnit* unit, bool still) {
	const float distance = (unit->drawMidPos - camera->GetPos()).Length();
	return Core::Still(Core::PixelsTall(unit->radius, distance, globalRendering->viewSizeY, camera->GetTanHalfFov()), limit, still);
}

} // namespace

void Begin() {
	hidden = configHandler->GetBool("KT1PosePauseHidden");
	limit = configHandler->GetFloat("KT1PosePausePixels") * PictureCuts::Now().animScale;   // AutoCut: larger units rest too when drawing is too slow
}

bool Wanted(int unitID) { return !hidden || units[unitID].drawn; }
void Kept(int unitID, int frame) { units[unitID].kept = frame; }

void Drawn(const CUnit* unit, bool drawn) { units[unit->id].drawn = drawn; }
bool EarlierPose(const CUnit* unit) { return !hidden || units[unit->id].kept == gs->frameNum; }

bool Still(const CUnit* unit) {
	bool& still = units[unit->id].still;
	return still = limit > 0.0f && Small(unit, still);
}
bool Overdue(const CUnit* unit) { return units[unit->id].still && !Small(unit, true); }

} // namespace KT1::PosePause
