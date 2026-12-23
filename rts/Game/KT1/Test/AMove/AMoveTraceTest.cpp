/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/AMove: the trace (AMoveTrace.h): the rows' round trip, and a run recorded over the fake world replayed from its
// rows alone, at 30 and at 10 steps per second.

#include <memory>
#include <string>
#include <vector>

#include "../KT1Test.h"
#include "../KT1TraceCase.h"

#include "AMoveFake.h"
#include "Game/KT1/Core/AMove/AMoveTrace.h"
#include "Game/KT1/Core/Common/Rate.h"

using namespace AMoveTest;
namespace Trace = KT1::Core::Trace;

namespace {
	// a fake world whose defs come from one table, as the engine's do
	class TableWorld: public World {
	public:
		std::vector<Ord::DefFacts> table = {Soldier(), Worker()};
		const Ord::DefFacts& Facts(UnitId u) override { return table[At(u).def.reach > 0 ? 0 : 1]; }
	};

	// a recorded run: the shadow of the engine adapter, its rows and the rows the Lua would give (here the run's own)
	struct Recording {
		TableWorld world;
		Run run;
		RecordPort port{world, world.table};
		RowBook book;
		Trace::Writer writer;
		Scratch scratch;
		size_t rows = 0;

		explicit Recording(int stepsPerSecond) {
			writer.Begin({"AMove", "test", "small", static_cast<uint32_t>(stepsPerSecond)});
		}
		void Init() {
			TraceInit init;
			init.params = run.params;
			init.patrol = run.config.patrol;
			init.defs = world.table;
			init.maxUnits = UNITS;
			init.allyTeams = 4;
			Trace::Bytes b;
			Put(b, init);
			writer.Row(writer.ColumnOf("init", Trace::INPUT), run.now, b.View());
		}
		void Do(Call call) {
			call.now = run.now;
			Trace::Bytes b;
			Put(b, call);
			port.Begin(b);
			Walker w{run.state, port, run.params, run.config.patrol, scratch, run.now};
			RunCall(w, call);
			writer.Row(writer.ColumnOf("call", Trace::INPUT), run.now, b.View());
			if (call.kind != CallKind::Rows) return;
			Trace::Outputs out;
			book.Give(run.state, [&](UnitId u) {
				const auto it = world.shown.find(u);
				const bool fights = it != world.shown.end() && it->second.first == Mode::Fight && world.At(u).alive;
				return fights ? it->second.second : Ord::NO_UNIT;     // the targeting rule keeps none for a dying unit
			}, out);
			for (const auto& [column, values] : out.Rows()) {
				for (const Trace::Value& v : values) {
					writer.Output(column, 0, run.now, v.key, v.v);
					++rows;
				}
			}
		}
		static Call Of(CallKind kind, UnitId unit = Ord::NO_UNIT) {
			Call c;
			c.kind = kind;
			c.unit = unit;
			return c;
		}
		std::vector<uint8_t> Finish() {
			writer.End();
			return {writer.Pending().begin(), writer.Pending().end()};
		}
	};

	// two attack-moving units, a threat that dies, and the goal reached
	// spoil: one recorded row says another value than Core computes
	std::vector<uint8_t> Scene(int stepsPerSecond, size_t& rows, bool spoil = false) {
		Recording r(stepsPerSecond);
		r.world.Add(1, 0, 0, Soldier(90));
		r.world.Add(4, 0, 20, Worker());
		r.world.Add(2, 300, 100, Soldier(), 1);
		Body& blip = r.world.Add(3, 60, 0, Worker(), 1);   // OR1c: known by radar only, gone after one tick
		blip.seen = false;
		blip.radar = Sight::Blip;
		r.world.area = {0, 0, 200};   // DS-000268: the threat comes inside the no-rush circle on the way
		r.Init();
		for (const UnitId u : {1, 4}) {
			Call start = Recording::Of(CallKind::Start, u);
			start.tag = TAG;
			start.goal = {1000, 0, 0};
			r.Do(start);
		}
		r.Do(Recording::Of(CallKind::Cap));
		r.Do(Recording::Of(CallKind::Rows));
		const int steps = 8 * r.run.params.tick;
		for (int i = 0; i < steps; ++i) {
			++r.run.now;
			if (i == r.run.params.tick) r.world.bodies.erase(3);
			if (i == 2 * r.run.params.tick) r.world.At(2).x = 80;
			r.Do(Recording::Of(CallKind::Walk));
			r.Do(Recording::Of(CallKind::Rows));
			if (i == 4 * r.run.params.tick) {
				r.Do(Recording::Of(CallKind::Died, 2));
				r.world.bodies.erase(2);
			}
			if (i == 6 * r.run.params.tick) {
				r.world.At(1).x = 998;
				r.world.At(1).z = 0;
			}
		}
		if (spoil) r.writer.Output("state", 0, r.run.now, {4, 0, 0}, {{99.0f}});
		rows = r.rows;
		return r.Finish();
	}
}

