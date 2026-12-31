/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rules: Doors.h. KT1 lint: allow direct-write the writes are its users', who have no check mode
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Rules/Common/Doors.h"

#include <algorithm>
#include <typeinfo>

#include "Game/KT1/Core/Formations/GiveParams.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/UnitCap/UnitCapApi.h"
#include "Lua/LuaHandleSynced.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitLoader.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1::Doors {

namespace {
int DescAt(const CUnit& u, int32_t cmd) {
	const auto& all = u.commandAI->GetPossibleCommands();
	for (size_t i = 0; i < all.size(); ++i)
		if (all[i]->id == cmd) return static_cast<int>(i);
	return NO_UNIT;
}
} // namespace

void Refuse(CUnit& u, const char* reason) {
	Param(u, "cmb_refused", std::string(reason));
	Param(u, "cmb_refused_frame", static_cast<float>(gs->GetLuaSimFrame()));
}
bool HasDesc(const CUnit& u, int32_t cmd) { return DescAt(u, cmd) != NO_UNIT; }
void InsertDesc(CUnit& u, SCommandDescription d) { u.commandAI->InsertCommandDescription(static_cast<unsigned>(NO_UNIT), std::move(d)); }
void EditDescParams(CUnit& u, int32_t cmd, const std::vector<std::string>& params) {
	const int i = DescAt(u, cmd);
	if (i == NO_UNIT) return;
	SCommandDescription d = *u.commandAI->GetPossibleCommands()[i];
	d.params = params;
	u.commandAI->UpdateCommandDescription(i, std::move(d));
}
void EditDescDisabled(CUnit& u, int32_t cmd, bool disabled) {
	const int i = DescAt(u, cmd);
	if (i == NO_UNIT) return;
	if (u.commandAI->GetPossibleCommands()[i]->disabled == disabled) return;   // unchanged: no update
	SCommandDescription d = *u.commandAI->GetPossibleCommands()[i];
	d.disabled = disabled;
	u.commandAI->UpdateCommandDescription(i, std::move(d));
}

SimContext Now() {
	static const Core::SimHost::EventBatch& NONE = *new Core::SimHost::EventBatch();   // never destroyed (mimalloc at exit)
	return {gs->GetLuaSimFrame(), Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), NONE, false};
}

CUnit* Unit(int32_t id) { return id < 0 ? nullptr : unitHandler.GetUnit(static_cast<unsigned>(id)); }
CUnit* Living(int32_t id) {
	CUnit* u = Unit(id);
	return u != nullptr && !u->isDead ? u : nullptr;
}

