/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Host/InputReads.h"
#include "HudUnitReads.h"
#include "Game/KT1/Core/Orders/VisibleQueue.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/Builders/BuildersApi.h"
#include <set>
#include <utility>
#include "Game/KT1/UI/HudHost/Handler.h"

#include "Game/KT1/Core/HudKit/CardFacts.h"
#include "Game/KT1/Core/HudKit/SplitPieces.h"
#include "Game/KT1/Core/HudKit/UnitInfo.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/HudSelect/BandBox.h"
#include "Game/KT1/Core/HudSelect/Select.h"
#include "Game/KT1/Core/HudSelect/UnitLabels.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/HudQuick/Strip.h"
#include "Game/KT1/Core/Cargo/CargoRoom.h"
#include "Game/KT1/Rules/Cargo/CargoApi.h"
#include "Game/KT1/Rules/Carry/CarryApi.h"
#include "Game/KT1/Rules/Commander/CommanderApi.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"

#include "DrawView.h"
#include "HudData.h"
#include "Fakes.h"
#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Host/PickTarget.h"
#include "Game/Players/Player.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/SupComLocalView.h"
#include "Game/SupComSelect.h"
#include "Game/UI/GuiHandler.h"
#include "Game/UI/KeyCodes.h"
#include "Game/UI/MouseHandler.h"
#include "Game/TraceRay.h"
#include "Rendering/GlobalRendering.h"
#include "Map/Ground.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Game/KT1/Core/Projectiles/BeamCadence.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Input/KeyInput.h"
#include "System/SpringMath.h"

#include <SDL_keycode.h>
#include <SDL_mouse.h>

#include <cmath>
#include <cstdlib>
#include <unordered_map>

