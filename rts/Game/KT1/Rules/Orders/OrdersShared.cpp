/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: the calls of OrdersInternal.h that work whether or not system Orders is on (LUA-FREE S11): the family's
// config and def facts, built on first use, the queue reads, the orders the family gives and its refusals.

#include "OrdersInternal.h"
#include "Game/KT1/Core/Orders/QueuePrefix.h"
#include "Game/KT1/Core/Orders/TurnStep.h"

#include "Game/KT1/Core/Orders/OrdersSave.h"
#include "Game/KT1/Core/Formations/FormationLayout.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/Check.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1::Orders::Internal {

namespace {

using Core::Orders::AcceptWord;
using Core::Orders::CommandKind;
using Core::Orders::DefFacts;
using Core::Orders::DefFlag;
using Core::Orders::OrdersConfig;

constexpr float HALF_FOOTPRINT = SQUARE_SIZE / 2;   // DESIGN: elmos of half footprint per footprint square (the Lua's 4)

struct Shared {
	std::unique_ptr<OrdersConfig> config;
	std::vector<DefFacts> defs;                      // empty: to be built
	std::vector<std::string> handedAccepts;          // by unit def id; empty: the game handed none
	std::vector<float> handedAdvance;                // by unit def id, elmos; 0: the game handed none
	bool hasHanded = false;                          // HandValues was called: `handed` is over orders.json
	HandedValues handed{};
};

Shared& Data() {
	static Shared shared;
	return shared;
}

OrdersConfig& MutableConfig() {
	Shared& s = Data();
	if (s.config == nullptr) s.config = std::make_unique<OrdersConfig>(KT1::Data::Load<OrdersConfig>("orders"));
	return *s.config;
}

// ---- unit defs ------------------------------------------------------------------------------------------------------

const std::string* Param(const spring::unordered_map<std::string, std::string>& params, const char* key) {
	const auto it = params.find(key);
	return (it == params.end()) ? nullptr : &it->second;
}

bool Is(const UnitDef& ud, const char* key, const char* value) {
	const std::string* p = Param(ud.customParams, key);
	return p != nullptr && *p == value;
}

// the Lua's tonumber of a custom parameter
bool NumberOf(const spring::unordered_map<std::string, std::string>& params, const char* key, float& out) {
	const std::string* p = Param(params, key);
	return p != nullptr && KT1::Data::ReadNumber(*p, out) == KT1::Data::NumberError::Ok;
}

bool IsNaval(const UnitDef& ud) {
	if (!ud.canmove || ud.canfly || ud.pathType == -1u) return false;
	const std::string* classes = Param(ud.customParams, "target_classes");   // DS-000031
	return Core::Orders::NavalBody(moveDefHandler.GetMoveDefByPathType(ud.pathType)->speedModClass == MoveDef::Ship,
		classes != nullptr && Core::Orders::HasClass(*classes, "seafarer"));
}

void SetBodyFlags(const UnitDef& ud, DefFacts& d) {
	const bool command = Is(ud, "command_unit", "1");
	d.Set(DefFlag::CanMove, ud.canmove);
	d.Set(DefFlag::CanFly, ud.canfly);
	d.Set(DefFlag::Building, ud.IsBuildingUnit());
	d.Set(DefFlag::Factory, ud.IsFactoryUnit());
	d.Set(DefFlag::FactoryOrPlant, ud.IsFactoryUnit() || Is(ud, "plant", "1"));
	d.Set(DefFlag::QueueUnbuilt, Is(ud, "ord_queue_unbuilt", "1"));   // PARITY:faf-re Sim.cpp (queue-while-built category)
	d.Set(DefFlag::CommandUnit, command);
	d.Set(DefFlag::Reclaimable, !Is(ud, "eco_reclaimable", "0"));
	d.Set(DefFlag::Submarine, Is(ud, "supcom_submarine", "1"));
	d.Set(DefFlag::StartsSubmerged, Is(ud, "supcom_start_submerged", "1"));
	d.Set(DefFlag::OwnMove, Is(ud, "supcom_move", "1"));
	d.Set(DefFlag::StayInWater, Is(ud, "supcom_stay_in_water", "1"));
	d.Set(DefFlag::Naval, IsNaval(ud));
}

void SetWorkFlags(const UnitDef& ud, DefFacts& d) {
	const bool works = ud.buildSpeed > 0;
	d.Set(DefFlag::Repairs, ud.canRepair && ud.repairSpeed > 0);
	d.Set(DefFlag::IsBuilder, ud.IsBuilderUnit());
	d.Set(DefFlag::Assists, works && (ud.IsBuilderUnit() || ud.canAssist));
	d.Set(DefFlag::Reclaims, works && ud.canReclaim);
	d.Set(DefFlag::CanReclaim, ud.canReclaim);
	d.Set(DefFlag::Captures, works && ud.canCapture);
	d.Set(DefFlag::Engineer, works && ud.IsBuilderUnit() && ud.canmove && !ud.IsFactoryUnit());
}

void SetTransport(const UnitDef& ud, const OrdersConfig& config, DefFacts& d) {
	float land = 0, cargo = 0, interval = 0;
	d.Set(DefFlag::Transport, ud.IsTransportUnit() || ud.transportCapacity > 0);
	d.Set(DefFlag::AirLoadHeight, Param(ud.customParams, "supcom_air_load_height") != nullptr);
	d.Set(DefFlag::UnloadAll, Is(ud, "supcom_unload_all", "1"));
	d.Set(DefFlag::UnloadPaced, NumberOf(ud.customParams, "spc_unload_interval", interval) && interval > 0);
	// the defs' row is air_idle_land_delay (CarryAir pushes it into the move type at creation); supcom_air_idle_land_delay
	// is only the move type's start value, set by test fixtures
	d.Set(DefFlag::IdleLands, Is(ud, "supcom_air", "1") && (NumberOf(ud.customParams, "air_idle_land_delay", land)
		|| NumberOf(ud.customParams, "supcom_air_idle_land_delay", land)));
	if (ud.transportCapacity > 0 && NumberOf(ud.customParams, "air_land_short_gap", land)
			&& NumberOf(ud.customParams, "air_cargo_short_gap", cargo)) {
		d.landShortGap = land;
		d.cargoShortGap = cargo;
	}
	const std::string* code = Param(ud.customParams, "eco_code");
	for (size_t i = 0; code != nullptr && i < config.transport.codes.size(); ++i) {
		if (config.transport.codes[i].code == *code) d.transportRow = static_cast<int32_t>(i);
	}
}

// a harmless pointer (11-129): every non-interceptor weapon deals 0 damage, or ord_escort_halt is set on the
// unit or on a non-interceptor weapon; its range is not reach and the unit is not armed; escortHalt is the scan
// radius it halts at (customParams ord_escort_halt, map units, else the pointer's own range), elmos
void SetWeapons(const UnitDef& ud, const OrdersConfig& config, DefFacts& d) {
	bool any = false;          // a non-interceptor weapon seen
	bool allZero = true;
	float pointerRange = 0;    // the longest zero-damage non-interceptor range, elmos
	float unitHalt = 0, weaponHalt = 0;
	if (!NumberOf(ud.customParams, "ord_escort_halt", unitHalt)) unitHalt = 0;   // none handed
	for (unsigned i = 0; i < ud.NumWeapons(); ++i) {
		const WeaponDef* wd = ud.GetWeapon(i).def;
		if (i == 0) d.primaryRange = wd->range;
		float damage = wd->damages.GetDefault();
		for (int t = 1; t < wd->damages.GetNumTypes(); ++t) damage = std::max(damage, wd->damages.Get(t));
		const bool zero = damage <= 0;
		if (Param(wd->customParams, "interceptor") == nullptr) {
			any = true;
			float handed = 0;
			if (NumberOf(wd->customParams, "ord_escort_halt", handed) && handed > 0)
				weaponHalt = std::max(weaponHalt, handed);
			if (zero) {
				pointerRange = std::max(pointerRange, wd->range);
			} else {
				allZero = false;
				d.reach = std::max(d.reach, wd->range);
			}
		}
		const std::string* arc = Param(wd->customParams, "arc");
		if (arc != nullptr && *arc == "high") d.Set(DefFlag::IndirectFire, true);
		float scan = 0;
		if (d.scanPeriodS <= 0 && NumberOf(wd->customParams, "scan_interval", scan) && scan > 0) d.scanPeriodS = scan;
	}
	const float haltMu = unitHalt > 0 ? unitHalt : weaponHalt;
	if ((any && allZero) || haltMu > 0) {
		d.Set(DefFlag::PointerOnly, true);
		d.escortHalt = haltMu > 0 ? haltMu * config.elmos_per_mu : pointerRange;
	}
}

// ORD-010 R6: customParams ord_accepts, else what the game handed over, else the config's row for the def's eco code
void SetAccepts(const UnitDef& ud, const OrdersConfig& config, DefFacts& d) {
	const std::string* list = Param(ud.customParams, "ord_accepts");
	const std::vector<std::string>& handed = Data().handedAccepts;
	if (list == nullptr && ud.id < static_cast<int>(handed.size()) && !handed[ud.id].empty()) list = &handed[ud.id];
	const std::string* code = Param(ud.customParams, "eco_code");
	for (size_t i = 0; list == nullptr && code != nullptr && i < config.accepts.size(); ++i) {
		if (config.accepts[i].code == *code) list = &config.accepts[i].words;
	}
	if (list != nullptr) {
		d.Set(DefFlag::HasAccepts, true);
		d.accepts = Core::Orders::ParseAccepts(*list);
	}
	// as the reference: whatever builds or upgrades can be paused, whether or not its list says so
	if (ud.buildSpeed > 0.0f || Param(ud.customParams, "eco_upgrade_to") != nullptr)
		d.accepts |= Core::Orders::BitOf(Core::Orders::AcceptWord::Pause);
	const std::string* spec = Param(ud.customParams, "spc_accepts");
	if (spec != nullptr && !spec->empty()) {
		d.Set(DefFlag::HasSpecAccepts, true);
		d.specAccepts = Core::Orders::ParseAccepts(*spec);
	}
	// OR9a, PARITY:faf-re CUnitPatrolTask.cpp:549 (the original's PATROLHELPER units): who takes a reclaim order. A carrier or
	// submarine with a build rate for its silo or deck does not; a def without a list goes by its reclaim ability
	d.Set(DefFlag::PatrolHelper, d.Has(DefFlag::HasSpecAccepts)
		? (d.specAccepts & Core::Orders::BitOf(Core::Orders::AcceptWord::Reclaim)) != 0 : d.Has(DefFlag::Reclaims));
}

DefFacts FactsOf(const UnitDef& ud, const OrdersConfig& config) {
	DefFacts d;
	SetBodyFlags(ud, d);
	SetWorkFlags(ud, d);
	SetTransport(ud, config, d);
	SetWeapons(ud, config, d);
	SetAccepts(ud, config, d);
	float seen = 0, tier = 0;
	d.vision = NumberOf(ud.customParams, "int_vision", seen) ? seen * config.elmos_per_mu : ud.losRadius;
	Core::Orders::GuardScanFacts scan;
	scan.handed = NumberOf(ud.customParams, "guard_scan_radius", scan.handedMu);
	scan.structure = !ud.canmove;
	const std::string* classes = Param(ud.customParams, "target_classes");   // DS-000023: engineers only
	d.Set(DefFlag::Chief, classes != nullptr && Core::Orders::HasClass(*classes, "chief"));
	scan.mobileBuilder = ud.canmove && ud.buildSpeed > 0.0f && ud.builder && classes != nullptr && Core::Orders::EngineerClass(*classes);
	scan.armed = ud.NumWeapons() > 0 && d.primaryRange > 0 && !d.Has(DefFlag::PointerOnly);
	// Use the same fallback as formations. A mixed loadout is not a dedicated AA unit.
	const std::string* aa = Param(ud.customParams, "frm_antiair");
	if (aa != nullptr && !aa->empty()) scan.antiAir = *aa == "1";
	else if (scan.armed) {
		std::vector<uint32_t> masks;
		for (unsigned i = 0; i < ud.NumWeapons(); ++i) masks.push_back(static_cast<uint32_t>(ud.GetWeapon(i).onlyTargetCat));
		scan.antiAir = Core::Formations::AntiAirByWeapons(masks, CCategoryHandler::Instance()->GetCategory("AIR"));
	}
	scan.naval = d.Has(DefFlag::Naval);
	scan.land = ud.canmove && !ud.canfly && !scan.naval;
	scan.primaryRangeMu = d.primaryRange / config.elmos_per_mu;
	if (NumberOf(ud.customParams, "tier", tier)) d.tier = static_cast<int32_t>(tier);
	float amoveStrip = 0;   // 11-003: an attack-move strip set on the unit, map units
	if (NumberOf(ud.customParams, "ord_guard_scan", amoveStrip) && amoveStrip > 0) d.amoveStrip = amoveStrip * config.elmos_per_mu;
	else if (scan.handed && scan.handedMu > 0) d.amoveStrip = scan.handedMu * config.elmos_per_mu;
	float leashMu = 0;      // PARITY:MOVE-ATK-3 the original's GuardReturnRadius set on the unit, map units
	if (NumberOf(ud.customParams, "guard_return_radius", leashMu) && leashMu >= 0) d.amoveLeash = leashMu * config.elmos_per_mu;
	d.Set(DefFlag::LandAntiAir, scan.land && scan.antiAir);
	scan.tier = d.tier;
	scan.experimental = d.tier >= config.fire.experimental_tier;
	d.guardScan = Core::Orders::GuardScanRadiusMu(scan) * config.elmos_per_mu;
	float leash = Core::Orders::GUARD_RETURN_MU;   // guard-leash
	NumberOf(ud.customParams, "guard_return_radius", leash);
	d.guardReturn = leash * config.elmos_per_mu;
	// Dedicated mobile bubble escorts only. A transport or tank with an
	// incidental shield still keeps its ordinary assist position.
	const auto* code = Param(ud.customParams, "eco_code");
	if (ud.canmove && !ud.canfly && code && code->find("-SHIELD-") != std::string::npos && Is(ud, "shd_kind", "bubble")) {
		float radius = 0, height = 0;
		if (NumberOf(ud.customParams, "shd_radius", radius)) d.coverRadius = radius * config.elmos_per_mu;
		if (NumberOf(ud.customParams, "shd_center_height", height)) d.coverHeight = height * config.elmos_per_mu;
	}
	d.buildReach = ud.buildDistance;
	d.speed = ud.speed;
	d.halfX = ud.xsize * HALF_FOOTPRINT;
	d.halfZ = ud.zsize * HALF_FOOTPRINT;
	for (const Core::Orders::WaypointUnit& w : config.waypoint.units) {
		if (w.unit == ud.name) d.waypointAdvance = w.advance_mu * config.elmos_per_mu;
	}
	return d;
}

// ---- queues ---------------------------------------------------------------------------------------------------------

const CCommandQueue& QueueOf(const CUnit& u) {
	// CUnitLoader::NewCommandAI gives a CFactoryCAI to these defs and no others; asked for every unit each step, so no dynamic_cast
	return u.unitDef->IsFactoryUnit() ? static_cast<const CFactoryCAI*>(u.commandAI)->newUnitCommands : u.commandAI->commandQue;
}

} // namespace

