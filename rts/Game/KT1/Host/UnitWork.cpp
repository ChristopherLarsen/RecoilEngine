/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "UnitWork.h"

#include "ViewerRules.h"

#include "Game/KT1/Core/Builders/AssistFocus.h"
#include "Game/KT1/Core/IconLexicon/BarState.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1 {

namespace {
// Owner bug 2026-12-19 (PARITY: the original's assisting unit shows its focus unit's work progress): a builder on an
// active guard has no curBuild of its own; follow the guard, through assisters, to the factory's or builder's build.
const CUnit* AssistedBuild(const CUnit* u) {
	constexpr int MAX_HOPS = 4;   // DESIGN: assist chains deeper than this show no bar
	constexpr int LOOK = 2;       // as AssistsUpgrade: the guard may sit behind one internal follow move
	for (int hop = 0; hop < MAX_HOPS && u != nullptr && u->commandAI != nullptr; ++hop) {
		const int32_t id = Core::Builders::ActiveGuard(u->commandAI->commandQue, LOOK, CMD_GUARD, CMD_MOVE);
		if (id < 0) return nullptr;
		const CUnit* target = unitHandler.GetUnit(id);
		if (target == nullptr || target->isDead) return nullptr;
		if (const auto* f = dynamic_cast<const CFactory*>(target)) return f->curBuild;
		if (const auto* b = dynamic_cast<const CBuilder*>(target); b != nullptr && b->curBuild != nullptr) return b->curBuild;
		u = target;
	}
	return nullptr;
}
}  // namespace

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
		if (made == nullptr) made = AssistedBuild(u);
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
