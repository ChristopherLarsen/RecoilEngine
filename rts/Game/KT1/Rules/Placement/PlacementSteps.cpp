/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: the Allow call-ins (step 3), units and props on a site (P1 to P3) and the per-frame watch (step 4),
// game_placement.lua's call-ins in its order. Every engine write asks Check::MayWrite (none in check mode).

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <variant>

#include "PlacementAdapter.h"
#include "Game/KT1/Core/Move/PropPath.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/PlantFall/ClusterStems.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"

#include "Game/GameHelper.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "System/Log/ILog.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::PlacementImpl {
namespace {

// game_placement QUEUED: an order that starts a new queue unless shift is held
bool IsQueuedCmd(int id) {
	switch (id) {
		case CMD_STOP: case CMD_MOVE: case CMD_PATROL: case CMD_FIGHT: case CMD_MOVE_ALT: case CMD_ATTACK: case CMD_AREA_ATTACK:
		case CMD_GUARD: case CMD_REPAIR: case CMD_RECLAIM: case CMD_RESTORE: case CMD_RESURRECT: case CMD_CAPTURE:
		case CMD_LOAD_UNITS: case CMD_LOAD_ONTO: case CMD_UNLOAD_UNITS: case CMD_UNLOAD_UNIT: case CMD_WAIT: return true;
		default: return false;
	}
}

// Spring.TestMoveOrder(def, x, y, z, 0, 0, 0, true, true, false) from synced Lua (full read)
bool TestMoveOrder(const UnitDef* ud, float x, float y, float z) {
	if (ud == nullptr || ud->pathType == -1u) return false;
	const MoveDef* md = moveDefHandler.GetMoveDefByPathType(ud->pathType);
	if (md == nullptr) return !ud->IsImmobileUnit();
	const float3 pos(x, y, z);
	MoveTypes::CheckCollisionQuery query(md, pos);
	return md->TestMoveSquare(query, pos, ZeroVector, true, true, false);
}

// game_placement Prop: position and the half sizes of a blocking prop's footprint, else none; a cluster's trees too
P::Prop PropOf(const CFeature& f) {
	const bool blocking = f.def != nullptr && Core::Move::PropSiteFootprint(f.def->customParams, f.def->collidable);
	P::Prop p = {f.id, f.pos.x, f.pos.z, blocking ? static_cast<float>(f.xsize * HALF_PER_SQUARE) : 0.0f,   // port 02-058: the instance's rotated size, as the blocking map uses
		blocking ? static_cast<float>(f.zsize * HALF_PER_SQUARE) : 0.0f};
	if (f.def != nullptr && DefParams::Is(*f.def, "prop_class", "knockable_cluster"))
		for (const ClusterStems::Child& c : ClusterStems::Of(f)) p.trees.push_back({c.pos.x, c.pos.z});
	return p;
}

bool OptField(lua_State* L, int index, const char* key) {
	if (!lua_istable(L, index)) return false;
	lua_getfield(L, index, key);
	const bool v = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return v;
}

uint8_t OptCoded(lua_State* L, int index) {
	if (!lua_istable(L, index)) return 0;
	lua_getfield(L, index, "coded");
	const uint8_t v = lua_isnumber(L, -1) ? static_cast<uint8_t>(lua_tointeger(L, -1)) : 0;
	lua_pop(L, 1);
	return v;
}

// GG.EcoUpgrade.tasks[occ]: eco_upgrade (Lua or native) keeps eco_upgrade_state 2 exactly while a task runs on a live
// unit (the queue does not: the upgrade order leaves it when the task starts)
bool Upgrading(const CUnit& u) {
	const auto it = u.modParams.find("eco_upgrade_state");
	if (it == u.modParams.end()) return false;
	const float* v = std::get_if<float>(&it->second.value);
	return v != nullptr && *v == 2.0f;   // DESIGN (eco_upgrade.lua): STATE_RUNNING
}

int Building(const CUnit& u) {
	const CBuilder* b = dynamic_cast<const CBuilder*>(&u);
	return (b != nullptr && b->curBuild != nullptr) ? b->curBuild->id : -1;
}

// The last passing unit has to clear the site with its whole footprint. Its centre can cross the edge several frames sooner.
bool InRect(const CUnit& u, const P::Rect& r) {
	return u.transporter == nullptr && P::Overlap(r, P::Around(u.pos.x, u.pos.z, P::FootprintHalf(u.xsize, u.zsize, 0)));
}

const char* DefName(int def) { return unitDefHandler->GetUnitDefByID(def)->name.c_str(); }

} // namespace

void WriteBlocking(CSolidObject& o, const Blocking& b) {
	if (!Check::MayWrite()) return;
	if (b.solid) o.SetCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	else o.ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	if (b.blocking) o.Block();   // after the SO bit, so it is reversible (as LuaSyncedCtrl)
	else o.UnBlock();
	o.UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, b.projectiles);
	o.UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, b.rays);
	o.crushable = b.crushable;
	o.blockEnemyPushing = b.enemyPush;
	o.blockHeightChanges = b.heights;
}

bool Give(CUnit* u, int id, const std::vector<float>& params, uint8_t options) {
	if (u == nullptr || !Check::MayWrite()) return false;
	::Command c(id, options);
	for (const float p : params) c.PushParam(p);
	// as Spring.GiveOrderToUnit gives it, so the Allow chains see the same call
	u->commandAI->GiveCommand(c, -1, true, true);   // KT1 lint: allow direct-write a pass has no SimContext; MayWrite is asked above
	return true;
}

