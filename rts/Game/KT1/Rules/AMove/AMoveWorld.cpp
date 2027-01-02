/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove: the engine's answers to the walk (AMoveRuntime.h EnginePort). Each does what the ord_orders.lua call it
// stands for does. Unit lists leave out intel's fake units, as every Lua read does.

#include "AMoveRuntime.h"
#include "Game/KT1/Core/Lifecycle/Detonator.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Orders/PatrolWork.h"
#include "Game/KT1/Rules/Formations/FormationsApi.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "Sim/Units/CommandAI/BuilderCaches.h"
#include "Game/KT1/Rules/Wrecks/WreckNames.h"
#include "Sim/Misc/TeamHandler.h"
#include "Game/KT1/Rules/Common/Sides.h"

#include <algorithm>
#include <cstring>

#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/StepCosts.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Game/KT1/Rules/Targeting/TargetingApi.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/SupComTargeting.h"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "System/SpringHash.h"
#include "System/Log/ILog.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeProfiler.h"
#include "Game/KT1/Core/Orders/AutoReclaim.h"

namespace {
bool AutoReclaimableDef(const UnitDef& ud) {
	const auto it = ud.customParams.find("eco_reclaimable");
	return KT1::Core::Orders::AutoReclaimable(ud.reclaimable, it == ud.customParams.end() ? nullptr : it->second.c_str());
}
}

