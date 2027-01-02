/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: see KT1OrdersAct.h. Each question is the engine form of the call ord_orders.lua makes.

#include "KT1OrdersAct.h"
#include "Game/KT1/Core/Lifecycle/Detonator.h"
#include "Game/KT1/Core/Orders/AutoReclaim.h"

#include <algorithm>
#include <string>
#include <variant>

#include "OrdersInternal.h"

#include "Game/KT1/Rules/AMove/AMoveApi.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/Formations/FormationsApi.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "Game/KT1/Rules/Orders/WorkOrder.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/Targeting/TargetingApi.h"
#include "Game/KT1/Core/Orders/GuardRules.h"
#include "Sim/Units/CommandAI/BuilderCAI.h"
#include "Sim/Units/CommandAI/BuilderCaches.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/GuardQuiet.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaPathFinder.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Game/KT1/Rules/Common/Sides.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "System/UnorderedMap.hpp"

namespace KT1::Orders {

namespace CO = Core::Orders;

namespace {

constexpr float TREE_FEATURE_RADIUS = 20.0f;   // DESIGN: LuaUtils::PushModelRadius's TREE_RADIUS (a Lua-side engine value)

CUnit* U(CO::UnitId id) { return (id < 0) ? nullptr : unitHandler.GetUnit(id); }

int CommandId(CO::CommandKind kind) {
	switch (kind) {
		case CO::CommandKind::Attack: return CMD_ATTACK;
		case CO::CommandKind::Repair: return CMD_REPAIR;
		case CO::CommandKind::Reclaim: return CMD_RECLAIM;
		case CO::CommandKind::Guard: return CMD_GUARD;
		default: return CMD_MOVE;
	}
}

// a shield rules param as cmb_shields.lua publishes it; false: the unit has none
bool NumberParam(const CUnit& u, const char* name, float& out) {
	const auto it = u.modParams.find(name);
	if (it == u.modParams.end()) return false;
	const float* number = std::get_if<float>(&it->second.value);
	if (number == nullptr) return false;
	out = *number;
	return true;
}

bool HoldsFire(const CUnit& u) {
	const auto it = u.modParams.find("fire_state");
	if (it == u.modParams.end()) return false;
	const std::string* name = std::get_if<std::string>(&it->second.value);
	return name != nullptr && *name == "hold";
}

spring::unordered_map<int, CO::RingView>& Rings() {
	static spring::unordered_map<int, CO::RingView> rings;   // looked up only, never walked
	return rings;
}

} // namespace

void ForgetRings() { Rings().clear(); }

int LRingPlace(lua_State* L) {
	if (!CLuaHandle::GetHandleSynced(L)) return 0;
	const int unit = luaL_checkint(L, 1);   // DESIGN: the arguments in the order of the header
	if (lua_isnoneornil(L, 2)) {
		Rings().erase(unit);
		return 0;
	}
	CO::RingView ring;
	ring.guarded = luaL_checkint(L, 2);
	ring.dx = luaL_checkfloat(L, 3);        // DESIGN
	ring.dz = luaL_checkfloat(L, 4);        // DESIGN
	ring.settled = lua_toboolean(L, 5) != 0;   // DESIGN
	Rings()[unit] = ring;
	return 0;
}

namespace Internal {
void SetRing(int unit, int guarded, float dx, float dz) {
	CO::RingView& ring = Rings()[unit];
	ring.settled = ring.settled && ring.guarded == guarded;
	ring.guarded = guarded;
	ring.dx = dx;
	ring.dz = dz;
}
bool RingShared(int unit, int guarded) {
	return std::any_of(Rings().begin(), Rings().end(), [&](const auto& r) { return r.first != unit && r.second.guarded == guarded; });
}
void DropRing(int unit) { Rings().erase(unit); }
bool RingOf(int unit, int& guarded, float& dx, float& dz) {
	const auto it = Rings().find(unit);
	if (it == Rings().end()) return false;
	guarded = it->second.guarded;
	dx = it->second.dx;
	dz = it->second.dz;
	return true;
}
} // namespace Internal

bool RingSettled(CO::UnitId unit, bool& settled) {
	const auto it = Rings().find(unit);
	if (it == Rings().end()) return false;
	settled = it->second.settled;
	return true;
}

void SaveRings(std::vector<CO::RingEntry>& out) {
	out.clear();
	for (const auto& [unit, ring] : Rings()) out.push_back({unit, ring});
	// the map's order is not the same on every machine: the save is in unit order
	std::sort(out.begin(), out.end(), [](const CO::RingEntry& a, const CO::RingEntry& b) { return a.unit < b.unit; });
}

void LoadRings(const std::vector<CO::RingEntry>& in) {
	Rings().clear();
	for (const CO::RingEntry& e : in) Rings()[e.unit] = e.ring;
}

void EngineActPort::Begin(const SimContext* c, CO::UnitId unit) {
	context = c;
	current = unit;
	orders.clear();
	inserted.clear();
	removed.clear();
	amoveTag = -1;
}

bool EngineActPort::Unit(CO::UnitId unit, CO::UnitView& out) {
	const CUnit* u = U(unit);
	if (u == nullptr) return false;
	out.defId = u->unitDef->id;
	const CUnit* viewer = U(current);
	out.ally = viewer != nullptr ? CO::SideFor(viewer->allyteam, u->allyteam, Sides::Same(viewer->allyteam, u->allyteam)) : u->allyteam;
	out.x = u->pos.x;
	out.y = u->pos.y;
	out.z = u->pos.z;
	out.vx = u->speed.x;
	out.vz = u->speed.z;
	out.radius = u->radius;
	out.health = u->health;
	out.maxHealth = u->maxHealth;
	out.fuelShort = FuelApi::Short(u->id);
	out.build = u->buildProgress;
	out.beingBuilt = u->beingBuilt;
	out.dead = u->isDead;
	out.holdsFire = !Core::Lifecycle::TakesEnemies(u->unitDef->canKamikaze, HoldsFire(*u));
	out.airborne = u->unitDef->canfly && u->IsInAir();
	{
		// DS-000041: the per-kind RECLAIMABLE flag (eco_reclaimable), not the engine field that is true on every def
		const auto it = u->unitDef->customParams.find("eco_reclaimable");
		const char* eco = (it == u->unitDef->customParams.end()) ? nullptr : it->second.c_str();
		out.reclaimable = KT1::Core::Orders::AutoReclaimable(u->unitDef->reclaimable, eco);
	}
	out.neutral = IntelCoverageApi::BodyOf(u)->IsNeutral();   // IN2: a false contact goes by its jammer
	out.held = u->kt1MotionLock || u->IsStunned() || u->GetTransporter() != nullptr;
	return true;
}

// Spring.GetUnitsInCylinder as the gadgets see it: the quad field's order, the mid position inside the circle, and no
// fake contacts (fake_units.lua)
void EngineActPort::InCylinder(float x, float z, float radius, std::vector<CO::UnitId>& out) {
	out.clear();
	QuadFieldQuery query;
	quadField.GetUnitsExactMid(query, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	for (const CUnit* u : *query.units) {
		if (!Fakes::Is(u) && u->midPos.SqDistance2D(float3(x, 0.0f, z)) <= radius * radius) out.push_back(u->id);
	}
}

// InCylinder and the false contacts besides (IN2). Blip leaves out those its army knows to be false
void EngineActPort::GuardTargets(CO::UnitId, const CO::UnitView& me, float reach, float jammerReach, std::vector<CO::UnitId>& out) {
	out.clear();
	const float3 at(me.x, 0.0f, me.z);
	QuadFieldQuery query;
	quadField.GetUnitsExactMid(query, float3(me.x - reach, 0.0f, me.z - reach), float3(me.x + reach, 0.0f, me.z + reach));
	for (const CUnit* u : *query.units) {
		if (u->midPos.SqDistance2D(at) > reach * reach) continue;
		if (Fakes::Is(u)) {
			const CUnit* jammer = IntelCoverageApi::BodyOf(u);
			if (jammer == u || jammer->pos.SqDistance2D(at) > jammerReach * jammerReach) continue;
		}
		out.push_back(u->id);
	}
}

// the intel rules set the sight bit for "seen"; without them it is the engine's line of sight, the same bit
bool EngineActPort::Seen(int32_t ally, CO::UnitId enemy) {
	const CUnit* u = U(enemy);
	return u != nullptr && ally >= 0 && (u->losStatus[ally] & LOS_INLOS) != 0;
}

bool EngineActPort::Blip(int32_t ally, CO::UnitId enemy) {
	const CUnit* u = U(enemy);
	return u != nullptr && ally >= 0 && (u->losStatus[ally] & (LOS_INLOS | LOS_INRADAR)) != 0;
}

// DS-000051: the original's FindBestEnemy ranks by the weapon's target priorities. Weapon 1 first (group 0), then the
// best other weapon; a unit with no weapon keeps the nearest
int32_t EngineActPort::TargetLane(CO::UnitId unit, CO::UnitId enemy) {
	const CUnit* u = U(unit);
	const CUnit* t = U(enemy);
	if (u == nullptr || t == nullptr || u->weapons.empty()) return 0;
	int32_t group = 0, rank = 0;
	if (!Targeting::BestKey(unit, IntelCoverageApi::BodyOf(t)->unitDef->id, group, rank)) return -1;
	return CO::TargetLaneOf(group, rank);
}

CO::UnitId EngineActPort::Building(CO::UnitId builder) {
	const CUnit* u = U(builder);
	if (u == nullptr) return CO::NO_UNIT;
	const CBuilder* b = dynamic_cast<const CBuilder*>(u);
	if (b != nullptr && b->curBuild != nullptr) return b->curBuild->id;
	const CFactory* f = dynamic_cast<const CFactory*>(u);
	if (f != nullptr && f->curBuild != nullptr) return f->curBuild->id;
	return CO::NO_UNIT;
}

bool EngineActPort::Reclaiming(CO::UnitId builder, int32_t target, bool feature) {
	const CBuilder* b = dynamic_cast<const CBuilder*>(U(builder));
	if (b == nullptr || b->curReclaim == nullptr || b->curReclaim->id != target) return false;
	return feature == (dynamic_cast<const CFeature*>(b->curReclaim) != nullptr);
}

bool EngineActPort::Capturing(CO::UnitId builder, CO::UnitId target) {
	const CBuilder* b = dynamic_cast<const CBuilder*>(U(builder));
	return b != nullptr && b->curCapture != nullptr && b->curCapture->id == target;
}

CO::WayIn EngineActPort::WayTo(CO::UnitId unit, float x, float z, float reach) {
	constexpr int SHORT_LOOK = 8192;    // DESIGN: squares, nearest the target first: enough where the ground is open, and cheap
	constexpr int LONG_LOOK = 262144;   // DESIGN: that many with none in reach: no way worth the name. One such look a step
	const CUnit* u = U(unit);
	if (u == nullptr) return CO::WayIn::Open;
	// a building closes its own squares, so the look seldom ends at the target itself: what counts is how near it came
	const auto inReach = [&](const UnitReachPoint& to) {
		const float dx = to.x - x, dz = to.z - z;
		return to.reached || dx * dx + dz * dz <= reach * reach;
	};
	UnitReachPoint to;
	if (!GetUnitReach(*u, x, z, SHORT_LOOK, to, true)) return CO::WayIn::Open;   // it flies, or stands where it does not fit
	if (inReach(to)) return CO::WayIn::Open;
	if (!to.limited) return CO::WayIn::Shut;
	if (longLook == gs->frameNum) return CO::WayIn::Later;
	longLook = gs->frameNum;
	if (!GetUnitReach(*u, x, z, LONG_LOOK, to, true)) return CO::WayIn::Open;
	return inReach(to) ? CO::WayIn::Open : CO::WayIn::Shut;
}

void EngineActPort::Queue(CO::UnitId unit, int32_t max, std::vector<CO::OrderView>& out) {
	if (write || unit != current || (inserted.empty() && removed.empty())) {
		Internal::ReadQueue(unit, max, out);
		return;
	}
	out = inserted;
	Internal::ReadQueue(unit, -1, read);
	for (const CO::OrderView& c : read) {
		if (std::find(removed.begin(), removed.end(), c.tag) == removed.end()) out.push_back(c);
	}
	if (static_cast<int32_t>(out.size()) > max) out.resize(max);
}

bool EngineActPort::Feature(int32_t feature, float& x, float& z, float& radius) {
	const CFeature* f = (feature < 0) ? nullptr : featureHandler.GetFeature(feature);
	if (f == nullptr) return false;
	x = f->pos.x;
	z = f->pos.z;
	// FeatureDefs[id].radius: the model's radius, 0 without a model, a fixed one for a tree
	radius = 0.0f;
	if (f->def->drawType == DRAWTYPE_MODEL) {
		const S3DModel* model = f->def->LoadModel();
		if (model != nullptr) radius = model->radius;
	} else if (f->def->drawType != DRAWTYPE_NONE) {
		radius = TREE_FEATURE_RADIUS;
	}
	return true;
}

float EngineActPort::GroundHeight(float x, float z) { return CGround::GetHeightReal(x, z, true); }

// Spring.TestMoveOrder(def, x, y, z) as synced code calls it: terrain and objects
bool EngineActPort::CanStand(int32_t defId, float x, float y, float z) {
	const UnitDef* ud = unitDefHandler->GetUnitDefByID(defId);
	if (ud == nullptr || ud->pathType == -1u) return false;
	const MoveDef* md = moveDefHandler.GetMoveDefByPathType(ud->pathType);
	if (md == nullptr) return !ud->IsImmobileUnit();
	const float3 pos(x, y, z);
	MoveTypes::CheckCollisionQuery query(md, pos);
	return md->TestMoveSquare(query, pos, ZeroVector, true, true, false);
}

// GG.Shields.Room ~= nil: the shield is up and below its maximum, from the rules params cmb_shields.lua publishes
bool EngineActPort::ShieldHasRoom(CO::UnitId unit) {
	const CUnit* u = U(unit);
	float up = 0, health = 0, most = 0;
	if (u == nullptr || !NumberParam(*u, "shield_up", up) || !NumberParam(*u, "shield_health", health)) return false;
	const auto it = u->unitDef->customParams.find("shd_max_health");
	if (it != u->unitDef->customParams.end()) most = static_cast<float>(atof(it->second.c_str()));
	return up != 0 && health < most;
}

bool EngineActPort::SiteOrUpgrade(CO::UnitId unit) {
	const CUnit* u = U(unit);
	if (u == nullptr || !u->immobile || u->unitDef->IsFactoryUnit()) return false;
	const auto& cp = u->unitDef->customParams;
	if (cp.find("shd_max_health") != cp.end() || cp.find("spc_silo_kind") != cp.end()) return false;
	return u->beingBuilt || (EcoFrameApi::Active() && EcoFrameApi::Upgrading(unit));
}

bool EngineActPort::WorksOnItself(CO::UnitId unit) { return Internal::WorksOnItself(unit); }
bool Internal::WorksOnItself(int unit) {
	return U(unit) != nullptr && ((EcoFrameApi::Active() && EcoFrameApi::Upgrading(unit)) || AbilitiesApi::Enhancing(unit) || (SiloApi::Active() && SiloApi::Loading(unit)));
}

bool EngineActPort::BuildsStructure(CO::UnitId unit, int32_t buildId) {
	const CUnit* u = U(unit);
	const CBuilderCAI* cai = u != nullptr ? dynamic_cast<const CBuilderCAI*>(u->commandAI) : nullptr;
	const UnitDef* made = unitDefHandler->GetUnitDefByID(-buildId);
	return cai != nullptr && made != nullptr && made->IsImmobileUnit() && cai->buildOptions.find(buildId) != cai->buildOptions.end();
}

// DESIGN: under one unit of energy counts as an empty store (spending leaves fractions)
bool EngineActPort::EnergyEmpty(CO::UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr && teamHandler.IsValidTeam(u->team) && teamHandler.Team(u->team)->res.energy < 1.0f;
}

float EngineActPort::MassShare(CO::UnitId unit) {
	const CUnit* u = U(unit);
	if (u == nullptr || !teamHandler.IsValidTeam(u->team)) return 0.0f;
	const CTeam* t = teamHandler.Team(u->team);
	return t->resStorage.metal > 0.0f ? t->res.metal / t->resStorage.metal : 0.0f;
}

float EngineActPort::EnergyShare(CO::UnitId unit) {
	const CUnit* u = U(unit);
	if (u == nullptr || !teamHandler.IsValidTeam(u->team)) return 0.0f;
	const CTeam* t = teamHandler.Team(u->team);
	return t->resStorage.energy > 0.0f ? t->res.energy / t->resStorage.energy : 0.0f;
}

CO::PatrolArea EngineActPort::WorkArea(CO::UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr ? MatchStartApi::NoRushOf(u->team) : CO::PatrolArea{};
}

bool EngineActPort::BeingReclaimed(CO::UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr && CBuilderCaches::IsUnitBeingReclaimed(u);
}

void EngineActPort::FeatureYield(int32_t feature, float& mass, float& energy) {
	const CFeature* f = featureHandler.GetFeature(feature);
	mass = f != nullptr ? f->resources.metal : 0.0f;
	energy = f != nullptr ? f->resources.energy : 0.0f;
}

void EngineActPort::Reclaimable(float x, float z, float radius, std::vector<int32_t>& out) {
	out.clear();
	QuadFieldQuery query;
	quadField.GetFeaturesExact(query, float3(x, 0.0f, z), radius, false);
	for (const CFeature* f : *query.features) {
		if (f->def->reclaimable && !f->deleteMe && f->reclaimLeft > 0) out.push_back(f->id);
	}
}

bool EngineActPort::Ring(CO::UnitId unit, CO::RingView& out) {
	const auto it = Rings().find(unit);
	if (it == Rings().end()) return false;
	out = it->second;
	return true;
}

void EngineActPort::SetRingSettled(CO::UnitId unit, bool settled) {
	const auto it = Rings().find(unit);
	if (it != Rings().end()) it->second.settled = settled;
}

void EngineActPort::StartAMove(CO::UnitId unit, uint32_t tag, float x, float y, float z) {
	amoveTag = static_cast<float>(tag);
	if (FormationMoves::WaitsForRow(unitHandler.GetUnit(unit))) return;   // MO2b: the turn asks again, at the latest with the safety net
	if (write && context != nullptr) AMove::Start(*context, unit, tag, x, y, z);
}

void EngineActPort::Order(CO::UnitId unit, int commandID, std::span<const float> params, std::uint8_t options) {
	if (write) {
		Internal::Give(unit, commandID, params, options);
		return;
	}
	CO::OrderIssue issue;
	issue.unit = unit;
	issue.id = commandID;
	issue.options = options;
	issue.numParams = static_cast<uint8_t>(std::min(params.size(), issue.params.size()));
	std::copy_n(params.begin(), issue.numParams, issue.params.begin());
	orders.push_back(issue);
}

void EngineActPort::Remove(CO::UnitId unit, std::span<const uint32_t> tags) {
	std::array<float, CO::ISSUE_PARAMS> params{};
	const size_t n = std::min(tags.size(), params.size());
	for (size_t i = 0; i < n; ++i) params[i] = static_cast<float>(tags[i]);
	Order(unit, CMD_REMOVE, std::span<const float>(params.data(), n), 0);
	if (write || unit != current) return;
	for (const uint32_t tag : tags) {
		removed.push_back(tag);
		std::erase_if(inserted, [tag](const CO::OrderView& c) { return tag != 0 && c.tag == tag; });
	}
}

void EngineActPort::Hold(CO::UnitId unit) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (write && u != nullptr && u->commandAI != nullptr) u->commandAI->StopMove();
}

bool EngineActPort::Insert(CO::UnitId unit, const CO::StepOrderSpec& order, uint32_t& tag) {
	const int id = order.kind == CO::CommandKind::Build ? order.id : CommandId(order.kind);
	std::array<float, CO::ISSUE_PARAMS> params{};
	params[0] = 0.0f;                                       // DESIGN: CMD.INSERT's position, id and options
	params[1] = static_cast<float>(id);
	params[2] = static_cast<float>(INTERNAL_ORDER);         // DESIGN
	const size_t head = 3;                                  // DESIGN
	for (size_t i = 0; i < order.numParams; ++i) params[head + i] = order.params[i];
	Order(unit, CMD_INSERT, std::span<const float>(params.data(), head + order.numParams), ALT_KEY);
	if (!write) {
		// it is taken to be the front, with no tag of the engine's
		CO::OrderView v;
		v.id = id;
		v.kind = order.kind;
		v.options = INTERNAL_ORDER;
		v.internal = true;
		v.numParams = order.numParams;
		std::copy_n(order.params, order.numParams, v.params.begin());
		if (unit == current) inserted.insert(inserted.begin(), v);
		tag = 0;
		return true;
	}
	Internal::ReadQueue(unit, 1, read);
	if (read.empty() || read.front().id != id) return false;
	tag = read.front().tag;
	KT1LinkFront(unitHandler.GetUnit(unit)->commandAI->commandQue);   // DS-000042: an assist, a walk round, a side job goes with its order
	return true;
}

void EngineActPort::ReaimBegins(CO::UnitId unit) { if (write) GuardQuiet::Begin(unit); }
void EngineActPort::ReaimEnds() { GuardQuiet::End(); }

} // namespace KT1::Orders
