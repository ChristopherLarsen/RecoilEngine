/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS, steps S05 and S10 on mode (game-build docs/engine/rules/orders.md): with kt1_fam_orders on, and once
// synced Lua has handed over (Spring.KT1.Orders.Native), this engine runs ord_orders.lua's frame parts that are native,
// when the gadget's GameFrame calls Spring.KT1.Orders.Step: dropped reclaims, self-destructs, the move tracking, ferries,
// the waypoint inserts, the attack-move walk, then the busy-unit turn with its actions and the attack-move speed caps.
// From the gadget's call, not from a frame phase: the passes read what gadgets of lower layers wrote in the same step
// (intel's sight bits). The same actions run dry in check mode, beside the Lua.
//
// Lua (synced):
//   Spring.KT1.Orders.Native(guardCheckS, patrolCheckS, fightCheckS, guardRadiusMu, repairThreshold, arrivalRadiusMu,
//                            giveUpS, schedule, skipFarOrderFill, skipFarRefill, fillBudget, routeFollow, deforms,
//                            selfDestructDelayS, stepAll, callsStep, massGate, energyGate, pursuitLimitMu)
//       -> true when this engine now gives those orders (the gadget then stands its own parts down); false while a
//       system it relies on is not on (AMove, Targeting, OrderRules); nothing without kt1_fam_orders. Call it at load,
//       before the first unit, and again when a value changes (a fixture). callsStep: the caller runs Step each
//       GameFrame; without it nothing is taken over (an older gadget keeps its passes).
//   Spring.KT1.Orders.Step() -> true after the passes of this step; nothing before the hand-over. Once a GameFrame.
//   Spring.KT1.Orders.TurnState(unitID, ownKind, ownTag, ownTarget, walkTags|nil, given|nil, guardRepair|nil,
//                               guardShield|nil)   check: what the Lua holds of a unit now

#include "KT1OrdersAdapter.h"
#include "Game/KT1/Host/Patrol.h"

#include <algorithm>
#include <string>
#include <vector>

#include "OrdersInternal.h"
#include "Game/KT1/Host/StepCosts.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/AMove/AMoveApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeProfiler.h"
#include "streflop_cond.h"   // math:: as the Lua math library: the spots and walk points are the Lua's floats

namespace KT1::Orders::Turn {

namespace CO = Core::Orders;

namespace {

constexpr const char* SYSTEM = "Orders";
constexpr const char* TIMER = "KT1::Orders";
constexpr const char* AMOVE = "AMove";
constexpr const char* AMOVE_TIMER = "KT1::AMove";
constexpr const char* ORDER_RULES = "OrderRules";
constexpr int RECLAIM_READ = 8;      // DESIGN: entries DropLivingReclaims looks at
constexpr float HALF = 0.5f;         // DESIGN: the guard rules take half the guard radius

float TrigCos(float a) { return math::cos(a); }
float TrigSin(float a) { return math::sin(a); }
float TrigAtan2(float y, float x) { return math::atan2(y, x); }

CO::ActParams actParams;

// step counts and distances from the values the game handed over; needs the sim rate
void Derive() {
	// the game hands some def facts over while it loads (accepted orders, waypoint radii), after the hand-over too
	turn.state->defs = Internal::Defs();
	DeriveParams();
}

CO::Actor ActorAt(CO::Step now) { return {*turn.state, turn.port, actParams, turn.scratch, now}; }

// ---- check mode -----------------------------------------------------------------------------------------------------

void Capture(ActRecord& record, CO::UnitId unit) {
	record.unit = unit;
	record.orders = turn.port.orders;
	record.amoveTag = turn.port.amoveTag;
	const Core::DenseIndex::Slot slot = turn.state->SlotOf(unit);
	if (slot != Core::DenseIndex::NONE) {
		const CO::OwnStep& own = turn.state->own[slot];
		record.ownKind = static_cast<int>(own.kind);
		record.ownTarget = own.kind == CO::OwnKind::None ? 0.0f : static_cast<float>(own.target);
		record.guardRepair = static_cast<float>(turn.state->guardRepair[slot]);
		record.guardShield = static_cast<float>(turn.state->guardShield[slot]);
	}
	bool settled = false;
	if (RingSettled(unit, settled)) record.ringSettled = settled ? 1 : 0;
}

void Answer(const char* column, int unit, int index, int field, float value) {
	Check::Native(SYSTEM, column, unit, index, field, value);
}

// ---- on mode: the walk ----------------------------------------------------------------------------------------------

class LiveTurn {
public:
	explicit LiveTurn(const SimContext& context): context(context), actor(ActorAt(context.frame)) {}

