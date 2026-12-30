/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Placement (version 1). Structure placement: the order-time check and refusal, the upgrade in place, the
// re-give at the snapped centre, the start-time check, moving the placing army's idle units off a site, letting its
// units under way through, and clearing the props under a site (game-build code/LuaRules/Gadgets/game_placement.lua;
// REQ BLD-001 v12, BLD-002 v2, BLD-003 v1, BLD-004 v3, BLD-005 v2, MAP-001 v4 R5; owner requests 2026-10-27 section P).
//
// Replaces:   game_placement (AllowCommand, AllowUnitCreation, AllowFeatureBuildStep, GameFrame, UnitCreated,
//             UnitDestroyed, FeatureDestroyed; step 6: GG.Placement's lists; step 7: GG.Placement.Snap, Check, SiteClearing,
//             watched, lastOccupant) and map_props (AllowCommand, AllowFeatureBuildStep, GG.MapProps.refusals; step 7,
//             PlacementProps.cpp)
// Switch:     mod option kt1_placement = 0 / 1 / check; unset: the family's kt1_fam_econ; neither: on (default since 2026-11-30)
// Config:     data/kt1/placement.json (Core/Placement/PlacementConfig.h has the keys, defaults and labels)
// Place:      one H07 pass at the gadget's own layer (-15) with the gadget's call-ins (LuaPasses), and one at map_props'
//             layer (5) with its two (step 7; it always answers, whether or not PaysFeatureEnergy was handed: no Lua
//             map_props remains): the native rule answers
//             where the Lua answered, between the same gadgets (lua-port port.md step 1). On: the pass answers and the
//             gadget's handlers return at once; check: the pass computes and reports, answers nothing, the gadget decides
// Defs:       per UnitDef at Start: Core::Placement::MakeKind from DefFacts, the placement half (place_x, place_z), the
//             upgrade target (eco_upgrade_to), canFly, the build distance
// Lua (synced handles only):
//   Spring.KT1.Placement.Points(list, cell)   the resource points { {x, z, nx, nz}, ... } and the deposit cell (elmos), as
//                                             game_eco.lua holds them (GG.Eco.points, GG.Eco.cell): the deposit test (R7)
//   Spring.KT1.Placement.Drain()              the GG.Placement list records since the last call (step 6)
//   Spring.KT1.Placement.Snap(def, x, z, facing) -> x, z            GG.Placement.Snap (step 7)
//   Spring.KT1.Placement.Check(team, def, x, y, z, facing, builder, known) -> nil | reason   GG.Placement.Check
//   Spring.KT1.Placement.SiteClearing(builder, feature) -> bool     GG.Placement.SiteClearing
//   Spring.KT1.Placement.Watched() -> { [builder] = false | site }  GG.Placement.watched, a copy
//   Spring.KT1.Placement.LastOccupant() -> unit | nil               GG.Placement.lastOccupant
//   Spring.KT1.Placement.PaysFeatureEnergy(bool)                    GG.Eco.paysFeatureEnergy (an input, check mode too)
//   Spring.KT1.Placement.PropRefusals() -> fixed, energy_only       GG.MapProps.refusals
// Check:      the Allow answers under the AllowChain.h keys (system Placement), and the columns refusal (builder id: the
//             Reason number), move_goal (unit id: x at index 0, z at 1) and cleared_props (feature id: 1); map_props' answers
//             under PropCommand (unit, feature) and PropStep (builder, feature). The gadgets answer the same keys
// Known:      an order counts only the structures the ordering army knows (BLD-004 R2). Until step 5 (Intel's seen and
//             remembered state) the native rule counts allied ones and those in the army's sight now; the Lua asks GG.Int
//             first: a structure remembered and not in sight is a known difference until then
// Upgrade:    GG.EcoUpgrade.tasks[occ] is read as "an upgrade order in the structure's queue" until the eco upgrade is
//             readable natively
// State:      PlacementSave keeps in-flight orders, temporary blocking overrides and the game's handoffs (H06).
// Per step:   watch_s (0.2 s = 6 steps at 30 Hz), moving_speed (0.05 elmos per step of 30 a second)
// Determinism: units and features in the quad field's order (as Spring.GetUnitsInRectangle gives them, then the core's
//             id sort); std::map walks in key order
// Doc:        game-build docs/engine/rules/placement.md

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Data/Check.h"
#include "PlacementAdapter.h"
#include "PlacementApi.h"
#include "PlacementCheck.h"

#include "Game/KT1/Core/Placement/PlacementSave.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

