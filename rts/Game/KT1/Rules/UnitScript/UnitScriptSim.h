/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: what the work and link looks read of the sim (as the rule UnitAnim reads it).

#ifndef KT1_RULES_UNITSCRIPT_SIM_H
#define KT1_RULES_UNITSCRIPT_SIM_H

#include <algorithm>
#include <variant>

#include "Game/KT1/Core/UnitAnim/Misc.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1::UnitScripts {

// Spring.GetUnitCurrentCommand(unitID): the first command, of a factory's queue for new units
inline const Command* FirstCommand(const CUnit* u) {
	const CCommandAI* cai = u->commandAI;
	if (cai == nullptr) return nullptr;
	const CFactoryCAI* fcai = dynamic_cast<const CFactoryCAI*>(cai);
	const CCommandQueue& q = (fcai == nullptr) ? cai->commandQue : fcai->newUnitCommands;
	return q.empty() ? nullptr : &q.front();
}
inline bool ParamIs1(const CUnit* u, const char* name) {   // (Spring.GetUnitRulesParam(unitID, name) or 0) == 1
	const auto it = u->modParams.find(name);
	if (it == u->modParams.end()) return false;
	const float* f = std::get_if<float>(&it->second.value);
	return f != nullptr && *f == 1.0f;
}
// work.lua WorkState: the unit's build target (Spring.GetUnitIsBuilding), else its reclaim, capture or repair order
inline void WorkHeld(const CUnit* u, const CUnit*& tgt, const CSolidObject*& aim, bool& holding, bool& keyNil, float& key, bool& hasVal, float& val) {
	aim = nullptr; tgt = nullptr; holding = false; keyNil = false; key = 0; hasVal = false; val = 0;
	if (const CBuilder* b = dynamic_cast<const CBuilder*>(u)) {
		// 22-017: the arm follows the current work object, which may be a feature.
		// Keep that separate from the product used for factory and upgrade progress.
		tgt = b->curBuild;
		if (!tgt && b->curReclaim) {
			aim = b->curReclaim;
			const auto* feature = dynamic_cast<const CFeature*>(aim);
			key = static_cast<float>(aim->id + (feature ? unitHandler.MaxUnits() : 0));
			val = feature ? -feature->reclaimLeft : -aim->health;
		} else if (!tgt && b->curCapture) {
			aim = b->curCapture;
			key = static_cast<float>(aim->id);
			val = b->curCapture->captureProgress;
		} else if (!tgt && b->curResurrect) {
			aim = b->curResurrect;
			key = static_cast<float>(aim->id + unitHandler.MaxUnits());
			val = b->curResurrect->resurrectProgress;
		}
		if (aim) { holding = hasVal = true; return; }
	} else if (const CFactory* f = dynamic_cast<const CFactory*>(u); f != nullptr && f->curBuild != nullptr) tgt = f->curBuild;
	if (tgt != nullptr) {
		aim = tgt;
		holding = true; key = (float)tgt->id; hasVal = true;
		val = tgt->buildProgress + tgt->health / std::max(tgt->maxHealth, 1.0f);
		return;
	}
	const Command* c = FirstCommand(u);
	if (c == nullptr) return;
	const int cmd = c->GetID();
	const bool hasP1 = c->GetNumParams() > 0;
	const float p1 = hasP1 ? c->GetParam(0) : 0.0f;
	if (c->GetNumParams() == 4) return;   // an area order begins with a coordinate, not an object ID
	if (cmd == CMD_RECLAIM && hasP1) {
		holding = true; key = p1;
		if (p1 >= unitHandler.MaxUnits()) {
			const CFeature* fe = featureHandler.GetFeature((int)(p1 - unitHandler.MaxUnits()));
			if (fe != nullptr) { hasVal = true; val = -fe->resources.metal; }
		} else if (const CUnit* o = unitHandler.GetUnit((int)p1); o != nullptr) {
			hasVal = true; val = -o->health;
		}
	} else if (cmd == CMD_CAPTURE || cmd == CMD_REPAIR) {
		holding = true; keyNil = !hasP1; key = p1;
	}
}
inline float BuildPower(const CUnit* u) {   // (Spring.GetUnitCurrentBuildPower(unitID)) or 1
	if (const CBuilder* b = dynamic_cast<const CBuilder*>(u)) return b->GetNanoPieceCache().GetBuildPower();
	if (const CFactory* f = dynamic_cast<const CFactory*>(u)) return f->GetNanoPieceCache().GetBuildPower();
	return 1;
}
inline float ParamOr0(const CUnit* u, const char* name) {   // Spring.GetUnitRulesParam(unitID, name) or 0 (a number param)
	const auto it = u->modParams.find(name);
	if (it == u->modParams.end()) return 0;
	const float* f = std::get_if<float>(&it->second.value);
	return f != nullptr ? *f : 0;
}
inline float StructureUpgrade(const CUnit* u) {
	return Core::UnitAnim::Misc::UpgradeProgress(u->beingBuilt, u->buildProgress, ParamOr0(u, "eco_upgrade_progress"));
}
inline bool LinkNeighbour(const CUnit* u, float cx, float cz, float radius) {
	const float radSqr = radius * radius;
	QuadFieldQuery qfQuery;
	quadField.GetUnitsExactMid(qfQuery, float3(cx - radius, 0.0f, cz - radius), float3(cx + radius, 0.0f, cz + radius));
	for (const CUnit* o : *qfQuery.units) {
		if (o == u || o->unitDef != u->unitDef || o->isDead || o->beingBuilt) continue;
		if (o->midPos.SqDistance2D(float3(cx, 0.0f, cz)) <= radSqr) return true;
	}
	return false;
}
// pm/work.lua Operating, pm/radar.lua Active: built, switched on, and the upkeep does not stop it
inline bool Operating(const CUnit* u) {
	if (u->beingBuilt || !u->activated) return false;
	static const Core::SimHost::EventBatch NONE;
	const SimContext c{gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NONE, false};
	return !Economy::UpkeepBlocksWork(c, u->id);
}

// the unit's energy-run sensors get nothing: no upkeep share, or its army's store depleted (DS-000008)
inline bool IntelStarved(const CUnit* u) {
	static const Core::SimHost::EventBatch NONE;
	const SimContext c{gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NONE, false};
	return Economy::EnergyIntelOff(c, u->id);
}

// a muzzle effect, inside the effect budget (GG.Fx.Spawn "trail", else Spring.SpawnCEG); `muzzle`: the muzzle's direction, of any length
inline void SpawnEffect(const std::string& name, const float3& pos, const float3& muzzle) {
	const float3 dir = Core::UnitScript::FlashDir(muzzle);
	if (Fx::Active()) { Fx::Spawn(name, pos, dir, Core::Fx::Priority::Trail); return; }
	explGenHandler.GenExplosion(explGenHandler.LoadCustomGeneratorID(name.c_str()), pos, dir, 0, 0, 1, nullptr, ExplosionHitObject());
}

} // namespace KT1::UnitScripts

#endif