	const CO::TurnUnit& Read(CO::UnitId unit) {
		ReadInto(unit, facts);
		return facts;
	}
	// which units' turns would do nothing, read on all threads. It holds until a turn does something: from then on each unit is read
	void LookAhead() {
		const CO::TurnList& list = turn.state->turn;
		known = KT1::Patrol::Orders() && Core::Move::ListensAhead(Core::Move::LISTEN_TURN, static_cast<size_t>(list.Size()));
		if (!known) return;
		stands.assign(static_cast<size_t>(unitHandler.MaxUnits()), 0);
		AMove::Running(list.At(0), 0);   // its first question looks the rule up: not on several threads
		for_mt_chunk(0, list.Size(), [&](const int i) { stands[list.At(i)] = StandsNow(list.At(i)) ? 1 : 0; }, Core::Move::LISTEN_CHUNK);
	}
	bool Stands(CO::UnitId unit) {
		if (!known || stands[unit] == 0) return false;
		if (Core::Move::ListenChecks() && !StandsNow(unit)) LOG_L(L_ERROR, "[KT1Crowd] MISMATCH turn f=%d unit=%d", context.frame, unit);
		return true;
	}
	void Act(const CO::TurnUnit& unit, const CO::TurnWork& work) {
		if (!work.Acts() || unitHandler.GetUnit(unit.unit) == nullptr) return;
		known = false;
		turn.port.Begin(&context, unit.unit);
		CO::RunTurnWork(actor, unit, work);
	}
	int32_t QueueLenAfter(const CO::TurnUnit& unit) {
		// Act can mutate or delete the unit. Resolve it again after the call.
		if (KT1::Patrol::Orders()) {
			const CUnit* u = unitHandler.GetUnit(unit.unit);
			return u ? Internal::QueueCount(*u) : 0;
		}
		Internal::ReadQueue(unit.unit, -1, turn.queue);
		return static_cast<int32_t>(turn.queue.size());
	}
	// a unit the engine has deleted keeps no record
	void Done(const CO::TurnWork& work) {
		if (unitHandler.GetUnit(work.unit) == nullptr) turn.state->Forget(work.unit);
	}

private:
	bool StandsNow(CO::UnitId unit) const {
		thread_local CO::TurnUnit read;
		ReadInto(unit, read);
		return CO::TurnStands(*turn.state, turn.params, context.frame, read);
	}
	static void ReadInto(CO::UnitId unit, CO::TurnUnit& facts) {
		facts.Reset(unit);
		const bool frontOnly = Turn::ReadLive(facts);
		const Core::DenseIndex::Slot slot = turn.state->SlotOf(unit);
		if (slot != Core::DenseIndex::NONE) {
			facts.own = turn.state->own[slot];
			facts.walk = turn.state->walk[slot];
			facts.walking = facts.walk.active;
			if (!frontOnly) facts.given = turn.state->given[slot];
		}
		if (facts.numQueue > 0 && AMove::Running(unit, facts.queue[0].tag)) {
			facts.hasTask = true;
			facts.taskTag = facts.queue[0].tag;
		}
	}
	const SimContext& context;
	CO::Actor actor;
	CO::TurnUnit facts;
	bool known = false;
	static inline std::vector<uint8_t> stands;   // by unit id; kept between steps for its memory only
};

// the safety net's units: those with a queue, ascending (Spring.KT1.Orders.Busy)
void BusyUnits(std::vector<CO::UnitId>& out) {
	out.clear();
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		if (KT1::Patrol::Orders()) {
			if (Internal::QueueCount(*u) > 0) out.push_back(u->id);
			continue;
		}
		Internal::ReadQueue(u->id, 1, turn.queue);
		if (!turn.queue.empty()) out.push_back(u->id);
	}
	std::sort(out.begin(), out.end());
}

// ord_orders.lua DropLivingReclaims: a reclaim step on a unit that may not take it goes, with the refusal's note
void DropLivingReclaims(const SimContext& c) {
	CO::State& state = *turn.state;
	static std::vector<CO::UnitId> due;   // reused: a snapshot, as the Lua's walk (an order given here may add one)
	due.assign(state.reclaimUnits.Ids().begin(), state.reclaimUnits.Ids().end());
	for (const CO::UnitId builder : due) {
		state.reclaimUnits.Erase(builder);
		const Core::DenseIndex::Slot slot = state.SlotOf(builder);
		if (slot == Core::DenseIndex::NONE) continue;
		const float target = static_cast<float>(state.livingReclaim[slot]);
		state.livingReclaim[slot] = CO::NO_UNIT;
		Internal::ReadQueue(builder, RECLAIM_READ, turn.queue);
		for (const CO::OrderView& order : turn.queue) {
			if (order.kind != CO::CommandKind::Reclaim || order.numParams != 1 || order.params[0] != target) continue;
			Internal::Remove(builder, order.tag);
			Internal::Refuse(builder, "reclaim_unit", c.frame);
			break;
		}
	}
}

void PreTurn(const SimContext& c) {
	if (!turn.taken) return;
	EnsureState();
	if (turn.paramsStale) Derive();
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OReclaim); DropLivingReclaims(c); }
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OSelfD); Internal::RunSelfDestructs(c); }
	const bool due = c.frame % Core::Rate::Every(turn.config.track.period_s) == 0;
	{
		const KT1::StepCosts::Slice t(KT1::StepCosts::OTrack);
		if (due || turn.state->freshUnits.Size() > 0) Track::Run(c);
	}
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OFerry); Internal::RunFerries(c); }
}