// ---------------------------------------------------------------------- units on a site (P1, P3)
P::SiteUnit PlacementRule::Record(const CUnit& u) const {
	const DefRow* d = Def(u.unitDef->id);
	P::SiteUnit r;
	r.id = u.id;
	r.team = u.team;
	r.x = u.pos.x;
	r.z = u.pos.z;
	r.half = P::FootprintHalf(u.unitDef->xsize, u.unitDef->zsize, u.buildFacing);
	if (u.IsBlocking()) {
		r.offX = (static_cast<float>(u.mapPos.x) + 0.5f * static_cast<float>(u.xsize)) * SQUARE_SIZE - r.x;
		r.offZ = (static_cast<float>(u.mapPos.y) + 0.5f * static_cast<float>(u.zsize)) * SQUARE_SIZE - r.z;
	}
	const auto& q = u.commandAI->commandQue;
	const bool canFly = d != nullptr && d->canFly;
	r.airborne = canFly && u.pos.y - std::max(CGround::GetHeightReal(u.pos.x, u.pos.z), 0.0f) > config.airborne_height_elmos;
	r.idle = q.empty();
	r.moving = u.speed.w > Core::Rate::Speed30(config.moving_speed);
	r.attacking = !q.empty() && q.front().GetID() == CMD_ATTACK
		&& (u.lastFireWeapon <= 0 || P::AttackHolds(gs->frameNum - u.lastFireWeapon, static_cast<int>(P::ATTACK_REST_S * GAME_SPEED)));
	r.carried = u.transporter != nullptr;
	r.building = u.buildProgress < 1;
	return r;
}

// the placement rectangles of the build orders in a builder's queue (spots to keep clear)
std::vector<P::Rect> PlacementRule::QueuedSites(const CUnit* builder) const {
	std::vector<P::Rect> l;
	if (builder == nullptr) return l;
	Site s;
	for (const ::Command& c : builder->commandAI->commandQue) {
		if (BuildOrder(c, s)) l.push_back(PlaceRect(s.def, s.x, s.z, s.facing));
	}
	return l;
}

bool PlacementRule::Free(float x, float z, const P::SiteUnit& su, const std::vector<P::Rect>& avoid) const {
	const P::Rect r = P::Around(x, z, su.half);
	if (Outside(r)) return false;
	for (const P::Rect& q : avoid) {
		if (P::Overlap(r, q)) return false;
	}
	if (HasBlocking(r)) return false;
	const CUnit* u = unitHandler.GetUnit(su.id);
	if (u == nullptr) return false;
	const DefRow* d = Def(u->unitDef->id);
	if (su.airborne || (d != nullptr && d->canFly)) return true;
	return TestMoveOrder(u->unitDef, x, CGround::GetHeightReal(x, z), z);
}

std::vector<P::SiteUnit> PlacementRule::UnitsOn(const P::Rect& r) const {
	const float x1 = r.x1 - MARGIN, z1 = r.z1 - MARGIN, x2 = r.x2 + MARGIN, z2 = r.z2 + MARGIN;
	QuadFieldQuery query;
	quadField.GetUnitsExact(query, float3(x1, 0.0f, z1), float3(x2, 0.0f, z2));
	std::vector<P::SiteUnit> l;
	for (const CUnit* u : *query.units) {
		if (u->pos.x < x1 || u->pos.x > x2 || u->pos.z < z1 || u->pos.z > z2) continue;   // Spring.GetUnitsInRectangle
		if (u->isDead || Fakes::Is(u) || StructureOnSite(*u)) continue;   // DS-000182: a fake is not in the way
		l.push_back(Record(*u));
	}
	return l;
}