const Core::Orders::OrdersConfig& Config() { return MutableConfig(); }

void HandValues(const HandedValues& v) {
	Data().hasHanded = true;
	Data().handed = v;
	OrdersConfig& config = MutableConfig();
	config.guard.check_s = v.guardCheckS;
	config.patrol.patrol_check_s = v.patrolCheckS;
	config.patrol.fight_check_s = v.fightCheckS;
	config.patrol.repair_threshold = v.repairThreshold;
	if (v.massGate > 0) config.patrol.mass_gate = v.massGate;
	if (v.energyGate > 0) config.patrol.energy_gate = v.energyGate;
	if (v.pursuitMu > 0) config.patrol.pursuit_limit_mu = v.pursuitMu;
	config.arrival_radius_mu = v.arrivalMu;
	config.selfdestruct_delay_s = v.selfDestructS;
	config.waypoint.step_all = v.stepAll;
}

void HandArrivalRadius(float mapUnits) {
	MutableConfig().arrival_radius_mu = mapUnits;
	QueueValuesChanged();
}

const std::vector<Core::Orders::DefFacts>& Defs() {
	Shared& s = Data();
	if (!s.defs.empty()) return s.defs;
	const OrdersConfig& config = Config();
	const int count = unitDefHandler->NumUnitDefs();
	s.defs.assign(count + 1, DefFacts{});
	for (int id = 1; id <= count; ++id) {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
		if (ud != nullptr) s.defs[id] = FactsOf(*ud, config);
		if (id < static_cast<int>(s.handedAdvance.size()) && s.handedAdvance[id] > 0) s.defs[id].waypointAdvance = s.handedAdvance[id];
	}
	return s.defs;
}

