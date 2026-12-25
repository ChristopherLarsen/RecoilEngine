/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: the walk and the tick (AMoveStep.h; ord_orders.lua SetMode, EndAMove, Drive, AMoveTick, AMoveStart,
// AMoveArrived, CapGroups, AMoveFrame).

#include "AMoveStep.h"

#include <algorithm>

namespace KT1::Core::AMove {

namespace {
	using Slot = DenseIndex::Slot;

	float DistSq(float ax, float az, float bx, float bz) { return (ax - bx) * (ax - bx) + (az - bz) * (az - bz); }

	Mode ModeOf(const Walker& w, Slot slot) { return static_cast<Mode>(w.state.mode[slot]); }

	void Show(Walker& w, UnitId unit, Mode mode, UnitId target) {
		w.state.SetMode(unit, mode, target);
		w.port.ShowMode(unit, mode, target);
	}

	void Drive(Walker& w, UnitId unit) {
		Show(w, unit, Mode::Route, Orders::NO_UNIT);
		w.port.DriveTo(unit, w.state.goal[w.state.SlotOf(unit)]);
	}

	// the steps between this unit's picks
	Step PickTick(Walker& w, UnitId unit) {
		const int32_t scan = w.port.ScanSteps(unit);
		return std::max(scan > 0 ? scan : w.params.tick, w.params.pickEvery);   // MOV-PAR M-8: no more often than pickEvery
	}

	// mode Fight: true when the unit stays on its target; false when it is dropped (now on its way back)
	bool Fight(Walker& w, UnitId unit, Slot slot, float x, float z, float g) {
		const UnitId target = w.state.target[slot];
		const int32_t only = (w.state.flags[slot] & PRIMARY) != 0 ? 1 : 0;   // the weapon the pick was made by
		const Resume resume = w.state.resume[slot];
		float tx = 0, tz = 0;
		const bool alive = target != Orders::NO_UNIT && w.port.Position(target, tx, tz);
		const Engaged reach = alive ? w.port.Engage(unit, target, true, only) : Engaged{};
		const Orders::DefFacts& facts = w.port.Facts(unit);
		const float leash = LeashFor(facts, w.params);                // PARITY:MOVE-ATK-3 the unit's own, else the global
		// PARITY:faf-re CUnitPatrolTask.cpp:497-519, CAcquireTargetTask.cpp:240-255: the route's strip is for the pick alone, and the leash
		// ends the fight. DESIGN: with no leash set the strip still does
		const bool nearRoute = reach.can && (leash > 0 || RouteDistSq(w.state.route[slot], tx, tz, resume.x, resume.z) <= g * g);
		FightPlan plan = PlanFight(reach.can, nearRoute, DistSq(tx, tz, x, z), reach.reach);
		// MOV-PAR M-8: the leash: too far from where it left the route, the target is dropped
		plan = ChasePlan(plan, facts);                                 // PARITY:MOVE-ATK-3 a set 0 never chases
		// PARITY:faf-re CAcquireTargetTask.cpp:240-255: in 3D
		if (leash > 0 && resume.set) {
			const float climb = w.port.Height(unit) - resume.y;
			if (DistSq(x, z, resume.x, resume.z) + climb * climb > leash * leash) plan = FightPlan::Drop;
		}
		if (plan == FightPlan::Drop) {
			if (!w.params.backToRoute) {   // MOV-PAR M-8: on to the leg end from here, not back first
				w.state.resume[slot] = {};
				w.state.back[slot] = {};
				Drive(w, unit);
				return false;
			}
			Show(w, unit, Mode::Back, Orders::NO_UNIT);
			w.port.MoveGoal(unit, resume.x, resume.z, w.params.backGoal);
			return false;
		}
		if (plan == FightPlan::TryLine && w.port.Engage(unit, target, false, only).can) {
			if ((w.state.flags[slot] & HELD) == 0) {   // stop at the weapon's reach
				w.port.MoveGoal(unit, x, z, w.params.holdGoal);
				w.state.flags[slot] |= HELD;
				w.state.chase[slot] = {};
			}
		} else {
			w.state.flags[slot] &= static_cast<uint8_t>(~HELD);
			const float ty = w.port.Height(target);
			if (ChaseAgain(w.state.chase[slot], tx, ty, tz, w.port.Driving(unit))) {
				w.state.chase[slot] = {true, tx, tz, ty};
				w.port.MoveGoal(unit, tx, tz, CloseRadius(reach.reach, w.params));
			}
		}
		return true;
	}

	void Tick(Walker& w, UnitId unit, int32_t depth);

	// after the pick: a halt for the harmless one, else the way back, the route and the builder step
	void GoOn(Walker& w, UnitId unit, Slot slot, float x, float z, UnitId harmless) {
		if (harmless != Orders::NO_UNIT) {
			if (ModeOf(w, slot) != Mode::Halt || w.state.target[slot] != harmless) {
				Show(w, unit, Mode::Halt, harmless);
				w.port.MoveGoal(unit, x, z, w.params.holdGoal);
			}
			return;
		}
		if (ModeOf(w, slot) == Mode::Back) {
			Resume& resume = w.state.resume[slot];
			const float dd = DistSq(x, z, resume.x, resume.z);
			// a return that stops making headway (a friend or wreck on the point) ends too
			if (dd > w.params.arrive * w.params.arrive && StillReturning(w.state.back[slot], dd, w.now, w.params)) return;
			resume = {};
			w.state.back[slot] = {};
		}
		if (ModeOf(w, slot) != Mode::Route) Drive(w, unit);
		if (BuilderStep(w, unit, x, z)) w.state.events.push_back({unit, EventKind::BuilderStep});
	}

	// one tick of the task (every upkeep, and when the pick is due)
	void Tick(Walker& w, UnitId unit, int32_t depth) {
		const Slot slot = w.state.SlotOf(unit);
		float x = 0, z = 0;
		w.port.Position(unit, x, z);
		const float g = GuardRadius(w.port.Facts(unit), w.params);
		// OR7, PARITY:faf-re CUnitPatrolTask.cpp:486-487: the search reads a list that only the guns' own look fills
		// (CAcquireTargetTask.cpp:576), and on hold fire that look ends before it (:506-512): no enemy is found, armed or not, and the
		// unit keeps its route. A fight begun before goes on, without a shot, until its target is gone
		const bool holds = w.port.HoldsFire(unit);
		if (holds && g > 0 && ModeOf(w, slot) == Mode::Fight && Fight(w, unit, slot, x, z, g)) return;
		if (g <= 0 || holds) {
			if (ModeOf(w, slot) != Mode::Route) Drive(w, unit);
			if (g <= 0) return;
			AdvanceLeg(w.state.route[slot], x, z);
			// PARITY:faf-re CUnitPatrolTask.cpp:842-901: with no enemy to take, a builder still looks for work
			if (BuilderStep(w, unit, x, z)) w.state.events.push_back({unit, EventKind::BuilderStep});
			return;
		}
		if (ModeOf(w, slot) == Mode::Fight && Fight(w, unit, slot, x, z, g)) return;
		if (ModeOf(w, slot) == Mode::Route) AdvanceLeg(w.state.route[slot], x, z);
		// only the pick waits for the weapon's scan delay; between picks there is no new target and a halt holds
		Choice choice;
		if (w.now >= w.state.pickDue[slot]) {
			w.state.pickDue[slot] = NextPick(w.state.flags[slot], unit, w.now, PickTick(w, unit));
			w.state.events.push_back({unit, EventKind::PickDue});
			choice = PickEnemy(w, unit, x, z);
		} else if (ModeOf(w, slot) == Mode::Halt) {
			return;
		}
		if (choice.target != Orders::NO_UNIT && depth < 1) {
			if (ModeOf(w, slot) != Mode::Back) w.state.resume[slot] = {true, x, z, w.port.Height(unit)};   // where it left the route
			w.state.flags[slot] &= static_cast<uint8_t>(~(HELD | PRIMARY));
			w.state.chase[slot] = {};
			if (choice.primary) w.state.flags[slot] |= PRIMARY;
			Show(w, unit, Mode::Fight, choice.target);
			Tick(w, unit, 1);
			return;
		}
		GoOn(w, unit, slot, x, z, choice.harmless);
	}

	bool AtGoal(Walker& w, UnitId unit) {
		const Slot slot = w.state.SlotOf(unit);
		float x = 0, z = 0;
		w.port.Position(unit, x, z);
		const Goal& goal = w.state.goal[slot];
		return Arrived(w.state.arrival[slot], ModeOf(w, slot), DistSq(x, z, goal.x, goal.z), w.port.Facts(unit).Air(), w.now, w.params);
	}

	// a builder step is ahead of the order: the upkeep waits, and an enemy found at the pick ends the step
	void WhileStepping(Walker& w, UnitId unit, Slot slot, const StepOrder& own) {
		w.state.flags[slot] |= STEPPING;
		w.state.stepping.Insert(unit);
		if (w.now >= w.state.due[slot]) w.state.due[slot] = w.now + w.params.tick;
		if (w.now < w.state.pickDue[slot]) return;
		w.state.pickDue[slot] = w.now + PickTick(w, unit);
		float x = 0, z = 0;
		w.port.Position(unit, x, z);
		w.state.events.push_back({unit, EventKind::PickDue});
		// OR7: on hold fire no enemy is found (Tick), so none ends the step
		if (!w.port.HoldsFire(unit) && PickEnemy(w, unit, x, z).target != Orders::NO_UNIT) {
			w.port.RemoveOrder(unit, own.tag);
			w.port.DropOwnStep(unit);
		}
	}

	void Visit(Walker& w, UnitId unit) {
		const Slot slot = w.state.SlotOf(unit);
		if (slot == DenseIndex::NONE) return;
		const bool valid = w.port.Valid(unit);
		const FrontOrder front = valid ? w.port.Front(unit) : FrontOrder{};
		const StepOrder own = valid ? w.port.OwnStepOf(unit) : StepOrder{};
		const bool builderStep = (own.kind == Orders::OwnKind::Repair || own.kind == Orders::OwnKind::Reclaim) && own.tag == front.tag;
		if (valid && builderStep) {
			WhileStepping(w, unit, slot, own);
		} else if (!valid || !front.amove || front.tag != w.state.tag[slot]) {
			w.state.events.push_back({unit, EventKind::FrontLost});
			EndTask(w, unit);
		} else if ((w.state.flags[slot] & STEPPING) != 0) {
			w.state.flags[slot] &= static_cast<uint8_t>(~STEPPING);
			w.state.stepping.Erase(unit);
			Drive(w, unit);   // back on the route
		} else if (w.now >= w.state.due[slot] || w.now >= w.state.pickDue[slot]) {
			if (w.now >= w.state.due[slot])
				w.state.due[slot] = NextUpkeep(w.state.flags[slot], unit, w.now, w.params.tick);
			// PARITY (faf-re CAiPathNavigator, read): a unit in state Immobile never counts as stuck
			if (w.port.HeldByScript(unit)) w.state.arrival[slot].at = w.state.back[slot].at = w.now;
			Tick(w, unit, 0);
			if (AtGoal(w, unit) && !w.port.WaitsForFormation(unit)) {
				const uint32_t tag = w.state.tag[slot];
				w.state.events.push_back({unit, EventKind::Arrived});
				EndTask(w, unit);
				w.port.RemoveOrder(unit, tag);   // done: the next order runs
			}
		}
		w.state.Schedule(unit);   // nothing when the task ended
	}
}

void StartTask(Walker& w, UnitId unit, uint32_t tag, const Goal& goal) {
	// an old task of the unit is replaced as the Lua replaces it: its speed cap is not taken off
	if (w.state.Start(unit, tag, goal, w.now) == DenseIndex::NONE) return;
	float x = 0, z = 0;
	w.port.Position(unit, x, z);
	w.scratch.path.clear();
	w.port.Path(unit, goal, w.scratch.path);
	BuildRoute(w.state.route[w.state.SlotOf(unit)], x, z, w.scratch.path, goal.x, goal.z);
	Drive(w, unit);
	if (!w.port.Facts(unit).Air()) w.state.NoteStarted(unit, goal.x, goal.z);
}

void RunWalk(Walker& w, std::span<const UnitId> withOwnStep) {
	w.state.BeginStep();
	w.state.TakeDue(w.now, withOwnStep, w.scratch.due);
	std::vector<AheadAsk>& asks = w.scratch.asks;
	asks.clear();
	for (const UnitId unit : w.scratch.due) {
		const Slot slot = w.state.SlotOf(unit);
		if (slot == DenseIndex::NONE) continue;
		const bool fights = ModeOf(w, slot) == Mode::Fight && (w.state.flags[slot] & STEPPING) == 0;
		asks.push_back({unit, fights ? w.state.target[slot] : Orders::NO_UNIT, (w.state.flags[slot] & PRIMARY) != 0 ? 1 : 0});
	}
	w.port.LookAhead(asks);
	for (const UnitId unit : w.scratch.due) Visit(w, unit);
	w.port.LookAhead({});
}

void EndTask(Walker& w, UnitId unit) {
	const Slot slot = w.state.SlotOf(unit);
	if (slot == DenseIndex::NONE) return;
	const float uncapped = w.state.uncappedSpeed[slot];
	w.state.End(unit);
	if (w.port.Valid(unit) && uncapped >= 0) w.port.SetMaxSpeed(unit, uncapped);
	w.port.ShowMode(unit, Mode::Route, Orders::NO_UNIT);
}

void UnitDestroyed(Walker& w, UnitId unit) {
	w.state.TargetDied(unit);
	EndTask(w, unit);
}

void CapGroups(Walker& w) {
	if (!w.params.groupCap) {          // MOV-PAR M-8: a plain group attack-move has no speed cap
		w.state.started.clear();
		return;
	}
	std::vector<Started>& groups = w.scratch.groups;
	groups.assign(w.state.started.begin(), w.state.started.end());
	w.state.started.clear();
	std::sort(groups.begin(), groups.end(), [](const Started& a, const Started& b) {
		return a.group != b.group ? a.group < b.group : a.unit < b.unit;
	});
	for (size_t first = 0, last = 0; first < groups.size(); first = last) {
		float slowest = w.port.Facts(groups[first].unit).speed;
		for (last = first; last < groups.size() && groups[last].group == groups[first].group; ++last)
			slowest = std::min(slowest, w.port.Facts(groups[last].unit).speed);
		if (last - first < 2) continue;   // DESIGN: a unit alone keeps its speed
		for (size_t i = first; i < last; ++i) {
			const UnitId unit = groups[i].unit;
			const float speed = w.port.Facts(unit).speed;
			const Slot slot = w.state.SlotOf(unit);
			if (speed > slowest && slot != DenseIndex::NONE && w.port.SetMaxSpeed(unit, slowest))
				w.state.uncappedSpeed[slot] = speed;
		}
	}
}

} // namespace KT1::Core::AMove