// the units c.units[move] each go to the nearest free spot round the site: an idle one by a move goal and no order, one with orders by an
// internal move ahead of them, for its front order would take a mere goal back at its next step. PARITY:faf-re CUnitMoveTask.cpp:524-560,
// CAiNavigatorLand.cpp:611-618: a move order is done when any move of its unit's navigator is, so it ends here. Every other order stays and
// goes on after the step (a patrol, an attack-move: CUnitPatrolTask.cpp:873-878; an attack)
void PlacementRule::MoveOut(const P::Rect& site, int def, const std::vector<P::Rect>& avoid, const std::vector<int>& move, Cleared& c) {
	const auto free = [&](float x, float z, const P::SiteUnit& su) { return Free(x, z, su, avoid); };
	P::PlanOptions o{config.cell_elmos, config.clear_rings, config.clear_gap_elmos, config.clear_max_tests};
	std::vector<int> none;
	P::Plan(site, c.units, move, o, free, c.plan, none);
	if (!none.empty()) {
		o.rings = std::max(o.rings, P::WIDE_RINGS);
		o.maxTests = std::max(o.maxTests, P::WIDE_MAX_TESTS);
		P::Plan(site, c.units, move, o, free, c.plan, none);
	}
	const bool check = Check::InCheck(NAME);
	for (const P::Planned& p : c.plan) {
		if (check) {
			Check::Native(NAME, "move_goal", p.id, 0, 0, p.x);
			Check::Native(NAME, "move_goal", p.id, 1, 0, p.z);
		}
		CUnit* u = unitHandler.GetUnit(p.id);
		if (u == nullptr || !Check::MayWrite()) continue;
		if (u->moveType == nullptr || u->isDead || u->beingBuilt) {   // B1 soak crash f=15481 (L19293/L19306/L19318): guard a unit that cannot take a move goal
			LOG("[PLACE] skipped unit %d (%s): moveType %p dead %d beingBuilt %d", p.id, u->unitDef->name.c_str(), (void*)u->moveType, (int)u->isDead, (int)u->beingBuilt);
			continue;
		}
		const float y = CGround::GetHeightReal(p.x, p.z);
		if (std::any_of(c.units.begin(), c.units.end(), [&](const P::SiteUnit& r) { return r.id == p.id && P::KeepsOrders(r); })) {
			const auto& q = u->commandAI->commandQue;
			const bool move = !q.empty() && q.front().GetID() == CMD_MOVE;
			const float tag = q.empty() ? 0.0f : static_cast<float>(q.front().GetTag());
			// shift: no new queue, so the rules keep what they hold for the orders behind it
			Give(u, CMD_INSERT, {0.0f, static_cast<float>(CMD_MOVE), static_cast<float>(INTERNAL_ORDER | SHIFT_KEY), p.x, y, p.z}, ALT_KEY);
			if (move && !q.empty() && static_cast<float>(q.front().GetTag()) != tag) Give(u, CMD_REMOVE, {tag}, 0);   // after the insert: the order behind it does not run in between
		} else {
			// as Spring.SetUnitMoveGoal(u, x, y, z, radius)
			u->moveType->StartMoving(float3(p.x, y, p.z), config.clear_goal_radius_elmos, u->moveType->GetMaxSpeed());   // KT1 lint: allow direct-write a pass has no SimContext; MayWrite is asked above
		}
		LOG("[PLACE] moved unit %d (%s) off the %s site to %.0f, %.0f", p.id, u->unitDef->name.c_str(), DefName(def), p.x, p.z);
		ListRecord rec;
		rec.kind = 'm'; rec.unit = p.id; rec.def = def; rec.x = p.x; rec.z = p.z;
		Note(std::move(rec));
	}
	if (Check::MayWrite()) {
		for (const int id : none) LOG("[PLACE] no free spot for unit %d within %d rings of the %s site", id, o.rings, DefName(def));
	}
}

// RR-13: the pad is the footprint of the unit to come and the square SupComFactoryPad::Blocked reads; the spots lie round the
// factory's skirt, so a unit that has gone there does not hold the pad
void PlacementRule::StepAside(const CUnit& factory, int def, float x, float z) {
	const float sx = std::floor(x / SQUARE_SIZE) * SQUARE_SIZE, sz = std::floor(z / SQUARE_SIZE) * SQUARE_SIZE;
	const P::Rect pad = P::Union(Rect(def, x, z, factory.buildFacing), {sx, sz, sx + SQUARE_SIZE, sz + SQUARE_SIZE});
	Cleared c;
	c.units = UnitsOn(pad);
	std::erase_if(c.units, [&](const P::SiteUnit& u) { return u.id == factory.id; });
	std::vector<int> move;
	P::StepAsideUnits(pad, factory.team, c.units, move);
	if (!move.empty()) MoveOut(P::Union(pad, UnitPlaceRect(factory)), def, {}, move, c);
}

bool PlacementRule::PadHeld(const CUnit& factory, int def, float x, float z) const {
	const P::Rect pad = Rect(def, x, z, factory.buildFacing);
	for (const P::SiteUnit& r : UnitsOn(pad)) {
		const CUnit* u = r.id != factory.id ? unitHandler.GetUnit(r.id) : nullptr;
		if (u == nullptr || u->immobile) continue;
		const auto* ground = dynamic_cast<const CSupComGroundMoveType*>(u->moveType);
		const float box = ground != nullptr ? std::max(ground->GetFootprintX(), ground->GetFootprintZ()) * 0.5f : 0.0f;
		if (P::IdleHolds(pad, r, box > 0.0f ? box : std::min(r.half.x, r.half.z), !r.idle || u->UsingScriptMoveType())) return true;
	}
	return false;
}

// the placing army's idle units at rest go just outside with a move goal and no order (BLD-001 R5, P1), and so do the builder itself and,
// with askBusy, those at rest with orders
Cleared PlacementRule::ClearUnits(int team, int def, float bx, float bz, int facing, const CUnit* builder, bool askBusy) {
	Cleared out;
	const P::Rect site = PlaceRect(def, bx, bz, facing);
	out.units = UnitsOn(site);
	// BLD-005 v3 R7: a builder standing on its own site steps off before work starts, as an idle unit of the army is moved
	P::MarkBuilder(out.units, builder != nullptr ? builder->id : -1, builder != nullptr && FrontIs(*builder, def, bx, bz, facing));
	P::SortBlockers(site, team, out.units, out.b);
	std::vector<int> ask = out.b.move;
	if (askBusy) ask.insert(ask.end(), out.b.busy.begin(), out.b.busy.end());
	if (!ask.empty()) MoveOut(site, def, QueuedSites(builder), ask, out);
	return out;
}

// ---------------------------------------------------------------------- props (BLD-001 v13 R3, R4; MAP-001 R5; P2)
// something in it the army can take
bool PlacementRule::Reclaimable(const CFeature& f) const {
	if (!f.def->reclaimable) return false;
	return f.resources.metal > 0 || (f.resources.energy > 0 && placementState.paysFeatureEnergy);   // port 02-058: what this wreck holds now
}