void Walk(const SimContext& c) {
	if (!turn.taken) return;
	EnsureState();
	if (turn.paramsStale) Derive();
	turn.state->BeginStep();
	if (c.frame % turn.params.safetyNet == 0) {
		const KT1::StepCosts::Slice t(KT1::StepCosts::OSafety);
		static std::vector<CO::UnitId> busy;   // reused: synced code is one thread
		BusyUnits(busy);
		CO::ApplySafetyNet(*turn.state, turn.params, c.frame, busy);
	}
	LiveTurn live(c);
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OTurns); live.LookAhead(); CO::WalkTurns(*turn.state, turn.params, c.frame, live); }
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OCaps); AMove::CapGroups(c); }
}

// ---- Lua ------------------------------------------------------------------------------------------------------------

constexpr int V_GUARD_S = 1, V_PATROL_S = 2, V_FIGHT_S = 3, V_RADIUS = 4, V_THRESHOLD = 5;   // DESIGN: Native's arguments
constexpr int V_ARRIVAL = 6;         // DESIGN: Track::Values from here (KT1OrdersTrack.cpp reads them)
constexpr int V_SELFD_S = 14;        // DESIGN: after them
constexpr int V_STEP_ALL = 15;       // DESIGN
constexpr int V_CALLS_STEP = 16;     // DESIGN
constexpr int V_MASS_GATE = 17;      // DESIGN: optional
constexpr int V_ENERGY_GATE = 18;    // DESIGN: optional
constexpr int V_PURSUIT = 19;        // DESIGN: optional, map units

void TakeValues(const Internal::TurnValues& v) {
	if (!turn.taken) turn.config = Internal::Config();
	turn.config.guard.check_s = v.guardCheckS;
	turn.config.patrol.patrol_check_s = v.patrolCheckS;
	turn.config.patrol.fight_check_s = v.fightCheckS;
	turn.guardRadius = v.guardRadius;
	turn.repairThreshold = v.repairThreshold;
	turn.massGate = v.massGate;
	turn.energyGate = v.energyGate;
	turn.trackValues = {v.arrivalMu, v.giveUpS, v.schedule, v.skipFarOrderFill, v.skipFarRefill, v.fillBudget, v.routeFollow, v.terrainDeforms};
	Internal::HandValues({v.guardCheckS, v.patrolCheckS, v.fightCheckS, v.repairThreshold, v.arrivalMu, v.selfDestructS, v.stepAll, v.massGate, v.energyGate, v.pursuitMu});
	turn.paramsStale = true;
}

