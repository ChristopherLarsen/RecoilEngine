/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Sim/Misc/CategoryHandler.h"
#include <map>
#include "InputWorld.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"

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
static bool InSight(const CUnit* u) { return u != nullptr && (gu->spectatingFullView || u->allyteam == gu->myAllyTeam || (u->losStatus[gu->myAllyTeam] & LOS_INLOS) != 0); }

float SplashRadius(int def) {
	const auto* d = unitDefHandler->GetUnitDefByID(def);
	float most = 0.0f;
	if (d == nullptr) return most;
	for (const auto& w: d->weapons)
		if (w.def != nullptr && !w.def->isShield) most = std::max(most, w.def->damages.damageAreaOfEffect);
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

bool CanAttack(int unit, int target) {
	const CUnit* u = Unit(unit);
	const CUnit* t = Unit(target);
	if (u == nullptr || !InSight(t)) return true;                  // unknown: do not refuse
	const UnitDef* d = u->unitDef;
	if (d->canKamikaze) return true;
	const bool fixed = !d->canmove && !d->canfly;
	for (unsigned i = 0; i < d->NumWeapons(); ++i) {
		const auto& w = d->GetWeapon(i);
		if (w.def == nullptr || w.def->isShield || w.def->interceptor > 0 || (w.onlyTargetCat & t->category) == 0) continue;
		if (!fixed || u->pos.distance2D(t->pos) <= w.def->range + t->radius) return true;
	}
	return false;
}

std::vector<Core::Input::RangeWeapon> RangesOf(int id, int unit) {
	std::vector<Core::Input::RangeWeapon> out;
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	if (d == nullptr) return out;
	const auto* u = unit >= 0 ? Unit(unit) : nullptr;
	const bool live = u && (gu->spectatingFullView || u->allyteam == gu->myAllyTeam) && u->unitDef == d;
	// port 06-093: a weapon whose range group (the ring role) deals under a share of the strongest group's DPS gets no
	// ring; never for countermeasures (interceptors) or commanders. PARITY:06-093 share 0.19 (the
	// original flags a category weak under one fifth of the top category's summed DPS)
	constexpr float WEAK_SHARE = 0.19f;
	const auto dps = [](const WeaponDef* w) {
		return w->damages.GetDefault() * w->salvosize * w->projectilespershot / std::max(w->reload, 0.01f);
	};
	const auto roleOf = [](const WeaponDef* w) {
		const auto p = [&](const char* key) {
			const auto f = w->customParams.find(key);
			return f == w->customParams.end() ? std::string() : f->second;
		};
		return Core::Input::WeaponRole(p("targets"), p("arc"), p("artillery"), w->highTrajectory == 1);
	};
	const unsigned int exemptCats = CCategoryHandler::Instance()->GetCategory("COMMAND") | CCategoryHandler::Instance()->GetCategory("STRATEGIC");
	const bool exempt = (d->category & exemptCats) != 0;   // PARITY:06-093: commanders and strategic units keep every ring
	std::map<std::string, float> groupDps;
	float top = 0.0f;
	for (unsigned i = 0; i < d->NumWeapons(); ++i)
		if (const auto* w = d->GetWeapon(i).def; w != nullptr && w->range > 0.0f && w->interceptor == 0)
			top = std::max(top, groupDps[roleOf(w)] += dps(w));
	for (unsigned i = 0; i < d->NumWeapons(); ++i) {
		const auto* w = d->GetWeapon(i).def;
		if (w == nullptr || w->range <= 0.0f) continue;
		if (!exempt && w->interceptor == 0 && groupDps[roleOf(w)] < WEAK_SHARE * top) continue;
		const auto param = [&](const char* key) {
			const auto found = w->customParams.find(key);
			return found == w->customParams.end() ? std::string() : found->second;
		};
		Core::Input::RangeWeapon r;
		const auto* slot = live && i < u->weapons.size() ? u->weapons[i] : nullptr;
		const float reach = slot && slot->weaponDef == w ? slot->range : w->range;
		if (reach <= 0.0f) continue;
		r.SetRadii(reach, std::strtof(param("range_min").c_str(), nullptr));
		r.role = Core::Input::WeaponRole(param("targets"), param("arc"), param("artillery"), w->highTrajectory == 1);
		r.interceptor = w->interceptor > 0;
		out.push_back(r);
	}
	return out;
}
float BuildDistance(int id) {
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	return d == nullptr ? 0.0f : d->buildDistance;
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
	return t != nullptr && d != nullptr && t->unitDef->IsTransportUnit() && !d->cantBeTransported && t->unitDef->transportMass >= d->mass;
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