void ResetShared() {
	ResetAutoSurface();
	ResetCoordinated();
	Shared& s = Data();
	s.config.reset();
	s.defs.clear();
	s.handedAccepts.clear();
	s.handedAdvance.clear();
	s.hasHanded = false;
	s.handed = HandedValues{};
}

void SaveShared(Core::Orders::RuleSave& out) {
	const Shared& s = Data();
	out.hasHanded = s.hasHanded;
	const HandedValues& h = s.handed;
	out.handed = {h.guardCheckS, h.patrolCheckS, h.fightCheckS, h.repairThreshold, h.arrivalMu, h.selfDestructS, h.stepAll, h.massGate, h.energyGate, h.pursuitMu};
	out.accepts = s.handedAccepts;
	out.advance = s.handedAdvance;
}

// LoadRule kept both lists within the defs. The config is orders.json's until HandValues: the caller copies it first.
void LoadShared(const Core::Orders::RuleSave& in) {
	ResetAutoSurface();
	Shared& s = Data();
	s.handedAccepts = in.accepts;
	s.handedAdvance = in.advance;
	s.defs.clear();
	if (!in.hasHanded) return;
	const Core::Orders::HandedSave& h = in.handed;
	HandValues({h.guardCheckS, h.patrolCheckS, h.fightCheckS, h.repairThreshold, h.arrivalMu, h.selfDestructS, h.stepAll, h.massGate, h.energyGate, h.pursuitMu});
}

