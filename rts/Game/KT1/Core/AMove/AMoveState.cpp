/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: the task's columns and its decisions (AMoveState.h; ord_orders.lua SetMode, EndAMove, AMoveFrame,
// AMoveTick, AMoveArrived, CapGroups). The walk that uses them is AMoveStep.h.

#include "AMoveState.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"

namespace KT1::Core::AMove {

namespace {
	constexpr int32_t WHEEL_BUCKETS = 128;    // DESIGN: steps the wheel's ring covers; later due steps wait in its heap
	constexpr int32_t WHEEL_PER_BUCKET = 256; // DESIGN: reserved ids per step
	constexpr int32_t SCRATCH = 256;          // DESIGN: reserved entries of the small lists

	bool Before(const Attacker& a, const Attacker& b) {
		return a.target != b.target ? a.target < b.target : a.unit < b.unit;
	}

	void DropAttacker(std::vector<Attacker>& list, UnitId target, UnitId unit) {
		const Attacker key{target, unit};
		const auto it = std::lower_bound(list.begin(), list.end(), key, Before);
		if (it != list.end() && it->target == target && it->unit == unit) list.erase(it);
	}

	Step Phased(uint8_t& flags, uint8_t bit, UnitId unit, Step now, Step tick) {
		if (tick < 1) tick = 1;
		if ((flags & bit) != 0) return now + tick;
		flags |= bit;
		return now + 1 + unit % tick;
	}

