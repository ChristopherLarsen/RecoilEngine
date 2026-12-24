/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Sim/Misc/CategoryHandler.h"
#include <cstdlib>
#include "InputWorld.h"
#include "ViewerRules.h"
#include "Game/KT1/Core/Builders/RepairHold.h"
#include "Game/KT1/Core/SubDive/LayerTarget.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"

#include "Game/Camera.h"
#include "Game/GlobalUnsynced.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/PlasmaRepulser.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Input/KeyInput.h"

namespace KT1::Input {

static const CUnit* Unit(int id) { return unitHandler.GetUnit(id); }
static bool InSight(const CUnit* u) { return u != nullptr && ViewerRules::InSight(*u); }

// A blueprint preview has no live slot. For a visible allied instance,
// upgrades can change both its range and whether it is enabled at all.
static float DisplayRange(const CUnit* live, unsigned index, const WeaponDef& def) {
	if (!live || index >= live->weapons.size()) return def.range;
	const CWeapon* slot = live->weapons[index];
	if (!slot || slot->weaponDef != &def) return def.range;
	return Toggles::SlotVisible(live->id, live->activated, slot->kt1Off, slot->kt1Mode) ? slot->range : 0.0f;
}

// PARITY:UI2b (faf-re UserUnit.cpp:2850-2889 reads every weapon's radius, never whether it is on; seen on a new UEL0001 on
// 2026-12-24: IndirectFire 256 with a hole of 20): a weapon that is switched off, or not bought yet, still has its ring.
static float RingRange(const CUnit* live, unsigned index, const WeaponDef& def) {
	const CWeapon* slot = live != nullptr && index < live->weapons.size() ? live->weapons[index] : nullptr;
	return slot != nullptr && slot->weaponDef == &def ? slot->range : def.range;
}

static float MinRangeMu(const WeaponDef& def) {
	const auto it = def.customParams.find("range_min");
	return it != def.customParams.end() ? std::strtof(it->second.c_str(), nullptr) : 0.0f;
}

float SplashRadius(int def) {
	const auto* d = unitDefHandler->GetUnitDefByID(def);
	float most = 0.0f;
	if (d == nullptr) return most;
	const unsigned air = CCategoryHandler::Instance()->GetCategory("air");
	for (const auto& w: d->weapons)
		if (w.def != nullptr && !w.def->isShield && !w.def->manualfire && w.def->canAttackGround
			&& Core::SubDive::GroundPointAllowed(w.onlyTargetCat, air, w.def->kt1NoGroundTarget))
			most = std::max(most, w.def->damages.damageAreaOfEffect);
	return most;
}

Grows GrowsAs(int def, bool requireUpgrade) {
	const auto* d = unitDefHandler->GetUnitDefByID(def);
	if (d == nullptr) return Grows::No;
	const auto& params = d->customParams;
	const bool upgrades = params.contains("eco_upgrade_to");
	if (requireUpgrade && !upgrades) return Grows::No;
	// KT1 pays for a deposit through the economy rules, independent of native extraction.
	const auto point = params.find("eco_needs_point");
	if ((point != params.end() && point->second == "1") || d->extractsMetal > 0.0f) return Grows::Extractor;
	// A final-tier radar can still be surrounded. Other structures can have radar coverage too.
	const auto code = params.find("eco_code");
	const bool radar = code != params.end() && code->second.find("-RADAR-") != std::string::npos;
	return d->radarRadius > 0 && (upgrades || radar) ? Grows::Radar : Grows::No;
}

float BomberHeight(int def) {
	const auto* d = unitDefHandler->GetUnitDefByID(def);
	return d != nullptr && d->IsBomberAirUnit() ? d->wantedHeight : 0.0f;
}

bool NoReclaimInAir(int unit) {
	const CUnit* u = Unit(unit);
	return InSight(u) && Core::Builders::ReclaimRefused(u->unitDef->canfly && u->IsInAir(), u->beingBuilt);
}

bool CanAttack(int unit, int target) {
	const CUnit* u = Unit(unit);
	const CUnit* t = Unit(target);
	if (u == nullptr || !ViewerRules::ReadsAsAlly(*u) || !InSight(t)) return true;   // unknown: do not refuse
	const UnitDef* d = u->unitDef;
	if (d->canKamikaze) return true;
	const bool fixed = d->IsImmobileUnit() || (!d->canmove && !d->canfly);
	const bool disguised = !ViewerRules::ReadsAsAlly(*t) && t->unitDef->decoyDef;
	const unsigned category = disguised ? t->unitDef->decoyDef->category : t->category;
	const float distance = fixed ? u->pos.distance2D(t->pos) : 0.0f;
	const float radius = fixed && disguised ? t->unitDef->decoyDef->GetModelRadius() : t->radius;
	for (unsigned i = 0; i < d->NumWeapons(); ++i) {
		const auto& w = d->GetWeapon(i);
		if (w.def == nullptr || w.def->isShield || w.def->interceptor > 0 || (w.onlyTargetCat & category) == 0) continue;
		Core::Input::RangeWeapon ring;
		ring.SetRadii(DisplayRange(u, i, *w.def), fixed ? MinRangeMu(*w.def) : 0.0f);
		if (ring.AllowsCursor(fixed, distance, radius)) return true;
	}
	return false;
}

std::vector<Core::Input::RangeWeapon> RangesOf(int id, int unit) {
	std::vector<Core::Input::RangeWeapon> out;
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	if (d == nullptr) return out;
	const auto* u = unit >= 0 ? Unit(unit) : nullptr;
	const CUnit* live = u && ViewerRules::ReadsAsAlly(*u) && u->unitDef == d ? u : nullptr;
	const auto text = [](const auto& params, const std::string& key) {
		const auto f = params.find(key);
		return f == params.end() ? std::string() : f->second;
	};
	for (unsigned i = 0; i < d->NumWeapons(); ++i) {
		const auto* w = d->GetWeapon(i).def;
		if (w == nullptr || w->isShield) continue;
		const float reach = RingRange(live, i, *w);
		if (reach <= 0.0f) continue;
		const auto p = [&](const char* key) { return text(w->customParams, key); };
		Core::Input::RangeWeapon r;
		Core::Input::SetRole(r, p("range_category"), Core::Input::OverlayRole(p("targets"), p("arc"), p("artillery"), w->highTrajectory == 1, w->interceptor > 0));
		if (r.role == "none") continue;
		r.SetRadii(reach, MinRangeMu(*w));
		Core::Input::AddRange(out, r);
	}
	// a ring the original draws from a weapon ours does not have, a dummy or a death weapon: map units
	for (const std::string role: Core::Input::WEAPON_ROLES) {
		const float reach = std::strtof(text(d->customParams, "ring_" + role).c_str(), nullptr);
		if (reach <= 0.0f) continue;
		Core::Input::RangeWeapon r;
		Core::Input::SetRole(r, role, "");
		r.SetRadii(reach * Core::HudKit::ELMOS_PER_MU, std::strtof(text(d->customParams, "ring_" + role + "_min").c_str(), nullptr));
		Core::Input::AddRange(out, r);
	}
	return out;
}
Core::Input::CombinedReach ReachOf(int id, int unit) {
	Core::Input::CombinedReach out;
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	if (d == nullptr) return out;
	const auto* u = Unit(unit);
	const CUnit* live = u && ViewerRules::ReadsAsAlly(*u) && u->unitDef == d ? u : nullptr;
	for (unsigned i = 0; i < d->NumWeapons(); ++i) {
		const auto* w = d->GetWeapon(i).def;
		if (w == nullptr || w->isShield) continue;
		out.Add(RingRange(live, i, *w), MinRangeMu(*w));
	}
	const auto number = [&](const std::string& key) {
		const auto f = d->customParams.find(key);
		return f == d->customParams.end() ? 0.0f : std::strtof(f->second.c_str(), nullptr);
	};
	out.Add(number("ring_all") * Core::HudKit::ELMOS_PER_MU, number("ring_all_min"));   // map units: a real weapon ours does not have
	out.filled = number("ring_filled") > 0.0f;
	out.profile = number("ring_profile") > 0.0f;
	return out;
}
float BuildDistance(int id) {
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	return d == nullptr ? 0.0f : d->buildDistance;
}
float ReachSide(int id) {
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	return d == nullptr ? 0.0f : d->kt1ReachSide;
}
bool Switchable(int id) {
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	return d != nullptr && d->onoffable;
}
bool Active(int id) {
	const auto* u = Unit(id);
	return u == nullptr || u->activated;
}
std::optional<Core::IntelCoverage::RingRadii> LiveRadii(int id) {
	Core::IntelCoverage::RingRadii radii;
	const auto* u = Unit(id);
	if (!u || u->allyteam != gu->myAllyTeam) return radii;
	if (!IntelCoverageApi::ReadRadii(id, gu->myAllyTeam, radii)) return std::nullopt;
	return radii;
}
std::vector<int> AlliedInView() {
	constexpr float RADIUS = 30.0f;        // DESIGN: the call-out's extra radius KT1 lint: allow frame-literal elmos
	std::vector<int> out;
	for (const auto* u: unitHandler.GetActiveUnits()) if (u->allyteam == gu->myAllyTeam && !u->noDraw && camera->InView(u->drawMidPos, u->GetDrawRadius() + RADIUS)) out.push_back(u->id);
	return out;
}
std::optional<Sphere> SphereOf(lua_State*, int id) {
	const auto* u = Unit(id);
	if (!InSight(u)) return std::nullopt;
	return Sphere{{u->midPos.x, u->midPos.y, u->midPos.z}, u->radius};
}
float RadiusOf(int id) {
	const auto* u = Unit(id);
	return u == nullptr ? 0.0f : u->radius;
}
Sizes SizesOf(int id) {
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	return d == nullptr ? Sizes{} : Sizes{d->xsize, d->zsize};
}
bool InView(const HudUnits::Spot& at, float radius) { return camera->InView(float3(at.x, at.y, at.z), radius); }

bool ShieldUp(lua_State*, int id) {
	const auto* u = Unit(id);
	return InSight(u) && u->shieldWeapon != nullptr && static_cast<const CPlasmaRepulser*>(u->shieldWeapon)->IsEnabled();
}
int Carrier(int id, int hops) {
	const auto* u = Unit(id);
	for (; u != nullptr && u->transporter != nullptr && hops > 0; --hops) u = u->transporter;
	return u == nullptr ? id : u->id;
}
bool Carried(int id) {
	const auto* u = Unit(id);
	return u != nullptr && u->transporter != nullptr;
}
bool Cloaked(int id) {
	const auto* u = Unit(id);
	return InSight(u) && u->isCloaked;
}
bool Icon(int id) {
	const auto* u = Unit(id);
	return u != nullptr && u->GetIsIcon();
}
bool TargetDef(int id, bool& repairable, bool& reclaimable, bool& capturable) {
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	if (d == nullptr) return false;
	repairable = d->repairable;
	reclaimable = d->reclaimable;
	capturable = d->capturable;
	return true;
}
bool CanLoad(int transport, int def) {
	const auto* t = Unit(transport);
	const auto* d = unitDefHandler->GetUnitDefByID(def);
	if (t == nullptr || d == nullptr || !t->unitDef->IsTransportUnit() || d->cantBeTransported || t->unitDef->transportMass < d->mass) return false;
	const auto* carry = ::KT1::Carry::Find();   // DS-000257: aircraft onto carriers and pads, other units into transports
	return carry == nullptr || carry->TakesClass(t->unitDef->id, def);
}
bool FeatureReclaimable(int id) {
	const auto* f = featureHandler.GetFeature(id);
	return f != nullptr && f->def->reclaimable;
}
bool UnitCommand(int type) {
	return type == CMDTYPE_ICON_UNIT || type == CMDTYPE_ICON_UNIT_OR_MAP || type == CMDTYPE_ICON_UNIT_OR_AREA || type == CMDTYPE_ICON_UNIT_OR_RECTANGLE || type == CMDTYPE_ICON_UNIT_FEATURE_OR_AREA;
}
bool KeyDown(int key) { return KeyInput::IsKeyPressed(key); }

} // namespace KT1::Input