namespace KT1::HudUnits {
namespace {

static_assert(CMD_STOP_ID == CMD_STOP && CMD_WAIT_ID == CMD_WAIT && CMD_REPEAT_ID == CMD_REPEAT && CMD_REMOVE_ID == CMD_REMOVE
	&& CMD_GUARD_ID == CMD_GUARD && CMD_REPAIR_ID == CMD_REPAIR && CMD_ATTACK_ID == CMD_ATTACK);
constexpr const auto& NAMES = Core::HudKit::ORDER_NAMES;
static_assert(NAMES[0].id == CMD_MOVE && NAMES[1].id == CMD_FIGHT && NAMES[2].id == CMD_ATTACK && NAMES[3].id == CMD_PATROL   // DESIGN: the table's places
	&& NAMES[6].id == CMD_RECLAIM && NAMES[7].id == CMD_CAPTURE && NAMES[8].id == CMD_LOAD_UNITS && NAMES[9].id == CMD_UNLOAD_UNITS);   // DESIGN: the table's places

namespace OrdersCore = Core::HudOrders;
static_assert(OrdersCore::STOP == CMD_STOP && OrdersCore::MOVE == CMD_MOVE && OrdersCore::PATROL == CMD_PATROL && OrdersCore::FIGHT == CMD_FIGHT
	&& OrdersCore::ATTACK == CMD_ATTACK && OrdersCore::GUARD == CMD_GUARD && OrdersCore::REPAIR == CMD_REPAIR && OrdersCore::MOVE_STATE == CMD_MOVE_STATE
	&& OrdersCore::RECLAIM == CMD_RECLAIM && OrdersCore::MANUAL_FIRE == CMD_MANUALFIRE && OrdersCore::CAPTURE == CMD_CAPTURE);
static_assert(OrdersCore::SKIPPED == std::array<int, 8>{CMD_FIRE_STATE, CMD_SELFD, CMD_LOAD_ONTO, CMD_TIMEWAIT, CMD_DEATHWAIT, CMD_SQUADWAIT, CMD_GATHERWAIT, CMD_MOVE_STATE});   // DESIGN: the list's length; UI-T7: CMD_WAIT is shown as the Pause tile
static_assert(OrdersCore::TYPE_ICON == CMDTYPE_ICON && OrdersCore::TYPE_MODE == CMDTYPE_ICON_MODE && OrdersCore::TYPE_NEXT == CMDTYPE_NEXT && OrdersCore::TYPE_PREV == CMDTYPE_PREV);

// what the card's weapon lines say beside damage and reload, from the weapon def's keys the rules themselves read
void WeaponFacts(const WeaponDef& def, Core::HudKit::Weapon& row) {
	const auto& cp = def.customParams;
	const auto text = [&](const char* key) { const auto it = cp.find(key); return it == cp.end() ? std::string() : it->second; };
	const auto num = [&](const char* key) { return std::strtof(text(key).c_str(), nullptr); };
	row.category = text("range_category");
	if (row.category == "none") row.category.clear();
	if (num("kamikaze") != 0.0f) row.category = "kamikaze";
	else if (row.category.empty() && def.type == "AircraftBomb") row.category = "bomb";
	Core::HudKit::SetCardCategory(row, text("card_category"), text("card_total"));
	row.upgrade = text("enhancement");
	row.title = HudData::WeaponText(def.name);
	if (row.title.empty()) row.title = Core::HudKit::WeaponTitle({text("fx_class"), text("targets"), def.type, row.category, text("silo_kind"),
		num("artillery") != 0.0f, num("special_shot") != 0.0f});
	row.manualFire = def.manualfire;
	row.splash = def.damages.damageAreaOfEffect;
	row.minRange = num("range_min") * SQUARE_SIZE;
	const float pieces = Core::HudKit::SplitPieces(cp);
	if (num("dot_time") > 0.0f && num("dot_pulses") >= 2.0f) row.pulses = num("dot_pulses");   // DESIGN: two pulses or none (CMB-006 R6)
	row.initialDamage = num("initial_damage") * pieces;
	row.chargeEnergy = num("shot_cost_energy");
	if (row.chargeEnergy > 0.0f) {
		const float drain = num("drain_energy");   // without one the rule takes the cost over the reload (KT1TimedRules.cpp)
		row.chargeDrain = drain > 0.0f ? drain : row.chargeEnergy / std::max(def.reload, INV_GAME_SPEED);
	}
	if (cp.find("silo_kind") == cp.end()) return;
	auto& s = row.silo;
	s.set = true;
	s.innerDamage = num("silo_ring_inner_damage");
	s.innerRadius = num("silo_ring_inner_radius");
	s.outerDamage = num("silo_ring_outer_damage");
	s.outerRadius = num("silo_ring_outer_radius");
	s.damage = num("silo_damage");
	s.radius = num("silo_damage_radius");
	s.mass = num("silo_missile_cost_mass");
	s.energy = num("silo_missile_cost_energy");
	s.work = num("silo_missile_work");
	s.rangeMin = num("silo_range_min");
	s.rangeMax = num("silo_range_max");
}

Def Make(const UnitDef& d) {
	Def out;
	out.id = d.id;
	out.name = d.name;
	out.title = d.humanName;
	out.tooltip = d.tooltip;
	out.iconType = d.iconName;
	out.factory = d.IsFactoryUnit();
	out.builder = d.IsBuilderUnit();
	out.immobile = d.IsImmobileUnit();
	out.building = d.IsBuildingUnit();
	out.canFly = d.canfly;
	out.canMove = d.canmove;
	out.floats = d.floatOnWater;
	out.canCloak = d.canCloak;
	out.canKamikaze = d.canKamikaze;
	out.reclaimSpeed = d.canReclaim ? d.reclaimSpeed : 0.0f;
	out.repairSpeed = d.canRepair ? d.repairSpeed : 0.0f;
	out.captureSpeed = d.canCapture ? d.captureSpeed : 0.0f;
	// UnitDef stores the amount per slow update. The detail panel labels both rows per second.
	constexpr float slowSeconds = UNIT_SLOWUPDATE_RATE * INV_GAME_SPEED;
	out.autoHeal = d.autoHeal / slowSeconds;
	out.idleAutoHeal = d.idleAutoHeal / slowSeconds;
	out.transportCapacity = d.transportCapacity;
	out.options = static_cast<int>(d.buildOptions.size());
	if (const auto first = d.buildOptions.find(1); first != d.buildOptions.end()) {
		if (const auto* option = unitDefHandler->GetUnitDefByName(first->second)) out.firstOption = option->id;
	}
	out.speed = d.speed;
	out.health = d.health;
	out.buildSpeed = d.buildSpeed;
	out.buildTime = d.buildTime;
	out.metalCost = d.cost.metal;
	out.energyCost = d.cost.energy;
	out.extracts = d.extractsMetal;
	out.energyMake = d.resourceMake.energy;
	out.metalMake = d.resourceMake.metal;
	out.energyUpkeep = d.upkeep.energy;
	out.metalUpkeep = d.upkeep.metal;
	out.energyStorage = d.storage.energy;
	out.metalStorage = d.storage.metal;
	out.wind = d.windGenerator.energy;
	out.tidal = d.tidalGenerator.energy;
	out.sight = d.losRadius;
	out.minWaterDepth = d.minWaterDepth;
	out.radar = d.radarRadius;
	out.sonar = d.sonarRadius;
	out.jammer = d.jammerRadius;
	for (const auto& w: d.weapons) {
		if (w.def == nullptr) continue;
		Core::HudKit::Weapon row;
		row.damage = w.def->damages.Get(0) * Core::HudKit::SplitPieces(w.def->customParams);
		row.shield = w.def->shieldPower;
		row.reload = w.def->reload;
		row.range = w.def->range;
		row.salvo = DisplaySalvo(*w.def);
		row.projectiles = w.def->projectilespershot;
		if (const auto type = w.def->customParams.find("damage_type"); type != w.def->customParams.end()) row.damageType = type->second;
		WeaponFacts(*w.def, row);
		out.weapons.push_back(std::move(row));
	}
	for (const auto& [key, value]: d.customParams) out.params[key] = value;
	out.ident = d.ident;
	// the definition's movement is per stock step (UnitDef.cpp); the card states it a second
	out.reverseSpeed = d.rSpeed;
	out.acceleration = d.maxAcc * GAME_SPEED * GAME_SPEED;
	out.turnRate = d.turnRate * GAME_SPEED * 360.0f / SPRING_CIRCLE_DIVS;   // DESIGN: degrees in a full turn
	out.buildDistance = d.buildDistance;
	return out;
}

// the definitions do not change in a match; the handler's address and size tell a reloaded one
struct Cache {
	const void* handler = nullptr;
	size_t size = 0;
	std::unordered_map<int, Def> defs;
	std::unordered_map<int, bool> commanders;   // by definition, as asked
	std::unordered_map<int, bool> strip;        // the same: Core/HudQuick Relevant
};
Cache& Defs() {
	static Cache cache;
	const auto& all = unitDefHandler->GetUnitDefsVec();
	if (cache.handler != all.data() || cache.size != all.size()) {
		cache = {};
		cache.handler = all.data();
		cache.size = all.size();
	}
	return cache;
}

const CUnit* Ally(lua_State* L, int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit != nullptr && LuaUtils::IsAllyUnit(L, unit) ? unit : nullptr;
}

std::vector<Order> Copy(const CCommandQueue& queue, int most) {
	std::vector<Order> out;
	for (const auto& c: queue) {
		if (most >= 0 && static_cast<int>(out.size()) >= most) break;
		Order o;
		o.id = c.GetID();
		o.tag = c.GetTag();
		o.internal = c.IsInternalOrder();
		o.options = c.GetOpts();
		for (unsigned i = 0; i < c.GetNumParams(); ++i) o.params.push_back(c.GetParam(i));
		out.push_back(std::move(o));
	}
	return out;
}

bool MayOrder(lua_State* L) {
	if (gs->PreSimFrame() || gs->noHelperAIs) return false;
	const int team = CLuaHandle::GetHandleCtrlTeam(L);
	return gu->GetMyPlayer()->CanControlTeam(team) || (!gu->spectating && team == gu->myTeam && team >= 0);
}

} // namespace

int DisplaySalvo(const WeaponDef& def) {
	if (def.type != "BeamLaser" || def.beamburst) return def.salvosize;
	const auto at = def.customParams.find("beam_interval");
	if (at == def.customParams.end() || !Core::Rate::IsSet()) return def.salvosize;
	return Core::Projectiles::DisplayPulses(def.beamtime, static_cast<float>(std::atof(at->second.c_str())));
}

namespace {
// what only the running rules know of a definition; asked again until the damage rule answers
void RuleFacts(Def& def) {
	def.transportSlow = CarryFacts::TransportSlow(def.id);
	def.deaths.clear();
	if (const auto* e = Damage::EffectOf(def.id); e != nullptr && e->present)
		def.deaths.push_back({e->zone.damage, e->zone.radius, e->hasAlso ? e->also.damage : 0.0f, e->hasAlso ? e->also.radius : 0.0f});
	float inner = 0, innerRadius = 0, outer = 0, outerRadius = 0;
	if (def.CommandUnit() && CommanderApi::DeathRings(inner, innerRadius, outer, outerRadius))
		def.deaths.push_back({outer, outerRadius, inner, innerRadius});
	def.deathsRead = Damage::Active();
}
} // namespace

const Def* Find(int id) {
	auto& cache = Defs();
	auto found = cache.defs.find(id);
	if (found == cache.defs.end()) {
		const auto* def = unitDefHandler->GetUnitDefByID(id);
		if (def == nullptr) return nullptr;
		found = cache.defs.emplace(id, Make(*def)).first;
	}
	if (!found->second.deathsRead) RuleFacts(found->second);
	return &found->second;
}
const Def* Named(const std::string& name) {
	const auto* def = unitDefHandler->GetUnitDefByName(name);
	return def == nullptr ? nullptr : Find(def->id);
}
int Count() { return static_cast<int>(unitDefHandler->NumUnitDefs()); }

bool KnownFake(int unit) {
	const auto* u = unitHandler.GetUnit(unit);
	return u != nullptr && Fakes::Is(u) && (gu->spectatingFullView || u->allyteam == gu->myAllyTeam);
}
bool CanSelectTeam(int team) {
	return team >= 0 && CSelectedUnitsHandler::CanISelectTeam(gu->GetMyPlayer(), team);
}
bool Commands(int team) { return team >= 0 && (CanSelectTeam(team) || gu->GetMyPlayer()->CanControlTeam(team)); }
bool Selectable(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	// an enemy's unfinished unit stays open to inspection; one the player could select does not
	return unit != nullptr && !unit->isDead && !unit->noSelect && !(CanSelectTeam(unit->team) && SupComSelect::UnfinishedHidden(unit));
}
bool Valid(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit != nullptr && !unit->isDead;
}
const Def* Of(lua_State* L, int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr) return nullptr;
	if (!LuaUtils::IsAllyUnit(L, unit) && !LuaUtils::IsUnitTyped(L, unit)) return nullptr;
	return Find(LuaUtils::EffectiveUnitDef(L, unit)->id);
}
std::vector<int> OfTeam(int team) {
	std::vector<int> out;
	if (!teamHandler.IsValidTeam(team)) return out;
	for (const auto* unit: unitHandler.GetUnitsByTeam(team)) out.push_back(unit->id);
	return out;
}
std::optional<std::vector<int>> OfTeamForStrip(lua_State* L, int team) {
	std::vector<int> out;
	if (!teamHandler.IsValidTeam(team)) return out;
	if (!LuaUtils::IsAlliedTeam(L, team)) return std::nullopt;   // a decoy would pass as what it looks like
	auto& known = Defs().strip;
	for (int def = 1, last = static_cast<int>(unitDefHandler->NumUnitDefs()); def <= last; ++def) {
		const auto& units = unitHandler.GetUnitsByTeamAndDef(team, def);
		if (units.empty()) continue;
		const auto [at, unknown] = known.try_emplace(def, false);
		if (unknown) {
			const Def* d = Find(def);
			at->second = d != nullptr && Core::HudQuick::Relevant(*d);
		}
		if (at->second) for (const auto* unit: units) out.push_back(unit->id);
	}
	return out;
}
bool SeenAsCommander(int id) {
	int def = 0;
	const DrawView view;
	if (!view.SeenDefId(id, def)) return false;
	const auto [at, unknown] = Defs().commanders.try_emplace(def, false);
	if (unknown) {
		const Def* d = Find(def);
		at->second = d != nullptr && d->CommandUnit();
	}
	return at->second;
}
bool HasGivenName(int id) {
	static const std::string KEY = "kt1_name";
	const CUnit* u = unitHandler.GetUnit(id);
	return u != nullptr && u->modParams.find(KEY) != u->modParams.end() && !GivenName(id).empty();
}
HudKit::Value Param(lua_State* L, int id, const std::string& key) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr) return std::monostate{};
	const auto found = unit->modParams.find(key);
	if (found == unit->modParams.end() || !(found->second.los & LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK)) return std::monostate{};
	return std::visit([](const auto& value) -> HudKit::Value {
		using T = std::decay_t<decltype(value)>;
		if constexpr (std::is_same_v<T, float> || std::is_same_v<T, bool> || std::is_same_v<T, std::string>) return value;
		else return std::monostate{};
	}, found->second.value);
}