namespace KT1::AMove {

namespace CA = Core::AMove;
namespace CO = Core::Orders;

namespace {

constexpr char SPEED_KEY[] = "maxWantedSpeed";   // DESIGN: the move type's member (engine fact)

CUnit* U(int32_t id) { return (id < 0) ? nullptr : unitHandler.GetUnit(id); }

// Seen as GG.Int.state says "seen": the sight bit, once the game's intel rule has taken the unit over (the bit's mask);
// a contact the same way by the radar bit, which sonar sets too. What intel has not decided yet does not count, though
// the engine's own sight may already hold it.
CA::Sight SightBy(const CUnit& u, int32_t ally) {
	if (ally < 0) return CA::Sight::None;
	const auto has = [bits = u.losStatus[ally]](uint8_t bit) { return (bits & bit) == bit; };
	if (has(LOS_INLOS | LOS_INLOS_MASK)) return CA::Sight::Seen;
	if (!has(LOS_INRADAR | LOS_INRADAR_MASK)) return CA::Sight::None;
	return has(LOS_PREVLOS) ? CA::Sight::SeenBefore : CA::Sight::Blip;   // the guns' test (SupComTargeting.cpp SeenEver)
}

CA::Engaged Of(const Core::Targeting::Engagement& e) { return {e.found, e.reach, e.rank}; }

// the slot of the unit's record in system Orders' state; false while Orders holds none
bool OwnSlot(int32_t unit, CO::State*& state, Core::DenseIndex::Slot& slot) {
	state = Orders::Internal::State();
	if (state == nullptr) return false;
	slot = state->SlotOf(unit);
	return slot != Core::DenseIndex::NONE;
}

// Spring.SetUnitRulesParam(u, key, value, { allied = true })
void Param(CUnit& u, const char* key, float value) {
	LuaRulesParams::Param& p = u.modParams[key];
	p.value.emplace<float>(value);
	p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
}

} // namespace

bool EnginePort::Valid(UnitId unit) { return U(unit) != nullptr; }

bool EnginePort::Position(UnitId unit, float& x, float& z) {
	const CUnit* u = U(unit);
	if (u == nullptr) return false;
	x = u->pos.x;     // as Spring.GetUnitPosition: a dying unit still has its place, and its task runs on from there
	z = u->pos.z;
	return !u->isDead;
}

float EnginePort::Height(UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr ? u->pos.y : 0;
}

const CO::DefFacts& EnginePort::Facts(UnitId unit) {
	static const CO::DefFacts none;
	const CUnit* u = U(unit);
	const auto& defs = Orders::Internal::Defs();
	if (u == nullptr || u->unitDef->id >= static_cast<int>(defs.size())) return none;
	return defs[u->unitDef->id];
}

int32_t EnginePort::AllyOf(UnitId unit) {
	const CUnit* u = U(unit);
	return u ? u->allyteam : -1;
}

bool EnginePort::HoldsFire(UnitId unit) {
	const CUnit* u = U(unit);
	// without the targeting rule there is nothing to engage with: the unit only drives, as the Lua without GG.Cmb
	return u != nullptr && (!Targeting::Active() || !Core::Lifecycle::TakesEnemies(u->unitDef->canKamikaze, u->fireState == FIRESTATE_HOLDFIRE));
}

CA::FrontOrder EnginePort::FrontNow(UnitId unit) {
	const CUnit* u = U(unit);
	const ::Command* c = u != nullptr ? Orders::Internal::FrontOf(*u) : nullptr;
	if (c == nullptr) return {};
	return {Orders::Internal::KindOf(c->GetID()) == CO::CommandKind::AMove, c->GetTag()};
}

CA::FrontOrder EnginePort::Front(UnitId unit) {
	const Ahead* a = AheadOf(unit);
	if (a == nullptr) return FrontNow(unit);
	if (Core::Move::matchSpeed.amoveAhead == 2) {
		const CA::FrontOrder now = FrontNow(unit);
		if (now.amove != a->front.amove || now.tag != a->front.tag) LOG_L(L_ERROR, "[KT1Crowd] MISMATCH attack-move front f=%d unit=%d", gs->frameNum, unit);
	}
	return a->front;
}

// every unit's front order and, of one that fights, its weapons' reach and line of fire: only reads, so all threads take part.
// Nothing in the walk before a unit's visit changes them, but for an order put in or taken out (RemoveOrder, InsertStep), which drops the rest
EnginePort::Ahead EnginePort::AnswerOf(const CA::AheadAsk& ask, bool guns) {
	Ahead a;
	a.unit = ask.unit;
	a.front = FrontNow(ask.unit);
	if (!guns || ask.target == CO::NO_UNIT) return a;
	a.target = ask.target;
	a.only = ask.onlyWeapon;
	a.reach = EngageNow(ask.unit, ask.target, true, ask.onlyWeapon);
	float x = 0, z = 0, tx = 0, tz = 0;
	if (!a.reach.can || !Position(ask.unit, x, z) || !Position(ask.target, tx, tz)) return a;
	a.lineRead = (tx - x) * (tx - x) + (tz - z) * (tz - z) <= a.reach.reach * a.reach.reach;
	if (a.lineRead) a.line = EngageNow(ask.unit, ask.target, false, ask.onlyWeapon);
	return a;
}

void EnginePort::LookAhead(std::span<const CA::AheadAsk> asks) {
	constexpr std::size_t FEW = 64;      // DESIGN: fewer cost less than waking the threads
	constexpr int CHUNK = 32;
	ahead.clear();
	aheadAt = 0;
	if (asks.size() < FEW || Core::Move::matchSpeed.amoveAhead == 0) return;
	const KT1::StepCosts::Slice slice(KT1::StepCosts::AMReach);
	const bool guns = Targeting::EngageReadsOnly();
	if (const CUnit* any = U(asks[0].unit); any != nullptr) Fakes::Is(any);   // its first question reads the defs: not on several threads
	ahead.resize(asks.size());
	for_mt_chunk(0, static_cast<int>(asks.size()), [&](const int i) { ahead[i] = AnswerOf(asks[i], guns); }, CHUNK);
}

// the walk visits its units in the order of the asks
const EnginePort::Ahead* EnginePort::AheadOf(UnitId unit) {
	while (aheadAt < ahead.size() && ahead[aheadAt].unit < unit) ++aheadAt;
	return aheadAt < ahead.size() && ahead[aheadAt].unit == unit ? &ahead[aheadAt] : nullptr;
}

CA::StepOrder EnginePort::OwnStepOf(UnitId unit) {
	CO::State* state = nullptr;
	Core::DenseIndex::Slot slot{};
	if (!OwnSlot(unit, state, slot)) return {};
	return {state->own[slot].kind, state->own[slot].tag};
}

int32_t EnginePort::ScanSteps(UnitId unit) {
	const float seconds = Facts(unit).scanPeriodS;
	return seconds > 0 ? Targeting::ScanSteps(seconds) : 0;
}

CA::Engaged EnginePort::Engage(UnitId unit, UnitId target, bool noLine, int32_t onlyWeapon) {
	const KT1::StepCosts::Slice slice(noLine ? KT1::StepCosts::AMReach : KT1::StepCosts::AMLine);
	const Ahead* a = AheadOf(unit);
	if (a == nullptr || a->target == CO::NO_UNIT || a->target != target || a->only != onlyWeapon || (!noLine && !a->lineRead))
		return EngageNow(unit, target, noLine, onlyWeapon);
	const CA::Engaged& found = noLine ? a->reach : a->line;
	if (Core::Move::matchSpeed.amoveAhead == 2) {
		const CA::Engaged now = EngageNow(unit, target, noLine, onlyWeapon);
		if (now.can != found.can || now.reach != found.reach || now.rank != found.rank)
			LOG_L(L_ERROR, "[KT1Crowd] MISMATCH attack-move fight f=%d unit=%d target=%d line=%d", gs->frameNum, unit, target, int(!noLine));
	}
	return found;
}

CA::Engaged EnginePort::EngageNow(UnitId unit, UnitId target, bool noLine, int32_t onlyWeapon) {
	const CUnit* u = U(unit);   // IN2: the target it fights stays one without a contact; the leash in Fight lets go of it
	const bool held = u != nullptr && u->commandAI->KT1FollowsLost(U(target));
	return Of(Targeting::Engage(unit, target, noLine, onlyWeapon, held));
}

CA::EngagedPair EnginePort::Engage2(UnitId unit, UnitId target) {
	const KT1::StepCosts::Slice slice(KT1::StepCosts::AMPick);
	const Core::Targeting::Engagement2 e = Targeting::Engage2(unit, target, true);
	return {Of(e.primary), Of(e.best)};
}

bool EnginePort::BestKey(UnitId unit, UnitId target, int32_t& group, int32_t& rank) {
	const CUnit* t = U(target);
	return t != nullptr && Targeting::BestKey(unit, t->unitDef->id, group, rank);
}

void EnginePort::Seen(int32_t ally, std::vector<CA::SeenUnit>& out) {
	SCOPED_TIMER("KT1::AMove::Seen");
	const KT1::StepCosts::Slice slice(KT1::StepCosts::AMSeen);
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		if (Sides::Same(u->allyteam, ally) || u->isDead || Fakes::Is(u) || SightBy(*u, ally) == CA::Sight::None) continue;
		out.push_back({u->id, u->pos.x, u->pos.z});
	}
	std::sort(out.begin(), out.end(), [](const CA::SeenUnit& a, const CA::SeenUnit& b) { return a.id < b.id; });
}

