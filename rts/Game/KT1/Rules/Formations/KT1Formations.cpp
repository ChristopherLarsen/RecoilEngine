/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Formations (version 3; LUA-FREE S15). Formation moves (REQ FRM-001 to FRM-004) and group guard rings (REQ FRM-005 R3).
//
// Replaces:   LuaRules/Gadgets/frm_formations.lua, frm_guard_rings.lua, ord_orders_handover.lua
// Switch:     mod option kt1_formations (default on)
// Config:     gamedata/kt1/formations.lua (the layout's values, its fixtures, the guard values)
// Timer:      KT1::Formations
// Place:      the H07 passes "Formations" (layer 0) and "Group guard rings" (layer 3)
// Lua:        Spring.KT1.Formations (FormationsLua.cpp), tests
// Synced:     yes; saved (Persist::Saved)
//
// A formation move is the order CMD_FORMATION (destination, facing, kind, travel, order) given to every unit of a group in one frame: it
// becomes one order a unit, to its slot. Layout, roles and the hold's decisions are Core/Formations.
//
// Differences from the Lua: every guard of a unit has its place in that unit's guard formation (GuardFrame), which goes to the order turn ten times a second (Orders::Internal::SetRing).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "Game/KT1/Prof/FlightHooks.h"
#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/GroupOrder.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/OrderGeom/FormationCentres.h"
#include "Game/KT1/Core/OrderGeom/PlayersOrder.h"
#include "Game/KT1/Core/Orders/AiOrder.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Orders/PatrolStart.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Host/StepCosts.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Formations/FormationsRule.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Lua/LuaParser.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/MoveTypes/SupComAirMoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"   // 03-023: the priority facts of a capped member
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/MathConstants.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/SupComSimSwitch.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace F = Core::Formations;

namespace {

using Num = F::Num;

constexpr const char* NAME = "Formations";
constexpr const char* MOVES = "Formations";
constexpr const char* RINGS = "Group guard rings";
constexpr int RING_LAYER = 3;               // DESIGN: the gadget's layer
constexpr int32_t CMD_FORMATION = 39410;    // DESIGN (frm_layout.lua): its order
constexpr float MU = 8;                     // DESIGN: elmos a map unit
constexpr float LAG_S = 0.2f;               // DESIGN (frm_formations.lua)
constexpr int32_t NO_RETRY = 10;            // DESIGN (frm_formations.lua): a unit sent to the destination does not try its slot
constexpr size_t QUEUE_LOOK = 8;            // DESIGN: orders looked at for the guard, its own steps ahead of it
constexpr float GUARD_STEP_S = 0.1f;        // PARITY: the original's tick
constexpr char SPEED_KEY[] = "maxWantedSpeed";   // DESIGN: the move type's member (engine fact)

std::string Custom(const UnitDef& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it != def.customParams.end() ? it->second : std::string();
}
F::Role RoleOf(const std::string& s) {
	if (s == "front") return F::Role::Front;
	if (s == "artillery") return F::Role::Artillery;
	return s == "support" ? F::Role::Support : F::Role::Other;
}
bool Bomber(const UnitDef& def) {
	if (DefParams::Is(def, "bomber", "1")) return true;
	const std::string code = DefParams::Text(def, "eco_code");
	return code.find("-BOMB-") != std::string::npos || code.find("-HBOMB-") != std::string::npos;
}
std::optional<int32_t> TierOf(const UnitDef& def) {
	for (const char* key : {"tier", "eco_tier", "techlevel"})
		if (const auto n = DefParams::Num(def, key)) return static_cast<int32_t>(*n);
	const std::string code = DefParams::Text(def, "eco_code");
	if (code.size() > 1 && code[0] == 'T' && code[1] >= '0' && code[1] <= '9') return code[1] - '0';
	return std::nullopt;
}
// FRM-001 v10: gated-in air is normalised (Core::Formations::AirFootprint); all else keeps frm_footprint / xsize
Num Footprint(const UnitDef& def) {
	const std::string s = Custom(def, "frm_footprint");
	const Num fallback = s.empty() ? static_cast<Num>(def.xsize) : std::strtof(s.c_str(), nullptr);
	if (!def.IsAirUnit()) return fallback;
	const bool bomber = Bomber(def);
	const bool gunship = !bomber && (DefParams::Is(def, "gunship", "1") || DefParams::Text(def, "eco_code").find("-AIR-GUN-") != std::string::npos);
	const bool transport = DefParams::Is(def, "air_transport", "1") || def.IsTransportUnit() || def.transportCapacity > 0;
	const std::optional<int32_t> tier = TierOf(def);
	const bool excluded = (tier && *tier >= 4) || DefParams::Is(def, "icon_tier", "X") || def.speed <= 0 || def.IsBuildingUnit() || (transport && !gunship);
	const int32_t tech = tier ? std::clamp(*tier, 1, 3) : 0;
	return F::AirFootprint(bomber, gunship, tech, excluded, fallback);
}
// a formation move's own: a ground unit or ship has the width of its path class
// PARITY:faf-re RUnitBlueprint.cpp:595-600, RRuleGameRules.cpp:1240-1264: the nearest of lua/footprints.lua, which the path classes are
// made after, stands in for the unit's own; categorizeUnits.lua:355 reads that one. A guard's ring keeps the own (formations.lua:757)
Num MoveFootprint(const UnitDef& def) {
	const MoveDef* path = def.IsGroundUnit() ? moveDefHandler.GetMoveDefByPathType(def.pathType) : nullptr;   // a building has no path class
	return path != nullptr ? static_cast<Num>(path->xsize) : Footprint(def);
}
// what a slot can be given
bool Positional(int32_t cmd) { return cmd == CMD_MOVE || cmd == CMD_FIGHT || cmd == CMD_PATROL || cmd == Core::Orders::CUSTOM_AMOVE || cmd == Core::Orders::CUSTOM_GUARD_GROUND; }
// player orders that end a member's hold (state toggles keep it). 11-049: a plain attack keeps it (FormAttack); only
// an area attack ends it
bool Ends(int32_t cmd) {
	switch (cmd) {
		case CMD_STOP: case CMD_AREA_ATTACK: case CMD_GUARD: case CMD_REPAIR: case CMD_RECLAIM: case CMD_RESURRECT:
		case CMD_CAPTURE: case CMD_LOAD_UNITS: case CMD_LOAD_ONTO: case CMD_UNLOAD_UNITS: case CMD_UNLOAD_UNIT: case CMD_MANUALFIRE:
		case CMD_RESTORE: return true;
		default: return Positional(cmd) || cmd < 0;
	}
}
float Height(float x, float z) { return CGround::GetHeightReal(x, z, true); }
// MoveCtrl.SetGroundMoveTypeData(u, "maxWantedSpeed", speed), or the SupCom aircraft's wanted speed (MOV-012 v7):
// false for any other move type
// 03-023: the move type's formation facts belong to the hold; a unit that leaves it (or is uncapped) forgets them
void ClearFormationPriority(int32_t id) {
	if (CUnit* u = Doors::Unit(id)) {
		if (CSupComGroundMoveType* mover = dynamic_cast<CSupComGroundMoveType*>(u->moveType)) mover->SetFormationPriority(0, 0, 0, 0.0f);
	}
}
// MoveCtrl.SetGroundMoveTypeData(u, "maxWantedSpeed", speed) for a ground mover; any other move type takes
// the base setter instead (FRM-002 v2: SupCom/Hover air movers honour maxWantedSpeed), likewise over GAME_SPEED
bool SetSpeed(CUnit& u, float speed) {
	if (CGroundMoveType* ground = dynamic_cast<CGroundMoveType*>(u.moveType)) {
		float value = speed;
		ground->SetMemberValue(spring::LiteHash(SPEED_KEY, sizeof(SPEED_KEY) - 1, 0), &value);   // KT1 lint: allow direct-write a rule without a check mode
		return true;
	}
	if (u.moveType == nullptr) return false;
	u.moveType->SetWantedMaxSpeed(speed / GAME_SPEED);
	return true;
}
// on the map and passable for the def (Spring.TestMoveOrder, terrain only)
bool CanStand(const UnitDef& def, float x, float z) {
	if (x < 0 || z < 0 || x > static_cast<float>(mapDims.mapx * SQUARE_SIZE) || z > static_cast<float>(mapDims.mapy * SQUARE_SIZE)) return false;
	if (def.canfly) return true;   // 03-040/03-035: a flier has no MoveDef (pathType -1); on the map, its slot stands (as the HUD preview)
	if (def.pathType == -1u) return false;
	const MoveDef* md = moveDefHandler.GetMoveDefByPathType(def.pathType);
	if (md == nullptr) return !def.IsImmobileUnit();
	const float3 pos(x, Height(x, z), z);
	MoveTypes::CheckCollisionQuery query(md, pos);
	return md->TestMoveSquare(query, pos, ZeroVector, true, false, true);
}
int32_t Live(const CCommandQueue& q) {   // of the first two: the unit's own orders
	int32_t n = 0;
	for (size_t i = 0; i < std::min<size_t>(q.size(), 2); ++i) n += q.at(i).IsInternalOrder() ? 0 : 1;   // DESIGN: two looked at
	return n;
}
bool OwnKind(int32_t cmd, const F::HoldRecord& m) {
	if (m.order == CMD_PATROL && cmd == CMD_FIGHT) return true;   // a patrol runs each leg as a fight order to its point
	return F::FirstIsOwn(cmd, static_cast<int32_t>(m.order), CMD_MOVE, Core::Orders::CUSTOM_WAYPOINT, CMD_FIGHT, Core::Orders::CUSTOM_AMOVE, CMD_ATTACK);
}
// a slot's order in a unit's queue: its command goes to the slot, also where the game rewrote its point (RunsSlot; OR10: the queued
// point lies a few elmos off the slot, and an exact compare gave the queued second move the running one's hold)
bool IsSlotOrder(const Command& c, const F::HoldRecord& m) {
	return c.GetNumParams() >= 3 && c.GetID() != CMD_ATTACK && F::RunsSlot(OwnKind(c.GetID(), m), c.GetParam(0), c.GetParam(2), m, MU);   // DESIGN: x, y, z
}
auto InQueue(const CUnit& u) {
	return [&q = Doors::Queue(u)](const F::HoldRecord& m) {
		return std::any_of(q.begin(), q.end(), [&m](const Command& c) { return IsSlotOrder(c, m); });
	};
}
// the hold's slot order is still to be done, also where the game rewrote its point
bool OnSlotOrder(int32_t cmd, float x, float z, const F::HoldRecord& m) {
	return F::RunsSlot(cmd != CMD_ATTACK && OwnKind(cmd, m), x, z, m, MU);
}
bool SlotToDo(const CUnit& u, const F::HoldRecord& m) {
	const CCommandQueue& q = Doors::Queue(u);
	return std::any_of(q.begin(), q.end(), [&m](const Command& c) {
		return c.GetNumParams() >= 3 && OnSlotOrder(c.GetID(), c.GetParam(0), c.GetParam(2), m);   // DESIGN: x, y, z
	});
}
// the unit is on the hold's slot order now
bool OnFront(const CCommandQueue& q, const F::HoldRecord& m) {
	return !q.empty() && q.front().GetNumParams() >= 3 && OnSlotOrder(q.front().GetID(), q.front().GetParam(0), q.front().GetParam(2), m);   // DESIGN: x, y, z
}
bool OnFront(const CUnit& u, const F::HoldRecord& m) { return OnFront(Doors::Queue(u), m); }
// the hold whose slot order the unit is on now: its own, or a queued one that is not its own yet; null: another order.
// `S` and `H`: the state and its hold, both const or neither
template<class S, class H> H* OnNow(S& state, const CUnit& u, H* held) {
	if (held != nullptr && OnFront(u, *held)) return held;
	const auto n = state.next.find(u.id);
	if (n == state.next.end()) return nullptr;
	const auto m = std::find_if(n->second.begin(), n->second.end(), [&u](const F::HoldRecord& r) { return OnFront(u, r); });
	return m != n->second.end() ? &*m : nullptr;
}
void Hold(int32_t unit, bool on) {
	if (CUnit* u = Doors::Unit(unit)) Doors::Param(*u, "frm_hold", on ? 1.0f : 0.0f, Doors::ALLIED);
}

// ---- config

std::vector<F::StepPoint> Steps(const LuaTable& t) {
	std::vector<F::StepPoint> out;
	for (int i = 1; i <= t.GetLength(); ++i) out.push_back({t.SubTable(i).GetFloat(1, 0), t.SubTable(i).GetFloat(2, 0)});   // DESIGN: columns
	return out;
}
std::vector<F::LandBlockRow> Land(const LuaTable& t) {
	std::vector<F::LandBlockRow> out;
	for (int i = 1; i <= t.GetLength(); ++i) out.push_back({t.SubTable(i).GetFloat(1, 0), t.SubTable(i).GetInt(2, 0)});   // DESIGN: columns
	return out;
}
std::vector<int32_t> Widths(const LuaTable& t) {
	std::vector<int32_t> out;
	for (int i = 1; i <= t.GetLength(); ++i) out.push_back(t.GetInt(i, 0));
	return out;
}
std::vector<F::NavalBlockRow> Naval(const LuaTable& t) {
	std::vector<F::NavalBlockRow> out;
	for (int i = 1; i <= t.GetLength(); ++i) {
		const LuaTable r = t.SubTable(i);
		out.push_back({r.GetFloat(1, 0), r.GetFloat(2, 0), r.GetInt(3, 0), r.GetInt(4, 0)});   // DESIGN: columns
	}
	return out;
}
// gamedata/frm_values.lua's frm (the rank width as its table)
Formations::Layout ReadLayout(const LuaTable& t) {
	constexpr float SEPARATION = 2.28f;      // DESIGN (03-046): near the layout's own 2.25
	Formations::Layout out;
	F::LayoutValues& v = out.values;
	v.spacingExtra = t.GetFloat("spacing_extra", 0);
	v.airChevronStep = t.GetFloat("air_chevron_step", v.airChevronStep);                 // FRM-001 v10 section 2
	v.airChevronColumnOffset = t.GetFloat("air_chevron_column", v.airChevronColumnOffset);
	v.airChevronRowFactor = t.GetFloat("air_chevron_row", v.airChevronRowFactor);
	v.airChevronLengthFactor = t.GetFloat("air_chevron_length", v.airChevronLengthFactor);
	const LuaTable attackAir = t.SubTable("air_attack_thresholds");
	if (attackAir.IsValid() && attackAir.GetLength() > 0) {
		v.airAttackThresholds.clear();
		for (int i = 1; i <= attackAir.GetLength(); ++i) v.airAttackThresholds.push_back(attackAir.GetFloat(i, 0));
	}
	const LuaTable growthAir = t.SubTable("air_growth_thresholds");
	if (growthAir.IsValid() && growthAir.GetLength() > 0) {
		v.airGrowthThresholds.clear();
		for (int i = 1; i <= growthAir.GetLength(); ++i) v.airGrowthThresholds.push_back(growthAir.GetFloat(i, 0));
	}
	v.guardShieldHalfShare = t.GetFloat("guard_shield_half", v.guardShieldHalfShare);
	v.guardShieldThirdShare = t.GetFloat("guard_shield_third", v.guardShieldThirdShare);
	v.guardShieldPoolOffset = t.GetFloat("guard_shield_pool", v.guardShieldPoolOffset);
	v.guardShieldStepEpsilon = t.GetFloat("guard_shield_epsilon", v.guardShieldStepEpsilon);
	const LuaTable speed = t.SubTable("speed");                 // FRM-001 v8 R11 to R14; 1, 1, 1 without it
	v.speed.paceFactor = speed.GetFloat("pace_factor", 1);
	v.speed.aheadShare = speed.GetFloat("ahead_share", 1);
	v.speed.waitingShare = speed.GetFloat("waiting_share", 1);
	v.speed.backupPeakShare = speed.GetFloat("backup_peak_share", 0);   // FRM-001 v9 R15; no back-up without them
	v.speed.backupDistance = speed.GetFloat("backup_distance", 0);
	v.speed.backupEndS = speed.GetFloat("backup_end_s", 0);
	v.hasRankGap = t.GetInt("has_rank_gap", 0) != 0;
	v.rankGap = t.GetFloat("rank_gap", 0);
	v.blockWidth = t.GetInt("block_width", 1);
	v.singleKindRankMax = t.GetInt("single_kind_rank_max", 0);
	const LuaTable ranks = t.SubTable("rank_width");
	for (int i = 1; i <= ranks.GetLength(); ++i) out.ranks.push_back({ranks.SubTable(i).GetFloat(1, 0), ranks.SubTable(i).GetFloat(2, 0)});   // DESIGN: columns
	const LuaTable row = t.SubTable("row");
	v.hasRow = row.IsValid();
	v.rowCount = row.GetInt("count", 0);
	const LuaTable slots = row.SubTable("slot_x");
	for (int i = 1; i <= slots.GetLength(); ++i) v.rowSlotX.push_back(slots.GetFloat(i, 0));
	v.rowSteps = Steps(row.SubTable("steps"));
	const LuaTable blocks = t.SubTable("blocks");
	v.hasBlocks = blocks.IsValid();
	v.separation = blocks.GetFloat("separation", v.separation);   // FRM-001 v10: 2.28 by default (section 2)
	const LuaTable land = blocks.SubTable("land");
	v.hasLand = land.IsValid();
	v.landSteps = Steps(land.SubTable("steps"));
	v.landA = Land(land.SubTable("A"));
	v.landB = Land(land.SubTable("B"));
	const LuaTable naval = blocks.SubTable("naval");
	v.hasNaval = naval.IsValid();
	v.navalSeparation = naval.GetFloat("separation", v.navalSeparation);
	v.navalStepFraction = naval.GetFloat("step_fraction", v.navalStepFraction);   // FRM-001 v10 section 2 defaults
	v.navalStepAbsolute = naval.GetFloat("step_absolute", v.navalStepAbsolute);
	v.navalLineBreak = naval.GetFloat("line_break", v.navalLineBreak);
	v.navalA = Naval(naval.SubTable("A"));
	v.navalB = Naval(naval.SubTable("B"));
	const LuaTable air = t.SubTable("air");   // FRM-001 v10: absent table, hasAir false, the older layouts
	v.air.hasAir = air.IsValid();
	v.air.halfStep = air.GetFloat("half_step", v.air.halfStep);
	v.air.rowStep = air.GetFloat("row_step", v.air.rowStep);
	v.air.depthStep = air.GetFloat("depth_step", v.air.depthStep);
	v.air.blockStep = air.GetFloat("block_step", v.air.blockStep);
	v.air.stratFactor = air.GetFloat("strat_factor", v.air.stratFactor);
	v.air.gridFraction = air.GetFloat("grid_fraction", v.air.gridFraction);
	v.air.gridAbsolute = air.GetFloat("grid_absolute", v.air.gridAbsolute);
	v.air.chevronSize = air.GetInt("chevron_size", v.air.chevronSize);
	v.air.stratWideOver = air.GetInt("strat_wide_over", v.air.stratWideOver);
	v.air.attackWidths = Widths(air.SubTable("attack_widths"));
	v.air.growthWidths = Widths(air.SubTable("growth_widths"));
	return out;
}

} // namespace