// The systems whose work the stood-down Lua did, or whose rows write the state this one now drives.
const char* NotOn() {
	for (const char* name : {"AMove", "Targeting", "OrderRules"}) {
		const Rule* rule = Registry::Get().Find(name);
		if (rule == nullptr || rule->SwitchMode() != Rule::Mode::On) return name;
	}
	return nullptr;
}

float Number(lua_State* L, int index, float otherwise) {
	return lua_isnoneornil(L, index) ? otherwise : lua_tofloat(L, index);
}

// one pass, run as its system's code
void RunPass(const char* system, void (*pass)(const SimContext&), const SimContext& context) {
	const Check::Running running(system, false);
	pass(context);
}

void TimedAMove(const SimContext& context) {
	const ScopedTimer timer(hashString(AMOVE_TIMER));
	AMove::Walk(context);
}

} // namespace

// Derive without the def facts (a loaded game has them from the save)
void DeriveParams() {
	turn.config.guard.half_radius_mu = turn.guardRadius * HALF;
	turn.config.patrol.repair_threshold = turn.repairThreshold;
	turn.config.patrol.pursuit_limit_mu = Internal::Config().patrol.pursuit_limit_mu;
	if (turn.massGate > 0) turn.config.patrol.mass_gate = turn.massGate;
	if (turn.energyGate > 0) turn.config.patrol.energy_gate = turn.energyGate;
	turn.params = CO::MakeTurnParams(turn.config);
	actParams = CO::MakeActParams(turn.config, unitHandler.MaxUnits(), {TrigCos, TrigSin, TrigAtan2});
	turn.paramsStale = false;
}

// LNative's take-over, for a loaded game: the state, the values and the tracking's structures are the save's already
void ResumeTakeOver() {
	turn.port.SetUp(true);
	Track::Resume(*turn.state);
	CTimeProfiler::RegisterTimer(TIMER);
	CTimeProfiler::RegisterTimer(AMOVE_TIMER);
	Internal::RegisterQueueHandling(false);
	LOG("[KT1] Orders: native turn and tracking (kt1_fam_orders), from the saved game");
}

// the passes of one step, in the order of ord_orders.lua's GameFrame
int LStep(lua_State* L) {
	if (!turn.taken || !CLuaHandle::GetHandleSynced(L)) return 0;
	Internal::StepTurn();
	lua_pushboolean(L, 1);
	return 1;
}

namespace {
void Step() {
	const ScopedTimer timer(hashString(TIMER));
	const Core::SimHost::EventBatch none;
	const SimContext context{gs->frameNum, Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), none, false};
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OPre); SCOPED_TIMER("KT1::Orders::PreTurn"); RunPass(SYSTEM, PreTurn, context); }
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OInsert); RunPass(SYSTEM, Internal::InsertDueSteps, context); }
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OAMove); RunPass(AMOVE, TimedAMove, context); }
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OWalk); SCOPED_TIMER("KT1::Orders::Walk"); RunPass(SYSTEM, Walk, context); }
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::ORepeat); RunPass(ORDER_RULES, OrderRules::RepeatTrimsStep, context); }
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::OAssist); RunPass(ORDER_RULES, OrderRules::FactoryAssistStep, context); }
}

bool Take(const Internal::TurnValues& values) {
	if (!turn.family) return false;
	if (const char* missing = NotOn(); missing != nullptr) {
		LOG_L(L_WARNING, "[KT1] Orders: kt1_fam_orders asks for the native turn, but %s is not on; the Lua keeps it", missing);
		return false;
	}
	TakeValues(values);
	Track::SetValues(turn.trackValues);
	AMove::ConfigChanged();
	if (turn.taken) Internal::QueueValuesChanged();   // before the take-over RegisterQueueHandling reads it
	if (!turn.taken) {
		turn.taken = true;
		turn.port.SetUp(true);
		EnsureState();
		for (const CUnit* u : unitHandler.GetActiveUnits()) {
			if (!Fakes::Is(u)) turn.state->Track(u->id, u->unitDef->id);
		}
		Track::TakeOver(*turn.state);
		CTimeProfiler::RegisterTimer(TIMER);
		CTimeProfiler::RegisterTimer(AMOVE_TIMER);
		Internal::RegisterQueueHandling(false);   // the waypoint step is native from the same moment; Step inserts it
		LOG("[KT1] Orders: native turn and tracking (kt1_fam_orders)");
	}
	return true;
}
} // namespace