Core::MatchStart::NoRush EnginePort::PickArea(UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr ? MatchStartApi::NoRushOf(u->team) : Core::MatchStart::NoRush{};
}

bool EnginePort::UnderWater(UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr && CWeapon::TargetUnderWater(u->pos, SWeaponTarget(u));
}

bool EnginePort::Wall(UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr && SupComTargeting::IsWall(u);
}

CA::Sight EnginePort::SightOf(int32_t ally, UnitId enemy) {
	const CUnit* u = U(enemy);
	return u != nullptr && !u->isDead ? SightBy(*u, ally) : CA::Sight::None;
}

// Spring.GetUnitsInCylinder (by mid position), then the Lua's tests: same army, finished, not the builder
namespace {

// ORD-004 v6: what the builder's army may pick up now
CO::PatrolArea WorkArea(const CUnit& u) { return MatchStartApi::NoRushOf(u.team); }

CO::PatrolWork WorkOf(const CUnit& u) {
	if (!teamHandler.IsValidTeam(u.team)) return {};
	const CTeam* t = teamHandler.Team(u.team);
	const float share = t->resStorage.metal > 0.0f ? t->res.metal / t->resStorage.metal : 0.0f;
	const float energy = t->resStorage.energy > 0.0f ? t->res.energy / t->resStorage.energy : 0.0f;
	const CO::PatrolConfig& c = Orders::Internal::Config().patrol;
	return CO::PatrolWorkFor(share, energy, t->res.energy < 1.0f, c.mass_gate, c.energy_gate);
}

} // namespace