bool HandWaypointAdvance(int unitDefId, float elmos) {
	if (unitDefId <= 0 || unitDefId > static_cast<int>(unitDefHandler->NumUnitDefs())) return false;
	Shared& s = Data();
	if (unitDefId >= static_cast<int>(s.handedAdvance.size())) s.handedAdvance.resize(unitDefId + 1, 0.0f);
	s.handedAdvance[unitDefId] = elmos;
	s.defs.clear();
	return true;
}

bool HandAccepts(int unitDefId, std::string_view words) {
	if (unitDefId <= 0 || unitDefId > static_cast<int>(unitDefHandler->NumUnitDefs())) return false;
	Shared& s = Data();
	if (unitDefId >= static_cast<int>(s.handedAccepts.size())) s.handedAccepts.resize(unitDefId + 1);
	s.handedAccepts[unitDefId] = std::string(words);
	s.defs.clear();
	return true;
}

Core::Orders::CommandKind KindOf(int commandID) {
	if (commandID < 0) return CommandKind::Build;
	switch (commandID) {
		case CMD_STOP: return CommandKind::Stop;
		case CMD_WAIT: return CommandKind::Wait;
		case CMD_MOVE: return CommandKind::Move;
		case CMD_PATROL: return CommandKind::Patrol;
		case CMD_FIGHT: return CommandKind::Fight;
		case CMD_ATTACK: return CommandKind::Attack;
		case CMD_AREA_ATTACK: return CommandKind::AreaAttack;
		case CMD_MANUALFIRE: return CommandKind::ManualFire;
		case CMD_GUARD: return CommandKind::Guard;
		case CMD_REPAIR: return CommandKind::Repair;
		case CMD_RECLAIM: return CommandKind::Reclaim;
		case CMD_CAPTURE: return CommandKind::Capture;
		case CMD_RESURRECT: return CommandKind::Resurrect;
		case CMD_LOAD_UNITS: return CommandKind::LoadUnits;
		case CMD_LOAD_ONTO: return CommandKind::LoadOnto;
		case CMD_UNLOAD_UNIT: return CommandKind::UnloadUnit;
		case CMD_UNLOAD_UNITS: return CommandKind::UnloadUnits;
		case CMD_FIRE_STATE: return CommandKind::FireState;
		case CMD_MOVE_STATE: return CommandKind::MoveState;
		case CMD_IDLEMODE: return CommandKind::IdleMode;
		case CMD_SELFD: return CommandKind::SelfDestruct;
		case CMD_INSERT: return CommandKind::Insert;
		case CMD_REMOVE: return CommandKind::Remove;
		default: return Core::Orders::CustomKind(commandID);
	}
}