// PARITY:09-013 leave one exact matching wreck for the new frame's starting health.
// All other props still clear normally. Do not spend it before the site is allowed.
int PlacementRule::KeptWreck(int def, const P::Rect& site, int builder) const {
	return EcoFrameApi::Active() ? Wrecks::RebuildFeature(builder, def, (site.x1 + site.x2) * 0.5f, (site.z1 + site.z2) * 0.5f) : -1;
}

// the next prop to reclaim before the start: of those that obstruct the footprint itself the nearest to the builder (BP1b);
// nullptr: none. One with nothing to take, or still there after RECLAIM_TRIES orders, is left to ClearProps
CFeature* PlacementRule::NextProp(int def, const P::Rect& site, int builder, int keep) {
	CUnit* b = unitHandler.GetUnit(builder);
	QuadFieldQuery q;
	quadField.GetFeaturesExact(q, float3(site.x1 - MARGIN, 0.0f, site.z1 - MARGIN), float3(site.x2 + MARGIN, 0.0f, site.z2 + MARGIN));
	std::vector<P::Prop> fs;
	for (const CFeature* f : *q.features) if (!f->deleteMe) fs.push_back(PropOf(*f));
	std::vector<int> ids;
	P::PropsToClear(site, fs, ids);
	if (b != nullptr) P::NearestFirst(ids, fs, b->pos.x, b->pos.z);
	for (const int id : ids) {
		if (id == keep) continue;
		CFeature* f = featureHandler.GetFeature(id);
		if (f == nullptr || b == nullptr || !b->unitDef->canReclaim || !f->isReclaimable || !Reclaimable(*f)) continue;
		if (!P::ObstructsBuilding(f->def->customParams)) continue;   // cleared at the start, no yield
		const std::string key = "reclaim:" + std::to_string(id) + ":";
		const auto it = placementState.waiting.find(builder);
		const int tries = (it != placementState.waiting.end() && it->second.compare(0, key.size(), key) == 0)
			? std::atoi(it->second.c_str() + key.size()) : 0;
		if (tries >= RECLAIM_TRIES) continue;
		if (!Check::MayWrite()) return f;
		placementState.waiting[builder] = key + std::to_string(tries + 1);
		LOG("[PLACE] builder %d reclaims %s under the %s site", builder, f->def->name.c_str(), DefName(def));
		ListRecord rec;
		rec.kind = 'c'; rec.unit = id; rec.def = def; rec.builder = builder; rec.text = f->def->name;
		Note(std::move(rec));
		return f;
	}
	return nullptr;
}

// true: not clear yet, the builder has the order
bool PlacementRule::ReclaimProps(int def, const P::Rect& site, int builder, int keep) {
	const CFeature* f = NextProp(def, site, builder, keep);
	if (f == nullptr) return false;
	CUnit* u = unitHandler.GetUnit(builder);
	const float prop = static_cast<float>(f->id + unitHandler.MaxUnits());
	CCommandQueue* q = u != nullptr ? &u->commandAI->commandQue : nullptr;
	const uint32_t build = (q != nullptr && !q->empty() && q->front().GetID() < 0) ? q->front().GetTag() : 0;
	const bool given = Give(u, CMD_INSERT, {0.0f, static_cast<float>(CMD_RECLAIM), 0.0f, prop}, ALT_KEY);   // Give asks MayWrite
	// the reclaim goes with the building's order (Core/Orders/WorkLink.h)
	if (given && build != 0 && q->size() > 1 && (*q)[1].GetTag() == build && q->front().GetID() == CMD_RECLAIM &&
			q->front().GetNumParams() == 1 && q->front().GetParam(0) == prop)
		q->front().SetKT1Works(build);   // KT1 lint: allow direct-write the order Give has just put there
	return true;
}

// a building's start on land removes the plants and other loose props round it, unpaid (P::GoesAtStart)
void PlacementRule::ClearPlants(const CUnit& building, int builder) {
	const CUnit* b = unitHandler.GetUnit(builder);
	if (b == nullptr || defs[b->unitDef->id].upgradeTo == building.unitDef->id) return;        // an upgrade clears nothing
	if (building.model == nullptr || CGround::GetHeightReal(building.pos.x, building.pos.z) < 0.0f) return;
	const float3 size = building.model->maxs - building.model->mins;
	const float radius = std::max({size.x, size.y, size.z});
	if (radius <= 0.0f) return;
	const float3 reach(radius, 0.0f, radius);
	QuadFieldQuery q;
	quadField.GetFeaturesExact(q, building.pos - reach, building.pos + reach);
	std::vector<int> ids;
	for (const CFeature* f : *q.features) {
		if (f->deleteMe) continue;
		const auto& params = f->def->customParams;
		const auto fixed = params.find("fixed_prop");
		if (P::GoesAtStart(P::ObstructsBuilding(params), fixed != params.end() && fixed->second == "1",
			f->pos.x - building.pos.x, f->pos.z - building.pos.z, radius)) ids.push_back(f->id);
	}
	std::sort(ids.begin(), ids.end());
	const bool check = Check::InCheck(NAME);
	for (const int id : ids) {
		if (check) Check::Native(NAME, "cleared_props", id, 0, 0, 1.0f);
		if (!Check::MayWrite()) continue;
		CFeature* f = featureHandler.GetFeature(id);
		ListRecord rec;
		rec.kind = 'c'; rec.unit = id; rec.def = building.unitDef->id; rec.builder = builder; rec.text = f->def->name;
		Note(std::move(rec));
		featureHandler.DeleteFeature(f);   // KT1 lint: allow direct-write MayWrite is asked
	}
	if (!ids.empty() && Check::MayWrite())
		LOG("[PLACE] %d loose prop(s) gone at the start of %s (no yield)", static_cast<int>(ids.size()), building.unitDef->name.c_str());
}

