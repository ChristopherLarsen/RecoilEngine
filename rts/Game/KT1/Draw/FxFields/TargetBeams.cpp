/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 port 06-046: targeting beams. PARITY: kirvesweapons.lua / kirvesbeams.lua - anti-air
// weapons show a thin beam from the muzzle to their target. Look (colour, width) is DESIGN.

#include "Game/KT1/Draw/FxFields/TargetBeams.h"

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Draw/FxBuild/FxBuildGl.h"
#include "Rendering/GL/myGL.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"

#include <vector>

namespace KT1 {

void DrawTargetBeams() {
	static std::vector<float3> ends;   // muzzle, target pairs
	ends.clear();
	for (const CUnit* u: unitHandler.GetActiveUnits()) {
		if (u->isDead || u->beingBuilt) continue;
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