namespace KT1::PlacementImpl {
namespace {

// tonumber: the whole text one number (spaces after allowed)
bool ParseFloat(const std::string& text, float& out) {
	if (text.empty()) return false;
	char* end = nullptr;
	const double v = std::strtod(text.c_str(), &end);   // KT1 lint: allow double strtod's result, narrowed at once as tonumber's
	if (end == text.c_str()) return false;
	while (*end == ' ' || (*end >= '\t' && *end <= '\r')) ++end;
	if (*end != '\0') return false;
	out = static_cast<float>(v);
	return true;
}

std::string Param(const UnitDef& ud, const char* key) {
	const auto it = ud.customParams.find(key);
	return it == ud.customParams.end() ? std::string() : it->second;
}

// Spring.GetUnitsInRectangle(r - margin, r + margin), synced full read, without intel's fake contacts (DS-000182)
std::vector<CUnit*> UnitsNear(const P::Rect& r) {
	const float x1 = r.x1 - MARGIN, z1 = r.z1 - MARGIN, x2 = r.x2 + MARGIN, z2 = r.z2 + MARGIN;
	QuadFieldQuery q;
	quadField.GetUnitsExact(q, float3(x1, 0.0f, z1), float3(x2, 0.0f, z2));
	std::vector<CUnit*> out;
	for (CUnit* u : *q.units) {
		if (u->pos.x < x1 || u->pos.x > x2 || u->pos.z < z1 || u->pos.z > z2 || Fakes::Is(u)) continue;
		out.push_back(u);
	}
	return out;
}

// BLD-004 R2 (step 5 not yet: see Known above)
bool Known(int team, const CUnit& u) {
	if (team < 0) return true;
	if (teamHandler.AlliedTeams(u.team, team)) return true;
	// game_placement Known: intel's seen, or a remembered structure (int_coverage keeps a record once seen); the unit's los
	// bits are what intel writes: in los now, or in los before (kept for structures)
	const uint8_t los = u.losStatus[teamHandler.AllyTeam(team)];
	return (los & (LOS_INLOS | LOS_PREVLOS)) != 0;
}

bool Listed(const CUnit& builder, int def) {
	const UnitDef* ud = unitDefHandler->GetUnitDefByID(def);
	for (const auto& [i, name] : builder.unitDef->buildOptions) {
		if (ud != nullptr && name == ud->name) return true;
	}
	for (const SCommandDescription* c : builder.commandAI->GetPossibleCommands()) {   // a build option Lua added
		if (c->id == -def) return true;
	}
	return false;
}

float Entry(lua_State* L, int at) {
	lua_rawgeti(L, -1, at);
	const float v = lua_isnumber(L, -1) ? lua_tofloat(L, -1) : 0.0f;
	lua_pop(L, 1);
	return v;
}

// check: no answer (the gadget decides); on: the answer
int Answer(lua_State* L, bool check, bool allow) {
	if (check) return 0;
	lua_pushboolean(L, allow);
	return 1;
}

constexpr int ENTRY_X = 1;    // DESIGN: a resource point's entries { x, z, nx, nz }
constexpr int ENTRY_Z = 2;    // DESIGN
constexpr int ENTRY_NX = 3;   // DESIGN
constexpr int ENTRY_NZ = 4;   // DESIGN
constexpr int ARG_CELL = 2;   // DESIGN: Points' second argument

} // namespace

PlacementRule::PlacementRule()
	: Rule({NAME, 1, true, "game_placement; map_props", true, true, false, Core::Registry::Persist::Saved})
{}

Data::Report PlacementRule::ReadConfig(std::string_view text, Data::Strictness strictness) {
	return Data::ParseInto(text, strictness, config);
}

void PlacementRule::ConfigValues(Data::Values& v) const {
	v.Add("min_surface_depth", config.min_surface_depth);
	v.Add("min_sub_depth", config.min_sub_depth);
	v.Add("default_ground_variation", config.default_ground_variation);
	v.Add("cell_elmos", config.cell_elmos);
	v.Add("sample_stride_elmos", config.sample_stride_elmos);
	v.Add("clear_rings", config.clear_rings);
	v.Add("clear_gap_elmos", config.clear_gap_elmos);
	v.Add("clear_max_tests", config.clear_max_tests);
	v.Add("clear_goal_radius_elmos", config.clear_goal_radius_elmos);
	v.Add("airborne_height_elmos", config.airborne_height_elmos);
	v.Add("watch_s", config.watch_s);
	v.Add("moving_speed", config.moving_speed);
}

void PlacementRule::Start() {
	ReadDefs();
	siteValues = P::MakeSiteValues(config, static_cast<float>(mapDims.mapx * SQUARE_SIZE), static_cast<float>(mapDims.mapy * SQUARE_SIZE));
	watchEvery = std::max(1, static_cast<int>(std::floor(config.watch_s * GAME_SPEED + ROUND)));
	placementState = {};
	LOG("[KT1] %s: %d structure kind(s), watch every %d step(s)", NAME, structures, watchEvery);
}

uint32_t PlacementRule::SaveVersion() const { return P::SAVE_VERSION; }

void PlacementRule::Save(Core::Registry::Writer& out) const {
	P::Save(placementState, out);
}

bool PlacementRule::Load(Core::Registry::Reader& in, uint32_t version) {
	// CREg loads units, their command queues and the blocking map. Bring back Placement's bookkeeping only.
	return version == P::SAVE_VERSION && P::Load(placementState, in, [this](int def) { return IsStructure(def); });
}

void PlacementRule::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({PASS, LAYER, {"GameFrame", "AllowCommand", "AllowUnitCreation", "AllowFeatureBuildStep", "UnitCreated",
		"UnitDestroyed", "FeatureDestroyed"}});
	out.push_back({PROPS_PASS, PROPS_LAYER, {"AllowCommand", "AllowFeatureBuildStep"}});
}

