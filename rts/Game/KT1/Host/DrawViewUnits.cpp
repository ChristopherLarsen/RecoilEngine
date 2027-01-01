/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawView's reads of the viewer, teams, the ground and units (see DrawView.h, DrawReads.h). Each answers as
// the Spring.* call it replaces answers a widget (LuaSyncedRead, LuaUnsyncedRead).

#include "DrawView.h"

#include <algorithm>
#include <cassert>
#include <iterator>
#include <utility>
#include <variant>

#include "ViewerRules.h"

#include "Game/Camera.h"
#include "Game/Game.h"
#include "Game/KT1/Core/DrawHost/UnitSphere.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Core/DrawHost/VisibleUnitOrder.h"
#include "Lua/LuaRulesParams.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/Models/ModelsMemStorage.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Misc/GlobalSynced.h"

namespace KT1 {

namespace {

// The stock LuaUnsyncedRead query walks these same visible quads and tests these same drawn bounds.
class VisibleUnitQuads : public CReadMap::IQuadDrawer {
public:
	VisibleUnitQuads(int capacity, int readAllyTeam, VisibleUnitOrder& out)
		: unitCapacity(capacity), allyTeam(readAllyTeam), order(out) {}

	void ResetState() override { order.Begin(unitCapacity); }

	void DrawQuad(int x, int y) override {
		for (const CUnit* u : quadField.GetQuadAt(x, y).units) {
			order.Visit(u->id, [&] {
				return !u->noDraw && (allyTeam < 0 || (u->losStatus[allyTeam] & LOS_INLOS))
					&& CCamera::GetActive()->InView(u->drawMidPos, u->GetDrawRadius());
			});
		}
	}

private:
	int unitCapacity;
	int allyTeam;
	VisibleUnitOrder& order;
};

constexpr float COLOUR_BYTE_MAX = 255.0f;   // DESIGN: a team colour channel is a byte (the stock GetTeamColor)

// the unit, when the viewer sees it
const CUnit* SeenUnit(int id) {
	if (id < 0) return nullptr;
	const CUnit* u = unitHandler.GetUnit(id);
	return (u != nullptr && ViewerRules::Seen(*u)) ? u : nullptr;
}

void ReadLos(const CUnit& u, UnitStatus& out) {
	if (gu->spectatingFullView) {
		out.inLos = out.inRadar = out.seenBefore = true;
		return;
	}
	const unsigned short los = u.losStatus[gu->myAllyTeam];
	out.inLos = (los & LOS_INLOS) != 0;
	out.inRadar = (los & LOS_INRADAR) != 0;
	out.seenBefore = Core::DrawHost::KnownBefore(los, out.immobile);
}

// GetUnitHealth, GetUnitIsBeingBuilt, GetUnitDirection
void ReadInSight(const CUnit& u, UnitStatus& out) {
	out.hasFront = true;
	out.front = u.frontdir;
	out.hasBuild = true;
	out.buildProgress = u.buildProgress;
	out.beingBuilt = u.beingBuilt;
	out.stunned = u.IsStunned();

	const UnitDef* ud = u.unitDef;
	if (ud->hideDamage && !out.readAsAlly) return;
	// an enemy decoy reports the health its decoy type would have
	const bool decoy = !out.readAsAlly && ud->decoyDef != nullptr;
	const float scale = decoy ? (ud->decoyDef->health / ud->health) : 1.0f;
	out.hasHealth = true;
	out.health = scale * u.health;
	out.maxHealth = scale * u.maxHealth;
}

// The class of a unit and of its command AI follow from its type (CUnitHandler::NewUnit, CUnitLoader::NewCommandAI), so the
// type is asked first: a cast that fails costs more than the rest of a full read, and nearly every unit fails all three.
const CFactoryCAI* FactoryOrders(const CUnit& u) {
	const auto* ai = u.unitDef->IsFactoryUnit() ? dynamic_cast<const CFactoryCAI*>(u.commandAI) : nullptr;
	assert(ai == dynamic_cast<const CFactoryCAI*>(u.commandAI));
	return ai;
}

const CUnit* BeingMade(const CUnit& u) {
	const CUnit* made = nullptr;
	const UnitDef* ud = u.unitDef;
	if (const CBuilder* builder = ud->IsBuilderUnit() ? dynamic_cast<const CBuilder*>(&u) : nullptr; builder != nullptr) made = builder->curBuild;
	if (made == nullptr) {
		if (const CFactory* factory = ud->IsFactoryUnit() ? dynamic_cast<const CFactory*>(&u) : nullptr; factory != nullptr) made = factory->curBuild;
	}
	assert(ud->IsBuilderUnit() || dynamic_cast<const CBuilder*>(&u) == nullptr);
	assert(ud->IsFactoryUnit() || dynamic_cast<const CFactory*>(&u) == nullptr);
	return made;
}

// GetUnitIsCloaked, GetUnitIsBuilding, GetUnitCommands
void ReadOrders(const CUnit& u, UnitStatus& out) {
	out.hasOrders = true;
	out.cloaked = u.isCloaked;
	out.active = u.activated;

	const CUnit* made = BeingMade(u);
	out.building = made != nullptr;
	if (made != nullptr) out.buildTarget = made->id;

	if (u.commandAI == nullptr) return;
	const CFactoryCAI* factoryAI = FactoryOrders(u);
	const auto& queue = (factoryAI == nullptr) ? u.commandAI->commandQue : factoryAI->newUnitCommands;
	out.commandCount = static_cast<int>(queue.size());
	out.idle = u.buildProgress >= 1.0f && queue.empty();
}

// the param, when the viewer may read it (GetUnitRulesParamLosMask)
const LuaRulesParams::Param* ReadableParam(const CUnit& u, const std::string& name) {
	const auto it = u.modParams.find(name);
	if (it == u.modParams.end()) return nullptr;

	int mask = LuaRulesParams::RULESPARAMLOS_PUBLIC_MASK;
	if (ViewerRules::ReadsAsAlly(u) || (game != nullptr && game->IsGameOver())) {
		mask = LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK;
	} else if (teamHandler.IsValidTeam(gu->myTeam) && teamHandler.AlliedTeams(u.team, gu->myTeam) && teamHandler.AlliedTeams(gu->myTeam, u.team)) {
		mask = LuaRulesParams::RULESPARAMLOS_ALLIED_MASK;
	} else {
		const unsigned short los = u.losStatus[gu->myAllyTeam];
		if (los & LOS_INLOS) mask = LuaRulesParams::RULESPARAMLOS_INLOS_MASK;
		else if (ViewerRules::Typed(u)) mask = LuaRulesParams::RULESPARAMLOS_TYPED_MASK;
		else if (los & LOS_INRADAR) mask = LuaRulesParams::RULESPARAMLOS_INRADAR_MASK;
	}
	return (it->second.los & mask) ? &it->second : nullptr;
}

} // namespace

ViewerView DrawView::Viewer() const {
	ViewerView v;
	v.team = gu->myTeam;
	v.allyTeam = gu->myAllyTeam;
	v.spectating = gu->spectating;
	v.fullView = gu->spectatingFullView;
	v.fullSelect = gu->spectatingFullSelect;
	v.globalLos = losHandler != nullptr && teamHandler.IsValidAllyTeam(gu->myAllyTeam) && losHandler->GetGlobalLOS(gu->myAllyTeam);
	return v;
}

int DrawView::TeamCount() const { return teamHandler.ActiveTeams(); }

int DrawView::TeamAllyTeam(int team) const { return teamHandler.IsValidTeam(team) ? teamHandler.AllyTeam(team) : -1; }

bool DrawView::TeamsAllied(int a, int b) const {
	return teamHandler.IsValidTeam(a) && teamHandler.IsValidTeam(b) && teamHandler.AlliedTeams(a, b);
}

bool DrawView::TeamColour(int team, float (&rgba)[4]) const {
	if (!teamHandler.IsValidTeam(team)) return false;
	const CTeam* t = teamHandler.Team(team);
	for (int i = 0; i < std::ssize(rgba); i++) rgba[i] = t->color[i] / COLOUR_BYTE_MAX;
	return true;
}

float DrawView::GroundHeight(float x, float z) const { return CGround::GetHeightReal(x, z, false); }

float DrawView::GroundTop() const {
	constexpr float ROUNDING = 1.0f;   // DESIGN: elmos over the highest corner, more than the blend between corners can round up
	return readMap->GetUnsyncedMaxHeight() + ROUNDING;
}

bool DrawView::HasLuaRulesUnitInSphere(const float3& centre, float radius, int excluded) const {
	// LuaRules has full read access. The original query uses a planar rectangle at each unit's base
	// position, then checks its true midpoint. The game's Spring wrapper discards fake contacts.
	const float3 mins(centre.x - radius, 0.0f, centre.z - radius);
	const float3 maxs(centre.x + radius, 0.0f, centre.z + radius);
	QuadFieldQuery query;
	quadField.GetUnitsExact(query, mins, maxs);
	const float radiusSquared = radius * radius;
	return std::any_of(query.units->begin(), query.units->end(), [&](const CUnit* unit) {
		return unit->id != excluded && WithinUnitSphere(centre, static_cast<float3>(unit->midPos), radiusSquared) && !Fakes::Is(unit);
	});
}

void DrawView::ReadVisibleUnitsInQuadOrder(int readAllyTeam, bool fullRead, VisibleUnitOrder& out) const {
	VisibleUnitQuads quads(UnitCapacity(), readAllyTeam, out);
	quads.ResetState();
	if (readMap == nullptr || (readAllyTeam < 0 && !fullRead)) return;
	constexpr float mapDistance = 1e9f;   // DESIGN (stock GetVisibleUnits): visit all visible quads in the map
	readMap->GridVisibility(nullptr, &quads, mapDistance, CQuadField::BASE_QUAD_SIZE / SQUARE_SIZE);
}

bool DrawView::Visible(int id) const { return SeenUnit(id) != nullptr; }

bool DrawView::Exists(int id) const { return id >= 0 && unitHandler.GetUnit(id) != nullptr; }

bool DrawView::Carried(int id, bool& holderMoves) const {
	const CUnit* u = unitHandler.GetUnit(id);
	const CUnit* holder = u != nullptr ? u->GetTransporter() : nullptr;
	holderMoves = holder != nullptr && !holder->unitDef->IsImmobileUnit();
	return holder != nullptr;
}

float DrawView::Heading(int id) const {
	const CUnit* u = SeenUnit(id);
	constexpr float TURN_DEGREES = 360.0f, TURN_UNITS = 65536.0f;   // DESIGN (stock): a heading is a 16-bit turn
	return u != nullptr ? u->heading * (TURN_DEGREES / TURN_UNITS) : 0.0f;
}

bool DrawView::FireClock(int id, float& done) const {
	const CUnit* u = SeenUnit(id);
	if (u == nullptr || !ViewerRules::ReadsAsAlly(*u)) return false;
	for (const CWeapon* w: u->weapons) {
		if (!w->weaponDef->customParams.contains("render_fire_clock")) continue;
		if (!Toggles::SlotVisible(u->id, u->activated, w->kt1Off, w->kt1Mode)) continue;
		const int left = w->reloadStatus - gs->frameNum;
		if (Core::UnitScript::ReloadProgress(left, w->reloadTime, u->reloadSpeed, done, GAME_SPEED)) return true;
	}
	return false;
}

bool DrawView::SeenLiveModel(int id, int defId) const {
	const CUnit* u = SeenUnit(id);
	return u != nullptr && !u->isDead && u->unitDef->id == defId && ViewerRules::DefId(*u) == defId;
}

bool DrawView::SeenDefId(int id, int& defId) const {   // KT1 hot
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;
	defId = ViewerRules::DefId(*u);
	return true;
}

bool DrawView::Status(int id, UnitStatus& out) const {   // KT1 hot
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;

	out = UnitStatus{};
	out.id = id;
	out.defId = ViewerRules::DefId(*u);
	out.team = u->team;
	out.allyTeam = u->allyteam;
	out.uniformSlot = static_cast<int>(std::as_const(modelUniformsStorage).GetObjOffset(u));
	out.readAsAlly = ViewerRules::ReadsAsAlly(*u);
	out.dead = u->isDead || u->IsCrashing();   // a shot-down aircraft is dead to the engine only once it is on the ground
	out.immobile = u->unitDef->IsImmobileUnit();
	ReadLos(*u, out);

	// REQ INT-006 v4 R1: a structure seen before stands where it was seen, without the radar error
	const float3 error = (out.readAsAlly || (out.seenBefore && out.immobile)) ? float3() : u->GetLuaErrorVector(gu->myAllyTeam, false);
	out.pos = u->pos + error;
	out.midPos = u->midPos + error;
	out.drawPos = u->drawPos + error;

	if (ViewerRules::InSight(*u)) ReadInSight(*u, out);
	if (out.readAsAlly) ReadOrders(*u, out);
	return true;
}

bool DrawView::TeamUnits(int team, std::vector<int>& out) const {
	out.clear();
	if (!teamHandler.IsValidTeam(team)) return false;
	if (!gu->spectatingFullView && teamHandler.AllyTeam(team) != gu->myAllyTeam) return false;   // GetTeamUnits: the read ally team
	for (const CUnit* u : unitHandler.GetUnitsByTeam(team)) out.push_back(u->id);
	return true;
}

bool DrawView::TeamStorageFill(int team, bool energy, float& out) const {
	if (!teamHandler.IsValidTeam(team)) return false;
	if (!gu->spectatingFullView && teamHandler.AllyTeam(team) != gu->myAllyTeam) return false;
	const CTeam* t = teamHandler.Team(team);
	const float max = energy ? t->resStorage.energy : t->resStorage.metal;
	if (!(max > 0.0f)) return false;
	out = std::clamp((energy ? t->res.energy : t->res.metal) / max, 0.0f, 1.0f);
	return true;
}

bool DrawView::UnitCommands(int id, int max, std::vector<CommandView>& out) const {
	out.clear();
	const CUnit* u = SeenUnit(id);
	if (u == nullptr || !ViewerRules::ReadsAsAlly(*u) || u->commandAI == nullptr) return false;
	const CFactoryCAI* factoryAI = FactoryOrders(*u);
	const auto& queue = (factoryAI == nullptr) ? u->commandAI->commandQue : factoryAI->newUnitCommands;
	for (const Command& c : queue) {
		if (max >= 0 && static_cast<int>(out.size()) >= max) break;
		CommandView v;
		v.id = c.GetID();
		v.nParams = static_cast<int>(c.GetNumParams());
		for (int i = 0; i < v.nParams && i < CommandView::PARAMS; ++i) v.params[i] = c.GetParam(i);
		v.options = c.GetOpts();
		out.push_back(v);
	}
	return true;
}

bool DrawView::UnitDrawState(int id, ObjectDrawState& out) const {
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;
	out.drawMask = u->engineDrawMask;
	out.drawFlag = u->drawFlag;
	out.noDraw = u->noDraw;
	out.inVoid = u->IsInVoid();
	out.icon = u->GetIsIcon();
	return true;
}

bool DrawView::UnitRulesParam(int id, const std::string& name, float& out) const {
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;
	const LuaRulesParams::Param* p = ReadableParam(*u, name);
	if (p == nullptr) return false;
	if (const float* number = std::get_if<float>(&p->value); number != nullptr) {
		out = *number;
		return true;
	}
	if (const bool* flag = std::get_if<bool>(&p->value); flag != nullptr) {
		out = *flag ? 1.0f : 0.0f;
		return true;
	}
	return false;
}

bool DrawView::UnitRulesParamText(int id, const std::string& name, std::string& out) const {
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;
	const LuaRulesParams::Param* p = ReadableParam(*u, name);
	if (p == nullptr) return false;
	const std::string* text = std::get_if<std::string>(&p->value);
	if (text == nullptr) return false;
	out = *text;
	return true;
}

} // namespace KT1