int PlacementRule::ClearProps(int def, const P::Rect& site, int builder, int onlyFeature, int keep) {
	const float x1 = site.x1 - MARGIN, z1 = site.z1 - MARGIN, x2 = site.x2 + MARGIN, z2 = site.z2 + MARGIN;
	QuadFieldQuery q;
	quadField.GetFeaturesExact(q, float3(x1, 0.0f, z1), float3(x2, 0.0f, z2));
	std::vector<P::Prop> fs;
	for (const CFeature* f : *q.features) {
		if (f->deleteMe) continue;
		if (f->pos.x < x1 || f->pos.x > x2 || f->pos.z < z1 || f->pos.z > z2) continue;   // Spring.GetFeaturesInRectangle
		fs.push_back(PropOf(*f));
	}
	std::vector<int> ids;
	P::PropsToClear(site, fs, ids, onlyFeature);
	if (keep >= 0) std::erase(ids, keep);
	const bool check = Check::InCheck(NAME);
	for (const int id : ids) {
		if (check) Check::Native(NAME, "cleared_props", id, 0, 0, 1.0f);
		CFeature* f = featureHandler.GetFeature(id);
		if (f != nullptr && Check::MayWrite()) {
			ListRecord rec;
			rec.kind = 'c'; rec.unit = id; rec.def = def; rec.builder = builder; rec.text = f->def->name;
			Note(std::move(rec));
		}
		if (f != nullptr && Check::MayWrite()) featureHandler.DeleteFeature(f);   // KT1 lint: allow direct-write MayWrite is asked
	}
	if (!ids.empty() && Check::MayWrite())
		LOG("[PLACE] cleared %d prop(s) under the %s site (no yield), builder %d", static_cast<int>(ids.size()), DefName(def), builder);
	return static_cast<int>(ids.size());
}

bool PlacementRule::SiteClearing(const CUnit& builder, const CFeature& f) const {
	const auto& q = builder.commandAI->commandQue;
	P::QueueHead h;
	auto it = q.begin();
	h.hasFront = it != q.end();
	if (h.hasFront) {
		h.frontId = it->GetID();
		h.frontParams = static_cast<int>(it->GetNumParams());
		h.frontParam0 = h.frontParams > 0 ? it->GetParam(0) : 0.0f;
		++it;
	}
	h.hasNext = h.hasFront && it != q.end();
	P::Rect r;
	const P::Rect* next = nullptr;
	if (h.hasNext) {
		h.nextId = it->GetID();
		Site s;
		if (BuildOrder(*it, s)) {
			r = Rect(s.def, s.x, s.z, s.facing);   // BP1b: the footprint, as ReclaimProps
			next = &r;
		}
	}
	const auto o = placementState.ordered.find(builder.id);
	const bool byHand = o != placementState.ordered.end() && o->second.count(f.id) > 0;
	return P::SiteClearing(h, PropOf(f), static_cast<int>(unitHandler.MaxUnits()), byHand, CMD_RECLAIM, next);
}

// ---------------------------------------------------------------------- step 3: the Allow call-ins
// AllowFeatureBuildStep(builderID, builderTeam, featureID, featureDefID, part): the builder AI's reclaim of a prop in front
// of a build order runs as a reclaim (BLD-001 v13 R3, R4); a prop with nothing to take goes at once
bool PlacementRule::AllowFeatureBuildStep(lua_State* L, int first) {
	const int builder = luaL_checkint(L, first);
	const int feature = luaL_checkint(L, first + ARG_TEAM);
	const CUnit* b = unitHandler.GetUnit(builder);
	const CFeature* f = featureHandler.GetFeature(feature);
	bool allow = true;
	if (luaL_checkfloat(L, first + ARG_PARAMS) < 0 && b != nullptr && f != nullptr && !Reclaimable(*f) && SiteClearing(*b, *f)) {
		Site s;
		// BLD-001 R3/R4: only this target is empty. Other props here still need their own reclaim orders.
		if (BuildOrder(*std::next(b->commandAI->commandQue.begin()), s)) ClearProps(s.def, Rect(s.def, s.x, s.z, s.facing), builder, feature);
		allow = false;   // no reclaim step: nothing is paid
	}
	if (Check::InCheck(NAME)) Check::Native(NAME, "AllowFeatureBuildStep", builder, feature, 0, allow ? 1.0f : 0.0f);
	return allow;
}