Formations::Formations() : Rule({NAME, 3, true, "LuaRules/Gadgets/frm_formations.lua, frm_guard_rings.lua, ord_orders_handover.lua", true, false, false, Core::Registry::Persist::Saved}) {}   // DESIGN: version 3

Formations* Formations::Find() {
	static constinit Registry::Kept kept{NAME};
	Rule* r = kept.Get();
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Formations*>(r) : nullptr;
}

void Formations::LoadConfig(const LuaTable& t) {
	layouts.clear();
	layouts[""] = ReadLayout(t.SubTable("frm"));
	const LuaTable fixtures = t.SubTable("fixtures");
	for (int i = 1; i <= fixtures.GetLength(); ++i) layouts[fixtures.SubTable(i).GetString("name", "")] = ReadLayout(fixtures.SubTable(i).SubTable("frm"));
	const LuaTable g = t.SubTable("guard");
	hasGuard = true;   // Q-FRM: the ring is on; a data table overrides the built values
	guard = {};
	if (!g.IsValid()) return;
	guard.firstRing = g.GetInt("first_ring", guard.firstRing);
	guard.ringPlaces = g.GetInt("ring_places", guard.ringPlaces);
	guard.squeeze = g.GetFloat("squeeze", guard.squeeze);
	guard.spacingExtra = g.GetFloat("spacing_extra", guard.spacingExtra);
	guard.shieldHalfShare = g.GetFloat("shield_half_share", guard.shieldHalfShare);
	guard.shieldThirdShare = g.GetFloat("shield_third_share", guard.shieldThirdShare);
	guard.shieldPoolOffset = g.GetFloat("shield_pool_offset", guard.shieldPoolOffset);
	guard.shieldStepEpsilon = g.GetFloat("shield_step_epsilon", guard.shieldStepEpsilon);
}