KT1_CASE("AM-TRACE-ROUNDTRIP", "the init and call rows give back every field; a short row is refused") {
	TraceInit a;
	a.params.tick = 6;
	a.params.directPerCircle = 4;
	a.params.circleRadius = 1.42f;
	a.patrol.repair_threshold = 0.5f;
	a.defs = {Soldier(), Escort()};
	a.maxUnits = 64;
	a.allyTeams = 3;
	Trace::Bytes b;
	Put(b, a);
	Trace::ByteReader r(b.View());
	TraceInit back;
	KT1_CHECK(Get(r, back) && r.Left() == 0);
	KT1_CHECK(back.params.tick == 6 && back.params.directPerCircle == 4 && back.params.circleRadius == 1.42f);
	KT1_CHECK(back.patrol.repair_threshold == 0.5f && back.maxUnits == 64 && back.allyTeams == 3);
	KT1_CHECK(back.defs.size() == 2 && back.defs[0].reach == REACH && back.defs[1].flags == a.defs[1].flags
	          && back.defs[1].escortHalt == a.defs[1].escortHalt);

	Call c;
	c.kind = CallKind::Start;
	c.now = 100000;
	c.unit = 31999;
	c.tag = 0xF0000001u;   // DESIGN: a tag with the high bit set
	c.goal = {1.5f, -2, 3};
	c.changed = {1, 300};
	c.own = {7};
	Trace::Bytes cb;
	Put(cb, c);
	Trace::ByteReader cr(cb.View());
	Call d;
	KT1_CHECK(Get(cr, d) && cr.Left() == 0);
	KT1_CHECK(d.kind == c.kind && d.now == c.now && d.unit == c.unit && d.tag == c.tag && d.goal.y == -2);
	KT1_CHECK(d.changed == c.changed && d.own == c.own);
	Trace::ByteReader cut(cb.View().subspan(0, cb.Size() - 1));
	KT1_CHECK(!Get(cut, d));
}

KT1_RATE_CASE("AM-TRACE-REPLAY", "a recorded run replays clean from its rows, and a row that differs is found") {
	size_t rows = 0;
	const std::vector<uint8_t> trace = Scene(testCase.StepsPerSecond(), rows);
	TraceReplayer clean;
	const Trace::ReplayResult r = Trace::Replay(trace, clean);
	KT1_CHECK_MSG(r.Clean(), r.error + clean.Error() + (r.described.empty() ? "" : r.described[0]));
	KT1_CHECK(r.compared == rows && rows > 40 && r.skipped.empty());
	size_t again = 0;
	const std::vector<uint8_t> spoiled = Scene(testCase.StepsPerSecond(), again, true);
	TraceReplayer other;
	KT1_CHECK(Trace::Replay(spoiled, other).differences > 0);
}

KT1_RATE_CASE("AM-TRACE-MISSING", "a question without a recorded answer shows as a difference") {
	Recording rec(testCase.StepsPerSecond());
	rec.world.Add(1, 0, 0, Soldier());
	rec.Init();
	Call start = Recording::Of(CallKind::Start, 1);
	start.tag = TAG;
	start.goal = {1000, 0, 0};
	rec.Do(start);
	rec.Do(Recording::Of(CallKind::Rows));     // matching rows: the trace knows its output columns
	++rec.run.now;
	// a walk written without its answers
	Call walk = Recording::Of(CallKind::Walk);
	walk.now = rec.run.now;
	Trace::Bytes bare;
	Put(bare, walk);
	rec.writer.Row(rec.writer.ColumnOf("call", Trace::INPUT), rec.run.now, bare.View());
	// no output row is written for this step and a walk gives none: only the missing answers can differ
	TraceReplayer replay;
	const Trace::ReplayResult r = Trace::Replay(rec.Finish(), replay);
	KT1_CHECK(r.differences > 0);
	KT1_CHECK(r.firstDiffStep == rec.run.now);     // the rows before it are clean
}

KT1_RATE_CASE("AM-TRACE-DYING", "a dying unit's task runs from where it is, in the recording and its replay; it keeps no focus") {
	Recording rec(testCase.StepsPerSecond());
	rec.world.Add(1, 500, 0, Soldier()).alive = false;
	rec.world.Add(2, 560, 0, Soldier(), 1);       // nearest the unit
	rec.world.Add(3, 400, 0, Soldier(), 1);       // nearest the map's corner
	rec.Init();
	Call start = Recording::Of(CallKind::Start, 1);
	start.tag = TAG;
	start.goal = {1000, 0, 0};
	rec.Do(start);
	rec.Do(Recording::Of(CallKind::Rows));
	++rec.run.now;
	rec.Do(Recording::Of(CallKind::Walk));
	KT1_CHECK_EQ(rec.run.TargetOf(1), 2);
	rec.Do(Recording::Of(CallKind::Rows));
	TraceReplayer replay;
	const Trace::ReplayResult r = Trace::Replay(rec.Finish(), replay);
	KT1_CHECK_MSG(r.Clean(), r.error + replay.Error() + (r.described.empty() ? "" : r.described[0]));
}

// the recorded runs (core_tests.py --traces <dir>): ORDERS B's proof of S03 and S04
KT1_TRACE_CASE(AMove, "AMove.kt1t") { return std::make_unique<TraceReplayer>(); }