void PlacementRule::RunPass(const std::string&, int frame) {
	const Check::Running running(NAME, Check::InCheck(NAME));
	Frame(frame);
}

OrderAnswer PlacementRule::PassAllow(const std::string& name, const OrderAsk& ask) {
	if (Check::InCheck(NAME)) return OrderAnswer::Ask;
	if (name == PROPS_PASS) return ask.Id() == CMD_RECLAIM ? OrderAnswer::Ask : OrderAnswer::Nothing;
	const Check::Running running(NAME, false);
	return OrderSays(Command(ask.unit, ask.team, ask.Id(), ask.params, ask.Shift(), ask.order.GetOpts()));
}

bool PlacementRule::PassGone(const std::string& name, const UnitGone& gone) {
	if (Check::InCheck(NAME)) return false;
	const Check::Running running(NAME, false);
	UnitDestroyed(gone.unit);
	return true;
}

int PlacementRule::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	const bool check = Check::InCheck(NAME);
	const Check::Running running(NAME, check);
	if (name == PROPS_PASS) {   // map_props' place (step 7); no Lua map_props remains, so it answers whether or not the economy handed PaysFeatureEnergy
		if (callin == "AllowCommand") return Answer(L, check, PropCommand(L, first));
		if (callin == "AllowFeatureBuildStep") return Answer(L, check, PropStep(L, first));
		return 0;
	}
	if (callin == "AllowCommand") return Answer(L, check, AllowCommand(L, first));
	if (callin == "AllowUnitCreation") {
		bool drop = false;
		const bool allow = AllowUnitCreation(L, first, drop);
		if (check || allow) return Answer(L, check, allow);
		lua_pushboolean(L, false);
		lua_pushboolean(L, drop);
		return 2;   // KT1 lint: allow number-label allow and drop
	}
	if (callin == "AllowFeatureBuildStep") return Answer(L, check, AllowFeatureBuildStep(L, first));
	if (callin == "UnitCreated") UnitCreated(luaL_checkint(L, first), luaL_checkint(L, first + 1), luaL_optint(L, first + ARG_CMD, -1));
	else if (callin == "UnitDestroyed") UnitDestroyed(luaL_checkint(L, first));
	else if (callin == "FeatureDestroyed") FeatureDestroyed(luaL_checkint(L, first));
	return 0;
}

void PlacementRule::PushLua(lua_State* L) {
	LuaPushRawNamedCFunc(L, "Points", LPoints);
	LuaPushRawNamedCFunc(L, "Drain", LDrain);
	LuaPushRawNamedCFunc(L, "Snap", LSnap);
	LuaPushRawNamedCFunc(L, "Check", LCheck);
	LuaPushRawNamedCFunc(L, "RectHasBlockingUnit", LHasBlocking);
	LuaPushRawNamedCFunc(L, "SiteClearing", LSiteClearing);
	LuaPushRawNamedCFunc(L, "Watched", LWatched);
	LuaPushRawNamedCFunc(L, "LastOccupant", LLastOccupant);
	LuaPushRawNamedCFunc(L, "PaysFeatureEnergy", LPaysFeatureEnergy);
	LuaPushRawNamedCFunc(L, "PropRefusals", LPropRefusals);
}