void Formations::Start() {
	ReadLeaderSwitch();
	CTimeProfiler::RegisterTimer("KT1::Formations");
	infos.assign(unitDefHandler->NumUnitDefs() + 1, {});
	for (unsigned id = 1; id <= unitDefHandler->NumUnitDefs(); ++id) {
		const UnitDef* def = unitDefHandler->GetUnitDefByID(static_cast<int>(id));
		if (def == nullptr) continue;
		Info& i = infos[id];
		const std::string role = Custom(*def, "frm_role");
		i.member.def = static_cast<int32_t>(id);
		i.member.role = role.empty() ? (def->NumWeapons() > 0 ? F::Role::Front : F::Role::Support) : RoleOf(role);
		i.member.missile = Custom(*def, "frm_missile") == "1";
		i.member.fly = def->canfly;
		i.member.stratBomber = Custom(*def, "frm_strat_bomber") == "1";
		const std::string airPriority = Custom(*def, "frm_air_priority");
		i.member.airPriority = airPriority.empty() ? 8 : std::max(0, std::min(8, std::atoi(airPriority.c_str())));
		// FRM-001 v10; 03-049: with no frm_shield / frm_antiair the flags come from the def itself, so AA and mobile
		// shields get their own formation categories (shields spread in the block) without per-def data
		const std::string shield = Custom(*def, "frm_shield");
		i.member.shield = shield.empty() ? Custom(*def, "shd_kind") == "bubble" : shield == "1";   // MO4 (PARITY:categorizeUnits.lua:5, 11): a unit with a shield of its own fights in front
		const std::string antiAir = Custom(*def, "frm_antiair");
		if (antiAir.empty()) {
			std::vector<uint32_t> masks;
			for (unsigned n = 0; n < def->NumWeapons(); ++n)
				masks.push_back(static_cast<uint32_t>(def->GetWeapon(n).onlyTargetCat));
			i.member.antiAir = F::AntiAirByWeapons(masks, CCategoryHandler::Instance()->GetCategory("AIR"));
			if (i.member.antiAir && def->canfly && airPriority.empty()) i.member.airPriority = 0;   // interceptors lead
		} else {
			i.member.antiAir = antiAir == "1";
		}
		i.member.intel = F::IntelByParams(Custom(*def, "frm_intel"), Custom(*def, "frm_backup"), def->canfly);
		i.member.footprint = MoveFootprint(*def);
		i.member.speed = def->speed;
		const std::string submarine = Custom(*def, "supcom_submarine");
		i.member.sub = !submarine.empty() && submarine != "0";
		const std::string ship = Custom(*def, "frm_ship");
		i.member.ship = ship.empty() ? '\0' : ship[0];
		i.member.water = F::StandsWithShips(def->minWaterDepth, i.member.ship);
		// PARITY:categorizeUnits.lua:10-11, 52-75: a commander stands with the third tier, the shield generators have no order
		if (!i.member.fly && !i.member.water && !i.member.sub && !i.member.shield)
			i.member.tier = DefParams::Is(*def, "command_unit", "1") ? 3 : std::clamp(TierOf(*def).value_or(1), 1, 4);
		// PARITY:categorizeUnits.lua:119-149: experimentals, engineers and the remainder are one group each, the other kinds one per tier
		if (i.member.fly && i.member.airPriority != 1 && i.member.airPriority < 7) i.member.tier = std::clamp(TierOf(*def).value_or(1), 1, 3);
		i.mobile = def->speed > 0;
		i.fly = def->canfly;
		i.turnRate = def->turnRate;
		i.backs = Custom(*def, "frm_backup") != "0";   // FRM-001 v9 X4 (open): a def may opt out of causing the back-up (a scout did not)
	}
}

void Formations::Save(Core::Registry::Writer& w) const {
	F::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool Formations::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != F::SAVE_VERSION && version != F::SAVE_VERSION_NO_LAID && version != F::SAVE_VERSION_NO_LATER && version != F::SAVE_VERSION_NO_REACH && version != F::SAVE_VERSION_NO_FORMS && version != F::SAVE_VERSION_NO_ROWS && version != F::SAVE_VERSION_NO_AIM && version != F::SAVE_VERSION_NO_LEAD && version != F::SAVE_VERSION_NO_NEXT) return false;
	Core::Registry::WalkIn a(r, version);
	state.next.clear();
	state.leads.clear();
	state.follow.clear();
	state.aims.clear();
	state.forms.clear();
	if (version == F::SAVE_VERSION_NO_NEXT) state.WalkNoNext(a);
	else if (version == F::SAVE_VERSION_NO_LEAD) state.WalkNoLead(a);
	else if (version == F::SAVE_VERSION_NO_AIM) state.WalkNoAim(a);
	else if (version <= F::SAVE_VERSION_NO_FORMS) state.WalkNoForms(a);
	else a(state);
	state.guards.clear();
	return a.Ok();
}

void Formations::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({MOVES, 0, {"GameFrame", "AllowCommand", "UnitCommand", "UnitGiven", "UnitDestroyed"}});
	out.push_back({RINGS, RING_LAYER, {"GameFrame", "UnitDestroyed"}});
}

void Formations::UseFixture(const std::string& name) { layout = layouts.count(name) > 0 ? name : std::string(); }

const Formations::Info& Formations::InfoOf(const CUnit& u) const { return infos[u.unitDef->id]; }

// Only immutable definition facts. No live unit positions or orders cross into the HUD.
bool Formations::PreviewMember(int32_t def, F::Member& member) const {
	if (def <= 0 || static_cast<size_t>(def) >= infos.size() || infos[def].member.def != def) return false;
	member = infos[def].member;
	return true;
}

// FRM-005 v1: group from the hold (absent: -1, no lane); attacking from HaveTarget (Core predicate)
bool Formations::ShareLane(const CUnit& a, const CUnit& b) const {
	const auto groupOf = [this](const CUnit& u) {
		const auto it = state.held.find(u.id);
		return it != state.held.end() ? it->second.group : -1;
	};
	return F::SameFormationLayer(groupOf(a), groupOf(b), a.HaveTarget(), b.HaveTarget());
}

// MO2b
bool Formations::WaitsForRow(const CUnit& u) const {
	if (pending.unit == u.id) {
		F::HoldRecord given;
		given.x = pending.x;
		given.z = pending.z;
		given.order = pending.order;
		if (OnFront(u, given)) return pending.startRow > 0;
	}
	const auto h = state.held.find(u.id);
	const F::HoldRecord* held = h != state.held.end() ? &h->second : nullptr;
	const F::HoldRecord* now = OnNow(state, u, held);
	return now != nullptr && now->start.Waits();
}

void Formations::Give(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options) {
	issuing = true;
	Doors::Order(u, cmd, params, options);
	issuing = false;
}

// march-speed 2026-12-22: the same order from a braced list. Off (the default): the vector the old call built, then the old
// path. On (SupComGiveNoAlloc): the list goes straight into the command, no vector. The command given is the same.
void Formations::Give(CUnit& u, int32_t cmd, std::initializer_list<float> params, int32_t options) {
	if (giveNoAlloc < 0) giveNoAlloc = SupComSimSwitch::Get("SupComGiveNoAlloc", false) ? 1 : 0;
	if (giveNoAlloc == 0) {
		Give(u, cmd, std::vector<float>(params), options);
		return;
	}
	issuing = true;
	Doors::OrderList(u, cmd, params, options);
	issuing = false;
}

// UI-153 v11 R25: a player-given patrol adds the start as a patrol point. The command AI now adds it only to player-given
// orders, and the formation gives the player's group orders from synced code, so the start is added here with the player
// rule (ORD-004 v11 R16): none when the queue already holds a patrol (shift), else where the unit stands at order time.
// Returns whether a start was given (the patrol point itself is then queued after it).
bool Formations::PatrolStart(CUnit& u, bool shift) {
	const CCommandQueue& q = u.commandAI->commandQue;
	if (shift && Core::Orders::QueueEndsInPatrol(!q.empty(), !q.empty() && q.back().GetID() == CMD_PATROL)) return false;   // DS-000016
	const float3 at = u.commandAI->KT1PatrolAnchor(shift);   // R16, L20179 parity: here, or with shift the queue's tail
	Give(u, CMD_PATROL, {at.x, at.y, at.z}, shift ? SHIFT_KEY : 0);
	return true;
}

void Formations::Uncap(int32_t unit, F::HoldRecord& m) {
	CUnit* u = Doors::Unit(unit);
	if (u != nullptr) {
		if (CGroundMoveType* ground = dynamic_cast<CGroundMoveType*>(u->moveType)) ground->KT1StopBackup();
	}
	if (m.capped && u != nullptr) SetSpeed(*u, InfoOf(*u).member.speed);
	m.capped = m.capPending = false;
	ClearFormationPriority(unit);
}

void Formations::EndHold(int32_t unit) {
	const auto it = state.held.find(unit);
	if (it == state.held.end()) return;
	Uncap(unit, it->second);
	ReleaseFollower(unit);
	state.DropHold(unit);
	Hold(unit, false);
}

void Formations::Advance(const CUnit& u) {
	if (state.NextDue(u.id, InQueue(u)) == nullptr) return;
	if (const auto old = state.held.find(u.id); old != state.held.end()) Uncap(u.id, old->second);
	state.TakeNext(u.id);
	Hold(u.id, true);
}

// ORD-004 v13 R10: one patrol for a group, no formation (see Move). Returns a slot per unit at the patrol point.
std::vector<F::Slot> Formations::PatrolGroup(const std::vector<F::Member>& members, const MoveOrder& o) {
	float cx = 0.0f, cz = 0.0f;
	for (const F::Member& m : members) { cx += static_cast<float>(m.x); cz += static_cast<float>(m.z); }
	cx /= static_cast<float>(members.size());
	cz /= static_cast<float>(members.size());
	std::vector<F::Slot> slots;
	auto& centres = Core::OrderGeom::FormationCentres::Shared();   // UI-153 R27: the group's patrol legs draw as one line
	const Core::OrderGeom::FormationCentres::Answer answer(centres);
	const auto endsInPatrol = [](const auto& q) { return Core::Orders::QueueEndsInPatrol(!q.empty(), !q.empty() && q.back().GetID() == CMD_PATROL); };
	bool anyPatrol = false;   // DS-000016: the original detects a queued patrol over the whole selection
	for (const F::Member& m : members) {
		const CUnit* v = Doors::Unit(m.id);
		if (v != nullptr && endsInPatrol(v->commandAI->commandQue)) anyPatrol = true;
	}
	for (const F::Member& m : members) {
		CUnit* u = Doors::Unit(m.id);
		if (u == nullptr) continue;
		if (o.shift) Advance(*u);
		const auto hold = state.held.find(m.id);   // leaves any earlier formation; a queued patrol only once it is next (Rest)
		if (hold != state.held.end() && !F::QueuedBehind(o.shift, SlotToDo(*u, hold->second), false)) EndHold(m.id);
		const CCommandQueue& q = u->commandAI->commandQue;
		const bool addsStart = Core::Orders::GroupPatrolAddsStart(o.shift, anyPatrol, endsInPatrol(q));
		bool started = false;
		if (addsStart) {   // R16: the start, here shared by the group
			const float3 tail = u->commandAI->KT1PatrolAnchor(o.shift);   // L20179 parity: with shift the queue's tail
			const bool queued = tail != u->pos;
			if (!queued) centres.Note(m.id, cx, cz, cx, cz, o.shift);   // UI-153 R27: only a shared start is a centre
			Give(*u, CMD_PATROL, queued ? std::vector<float>{tail.x, tail.y, tail.z} : std::vector<float>{cx, Height(cx, cz), cz},
			     o.shift ? SHIFT_KEY : 0);
			started = true;
			u = Doors::Unit(m.id);
			if (u == nullptr) continue;
		}
		centres.Note(m.id, static_cast<float>(o.x), static_cast<float>(o.z), static_cast<float>(o.x), static_cast<float>(o.z), o.shift || started);
		Give(*u, CMD_PATROL, {o.x, Height(o.x, o.z), o.z}, (o.shift || started) ? SHIFT_KEY : 0);
		F::Slot s;
		s.id = m.id;
		s.x = o.x;
		s.z = o.z;
		slots.push_back(s);
	}
	state.DropEmptyGroups();
	return slots;
}

// ------------------------------------------------------------------ the move