std::vector<int32_t> AllUnits() {
	std::vector<int32_t> out;
	for (const CUnit* u : unitHandler.GetActiveUnits()) if (!Fakes::Is(u)) out.push_back(u->id);
	return out;
}
std::vector<int32_t> TeamUnits(int32_t team) {
	std::vector<int32_t> out;
	for (const CUnit* u : unitHandler.GetUnitsByTeam(team)) if (!Fakes::Is(u)) out.push_back(u->id);
	return out;
}
std::vector<int32_t> InSphere(float x, float y, float z, float radius) {
	std::vector<int32_t> out;
	QuadFieldQuery q;
	quadField.GetUnitsExactMid(q, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	for (const CUnit* u : *q.units)
		if (u->midPos.SqDistance(float3(x, y, z)) <= radius * radius && !Fakes::Is(u)) out.push_back(u->id);
	return out;
}
std::vector<int32_t> InCylinder(float x, float z, float radius, int32_t team) {
	std::vector<int32_t> out;
	QuadFieldQuery q;
	quadField.GetUnitsExact(q, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	for (const CUnit* u : *q.units)
		if ((team == NO_UNIT || u->team == team) && u->pos.SqDistance2D(float3(x, 0.0f, z)) <= radius * radius && !Fakes::Is(u)) out.push_back(u->id);
	return out;
}
Reached InBlast(float x, float y, float z, float radius) {
	const float3 at(x, y, z);
	std::vector<CUnit*> units;
	std::vector<CFeature*> features;
	quadField.GetUnitsAndFeaturesColVol(at, radius + 1, units, features);   // DESIGN: 1 elmo more; the test below decides the edge
	Reached out;
	for (const CUnit* u : units)
		if (!Fakes::Is(u) && u->collisionVolume.GetPointSurfaceDistance(u, nullptr, at) <= radius) out.units.push_back(u->id);
	for (const CFeature* t : features)
		if (t->collisionVolume.GetPointSurfaceDistance(t, nullptr, at) <= radius) out.features.push_back(t->id);
	std::sort(out.units.begin(), out.units.end());
	std::sort(out.features.begin(), out.features.end());
	return out;
}

void DamageFeatures(const float (&pos)[3], float radius, float damage, int32_t weapon, bool byPosition, bool singles, int32_t shelter) {
	if (!(damage > 0) || !(radius > 0)) return;
	const float3 at(pos[0], pos[1], pos[2]);
	std::vector<CUnit*> units;
	std::vector<CFeature*> features;
	quadField.GetBlastTargets(at, radius, units, features);
	std::vector<int32_t> ids;
	for (const CFeature* t : features) {
		if (!singles) {
			const auto it = t->def->customParams.find("prop_class");
			if (it != t->def->customParams.end() && it->second == "knockable_single") continue;
		}
		const CollisionVolume* vol = t->GetCollisionVolume(nullptr);
		const bool hit = byPosition ? t->pos.SqDistance(at) <= radius * radius
			: vol->GetPointSurfaceDistance(t, nullptr, at) <= radius || vol->InBlastCube(t, nullptr, at, radius);
		if (hit) ids.push_back(t->id);
	}
	std::sort(ids.begin(), ids.end());   // DESIGN: ascending ids, a synced order
	for (const int32_t id : ids) {
		CFeature* t = featureHandler.GetFeature(id);
		if (t == nullptr) continue;   // an earlier one's end may have removed it
		const float p[3] = {t->pos.x, t->pos.y, t->pos.z};
		const float left = shelter == NO_UNIT ? damage : ShieldsApi::ShelterAt(shelter, p, damage);
		if (left > 0) t->DoDamage(DamageArray(left), ZeroVector, nullptr, weapon, NO_UNIT);   // KT1 lint: allow direct-write the users have no check mode
	}
}

const CCommandQueue& Queue(const CUnit& u) {
	// the exact type (CFactoryCAI is final): a dynamic_cast that fails walks the whole hierarchy, and most units are no factories
	const CCommandAI* ai = u.commandAI;
	return typeid(*ai) == typeid(CFactoryCAI) ? static_cast<const CFactoryCAI*>(ai)->newUnitCommands : ai->commandQue;
}
bool Paused(const CUnit& u) {
	// A factory's rally queue contains instructions for its products only.
	const auto& q = u.commandAI->commandQue;
	return !q.empty() && q.front().GetID() == CMD_WAIT;
}
int32_t Building(const CUnit& u) {
	if (const auto* b = dynamic_cast<const CBuilder*>(&u)) return b->curBuild != nullptr ? b->curBuild->id : NO_UNIT;
	const auto* f = dynamic_cast<const CFactory*>(&u);
	return f != nullptr && f->curBuild != nullptr ? f->curBuild->id : NO_UNIT;
}

void Order(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options) {
	Command c(cmd, static_cast<unsigned char>(options));
	KT1::Core::GiveParams::PushAll(c, params);
	u.commandAI->GiveCommand(c, NO_UNIT, true, true);   // KT1 lint: allow direct-write the users have no check mode
}

void OrderList(CUnit& u, int32_t cmd, std::initializer_list<float> params, int32_t options) {
	Command c(cmd, static_cast<unsigned char>(options));
	KT1::Core::GiveParams::PushAll(c, params);
	u.commandAI->GiveCommand(c, NO_UNIT, true, true);   // KT1 lint: allow direct-write the users have no check mode
}

void RallyOrder(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options) {
	Command c(cmd, static_cast<unsigned char>(options));
	for (const float p : params) c.PushParam(p);
	u.commandAI->KT1GiveRallyOrder(c);   // KT1 lint: allow direct-write the users have no check mode
}

void Param(CUnit& u, const char* name, float value, int32_t los) {
	LuaRulesParams::Param& p = u.modParams[name];   // KT1 lint: allow direct-write the users have no check mode
	if (los != 0) p.los = los;
	p.value.emplace<float>(value);
}
void Param(CUnit& u, const char* name, const std::string& value, int32_t los) {
	LuaRulesParams::Param& p = u.modParams[name];   // KT1 lint: allow direct-write the users have no check mode
	if (los != 0) p.los = los;
	p.value.emplace<std::string>(value);
}
void TeamParam(int32_t team, const char* name, float value, int32_t los) {
	LuaRulesParams::Param& p = teamHandler.Team(team)->modParams[name];   // KT1 lint: allow direct-write the users have no check mode
	if (los != 0) p.los = los;
	p.value.emplace<float>(value);
}
float BuildSeconds(int32_t team) {
	if (!teamHandler.IsValidTeam(team)) return 0;
	const LuaRulesParams::Params& params = teamHandler.Team(team)->modParams;
	const auto it = params.find("dev_build_seconds");
	const float* v = it != params.end() ? std::get_if<float>(&it->second.value) : nullptr;
	return v != nullptr && *v > 0 ? *v : 0.0f;
}
void GameParam(const std::string& name, float value, int32_t los) {
	LuaRulesParams::Param& p = CSplitLuaHandle::KT1GameParams()[name];
	if (los != 0) p.los = los;
	p.value.emplace<float>(value);
}
void GameParam(const std::string& name, const std::string& value, int32_t los) {
	LuaRulesParams::Param& p = CSplitLuaHandle::KT1GameParams()[name];
	if (los != 0) p.los = los;
	p.value.emplace<std::string>(value);
}
float ParamOf(const CUnit& u, const char* name, float none) {
	const auto it = u.modParams.find(name);
	const float* v = it != u.modParams.end() ? std::get_if<float>(&it->second.value) : nullptr;
	return v != nullptr ? *v : none;
}

void Health(CUnit& u, float value) { u.health = std::clamp(value, 0.0f, u.maxHealth); }   // recheck 02-024: the original clamps every adjust into [0,max]   // KT1 lint: allow direct-write the users have no check mode
void HealthAndBuild(CUnit& u, float health, float build) {
	Health(u, health);
	u.buildProgress = std::clamp(build, 0.0f, 1.0f);   // KT1 lint: allow direct-write the users have no check mode
	if (build >= 1) u.FinishedBuilding(false);
	else u.TurnIntoNanoframe();
}

CUnit* Create(const UnitDef* def, float x, float y, float z, int32_t facing, int32_t team) {
	// PARITY: 01-056, MatchFreeze F4. Native spawns use LoadUnit directly, bypassing AllowUnitCreation.
	if (MatchFreezeApi::Frozen()) return nullptr;
	if (def == nullptr || !teamHandler.IsValidTeam(team) || !UnitCapApi::AllowSpawn(def->id, team) || !unitHandler.CanBuildUnit(def, team)) return nullptr;
	UnitLoadParams params;
	params.unitDef = def;
	params.builder = nullptr;
	params.pos = float3(x, y, z);
	params.speed = ZeroVector;
	params.unitID = NO_UNIT;
	params.teamID = team;
	params.facing = facing;
	params.beingBuilt = false;
	params.flattenGround = true;
	return unitLoader->LoadUnit(params);   // KT1 lint: allow direct-write the users have no check mode
}

void Kill(CUnit& u, bool selfDestruct, bool reclaimed, CUnit* attacker) {
	u.ForcedKillUnit(attacker, selfDestruct, reclaimed, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write the users have no check mode
}
void KillAsHit(CUnit& u, bool selfDestruct) {
	if (!KT1::Damage::KillInAir(u.id)) Kill(u, selfDestruct, false, nullptr);
}
void Damage(CUnit& u, float damage, CUnit* attacker, int32_t weapon) {
	DamageArray d;
	d.Set(u.armorType, damage);
	u.DoDamage(d, ZeroVector, attacker, weapon, NO_UNIT);   // KT1 lint: allow direct-write the users have no check mode
}
void Goal(CUnit& u, float x, float y, float z, float radius) {
	u.moveType->StartMoving(float3(x, y, z), radius, u.moveType->GetMaxSpeed());   // KT1 lint: allow direct-write the users have no check mode
}
void Place(CUnit& u, float x, float z) { PlaceAt(u, x, CGround::GetHeightReal(x, z), z); }
void PlaceAt(CUnit& u, float x, float y, float z) { u.ForcedMove(float3(x, y, z)); }   // KT1 lint: allow direct-write the users have no check mode
bool Give(CUnit& u, int32_t team, bool given) {
	if (!teamHandler.IsValidTeam(team) || teamHandler.Team(team) == nullptr) return false;
	return u.ChangeTeam(team, given ? CUnit::ChangeGiven : CUnit::ChangeCaptured);   // KT1 lint: allow direct-write the users have no check mode
}

int PushNotes(lua_State* L, std::vector<Note>& notes) {
	if (notes.empty()) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<Note> list;
	list.swap(notes);
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		const Note& n = list[i];
		lua_createtable(L, static_cast<int>(n.values.size()) + 2, 0);   // DESIGN: the kind and the text too
		lua_pushstring(L, n.kind.c_str());
		lua_rawseti(L, -2, 1);
		for (size_t k = 0; k < n.values.size(); ++k) {
			lua_pushnumber(L, n.values[k]);
			lua_rawseti(L, -2, static_cast<int>(k) + 2);   // DESIGN: after the kind
		}
		if (!n.text.empty()) {
			lua_pushstring(L, n.text.c_str());
			lua_rawseti(L, -2, static_cast<int>(n.values.size()) + 2);   // DESIGN: after the numbers
		}
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}

} // namespace KT1::Doors