int LNative(lua_State* L) {
	if (!turn.family || !CLuaHandle::GetHandleSynced(L)) return 0;
	Internal::TurnValues v;
	v.guardCheckS = luaL_checkfloat(L, V_GUARD_S);
	v.patrolCheckS = luaL_checkfloat(L, V_PATROL_S);
	v.fightCheckS = luaL_checkfloat(L, V_FIGHT_S);
	v.guardRadius = luaL_checkfloat(L, V_RADIUS);
	v.repairThreshold = luaL_checkfloat(L, V_THRESHOLD);
	const Track::Values t = Track::ReadValues(L, V_ARRIVAL);
	v.arrivalMu = t.arrivalMu;
	v.giveUpS = t.giveUpS;
	v.schedule = t.schedule;
	v.skipFarOrderFill = t.skipFarOrderFill;
	v.skipFarRefill = t.skipFarRefill;
	v.fillBudget = t.fillBudget;
	v.routeFollow = t.routeFollow;
	v.terrainDeforms = t.terrainDeforms;
	v.selfDestructS = luaL_checkfloat(L, V_SELFD_S);
	v.stepAll = lua_toboolean(L, V_STEP_ALL) != 0;
	v.massGate = static_cast<float>(luaL_optnumber(L, V_MASS_GATE, 0));
	v.energyGate = static_cast<float>(luaL_optnumber(L, V_ENERGY_GATE, 0));
	v.pursuitMu = static_cast<float>(luaL_optnumber(L, V_PURSUIT, 0));
	if (!lua_toboolean(L, V_CALLS_STEP)) LOG_L(L_WARNING, "[KT1] Orders: the gadget does not call Step; the Lua keeps the turn");
	lua_pushboolean(L, lua_toboolean(L, V_CALLS_STEP) && Take(v));
	return 1;
}

int LState(lua_State* L) {
	if (!turn.check || !CLuaHandle::GetHandleSynced(L)) return 0;
	EnsureState();
	if (turn.state == nullptr) return 0;
	const int unit = luaL_checkint(L, 1);   // DESIGN: the arguments in the order of the header
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return 0;
	const Core::DenseIndex::Slot slot = turn.state->Track(unit, u->unitDef->id);
	if (slot == Core::DenseIndex::NONE) return 0;
	CO::OwnStep own;
	const int kind = luaL_checkint(L, 2);   // DESIGN
	if (kind > 0 && kind <= static_cast<int>(CO::OwnKind::Follow)) {
		own.kind = static_cast<CO::OwnKind>(kind);
		own.tag = static_cast<uint32_t>(luaL_checkfloat(L, 3));   // DESIGN
		own.target = static_cast<int32_t>(luaL_checkfloat(L, 4));   // DESIGN
	}
	turn.state->own[slot] = own;
	CO::ReachWalk walk;
	if (lua_istable(L, 5)) {   // DESIGN
		walk.active = true;
		const int n = std::min(static_cast<int>(lua_objlen(L, 5)), static_cast<int>(CO::WALK_ORDERS));
		for (int i = 1; i <= n; ++i) {
			lua_rawgeti(L, 5, i);
			walk.tags[walk.count++] = static_cast<uint32_t>(lua_tofloat(L, -1));
			lua_pop(L, 1);
		}
	}
	turn.state->walk[slot] = walk;
	std::vector<CO::GivenWork>& given = turn.state->given[slot];
	given.clear();
	if (lua_istable(L, 6)) {   // DESIGN: { cmdID, target, ... }
		const int n = static_cast<int>(lua_objlen(L, 6));
		for (int i = 1; i < n; i += 2) {   // DESIGN: one order is two values
			lua_rawgeti(L, 6, i);
			lua_rawgeti(L, 6, i + 1);
			given.push_back({Internal::KindOf(static_cast<int>(lua_tofloat(L, -2))), lua_tofloat(L, -1)});
			lua_pop(L, 2);   // DESIGN: the pair just read
		}
	}
	turn.state->guardRepair[slot] = static_cast<CO::UnitId>(Number(L, 7, CO::NO_UNIT));   // DESIGN
	turn.state->guardShield[slot] = static_cast<CO::UnitId>(Number(L, 8, CO::NO_UNIT));   // DESIGN
	return 0;
}