// ---------------------------------------------------------------------- step 1: the defs
void PlacementRule::ReadDefs() {
	const int n = unitDefHandler->NumUnitDefs();
	defs.assign(static_cast<size_t>(n) + 1, DefRow{});
	structures = 0;
	hydroPoints = MatchFacts::MapHydroPoints();
	for (int id = 1; id <= n; ++id) {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
		if (ud == nullptr) continue;
		P::DefFacts f;
		f.canMove = ud->canmove;
		f.canFly = ud->canfly;
		f.floatOnWater = ud->floatOnWater;
		f.xsize = ud->xsize;
		f.zsize = ud->zsize;
		f.minWaterDepth = ud->minWaterDepth;
		f.maxWaterDepth = ud->maxWaterDepth;
		f.buildOn = Param(*ud, "build_on");
		f.waterDepth = Param(*ud, "min_water_depth");
		f.maxGroundVariation = Param(*ud, "max_ground_variation");
		f.needsPoint = Param(*ud, "eco_needs_point") == "1";
		f.needsHydrocarbon = Param(*ud, "eco_needs_hydrocarbon") == "1";
		f.fine = Param(*ud, "supcom_footprint_squares") == "1";
		f.fake = Fakes::IsDef(ud);
		f.mobileBuild = Param(*ud, "need_mobile_build") == "1";
		f.levels = ud->levelGround;
		if (float sx = 0, sz = 0; ParseFloat(Param(*ud, "skirt_x"), sx) && ParseFloat(Param(*ud, "skirt_z"), sz)) { f.skirtX = sx; f.skirtZ = sz; }
		DefRow& d = defs[id];
		d.kind = P::MakeKind(f, config);
		d.canFly = ud->canfly;
		d.mobileBuild = f.mobileBuild;
		float px = 0, pz = 0;
		d.hasPlace = ParseFloat(Param(*ud, "place_x"), px) && ParseFloat(Param(*ud, "place_z"), pz);
		d.placeX = px;
		if (d.hasPlace) { d.kind.placeX = px; d.kind.placeZ = pz; }   // DS-000113
		d.placeZ = pz;
		if (float ox = 0, oz = 0; d.hasPlace && ParseFloat(Param(*ud, "place_shift_x"), ox) && ParseFloat(Param(*ud, "place_shift_z"), oz)) { d.kind.shiftX = ox; d.kind.shiftZ = oz; }
		d.buildDistance = ud->buildDistance;
		if (const std::string to = Param(*ud, "eco_upgrade_to"); !to.empty()) {
			if (const UnitDef* t = unitDefHandler->GetUnitDefByName(to); t != nullptr) d.upgradeTo = t->id;
		}
		if (d.kind.structure) ++structures;
	}
}

const DefRow* PlacementRule::Def(int def) const {
	return (def > 0 && def < static_cast<int>(defs.size())) ? &defs[def] : nullptr;
}

bool PlacementRule::IsStructure(int def) const {
	const DefRow* d = Def(def);
	return d != nullptr && d->kind.structure;
}

bool PlacementRule::StructureOnSite(const CUnit& u) const {
	const DefRow* d = Def(u.unitDef->id);
	return d != nullptr && P::StructureOnSite(d->kind.structure, d->mobileBuild, u.beingBuilt && u.buildProgress < 1);
}

bool PlacementRule::BuildOrder(const ::Command& c, Site& out) const {
	if (c.GetID() >= 0 || !IsStructure(-c.GetID()) || c.GetNumParams() < BUILD_PARAMS) return false;
	out = Site{};
	out.def = -c.GetID();
	out.facing = c.GetNumParams() > PARAM_FACING ? static_cast<int>(c.GetParam(PARAM_FACING)) : 0;
	Snap(out.def, c.GetParam(PARAM_X), c.GetParam(PARAM_Z), out.facing, out.x, out.z);
	out.tag = c.GetTag();
	return true;
}

// ---------------------------------------------------------------------- rectangles
void PlacementRule::Snap(int def, float x, float z, int facing, float& bx, float& bz) const {
	const DefRow& d = defs[def];
	P::SnapKind(x, z, d.kind.xsize, d.kind.zsize, facing, config.cell_elmos, d.kind.fine, bx, bz);
}

P::Rect PlacementRule::Rect(int def, float x, float z, int facing) const {
	const DefRow& d = defs[def];
	return P::Around(x, z, P::FootprintHalf(d.kind.xsize, d.kind.zsize, facing));
}

// BLD-006 v2 R5: sites, props and units on a site use it; the snap, terrain and the engine use Rect
P::Rect PlacementRule::PlaceRect(int def, float x, float z, int facing) const {
	const DefRow& d = defs[def];
	const P::BerthOffset to = P::TurnBerth(d.kind.shiftX, d.kind.shiftZ, facing);
	return P::Around(x + to.x, z + to.z, P::PlaceHalf(d.kind.xsize, d.kind.zsize, d.hasPlace, d.placeX, d.placeZ, facing));
}

P::Rect PlacementRule::UnitRect(const CUnit& u) const { return Rect(u.unitDef->id, u.pos.x, u.pos.z, u.buildFacing); }
P::Rect PlacementRule::UnitPlaceRect(const CUnit& u) const { return PlaceRect(u.unitDef->id, u.pos.x, u.pos.z, u.buildFacing); }

bool PlacementRule::Outside(const P::Rect& r) const {
	return r.x1 < 0 || r.z1 < 0 || r.x2 > siteValues.mapX || r.z2 > siteValues.mapZ;
}