Core::Orders::OrderView ViewOf(const ::Command& command) {
	Core::Orders::OrderView v;
	v.id = command.GetID();
	v.kind = KindOf(v.id);
	v.tag = command.GetTag();
	v.options = command.GetOpts();
	v.internal = command.IsInternalOrder();
	v.shift = (v.options & SHIFT_KEY) != 0;
	const unsigned n = command.GetNumParams();
	v.numParams = static_cast<uint8_t>(std::min<unsigned>(n, UINT8_MAX));
	for (unsigned i = 0; i < n && i < v.params.size(); ++i) v.params[i] = command.GetParam(i);
	return v;
}

const ::Command* FrontOf(const CUnit& unit) {
	const CCommandQueue& queue = QueueOf(unit);
	return queue.empty() ? nullptr : &queue.front();
}

int32_t QueueCount(const CUnit& unit) {
	return static_cast<int32_t>(QueueOf(unit).size());
}

void ReadTurnPrefix(const CUnit& unit, Core::Orders::TurnUnit& out) {
	Core::Orders::ReadPrefix(out, QueueOf(unit), ViewOf);
}

bool ReadTurnFront(const CUnit& unit, const Core::Orders::DefFacts* def, Core::Orders::TurnUnit& out) {
	return Core::Orders::ReadFrontOrPrefix(out, QueueOf(unit), ViewOf,
		[def](const Core::Orders::OrderView& front) { return Core::Orders::FrontIsEnough(front, def); });
}