std::vector<F::Slot> Formations::Move(const std::vector<int32_t>& units, const MoveOrder& o, F::Batch* lay) {
	Flight::Order(units.size());
	const int32_t order = Positional(o.order) ? o.order : CMD_MOVE;
	const Num layX = o.hasOrigin ? o.originX : o.x, layZ = o.hasOrigin ? o.originZ : o.z;   // DS-000095
	const StepCosts::Slice timeMove(StepCosts::MMove);   // [KT1Move]: timing only, when the step trace is on
	std::vector<F::Member> members;
	{
		const StepCosts::Slice timeMembers(StepCosts::MMembers);
		std::unordered_set<int32_t> seen;   // the first occurrence of an id wins, as the scan of `members` did (was O(n^2))
		seen.reserve(units.size());
		members.reserve(units.size());
		for (const int32_t id : units) {
			const CUnit* u = Doors::Living(id);
			if (u == nullptr || u->GetTransporter() != nullptr || !InfoOf(*u).mobile) continue;
			if (!seen.insert(id).second) continue;
			F::Member m = InfoOf(*u).member;
			m.id = id;
			m.x = u->pos.x;
			m.z = u->pos.z;
			members.push_back(m);
		}
	}
	// ORD-004 v13 R10 (CG-07, case R): a group given one patrol does not keep formation. As the original's one IssuePatrol
	// over the whole selection, every unit gets the same route: the same patrol points, no slot offsets, no pace cap, no
	// hold. The start (R16 for one unit) is one shared point for the group, so the loop is one route and is drawn once.
	// DESIGN (PARITY-open): the original's group start is not captured; the group's centre at order time stands in for it.
	// FRM-006 R10 (FRM-A3): a patrol ordered in formation (a drag) keeps its slots at every point.
	const bool form = o.travel && members.size() > 1 && leaderOn;
	if (order == CMD_PATROL && members.size() > 1 && !form) return PatrolGroup(members, o);
	if (order == CMD_PATROL && form && !o.leg) return PatrolInFormation(members, o);
	const Layout& values = layouts[layout];
	const F::RankWidthFn rankWidth = [&values](int32_t n) { return F::RankWidthTable(values.ranks, n); };
	// Per layer, each layer's slowest top speed paces its own layer.
	Num groundSlowest = 0, airSlowest = 0;
	bool groundHas = false, airHas = false;
	for (const F::Member& m: members) {
		const CUnit* u = Doors::Living(m.id);
		if (u == nullptr || m.speed <= 0) continue;
		Num& layer = InfoOf(*u).fly ? airSlowest : groundSlowest;
		bool& has = InfoOf(*u).fly ? airHas : groundHas;
		if (!has || m.speed < layer) layer = m.speed;
		has = true;
	}
	std::vector<F::Slot> slots;
	Num faceX = 0, faceZ = 1;
	int32_t group = 0;
	// FRM-001 v10 (CAiFormationInstance::SetCoords): the centre alone moves. Every requested unit is already held
	// in one group (and no other held unit is of it), the normalised facing and the kind are unchanged and only the
	// centre differs, so the unit-to-slot assignment is kept and no plan is laid. Any other change lays a new plan.
	int32_t heldGroup = -1;
	bool oneGroup = !members.empty();
	if (o.shift) {   // DS-000128: a queued move never moves the slots of the move under way
		for (const F::Member& m : members) {
			const CUnit* u = Doors::Unit(m.id);
			if (u != nullptr && state.HoldRuns(m.id, InQueue(*u))) oneGroup = false;
		}
	}
	if (oneGroup) for (const F::Member& m : members) {
		const auto it = state.held.find(m.id);
		if (it == state.held.end() || it->second.group < 0) { oneGroup = false; break; }
		if (heldGroup < 0) heldGroup = it->second.group;
		else if (it->second.group != heldGroup) { oneGroup = false; break; }
	}
	if (oneGroup) {
		const auto git = state.groups.find(heldGroup);
		size_t heldCount = 0;
		for (const auto& kv : state.held) if (kv.second.group == heldGroup) ++heldCount;
		Num nfx = 0, nfz = 1;
		F::Facing(o.fx, o.fz, nfx, nfz);
		// PARITY:MOVE-ATK-2: a turn under 108 degrees keeps the assignment too, the template turned about the centre
		if (git != state.groups.end() && heldCount == members.size()
		    && F::KindOf(o.kind) == git->second.kind && !std::isnan(layX) && !std::isnan(layZ)
		    && (layX != git->second.cx || layZ != git->second.cz || nfx != git->second.fx || nfz != git->second.fz)
		    && (state.batches.empty() || !state.Starting(heldGroup))) {
			if (lay == nullptr) {
				if (!state.SetGroupPose(heldGroup, layX, layZ, nfx, nfz, MU)) heldGroup = 0;
			} else {
				heldGroup = state.CopyGroupPose(heldGroup, layX, layZ, nfx, nfz);
			}
		} else {
			heldGroup = 0;
		}
		if (heldGroup > 0) {
			F::Group& g = state.groups[heldGroup];
			Num dx = 0, dz = 0;   // the move itself is new, as on the plan path below
			F::RouteDirection(members, layX, layZ, dx, dz);
			g.dx = dx;
			g.dz = dz;
			g.speed = values.values.speed;
			g.orderFrame = gs->GetLuaSimFrame();
			g.backedUp = false;
			g.ids.clear();   // the loop below puts the members back, in slot order
			F::LeadState& lead = state.leads[heldGroup];   // FRM-006
			lead.form = form;
			lead.NewLeg();
			state.aims.erase(heldGroup);
			lead.follows = 0;                              // on its own now
			for (const F::Member& m : members) lead.priority.emplace(m.id, 0);
			std::vector<F::Member> ordered = members;
			std::sort(ordered.begin(), ordered.end(), [](const F::Member& a, const F::Member& b) { return a.id < b.id; });
			if (lay == nullptr) {
				state.LeaderNow(heldGroup, [](int32_t id) { return Doors::Living(id) != nullptr; });
			} else {
				std::vector<int32_t> ids;
				for (const F::Member& m : ordered) ids.push_back(m.id);
				state.LeadCopy(heldGroup, ids);
			}
			for (const F::Member& m : ordered) {
				const F::HoldRecord& h = state.held[m.id];
				F::Slot s;
				s.cat = F::CategoryOf(m);
				s.id = m.id;
				s.across = h.across;
				s.behind = h.behind;
				F::SlotWorld(g.cx, g.cz, g.fx, g.fz, g.rx, g.rz, s.across, s.behind, MU, s.x, s.z);
				s.front = s.behind == 0;
				s.startRow = h.start.row;
				slots.push_back(s);
			}
			faceX = g.fx;
			faceZ = g.fz;
			group = heldGroup;
		}
	}
	std::vector<int32_t> slotGroup(slots.size(), group);   // the group of each slot (03-035: one per layer)
	Num mergedSlowest = -1;                                   // 03-035: when the layers merge, both pace to this
	if (group == 0) {
		const StepCosts::Slice timePlan(StepCosts::MPlan);
		// 03-035 (CAiFormationInstance, FRM-002 v2): ground and air laid apart, each its own group and leader; on
		// overlap the air group follows the ground leader at the slower layer's speed
		F::LayerPlans lp;
		Num headX = 0, headZ = 0;   // the way the group faces now, for the pairing of units and slots
		for (const F::Member& m : members) {
			const CUnit* u = Doors::Unit(m.id);
			if (u == nullptr) continue;
			headX = headX + u->frontdir.x;
			headZ = headZ + u->frontdir.z;
		}
		F::PlanLayers(members, {layX, layZ, o.fx, o.fz, o.kind, MU, headX, headZ}, values.values, rankWidth, lp);
		Num dx = 0, dz = 0;
		F::RouteDirection(members, layX, layZ, dx, dz);
		const auto addLayer = [&](const F::Plan& plan, const F::LayerInfo& info, F::Layer layer) {
			const int32_t gid = state.NewGroup(dx, dz, values.values.speed, gs->GetLuaSimFrame(), info.leader, layer);
			F::Group& g = state.groups[gid];
			g.cx = layX;
			g.cz = layZ;
			g.fx = plan.fx;
			g.fz = plan.fz;
			g.rx = plan.rx;
			g.rz = plan.rz;
			g.kind = plan.kind;
			F::LeadState& lead = state.leads[gid];         // FRM-006
			lead.form = form;
			if (layer == F::Layer::Air && lp.merged) lead.follows = group;
			for (const F::Slot& s: plan.slots) {
				lead.priority[s.id] = s.leaderPriority;
				slots.push_back(s);
				slotGroup.push_back(gid);
			}
			faceX = plan.fx;
			faceZ = plan.fz;
			if (group == 0) group = gid;
		};
		if (lp.hasGround) addLayer(lp.ground, lp.groundInfo, F::Layer::Ground);
		if (lp.hasAir) addLayer(lp.air, lp.airInfo, F::Layer::Air);
		if (lp.merged) mergedSlowest = std::min(groundSlowest, airSlowest);
	}
	// UI-153 R27: the order lines draw each slot order at the move's centre, so the formation shares one line; a patrol's
	// start (R25) is drawn at the members' mean place
	auto& centres = Core::OrderGeom::FormationCentres::Shared();
	centres.Prune([](int id) { return Doors::Living(id) != nullptr; });
	const Core::OrderGeom::FormationCentres::Answer answer(centres);
	float meanX = 0.0f, meanZ = 0.0f;
	for (const F::Member& m : members) { meanX += static_cast<float>(m.x); meanZ += static_cast<float>(m.z); }
	if (!members.empty()) { meanX /= static_cast<float>(members.size()); meanZ /= static_cast<float>(members.size()); }
	F::StandMemory ground;   // kt1findplace 2: this order's own
	F::AssignedGrid assigned(MU * 4);   // the slots this move has handed out, for the spiral below (a grid: was a scan per probe)
	const F::MoveFacts facts{groundSlowest, airSlowest, mergedSlowest, faceX, faceZ, meanX, meanZ, static_cast<int32_t>(slots.size())};
	const StepCosts::Slice timeLoop(StepCosts::MLoop);
	if (lay != nullptr) {
		for (size_t si = 0; si < slots.size(); ++si) {
			if (CUnit* u = Doors::Unit(slots[si].id); u != nullptr) lay->plan.push_back(Place(*u, slots[si], slotGroup[si], o, assigned, ground));
		}
		// a leader goes first, so that its group has it from the first step on
		std::stable_partition(lay->plan.begin(), lay->plan.end(), [this](const F::Planned& p) { return state.groups[p.group].leader == p.slot.id; });
		lay->laid = true;
		lay->facts = facts;
		return slots;
	}
	for (size_t si = 0; si < slots.size(); ++si) {
		if (CUnit* u = Doors::Unit(slots[si].id); u != nullptr) GivePlace(Place(*u, slots[si], slotGroup[si], o, assigned, ground), facts, o);
	}
	state.DropEmptyGroups();
	return slots;
}