// A frame of assistDef occupying exactly these cells is an assist (BLD-005 R1).
// 04-029: occupancy tests use the whole skirt. Keep the distinct pairwise
// construction rule below, which also knows about same-site assistance.
bool PlacementRule::HasBlocking(const P::Rect& r) const {
	for (const CUnit* u: UnitsNear(r)) {
		if (u->isDead || !u->unitDef->IsImmobileUnit() || !Def(u->unitDef->id)) continue;
		if (P::Overlap(r, UnitPlaceRect(*u))) return true;
	}
	return false;
}
int PlacementRule::LHasBlocking(lua_State* L) {
	auto* rule = Self(L);
	if (!rule || !CLuaHandle::GetHandleFullRead(L)) return 0;
	const P::Rect rect{luaL_checkfloat(L, 1), luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), luaL_checkfloat(L, 4)};
	if (!(rect.x1 < rect.x2 && rect.z1 < rect.z2) || !std::isfinite(rect.x1) || !std::isfinite(rect.x2)
		|| !std::isfinite(rect.z1) || !std::isfinite(rect.z2)) return 0;
	lua_pushboolean(L, rule->HasBlocking(rect));
	return 1;
}

const CUnit* PlacementRule::StructureIn(const P::Rect& r, int except, int knower, int assistDef) const {
	for (const CUnit* u : UnitsNear(r)) {
		if (u->id == except || !StructureOnSite(*u) || u->isDead || !Known(knower, *u)) continue;
		const P::Rect block = UnitRect(*u);
		if (u->buildProgress < 1 && P::SameBuildSite(assistDef, r, u->unitDef->id, block)) continue;
		if (P::Overlap(r, block)) return u;
	}
	return nullptr;
}

// game_placement Occupant: the structure a new site clashes with (place_rules SiteClash)
const CUnit* PlacementRule::Occupant(int def, float x, float z, int facing, int knower, int queuedTeam, const CUnit** assist) const {
	const P::Rect nb = Rect(def, x, z, facing), np = PlaceRect(def, x, z, facing);
	for (const CUnit* u : UnitsNear(np)) {
		if (!StructureOnSite(*u) || u->isDead || !Known(knower, *u)) continue;
		const P::Rect block = UnitRect(*u);
		if (queuedTeam >= 0) {
			if (P::QueuedBuildAssist(queuedTeam, def, nb, np, u->team, u->unitDef->id, block, UnitPlaceRect(*u), u->beingBuilt && u->buildProgress < 1)) {
				if (assist != nullptr) {
					const float3 centre(x, 0, z);
					if (*assist == nullptr || P::PreferAssist(u->pos.SqDistance2D(centre), u->id,
						(*assist)->pos.SqDistance2D(centre), (*assist)->id)) *assist = u;
				}
				continue;
			}
		} else if (u->buildProgress < 1 && P::SameBuildSite(def, nb, u->unitDef->id, block)) continue;
		if (P::SiteClash(nb, np, block, UnitPlaceRect(*u))) return u;
	}
	return nullptr;
}

const CUnit* PlacementRule::SharedFrame(int def, int team, float x, float z, int facing) const {
	if (!IsStructure(def)) return nullptr;
	const CUnit* assist = nullptr;
	return Occupant(def, x, z, facing, -1, team, &assist) == nullptr ? assist : nullptr;
}

// GG.Eco.OnPoint(x, z, hx, hz, fine): the deposit nested with the footprint placed by the R10 snap
bool PlacementRule::OnPoint(float x, float z, float hx, float hz, bool fine) const {
	if (!placementState.havePoints) return true;   // no game_eco: the Lua skips the test too
	float sx = 0, sz = 0;
	P::Snap(x, z, P::Half{hx, hz}, placementState.pointCell, fine, sx, sz);
	return P::Find(placementState.points, P::Around(sx, sz, P::Half{hx, hz}), placementState.pointCell) >= 0;
}

bool PlacementRule::SkirtOnDeposit(float bx, float bz, float hx, float hz) const {
	const P::Rect skirt = P::Around(bx, bz, P::Half{hx, hz});
	return (placementState.havePoints && P::SkirtOver(placementState.points, skirt, placementState.pointCell, P::MASS_SQUARES))
		|| P::SkirtOver(hydroPoints, skirt, config.cell_elmos, P::HYDRO_SQUARES);
}

// BLD-001 v12 R7, R10: a hydrocarbon kind snaps as the engine does (SnapKind) before the deposit nests
bool PlacementRule::OnHydroSite(const P::Kind& kind, float x, float z, int facing) const {
	const float cell = config.cell_elmos;
	float sx = 0, sz = 0;
	P::SnapKind(x, z, kind.xsize, kind.zsize, facing, cell, kind.fine, sx, sz);
	return P::Find(hydroPoints, P::Around(sx, sz, P::FootprintHalf(kind.xsize, kind.zsize, facing)), cell) >= 0;
}