void ReadQueue(int unit, int max, std::vector<Core::Orders::OrderView>& out) {
	out.clear();
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return;
	for (const ::Command& c : QueueOf(*u)) {
		if (max >= 0 && static_cast<int>(out.size()) >= max) return;
		out.push_back(ViewOf(c));
	}
}

bool Give(int unit, int commandID, std::span<const float> params, std::uint8_t options) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	if (Core::Orders::State* state = State(); state != nullptr) {
		Core::Orders::OrderIssue issue;
		issue.unit = unit;
		issue.id = commandID;
		issue.options = options;
		issue.numParams = static_cast<uint8_t>(std::min(params.size(), issue.params.size()));
		std::copy_n(params.begin(), issue.numParams, issue.params.begin());
		state->issued.push_back(issue);
	}
	if (!Check::MayWrite()) return false;
	::Command c(commandID, options);
	for (const float p : params) c.PushParam(p);
	// as Spring.GiveOrderToUnit gives it, so the Allow chains see the same call
	u->commandAI->GiveCommand(c, -1, true, true);   // KT1 lint: allow direct-write a validator has no SimContext; MayWrite is asked above
	return true;
}

void Refuse(int unit, const char* reason, int frame) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || !Check::MayWrite()) return;
	LuaRulesParams::Param& why = u->modParams["cmb_refused"];   // as Spring.SetUnitRulesParam writes them (private)
	why.value.emplace<std::string>(reason);
	LuaRulesParams::Param& when = u->modParams["cmb_refused_frame"];
	when.value.emplace<float>(static_cast<float>(frame));
}

} // namespace KT1::Orders::Internal