bool CanReadOrders(lua_State* L, int id) { return Ally(L, id) != nullptr; }
std::vector<Order> Orders(lua_State* L, int id, int most) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr) return {};
	const auto* factory = dynamic_cast<const CFactoryCAI*>(unit->commandAI);
	return Copy(factory == nullptr ? unit->commandAI->commandQue : factory->newUnitCommands, most);
}
void EachOrder(lua_State* L, int id, const std::function<void(size_t, const OrderView&)>& see) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr) return;
	const auto* factory = dynamic_cast<const CFactoryCAI*>(unit->commandAI);
	size_t at = 0;
	for (const auto& c: factory == nullptr ? unit->commandAI->commandQue : factory->newUnitCommands)
		see(at++, {c.GetID(), c.GetTag(), c.GetOpts(), c.GetNumParams() == 0 ? nullptr : c.GetParams(), c.GetNumParams()});
}
std::vector<Order> ShownOrders(lua_State* L, int id, int most) {
	return KT1::Core::Orders::VisibleQueue(Orders(L, id), most);   // DS-000060: no internal entries anywhere in the queue
}
bool Stunned(int id) {
	const CUnit* u = unitHandler.GetUnit(id);
	return u != nullptr && (gu->spectatingFullView || teamHandler.AlliedTeams(gu->myTeam, u->team)) && u->IsStunned() && !u->beingBuilt;
}
bool AsIcon(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit != nullptr && unit->GetIsIcon();
}
std::string GivenName(int id) { return TextParam(id, "kt1_name"); }
std::string TextParam(int id, const char* key) {
	const CUnit* u = unitHandler.GetUnit(id);
	if (u == nullptr) return {};
	const auto it = u->modParams.find(key);
	if (it == u->modParams.end()) return {};
	const bool ours = gu->spectatingFullView || teamHandler.AlliedTeams(gu->myTeam, u->team);
	if (!ours && !((it->second.los & LuaRulesParams::RULESPARAMLOS_INLOS) && (u->losStatus[gu->myAllyTeam] & LOS_INLOS))) return {};
	const auto* text = std::get_if<std::string>(&it->second.value);
	return text == nullptr ? std::string() : *text;
}
std::optional<float> Rule(int id, const char* name) {
	float value = 0.0f;
	const DrawView view;
	return view.UnitRulesParam(id, name, value) ? std::optional<float>(value) : std::nullopt;
}
Facts Seen(int id) {
	Facts out;
	UnitStatus s;
	const DrawView view;
	if (!view.Status(id, s)) return out;
	out.valid = true;
	out.beingBuilt = s.beingBuilt;
	out.hasBuild = s.hasBuild;
	out.def = s.defId;
	out.team = s.team;
	out.health = s.health;
	out.maxHealth = s.maxHealth;
	out.build = s.buildProgress;
	return out;
}
std::optional<Flows> Resources(lua_State* L, int id) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr) return std::nullopt;
	Core::Economy::UnitRates rates;
	if (Economy::ReadRates(id, rates)) return Flows{rates.made.m, rates.used.m, rates.made.e, rates.used.e};
	return Flows{unit->resourcesMake.metal, unit->resourcesUse.metal, unit->resourcesMake.energy, unit->resourcesUse.energy};
}
std::optional<Flows> ResourcesSeen(lua_State* L, int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr) return std::nullopt;
	const bool allied = LuaUtils::IsAllyUnit(L, unit), seen = (unit->losStatus[gu->myAllyTeam] & LOS_INLOS) != 0;
	if (!Core::HudKit::CardShowsEconomy(allied, seen, gu->spectatingFullView)) return std::nullopt;
	Core::Economy::UnitRates rates;
	if (Economy::ReadRates(id, rates)) return Flows{rates.made.m, rates.used.m, rates.made.e, rates.used.e};
	return Flows{unit->resourcesMake.metal, unit->resourcesUse.metal, unit->resourcesMake.energy, unit->resourcesUse.energy};
}
std::optional<int> Target(lua_State* L, int id) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr || unit->weapons.empty()) return std::nullopt;
	const auto target = unit->weapons.front()->GetCurrentTarget();
	return target.type == Target_Unit && target.unit != nullptr ? std::optional<int>(target.unit->id) : std::nullopt;
}
std::optional<Feature> FeatureOf(lua_State* L, int id) {
	const auto* feature = featureHandler.GetFeature(id);
	if (feature == nullptr || !LuaUtils::IsFeatureVisible(L, feature)) return std::nullopt;
	const auto* d = feature->def;
	return Feature{d->description.empty() ? d->name : d->description, d->reclaimable, feature->resources.metal, feature->resources.energy};
}
std::vector<Order> FactoryOrders(lua_State* L, int id, int most) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr || dynamic_cast<const CFactoryCAI*>(unit->commandAI) == nullptr) return {};
	return Copy(unit->commandAI->commandQue, most);
}
std::optional<int> Building(lua_State* L, int id) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr) return std::nullopt;
	if (const auto* b = dynamic_cast<const CBuilder*>(unit); b != nullptr && b->curBuild != nullptr) return b->curBuild->id;
	if (const auto* f = dynamic_cast<const CFactory*>(unit); f != nullptr && f->curBuild != nullptr) return f->curBuild->id;
	return std::nullopt;
}
std::optional<float> BuildProgress(lua_State* L, int id) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr) return std::nullopt;
	if (const auto* b = dynamic_cast<const CBuilder*>(unit); b != nullptr && b->curBuild != nullptr) return b->curBuild->buildProgress;
	if (const auto* f = dynamic_cast<const CFactory*>(unit); f != nullptr && f->curBuild != nullptr) return f->curBuild->buildProgress;
	return std::nullopt;
}
bool Repeating(lua_State* L, int id) {
	const auto* unit = Ally(L, id);
	return unit != nullptr && unit->commandAI->repeatOrders;
}