// ---------------------------------------------------------------------- the check (GG.Placement.Check)
P::Reason PlacementRule::Check(int team, int def, float x, float z, int facing, const CUnit* builder, bool known) {
	const bool listed = builder == nullptr || Listed(*builder, def);
	float bx = 0, bz = 0;
	const P::Kind kind = defs[def].kind;
	return P::CheckSite(kind, x, z, facing, listed, siteValues,
		[](float hx, float hz) { return CGround::GetHeightReal(hx, hz); },
		[&](float sx, float sz) {
			const CUnit* o = Occupant(def, sx, sz, facing, known ? team : -1);
			if (o != nullptr) placementState.lastOccupant = o->id;
			return o != nullptr;
		},
		[&](P::DepositKind want, float ox, float oz, float hx, float hz, bool fine) {
			switch (want) {
				case P::DepositKind::MASS: return OnPoint(ox, oz, hx, hz, fine);
				case P::DepositKind::HYDROCARBON: return OnHydroSite(kind, ox, oz, facing);
				default: return SkirtOnDeposit(ox, oz, hx, hz);
			}
		}, bx, bz);
}

P::Reason PlacementRule::Ground(int def, float x, float z, int facing) const {
	if (!IsStructure(def)) return P::Reason::NONE;
	float bx = 0, bz = 0;
	return P::CheckGround(defs[def].kind, x, z, facing, siteValues, [](float hx, float hz) { return CGround::GetHeightReal(hx, hz); }, bx, bz);
}

void PlacementRule::RefuseStart(int team, int builder, int def, float x, float z, int occupant) {
	if (const CUnit* u = unitHandler.GetUnit(builder); u != nullptr) {
		const auto order = Front(*u);
		if (order && order->def == def) placementState.MarkStartRefused(builder, order->tag);
	}
	placementState.lastOccupant = occupant;
	Refuse(team, builder, def, P::Reason::OVERLAPS, x, z);
}

// the team rules params build_refused and build_refused_frame, the log; check: the refusal column only
void PlacementRule::Refuse(int team, int builder, int def, P::Reason reason, float x, float z) {
	if (Check::InCheck(NAME)) Check::Native(NAME, "refusal", builder, 0, 0, static_cast<float>(reason));
	if (!Check::MayWrite()) return;
	const char* text = P::ReasonText(reason);
	LuaRulesParams::Params& params = teamHandler.Team(team)->modParams;
	params["build_refused"].value.emplace<std::string>(text);   // as Spring.SetTeamRulesParam writes them
	params["build_refused_frame"].value.emplace<float>(static_cast<float>(gs->frameNum));
	{
		ListRecord rec;
		rec.kind = 'r'; rec.team = team; rec.unit = builder; rec.def = def; rec.text = text;
		Note(std::move(rec));
	}
	LOG("[PLACE] refused %s for team %d: %s at %.0f, %.0f", unitDefHandler->GetUnitDefByID(def)->name.c_str(), team, text, x, z);
	const CUnit* o = reason == P::Reason::OVERLAPS ? unitHandler.GetUnit(placementState.lastOccupant) : nullptr;
	if (o != nullptr) {
		LOG("[PLACE]   the structure in the way: %s (unit %d, team %d) at %.0f, %.0f, built %.2f", o->unitDef->name.c_str(),
			o->id, o->team, o->pos.x, o->pos.z, o->buildProgress);
	}
}

// ---------------------------------------------------------------------- Lua
PlacementRule* PlacementRule::Self(lua_State* L) {
	PlacementRule* r = static_cast<PlacementRule*>(Registry::Get().Find(NAME));
	return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
}

// Points({ {x, z, nx, nz}, ... }, cell): what the deposit test reads; taken in check mode too (an input, not a write)
void PlacementRule::Note(ListRecord r) {
	if (!Check::MayWrite()) return;
	r.frame = gs->frameNum;
	placementState.records.push_back(std::move(r));
}

