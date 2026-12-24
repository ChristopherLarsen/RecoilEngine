/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: the turn of a unit whose front order alone was read (QueuePrefix.h ReadFrontOrPrefix, TurnStep.h
// FrontIsEnough) against the turn with the whole prefix read, over the same units, queues and steps.

#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/QueuePrefix.h"
#include "Game/KT1/Core/Orders/TrackFactsList.h"
#include "Game/KT1/Core/Orders/TurnActions.h"
#include "Game/KT1/Core/Orders/TurnStep.h"

using namespace KT1::Core::Orders;
using KT1::Core::DenseIndex;

namespace {
	constexpr int32_t UNITS = 96;
	constexpr int32_t DEFS = 4;            // 1 a soldier, 2 assists, 3 an unarmed engineer that works on a fight, 4 a soldier
	constexpr int32_t NO_DEF = DEFS + 5;   // outside the state's defs
	constexpr Step STEPS = 400;
	const TurnParams PARAMS = {15, 18, 3, 8, 15, 3};

	enum class ReadMode { Prefix, Front, FrontAlways };

	struct Dice {
		uint32_t seed;
		uint32_t Roll(uint32_t n) {
			seed = seed * 1664525u + 1013904223u;
			return (seed >> 8) % n;
		}
	};

	struct Model {                         // what the engine holds of a unit, the same for both sides
		int32_t defId = 1;
		std::deque<OrderView> queue;
		OwnStep own;
		ReachWalk walk;
		std::vector<GivenWork> given;
		bool hasTask = false;
	};

	OrderView RandomOrder(Dice& dice, uint32_t& tag) {
		static constexpr CommandKind KINDS[] = {CommandKind::Move, CommandKind::Move, CommandKind::Move, CommandKind::AMove,
			CommandKind::Fight, CommandKind::Patrol, CommandKind::Guard, CommandKind::Attack, CommandKind::Repair,
			CommandKind::Reclaim, CommandKind::Build, CommandKind::Wait, CommandKind::LoadUnits, CommandKind::Other};
		OrderView v;
		v.kind = KINDS[dice.Roll(std::size(KINDS))];
		v.tag = ++tag;
		v.internal = dice.Roll(4) == 0;
		v.numParams = static_cast<uint8_t>(dice.Roll(5));
		for (float& p: v.params)
			p = static_cast<float>(dice.Roll(UNITS));
		return v;
	}

	Model RandomUnit(Dice& dice, uint32_t& tag) {
		static constexpr uint32_t LENGTHS[] = {0, 1, 1, 2, 3, 7, 8, 9, 30};
		Model m;
		const uint32_t def = dice.Roll(DEFS + 1);
		m.defId = def == 0 ? NO_DEF : static_cast<int32_t>(def);
		for (uint32_t n = LENGTHS[dice.Roll(std::size(LENGTHS))]; n > 0; --n)
			m.queue.push_back(RandomOrder(dice, tag));
		const auto anyTag = [&] { return m.queue.empty() ? 0u : m.queue[dice.Roll(static_cast<uint32_t>(m.queue.size()))].tag; };
		if (dice.Roll(3) == 0) {
			static constexpr OwnKind KINDS[] = {OwnKind::Repair, OwnKind::Assist};
			m.own.kind = KINDS[dice.Roll(2)];
			m.own.tag = anyTag();
			m.own.target = static_cast<UnitId>(dice.Roll(UNITS));
		}
		if (dice.Roll(4) == 0) {
			m.walk.active = true;
			m.walk.tags[m.walk.count++] = anyTag();
		}
		for (uint32_t n = dice.Roll(3); n > 0 && !m.queue.empty(); --n) {
			const OrderView& o = m.queue[dice.Roll(static_cast<uint32_t>(m.queue.size()))];
			GivenWork g;
			g.kind = o.kind;
			g.target = o.params[0];
			m.given.push_back(g);
		}
		m.hasTask = dice.Roll(2) == 0;
		return m;
	}

	struct Port {
		State& state;
		std::vector<Model>& models;
		ReadMode mode;
		TurnUnit facts;
		std::vector<TurnStrip> strips;
		std::vector<TurnWork> works;
		std::vector<OrderView> fronts;
		int converted = 0;

		const TurnUnit& Read(UnitId unit) {
			const Model& m = models[unit];
			facts = TurnUnit{};
			facts.unit = unit;
			facts.defId = m.defId;
			const auto convert = [this](const OrderView& v) { ++converted; return v; };
			bool frontOnly = false;
			if (mode == ReadMode::Prefix)
				ReadPrefix(facts, m.queue, convert);
			else
				frontOnly = ReadFrontOrPrefix(facts, m.queue, convert, [&](const OrderView& front) {
					return mode == ReadMode::FrontAlways || FrontIsEnough(front, state.Def(m.defId));
				});
			if (!frontOnly) {
				facts.given = m.given;
				for (int i = 0; i < facts.numQueue; ++i) {
					if (facts.queue[i].kind == CommandKind::Attack && facts.queue[i].numParams == 1 && facts.queue[i].tag % 2 == 0)
						facts.unarmedAttacks |= static_cast<uint8_t>(1u << i);
				}
			}
			facts.own = m.own;
			facts.walk = m.walk;
			facts.walking = m.walk.active;
			if (facts.numQueue > 0 && m.hasTask) {
				facts.hasTask = true;
				facts.taskTag = facts.queue[0].tag;
			}
			return facts;
		}
		void Act(const TurnUnit& unit, const TurnWork& work) {
			StripEntries(unit, work.stripBelow, strips);
			fronts.push_back(unit.queue[0]);
		}
		int32_t QueueLenAfter(const TurnUnit& unit) { return static_cast<int32_t>(models[unit.unit].queue.size()); }
		void Done(const TurnWork& work) { works.push_back(work); }
	};

	bool Same(const OrderView& a, const OrderView& b) {
		return a.id == b.id && a.kind == b.kind && a.tag == b.tag && a.options == b.options && a.internal == b.internal
		       && a.shift == b.shift && a.numParams == b.numParams && a.params == b.params;
	}

	bool Same(const TurnWork& a, const TurnWork& b) {
		const TurnFront& f = a.front;
		const TurnFront& g = b.front;
		return a.unit == b.unit && f.path == g.path && f.frontClass == g.frontClass && f.order == g.order
		       && f.orderIndex == g.orderIndex && f.assistFound == g.assistFound && f.engineWork == g.engineWork
		       && a.plain == b.plain && a.startAMove == b.startAMove && a.reach == b.reach && a.guard == b.guard
		       && a.guarded == b.guarded && a.orderTag == b.orderTag && a.stripBelow == b.stripBelow
		       && a.patrolCheck == b.patrolCheck && a.worksOnFight == b.worksOnFight;
	}

	std::unique_ptr<State> NewState() {
		auto s = std::make_unique<State>();
		s->Init(UNITS, DEFS, 1024, 1024, OrdersConfig{});
		s->defs[2].Set(DefFlag::Assists, true);
		for (const DefFlag flag: {DefFlag::Engineer, DefFlag::PatrolHelper, DefFlag::Repairs})
			s->defs[3].Set(flag, true);
		return s;
	}

	struct Tally {
		int visits = 0, different = 0, patrols = 0, plain = 0, strips = 0, worksOnFight = 0, aMoves = 0;
		int full = 0, less = 0;            // orders converted
	};

	Tally Compare(ReadMode mode, uint32_t seed) {
		Dice dice{seed};
		uint32_t tag = 0;
		std::vector<Model> models(UNITS);
		for (Model& m: models)
			m = RandomUnit(dice, tag);
		const auto a = NewState();
		const auto b = NewState();
		Tally t;
		for (Step now = 1; now <= STEPS; ++now) {
			for (int n = 0; n < 6; ++n) {
				const UnitId unit = static_cast<UnitId>(dice.Roll(UNITS));
				models[unit] = RandomUnit(dice, tag);
				a->turn.Add(unit);
				b->turn.Add(unit);
			}
			// a patrol's pending job: only the unit's own turn may clear it
			for (State* s: {a.get(), b.get()}) {
				s->BeginStep();
				for (DenseIndex::Slot slot = 0; slot < 8 && s->turn.Size() > 0; ++slot) {
					const DenseIndex::Slot at = s->SlotOf(s->turn.At(static_cast<int32_t>(slot) % s->turn.Size()));
					if (at != DenseIndex::NONE) s->pending[at].active = true;
				}
			}
			Port full{*a, models, ReadMode::Prefix, {}, {}, {}, {}};
			Port less{*b, models, mode, {}, {}, {}, {}};
			WalkTurns(*a, PARAMS, now, full);
			WalkTurns(*b, PARAMS, now, less);
			t.full += full.converted;
			t.less += less.converted;
			t.visits += static_cast<int>(full.works.size());
			t.strips += static_cast<int>(full.strips.size());
			bool same = full.works.size() == less.works.size() && full.strips.size() == less.strips.size()
			            && a->turnThisStep == b->turnThisStep && a->turn.Size() == b->turn.Size();
			for (size_t i = 0; same && i < full.works.size(); ++i) {
				same = Same(full.works[i], less.works[i]) && Same(full.fronts[i], less.fronts[i]);
				t.patrols += full.works[i].patrolCheck;
				t.plain += full.works[i].plain;
				t.worksOnFight += full.works[i].worksOnFight;
				t.aMoves += full.works[i].startAMove;
			}
			for (size_t i = 0; same && i < full.strips.size(); ++i)
				same = full.strips[i].unit == less.strips[i].unit && full.strips[i].tag == less.strips[i].tag
				       && full.strips[i].index == less.strips[i].index;
			for (int32_t i = 0; same && i < a->turn.Size(); ++i)
				same = a->turn.At(i) == b->turn.At(i);
			for (UnitId unit = 0; same && unit < UNITS; ++unit) {
				const DenseIndex::Slot p = a->SlotOf(unit), q = b->SlotOf(unit);
				same = (p == DenseIndex::NONE) == (q == DenseIndex::NONE);
				if (same && p != DenseIndex::NONE)
					same = a->nextCheck[p] == b->nextCheck[q] && a->frontClass[p] == b->frontClass[q]
					       && a->defId[p] == b->defId[q] && a->pending[p].active == b->pending[q].active;
			}
			t.different += !same;
		}
		return t;
	}
}

KT1_CASE("ORD-TURN-FRONT-ONLY", "a turn that reads the front order alone where that is enough plans and leaves the same") {
	for (const uint32_t seed: {71u, 1233u, 90210u, 4u}) {
		const Tally t = Compare(ReadMode::Front, seed);
		KT1_CHECK_EQ(t.different, 0);
		KT1_CHECK(t.visits > 10000 && t.plain > 1000 && t.patrols > 100 && t.strips > 100);
		KT1_CHECK(t.worksOnFight > 100 && t.aMoves > 100);
		KT1_CHECK(t.less < t.full);
	}
}

KT1_CASE("ORD-TURN-FRONT-CONTROL", "the comparison sees a turn that never reads behind the front order") {
	KT1_CHECK(Compare(ReadMode::FrontAlways, 71).different > 100);
}

KT1_CASE("ORD-TURN-RESET", "a turn's record used again is a new one: no order, list or flag of the unit before is left") {
	Dice dice{77};
	uint32_t tag = 0;
	TurnUnit used;
	for (int n = 0; n < 500; ++n) {
		const Model m = RandomUnit(dice, tag);
		used.defId = m.defId;
		ReadPrefix(used, m.queue, [](const OrderView& v) { return v; });
		used.queueLenAfter = 3;
		used.gone = used.walking = used.hasTask = true;
		used.own = m.own;
		used.walk = m.walk;
		used.given = m.given;
		used.taskTag = tag;
		used.during.push_back({TurnEventKind::Leave, 4});
		used.unarmedAttacks = 5;
		used.Reset(n);
		const TurnUnit fresh;
		bool same = used.unit == n && used.defId == 0 && used.queueLen == 0 && used.queueLenAfter == 0 && !used.gone
		            && used.numQueue == 0 && used.own.kind == OwnKind::None && used.own.tag == 0 && used.own.target == fresh.own.target
		            && !used.walking && !used.walk.active && used.walk.count == 0 && used.walk.tags == fresh.walk.tags
		            && used.given.empty() && !used.hasTask && used.taskTag == 0 && used.during.empty() && used.unarmedAttacks == 0;
		for (size_t i = 0; i < used.queue.size(); ++i)
			same = same && Same(used.queue[i], fresh.queue[i]);
		KT1_CHECK(same);
	}
}

KT1_CASE("ORD-TRACK-FACTS-LIST", "a tracking pass's facts: each mover and each tracked unit once, ascending; only a tracked unit that is no mover is read") {
	Dice dice{5};
	for (int n = 0; n < 300; ++n) {
		std::vector<TrackFacts> movers;
		std::vector<UnitId> tracked;
		std::vector<UnitId> want, wantRead, read;
		for (UnitId unit = 0; unit < 40; ++unit) {
			const bool mover = dice.Roll(3) == 0, kept = dice.Roll(3) == 0, alive = unit % 7 != 0;
			if (mover) movers.emplace_back().unit = unit;
			if (kept) tracked.push_back(unit);
			if (kept && !mover) wantRead.push_back(unit);
			if (mover || (kept && alive)) want.push_back(unit);
		}
		std::vector<TrackFacts> out(3);
		ListFacts(movers, tracked, [&](UnitId unit, TrackFacts& f) {
			read.push_back(unit);
			f = {};
			f.unit = unit;
			return unit % 7 != 0;
		}, out);
		std::vector<UnitId> got;
		for (const TrackFacts& f : out)
			got.push_back(f.unit);
		KT1_CHECK(got == want && read == wantRead);
	}
}