bool ProductionLocked(int unit) { return BuildersApi::ProductionLocked(unit); }

std::vector<Button> ActiveButtons(bool visibleOnly) {
	std::vector<Button> out;
	if (guihandler == nullptr) return out;
	// A mixed selection still offers every product an unlocked producer
	// can make. Retain the engine indices of the buttons that remain.
	bool checkLocks = true;
	bool filtered = false;
	std::set<int> offered;
	int index = 0;
	for (const auto& d: guihandler->commands) {
		++index;
		if (d.id < 0 && checkLocks) {
			checkLocks = false;
			for (const int id : selectedUnitsHandler.selectedUnits)
				if (ProductionLocked(id)) { filtered = true; break; }
			if (filtered) {
				for (const int id : selectedUnitsHandler.selectedUnits) {
					const auto* u = unitHandler.GetUnit(id);
					if (u == nullptr || u->commandAI == nullptr || ProductionLocked(id)) continue;
					for (const auto* cmd : u->commandAI->GetPossibleCommands())
						if (cmd->id < 0) offered.insert(cmd->id);
				}
			}
		}
		if (d.id < 0 && filtered && !offered.contains(d.id)) continue;
		if (!visibleOnly || !d.hidden) out.push_back({index, d.id, d.disabled, d.name, d.tooltip, d.type, d.action, d.params});
	}
	return out;
}
std::vector<int> BuildOptions(int id) {
	std::vector<int> out;
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	if (d == nullptr) return out;
	for (const auto& [place, name]: d->buildOptions) if (const auto* option = unitDefHandler->GetUnitDefByName(name)) out.push_back(option->id);
	return out;
}
int Facing(lua_State* L, int id) {
	const auto* unit = Ally(L, id);
	return unit == nullptr ? 0 : static_cast<int>(unit->buildFacing);
}
std::optional<bool> SupportNeedsHQ(lua_State* L, int unit, int target) {
	if (unit < 0 || gu->spectating || !MayOrder(L)) return std::nullopt;
	const CUnit* source = Ally(L, unit);
	if (source == nullptr || source->team != gu->myTeam || !gu->GetMyPlayer()->CanControlTeam(source->team)) return std::nullopt;
	return EcoFrameApi::SupportNeedsHQ(unit, target);
}
std::vector<Button> Buttons(int id) {
	std::vector<Button> out;
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr || unit->team != gu->myTeam) return out;
	int index = 0;
	const bool locked = ProductionLocked(id);
	for (const auto* d: unit->commandAI->GetPossibleCommands()) {
		++index;
		if (d->id < 0 && locked) continue;
		out.push_back({index, d->id, d->disabled, d->name, d->tooltip, d->type, d->action, d->params});
	}
	return out;
}
std::optional<int> ActiveId() {
	if (guihandler == nullptr || guihandler->inCommand < 0 || guihandler->inCommand >= static_cast<int>(guihandler->commands.size())) return std::nullopt;
	return guihandler->commands[guihandler->inCommand].id;
}
static const SCommandDescription* Own(lua_State* L, int id, int command) {
	const auto* unit = Ally(L, id);
	if (unit == nullptr) return nullptr;
	for (const auto* d: unit->commandAI->GetPossibleCommands()) if (d->id == command) return d;
	return nullptr;
}
std::optional<float> ButtonState(lua_State* L, int id, int command) {
	const auto* d = Own(L, id, command);
	if (d == nullptr || d->params.empty()) return std::nullopt;
	char* end = nullptr;
	const float v = std::strtof(d->params[0].c_str(), &end);
	return end == d->params[0].c_str() ? std::nullopt : std::optional<float>(v);
}
bool EnabledButton(lua_State* L, int id, int command) {
	const auto* d = Own(L, id, command);
	return d != nullptr && !d->disabled;
}
bool HasButton(lua_State* L, int id, int command) { return Own(L, id, command) != nullptr; }
std::string CommandName(int id) {
	switch (id) {
		case CMD_STOP: return "STOP";
		case CMD_INSERT: return "INSERT";
		case CMD_REMOVE: return "REMOVE";
		case CMD_WAIT: return "WAIT";
		case CMD_TIMEWAIT: return "TIMEWAIT";
		case CMD_DEATHWAIT: return "DEATHWAIT";
		case CMD_SQUADWAIT: return "SQUADWAIT";
		case CMD_GATHERWAIT: return "GATHERWAIT";
		case CMD_MOVE: return "MOVE";
		case CMD_PATROL: return "PATROL";
		case CMD_FIGHT: return "FIGHT";
		case CMD_ATTACK: return "ATTACK";
		case CMD_AREA_ATTACK: return "AREA_ATTACK";
		case CMD_GUARD: return "GUARD";
		case CMD_GROUPSELECT: return "GROUPSELECT";
		case CMD_GROUPADD: return "GROUPADD";
		case CMD_GROUPCLEAR: return "GROUPCLEAR";
		case CMD_REPAIR: return "REPAIR";
		case CMD_FIRE_STATE: return "FIRE_STATE";
		case CMD_MOVE_STATE: return "MOVE_STATE";
		case CMD_SETBASE: return "SETBASE";
		case CMD_INTERNAL: return "INTERNAL";
		case CMD_SELFD: return "SELFD";
		case CMD_LOAD_UNITS: return "LOAD_UNITS";
		case CMD_LOAD_ONTO: return "LOAD_ONTO";
		case CMD_UNLOAD_UNITS: return "UNLOAD_UNITS";
		case CMD_UNLOAD_UNIT: return "UNLOAD_UNIT";
		case CMD_ONOFF: return "ONOFF";
		case CMD_RECLAIM: return "RECLAIM";
		case CMD_CLOAK: return "CLOAK";
		case CMD_STOCKPILE: return "STOCKPILE";
		case CMD_MANUALFIRE: return "MANUALFIRE";
		case CMD_RESTORE: return "RESTORE";
		case CMD_REPEAT: return "REPEAT";
		case CMD_TRAJECTORY: return "TRAJECTORY";
		case CMD_RESURRECT: return "RESURRECT";
		case CMD_CAPTURE: return "CAPTURE";
		case CMD_AUTOREPAIRLEVEL: return "AUTOREPAIRLEVEL";
		case CMD_IDLEMODE: return "IDLEMODE";
		default: return {};
	}
}
bool ActiveCommand() { return guihandler != nullptr && guihandler->inCommand >= 0; }
void Arm(int index) {
	if (guihandler != nullptr) guihandler->SetActiveCommand(index - 1, false);
}