// where the unit goes: its slot, or a free place near it
F::Planned Formations::Place(CUnit& u, const F::Slot& s, int32_t group, const MoveOrder& o, F::AssignedGrid& assigned, F::StandMemory& ground) const {
	float px = s.x, pz = s.z;
	const bool fly = InfoOf(u).fly;
	bool fallback = false;
	if (fly) {   // air keeps its slot as it stands
		const StepCosts::Slice timeCan(StepCosts::MCan);
		fallback = !CanStand(*u.unitDef, px, pz);
	} else {   // FRM-001 v10 (CAiFormationInstance::FindSlotFor): blocked, or given to a unit before it: the first free cell round it
		const StepCosts::Slice timeFall(StepCosts::MFall);
		const int fast = Core::Move::matchSpeed.findPlace;
		const bool remember = (fast & Core::Move::FIND_REMEMBER) != 0 && u.unitDef->pathType != -1u;
		// CanStand looks at one square and the unit's path class, so inside the map the square's answer can be kept
		const F::FreeSlotFn canStand = [&](Num x, Num z) {
			const float fx = static_cast<float>(x), fz = static_cast<float>(z);
			const auto ask = [&] { return CanStand(*u.unitDef, fx, fz); };
			const bool inside = fx >= 0.0f && fz >= 0.0f && fx < static_cast<float>(mapDims.mapx * SQUARE_SIZE) && fz < static_cast<float>(mapDims.mapy * SQUARE_SIZE);
			return remember && inside ? ground.Stands(u.unitDef->pathType, static_cast<int32_t>(fx / SQUARE_SIZE), static_cast<int32_t>(fz / SQUARE_SIZE), ask) : ask();
		};
		Num qx = px, qz = pz;
		fallback = !F::TakeSlot(px, pz, InfoOf(u).member.footprint, MU, canStand, assigned, qx, qz, (fast & Core::Move::FIND_IN_ONE_GO) != 0);
		px = static_cast<float>(qx);
		pz = static_cast<float>(qz);
	}
	if (fallback) {                     // section F item 6; the HUD tells the player
		// PARITY:faf-re CAiFormationInstance.cpp:4090-4101 (MO3b): no free place within the search: the unit stays where it is. A
		// queued order starts elsewhere later and an aircraft has no such search: those keep the destination
		const bool stay = !fly && !o.shift;
		px = stay ? u.pos.x : static_cast<float>(o.x);
		pz = stay ? u.pos.z : static_cast<float>(o.z);
		const auto& params = teamHandler.Team(u.team)->modParams;
		const auto it = params.find("frm_unplaced");
		const float* n = it != params.end() ? std::get_if<float>(&it->second.value) : nullptr;
		Doors::TeamParam(u.team, "frm_unplaced", (n != nullptr ? *n : 0.0f) + 1, Doors::ALLIED);
	}
	return {s, group, px, pz, fallback};
}

// the unit's order to its place, and its hold
void Formations::GivePlace(const F::Planned& p, const F::MoveFacts& facts, const MoveOrder& o) {
	const F::Slot& s = p.slot;
	CUnit* u = Doors::Unit(s.id);
	if (u == nullptr) return;
	const int32_t order = Positional(o.order) ? o.order : CMD_MOVE;
	const bool fly = InfoOf(*u).fly;
	const bool stay = p.fallback && !fly && !o.shift;   // where it stands now, not where it stood when the places were worked out
	const float px = stay ? u->pos.x : static_cast<float>(p.x), pz = stay ? u->pos.z : static_cast<float>(p.z);
	auto& centres = Core::OrderGeom::FormationCentres::Shared();
	const float startX = u->pos.x, startZ = u->pos.z;
	const bool started = order == CMD_PATROL && !o.leg && PatrolStart(*u, o.shift);   // R25
	if (started) centres.Note(s.id, startX, startZ, facts.meanX, facts.meanZ, o.shift);
	if (started) u = Doors::Unit(s.id);
	if (u == nullptr) return;
	// noted before the order is given: its order event (the acknowledgement mark) reads the centre back
	if (!std::isnan(o.x) && !std::isnan(o.z)) centres.Note(s.id, px, pz, static_cast<float>(o.x), static_cast<float>(o.z), o.shift || started);
	pending = {s.id, p.group, px, pz, order, s.startRow};   // FRM-006: the move can start inside the order
	{
		const StepCosts::Slice timeGive(StepCosts::MGive);
		Give(*u, order, {px, Height(px, pz), pz}, (o.shift || started) ? SHIFT_KEY : 0);
	}
	pending = {};
	u = Doors::Unit(s.id);
	if (u == nullptr) return;
	const Num slowest = facts.mergedSlowest >= 0 ? facts.mergedSlowest : (fly ? facts.airSlowest : facts.groundSlowest);
	const Num pace = F::GroupPace(slowest, layouts[layout].values.speed);           // FRM-001 v8 R11, per layer
	const bool cap = F::CapOnMove(o.travel, facts.count, fly, pace, InfoOf(*u).member.speed);
	F::HoldRecord m;
	m.x = px;
	m.z = pz;
	m.across = s.across;
	m.behind = s.behind;
	m.fx = facts.faceX;
	m.fz = facts.faceZ;
	m.front = s.front;
	m.queued = o.shift;
	m.order = order;
	m.retries = p.fallback ? NO_RETRY : 0;
	m.group = p.group;
	m.slowest = cap ? slowest : 0;   // only a pace-matched move may resume after combat
	m.start.row = s.startRow;
	state.groups[p.group].ids.push_back(s.id);
	if (o.shift) {
		Advance(*u);
		if (state.HoldRuns(s.id, InQueue(*u))) {   // DS-000128: the move under way keeps its hold; this one's waits
			m.capPending = cap;
			state.next[s.id].push_back(m);
			return;
		}
	}
	state.next.erase(s.id);
	if (const auto old = state.held.find(s.id); old != state.held.end()) Uncap(s.id, old->second);
	if (cap && o.shift) m.capPending = true;                              // from when this order is next
	else if (cap && SetSpeed(*u, pace)) m.capped = true;                  // FRM-004 R3, FRM-001 v8 R11; no move type or a refused member leaves it uncapped
	state.held[s.id] = m;
	state.follow.erase(s.id);
	Hold(s.id, true);
}

bool Formations::Allow(const Command& c, const CUnit& u, int32_t team, int32_t player) {
	const int32_t cmd = c.GetID();
	std::vector<float> p;
	for (unsigned i = 0; i < c.GetNumParams(); ++i) p.push_back(c.GetParam(i));
	if (cmd == CMD_FORMATION) {
		const bool shift = (c.GetOpts() & SHIFT_KEY) != 0;
		state.QueueFormation(u.id, team, shift, std::move(p));
		return false;
	}
	const bool shift = cmd != CMD_STOP && (c.GetOpts() & SHIFT_KEY) != 0;
	// kt1orderspread: an order that joins the queue while the unit's group order still waits its turn, which would replace it: a plain Shift
	// order waits behind that one; for any other (Wait, Insert, a queued building) the unit's groups start now
	if ((shift || cmd == CMD_WAIT || cmd == CMD_INSERT) && !issuing && Core::Move::matchSpeed.orderSpread > 0 && !state.batches.empty() && Chosen(u.id, player))
		if (giving != u.id) {   // another unit's order, given by a rule in answer to it, still waits
			if (WaitsBehind(c, u, player)) return false;
			Serve(gs->frameNum, state.TakeFor(u.id));
		}
	if (shift && !issuing) Advance(u);   // a hold just due is the one the order queues behind
	const auto held = state.held.find(u.id);
	if (held == state.held.end() || issuing) return true;
	const bool point = Positional(cmd) && p.size() >= 3;   // DESIGN: x, y, z
	const bool onSlot = point && OnSlotOrder(cmd, p[0], p[2], held->second);   // DESIGN: x, z
	if (shift && Ends(cmd) && F::QueuedBehind(shift, SlotToDo(u, held->second), onSlot)) return true;   // Rest ends it once passed
	if (F::OrderEndsHold(Ends(cmd), point, point ? p[0] : 0, point ? p[2] : 0, held->second, MU, player >= 0)) EndHold(u.id);   // DESIGN: x, z
	return true;
}

// Only orders an army gets, and which no rule notes down before this one is asked: given again later, they go the whole way like a new click
bool Formations::WaitsBehind(const Command& c, const CUnit& u, int32_t player) {
	const int32_t cmd = c.GetID();
	if (c.GetOpts() != SHIFT_KEY || !(Positional(cmd) || cmd == CMD_ATTACK || cmd == CMD_GUARD)) return false;
	F::Later order{u.id, cmd, c.GetOpts(), player, static_cast<uint32_t>(Command::kt1IssueScope), static_cast<uint32_t>(Command::kt1IssueScope >> 32), {}};   // DESIGN: the halves of 64 bits
	for (unsigned i = 0; i < c.GetNumParams(); ++i) order.params.push_back(c.GetParam(i));
	return state.Defer(std::move(order));
}

void Formations::GiveLater(const F::Later& order) {
	CUnit* u = Doors::Unit(order.unit);
	if (u == nullptr) return;
	Command c(order.cmd, static_cast<unsigned char>(order.options));
	for (const float p : order.params) c.PushParam(p);
	const uint64_t before = Command::kt1IssueScope;
	Command::kt1IssueScope = (static_cast<uint64_t>(order.issueHigh) << 32) | order.issueLow;   // DESIGN: the halves of 64 bits
	const int32_t outer = giving;
	giving = order.unit;
	u->commandAI->GiveCommand(c, order.player, true, order.player < 0);   // KT1 lint: allow direct-write the rule has no check mode
	giving = outer;
	Command::kt1IssueScope = before;
}

bool Formations::Chosen(int32_t unit, int32_t player) const {
	return player >= 0 || Core::OrderGeom::PlayersOrder::Asked() || Core::Orders::AiOrder::For(unit);
}

void Formations::Heard(int32_t unit, const Command& c, int32_t player) {
	if (Core::Move::matchSpeed.orderSpread > 0) chosen.Given(unit, (c.GetOpts() & INTERNAL_ORDER) == 0 && Chosen(unit, player));
	if (player >= 0) Accepted(unit, c);
}

void Formations::QueueReplaced(int32_t unit) {
	if (!issuing && chosen.Replaces(unit)) state.CancelPending(unit);
}

// Only an accepted player order supersedes pending orders. A plain attack can keep
// an active hold, but a deferred move must never replace the new attack.
void Formations::Accepted(int32_t unit, const Command& c) {
	// Only the player's tag edit, never a tracker's removal or an ALT
	// remove-by-command. Leaving a cancelled slot held can reissue its move.
	if (c.GetID() == CMD_REMOVE) {
		if ((c.GetOpts() & (ALT_KEY | INTERNAL_ORDER)) != 0 || c.GetNumParams() == 0) return;
		const auto current = state.held.find(unit);
		if (current == state.held.end() || current->second.order == CMD_PATROL) return;   // patrol visits rotate separately
		const CUnit* u = Doors::Unit(unit);
		if (u == nullptr || u->unitDef->IsFactoryUnit()) return;
		const auto selected = [&](const Command& order) {
			for (unsigned int p = 0; p < c.GetNumParams(); ++p)
				if (static_cast<float>(order.GetTag()) == c.GetParam(p)) return true;
			return false;
		};
		using Removal = F::State::Removal;
		switch (state.AfterRemoval(unit, Doors::Queue(*u), selected, IsSlotOrder)) {
			case Removal::Keep: break;
			case Removal::End: EndHold(unit); break;
			case Removal::Advance:
				Uncap(unit, current->second);
				ReleaseFollower(unit);
				state.TakeAfterRemoval(unit);
				break;
		}
		return;
	}
	if ((c.GetOpts() & (SHIFT_KEY | INTERNAL_ORDER)) != 0) return;
	if (Ends(c.GetID()) || c.GetID() == CMD_ATTACK) state.CancelPending(unit);
}

// ------------------------------------------------------------------ the frame

