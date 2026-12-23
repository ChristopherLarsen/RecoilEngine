/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: native callers, including placement and construction. Writes are skipped in check mode.

#include "WrecksApi.h"

#include <variant>

#include "Game/KT1/Core/Wrecks/WrecksReport.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/SimContext.h"
#include "WrecksSystem.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::Wrecks {

namespace {

// the system, for a write: on, ready, and the caller may write
System* Writer() {
	System* system = Live();
	return (system != nullptr && system->Ready() && Check::MayWrite()) ? system : nullptr;
}

bool Engineer(const UnitDef& d) {
	const auto command = d.customParams.find("command_unit");
	if (command != d.customParams.end() && command->second == "1") return true;
	const auto it = d.customParams.find("eco_code");
	if (it == d.customParams.end()) return false;
	const auto& code = it->second;
	return code.starts_with("T1-ENG-") || code.starts_with("T2-ENG-") || code.starts_with("T3-ENG-")
		|| code.starts_with("T3-LAND-DEPUTY-");
}

struct Rebuild {
	int feature = CW::NONE;
	float share = 0;
};

// the kind a kind upgrades into, -1 none
int UpgradeOf(int def) {
	const UnitDef* d = unitDefHandler->GetUnitDefByID(def);
	if (d == nullptr) return -1;
	const auto it = d->customParams.find("eco_upgrade_to");
	if (it == d->customParams.end()) return -1;
	const UnitDef* to = unitDefHandler->GetUnitDefByName(it->second);
	return to != nullptr ? to->id : -1;
}

// PARITY:09-013 look again at creation, since a blocked order may wait, be cancelled or lose the wreck.
Rebuild Match(int builder, int def, float x, float z) {
	System* system = Live();
	if (!system || !system->Ready() || builder < 0) return {};
	const CUnit* b = unitHandler.GetUnit(builder);
	if (!b) return {};
	const bool engineer = Engineer(*b->unitDef);
	const UnitDef* d = unitDefHandler->GetUnitDefByID(def);
	if (!d) return {};
	const auto code = d->customParams.find("eco_code");
	const bool own = code != d->customParams.end() && CW::RebuildsOwnKindOnly(code->second);
	QuadFieldQuery q;
	quadField.GetFeaturesExact(q, float3(x, 0, z), 1.0f, false);   // DESIGN: narrow query, exact coordinates below
	Rebuild result;
	for (const CFeature* f : *q.features) {
		if (f->deleteMe || !system->Core().Ours(f->id) || (result.feature >= 0 && f->id >= result.feature)) continue;
		const auto it = f->modParams.find(SOURCE_DEF);
		if (it == f->modParams.end()) continue;
		const auto* source = std::get_if<float>(&it->second.value);
		if (!source || !CW::RebuildsOver(def, x, z, static_cast<int>(*source), f->pos.x, f->pos.z, UpgradeOf, own)) continue;
		// another kind of the line, or a builder that is no engineer: the wreck goes and nothing is given
		const float share = !engineer ? 0.0f : system->Core().RebuildShare(def, x, z, static_cast<int>(*source), f->pos.x, f->pos.z,
			f->resources.metal, f->defResources.metal, f->reclaimLeft, system->World());
		result = {f->id, share};
	}
	return result;
}

} // namespace

int RebuildFeature(int builder, int def, float x, float z) {
	return Match(builder, def, x, z).feature;
}

void StartRebuild(int builder, int unit) {
	if (!EcoFrameApi::Active() || !Writer()) return;
	CUnit* u = unitHandler.GetUnit(unit);
	if (!u || !u->beingBuilt || u->buildProgress > 0 || !u->unitDef->IsImmobileUnit()) return;
	const Rebuild match = Match(builder, u->unitDef->id, u->pos.x, u->pos.z);
	if (match.feature < 0) return;
	CFeature* f = featureHandler.GetFeature(match.feature);
	if (!f || f->deleteMe) return;
	if (match.share > 0) {
		Doors::Health(*u, u->maxHealth * match.share);
		Doors::Param(*u, REBUILT, u->health, LuaRulesParams::RULESPARAMLOS_PRIVATE);
	}
	// DeleteFeature is deferred. Clear the resources immediately so they cannot also pay a reclaim order.
	f->resources.metal = f->resources.energy = f->reclaimLeft = 0;   // KT1 lint: allow direct-write Writer checks the mode
	featureHandler.DeleteFeature(f);   // KT1 lint: allow direct-write Writer checks the mode
}

bool Active() { return Live() != nullptr; }

void NoWreck(const SimContext&, int unit) {
	if (System* system = Writer()) system->Core().MarkNoWreck(unit);
}

void NoOverkill(const SimContext&, int unit) {
	if (System* system = Writer()) system->Core().MarkNoOverkill(unit);
}

void Refund(const SimContext&, int unit) {
	if (System* system = Writer()) system->Core().MarkRefund(unit);
}

// the contact is the caller's step (the header gives no other; the Lua's callers may name an earlier one)
bool Release(const SimContext& context, int unit, float x, float y, float z) {
	System* system = Writer();
	CW::Wreck wreck;
	if (system == nullptr || !system->Core().Release(unit, x, y, z, context.frame, system->World(), wreck)) return false;
	CW::ReportRelease(wreck, [](const char* column, int id, int index, int count, float value) {
		Give(false, column, id, index, count, value);
	});
	return true;
}

bool ReleaseAt(int unit, float x, float y, float z, int contact) {
	System* system = Live();
	if (system == nullptr) return false;
	const Check::Running scope(NAME, false);
	system->EnsureReady();
	CW::Wreck wreck;
	return system->Core().Release(unit, x, y, z, contact, system->World(), wreck);
}

void Drop(const SimContext&, int unit) {
	if (System* system = Writer()) system->Core().Drop(unit);
}

int DueOf(int unit) {
	System* system = Live();
	return (system != nullptr && system->Ready()) ? system->Core().DueOf(unit) : CW::NONE;
}

// the match's first seed: every client has it, and a saved game brings it back (CregLoadSaveHandler.cpp). No draw is taken from the stream.
CW::DeathVariants::Draw DeathDraw(int unit, int step) { return CW::DeathVariants::DrawFor(gsRNG.GetInitSeed(), unit, step); }

bool PendingFor(int unit) {
	auto* system = Live();
	return system != nullptr && system->Ready() && system->Core().PendingFor(unit);
}

Made MadeOf(const SimContext&, int unit, int& feature) {
	System* system = Live();
	if (system == nullptr || !system->Ready()) return Made::Unknown;
	switch (system->Core().MadeOf(unit, feature)) {
		case CW::Made::None: return Made::None;
		case CW::Made::Held: return Made::Held;
		case CW::Made::Placed: return Made::Placed;
		case CW::Made::Unknown: break;
	}
	return Made::Unknown;
}

} // namespace KT1::Wrecks