// A factory appends a bare product id. BuilderCAI requires a position
// and Shift to append, one launch point per mobile producer (SPC-015).
void QueueProducts(lua_State* L, const std::vector<int>& units, const std::vector<int>& products) {
	if (products.empty() || !MayOrder(L)) return;
	std::vector<int> ordinary;
	std::vector<Command> commands;
	for (const int id: units) {
		const auto* unit = Ally(L, id);
		const auto* d = unit ? Of(L, id) : nullptr;
		if (d == nullptr || ProductionLocked(id)) continue;
		if (!d->MobileFactory() || d->factory) {
			ordinary.push_back(id);
			continue;
		}
		float3 site = unit->pos;
		site.x = Core::HudBuild::ProductSiteX(site.x, Input::MapSize().x);
		commands.clear();
		for (const int product: products) commands.emplace_back(-product, SHIFT_KEY, site);
		selectedUnitsHandler.SendCommandsToUnits({id}, commands);
	}
	if (ordinary.empty()) return;
	commands.clear();
	for (const int product: products) commands.emplace_back(-product);
	selectedUnitsHandler.SendCommandsToUnits(ordinary, commands);
}
void Give(lua_State* L, const std::vector<int>& units, int id, const std::vector<float>& params, unsigned char options) {
	if (units.empty() || !MayOrder(L)) return;
	unsigned char bits = 0;
	if (options & RIGHT) bits |= RIGHT_MOUSE_KEY;
	if (options & SHIFT) bits |= SHIFT_KEY;
	if (options & CTRL) bits |= CONTROL_KEY;
	Command c(id, bits);
	for (const float p: params) c.PushParam(p);
	selectedUnitsHandler.SendCommandsToUnits(units, {c});
	if (id < 0 && params.size() >= 3) Input::NoteGiven((options & SHIFT) ? Input::SHIFT : 0);   // UI-139: a placed build site is a click for the armed-mode rule
}
void Select(lua_State* L, const std::vector<int>& units, bool add) {
	if (!add) selectedUnitsHandler.ClearSelected();
	const int team = CLuaHandle::GetHandleSelectTeam(L);
	for (const int id: units) {
		auto* unit = unitHandler.GetUnit(id);
		if (unit == nullptr || unit->isDead || unit->noSelect) continue;
		const bool mine = team < 0 ? team == CEventClient::AllAccessTeam : team == unit->team;
		if (mine || CanSelectTeam(unit->team)) selectedUnitsHandler.AddUnit(unit);
	}
}
bool Selected(int id) { return selectedUnitsHandler.IsUnitSelected(id); }
bool OnScreen(lua_State* L, int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr) return false;
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	if (ally < 0 ? !CLuaHandle::GetHandleFullRead(L) : (unit->losStatus[ally] & LOS_INLOS) == 0) return false;
	return camera->InView(unit->midPos, unit->radius);
}
bool LabelVisible(lua_State* L, int id, bool showAttached) {
	if (!OnScreen(L, id)) return false;
	const CUnit* unit = unitHandler.GetUnit(id);
	return unit != nullptr && !unit->isDead && Core::HudSelect::Labels::Visible(
		unit->noDraw, unit->IsInVoid(), unit->GetTransporter() != nullptr, showAttached);
}
float Height(float x, float z) { return CGround::GetHeightReal(x, z, false); }
int TeamOf(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit == nullptr ? -1 : unit->team;
}
int MadeAt(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit == nullptr ? -1 : unit->creationFrame;
}
std::vector<Known> KnownOfTeam(lua_State* L, int team) {
	std::vector<Known> out;
	if (!teamHandler.IsValidTeam(team)) return out;
	for (const auto* unit: unitHandler.GetUnitsByTeam(team)) {
		if (unit->isDead || unit->beingBuilt || !LuaUtils::IsUnitVisible(L, unit)) continue;
		const float3 at = unit->GetErrorPos(gu->myAllyTeam, false);
		out.push_back({unit->id, at.x, at.z});
	}
	return out;
}
std::optional<int> Transporter(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit == nullptr || unit->transporter == nullptr ? std::nullopt : std::optional<int>(unit->transporter->id);
}
std::vector<int> Carried(lua_State* L, int id) {
	std::vector<int> out;
	const auto* unit = Ally(L, id);
	if (unit == nullptr || !unit->unitDef->IsTransportUnit()) return out;
	for (const auto& t: unit->transportedUnits) out.push_back(t.unit->unitDef->id);
	return out;
}
std::vector<int> CarriedIds(lua_State* L, int id) {
	std::vector<int> out;
	const auto* unit = Ally(L, id);
	if (unit == nullptr || !unit->unitDef->IsTransportUnit()) return out;
	for (const auto& t: unit->transportedUnits) out.push_back(t.unit->id);
	return out;
}
std::vector<int> Aboard(lua_State* L, int id) {   // PARITY:faf-re CAiTransportImpl.cpp:1744-1757: a stored aircraft is attached too
	auto out = CarriedIds(L, id);
	const auto* carry = Ally(L, id) == nullptr ? nullptr : Carry::Find();
	if (carry == nullptr) return out;
	if (const auto deck = carry->state.stored.find(id); deck != carry->state.stored.end()) out.insert(out.end(), deck->second.begin(), deck->second.end());
	return out;
}
std::vector<Lift> Lifts(lua_State* L, const std::vector<int>& units) {
	std::vector<const CUnit*> transports, riders;
	for (const int id: units) {
		const auto* u = Ally(L, id);
		if (u == nullptr || u->GetTransporter() != nullptr) continue;
		if (u->unitDef->IsTransportUnit() && u->unitDef->canfly) {
			if (u->transportedUnits.empty()) transports.push_back(u);
		} else if (!u->unitDef->canfly && !u->unitDef->IsImmobileUnit()) {
			riders.push_back(u);
		}
	}
	std::vector<Lift> out;
	if (Cargo::Ready()) {
		// Only selected transports participate in an assisted move. Reserve
		// space for the whole selection before telling any rider to stop.
		std::vector<int32_t> available, land;
		for (const auto* t : transports) available.push_back(t->id);
		for (const auto* r : riders) {
			if (std::any_of(transports.begin(), transports.end(), [r](const CUnit* t) { return t->CanTransport(r); }))
				land.push_back(r->id);
		}
		for (const auto& lift : Cargo::Spread(available, land)) {
			const auto* t = unitHandler.GetUnit(lift.transport);
			const auto* r = unitHandler.GetUnit(lift.rider);
			if (t != nullptr && r != nullptr && t->CanTransport(r)) out.push_back({lift.transport, lift.rider});
		}
		return out;
	}
	std::vector<int> room;
	for (const auto* t : transports) room.push_back(t->unitDef->transportCapacity);
	size_t next = 0;
	for (const auto* r: riders) {
		for (size_t i = 0; i < transports.size(); ++i) {
			const size_t at = (next + i) % transports.size();
			if (room[at] <= 0 || !transports[at]->CanTransport(r)) continue;
			--room[at];
			out.push_back({transports[at]->id, r->id});
			next = at + 1;
			break;
		}
	}
	return out;
}
std::vector<Lift> SmartLifts(lua_State* L, const std::vector<int>& units, bool nearby) {
	constexpr float NEARBY = 1024.0f;      // PLACEHOLDER: elmos from the riders' mean position an unselected transport is called from (the original takes selected transports only)
	if (!Cargo::Ready()) return Lifts(L, units);
	const auto lifts = [](const CUnit* u, bool selected) {
		return u->GetTransporter() == nullptr && u->unitDef->IsTransportUnit() && u->unitDef->canfly
			&& Core::Cargo::MayLoad(selected, !u->transportedUnits.empty());
	};
	std::vector<Core::Cargo::Candidate> cands;
	std::vector<int32_t> riders;
	float mx = 0, mz = 0;
	for (const int id: units) {
		const auto* u = Ally(L, id);
		if (u == nullptr || u->GetTransporter() != nullptr) continue;
		if (lifts(u, true)) cands.push_back({u->id, u->pos.x, u->pos.z, true, true});
		else if (!u->unitDef->canfly && !u->unitDef->IsImmobileUnit()) {
			riders.push_back(u->id);
			mx += u->pos.x;
			mz += u->pos.z;
		}
	}
	if (!cands.empty()) std::erase_if(riders, [](int32_t id) { return !Core::Cargo::MayBoard(DefParams::Is(*unitHandler.GetUnit(id)->unitDef, "command_unit", "1"), true); });
	if (riders.empty()) return {};
	mx /= static_cast<float>(riders.size());
	mz /= static_cast<float>(riders.size());
	if (cands.empty()) {
		if (!nearby) return {};
		for (const auto* u: unitHandler.GetUnitsByTeam(TeamOf(riders.front())))
			if (lifts(u, false)) cands.push_back({u->id, u->pos.x, u->pos.z, false, u->commandAI->commandQue.empty()});
	}
	const auto transports = Core::Cargo::CallTransports(cands, mx, mz, NEARBY);
	std::vector<Lift> out;
	for (const auto& l: Cargo::Spread(transports, riders)) {
		const auto* t = unitHandler.GetUnit(l.transport);
		const auto* r = unitHandler.GetUnit(l.rider);
		if (t != nullptr && r != nullptr && t->CanTransport(r)) out.push_back({l.transport, l.rider});
	}
	return out;
}
bool Drawn(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit != nullptr && !unit->noDraw && camera->InView(unit->drawMidPos, unit->GetDrawRadius());
}
std::optional<int> UnitAt(int x, int y) {
	if (x < 0 || x >= globalRendering->viewSizeX || y < 0 || y >= globalRendering->viewSizeY) return std::nullopt;
	const CUnit* unit = nullptr;
	const CFeature* feature = nullptr;
	TraceRay::GuiTraceRay(camera->GetPos(), camera->CalcPixelDir(x, y), camera->GetFarPlaneDist() * 1.4f, nullptr, unit, feature, true, false, false);   // DESIGN: as Spring.TraceScreenRay
	return unit == nullptr ? std::nullopt : std::optional<int>(unit->id);
}
std::vector<int> InRectangle(lua_State* L, float x1, float y1, float x2, float y2) {
	namespace S = Core::HudSelect;
	const auto vec = [](const float3& v) { return S::Vec{v.x, v.y, v.z}; };
	// at least a pixel each way: a flat rectangle has no solid
	const int left = static_cast<int>(std::floor(std::min(x1, x2))), right = std::max(left + 1, static_cast<int>(std::ceil(std::max(x1, x2))));
	const int top = static_cast<int>(std::floor(std::min(y1, y2))), bottom = std::max(top + 1, static_cast<int>(std::ceil(std::max(y1, y2))));
	const auto ray = [&](int x, int y) { return vec(camera->CalcPixelDir(x, y)); };
	const S::BandSolid solid(vec(camera->GetPos()), {ray(left, top), ray(right, top), ray(right, bottom), ray(left, bottom)},
		vec(camera->GetForward()), camera->GetFarPlaneDist());
	std::vector<int> out;
	for (int team = 0; team < teamHandler.ActiveTeams(); ++team) {
		if (!CanSelectTeam(team)) continue;
		for (const auto* unit: unitHandler.GetUnitsByTeam(team)) {
			if (unit->noSelect || unit->isDead || SupComSelect::UnfinishedHidden(unit) || unit->GetTransporter() != nullptr || !LuaUtils::IsUnitVisible(L, unit)) continue;
			const auto& box = unit->selectionVolume;   // DS-000173: the box a click picks, where the unit is drawn
			const float3 middle = unit->drawMidPos + unit->GetObjectSpaceVec(box.GetOffsets());
			if (!solid.Takes({vec(middle), {vec(unit->rightdir), vec(unit->updir), vec(unit->frontdir)}, vec(box.GetHScales())})) continue;
			out.push_back(unit->id);
		}
	}
	return out;
}
namespace {
float pickHalf = 0.0f;
std::vector<int> boxPreview;
}
void PickSquare(float half) { pickHalf = half; }
void BoxPreview(std::vector<int> units) { boxPreview = std::move(units); }
const std::vector<int>& BoxPreview() { return boxPreview; }
static bool pressHeld = false;
void HoldPress(bool held) { pressHeld = held; }
bool PressHeld() { return pressHeld; }
// Every army in sight, as the original's pick (faf-re ui/UiRuntimeTypes.cpp:20932-21110): a unit on a carrier, a dead one and one
// still hidden while it goes up are left out; the nearest position on screen wins (Core/HudSelect/Select.h NearestPick).
template <class Seen> static std::optional<int> NearIn(int x, int y, const Seen& seen) {
	if (pickHalf <= 0.0f) return std::nullopt;
	if (x < 0 || x >= globalRendering->viewSizeX || y < 0 || y >= globalRendering->viewSizeY) return std::nullopt;
	namespace S = Core::HudSelect;
	const auto vec = [](const float3& v) { return S::Vec{v.x, v.y, v.z}; };
	const int left = static_cast<int>(std::floor(x - pickHalf)), right = static_cast<int>(std::ceil(x + pickHalf));
	const int top = static_cast<int>(std::floor(y - pickHalf)), bottom = static_cast<int>(std::ceil(y + pickHalf));
	const auto ray = [&](int px, int py) { return vec(camera->CalcPixelDir(px, py)); };
	const S::BandSolid solid(vec(camera->GetPos()), {ray(left, top), ray(right, top), ray(right, bottom), ray(left, bottom)},
		vec(camera->GetForward()), camera->GetFarPlaneDist());
	std::vector<S::PickCandidate> in;
	for (int team = 0; team < teamHandler.ActiveTeams(); ++team) {
		for (const auto* unit: unitHandler.GetUnitsByTeam(team)) {
			if (unit->isDead || unit->noDraw || SupComSelect::UnfinishedHidden(unit) || unit->GetTransporter() != nullptr || !seen(unit)) continue;
			const auto& box = unit->selectionVolume;
			const float3 middle = unit->drawMidPos + unit->GetObjectSpaceVec(box.GetOffsets());
			if (!solid.Takes({vec(middle), {vec(unit->rightdir), vec(unit->updir), vec(unit->frontdir)}, vec(box.GetHScales())})) continue;
			const float3 p = camera->CalcViewPortCoordinates(unit->drawPos);
			if (p.z >= 1.0f) continue;   // behind the camera
			in.push_back({unit->id, p.x, static_cast<float>(globalRendering->viewSizeY) - p.y});   // DESIGN: from the top, as the cursor
		}
	}
	return S::NearestPick(in, static_cast<float>(x), static_cast<float>(y));
}
std::optional<int> UnitNear(lua_State* L, int x, int y) {
	if (const auto best = NearIn(x, y, [L](const CUnit* u) { return LuaUtils::IsUnitVisible(L, u); })) return best;
	return UnitAt(x, y);   // DESIGN: no square, or a unit whose box the ray meets but whose solid misses the square
}
// as LuaUtils::IsUnitVisible for the local player: allied, seen or on radar, or every unit with the full view
std::optional<int> PickedAt(int x, int y) {
	return NearIn(x, y, [](const CUnit* u) {
		return gu->spectatingFullView || u->allyteam == gu->myAllyTeam || (u->losStatus[gu->myAllyTeam] & (LOS_INLOS | LOS_INRADAR)) != 0;
	});
}
bool Orderable(int id) {
	const CUnit* u = id < 0 ? nullptr : unitHandler.GetUnit(id);
	return u != nullptr && !u->isDead && (SupComLocalView::OrderFullView() || u->allyteam == gu->myAllyTeam
		|| (u->losStatus[gu->myAllyTeam] & (LOS_INLOS | LOS_INRADAR)) != 0);
}
bool OrderableFeature(int id) {
	const CFeature* f = id < 0 ? nullptr : featureHandler.GetFeature(id);
	return f != nullptr && !f->deleteMe && (SupComLocalView::OrderFullView() || f->IsInLosForAllyTeam(gu->myAllyTeam));
}
static int spotOrder = 0;
void SetSpotOrder(int order) { spotOrder = order; }
bool TakeSpotOrder(int order) { return order != 0 && std::exchange(spotOrder, 0) == order; }
std::optional<Spot> Ground(int x, int y) {
	if (x < 0 || x >= globalRendering->viewSizeX || y < 0 || y >= globalRendering->viewSizeY) return std::nullopt;
	const float range = camera->GetFarPlaneDist() * 1.4f;   // DESIGN: as Spring.TraceScreenRay
	const float3 from = camera->GetPos();
	const float3 dir = camera->CalcPixelDir(x, y);
	const CUnit* unit = nullptr;
	const CFeature* feature = nullptr;
	const float dist = TraceRay::GuiTraceRay(from, dir, range, nullptr, unit, feature, true, true, false);
	if (dist < 0.0f || dist > range - 300.0f) return std::nullopt;   // DESIGN: as Spring.TraceScreenRay
	const float3 at = from + dir * dist;
	return Spot{at.x, at.y, at.z};
}