void Formations::RunPass(const std::string& name, int frame) {
	const ScopedTimer timer(hashString("KT1::Formations"));
	if (name == RINGS) {
		if (hasGuard && frame % Core::Rate::Every(GUARD_STEP_S) == 0) GuardFrame();
		return;
	}
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::FOServe); const int32_t spread = Core::Move::matchSpeed.orderSpread, most = Core::PerStep::Budget(F::SpreadUnits(spread), GAME_SPEED);
	  if (const int32_t over = F::SpreadHalvesOver(spread); over > 0) ServeHalves(frame, static_cast<size_t>(over)); else if (F::SpreadSplits(spread)) ServeSplit(frame, most); else Serve(frame, state.TakeFirst(state.BatchesDue(most))); }
	if (frame % Core::Rate::Every(F::LEAD_STEP_S) == 0) { const KT1::StepCosts::Slice t(KT1::StepCosts::FOLead); LeadPass(frame); }
	if (frame % Core::Rate::Every(LAG_S) == 0) { const KT1::StepCosts::Slice t(KT1::StepCosts::FOLags); Lags(); }
	const KT1::StepCosts::Slice rest(KT1::StepCosts::FORest);
	if (Core::Move::ListensAhead(Core::Move::LISTEN_REST, state.held.size()) && !state.held.AnyNegative()) {
		RestAhead(frame);
		return;
	}
	std::vector<int32_t> keys;
	keys.reserve(state.held.size());   // march speed: one allocation a frame, not a dozen
	for (const auto& [id, m] : state.held) keys.push_back(id);
	for (const int32_t id : keys) {
		const auto it = state.held.find(id);
		if (it != state.held.end()) Rest(id, it->second, frame);
	}
}

// Rest's first case, most units of a marching group: nothing to do. Only reads
bool Formations::OnItsWay(int32_t id, const F::HoldRecord& m) const {
	const CUnit* u = Doors::Unit(id);
	if (u == nullptr) return false;
	const CCommandQueue& q = Doors::Queue(*u);
	if (q.empty() || !F::Underway(m, !state.next.empty() && state.next.contains(id), q.front().IsInternalOrder(), OnFront(q, m))) return false;
	return !m.settledSet || F::OnSlot(F::OffSlot(m, u->pos.x, u->pos.z), MU);
}

// the held units in id order, as the serial loop. A unit's Rest gives orders to itself alone, so what was read of the others holds
void Formations::RestAhead(int32_t frame) {
	enum : uint8_t { NOT_HELD, LOOK, ON_ITS_WAY };
	const auto& held = state.held;
	const int32_t span = held.IdSpan();
	restLook.assign(static_cast<size_t>(span), NOT_HELD);
	for_mt_chunk(0, span, [&](const int id) {
		if (const auto it = held.find(id); it != held.end()) restLook[id] = OnItsWay(id, it->second) ? ON_ITS_WAY : LOOK;
	}, Core::Move::LISTEN_CHUNK);
	for (int32_t id = 0; id < span; ++id) {
		if (restLook[id] == NOT_HELD || (restLook[id] == ON_ITS_WAY && !Core::Move::ListenChecks())) continue;
		const auto it = state.held.find(id);
		if (restLook[id] == ON_ITS_WAY) {
			if (it != state.held.end() && OnItsWay(id, it->second)) continue;
			LOG_L(L_ERROR, "[KT1Crowd] MISMATCH formation rest f=%d unit=%d", frame, id);
		}
		if (it != state.held.end()) Rest(id, it->second, frame);
	}
}

void Formations::Serve(int frame, const std::vector<F::Batch>& list) {   // kt1orderspread: the rest keep their order and start in the next steps
	if (frame != servedAt) servedNow = 0;
	servedAt = frame;
	for (const F::Batch& b : list) {
		if (b.laid) {
			GiveLaid(b);
			continue;
		}
		const MoveOrder o = OrderOf(b);
		// MO3b (PARITY:DS-000029): one group order is one command, so its units do not push each other. The order comes here without
		// the player's mark; each batch gets its own, apart from those of the player's orders of this frame
		const uint64_t before = Command::kt1IssueScope;
		// kt1orderspread starts batches outside the pass too, also right after a load in the same step: there the saved count of all batches
		Command::kt1IssueScope = Core::Move::BatchIssueId(frame, Core::Move::matchSpeed.orderSpread > 0 ? static_cast<uint32_t>(state.served) : servedNow++);
		Move(b.units, o);
		Command::kt1IssueScope = before;
		++state.served;
		Doors::GameParam("frm_orders", static_cast<float>(state.served), Doors::PUBLIC);
		Doors::GameParam("frm_units", static_cast<float>(b.units.size()), Doors::PUBLIC);
		for (const F::Later& order : b.after) GiveLater(order);
	}
}

Formations::MoveOrder Formations::OrderOf(const F::Batch& b) {
	const F::FormationParams p = b.Params();
	MoveOrder o;
	o.x = p.x;
	o.z = p.z;
	o.fx = p.fx;
	o.fz = p.fz;
	o.kind = p.kind;
	o.travel = F::Travel(p.hasTravel, p.travel);
	o.shift = b.shift;
	o.order = static_cast<int32_t>(p.order);
	o.hasOrigin = p.hasOrigin;
	o.originX = p.originX;
	o.originZ = p.originZ;
	return o;
}

void Formations::ServeSplit(int frame, int32_t most) {
	for (int32_t left = most; left > 0 && !state.batches.empty();) {
		const F::Batch& first = state.batches.front();
		if (!first.laid && first.Orders() <= static_cast<size_t>(left)) {
			left -= static_cast<int32_t>(first.Orders());
			Serve(frame, state.TakeFirst(1));
			continue;
		}
		if (!first.laid) {
			Lay(frame, 0);
			if (state.batches.empty() || !state.batches.front().laid) return;   // it started whole, or nobody of it is left
		}
		const F::Batch now = state.TakeChunk(static_cast<size_t>(left));   // out of the line before any order: a rule's answer sees who still waits
		left -= static_cast<int32_t>(now.Orders());
		GiveLaid(now);
	}
}

// kt1orderspread over 20000: no order takes more than two steps, whatever comes in between, and a small one starts at once
void Formations::ServeHalves(int frame, size_t over) {
	const auto fresh = [this] { return static_cast<size_t>(std::find_if(state.batches.begin(), state.batches.end(), [](const F::Batch& b) { return !b.laid; }) - state.batches.begin()); };
	Serve(frame, state.TakeFirst(fresh()));          // the second halves of the last step's orders
	std::map<int32_t, size_t> orders;                // by army
	for (const F::Batch& b : state.batches) orders[b.team] += b.units.size();
	std::map<int32_t, F::Halves> halves;
	for (size_t left = state.batches.size(); left > 0; --left) {   // looked up anew each time: a rule's answer to an order can end others that wait
		const size_t at = fresh();
		if (at == state.batches.size()) return;
		const int32_t team = state.batches[at].team;
		if (orders[team] <= over) {
			std::vector<F::Batch> whole;
			whole.push_back(state.TakeAt(at));
			Serve(frame, whole);
			continue;
		}
		Lay(frame, at);
		if (at < state.batches.size() && state.batches[at].laid) GiveLaid(state.TakeHalf(at, halves[team]));
	}
}

void Formations::Lay(int frame, size_t at) {
	F::Batch b = state.TakeAt(at);
	const uint64_t before = Command::kt1IssueScope, mark = Core::Move::BatchIssueId(frame, static_cast<uint32_t>(state.served));
	Command::kt1IssueScope = mark;
	Move(b.units, OrderOf(b), &b);
	Command::kt1IssueScope = before;
	++state.served;
	Doors::GameParam("frm_orders", static_cast<float>(state.served), Doors::PUBLIC);
	Doors::GameParam("frm_units", static_cast<float>(b.units.size()), Doors::PUBLIC);
	std::vector<F::Later> rest;                      // of units without a place (carried by another, or a patrol, which starts whole)
	b.units.clear();
	for (const F::Planned& p : b.plan) b.units.push_back(p.slot.id);
	std::vector<int32_t> ids = b.units;
	std::sort(ids.begin(), ids.end());
	const auto waits = [&ids](const F::Later& l) { return std::binary_search(ids.begin(), ids.end(), l.unit); };
	std::copy_if(b.after.begin(), b.after.end(), std::back_inserter(rest), std::not_fn(waits));
	std::erase_if(b.after, std::not_fn(waits));
	b.facts.issueLow = static_cast<uint32_t>(mark);
	b.facts.issueHigh = static_cast<uint32_t>(mark >> 32);   // DESIGN: the halves of 64 bits
	if (!b.plan.empty()) state.batches.insert(state.batches.begin() + static_cast<std::ptrdiff_t>(std::min(at, state.batches.size())), std::move(b));
	for (const F::Later& order : rest) GiveLater(order);
}

void Formations::GiveLaid(const F::Batch& b) {
	const MoveOrder o = OrderOf(b);
	const uint64_t before = Command::kt1IssueScope;
	Command::kt1IssueScope = (static_cast<uint64_t>(b.facts.issueHigh) << 32) | b.facts.issueLow;   // DESIGN: the halves of 64 bits
	{
		const Core::OrderGeom::FormationCentres::Answer answer(Core::OrderGeom::FormationCentres::Shared());
		std::vector<int32_t> ids = b.units;          // a unit that has left the group since gets no place
		std::sort(ids.begin(), ids.end());
		int32_t group = 0;
		for (const F::Planned& p : b.plan) {
			if (p.group != group) state.LeadStarted(p.group, [](int32_t id) { return Doors::Living(id) != nullptr; });
			group = p.group;
		}
		for (const F::Planned& p : b.plan) if (std::binary_search(ids.begin(), ids.end(), p.slot.id)) GivePlace(p, b.facts, o);
	}
	Command::kt1IssueScope = before;
	for (const F::Later& order : b.after) GiveLater(order);
}