void DryRun(const CO::TurnUnit& unit) {
	if (turn.state == nullptr) return;
	if (turn.paramsStale) {
		// check mode: the intervals came with TurnBegin, the other values with it too
		turn.config.guard.half_radius_mu = turn.guardRadius * HALF;
		turn.config.patrol.repair_threshold = turn.repairThreshold;
		if (turn.massGate > 0) turn.config.patrol.mass_gate = turn.massGate;
		if (turn.energyGate > 0) turn.config.patrol.energy_gate = turn.energyGate;
		turn.config.patrol.pursuit_limit_mu = Internal::Config().patrol.pursuit_limit_mu;
		actParams = CO::MakeActParams(turn.config, unitHandler.MaxUnits(), {TrigCos, TrigSin, TrigAtan2});
		actParams.patrolDelay = 0;   // check mode writes no state: the job is reported at the check that chooses it
		turn.paramsStale = false;
	}
	turn.port.SetUp(false);
	turn.port.Begin(nullptr, unit.unit);
	const Core::DenseIndex::Slot slot = turn.state->Track(unit.unit, unit.defId);
	if (slot == Core::DenseIndex::NONE) return;
	CO::TurnWork work = CO::PlanTurn(*turn.state, turn.params, turn.in.now, unit);
	CO::Step next = turn.state->nextCheck[slot];   // a copy: the walk's step at its end advances the clock
	CO::ScheduleTurn(work, unit, turn.params, turn.in.now, next);
	CO::Actor actor = ActorAt(turn.in.now);
	CO::RunTurnWork(actor, unit, work);
	turn.acts.emplace_back();
	Capture(turn.acts.back(), unit.unit);
}

// The Lua has answered already and a key's answers pair newest first, so a unit visited twice is given last visit first.
void ReportActs() {
	for (size_t i = turn.acts.size(); i-- > 0;) {
		const ActRecord& a = turn.acts[i];
		for (size_t n = 0; n < a.orders.size(); ++n) {
			const CO::OrderIssue& o = a.orders[n];
			const int index = static_cast<int>(n);
			Answer("turn_order", a.unit, index, 0, static_cast<float>(o.id));
			Answer("turn_order", a.unit, index, 1, static_cast<float>(o.options));
			for (int p = 0; p < o.numParams; ++p)
				Answer("turn_order", a.unit, index, p + 2, o.params[p]);   // DESIGN: after the id and the options
		}
		Answer("own_kind", a.unit, 0, 0, static_cast<float>(a.ownKind));
		Answer("own_target", a.unit, 0, 0, a.ownTarget);
		Answer("guard_repair", a.unit, 0, 0, a.guardRepair);
		Answer("guard_shield", a.unit, 0, 0, a.guardShield);
		if (a.amoveTag >= 0) Answer("amove_start", a.unit, 0, 0, a.amoveTag);
		if (a.ringSettled >= 0) Answer("ring_settled", a.unit, 0, 0, static_cast<float>(a.ringSettled));
	}
	turn.acts.clear();
}

void NativeJoin(int unit) {
	if (turn.state != nullptr) turn.state->turn.Add(unit);
}

void NativeCreated(int unit, int defID) {
	if (turn.state == nullptr) return;
	const Core::DenseIndex::Slot slot = turn.state->SlotOf(unit);
	// an id taken again keeps no record of the unit that had it
	if (slot != Core::DenseIndex::NONE && turn.state->defId[slot] != defID) turn.state->Forget(unit);
	turn.state->Track(unit, defID);
}

// UnitDestroyed: the ferry ends first (its marker goes), then every record of the unit
void NativeLeave(int unit) {
	Internal::ForgetCoordinated(unit);
	if (turn.state == nullptr) return;
	const Core::DenseIndex::Slot slot = turn.state->SlotOf(unit);
	if (slot != Core::DenseIndex::NONE && turn.state->ferry[slot].active) Internal::EndFerry(unit);
	turn.state->Forget(unit);
}

} // namespace KT1::Orders::Turn

namespace KT1::Orders::Internal {

bool StepTaken() { return Turn::turn.taken; }
bool TakeTurn(const TurnValues& values) { return Turn::Take(values); }
void StepTurn() { if (Turn::turn.taken) Turn::Step(); }

} // namespace KT1::Orders::Internal