// Drain(): the records since the last call, { {kind = "refusals"|"moved"|"cleared"|"passed", ...}, ... }, fields as
// game_placement.lua writes them into GG.Placement's lists
int PlacementRule::LDrain(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr) return 0;
	lua_createtable(L, static_cast<int>(r->placementState.records.size()), 0);
	int i = 0;
	for (const ListRecord& rec : r->placementState.records) {
		lua_createtable(L, 0, 8);
		const char* kind = rec.kind == 'r' ? "refusals" : rec.kind == 'm' ? "moved" : rec.kind == 'c' ? "cleared" : "passed";
		LuaPushNamedString(L, "kind", std::string(kind));
		LuaPushNamedNumber(L, "frame", rec.frame);
		LuaPushNamedNumber(L, "def", rec.def);
		if (rec.kind == 'r') {
			LuaPushNamedNumber(L, "team", rec.team);
			LuaPushNamedNumber(L, "unit", rec.unit);
			LuaPushNamedString(L, "reason", rec.text);
		} else if (rec.kind == 'm') {
			LuaPushNamedNumber(L, "unit", rec.unit);
			LuaPushNamedNumber(L, "x", rec.x);
			LuaPushNamedNumber(L, "z", rec.z);
		} else if (rec.kind == 'c') {
			LuaPushNamedNumber(L, "feature", rec.unit);
			if (!rec.text.empty()) LuaPushNamedString(L, "name", rec.text);
			if (rec.builder >= 0) LuaPushNamedNumber(L, "builder", rec.builder);
		} else {
			LuaPushNamedNumber(L, "unit", rec.unit);
			if (rec.builder >= 0) LuaPushNamedNumber(L, "builder", rec.builder);
		}
		lua_rawseti(L, -2, ++i);
	}
	r->placementState.records.clear();
	return 1;
}

int PlacementRule::LPoints(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	r->placementState.pointCell = luaL_checkfloat(L, ARG_CELL);
	r->placementState.points.clear();
	for (int i = 1;; ++i) {
		lua_rawgeti(L, 1, i);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		P::Deposit d;
		d.x = Entry(L, ENTRY_X);
		d.z = Entry(L, ENTRY_Z);
		d.nx = static_cast<int>(Entry(L, ENTRY_NX));
		d.nz = static_cast<int>(Entry(L, ENTRY_NZ));
		r->placementState.points.push_back(d);
		lua_pop(L, 1);
	}
	r->placementState.havePoints = true;
	return 0;
}

// PlacementApi.h
PlacementRule* PlacementRule::Live() {
	auto* r = static_cast<PlacementRule*>(Registry::Get().Find(NAME));
	return r != nullptr && r->Enabled() ? r : nullptr;
}
void PlacementRule::TakePoints(const std::vector<P::Deposit>& points, float cell) {
	placementState.points = points;
	placementState.pointCell = cell;
	placementState.havePoints = true;
}
void PlacementRule::GivePoints(std::vector<P::Deposit>& points, float& cell) const {
	points = placementState.points;
	cell = placementState.pointCell;
}
const ::Command* PlacementRule::QueuedOver(int def, float x, float z, int facing, int team, const std::function<bool(int)>& skip) const {
	if (!IsStructure(def) || !teamHandler.IsValidTeam(team)) return nullptr;
	float bx = 0, bz = 0;
	Snap(def, x, z, facing, bx, bz);
	const P::Rect r = Rect(def, bx, bz, facing);
	for (const CUnit* u : unitHandler.GetUnitsByTeam(team)) {
		if (u->isDead || !u->unitDef->IsBuilderUnit() || u->commandAI == nullptr || skip(u->id)) continue;
		Site s;
		for (const ::Command& c : u->commandAI->commandQue) {
			if (!BuildOrder(c, s)) continue;
			const P::Rect other = Rect(s.def, s.x, s.z, s.facing);
			if (P::Overlap(r, other) && !P::SameBuildSite(def, r, s.def, other)) return &c;
		}
	}
	return nullptr;
}
bool SiteRefused(int def, float x, float z, int facing) {
	auto* r = static_cast<PlacementRule*>(Registry::Get().Find(NAME));
	return r != nullptr && r->Enabled() && r->IsStructure(def) && r->Check(-1, def, x, z, facing, nullptr, false) != P::Reason::NONE;
}

bool ClearsSite(int def, int builder, int team, float x, float z, int facing, CFeature*& next) {
	next = nullptr;
	auto* r = static_cast<PlacementRule*>(Registry::Get().Find(NAME));
	if (r == nullptr || !r->Enabled() || !r->IsStructure(def)) return false;
	float bx = 0, bz = 0;
	r->Snap(def, x, z, facing, bx, bz);
	const CUnit* assist = nullptr;
	if (r->Occupant(def, bx, bz, facing, -1, team, &assist) != nullptr || assist != nullptr) return true;   // refused, or helped: nothing to clear
	const P::Rect block = r->Rect(def, bx, bz, facing);
	next = r->NextProp(def, block, builder, r->KeptWreck(def, block, builder));
	return true;
}