// AllowCommand(unitID, unitDefID, teamID, cmdID, cmdParams, cmdOptions, ...)
bool PlacementRule::AllowCommand(lua_State* L, int first) {
	const int unit = luaL_checkint(L, first);
	const int cmd = luaL_checkint(L, first + ARG_CMD);
	std::vector<float> params;
	if (lua_istable(L, first + ARG_PARAMS)) {
		for (int i = 1;; ++i) {
			lua_rawgeti(L, first + ARG_PARAMS, i);
			if (!lua_isnumber(L, -1)) {
				lua_pop(L, 1);
				break;
			}
			params.push_back(lua_tofloat(L, -1));
			lua_pop(L, 1);
		}
	}
	const bool allow = Command(unit, luaL_checkint(L, first + ARG_TEAM), cmd, params, OptField(L, first + ARG_OPTS, "shift"),
		OptCoded(L, first + ARG_OPTS));
	if (Check::InCheck(NAME)) Check::Native(NAME, "AllowCommand", unit, cmd, 0, allow ? 1.0f : 0.0f);
	return allow;
}

bool PlacementRule::Command(int unit, int team, int cmd, const std::vector<float>& params, bool shift, uint8_t coded) {
	if ((cmd < 0 || IsQueuedCmd(cmd)) && !shift) {   // a new queue
		placementState.ordered.erase(unit);
		placementState.waiting.erase(unit);   // retries and foreign-unit timeouts belong to the cancelled order
	}
	const float maxUnits = static_cast<float>(unitHandler.MaxUnits());
	if (cmd == CMD_RECLAIM && params.size() == 1 && params[0] >= maxUnits) {
		placementState.ordered[unit].insert(static_cast<int>(params[0] - maxUnits));
		return true;
	}
	const int def = -cmd;
	CUnit* u = unitHandler.GetUnit(unit);
	if (cmd >= 0 || !IsStructure(def) || params.size() < BUILD_PARAMS || u == nullptr) return true;
	const int facing = params.size() > PARAM_FACING ? static_cast<int>(params[PARAM_FACING]) : 0;
	float bx = 0, bz = 0;
	Snap(def, params[PARAM_X], params[PARAM_Z], facing, bx, bz);
	// BLD-003, ECO-011 R1, R3: the same line's upgrade over its own finished structure upgrades it in place, one at a time
	const CUnit* occ = StructureIn(Rect(def, bx, bz, facing), -1, team, def);   // on its own block
	if (occ != nullptr && occ->team == team && defs[occ->unitDef->id].upgradeTo == def && occ->buildProgress >= 1 && !Upgrading(*occ)) {
		Give(unitHandler.GetUnit(occ->id), CMD_UPGRADE, {}, 0);
		Give(u, CMD_GUARD, {static_cast<float>(occ->id)}, shift ? SHIFT_KEY : 0);
		if (Check::MayWrite()) LOG("[PLACE] %s over %s: upgraded in place", DefName(def), occ->unitDef->name.c_str());
		return false;
	}
	const P::Reason why = Check(team, def, params[PARAM_X], params[PARAM_Z], facing, u, true);
	if (why != P::Reason::NONE) {
		Refuse(team, unit, def, why, params[PARAM_X], params[PARAM_Z]);
		return false;
	}
	// BLD-001 v12 R10: where the engine would build elsewhere, the order is given again at the site's own centre
	const BuildInfo info(unitDefHandler->GetUnitDefByID(def), float3(params[PARAM_X], params[PARAM_Y], params[PARAM_Z]), facing);
	const float3 e = CGameHelper::Pos2BuildPos(info, true);
	if (std::fabs(e.x - bx) > SNAP_EPS || std::fabs(e.z - bz) > SNAP_EPS) {
		Give(u, cmd, {bx, CGround::GetHeightReal(bx, bz), bz, static_cast<float>(facing)}, coded);
		return false;
	}
	placementState.clearNext.push_back({unit, team, def, bx, bz, facing});   // P1
	placementState.watched.emplace(unit, std::nullopt);  // start-time watch (BLD-004 R3, R5); kept when present
	return true;
}

// AllowUnitCreation(unitDefID, builderID, builderTeam, x, y, z, facing)
bool PlacementRule::AllowUnitCreation(lua_State* L, int first, bool& drop) {
	const int def = luaL_checkint(L, first);
	const int builder = luaL_optint(L, first + 1, -1);
	drop = false;
	bool allow = true;
	if (builder >= 0 && IsStructure(def) && lua_isnumber(L, first + ARG_CMD)) {
		allow = Creation(def, builder, luaL_checkint(L, first + ARG_TEAM), lua_tofloat(L, first + ARG_CMD), luaL_checkfloat(L, first + ARG_OPTS),
			luaL_optint(L, first + ARG_FACING, 0), drop);
	}
	if (Check::InCheck(NAME)) Check::Native(NAME, "AllowUnitCreation", def, std::max(builder, 0), 0, allow ? 1.0f : 0.0f);
	return allow;
}