Pressed Keys() {
	return {KeyInput::GetKeyModState(KMOD_ALT) != 0, KeyInput::GetKeyModState(KMOD_CTRL) != 0, KeyInput::GetKeyModState(KMOD_SHIFT) != 0};
}
void DragThresholds(float selection, float reclaim) {
	if (mouse == nullptr) return;
	mouse->kt1SelectionPixels = selection;
	mouse->kt1ReclaimPixels = reclaim;
}
void ClaimLeftOrder() {
	if (mouse == nullptr) return;
	auto& left = mouse->buttons[SDL_BUTTON_LEFT];
	if (left.pressed) left.kt1OrderPress = true;
}
MouseAt Mouse() {
	if (mouse == nullptr) return {};
	const auto& left = mouse->buttons[SDL_BUTTON_LEFT];
	return {static_cast<float>(mouse->lastx), static_cast<float>(mouse->lasty), left.pressed, mouse->buttons[SDL_BUTTON_RIGHT].pressed,
		static_cast<float>(left.x), static_cast<float>(left.y), left.pressed && left.kt1OrderPress};
}
bool FileExists(const std::string& path) { return CFileHandler::FileExists(path, SPRING_VFS_ALL); }

std::optional<Flow> Spending(lua_State* L, int id, bool metal) {
	if (!teamHandler.IsValidTeam(id) || !LuaUtils::IsAlliedTeam(L, id)) return std::nullopt;
	const auto* team = teamHandler.Team(id);
	if (team == nullptr) return std::nullopt;
	return metal ? Flow{team->res.metal, team->resPrevPull.metal, team->resPrevExpense.metal}
		: Flow{team->res.energy, team->resPrevPull.energy, team->resPrevExpense.energy};
}

} // namespace KT1::HudUnits

// The stock union takes the first descriptor for each id. For a mixed
// selection an enabled member must win regardless of selection order.
void KT1::HudHandler::PreferEnabled(std::vector<SCommandDescription>& commands) {
	if (selectedUnitsHandler.selectedUnits.size() < 2) return;
	std::map<int, SCommandDescription*> disabled;
	for (auto& cmd: commands) if (cmd.disabled) disabled.emplace(cmd.id, &cmd);
	for (const int id: selectedUnitsHandler.selectedUnits) {
		if (disabled.empty()) break;
		const auto* unit = unitHandler.GetUnit(id);
		if (unit == nullptr) continue;
		for (const auto* desc: unit->commandAI->GetPossibleCommands()) {
			if (desc->disabled || desc->showUnique) continue;
			const auto it = disabled.find(desc->id);
			if (it == disabled.end()) continue;
			*it->second = *desc;
			disabled.erase(it);
		}
	}
}