// FRM-001 v8 R11 to R14: each capped member's place is the group's median lag along the route; ahead of it a member slows,
// behind it a member goes at its own top speed, and while the slowest member is far behind the formed part waits; it also
// slows while faster members close from behind (FRM-001 v10 R16)
void Formations::Lags() {
	state.DropEmptyGroups();
	for (auto& [key, g] : state.groups) {
		const bool form = leaderOn && state.FormOf(key) != nullptr;   // FRM-006
		std::vector<int32_t> ids, fighting;
		for (const int32_t id : g.ids) {
			const auto it = state.held.find(id);
			CUnit* u = Doors::Unit(id);
			if (it == state.held.end() || it->second.group != key || u == nullptr) continue;
			// 03-036: each member may resume independently, even when everyone left to fight.
			F::HoldRecord& m = it->second;
			// FRM-A2: a follower leaves for its target only once the lead has one (the original's HasFormationLeadDesiredTarget)
			const CUnit* leadUnit = Doors::Unit(g.leader);
			// FRM-006 R8: in a formation attack-move or patrol a member that finds a target leaves by itself, on a move none does
			const CCommandQueue& q = Doors::Queue(*u);
			const bool ordered = !form || (!q.empty() && q.front().GetID() == CMD_ATTACK && !q.front().IsInternalOrder() && m.order == CMD_MOVE);
			const bool attacking = !ordered ? Engaged(*u, m) : F::AttackLeavesLane(u->HaveTarget(), id == g.leader, leadUnit != nullptr, leadUnit != nullptr && leadUnit->HaveTarget());
			if (form && attacking) fighting.push_back(id);
			const auto step = F::LaneStepOf(m, attacking, u->pos.x, u->pos.z, u->speed.x, u->speed.z, MU, GAME_SPEED);
			if (step == F::LaneStep::Out) continue;
			if (step == F::LaneStep::Leave) {
				Uncap(id, m);
				continue;
			}
			if (step == F::LaneStep::Rejoin) {
				if (!SetSpeed(*u, F::GroupPace(m.slowest, g.speed))) continue;
				m.capped = true;
				m.boostSet = false;
			}
			ids.push_back(id);
		}
		if (ids.empty()) continue;
		// 03-047: every REPLAN_S while the group travels, its slots are paired to its units again around their live centre, so a
		// member the route swapped across takes the slot on its side. Not with a leader: the original lays its plan again only for
		// a unit that joins or a new scale or facing, never on a timer, and each exchange gave its members (the leader too, which
		// shifts every place) new orders in mid-march
		if (F::ReplansOnTimer(form) && (state.batches.empty() || !state.Starting(key)) && F::ReplanDue(gs->GetLuaSimFrame(), g.orderFrame, GAME_SPEED, Core::Rate::Every(LAG_S)) && ids.size() > 1) Replan(g, ids);
		Num cx = 0, cz = 0;
		for (const int32_t id : ids) {
			cx = cx + state.held[id].x;
			cz = cz + state.held[id].z;
		}
		cx = cx / static_cast<Num>(ids.size());
		cz = cz / static_cast<Num>(ids.size());
		// a member's place is its place in the moving group: its lag to the centre of the group's slots plus its slot's own offset along the
		// route, the offset held to a rank's depth (a rank along the route, FRM-001-H, does not spread the travelling group; ranks keep
		// their depth, FRM-001-J)
		std::vector<std::pair<int32_t, Num>> lags;
		std::vector<Num> values, owns;
		for (const int32_t id : ids) {
			const CUnit* u = Doors::Unit(id);
			const F::HoldRecord& m = state.held[id];
			const auto placed = form ? state.follow.find(id) : state.follow.end();   // FRM-006 R6: to its moving place
			const Num lag = placed != state.follow.end() ? placed->second.lag
				: F::LagTo(cx, cz, u->pos.x, u->pos.z, g.dx, g.dz, MU) + F::PlaceOffset(F::LagTo(m.x, m.z, cx, cz, g.dx, g.dz, MU));
			lags.emplace_back(id, lag);
			values.push_back(lag);
			owns.push_back(InfoOf(*u).member.speed);
		}
		// 03-023: each capped member's live formation facts for the priority rules (lead, slot order, lag to the lead)
		// the layer's leader and each id's first place in g.ids, found once for the group (neither changes in the loop)
		const int32_t lead = std::find(ids.begin(), ids.end(), g.leader) != ids.end() ? g.leader : ids.front();   // 03-035: the layer's leader
		std::unordered_map<int32_t, int> firstSlot;
		firstSlot.reserve(g.ids.size());
		for (size_t i = 0; i < g.ids.size(); ++i) firstSlot.emplace(g.ids[i], static_cast<int>(i));   // emplace keeps the first
		for (const auto& [id, lag] : lags) {
			CUnit* u = Doors::Unit(id);
			CSupComGroundMoveType* mover = (u != nullptr)? dynamic_cast<CSupComGroundMoveType*>(u->moveType): nullptr;
			if (mover == nullptr) continue;
			const auto slot = firstSlot.find(id);
			if (slot == firstSlot.end()) continue;
			mover->SetFormationPriority(state.held[id].group, lead, slot->second, static_cast<float>(lag));
		}
		// MOV-PAR M-10: the original's continuous law in place of the place bands, the wait (R14) and the back-up (R15).
		// Per layer: ground (and ships) and air each take their own reference lag (the midpoint of their capped
		// members' lags) and their own slowest capped member as the pace base
		if (SupComSimSwitch::Get("SupComFormationLaw", true)) {
			std::vector<Num> groundLags, airLags;
			Num groundSlowest = 0, airSlowest = 0;
			bool groundHas = false, airHas = false;
			for (size_t i = 0; i < lags.size(); ++i) {
				const CUnit* u = Doors::Unit(lags[i].first);
				if (InfoOf(*u).fly) {
					airLags.push_back(lags[i].second);
					// 03-035: a merged air layer paces to the ground's slower speed, held on its members
					const Num base = F::LayerPaceBase(owns[i], state.held[lags[i].first].slowest);
					if (!airHas || base < airSlowest) airSlowest = base;
					airHas = true;
				} else {
					groundLags.push_back(lags[i].second);
					// DS-000049: a merged ground layer paces to the air's slower speed too, as in the original
					const Num base = F::LayerPaceBase(owns[i], state.held[lags[i].first].slowest);
					if (!groundHas || base < groundSlowest) groundSlowest = base;
					groundHas = true;
				}
			}
			std::vector<Num> groundAll = groundLags, airAll = airLags;
			for (const int32_t id : fighting) {   // FRM-006 R6: a member that fights has no common speed, but its distance counts
				const auto placed = state.follow.find(id);
				if (placed != state.follow.end()) (InfoOf(*Doors::Unit(id)).fly ? airAll : groundAll).push_back(placed->second.lag);
			}
			const Num groundRef = F::MidpointLag(groundAll);
			const Num airRef = F::MidpointLag(airAll);
			for (size_t i = 0; i < lags.size(); ++i) {
				CUnit* u = Doors::Unit(lags[i].first);
				F::HoldRecord& m = state.held[lags[i].first];
				const bool fly = InfoOf(*u).fly;
				const Num ref = fly ? airRef : groundRef;
				const bool ownPath = form && !fly && OnOwnPath(*u);   // FRM-006 R6
				const Num slowest = fly ? airSlowest : groundSlowest;
				const Num want = F::FixedShare(u->id == g.leader, ownPath) ? F::OwnPathWant(slowest, owns[i])
					: F::TravelWant(lags[i].second, ref, slowest, owns[i], fly, m, g.speed);
				const bool inForce = u->moveType == nullptr || u->moveType->GetMaxWantedSpeed() == static_cast<float>(want) / GAME_SPEED;
				if (m.boostSet && m.boost == want && inForce) continue;
				m.boostSet = true;
				m.boost = want;
				SetSpeed(*u, want);
			}
			// 03-041: the law sets the pace, but the formed part still backs up once for a faster member trailing far just
			// after the order (FRM-001 v9 R15; the original's spline reverses toward a goal behind). Ground members only
			if (!groundLags.empty()) {
				std::vector<std::pair<int32_t, Num>> groundPairs;
				std::vector<Num> groundOwns;
				for (size_t i = 0; i < lags.size(); ++i) {
					if (InfoOf(*Doors::Unit(lags[i].first)).fly) continue;
					groundPairs.push_back(lags[i]);
					groundOwns.push_back(owns[i]);
				}
				Backup(g, groundPairs, groundOwns, groundSlowest, F::MedianLag(groundLags));
			}
			continue;
		}
		const Num place = F::MedianLag(values);
		// the slowest: of the members of the lowest top speed, the one nearest their median lag (several artillery of an AI wave, AI-005-F:
		// two trailing and two formed, the tanks ahead of them slow, R12, and the trailing ones close, R13; DESIGN: a stuck or lagging member
		// of the same top speed is behind, R13, not the group's far slowest, R14)
		Num slowestSpeed = 0;
		for (size_t i = 0; i < lags.size(); ++i)
			if (i == 0 || owns[i] < slowestSpeed) slowestSpeed = owns[i];
		std::vector<Num> slowLags;
		for (size_t i = 0; i < lags.size(); ++i)
			if (owns[i] == slowestSpeed) slowLags.push_back(lags[i].second);
		const Num slowMedian = F::MedianLag(slowLags);
		int32_t slowestId = -1;
		Num slowestNear = 0;
		for (size_t i = 0; i < lags.size(); ++i) {
			if (owns[i] != slowestSpeed) continue;
			if (slowestId < 0 || F::NearerPlace(lags[i].second, slowestNear, slowMedian)) {
				slowestId = lags[i].first;
				slowestNear = lags[i].second;
			}
		}
		// judged at that member's own lag: a group all of one top speed keeps the member nearest the place, as before (FRM-001-J)
		const Num slowestLag = slowestNear;
		const bool far = F::SlowestFar(slowestLag - place);
		Backup(g, lags, owns, slowestSpeed, place);
		bool trailed = false;                                                   // R16
		for (size_t i = 0; i < lags.size(); ++i)
			trailed = trailed || F::Trails(lags[i].second, place, owns[i] > slowestSpeed);
		for (const auto& [id, lag] : lags) {
			CUnit* u = Doors::Unit(id);
			F::HoldRecord& m = state.held[id];
			const Num pace = F::GroupPace(m.slowest, g.speed);
			const Num want = F::PlaceWant(F::MemberExcess(lag, id == slowestId, place, slowestLag), far, id == slowestId, pace, InfoOf(*u).member.speed, g.speed, trailed);
			// unchanged and still in force: another order step (an attack-move's own moves, a guard) can put the move type's wanted
			// speed back to the unit's top speed, so the value in force is compared too (AI-005-F: the artillery ran uncapped)
			const bool inForce = u->moveType == nullptr || u->moveType->GetMaxWantedSpeed() == static_cast<float>(want) / GAME_SPEED;   // the member setter divides
			if (m.boostSet && m.boost == want && inForce) continue;
			m.boostSet = true;
			m.boost = want;
			SetSpeed(*u, want);
		}
	}
}

// 03-047: the group's slot set (from its members' holds) paired again around the members' live centre; a member whose
// slot changed takes the new slot's hold and a move to it (a queued hold keeps its order)
void Formations::Replan(F::Group& g, const std::vector<int32_t>& ids) {
	std::vector<F::Slot> slots;
	std::vector<F::Member> members;
	Num cx = 0, cz = 0;
	for (const int32_t id : ids) {
		const CUnit* u = Doors::Unit(id);
		const F::HoldRecord& h = state.held[id];
		F::Member m = InfoOf(*u).member;
		m.id = id;
		m.x = u->pos.x;
		m.z = u->pos.z;
		m.cat = F::CategoryOf(m);
		members.push_back(m);
		F::Slot s;
		s.cat = m.cat;
		s.id = id;
		s.across = h.across;
		s.behind = h.behind;
		slots.push_back(s);
		cx = cx + m.x;
		cz = cz + m.z;
	}
	cx = cx / static_cast<Num>(ids.size());
	cz = cz / static_cast<Num>(ids.size());
	// Validate the whole exchange before giving orders. A partial swap would leave two
	// members on the same slot. Never overwrite a queued route or an intervening order.
	std::vector<F::Slot> updates;
	for (const int32_t id : F::Replan(slots, members, cx, cz, g.rx, g.rz)) {
		const auto s = std::find_if(slots.begin(), slots.end(), [id](const F::Slot& t) { return t.id == id; });
		const CUnit* u = Doors::Unit(id);
		if (s == slots.end() || u == nullptr) return;
		const F::HoldRecord& h = state.held[id];
		const auto& q = Doors::Queue(*u);
		if (h.queued || q.size() != 1 || q.front().GetID() != h.order) return;
		F::SlotWorld(g.cx, g.cz, g.fx, g.fz, g.rx, g.rz, s->across, s->behind, MU, s->x, s->z);
		if (!CanStand(*u->unitDef, s->x, s->z)) return;
		updates.push_back(*s);
	}
	for (const auto& s : updates) {
		CUnit* u = Doors::Unit(s.id);
		const auto it = state.held.find(s.id);
		if (u == nullptr || it == state.held.end()) continue;
		F::HoldRecord& h = it->second;
		auto& centres = Core::OrderGeom::FormationCentres::Shared();
		float cxDrawn = static_cast<float>(g.cx), czDrawn = static_cast<float>(g.cz);
		centres.Centre(s.id, static_cast<float>(h.x), static_cast<float>(h.z), cxDrawn, czDrawn);   // DS-000095: the point stays the move's
		h.across = s.across;
		h.behind = s.behind;
		h.front = s.behind == 0;
		h.x = s.x;
		h.z = s.z;
		centres.Note(s.id, s.x, s.z, cxDrawn, czDrawn, false);   // UI-153 R27
		Give(*u, h.order, {s.x, Height(s.x, s.z), s.z}, 0);
	}
}

