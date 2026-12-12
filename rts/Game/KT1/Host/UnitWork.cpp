/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "UnitWork.h"

#include "ViewerRules.h"

#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1 {

bool UnitWorkProgress(int id, float& done) {
	const CUnit* u = unitHandler.GetUnit(id);
	if (u == nullptr || !ViewerRules::ReadsAsAlly(*u)) return false;
	if (const auto* f = dynamic_cast<const CFactory*>(u); f != nullptr && f->curBuild != nullptr) {
		done = f->curBuild->buildProgress;
		return done > 0.0f && done < 1.0f;
	}
	done = u->captureProgress;   // PARITY: the original's capture bar fills as the capturer works
	return done > 0.0f && done < 1.0f;
}

}  // namespace KT1