// PARITY:faf-re CUnitPatrolTask.cpp:673-679: a unit still being built counts too, the repair order builds on it
void EnginePort::Friends(UnitId builder, float x, float z, float radius, std::vector<CA::Friend>& out) {
	const KT1::StepCosts::Slice slice(KT1::StepCosts::AMWork);
	const CUnit* self = U(builder);
	asking = builder;   // the reclaim question that may follow is this builder's
	if (self == nullptr || !WorkOf(*self).repair) return;
	const auto area = WorkArea(*self);
	const float r2 = radius * radius;
	const float3 centre(x, 0.0f, z);
	QuadFieldQuery q;
	quadField.GetUnitsExactMid(q, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	for (const CUnit* u : *q.units) {
		if (u->id == builder || !Sides::Same(u->allyteam, self->allyteam) || Fakes::Is(u)) continue;
		if (!CO::StandsStill(u->speed.x, u->speed.z) || u->midPos.SqDistance2D(centre) > r2) continue;
		if (u->isDead || (u->unitDef->canfly && u->IsInAir()) || !area.Contains(u->pos.x, u->pos.z)) continue;
		if (u->health >= u->maxHealth || CBuilderCaches::IsUnitBeingReclaimed(u)) continue;
		out.push_back({u->id, u->pos.x, u->pos.z, u->health, u->maxHealth});
	}
}

// the wrecks, map objects and standing enemies the stores allow (Core/Orders/PatrolWork.h)
void EnginePort::Wrecks(float x, float z, float radius, std::vector<CA::Wreck>& out) {
	const KT1::StepCosts::Slice slice(KT1::StepCosts::AMWork);
	const CUnit* self = U(asking);
	if (self == nullptr) return;
	const CO::PatrolWork may = WorkOf(*self);
	const auto area = WorkArea(*self);
	QuadFieldQuery q;
	quadField.GetFeaturesExact(q, float3(x, 0.0f, z), radius, false);
	for (const CFeature* f : *q.features) {
		if (f->deleteMe || f->reclaimLeft <= 0 || !area.Contains(f->pos.x, f->pos.z)) continue;
		if (f->def->reclaimable && CO::WorthReclaiming(may, f->resources.metal, f->resources.energy))
			out.push_back({f->id, f->pos.x, f->pos.z, f->resources.metal});
	}
	if (!may.enemies) return;
	QuadFieldQuery units;
	quadField.GetUnitsExactMid(units, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	for (const CUnit* u : *units.units) {
		if (Sides::Same(u->allyteam, self->allyteam) || u->IsNeutral() || Fakes::Is(u) || !AutoReclaimableDef(*u->unitDef)) continue;   // DS-000041
		if (!CO::StandsStill(u->speed.x, u->speed.z) || !(u->losStatus[self->allyteam] & LOS_INLOS)) continue;
		if (u->isDead || (u->unitDef->canfly && u->IsInAir()) || !area.Contains(u->pos.x, u->pos.z)) continue;
		if (u->midPos.SqDistance2D(float3(x, 0.0f, z)) > radius * radius) continue;
		// DESIGN: an enemy is listed below the feature ids, so InsertStep's unit limit plus id names the unit
		out.push_back({u->id - static_cast<int32_t>(unitHandler.MaxUnits()), u->pos.x, u->pos.z, 1.0f});
	}
}

// Spring.RequestPath(moveDef, from, to, arrival radius) and GetPathWayPoints; the path is dropped at once
void EnginePort::Path(UnitId unit, const CA::Goal& goal, std::vector<CA::Point>& out) {
	const CUnit* u = U(unit);
	if (u == nullptr || u->unitDef->canfly || u->unitDef->pathType == -1u) return;
	if (FormationMoves::FollowsLeader(u, {goal.x, goal.y, goal.z})) return;   // FRM-006 R4: no path of its own
	const MoveDef* moveDef = moveDefHandler.GetMoveDefByPathType(u->unitDef->pathType);
	const float3 start(u->pos.x, CGround::GetHeightReal(u->pos.x, u->pos.z, true), u->pos.z);
	const float3 end(goal.x, CGround::GetHeightReal(goal.x, goal.z, true), goal.z);
	const float radius = Orders::Internal::Config().ArrivalElmo();
	const unsigned int id = pathManager->RequestPath(nullptr, moveDef, start, end, radius, true, true);
	if (id == 0) return;
	std::vector<float3> points;
	std::vector<int> starts;
	pathManager->GetPathWayPoints(id, points, starts);
	pathManager->DeletePath(id);
	for (const float3& p : points) out.push_back({p.x, p.z});
}

void EnginePort::MoveGoal(UnitId unit, float x, float z, float radius) {
	const KT1::StepCosts::Slice slice(KT1::StepCosts::AMGoal);
	Orders::Internal::SetMoveGoal(unit, x, CGround::GetHeightReal(x, z, true), z, radius);
}

void EnginePort::DriveTo(UnitId unit, const CA::Goal& goal) {
	const KT1::StepCosts::Slice slice(KT1::StepCosts::AMGoal);
	Orders::Internal::SetMoveGoal(unit, goal.x, goal.y, goal.z, 0);
}

void EnginePort::RemoveOrder(UnitId unit, uint32_t tag) {
	ahead.clear();
	Orders::Internal::Remove(unit, tag);
}

bool EnginePort::WaitsForFormation(UnitId unit) { return FormationMoves::WaitsForFormation(U(unit)); }
bool EnginePort::HeldByScript(UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr && u->kt1MotionLock;
}
bool EnginePort::Driving(UnitId unit) {
	const CUnit* u = U(unit);
	return u != nullptr && !u->unitDef->canfly && u->moveType != nullptr && u->moveType->progressState == AMoveType::Active;
}
bool EnginePort::InFormation(UnitId unit) { return FormationMoves::KeepsLeg(U(unit)); }

void EnginePort::DropOwnStep(UnitId unit) {
	CO::State* state = nullptr;
	Core::DenseIndex::Slot slot{};
	if (OwnSlot(unit, state, slot)) state->own[slot] = CO::OwnStep{};
}

void EnginePort::InsertStep(UnitId unit, CO::OwnKind kind, int32_t target) {
	ahead.clear();
	const bool repair = kind == CO::OwnKind::Repair;
	// a wreck is named to the command as the unit limit plus its id
	const float param[] = {static_cast<float>(repair ? target : static_cast<int32_t>(unitHandler.MaxUnits()) + target)};
	Orders::Internal::InsertAhead(unit, repair ? CMD_REPAIR : CMD_RECLAIM, param, kind, target);
}

// MoveCtrl.SetGroundMoveTypeData(u, "maxWantedSpeed", speed): refused for any move type but ground
bool EnginePort::SetMaxSpeed(UnitId unit, float speed) {   // KT1 lint: allow direct-write the Port's name for the write below
	CUnit* u = U(unit);
	CGroundMoveType* ground = (u == nullptr) ? nullptr : dynamic_cast<CGroundMoveType*>(u->moveType);
	if (ground == nullptr || !Check::MayWrite()) return false;
	float value = speed;
	ground->SetMemberValue(spring::LiteHash(SPEED_KEY, sizeof(SPEED_KEY) - 1, 0), &value);   // KT1 lint: allow direct-write MayWrite is asked above
	return true;
}

void EnginePort::ShowMode(UnitId unit, CA::Mode mode, UnitId target) {
	Targeting::SetFocus(unit, mode == CA::Mode::Fight ? target : -1);
	CUnit* u = U(unit);
	if (u == nullptr || !Check::MayWrite()) return;
	Param(*u, "amove_state", static_cast<float>(CA::ModeParam(mode)));
	Param(*u, "amove_target", static_cast<float>(target == CO::NO_UNIT ? 0 : target));
}

} // namespace KT1::AMove