// construction start (BLD-004 R3): a site blocked by a structure is dropped; props go; units wait or move (P1, P3)
bool PlacementRule::Creation(int def, int builder, int team, float x, float z, int facing, bool& drop) {
	float bx = 0, bz = 0;
	Snap(def, x, z, facing, bx, bz);
	const CUnit* assist = nullptr;
	if (const CUnit* occ = Occupant(def, bx, bz, facing, -1, team, &assist); occ != nullptr) {   // BLD-004 R3, R4, R5
		RefuseStart(team, builder, def, x, z, occ->id);
		drop = true;
		return false;
	}
	// CBuilder::StartBuild attaches to the unfinished frame. Do not clear props or move units for a second footprint.
	if (assist != nullptr) return true;
	// BLD-001 R7, as the start-time gate: the kind still needs its own deposit (a map without any: never)
	const P::Kind& kind = defs[def].kind;
	if (kind.deposit != P::DepositKind::NONE) {
		const P::Half h = P::FootprintHalf(kind.xsize, kind.zsize, facing);
		const bool on = kind.deposit == P::DepositKind::HYDROCARBON
			? OnHydroSite(kind, x, z, facing) : OnPoint(x, z, h.x, h.z, kind.fine);
		if (!on) {
			Refuse(team, builder, def, P::Reason::NO_DEPOSIT, x, z);
			drop = true;
			return false;
		}
	}
	const P::Rect block = Rect(def, bx, bz, facing);
	const int keep = KeptWreck(def, block, builder);
	if (ReclaimProps(def, block, builder, keep)) return false;   // BLD-001 v13 R3, R4; BP1b: only what obstructs the footprint
	const std::string key = std::to_string(def) + ":" + std::to_string(static_cast<int>(bx)) + ":" + std::to_string(static_cast<int>(bz)) + "@";
	const auto wait = placementState.waiting.find(builder);
	const char* taken = wait != placementState.waiting.end() && wait->second.starts_with(key) ? wait->second.c_str() + key.size() : nullptr;
	const int since = taken != nullptr ? std::atoi(taken) : gs->frameNum;
	const char* asked = taken != nullptr ? std::strchr(taken, '@') : nullptr;
	int ask = asked != nullptr ? std::atoi(asked + 1) : 0;
	const bool askNow = P::AskNow(gs->frameNum, static_cast<int>(P::STEP_ASIDE_S * GAME_SPEED), ask);
	const Cleared c = ClearUnits(team, def, bx, bz, facing, unitHandler.GetUnit(builder), askNow);
	if (c.b.ground > 0) {
		// "key@since@ask": the frame the site was first found taken, and the one of the next ask of the units with orders
		if (!Check::MayWrite()) return false;
		if (taken == nullptr) {
			LOG("[PLACE] %s site waits for %d unit(s) of other armies, %d own", DefName(def), static_cast<int>(c.b.others.size()), c.b.own);
		} else if (P::GivesUp(gs->frameNum, since, static_cast<int>(P::GIVEUP_S * GAME_SPEED))) {
			LOG("[PLACE] %s site given up: a unit stayed on it", DefName(def));
			placementState.waiting.erase(builder);
			drop = true;
			return false;
		}
		placementState.waiting[builder] = key + std::to_string(since) + "@" + std::to_string(ask);
		return false;
	}
	if (ClearProps(def, block, builder, -1, keep) > 0) return false;   // what is left on the footprint goes only now that the building may start
	placementState.waiting.erase(builder);
	return true;
}

// ---------------------------------------------------------------------- events
void PlacementRule::UnitCreated(int unit, int def, int builder) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (builder >= 0 && IsStructure(def)) {
		placementState.createdBy[unit] = builder;
		if (u != nullptr) ClearPlants(*u, builder);
	}
}

void PlacementRule::UnitDestroyed(int unit) {
	placementState.UnitGone(unit);
}

void PlacementRule::FeatureDestroyed(int feature) {
	for (auto& [b, l] : placementState.ordered) l.erase(feature);
}

// ---------------------------------------------------------------------- step 4: per frame
std::optional<Site> PlacementRule::Front(const CUnit& u) const {
	const auto& q = u.commandAI->commandQue;
	Site s;
	if (q.empty() || !BuildOrder(q.front(), s)) return std::nullopt;
	return s;
}

// whether that site is the order the builder is on
bool PlacementRule::FrontIs(const CUnit& u, int def, float x, float z, int facing) const {
	const std::optional<Site> s = Front(u);
	return s && s->facing == facing && P::SameBuildSite(def, Rect(def, x, z, facing), s->def, Rect(s->def, s->x, s->z, s->facing));
}

// whether the builder still has the order (another gadget or the engine may have turned it down after this one)
bool PlacementRule::StillOrdered(const ClearSite& s) const {
	const CUnit* u = unitHandler.GetUnit(s.builder);
	if (u == nullptr || u->isDead || u->team != s.team) return false;
	Site o;
	for (const ::Command& c : u->commandAI->commandQue) {
		if (c.GetID() == -s.def && BuildOrder(c, o) && o.facing == s.facing &&
			P::SameBuildSite(s.def, Rect(s.def, s.x, s.z, s.facing), o.def, Rect(o.def, o.x, o.z, o.facing))) return true;
	}
	return false;
}

const CUnit* PlacementRule::Blocker(const CUnit& builder, const Site& s, const CUnit** assist) const {
	const CUnit* occ = Occupant(s.def, s.x, s.z, s.facing, -1, builder.team, assist);
	if (occ != nullptr) {
		const auto it = placementState.createdBy.find(occ->id);
		if (it != placementState.createdBy.end() && it->second == builder.id) return nullptr;   // its own finished work
	}
	return occ;
}

