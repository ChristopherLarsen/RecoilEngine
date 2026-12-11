/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Sim/Misc/CategoryHandler.h"
#include <map>
#include "InputWorld.h"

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
#include "Sim/Weapons/WeaponDef.h"
#include "System/Input/KeyInput.h"

namespace KT1::Input {

static const CUnit* Unit(int id) { return unitHandler.GetUnit(id); }
static bool InSight(const CUnit* u) { return u != nullptr && (gu->spectatingFullView || u->allyteam == gu->myAllyTeam || (u->losStatus[gu->myAllyTeam] & LOS_INLOS) != 0); }

std::vector<Core::Input::RangeWeapon> RangesOf(int id) {
	std::vector<Core::Input::RangeWeapon> out;
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	if (d == nullptr) return out;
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
	const bool exempt = (d->category & CCategoryHandler::Instance()->GetCategory("COMMAND")) != 0;   // no STRATEGIC category in our defs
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
		r.range = w->range;
		r.least = std::strtof(param("range_min").c_str(), nullptr);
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
