/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 port 06-046: targeting beams. PARITY: kirvesweapons.lua / kirvesbeams.lua - anti-air
// weapons show a thin beam from the muzzle to their target. Look (colour, width) is DESIGN.

#include "Game/KT1/Draw/FxFields/TargetBeams.h"

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Draw/FxBuild/FxBuildGl.h"
#include "Rendering/GL/myGL.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"

#include <cstdlib>
#include <vector>

namespace KT1 {

std::vector<uint8_t> TargetBeamDefs() {
	std::vector<uint8_t> out;
	for (const UnitDef& def: unitDefHandler->GetUnitDefsVec()) {
		bool any = false;
		for (unsigned int i = 0; i < def.NumWeapons(); ++i) {   // as CWeaponLoader::InitWeapon reads it
			const auto& params = def.GetWeapon(i).def->customParams;
			const auto it = params.find("target_beam");
			any = any || (it != params.end() && static_cast<float>(std::atof(it->second.c_str())) != 0.0f);
		}
		out.push_back(any ? 1 : 0);
	}
	return out;
}

void DrawTargetBeams(const std::vector<uint8_t>& beamDefs) {
	static std::vector<float3> ends;   // muzzle, target pairs
	ends.clear();
	for (const CUnit* u: unitHandler.GetActiveUnits()) {
		if (beamDefs[u->unitDef->id] == 0) continue;   // before its weapons are read: hardly any type has a beam
		if (!u->CanUpdateWeapons()) continue;
		if (!gu->spectatingFullView && !losHandler->InLos(u, gu->myAllyTeam)) continue;
		for (const CWeapon* w: u->weapons) {
			if (!w->kt1TargetBeam || !w->HaveTarget()) continue;
			ends.push_back(w->weaponMuzzlePos);
			ends.push_back(w->GetCurrentTargetPos());
		}
	}
	if (ends.empty()) return;
	KT1::FxBuild::WorldMatrices matrices;
	glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_CURRENT_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LIGHTING);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);   // additive
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glLineWidth(1.5f);                   // DESIGN
	glBegin(GL_LINES);
	for (size_t i = 0; i + 1 < ends.size(); i += 2) {
		glColor4f(1.0f, 0.25f, 0.2f, 0.7f);    // DESIGN: red beam, bright at the muzzle
		glVertex3f(ends[i].x, ends[i].y, ends[i].z);
		glColor4f(1.0f, 0.25f, 0.2f, 0.25f);   // DESIGN
		glVertex3f(ends[i + 1].x, ends[i + 1].y, ends[i + 1].z);
	}
	glEnd();
	glPopAttrib();
}

} // namespace KT1