// BLD-004 F: a builder approaching the offset centre can spend the entire build trying to reach it.
// Replace only its current build by a repair of the actual frame. Inserting by tag also rejects a stale order.
bool PlacementRule::RedirectAssist(CUnit& builder, const Site& s, const CUnit& target, int building) {
	if (!P::RedirectQueuedBuild(s.def, Rect(s.def, s.x, s.z, s.facing), PlaceRect(s.def, s.x, s.z, s.facing),
		target.unitDef->id, UnitRect(target), UnitPlaceRect(target), building)) return false;
	const CBuilder* b = dynamic_cast<const CBuilder*>(&builder);
	if (b == nullptr || !builder.unitDef->canRepair || !b->CanAssistUnit(&target)) return false;
	const float tag = static_cast<float>(s.tag);
	if (!Give(&builder, CMD_INSERT, {tag, static_cast<float>(CMD_REPAIR), 0.0f, static_cast<float>(target.id)}, 0)) return false;
	// AllowedCommand can reject the insert. Keep the original build in that case.
	const auto& q = builder.commandAI->commandQue;
	if (q.size() < 2 || q.at(1).GetTag() != s.tag || q.front().GetID() != CMD_REPAIR ||
		q.front().GetNumParams() != 1 || static_cast<int>(q.front().GetParam(0)) != target.id) return false;
	// CMD_REMOVE is immediate. SHIFT keeps CBuilderCAI from stopping the just-started assistance.
	Give(&builder, CMD_REMOVE, {tag}, SHIFT_KEY);
	return true;
}

// start-time check of sites a structure took after the order (BLD-004 R3, R5)
void PlacementRule::WatchFrame() {
	std::vector<int> keys;
	for (const auto& [id, s] : placementState.watched) keys.push_back(id);   // in id order
	for (const int id : keys) {
		const auto at = placementState.watched.find(id);
		if (at == placementState.watched.end()) continue;
		const std::optional<Site> prev = at->second;
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->isDead) {
			placementState.watched.erase(at);
			continue;
		}
		std::optional<Site> s = Front(*u);
		if (prev && (!s || s->tag != prev->tag)) {   // the order left the queue
			const CUnit* occ = !prev->refused ? Blocker(*u, *prev) : nullptr;
			// Occupant already excluded a shared frame. An overlap must never
			// insert a repair order, especially after cancellation.
			if (occ != nullptr && occ->id != prev->building) {
				placementState.lastOccupant = occ->id;
				Refuse(u->team, id, prev->def, P::Reason::OVERLAPS, prev->x, prev->z);
			}
		}
		if (s) {
			const P::Rect r = PlaceRect(s->def, s->x, s->z, s->facing);
			const float width = std::max(r.x2 - r.x1, r.z2 - r.z1);
			const float reach = defs[u->unitDef->id].buildDistance + width * ROUND;   // half the longer side
			const float dx = u->pos.x - s->x, dz = u->pos.z - s->z;
			const float distanceSq = dx * dx + dz * dz;
			// The real frame may be one footprint closer than the queued centre.
			const CUnit* assist = nullptr;
			const CUnit* occ = distanceSq <= (reach + width) * (reach + width) ? Blocker(*u, *s, &assist) : nullptr;
			const int building = Building(*u);
			if (occ == nullptr && assist != nullptr && RedirectAssist(*u, *s, *assist, building)) {
				at->second = std::nullopt;   // the old build was replaced, not refused
				continue;
			}
			if (distanceSq > reach * reach) occ = nullptr;
			const bool sameOrder = prev && prev->tag == s->tag;
			if (occ != nullptr && (occ->id == building || (sameOrder && occ->id == prev->building))) occ = nullptr;   // BLD-004-F2
			if (occ != nullptr) {
				placementState.lastOccupant = occ->id;
				Refuse(u->team, id, s->def, P::Reason::OVERLAPS, s->x, s->z);
				s->refused = true;
				Give(u, CMD_REMOVE, {static_cast<float>(s->tag)}, 0);
			}
			s->building = building >= 0 ? building : (sameOrder ? prev->building : -1);
			at->second = s;
		} else if (u->commandAI->commandQue.empty()) {
			placementState.watched.erase(at);
		} else {
			at->second = std::nullopt;
		}
	}
}

// a save of 1235 or older: a structure started while own units passed blocks once the last of them has left its site
void PlacementRule::LetThroughFrame() {
	for (auto it = placementState.letThrough.begin(); it != placementState.letThrough.end();) {   // in id order
		bool inside = false;
		for (const int m : it->second.units) {
			const CUnit* u = unitHandler.GetUnit(m);
			if (u != nullptr && InRect(*u, it->second.site)) {
				inside = true;
				break;
			}
		}
		if (inside) {
			++it;
			continue;
		}
		if (CUnit* s = unitHandler.GetUnit(it->first); s != nullptr) WriteBlocking(*s, it->second.state);
		it = placementState.letThrough.erase(it);
	}
}

void PlacementRule::Frame(int frame) {
	placementState.passStart.reset();
	if (frame % watchEvery == 0 && !placementState.watched.empty()) WatchFrame();
	if (!placementState.letThrough.empty()) LetThroughFrame();
	for (const auto& [id, state] : placementState.passing) {
		if (CUnit* u = unitHandler.GetUnit(id); u != nullptr) WriteBlocking(*u, state);
	}
	placementState.passing.clear();
	if (placementState.clearNext.empty()) return;
	const std::vector<ClearSite> list = std::move(placementState.clearNext);
	placementState.clearNext.clear();
	for (const ClearSite& s : list) {
		if (StillOrdered(s)) ClearUnits(s.team, s.def, s.x, s.z, s.facing, unitHandler.GetUnit(s.builder), false);
	}
}

} // namespace KT1::PlacementImpl
