/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core (LUA-FREE S15): the formation layout of gamedata/frm_layout.lua - which slots a formation move
// has, which unit takes which slot and where each slot lies in the world. Pure functions; the future rule
// (Rules/Formations) gathers the members and gives the orders. No engine include.
//
// Numbers are the Lua's: float (DetMath::LuaNumber, this engine's LUA_NUMBER) in the Lua's order of evaluation, so a
// check mode compares bit for bit. Every sort is a total order that ends on the unit id (the Lua's comparators), so
// std::sort gives the Lua's table.sort result whatever the input order. No trig here.
//
// Not here: L.Release (the HUD's right-drag, unsynced: step D20) and L.DefInfo (the rule reads the def facts once at
// load). The values (frm_values.lua frm, a fixture overlay) come in as LayoutValues.

#ifndef KT1_CORE_FORMATIONS_FORMATION_LAYOUT_H
#define KT1_CORE_FORMATIONS_FORMATION_LAYOUT_H

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"

namespace KT1::Core::Formations {

using Num = DetMath::LuaNumber;
using UnitId = int32_t;

// frm_layout.lua L.LINE, L.COMPACT
enum class Kind : uint8_t { Line = 0, Compact = 1 };
// FRM-001 v10: the formation type by layer; a flier is Air, every other unit (land, water, sub) counts as Surface
enum class FormationType : uint8_t { Surface = 0, Air = 1, Mixed = 2 };
// frm_layout.lua Cat(m); FRM-001 v10: shield / anti-air / intel (categorizeUnits.lua), appended
enum class Category : uint8_t { Front, Artillery, Missile, Support, Shield, AntiAir, Intel };
// REQ FRM-002 v2 roles (customParams frm_role); Other: a role string that is none of these (Cat: support)
enum class Role : uint8_t { Front, Artillery, Support, Other };
// REQ FRM-002 v2 layers: 0 ground (everything but air, naval included), 1 air; a formation move plans each apart
enum class Layer : uint8_t { Ground = 0, Air = 1 };

// one member (frm_layout.lua L.Plan members; L.DefInfo fields)
struct Member {
	UnitId id = -1;
	int32_t def = -1;          // the unit def id (m.kind); -1: none (m.kind == nil)
	Role role = Role::Support;
	bool missile = false;
	bool shield = false;       // FRM-001 v10: customParams frm_shield / frm_antiair / frm_intel == "1"
	bool antiAir = false;
	bool intel = false;
	Num footprint = 2;         // map units
	Num speed = 0;
	bool fly = false;
	int32_t airPriority = 8;   // frm_air_priority: 0 AA, 1 experimental, 2 anti-navy, 3 ground-attack, 4 bomber, 5 intel, 6 transport, 7 engineer, 8 remainder
	bool stratBomber = false;  // frm_strat_bomber == "1": a T3 bomber, laid first by the Compact (Growth) air layout
	bool water = false;
	bool sub = false;
	int32_t tier = 0;          // its place in its kind's order (MO4): a land unit's in a block, 1 to 4; an aircraft's in the chevrons, 1 to 3; 0: a kind without one
	char ship = 0;             // customParams frm_ship: its letter in BlockRows.h SHIP_QUEUES; 0: none given
	Num x = 0, z = 0;          // elmos
	Category cat = Category::Support;   // set by MakePlan (Cat), or by the row layout
};

// one slot (L.Slots out[], then L.Plan's world position)
struct Slot {
	Category cat = Category::Front;
	UnitId id = -1;
	Num across = 0, behind = 0;   // map units
	Num x = 0, z = 0;             // elmos (L.Plan)
	bool front = false;
	int32_t leaderPriority = 0;   // FRM-002 v2: its place in Assign's pairing order within its layer (0: none)
	int32_t startRow = 0;         // MO2b: from Slots, its row in its block (0: the front); from MakePlan, RowStart.h StartRow, 0 for every aircraft
	bool operator==(const Slot&) const = default;
};

// { F, step } of a row-step table (F.row.steps, F.blocks.land.steps)
struct StepPoint {
	Num footprint = 0, step = 0;
};
// F.blocks land A / B rows: { area_up_to (-1: any), width, rows }
struct LandBlockRow {
	Num areaUpTo = -1;
	int32_t width = 0;
};
// F.blocks naval A / B rows: { sea_up_to, sub_up_to, ship_width, sub_width }
struct NavalBlockRow {
	Num seaUpTo = -1, subUpTo = -1;
	int32_t shipWidth = 0, subWidth = 0;
};
// one { n, width } of the interpolated rank-width table (frm_values.lua V.rankWidth table form)
struct RankPoint {
	Num n = 0, width = 0;
};
// F.air (FRM-001 v10 air chevrons; formations.lua BlockBuilderAir / GetChevronPosition, our values near the Lua's)
struct AirValues {
	bool hasAir = false;
	Num halfStep = static_cast<Num>(0.52);        // was 0.5
	Num rowStep = static_cast<Num>(0.87);         // was 0.86603
	Num depthStep = static_cast<Num>(1.74);       // was 1.73205
	Num blockStep = static_cast<Num>(2.55);       // was 2.5
	Num stratFactor = static_cast<Num>(1.23);     // was 1.2
	Num gridFraction = static_cast<Num>(1.32);    // was 1.3
	Num gridAbsolute = static_cast<Num>(2.1);     // was 2
	int32_t chevronSize = 5;
	int32_t stratWideOver = 20;
	std::vector<int32_t> attackWidths;   // chevron columns per row (AttackChevronBlock)
	std::vector<int32_t> growthWidths;   // chevron columns per row (GrowthChevronBlock)
};

// frm_values.lua frm (or a fixture overlay). Absent tables are false/nil in the Lua: has* false.
// FRM-001 v8 R11 to R14 (gamedata/frm_values.lua frm.speed); 1, 1, 1 without the table: the pace is the slowest member's top speed
struct SpeedValues {
	Num paceFactor = 1;      // the group pace over the slowest member's top speed
	Num aheadShare = 1;      // a member ahead of its place, over the pace
	Num waitingShare = 1;    // the formed part while the slowest member is far behind, over the pace
	Num backupPeakShare = 0; // FRM-001 v9 R15: the formed part's backward speed, over the pace (0: no back-up)
	Num backupDistance = 0;  // map units it moves back
	Num backupEndS = 0;      // seconds after the order by which it stops moving back
};

struct LayoutValues {
	SpeedValues speed;
	Num spacingExtra = 0;
	bool hasRankGap = false;
	Num rankGap = 0;
	int32_t blockWidth = 1;
	int32_t singleKindRankMax = 0;
	// F.row (PTH-006 v5)
	bool hasRow = false;
	int32_t rowCount = 4;
	std::vector<Num> rowSlotX;              // slot_x, in steps
	std::vector<StepPoint> rowSteps;
	// F.blocks (PTH-006 v7 R6, R7)
	bool hasBlocks = false;
	Num separation = static_cast<Num>(2.28);   // the default BlockOf separation when the table has none (FRM-001 v10 section 2)
	bool hasLand = false;
	std::vector<StepPoint> landSteps;
	std::vector<LandBlockRow> landA, landB;
	bool hasNaval = false;
	Num navalSeparation = static_cast<Num>(1.15);   // PARITY:categorizeUnits.lua:247-252: a ship's size in cells, as `separation` for land
	Num navalStepFraction = static_cast<Num>(1.78), navalStepAbsolute = static_cast<Num>(4.1), navalLineBreak = static_cast<Num>(0.52);
	std::vector<NavalBlockRow> navalA, navalB;
	AirValues air;
	// FRM-001 v10 air chevrons (section 2; the readers' tables override, the defaults stand when absent)
	Num airChevronStep = static_cast<Num>(0.51);            // intra-chevron step
	Num airChevronColumnOffset = static_cast<Num>(2.54);    // per-column block offset
	Num airChevronRowFactor = static_cast<Num>(0.871);
	Num airChevronLengthFactor = static_cast<Num>(1.739);
	std::vector<Num> airAttackThresholds = {static_cast<Num>(20.5), static_cast<Num>(60.5), static_cast<Num>(170.5), static_cast<Num>(390.5), static_cast<Num>(760.5)};
	std::vector<Num> airGrowthThresholds = {static_cast<Num>(25.5), static_cast<Num>(95.5), static_cast<Num>(255.5), static_cast<Num>(545.5)};
	// FRM-001 v10 guard shield shares (section 2; GuardValues carries the same for ShieldIndices)
	Num guardShieldHalfShare = static_cast<Num>(0.193);
	Num guardShieldThirdShare = static_cast<Num>(0.133);
	Num guardShieldPoolOffset = static_cast<Num>(6.1);
	Num guardShieldStepEpsilon = static_cast<Num>(0.011);
};

// frm_values.lua V.rankWidth(t, n): the rank width for n units (a fixture's function form: the caller's own callable)
using RankWidthFn = std::function<int32_t(int32_t n)>;
int32_t RankWidthTable(std::span<const RankPoint> t, int32_t n);

Kind KindOf(Num k);                                   // L.Kind
bool Travel(bool present, Num v);                     // L.Travel
void Facing(Num fx, Num fz, Num& outX, Num& outZ);    // L.Facing
Category CategoryOf(const Member& m);                 // Cat
Num RowFootprint(const Member& m);                    // L.RowFootprint
Num AirFootprint(bool bomber, bool gunship, int32_t tech, bool excluded, Num fallback);   // FRM-001 v10: an air unit's formation footprint
Num RowStep(std::span<const StepPoint> steps, Num f); // L.RowStep
// GetChevronPosition, in formation units: across is signed floor(pos/2) by halfStep (negative on an even pos) plus
// signed floor(col/2) by blockStep (negative on an odd col); behind is -y ((colFloor^2 - offset) by rowStep, less len by depthStep)
void ChevronPoint(int32_t pos, int32_t col, int32_t len, const AirValues& A, Num& across, Num& behind);
void ChevronPoint(int32_t pos, int32_t col, int32_t len, const LayoutValues& F, Num& across, Num& behind);   // over F.air
Num Slowest(std::span<const Member> members);         // L.Slowest; 0: none (the Lua's nil; the gadget reads `or 0`)
Kind Shape(std::span<const Member> members, int32_t pick);   // L.Shape; pick < 0: none
Layer LayerOf(const Member& m);                       // FRM-002 v2: fly ? Air : Ground
// FRM-002 v2: the members of each layer, in the order given (each output cleared first)
void SplitByLayer(std::span<const Member> members, std::vector<Member>& ground, std::vector<Member>& air);
// FRM-002 v2: the unit with the strictly highest leader priority over 0 (a tie: the lowest unit id); -1: none
UnitId LeaderOf(std::span<const Slot> slots);
FormationType TypeOf(std::span<const Member> members);       // FRM-001 v10: by Member::fly; empty and no flier: Surface

// L.Block's result
struct Block {
	Num step = 0;
	int32_t width = 0;     // 0: no row of the table matched (the Lua's nil width)
	Num gap = 0;
	bool land = false;
	int32_t subWidth = 0;  // ships: the submarines' own block
};
bool BlockOf(std::span<const Member> members, Kind kind, const LayoutValues& F, Block& out);   // false: the Lua's nil

// L.Slots over members in id order with their cat set: fills `out`, returns the slot size. The row layout sets each
// member's cat to front, as the Lua does.
Num Slots(std::vector<Member>& members, Kind kind, const LayoutValues& F, const RankWidthFn& rankWidth,
          std::vector<Slot>& out);
// what the pairing of units and slots needs of the order
struct Pairing {
	Num fx = 0, fz = 1;           // the formation's facing, normalised
	Num headX = 0, headZ = 0;     // the way the units face now, summed; 0, 0: not known
	Num mu = 1;                   // elmos per map unit
};
// PARITY:faf-re ai/CAiFormationInstance.cpp:2960-3120, 3190-3198: which unit gets which slot. The shape is laid over the group where it
// stands; from the rear row to the front one, and in a row from its ends to its middle, each slot takes the nearest unit left. So the
// units ahead get the front row, and the last pairing, the leader, is the front row's middle. Within each category, size and air group;
// each input slot carries the id of the member it was built for.
void Assign(std::vector<Slot>& slots, std::span<const Member> members, const Pairing& o);

// L.Plan's result
struct Plan {
	FormationType type = FormationType::Surface;
	Kind kind = Kind::Line;
	Num fx = 0, fz = 1, rx = 1, rz = 0;
	Num slot = 0;
	std::vector<Slot> slots;   // in unit id order
};
struct PlanOrder {
	Num x = 0, z = 0;          // the destination, elmos
	Num fx = 0, fz = 0;        // the facing as given
	Num kind = 0;              // as given (L.Kind)
	Num mu = 1;                // elmos per map unit
	Num headX = 0, headZ = 0;  // Pairing's
};
// L.Plan: a member listed twice counts once
void MakePlan(std::span<const Member> members, const PlanOrder& o, const LayoutValues& F, const RankWidthFn& rankWidth,
              Plan& out);

// FRM-002 v2: one layer's group facts: its leader, slowest top speed, slot centre and extent (elmos, slot x/z)
struct LayerInfo {
	Layer layer = Layer::Ground;
	UnitId leader = -1;
	Num slowest = 0;
	Num cx = 0, cz = 0;
	Num extentX = 0, extentZ = 0;   // floored at 2.1 (InfoOfPlan), at 10.5 when merged (MergeLayers)
};
// FRM-002 v2: a layer plan's facts: centre the mean slot position, extent the slot span floored at 2.1 per axis
LayerInfo InfoOfPlan(Layer layer, const Plan& plan, Num slowest);
LayerInfo InfoOfPlan(Layer layer, const Plan& plan, std::span<const Member> members);
// FRM-002 v2: do the two layers' centres +- extents overlap on both axes?
bool Overlap(const LayerInfo& a, const LayerInfo& b);
// FRM-002 v2: on overlap the layers merge into the ground group's: both take the slower speed, the air leader
// follows the ground leader, both extents the larger floored at 10.5 and the air centre the ground centre
void MergeLayers(LayerInfo& ground, LayerInfo& air);
// PARITY:CAiFormationInstance.cpp:1416-1445, 3014-3015 whether aircraft and the rest stand together when the order is laid: each
// box lies round the mean place of its units now, as wide to each side as its shape, at least START_EXTENT_MIN (parity row MO4b)
inline constexpr Num START_EXTENT_MIN = 2;   // PARITY:CAiFormationInstance.cpp:1675-1692 map units
bool StartTogether(std::span<const Member> ground, std::span<const Member> air, const LayerInfo& g, const LayerInfo& a, Num mu);
// a slot's world place (L.Plan's loop): the centre plus its stored offset, `mu` elmos a map unit
void SlotWorld(Num cx, Num cz, Num fx, Num fz, Num rx, Num rz, Num across, Num behind, Num mu, Num& x, Num& z);
// one slot already handed out (CAiFormationInstance SAssignedLocInfo): its place, its size in map units and its layer (fly: air)
struct AssignedSlot {
	Num x = 0, z = 0;
	Num sizeMu = 0;
	bool fly = false;
};
// CAiFormationInstance::PosIsFree: no assigned slot of the candidate's layer within max(assigned size, candidate size)
// map units of it on both axes (strict, both axes)
bool PosIsFree(std::span<const AssignedSlot> assigned, Num x, Num z, Num sizeMu, Num mu, bool fly);
// The slots handed out so far, kept in a hash grid so a probe tests only its neighbours instead of every slot (PosIsFree
// over a 2,000-unit order scanned all of them per spiral probe). IsFree gives exactly PosIsFree(All(), ...): the same
// boolean for any input (non-finite values and a reach wider than the grid fall back to the linear scan).
constexpr int32_t SPIRAL_RINGS = 22;                      // the rings FindFreeSlot's probe cap reaches (FormationLayout.cpp checks it)
using SpiralRows = std::array<uint64_t, 2 * SPIRAL_RINGS + 1>;
class AssignedGrid {
public:
	explicit AssignedGrid(Num cell);
	void Add(const AssignedSlot& s);
	bool IsFree(Num x, Num z, Num sizeMu, Num mu, bool fly) const;
	// kt1findplace 1: IsFree for every spot of the spiral round (reqX, reqZ) in one go. rows[dx + SPIRAL_RINGS] has bit dz + SPIRAL_RINGS
	// set where IsFree is false. False: not worked out (values that are not finite), ask IsFree
	bool SpiralTaken(Num reqX, Num reqZ, Num sizeMu, Num mu, bool fly, SpiralRows& rows) const;
	size_t Size() const { return all_.size(); }
	const std::vector<AssignedSlot>& All() const { return all_; }
private:
	int64_t Key(int32_t cx, int32_t cz) const;
	int32_t Cell(double v) const;
	double cell_;
	Num widest_ = 0;   // the widest finite sizeMu added
	std::vector<AssignedSlot> all_;
	std::vector<uint32_t> loose_;   // non-finite entries: tested every time
	std::unordered_map<int64_t, std::vector<uint32_t>> cells_;
};
// CAiFormationInstance::FindSlotFor's spiral: the first free cell around (reqX, reqZ), (dx, dz) map units out
// (ring by ring, the original's probe order); isFree is the caller's test of a candidate; false: none in the probe cap
using FreeSlotFn = std::function<bool(Num x, Num z)>;
bool FindFreeSlot(Num reqX, Num reqZ, Num mu, const FreeSlotFn& isFree, Num& outX, Num& outZ);
// a ground unit's place (PARITY:CAiFormationInstance.cpp:4067-4090): its own slot when it can stand there and no unit before it was given that
// place, else the spiral's first such cell. The place is noted in `assigned`. False: none, nothing noted
// `inOneGo` (kt1findplace 1): the outer rings are tested against one picture of the places given before, for the same place in the end
bool TakeSlot(Num reqX, Num reqZ, Num sizeMu, Num mu, const FreeSlotFn& canStand, AssignedGrid& assigned, Num& outX, Num& outZ, bool inOneGo = false);

// 03-035 (CAiFormationInstance, FRM-002 v2): one formation order planned per layer. Ground (land, naval) and air are
// laid apart around the destination, each with its own slot grid and its own leader (LeaderOf; none: its lowest id).
// When the two layers overlap they merge (MergeLayers): the air group follows the ground leader and both take the
// slower top speed, so the fliers keep pace with the army instead of flying ahead. Returns whether merged.
struct LayerPlans {
	Plan ground, air;
	LayerInfo groundInfo, airInfo;
	bool hasGround = false, hasAir = false, merged = false;
};
bool PlanLayers(std::span<const Member> members, const PlanOrder& o, const LayoutValues& F, const RankWidthFn& rankWidth,
                LayerPlans& out);
// 03-047 (CAiFormationInstance::Update): slots re-planned as the formation centre moves. The slot set (category,
// across, behind) stays; the units are paired to it again by Assign around the live centre and right vector, so a
// unit the route has swapped across takes the slot on its own side. Returns the ids whose slot changed (sorted).
std::vector<UnitId> Replan(std::vector<Slot>& slots, std::span<const Member> members, Num cx, Num cz, Num rx, Num rz);
// 03-047: a re-plan is due every REPLAN_S seconds after the order frame
constexpr Num REPLAN_S = 3;
// only without a leader (SupComFormationLeader 0): behind one the places move with it and each member keeps its own
inline bool ReplansOnTimer(bool followsLeader) { return !followsLeader; }
bool ReplanDue(int32_t frame, int32_t orderFrame, int32_t fps, int32_t visitSteps = 1);
// a member of the ships' block: a def with a ship letter (frm_ship). Our ship defs carry no minWaterDepth, so that field alone sent every ship to
// the land block (row MO4: six frigates stood in one line)
constexpr bool StandsWithShips(float minWaterDepth, char ship) { return ship != '\0' || minWaterDepth >= 1.0f; }
// 03-049: a def's anti-air flag when its customParams give none: it has weapons and every one may only target air
// (each onlyTargetCategory mask non-zero and within the air mask)
bool AntiAirByWeapons(std::span<const uint32_t> onlyTargetMasks, uint32_t airMask);
// FRM-001: a def's intel flag (the rear class). PARITY: lua.nx2 lua/shared/formations/categorizeUnits.lua 10 gives it to
// every land scout, armed or not. frm_intel decides when given; else a land def that may not cause a back-up
// (frm_backup "0", which the unit data gives to scouts alone). Aircraft keep the class their params name.
bool IntelByParams(std::string_view intel, std::string_view backup, bool fly);

// L.Key: the batch key of one formation order (team, shift, rounded destination and facing, kind, travel, order)
struct BatchKey {
	int32_t team = 0, shift = 0;
	Num x = 0, z = 0, fx = 0, fz = 0;
	int32_t kind = 0, travel = 0;
	Num order = 0;
	Num layX = 0, layZ = 0;   // the slots' origin
	bool operator==(const BatchKey&) const = default;
};
struct FormationParams {   // the order's params L.P_* (present: the param is there)
	Num x = 0, z = 0, fx = 0, fz = 0, kind = 0, order = 0;
	bool hasTravel = false;
	Num travel = 0;
	// DS-000095: x, z is the point the order was given at; an order may lay its slots from another origin (none of ours does now)
	bool hasOrigin = false;
	Num originX = 0, originZ = 0;
	Num LayX() const { return hasOrigin ? originX : x; }
	Num LayZ() const { return hasOrigin ? originZ : z; }
};
BatchKey KeyOf(int32_t team, const FormationParams& p, bool shift);

} // namespace KT1::Core::Formations

#endif