// FRM-001 v9 R15: while a member faster than the slowest trails far behind just after the order, the formed part moves back
// along the route, backup_distance in all, done by backup_end_s after the order; then it moves forward. Once an order.
void Formations::Backup(F::Group& g, const std::vector<std::pair<int32_t, Num>>& lags, const std::vector<Num>& owns, Num slowestSpeed, Num place) {
	if (g.backedUp) return;
	const Num elapsed = static_cast<Num>(gs->GetLuaSimFrame() - g.orderFrame) / static_cast<Num>(GAME_SPEED);
	bool wanted = false;
	const auto rowWaits = [this](int32_t id) { return state.held[id].start.Waits(); };   // MO2b: it trails because its turn has not come
	for (size_t i = 0; i < lags.size(); ++i) {
		const CUnit* u = Doors::Unit(lags[i].first);
		if (u != nullptr && !rowWaits(lags[i].first) && F::BackupWanted(owns[i], slowestSpeed, lags[i].second - place, InfoOf(*u).backs, elapsed, g.speed)) wanted = true;
	}
	if (!wanted) return;
	g.backedUp = true;
	const int frames = static_cast<int>((g.speed.backupEndS - elapsed) * GAME_SPEED);
	for (const auto& [id, lag] : lags) {
		if (F::SlowestFar(lag - place) || rowWaits(id)) continue;   // the trailing members come on; the formed part moves back
		CUnit* u = Doors::Unit(id);
		CGroundMoveType* ground = u != nullptr ? dynamic_cast<CGroundMoveType*>(u->moveType) : nullptr;
		if (ground == nullptr) continue;
		const Num peak = g.speed.backupPeakShare * F::GroupPace(state.held[id].slowest, g.speed) / static_cast<Num>(GAME_SPEED);
		ground->KT1StartBackup(float3(g.dx, 0.0f, g.dz), static_cast<float>(g.speed.backupDistance * MU), static_cast<float>(peak), frames);
	}
}

// FRM-003 R1: at rest, the turn to the facing; FRM-004 R3: the speed cap off on arrival
void Formations::Rest(int32_t id, F::HoldRecord& m, int32_t f) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) {
		state.DropHold(id);
		return;
	}
	const auto backs = [u] {
		const CGroundMoveType* mover = dynamic_cast<const CGroundMoveType*>(u->moveType);
		return mover != nullptr && mover->KT1BackingUp();
	};
	// march cost: most held units of a marching group, each frame
	if (const CCommandQueue& q = Doors::Queue(*u); !q.empty() && F::Underway(m, !state.next.empty() && state.next.contains(id), q.front().IsInternalOrder(), OnFront(q, m))) {
		if (m.settledSet && !F::OnSlot(F::OffSlot(m, u->pos.x, u->pos.z), MU) && !backs()) m.settledSet = false;
		return;
	}
	NextPatrolLeg(*u, m);
	Advance(*u);   // writes the next hold into this record
	if (F::HoldRecord* now = OnNow(state, *u, &m); now != nullptr && now->start.Step(f, GAME_SPEED)) {   // MO2b: its row's turn
		if (!u->IsStunned() && !u->beingBuilt && u->GetTransporter() == nullptr) u->commandAI->SlowUpdate();   // else at its next look
		return;   // the order may have ended the hold: the record is not used after it
	}
	if (backs()) return;   // R15: neither at rest nor to be sent to its slot again
	const CCommandQueue& q = Doors::Queue(*u);
	if (F::QueuedCapDue(m.capPending, q.size(), !q.empty() && IsSlotOrder(q.front(), m))) {   // a queued order is now the unit's own
		const auto g = state.groups.find(m.group);
		m.capped = SetSpeed(*u, g != state.groups.end() ? F::GroupPace(m.slowest, g->second.speed) : m.slowest);
		m.capPending = false;
	}
	const Num off = F::OffSlot(m, u->pos.x, u->pos.z);
	if (!F::OnSlot(off, MU)) m.settledSet = false;
	const int32_t front = q.empty() ? 0 : q.front().GetID();
	const bool own = OwnKind(front, m);
	const bool internal = !q.empty() && q.front().IsInternalOrder();
	if (F::HoldPassed(SlotToDo(*u, m), !q.empty(), internal, Positional(front), own)) {   // the player's queued order is under way
		EndHold(id);
		return;
	}
	switch (F::AtRest(m, Live(q) == 0, F::Stopped(u->speed.x, u->speed.z, GAME_SPEED), off, MU, !q.empty(), own)) {
		case F::RestStep::Retry: Retry(*u, m, off, f); break;
		case F::RestStep::Turn: Turn(*u, m, f); break;
		case F::RestStep::OtherOrder: EndHold(id); break;
		default: break;
	}
}

// stopped short or pushed off: the slot again. An order given may end the unit and its hold: the record is not used after it.
void Formations::Retry(CUnit& u, F::HoldRecord& m, Num off, int32_t f) {
	if (!F::RetryFromQueue(m, f, GAME_SPEED, Doors::Queue(u))) return;
	const float x = m.x, z = m.z;
	const int32_t id = u.id;
	if (F::RetryByWaypoint(off, MU)) {
		Give(u, CMD_INSERT, {0.0f, static_cast<float>(Core::Orders::CUSTOM_WAYPOINT), static_cast<float>(INTERNAL_ORDER), x, Height(x, z), z}, ALT_KEY);
		return;
	}
	Num bx = 0, bz = 0;
	F::BackPoint(m, MU, bx, bz);
	Give(u, CMD_MOVE, {bx, Height(bx, bz), bz});
	if (CUnit* again = Doors::Unit(id)) Give(*again, CMD_MOVE, {x, Height(x, z), z}, SHIFT_KEY);
}

void Formations::Turn(CUnit& u, F::HoldRecord& m, int32_t f) {
	Uncap(u.id, m);
	// The heading alone turns; how the hull leans stays the ground step's. ForcedSpin set the hull level in every step of the hold, and a
	// standing unit takes its ground step in every second one: on a slope it rocked between the two (playtest 2027-01-01, item 15).
	static const SupComSimSwitch::Switch keepsTilt{"SupComHoldTurnKeepsTilt", true};
	const float3 front = keepsTilt ? GetVectorFromHeading(u.heading) : float3(u.frontdir);
	const Num want = math::atan2(m.fx, m.fz), have = math::atan2(front.x, front.z);
	const Num a = F::TurnStep(want, have, InfoOf(u).turnRate);
	if (keepsTilt) {
		const short heading = GetHeadingFromVector(math::sin(a), math::cos(a));
		if (u.heading != heading) u.SetHeading(heading, false, true, 0.0f);   // KT1 lint: allow direct-write a rule without a check mode
	} else {
		u.ForcedSpin(float3(math::sin(a), 0.0f, math::cos(a)).SafeNormalize());   // KT1 lint: allow direct-write a rule without a check mode (SetUnitDirection)
	}
	if (a == want && F::SettleEnds(m, f, GAME_SPEED)) {
		state.DropHold(u.id);
		Hold(u.id, false);
	}
}

// ------------------------------------------------------------------ guards

namespace {

// the unit whose guard `u` is now: the first order that is no step put ahead of it, an attack it took by itself among them; -1: none
int32_t GuardedBy(const CUnit& u) {
	size_t looked = 0;
	for (const Command& c : Doors::Queue(u)) {
		if (++looked > QUEUE_LOOK) return -1;
		if (c.GetID() == CMD_GUARD && c.GetNumParams() == 1) return static_cast<int32_t>(c.GetParam(0));
		const bool ownPick = c.GetID() == CMD_ATTACK && u.commandAI->KT1TookIt(c);
		if (!c.IsInternalOrder() && !ownPick) return -1;
	}
	return -1;
}

} // namespace

// PARITY:faf-re unit/core/Unit.cpp:12814-12846, 15055-15068: every guard of a unit, whichever order it came with, is in the unit's one
// formation, laid anew after a guard joined or left
void Formations::GuardFrame() {
	std::map<int32_t, std::vector<int32_t>> guards;
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		if (u->isDead || u->beingBuilt || u->immobile || !InfoOf(*u).mobile) continue;
		const int32_t t = GuardedBy(*u);
		if (t < 0 || t == u->id || Doors::Living(t) == nullptr || Orders::IsFerryMarker(Doors::Now(), t)) continue;
		guards[t].push_back(u->id);
	}
	for (auto it = state.forms.begin(); it != state.forms.end();) {
		const auto now = guards.find(it->first);
		if (now != guards.end()) std::sort(now->second.begin(), now->second.end());
		if (now != guards.end() && now->second == it->second.guards) { ++it; continue; }
		for (const int32_t id : it->second.guards) Orders::Internal::DropRing(id);
		it = state.forms.erase(it);
	}
	const F::GuardTrig trig{[](Num a) { return static_cast<Num>(math::cos(a)); }, [](Num a) { return static_cast<Num>(math::sin(a)); }};
	for (auto& [t, ids] : guards) {
		const CUnit& target = *Doors::Living(t);
		const F::GuardedNow at{target.pos.x, target.pos.z, static_cast<Num>(math::atan2(target.frontdir.x, target.frontdir.z))};
		const auto [it, fresh] = state.forms.try_emplace(t);
		F::GuardForm& form = it->second;
		if (fresh) {
			std::sort(ids.begin(), ids.end());
			LayForm(form, ids, at, trig);
		} else {
			const F::GuardedNow turned{at.x, at.z, target.immobile ? form.heading : at.heading};
			F::MoveGuards(form.ground, turned, form.heading, MU, trig);
			F::MoveGuards(form.air, turned, form.heading, MU, trig);
		}
		for (const auto* slots : {&form.ground, &form.air}) {
			for (const F::GuardSlot& s : *slots) {
				// an engineer takes a slot but keeps to a spot of its own (CUnitGuardTask.cpp:793-824; Core/Orders/TurnRun.cpp)
				if (Orders::Internal::Defs()[Doors::Unit(s.unit)->unitDef->id].Has(Core::Orders::DefFlag::Engineer)) continue;
				Orders::Internal::SetRing(s.unit, t, s.x - at.x, s.z - at.z);
			}
		}
	}
}

void Formations::LayForm(F::GuardForm& form, const std::vector<int32_t>& ids, const F::GuardedNow& at, const F::GuardTrig& trig) {
	form.guards = ids;
	form.heading = at.heading;
	std::vector<F::GuardUnit> ground, air;
	for (const int32_t id : ids) {
		const CUnit* u = Doors::Unit(id);
		(InfoOf(*u).fly ? air : ground).push_back({id, u->pos.x, u->pos.z, Footprint(*u->unitDef), InfoOf(*u).member.shield, u->frontdir.x, u->frontdir.z});
	}
	form.ground = F::LayGuards(ground, at, MU, guard, trig);
	form.air = F::LayGuards(air, at, MU, guard, trig);
}

// ORDER: 4700, no phase (its passes run at their layers); DESIGN: a free order after EconomyRules (4640)
KT1_REGISTER_SYSTEM(Formations, 4700, Formations)

} // namespace KT1
