/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "UnitWork.h"

#include "ViewerRules.h"

#include "Game/KT1/Core/IconLexicon/BarState.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1 {

bool UnitWorkProgress(int id, float& done) {
	const CUnit* u = unitHandler.GetUnit(id);
	if (u == nullptr || u->isDead || !ViewerRules::ReadsAsAlly(*u)) return false;
	Core::UnitBars::Work work;
	work.captured = u->captureProgress;
	const CUnit* made = nullptr;
	if (const auto* f = dynamic_cast<const CFactory*>(u)) {
		made = f->curBuild;
	} else if (const auto* b = dynamic_cast<const CBuilder*>(u)) {
		made = b->curBuild;   // mobile production and construction
		const auto readable = [](const CUnit& target) {
			return !target.isDead && !target.noDraw && !target.IsInVoid() && ViewerRules::InSight(target)
			    && (ViewerRules::ReadsAsAlly(target) || !target.unitDef->hideDamage);
		};
		if (b->curCapture != nullptr && readable(*b->curCapture)) work.capture = b->curCapture->captureProgress;
		if (const auto* feature = dynamic_cast<const CFeature*>(b->curReclaim)) {
			if (ViewerRules::Seen(*feature)) work.reclaimLeft = feature->reclaimLeft;
		} else if (const auto* target = dynamic_cast<const CUnit*>(b->curReclaim); target != nullptr && readable(*target)) {
			// WalkReclaim consumes build progress on a nanoframe and health on a finished unit.
			if (target->beingBuilt) work.reclaimLeft = target->buildProgress;
			else if (target->maxHealth > 0.0f) work.reclaimLeft = target->health / target->maxHealth;
		}
	}
	if (made != nullptr && !made->isDead && ViewerRules::ReadsAsAlly(*made)) work.product = made->buildProgress;
	done = work.Progress();
	return done >= 0.0f;
}

}  // namespace KT1
