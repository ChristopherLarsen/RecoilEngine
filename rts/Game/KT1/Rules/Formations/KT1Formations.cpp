/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Formations (version 2; LUA-FREE S15). Formation moves (REQ FRM-001 to FRM-004) and group guard rings (REQ FRM-005 R3).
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
// Differences from the Lua: a guard's ring place goes to the order turn at once (Orders::Internal::SetRing) and leaves when the guard dies.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Formations/FormationsRule.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Lua/LuaParser.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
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
#include "System/MathConstants.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/SupComSimSwitch.h"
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
constexpr size_t QUEUE_LOOK = 3;            // DESIGN (frm_guard_rings.lua): orders looked at for the guard
constexpr char SPEED_KEY[] = "maxWantedSpeed";   // DESIGN: the move type's member (engine fact)
constexpr size_t P_X = 0, P_Z = 2, P_FX = 3, P_FZ = 4, P_KIND = 5, P_TRAVEL = 6, P_ORDER = 7;   // DESIGN: the order's parameters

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
// what a slot can be given
bool Positional(int32_t cmd) { return cmd == CMD_MOVE || cmd == CMD_FIGHT || cmd == CMD_PATROL || cmd == Core::Orders::CUSTOM_AMOVE; }
// player orders that end a member's hold (state toggles keep it)
bool Ends(int32_t cmd) {
	switch (cmd) {
		case CMD_STOP: case CMD_ATTACK: case CMD_AREA_ATTACK: case CMD_GUARD: case CMD_REPAIR: case CMD_RECLAIM: case CMD_RESURRECT:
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
// MoveCtrl.SetGroundMoveTypeData(u, "maxWantedSpeed", speed): false for any move type but ground
// MoveCtrl.SetGroundMoveTypeData(u, "maxWantedSpeed", speed) for a ground mover; any other move type takes
// the base setter instead (FRM-002 v2: SupCom/Hover air movers honour maxWantedSpeed), likewise over GAME_SPEED
bool SetSpeed(CUnit& u, float speed) {
	if (CGroundMoveType* ground = dynamic_cast<CGroundMoveType*>(u.moveType)) {
		float value = speed;
		ground->SetMemberValue(spring::LiteHash(SPEED_KEY, sizeof(SPEED_KEY) - 1, 0), &value);   // KT1 lint: allow direct-write a rule without a check mode
		return true;
	}
	if (CSupComAirMoveType* air = dynamic_cast<CSupComAirMoveType*>(u.moveType)) {
		air->SetWantedMaxSpeed(speed / GAME_SPEED);
		return true;
	}
	return false;
	if (u.moveType == nullptr) return false;
	u.moveType->SetWantedMaxSpeed(speed / GAME_SPEED);
	return true;
// MoveCtrl.SetMoveTypeData(u, "maxWantedSpeed", speed): any move type; AMoveType::SetMemberValue divides by GAME_SPEED
bool SetSpeed(CUnit& u, float speed) {
	if (u.moveType == nullptr) return false;
	float value = speed;
	return u.moveType->SetMemberValue(spring::LiteHash(SPEED_KEY, sizeof(SPEED_KEY) - 1, 0), &value);   // KT1 lint: allow direct-write a rule without a check mode
}
// on the map and passable for the def (Spring.TestMoveOrder, terrain only)
bool CanStand(const UnitDef& def, float x, float z) {
	if (x < 0 || z < 0 || x > static_cast<float>(mapDims.mapx * SQUARE_SIZE) || z > static_cast<float>(mapDims.mapy * SQUARE_SIZE)) return false;
	if (def.pathType == -1u) return false;
	const MoveDef* md = moveDefHandler.GetMoveDefByPathType(def.pathType);
	if (md == nullptr) return !def.IsImmobileUnit();
	const float3 pos(x, Height(x, z), z);
	MoveTypes::CheckCollisionQuery query(md, pos);
	return md->TestMoveSquare(query, pos, ZeroVector, true, false, true);
}
F::FormationParams ParamsOf(const std::vector<float>& p) {
	const auto at = [&p](size_t i) { return i < p.size() ? p[i] : 0.0f; };
	F::FormationParams out;
	out.x = at(P_X);
	out.z = at(P_Z);
	out.fx = at(P_FX);
	out.fz = at(P_FZ);
	out.kind = at(P_KIND);
	out.order = at(P_ORDER);
	out.hasTravel = p.size() > P_TRAVEL;
	out.travel = at(P_TRAVEL);
	return out;
}
int32_t Live(const CCommandQueue& q) {   // of the first two: the unit's own orders
	int32_t n = 0;
	for (size_t i = 0; i < std::min<size_t>(q.size(), 2); ++i) n += q.at(i).IsInternalOrder() ? 0 : 1;   // DESIGN: two looked at
	return n;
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
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Formations*>(r) : nullptr;
}

void Formations::LoadConfig(const LuaTable& t) {
	layouts.clear();
	layouts[""] = ReadLayout(t.SubTable("frm"));
	const LuaTable fixtures = t.SubTable("fixtures");
	for (int i = 1; i <= fixtures.GetLength(); ++i) layouts[fixtures.SubTable(i).GetString("name", "")] = ReadLayout(fixtures.SubTable(i).SubTable("frm"));
	const LuaTable g = t.SubTable("guard");
	hasGuard = g.IsValid();
	guard.firstRing = g.GetInt("first_ring", 1);
	guard.ringPlaces = g.GetInt("ring_places", guard.ringPlaces);
	guard.squeeze = g.GetFloat("squeeze", guard.squeeze);   // FRM-001 v10: 1.17 by default (section 2)
	guard.spacingExtra = g.GetFloat("spacing_extra", 0);
	guard.shieldHalfShare = g.GetFloat("shield_half_share", guard.shieldHalfShare);
	guard.shieldThirdShare = g.GetFloat("shield_third_share", guard.shieldThirdShare);
	guard.shieldPoolOffset = g.GetFloat("shield_pool_offset", guard.shieldPoolOffset);
	guard.shieldStepEpsilon = g.GetFloat("shield_step_epsilon", guard.shieldStepEpsilon);
}

void Formations::Start() {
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
		i.member.footprint = Footprint(*def);
		i.member.speed = def->speed;
		i.member.fly = def->canfly;   // FRM-002 v2: the layer SplitByLayer reads (Info::fly below carries the same fact)
		i.member.fly = def->canfly;
		i.member.water = def->minWaterDepth >= 1.0f;
		i.member.sub = !Custom(*def, "supcom_submarine").empty() && Custom(*def, "supcom_submarine") != "0";
		i.member.shield = Custom(*def, "frm_shield") == "1";       // FRM-001 v10
		i.member.antiAir = Custom(*def, "frm_antiair") == "1";
		i.member.intel = Custom(*def, "frm_intel") == "1";
		i.member.footprint = Footprint(*def);
		i.member.speed = def->speed;
		i.member.fly = def->canfly;
		i.member.water = def->minWaterDepth >= 1.0f;
		const std::string submarine = Custom(*def, "supcom_submarine");
		i.member.sub = !submarine.empty() && submarine != "0";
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
	if (version != F::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	return a.Ok();
}

void Formations::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({MOVES, 0, {"GameFrame", "AllowCommand", "UnitDestroyed"}});
	out.push_back({RINGS, RING_LAYER, {"GameFrame", "AllowCommand", "UnitDestroyed"}});
}

void Formations::UseFixture(const std::string& name) { layout = layouts.count(name) > 0 ? name : std::string(); }

const Formations::Info& Formations::InfoOf(const CUnit& u) const { return infos[u.unitDef->id]; }

// FRM-005 v1: group from the hold (absent: -1, no lane); attacking from HaveTarget (Core predicate)
bool Formations::ShareLane(const CUnit& a, const CUnit& b) const {
	const auto groupOf = [this](const CUnit& u) {
		const auto it = state.held.find(u.id);
		return it != state.held.end() ? it->second.group : -1;
	};
	return F::SameFormationLayer(groupOf(a), groupOf(b), a.HaveTarget(), b.HaveTarget());
}

void Formations::Give(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options) {
	issuing = true;
	Doors::Order(u, cmd, params, options);
	issuing = false;
}

// UI-153 v11 R25: a player-given patrol adds the start as a patrol point. The command AI now adds it only to player-given
// orders, and the formation gives the player's group orders from synced code, so the start is added here with the player
// rule (ORD-004 v11 R16): none when the queue already holds a patrol (shift), else where the unit stands at order time.
// Returns whether a start was given (the patrol point itself is then queued after it).
bool Formations::PatrolStart(CUnit& u, bool shift) {
	const CCommandQueue& q = u.commandAI->commandQue;
	if (shift && std::any_of(q.begin(), q.end(), [](const Command& c) { return c.GetID() == CMD_PATROL; })) return false;
	Give(u, CMD_PATROL, {u.pos.x, u.pos.y, u.pos.z}, shift ? SHIFT_KEY : 0);   // ORD-004 v11 R16: where the unit stands now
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
	state.held.erase(unit);
	Hold(unit, false);
}

// ------------------------------------------------------------------ the move

std::vector<F::Slot> Formations::Move(const std::vector<int32_t>& units, const MoveOrder& o) {
	const int32_t order = Positional(o.order) ? o.order : CMD_MOVE;
	std::vector<F::Member> members;
	for (const int32_t id : units) {
		const CUnit* u = Doors::Living(id);
		if (u == nullptr || u->GetTransporter() != nullptr || !InfoOf(*u).mobile) continue;
		if (std::any_of(members.begin(), members.end(), [id](const F::Member& m) { return m.id == id; })) continue;
		F::Member m = InfoOf(*u).member;
		m.id = id;
		m.x = u->pos.x;
		m.z = u->pos.z;
		members.push_back(m);
	}
	const Layout& values = layouts[layout];
	const F::RankWidthFn rankWidth = [&values](int32_t n) { return F::RankWidthTable(values.ranks, n); };
	// FRM-002 v2: each layer plans apart (its own slowest, pace and route); overlapping layers then merge
	// into the ground group's (MergeLayers); a member keeps its group's (possibly merged) slowest
	std::vector<F::Member> layerMembers[2];
	F::SplitByLayer(members, layerMembers[0], layerMembers[1]);
	F::Plan plans[2];
	F::LayerInfo infos[2];
	int32_t groups[2] = {0, 0};   // by layer: Ground, Air
	for (int li = 0; li < 2; ++li) {
		if (layerMembers[li].empty()) continue;
		F::MakePlan(layerMembers[li], {o.x, o.z, o.fx, o.fz, o.kind, MU}, values.values, rankWidth, plans[li]);
		if (plans[li].slots.empty()) continue;
		Num dx = 0, dz = 0;
		F::RouteDirection(layerMembers[li], o.x, o.z, dx, dz);
		infos[li] = F::InfoOfPlan(static_cast<F::Layer>(li), plans[li], layerMembers[li]);
		groups[li] = state.NewGroup(dx, dz, values.values.speed, gs->GetLuaSimFrame(), infos[li].leader, infos[li].layer);
	}
	if (groups[0] != 0 && groups[1] != 0) {
		F::MergeLayers(infos[0], infos[1]);
		state.groups[groups[0]].leader = infos[0].leader;
		state.groups[groups[1]].leader = infos[1].leader;
	}
	std::vector<F::Slot> out;
	for (int li = 0; li < 2; ++li) {
		const Num slowest = infos[li].slowest;
		const Num pace = F::GroupPace(slowest, values.values.speed);           // FRM-001 v8 R11
		for (const F::Slot& s : plans[li].slots) {
			out.push_back(s);
			CUnit* u = Doors::Unit(s.id);
			if (u == nullptr) continue;
			float px = s.x, pz = s.z;
			const bool fallback = !CanStand(*u->unitDef, px, pz);
			if (fallback) {                     // section F item 6: to the destination; the HUD tells the player
				px = o.x;
				pz = o.z;
				const auto& params = teamHandler.Team(u->team)->modParams;
				const auto it = params.find("frm_unplaced");
				const float* n = it != params.end() ? std::get_if<float>(&it->second.value) : nullptr;
				Doors::TeamParam(u->team, "frm_unplaced", (n != nullptr ? *n : 0.0f) + 1, Doors::ALLIED);
			}
			const bool started = order == CMD_PATROL && PatrolStart(*u, o.shift);   // R25
			if (started) u = Doors::Unit(s.id);
			if (u == nullptr) continue;
			Give(*u, order, {px, Height(px, pz), pz}, (o.shift || started) ? SHIFT_KEY : 0);
			u = Doors::Unit(s.id);
			if (u == nullptr) continue;
			const bool cap = F::CapOnMove(o.travel, static_cast<int32_t>(plans[li].slots.size()), InfoOf(*u).fly, pace, InfoOf(*u).member.speed);
			F::HoldRecord m;
			m.x = px;
			m.z = pz;
			m.fx = plans[li].fx;
			m.fz = plans[li].fz;
			m.front = s.front;
			m.queued = o.shift;
			m.order = order;
			m.retries = fallback ? NO_RETRY : 0;
			m.group = groups[li];
			m.slowest = slowest;
			state.groups[groups[li]].ids.push_back(s.id);
			if (const auto old = state.held.find(s.id); old != state.held.end()) Uncap(s.id, old->second);
			if (cap && o.shift) m.capPending = true;                              // from when this order is next
			else if (cap && SetSpeed(*u, pace)) m.capped = true;                  // FRM-004 R3, FRM-001 v8 R11
			state.held[s.id] = m;
			Hold(s.id, true);
		}
	F::Plan plan;
	F::MakePlan(members, {o.x, o.z, o.fx, o.fz, o.kind, MU}, values.values, rankWidth, plan);
	// per layer: each layer's slowest top speed paces its own layer (ground and air separately). Member.fly is not
	// populated in Start(), so the layer is Info's fly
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
	Num dx = 0, dz = 0;
	F::RouteDirection(members, o.x, o.z, dx, dz);
	const int32_t group = plan.slots.empty() ? 0 : state.NewGroup(dx, dz, values.values.speed, gs->GetLuaSimFrame());
	for (const F::Slot& s : plan.slots) {
	const Num slowest = F::Slowest(members);
	const Num pace = F::GroupPace(slowest, values.values.speed);           // FRM-001 v8 R11
	std::vector<F::Slot> slots;
	Num faceX = 0, faceZ = 1;
	int32_t group = 0;
	// FRM-001 v10 (CAiFormationInstance::SetCoords): the centre alone moves. Every requested unit is already held
	// in one group (and no other held unit is of it), the normalised facing and the kind are unchanged and only the
	// centre differs, so the unit-to-slot assignment is kept and no plan is laid. Any other change lays a new plan.
	int32_t heldGroup = -1;
	bool oneGroup = !members.empty();
	for (const F::Member& m : members) {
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
		if (git != state.groups.end() && heldCount == members.size() && nfx == git->second.fx && nfz == git->second.fz
		    && F::KindOf(o.kind) == git->second.kind && !std::isnan(o.x) && !std::isnan(o.z)
		    && (o.x != git->second.cx || o.z != git->second.cz) && state.SetGroupCentre(heldGroup, o.x, o.z, MU)) {
			F::Group& g = state.groups[heldGroup];
			Num dx = 0, dz = 0;   // the move itself is new, as on the plan path below
			F::RouteDirection(members, o.x, o.z, dx, dz);
			g.dx = dx;
			g.dz = dz;
			g.speed = values.values.speed;
			g.orderFrame = gs->GetLuaSimFrame();
			g.backedUp = false;
			g.ids.clear();   // the loop below puts the members back, in slot order
			std::vector<F::Member> ordered = members;
			std::sort(ordered.begin(), ordered.end(), [](const F::Member& a, const F::Member& b) { return a.id < b.id; });
			for (const F::Member& m : ordered) {
				const F::HoldRecord& h = state.held[m.id];
				F::Slot s;
				s.cat = F::CategoryOf(m);
				s.id = m.id;
				s.across = h.across;
				s.behind = h.behind;
				F::SlotWorld(g.cx, g.cz, g.fx, g.fz, g.rx, g.rz, s.across, s.behind, MU, s.x, s.z);
				s.front = s.behind == 0;
				slots.push_back(s);
			}
			faceX = g.fx;
			faceZ = g.fz;
			group = heldGroup;
		}
	}
	if (group == 0) {
		F::Plan plan;
		F::MakePlan(members, {o.x, o.z, o.fx, o.fz, o.kind, MU}, values.values, rankWidth, plan);
		slots = std::move(plan.slots);
		faceX = plan.fx;
		faceZ = plan.fz;
		Num dx = 0, dz = 0;
		F::RouteDirection(members, o.x, o.z, dx, dz);
		group = slots.empty() ? 0 : state.NewGroup(dx, dz, values.values.speed, gs->GetLuaSimFrame());
		if (group != 0) {
			F::Group& g = state.groups[group];
			g.cx = o.x;
			g.cz = o.z;
			g.fx = plan.fx;
			g.fz = plan.fz;
			g.rx = plan.rx;
			g.rz = plan.rz;
			g.kind = plan.kind;
		}
	}
	std::vector<F::AssignedSlot> assigned;   // the slots this move has handed out, for the spiral below
	for (const F::Slot& s : slots) {
		CUnit* u = Doors::Unit(s.id);
		if (u == nullptr) continue;
		float px = s.x, pz = s.z;
		const bool fly = InfoOf(*u).fly;
		bool fallback = !CanStand(*u->unitDef, px, pz);
		if (fallback && !fly) {   // FRM-001 v10 (CAiFormationInstance::FindSlotFor): the first free cell round a blocked slot; air keeps its slot as it stands
			const Num sizeMu = InfoOf(*u).member.footprint;
			const F::FreeSlotFn isFree = [&u, &assigned, sizeMu](Num x, Num z) {
				return CanStand(*u->unitDef, static_cast<float>(x), static_cast<float>(z)) && F::PosIsFree(assigned, x, z, sizeMu, MU, false);
			};
			Num qx = px, qz = pz;
			if (F::FindFreeSlot(px, pz, MU, isFree, qx, qz)) {
				px = static_cast<float>(qx);
				pz = static_cast<float>(qz);
				fallback = false;
			}
		}
		if (fallback) {                     // section F item 6: to the destination; the HUD tells the player
			px = o.x;
			pz = o.z;
			const auto& params = teamHandler.Team(u->team)->modParams;
			const auto it = params.find("frm_unplaced");
			const float* n = it != params.end() ? std::get_if<float>(&it->second.value) : nullptr;
			Doors::TeamParam(u->team, "frm_unplaced", (n != nullptr ? *n : 0.0f) + 1, Doors::ALLIED);
		} else {
			assigned.push_back({px, pz, InfoOf(*u).member.footprint, fly});
		}
		const bool started = order == CMD_PATROL && PatrolStart(*u, o.shift);   // R25
		if (started) u = Doors::Unit(s.id);
		if (u == nullptr) continue;
		Give(*u, order, {px, Height(px, pz), pz}, (o.shift || started) ? SHIFT_KEY : 0);
		u = Doors::Unit(s.id);
		if (u == nullptr) continue;
		const bool fly = InfoOf(*u).fly;
		const Num slowest = fly ? airSlowest : groundSlowest;
		const Num pace = F::GroupPace(slowest, values.values.speed);           // FRM-001 v8 R11, per layer
		const bool cap = F::CapOnMove(o.travel, static_cast<int32_t>(plan.slots.size()), fly, pace, InfoOf(*u).member.speed);
		const bool cap = F::CapOnMove(o.travel, static_cast<int32_t>(slots.size()), InfoOf(*u).fly, pace, InfoOf(*u).member.speed);
		F::HoldRecord m;
		m.x = px;
		m.z = pz;
		m.across = s.across;
		m.behind = s.behind;
		m.fx = faceX;
		m.fz = faceZ;
		m.front = s.front;
		m.queued = o.shift;
		m.order = order;
		m.retries = fallback ? NO_RETRY : 0;
		m.group = group;
		m.slowest = slowest;
		state.groups[group].ids.push_back(s.id);
		if (const auto old = state.held.find(s.id); old != state.held.end()) Uncap(s.id, old->second);
		if (cap && o.shift) m.capPending = true;                              // from when this order is next
		else if (cap && SetSpeed(*u, pace)) m.capped = true;                  // FRM-004 R3, FRM-001 v8 R11; no move type or a refused member leaves it uncapped
		state.held[s.id] = m;
		Hold(s.id, true);
	}
	state.DropEmptyGroups();
	return out;
	return slots;
}

bool Formations::Allow(const Command& c, const CUnit& u, int32_t team, int32_t player) {
	const int32_t cmd = c.GetID();
	std::vector<float> p;
	for (unsigned i = 0; i < c.GetNumParams(); ++i) p.push_back(c.GetParam(i));
	if (cmd == CMD_FORMATION) {
		const bool shift = (c.GetOpts() & SHIFT_KEY) != 0;
		const F::BatchKey key = F::KeyOf(team, ParamsOf(p), shift);
		auto it = std::find_if(state.batches.begin(), state.batches.end(), [&key](const F::Batch& b) { return F::KeyOf(b.team, ParamsOf(b.params), b.shift) == key; });
		if (it == state.batches.end()) it = state.batches.insert(it, {team, shift, p, {}});
		if (std::find(it->units.begin(), it->units.end(), u.id) == it->units.end()) it->units.push_back(u.id);
		return false;
	}
	const auto held = state.held.find(u.id);
	if (held == state.held.end() || issuing) return true;
	const bool point = Positional(cmd) && p.size() >= 3;   // DESIGN: x, y, z
	if (F::OrderEndsHold(Ends(cmd), point, point ? p[0] : 0, point ? p[2] : 0, held->second, MU, player >= 0)) EndHold(u.id);   // DESIGN: x, z
	return true;
}

// ------------------------------------------------------------------ the frame

void Formations::RunPass(const std::string& name, int frame) {
	const ScopedTimer timer(hashString("KT1::Formations"));
	if (name == RINGS) {
		RingFrame(frame);
		return;
	}
	Serve();
	if (frame % Core::Rate::Every(LAG_S) == 0) Lags();
	std::vector<int32_t> keys;
	for (const auto& [id, m] : state.held) keys.push_back(id);
	for (const int32_t id : keys) {
		const auto it = state.held.find(id);
		if (it != state.held.end()) Rest(id, it->second, frame);
	}
}

void Formations::Serve() {
	const std::vector<F::Batch> list = std::move(state.batches);
	state.batches.clear();
	for (const F::Batch& b : list) {
		const F::FormationParams p = ParamsOf(b.params);
		MoveOrder o;
		o.x = p.x;
		o.z = p.z;
		o.fx = p.fx;
		o.fz = p.fz;
		o.kind = p.kind;
		o.travel = F::Travel(p.hasTravel, p.travel);
		o.shift = b.shift;
		o.order = static_cast<int32_t>(p.order);
		Move(b.units, o);
		++state.served;
		Doors::GameParam("frm_orders", static_cast<float>(state.served), Doors::PUBLIC);
		Doors::GameParam("frm_units", static_cast<float>(b.units.size()), Doors::PUBLIC);
	}
}

// FRM-001 v8 R11 to R14: each capped member's place is the group's median lag along the route; ahead of it a member slows,
// behind it a member goes at its own top speed, and while the slowest member is far behind the formed part waits; it also
// slows while faster members close from behind (FRM-001 v10 R16)
void Formations::Lags() {
	state.DropEmptyGroups();
	for (auto& [key, g] : state.groups) {
		std::vector<int32_t> ids, loose;
		for (const int32_t id : g.ids) {
			const auto it = state.held.find(id);
			const CUnit* u = Doors::Unit(id);
			if (it == state.held.end() || it->second.group != key || u == nullptr) continue;
			// FRM-005 v1: an attacking member shares no lane, so it is out of this pass (centre, median, speed); it stays capped
			if (it->second.capped) {
				if (F::SameFormationLayer(it->second.group, key, u->HaveTarget(), false)) ids.push_back(id);
			} else if (!it->second.capPending) loose.push_back(id);
		}
		if (ids.empty()) continue;
		// a member of a travelling group that lost its cap on the way (an at-rest step while it stood to fire on an attack-move, AI-005-F)
		// and is moving again off its slot: capped again
		for (const int32_t id : loose) {
			CUnit* u = Doors::Unit(id);
			F::HoldRecord& m = state.held[id];
			if (!F::SameFormationLayer(m.group, key, u->HaveTarget(), false)) continue;   // FRM-005 v1: attacking; re-capped once the target clears, moving off its slot
			if (F::OnSlot(F::OffSlot(m, u->pos.x, u->pos.z), MU) || F::Stopped(u->speed.x, u->speed.z)) continue;
			if (!F::CapOnMove(true, static_cast<int32_t>(g.ids.size()), InfoOf(*u).fly, F::GroupPace(m.slowest, g.speed), InfoOf(*u).member.speed)) continue;
			if (!SetSpeed(*u, F::GroupPace(m.slowest, g.speed))) continue;
			m.capped = true;
			m.boostSet = false;
			ids.push_back(id);
		}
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
			const Num lag = F::LagTo(cx, cz, u->pos.x, u->pos.z, g.dx, g.dz, MU) + F::PlaceOffset(F::LagTo(m.x, m.z, cx, cz, g.dx, g.dz, MU));
			lags.emplace_back(id, lag);
			values.push_back(lag);
			owns.push_back(InfoOf(*u).member.speed);
		}
		// 03-023: each capped member's live formation facts for the priority rules (lead, slot order, lag to the lead)
		for (const auto& [id, lag] : lags) {
			CUnit* u = Doors::Unit(id);
			CSupComGroundMoveType* mover = (u != nullptr)? dynamic_cast<CSupComGroundMoveType*>(u->moveType): nullptr;
			if (mover == nullptr) continue;
			const auto slot = std::find(g.ids.begin(), g.ids.end(), id);
			if (slot == g.ids.end()) continue;
			mover->SetFormationPriority(state.held[id].group, g.ids.front(), static_cast<int>(slot - g.ids.begin()), static_cast<float>(lag));
		}
		// MOV-PAR M-10: the original's continuous law in place of the place bands, the wait (R14) and the back-up (R15)
		if (SupComSimSwitch::Get("SupComFormationLaw", true)) {
			Num mean = 0, slowest = owns.empty() ? 0 : owns[0];
			for (size_t i = 0; i < values.size(); ++i) {
				mean = mean + values[i];
				slowest = std::min(slowest, owns[i]);
				// FRM-002 v2: the group's held slowest (the merged one, for a merged layer) drives the law too,
				// as the PlaceWant branch's pace does; the capped members' own minimum alone would undo a merge
				const Num held = state.held[ids[i]].slowest;
				if (held > 0) slowest = std::min(slowest, held);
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
					if (!airHas || owns[i] < airSlowest) airSlowest = owns[i];
					airHas = true;
				} else {
					groundLags.push_back(lags[i].second);
					if (!groundHas || owns[i] < groundSlowest) groundSlowest = owns[i];
					groundHas = true;
				}
			}
			const Num groundRef = F::MidpointLag(groundLags);
			const Num airRef = F::MidpointLag(airLags);
			for (size_t i = 0; i < lags.size(); ++i) {
				CUnit* u = Doors::Unit(lags[i].first);
				F::HoldRecord& m = state.held[lags[i].first];
				const Num want = F::LawWant(lags[i].second, mean, slowest, owns[i], InfoOf(*u).fly);
				const bool inForce = u->moveType == nullptr || u->moveType->GetMaxWantedSpeed() == static_cast<float>(want) / GAME_SPEED;
				const bool inForce = u->moveType == nullptr || u->moveType->GetMaxWantedSpeed() == static_cast<float>(want) / GAME_SPEED;   // FRM-002 v2: either layer
				const bool fly = InfoOf(*u).fly;
				const Num want = F::LawWant(lags[i].second, fly ? airRef : groundRef, fly ? airSlowest : groundSlowest, owns[i], fly);
				const bool inForce = u->moveType == nullptr || u->moveType->GetMaxWantedSpeed() == static_cast<float>(want) / GAME_SPEED;
				if (m.boostSet && m.boost == want && inForce) continue;
				m.boostSet = true;
				m.boost = want;
				SetSpeed(*u, want);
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
			// speed back to the unit's top speed, so the value in force is compared too (AI-005-F: the artillery ran uncapped;
			// FRM-002 v2: on either layer's move type)
			const bool inForce = u->moveType == nullptr || u->moveType->GetMaxWantedSpeed() == static_cast<float>(want) / GAME_SPEED;   // the setter divides
			if (m.boostSet && m.boost == want && inForce) continue;
			m.boostSet = true;
			m.boost = want;
			SetSpeed(*u, want);
		}
	}
}

// FRM-001 v9 R15: while a member faster than the slowest trails far behind just after the order, the formed part moves back
// along the route, backup_distance in all, done by backup_end_s after the order; then it moves forward. Once an order.
void Formations::Backup(F::Group& g, const std::vector<std::pair<int32_t, Num>>& lags, const std::vector<Num>& owns, Num slowestSpeed, Num place) {
	if (g.backedUp) return;
	const Num elapsed = static_cast<Num>(gs->GetLuaSimFrame() - g.orderFrame) / static_cast<Num>(GAME_SPEED);
	bool wanted = false;
	for (size_t i = 0; i < lags.size(); ++i) {
		const CUnit* u = Doors::Unit(lags[i].first);
		if (u != nullptr && F::BackupWanted(owns[i], slowestSpeed, lags[i].second - place, InfoOf(*u).backs, elapsed, g.speed)) wanted = true;
	}
	if (!wanted) return;
	g.backedUp = true;
	const int frames = static_cast<int>((g.speed.backupEndS - elapsed) * GAME_SPEED);
	for (const auto& [id, lag] : lags) {
		if (F::SlowestFar(lag - place)) continue;   // the trailing members come on; the formed part moves back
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
		state.held.erase(id);
		return;
	}
	const CGroundMoveType* mover = dynamic_cast<const CGroundMoveType*>(u->moveType);
	if (mover != nullptr && mover->KT1BackingUp()) return;   // R15: neither at rest nor to be sent to its slot again
	const CCommandQueue& q = Doors::Queue(*u);
	if (m.capPending && q.size() <= 1) {                // a queued order is now the unit's own
		const auto g = state.groups.find(m.group);
		m.capped = SetSpeed(*u, g != state.groups.end() ? F::GroupPace(m.slowest, g->second.speed) : m.slowest);
		m.capPending = false;
	}
	const Num off = F::OffSlot(m, u->pos.x, u->pos.z);
	if (!F::OnSlot(off, MU)) m.settledSet = false;
	const int32_t front = q.empty() ? 0 : q.front().GetID();
	const bool own = front == m.order || front == CMD_MOVE || front == Core::Orders::CUSTOM_WAYPOINT;
	switch (F::AtRest(m, Live(q) == 0, F::Stopped(u->speed.x, u->speed.z), off, MU, !q.empty(), own)) {
		case F::RestStep::Retry: Retry(*u, m, off, f); break;
		case F::RestStep::Turn: Turn(*u, m, f); break;
		case F::RestStep::OtherOrder: EndHold(id); break;
		default: break;
	}
}

// stopped short or pushed off: the slot again. An order given may end the unit and its hold: the record is not used after it.
void Formations::Retry(CUnit& u, F::HoldRecord& m, Num off, int32_t f) {
	if (!F::RetryDue(m, f, GAME_SPEED)) return;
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
	const Num want = math::atan2(m.fx, m.fz), have = math::atan2(u.frontdir.x, u.frontdir.z);
	const Num a = F::TurnStep(want, have, InfoOf(u).turnRate);
	u.ForcedSpin(float3(math::sin(a), 0.0f, math::cos(a)).SafeNormalize());   // KT1 lint: allow direct-write a rule without a check mode (SetUnitDirection)
	if (a == want && F::SettleEnds(m, f, GAME_SPEED)) {
		state.held.erase(u.id);
		Hold(u.id, false);
	}
}

// ------------------------------------------------------------------ group guards

void Formations::NoteGuard(const Command& c, const CUnit& u) {
	if (c.GetID() != CMD_GUARD || c.GetNumParams() != 1) return;
	const int32_t t = static_cast<int32_t>(c.GetParam(0));
	if (t == u.id || Doors::Unit(t) == nullptr) return;
	Orders::Internal::DropRing(u.id);       // a new guard order drops an old place
	const auto [it, made] = state.guards.try_emplace(t);
	if (made) it->second.frame = gs->GetLuaSimFrame();
	it->second.units.push_back(u.id);
}

void Formations::RingFrame(int32_t f) {
	std::vector<int32_t> due;
	for (const auto& [t, g] : state.guards) if (f > g.frame) due.push_back(t);
	for (const int32_t t : due) {
		const std::vector<int32_t> asked = std::move(state.guards[t].units);
		state.guards.erase(t);
		std::vector<int32_t> units;
		for (const int32_t id : asked) {
			const CUnit* u = Doors::Unit(id);
			if (u == nullptr) continue;
			const CCommandQueue& q = Doors::Queue(*u);
			for (size_t i = 0; i < std::min(q.size(), QUEUE_LOOK); ++i) {
				if (q.at(i).GetID() != CMD_GUARD || q.at(i).GetNumParams() == 0 || q.at(i).GetParam(0) != static_cast<float>(t)) continue;
				units.push_back(id);
				break;
			}
		}
		const CUnit* target = Doors::Unit(t);
		if (target != nullptr && F::RingsWanted(static_cast<int32_t>(units.size()))) Rings(*target, std::move(units));
	}
}

void Formations::Rings(const CUnit& target, std::vector<int32_t> units) {
	std::sort(units.begin(), units.end());
	std::vector<F::GuardUnit> list;
	std::vector<Num> footprints;
	for (const int32_t id : units) {
		const CUnit* u = Doors::Unit(id);
		list.push_back({id, u->pos.x, u->pos.z, InfoOf(*u).member.shield});
		footprints.push_back(Footprint(*u->unitDef));
	}
	std::vector<F::RingPlace> places;
	F::Places(footprints, guard, places);
	std::vector<Num> cosA(places.size()), sinA(places.size());
	for (size_t i = 0; i < places.size(); ++i) {
		const Num a = places[i].angle * math::DEG_TO_RAD;   // the Lua's math.rad
		cosA[i] = math::cos(a);
		sinA[i] = math::sin(a);
	}
	std::vector<F::GuardPlace> out;
	F::ChoosePlaces(places, cosA, sinA, target.pos.x, target.pos.z, list, MU, out);
	for (const F::GuardPlace& g : out) if (g.place >= 0) Orders::Internal::SetRing(g.unit, target.id, g.dx, g.dz);
}

// ORDER: 4700, no phase (its passes run at their layers); DESIGN: a free order after EconomyRules (4640)
KT1_REGISTER_SYSTEM(Formations, 4700, Formations)

} // namespace KT1