bool StartBlocked(int def, int builder, int team, float x, float z, int facing) {
	auto* r = static_cast<PlacementRule*>(Registry::Get().Find(NAME));
	if (r == nullptr || !r->Enabled() || !r->IsStructure(def)) return false;
	float bx = 0, bz = 0;
	r->Snap(def, x, z, facing, bx, bz);
	const CUnit* occ = r->Occupant(def, bx, bz, facing, -1, team);
	if (occ == nullptr) {
		// another army's frame of the same kind on the same site is no assist target (BLD-005-B3)
		const P::Rect nb = r->Rect(def, bx, bz, facing), np = r->PlaceRect(def, bx, bz, facing);
		const int ally = teamHandler.AllyTeam(team);
		for (const CUnit* u : UnitsNear(np)) {
			if (u->isDead || u->allyteam == ally || !r->StructureOnSite(*u)) continue;
			if (P::SiteClash(nb, np, r->UnitRect(*u), r->UnitPlaceRect(*u))) { occ = u; break; }
		}
	}
	if (occ == nullptr) return false;
	r->RefuseStart(team, builder, def, x, z, occ->id);
	return true;
}

} // namespace KT1::PlacementImpl

namespace KT1 {
void Placement::SetPoints(const std::vector<Core::Placement::Deposit>& points, float cell) {
	if (PlacementImpl::PlacementRule* r = PlacementImpl::PlacementRule::Live()) r->TakePoints(points, cell);
}
void Placement::GetPoints(std::vector<Core::Placement::Deposit>& points, float& cell) {
	const PlacementImpl::PlacementRule* r = PlacementImpl::PlacementRule::Live();
	if (r != nullptr) r->GivePoints(points, cell);
}
void Placement::PaysFeatureEnergy(bool on) {
	if (PlacementImpl::PlacementRule* r = PlacementImpl::PlacementRule::Live()) r->TakePays(on);
}
void Placement::DropRecords() {
	if (PlacementImpl::PlacementRule* r = PlacementImpl::PlacementRule::Live()) r->DropRecords();
}
const CUnit* Placement::SharedFrame(int def, int team, float x, float z, int facing) {
	const auto* r = PlacementImpl::PlacementRule::Live();
	return r != nullptr ? r->SharedFrame(def, team, x, z, facing) : nullptr;
}
bool Placement::SiteRefused(int def, float x, float z, int facing) { return PlacementImpl::SiteRefused(def, x, z, facing); }
const char* Placement::GroundRefusal(int def, float x, float z, int facing) {
	const auto* r = PlacementImpl::PlacementRule::Live();
	return Core::Placement::ReasonText(r != nullptr ? r->Ground(def, x, z, facing) : Core::Placement::Reason::NONE);
}
bool Placement::StartBlocked(int def, int builder, int team, float x, float z, int facing) {
	return PlacementImpl::StartBlocked(def, builder, team, x, z, facing);
}
void Placement::StepAside(const CUnit& factory, int def, float x, float z) {
	if (PlacementImpl::PlacementRule* r = PlacementImpl::PlacementRule::Live()) r->StepAside(factory, def, x, z);
}
bool Placement::PadHeld(const CUnit& factory, int def, float x, float z) {
	const PlacementImpl::PlacementRule* r = PlacementImpl::PlacementRule::Live();
	return r != nullptr && r->PadHeld(factory, def, x, z);
}
bool Placement::ClearsSite(int def, int builder, int team, float x, float z, int facing, CFeature*& next) {
	return PlacementImpl::ClearsSite(def, builder, team, x, z, facing, next);
}
bool Placement::SiteSkirt(int def, float x, float z, int facing, float& x1, float& z1, float& x2, float& z2) {
	const auto* r = PlacementImpl::PlacementRule::Live();
	if (r == nullptr || !r->IsStructure(def)) return false;
	const Core::Placement::Rect s = r->PlaceRect(def, x, z, facing);
	x1 = s.x1; z1 = s.z1; x2 = s.x2; z2 = s.z2;
	return true;
}
bool Placement::StandSpot(int def, float x, float z, int facing, float cx, float cz, float hx, float hz, float bx, float bz,
	const std::function<bool(float, float)>& isFree, float& outX, float& outZ) {
	Core::Placement::Rect skirt;
	if (!SiteSkirt(def, x, z, facing, skirt.x1, skirt.z1, skirt.x2, skirt.z2)) return false;
	// the original: the skirt grown by one cell (one square here), rings of one cell, at most 900 cells checked
	return Core::Placement::StandSpot(skirt, SQUARE_SIZE, Core::Placement::Half{hx, hz}, cx, cz, bx, bz, SQUARE_SIZE, 900,
		isFree, outX, outZ);
}
const ::Command* Placement::OverQueuedSite(int def, float x, float z, int facing, int team, const std::function<bool(int)>& skip) {
	const PlacementImpl::PlacementRule* r = PlacementImpl::PlacementRule::Live();
	return r != nullptr ? r->QueuedOver(def, x, z, facing, team, skip) : nullptr;
}


KT1_REGISTER_SYSTEM(Placement, 2400, PlacementImpl::PlacementRule)
} // namespace KT1