	// "%.1f": the value in tenths, half to even
	uint32_t Tenths(float v) {
		const double t = static_cast<double>(v) * 10;   // DESIGN: one decimal, as the Lua prints it; KT1 lint: allow double the Lua groups goals by their printed text, which rounds the exact value
		const double low = std::floor(t);               // KT1 lint: allow double as above
		int64_t n = static_cast<int64_t>(low);
		const double rest = t - low;                    // KT1 lint: allow double as above
		const double half = static_cast<double>(1) / 2; // DESIGN: the rounding tie; KT1 lint: allow double as above
		if (rest > half || (rest == half && (n & 1) != 0)) ++n;
		return static_cast<uint32_t>(n);
	}
}

int32_t ModeParam(Mode mode) { return mode == Mode::Fight ? 1 : (mode == Mode::Halt ? 2 : 0); }   // DESIGN: the values of the rules param amove_state

const char* EventName(EventKind kind) {
	switch (kind) {
		case EventKind::PickDue: return "pick_due";
		case EventKind::Arrived: return "arrived";
		case EventKind::FrontLost: return "front_lost";
		case EventKind::BuilderStep: return "builder_step";
	}
	return "";
}

Params MakeParams(const Orders::OrdersConfig& config, const Orders::AMoveConfig& amove, std::span<const Orders::DefFacts> defs) {
	Params p;
	const float rate = static_cast<float>(Rate::StepsPerSecond());
	p.tick = Rate::Every(amove.resume_tick_s);
	p.seenReuse = Rate::Every(amove.seen_reuse_s);
	p.backStall = amove.back_stall_s * rate;
	p.headway = amove.headway_elmo2;
	p.arrive = config.ArrivalElmo();
	p.airArrive = p.arrive * amove.air_arrive_factor;
	p.groupNear = amove.group_near_radii;
	p.stopShare = amove.stop_share;
	p.holdGoal = amove.hold_goal_elmo;
	p.backGoal = p.arrive * amove.back_goal_share;
	p.guardFactor = amove.guard_factor;
	p.seenCell = amove.seen_cell_elmo;
	for (const Orders::DefFacts& def : defs)
		p.seenSlack = std::max(p.seenSlack, def.speed / rate * static_cast<float>(p.seenReuse));
	p.circleSpacing = amove.circle_spacing;
	p.circleRadius = amove.circle_radius;
	p.directPerCircle = amove.direct_per_circle;
	p.leash = amove.leash_elmo;
	p.pickEvery = amove.pick_every_s > 0 ? Rate::Every(amove.pick_every_s) : 0;
	p.groupCap = amove.group_speed_cap != 0;
	p.backToRoute = amove.back_to_route != 0;
	for (int i = 0; i < 4; ++i) p.tierCap[i] = amove.tier_cap_elmo[i];
	p.landAaFactor = amove.land_aa_factor;
	return p;
}

float LeashFor(const Orders::DefFacts& def, const Params& p) { return def.amoveLeash > 0 ? def.amoveLeash : p.leash; }
// PARITY:MOVE-ATK-3 a GuardReturnRadius of 0 (set, not unset): the unit fires at what is in reach but never leaves to close
FightPlan ChasePlan(FightPlan plan, const Orders::DefFacts& def) { return (def.amoveLeash == 0 && plan == FightPlan::Close) ? FightPlan::Drop : plan; }

float GuardRadius(const Orders::DefFacts& def, const Params& p) {
	// a pointer-only escort is unarmed, but its halt radius is its strip: without it the tick only drives (11-129);
	// with no halt radius set, the factor-of-primary strip is the pointer's scan radius, as the original derived it
	// 11-003: a value set on the unit is used as it is, uncapped; an engineer keeps its own (the derived one stands in
	// only when none is set)
	if (def.amoveStrip > 0) return def.amoveStrip;
	float g = 0;
	if (def.Has(Orders::DefFlag::PointerOnly))
		g = def.escortHalt > 0 ? def.escortHalt : p.guardFactor * def.primaryRange;
	else if (!def.Armed() || def.primaryRange <= 0)
		return 0;
	else
		g = (def.Has(Orders::DefFlag::LandAntiAir) ? p.landAaFactor : p.guardFactor) * def.primaryRange;
	if (g <= 0) return 0;
	// MOV-PAR M-8: the tier's cap; 11-003: a ship takes the next tier's cap
	const int row = std::clamp(def.tier + (def.Has(Orders::DefFlag::Naval) ? 1 : 0), 1, 4) - 1;
	const float cap = p.tierCap[row];
	return cap > 0 ? std::min(g, cap) : g;
}

StripShape ShapeFor(float guardRadius, const Params& p) {
	StripShape s;
	s.g = guardRadius;
	s.radius = guardRadius * p.circleRadius + p.seenSlack;
	s.spacing = guardRadius * p.circleSpacing;
	s.directPerCircle = p.directPerCircle;
	return s;
}

void State::Init(int32_t maxUnits, int32_t allyTeams, const Params& p) {
	units.Init(maxUnits);
	units.Own(mode);
	units.Own(goal);
	units.Own(tag);
	units.Own(target, Orders::NO_UNIT);
	units.Own(resume);
	units.Own(chase);
	units.Own(due, Orders::NO_STEP);
	units.Own(pickDue, Orders::NO_STEP);
	units.Own(flags);
	units.Own(uncappedSpeed, static_cast<float>(-1));
	units.Own(back);
	units.Own(arrival);
	units.Own(route);
	units.Own(picked);
	wheel.Init(WHEEL_BUCKETS, WHEEL_PER_BUCKET, maxUnits);
	changed.Init(maxUnits);
	stepping.Init(maxUnits);
	seen.Init(allyTeams, maxUnits, p.seenCell);
	attackers.clear();
	attackers.reserve(static_cast<size_t>(std::max<int32_t>(0, maxUnits)));
	started.clear();
	started.reserve(SCRATCH);
	events.clear();
	events.reserve(SCRATCH);
}

DenseIndex::Slot State::Start(UnitId unit, uint32_t orderTag, const Goal& to, Step now) {
	End(unit);
	const DenseIndex::Slot slot = units.AddUnit(unit);
	if (slot == DenseIndex::NONE) return slot;
	mode[slot] = static_cast<uint8_t>(Mode::Route);
	goal[slot] = to;
	tag[slot] = orderTag;
	due[slot] = now;
	pickDue[slot] = now;
	Schedule(unit);
	return slot;
}

void State::End(UnitId unit) {
	const DenseIndex::Slot slot = SlotOf(unit);
	if (slot == DenseIndex::NONE) return;
	if (target[slot] != Orders::NO_UNIT) DropAttacker(attackers, target[slot], unit);
	changed.Erase(unit);
	stepping.Erase(unit);
	units.RemoveUnit(unit);   // its entry in the wheel is passed over when taken
}

bool State::Running(UnitId unit, uint32_t orderTag) const {
	const DenseIndex::Slot slot = SlotOf(unit);
	return slot != DenseIndex::NONE && tag[slot] == orderTag;
}

UnitId State::FightTarget(UnitId unit) const {
	const DenseIndex::Slot slot = SlotOf(unit);
	return slot != DenseIndex::NONE && static_cast<Mode>(mode[slot]) == Mode::Fight ? target[slot] : Orders::NO_UNIT;
}

UnitId State::HeldOn(UnitId unit, uint32_t orderTag) const {
	return Running(unit, orderTag) && (flags[SlotOf(unit)] & HELD) != 0 ? FightTarget(unit) : Orders::NO_UNIT;
}

void State::SetMode(UnitId unit, Mode to, UnitId at) {
	const DenseIndex::Slot slot = SlotOf(unit);
	if (slot == DenseIndex::NONE) return;
	if (target[slot] != Orders::NO_UNIT) DropAttacker(attackers, target[slot], unit);
	if (at != Orders::NO_UNIT) {
		const Attacker entry{at, unit};
		attackers.insert(std::lower_bound(attackers.begin(), attackers.end(), entry, Before), entry);
	}
	mode[slot] = static_cast<uint8_t>(to);
	target[slot] = at;
}

std::span<const Attacker> State::AttackersOf(UnitId at) const {
	const auto first = std::lower_bound(attackers.begin(), attackers.end(), Attacker{at, Orders::NO_UNIT}, Before);
	auto last = first;
	while (last != attackers.end() && last->target == at) ++last;
	return {attackers.data() + (first - attackers.begin()), static_cast<size_t>(last - first)};
}

void State::TargetDied(UnitId dead) {
	const std::span<const Attacker> on = AttackersOf(dead);
	if (on.empty()) return;
	for (const Attacker& a : on) {
		const DenseIndex::Slot slot = SlotOf(a.unit);
		if (slot == DenseIndex::NONE) continue;
		due[slot] = 0;
		pickDue[slot] = 0;
		Schedule(a.unit);
	}
	const auto first = attackers.begin() + (on.data() - attackers.data());
	attackers.erase(first, first + static_cast<std::ptrdiff_t>(on.size()));
}

void State::MarkFrontChanged(UnitId unit) {
	if (SlotOf(unit) != DenseIndex::NONE) changed.Insert(unit);
}

void State::Schedule(UnitId unit) {
	const DenseIndex::Slot slot = SlotOf(unit);
	if (slot != DenseIndex::NONE) wheel.Schedule(unit, std::min(due[slot], pickDue[slot]));
}

void State::TakeDue(Step now, std::span<const UnitId> withOwnStep, std::vector<UnitId>& out) {
	out.clear();
	while (wheel.Now() < now) {
		for (const UnitId unit : wheel.Take()) {
			const DenseIndex::Slot slot = SlotOf(unit);
			if (slot != DenseIndex::NONE && (due[slot] <= now || pickDue[slot] <= now)) out.push_back(unit);
		}
	}
	for (const UnitId unit : stepping) out.push_back(unit);
	for (const UnitId unit : changed) out.push_back(unit);
	for (const UnitId unit : withOwnStep) {
		if (SlotOf(unit) != DenseIndex::NONE) out.push_back(unit);
	}
	changed.Clear();
	std::sort(out.begin(), out.end());
	out.erase(std::unique(out.begin(), out.end()), out.end());
}

void State::NoteStarted(UnitId unit, float gx, float gz) { started.push_back({GroupKey(gx, gz), unit}); }

void State::BeginStep() {
	events.clear();
	started.clear();
}

// TakeDue gives the same units from this wheel as from the saved one. Every write of due or pickDue is followed by
// Schedule (Start, TargetDied, the end of Visit), and a unit taken while due is always visited and so scheduled again;
// so each task always has an entry waiting at max(min(due, pickDue), Now() + 1). Other entries (older schedules, ended
// tasks) give a unit only when due <= now or pickDue <= now, and then that entry gives it too. So the wheel's part of
// TakeDue is exactly the tasks with min(due, pickDue) <= now: a function of the saved columns and Now() alone. Take
// sorts and drops repeats, so neither the order within a bucket nor ring against heap matters.
void State::RebuildWheel(Step last) {
	wheel.Init(WHEEL_BUCKETS, WHEEL_PER_BUCKET, units.index.Capacity(), last);
	for (DenseIndex::Slot i = 0; i < units.index.Size(); ++i) Schedule(units.index.IdOf(i));
}

Step NextUpkeep(uint8_t& flags, UnitId unit, Step now, Step tick) { return Phased(flags, UPKEEP_PHASED, unit, now, tick); }
Step NextPick(uint8_t& flags, UnitId unit, Step now, Step tick) { return Phased(flags, PICK_PHASED, unit, now, tick); }

FightPlan PlanFight(bool canEngage, bool nearRoute, float distSq, float reach) {
	if (!canEngage || !nearRoute) return FightPlan::Drop;
	return distSq <= reach * reach ? FightPlan::TryLine : FightPlan::Close;
}

bool ChaseAgain(const Resume& sent, float x, float y, float z, bool driving) {
	if (!sent.set || !driving) return true;
	const float dx = x - sent.x, dy = y - sent.y, dz = z - sent.z;
	return dx * dx + dy * dy + dz * dz > CHASE_AGAIN_ELMO * CHASE_AGAIN_ELMO;
}

float CloseRadius(float reach, const Params& p) {
	const float least = 1;
	return std::max(least, reach * p.stopShare);
}

bool Arrived(Headway& arrival, Mode mode, float distSq, bool air, Step now, const Params& p) {
	if (mode != Mode::Route) return false;
	const float arrive = air ? p.airArrive : p.arrive;
	if (distSq <= arrive * arrive) return true;
	// a group sent to one point: the first stands on it, the others stop beside it and are done
	const float near = p.groupNear * arrive;
	if (distSq > near * near) {
		arrival.set = false;
		return false;
	}
	if (!arrival.set || distSq < arrival.best - p.headway) arrival = {true, distSq, now};
	return static_cast<float>(now - arrival.at) >= p.backStall;
}

bool StillReturning(Headway& back, float distSq, Step now, const Params& p) {
	if (!back.set || distSq < back.best - p.headway) back = {true, distSq, now};
	return static_cast<float>(now - back.at) < p.backStall;
}

bool Beats(const PickKey& candidate, const PickKey& best) {
	if (candidate.group != best.group) return candidate.group < best.group;
	if (candidate.rank != best.rank) return candidate.rank < best.rank;
	return candidate.distSq < best.distSq;
}

uint64_t GroupKey(float gx, float gz) { return (static_cast<uint64_t>(Tenths(gx)) << 32) | Tenths(gz); }   // DESIGN: x in the high half of the key

} // namespace KT1::Core::AMove
