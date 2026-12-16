/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy replay (docs/engine/LUA-FREE-REPLAY.md): a recorded run's inputs into the Core step, its columns compared
// with what the Lua answered. With --traces each Economy.kt1t runs as a case; the ECOR cases below need no recording.

#include <memory>
#include <string>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyReport.h"
#include "Game/KT1/Core/Economy/EconomyTrace.h"
#include "Game/KT1/Core/Trace/TraceColumns.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/KT1TraceCase.h"

namespace {

using namespace KT1::Core::Economy;
namespace Trace = KT1::Core::Trace;

class EconomyReplay: public Trace::ReplaySystem {
public:
	void Input(std::string_view column, Trace::ByteReader& bytes, int32_t) override {
		if (column == "init") {
			int32_t maxUnits = 0;
			int32_t teams = 0;
			StepValues values;
			if (!GetInit(bytes, maxUnits, teams, values)) return;
			step.Init(maxUnits, teams, values);
			world.Init(maxUnits, teams);
			ready = true;
		} else if (ready && column == "op") {
			KT1::Core::Economy::Input in;
			if (Get(bytes, in)) Apply(step, in);
		} else if (ready && column == "settle") {
			const KT1::Core::Economy::Step now = bytes.Get<int32_t>();
			if (world.Get(bytes)) step.Open(now, world);
		} else if (ready && column == "done") {
			Grant grant;
			const bool ok = bytes.Get<uint8_t>() != 0;
			if (step.Next(grant)) step.Done(ok);
		} else if (ready && column == "close") {
			const KT1::Core::Economy::Step now = bytes.Get<int32_t>();
			const bool hud = bytes.Get<uint8_t>() != 0;
			if (!world.Get(bytes) || !step.Settling()) return;
			step.Close(now, world);
			// computed here: a change after the settle is no part of its columns
			Report(step, world, hud, [&](int32_t id) { return Trace::ReplayColumns{closed, id}; },
				[&](int32_t unit, int32_t sonar, float range) { closed.Give("field_range", {unit, sonar, 0}, {{range}}); });
		}
	}

	void EndStep(int32_t, Trace::Outputs& out) override {
		for (auto& [column, rows] : closed.Rows())
			for (const Trace::Value& row : rows) out.Give(column, row.key, row.v);
		closed.Clear();
	}

private:
	EconomyStep step;
	Snapshot world;
	Trace::Outputs closed;
	bool ready = false;
};

// a world of one army with a producer and an upkeep unit
struct Small: World {
	bool Active(UnitId) const override { return true; }
	int32_t Team(UnitId) const override { return 0; }
	bool Free(int32_t) const override { return false; }
	Amounts Stored(int32_t) const override { return {5, 5}; }
	Amounts Storage(int32_t) const override { return {1000, 1000}; }
	bool Passes(int32_t) const override { return false; }
	bool Takes(int32_t, int32_t) const override { return false; }
};

std::vector<KT1::Core::Economy::Input> Changes() {
	std::vector<KT1::Core::Economy::Input> list(5);
	list[0].op = Op::Finished;
	list[0].unit = 1;
	list[0].def.production = {20, 40};
	list[1].op = Op::Finished;
	list[1].unit = 2;
	list[1].def.upkeep = {0, 200};
	list[1].def.radar = 400;
	list[2].op = Op::Gain;
	list[2].team = 0;
	list[2].amount = {3, 0};
	list[3].op = Op::Request;
	list[3].team = 0;
	list[3].amount = {10, 30};
	list[3].unit = 3;
	list[3].tag = 7;
	list[4].op = Op::Extra;
	list[4].unit = 1;
	list[4].amount = {1, 2};
	return list;
}

// a trace as the adapter writes one, the Lua's answers taken from the live step; `spoil` changes one answer
std::vector<uint8_t> Recorded(float spoil) {
	StepValues values;
	values.stepsPerSecond = 30;
	values.stepsPerSettle = 3;
	values.settlesPerSecond = 10;
	EconomyStep live;
	live.Init(8, 2, values);
	Snapshot taken;
	taken.Init(8, 2);
	const Small world;
	Trace::Writer w;
	w.Begin({"Economy", "test", "small", 30});
	Trace::Bytes b;
	const auto input = [&](const char* column, int32_t at) {
		w.Row(w.ColumnOf(column, Trace::INPUT), at, b.View());
		b.Clear();
	};
	PutInit(b, 8, 2, values);
	input("init", 3);
	for (const int32_t now : {3, 6, 9}) {
		for (const KT1::Core::Economy::Input& change : Changes()) {
			if (now != 3 && change.op == Op::Finished) continue;
			Put(b, change);
			input("op", now);
			Apply(live, change);
		}
		taken.Take(live, world);
		b.Put(now);
		taken.Put(b);
		input("settle", now);
		live.Open(now, taken);
		Grant grant;
		while (live.Next(grant)) {
			// the grant's consumer finishes a unit: a change in the middle of the settle
			KT1::Core::Economy::Input made = Changes()[1];
			made.unit = 4 + now / 3;
			Put(b, made);
			input("op", now);
			Apply(live, made);
			b.Put(static_cast<uint8_t>(now == 9 ? 0 : 1));
			input("done", now);
			live.Done(now != 9);
		}
		taken.Take(live, world);
		b.Put(now);
		b.Put(static_cast<uint8_t>(now == 6 ? 1 : 0));
		taken.Put(b);
		input("close", now);
		live.Close(now, taken);
		Trace::Outputs answers;
		Report(live, taken, now == 6, [&](int32_t id) { return Trace::ReplayColumns{answers, id}; },
			[&](int32_t unit, int32_t sonar, float range) { answers.Give("field_range", {unit, sonar, 0}, {{range}}); });
		// a change after the settle, in the same step: no part of its columns
		Put(b, Changes()[1]);
		input("op", now);
		Apply(live, Changes()[1]);
		for (auto& [column, rows] : answers.Rows()) {
			for (Trace::Value& row : rows) {
				if (column == "share_e" && now == 9) row.v[0] += spoil;
				w.Output(column, 0, now, row.key, row.v);
			}
		}
	}
	w.End();
	const std::span<const uint8_t> bytes = w.Pending();
	return {bytes.begin(), bytes.end()};
}

} // namespace

KT1_TRACE_CASE(Economy, "Economy.kt1t") { return std::make_unique<EconomyReplay>(); }

KT1_CASE("ECOR-REPLAY", "a recorded settle replays with every column the same; a changed answer is found") {
	EconomyReplay clean;
	const Trace::ReplayResult r = Trace::Replay(Recorded(0), clean);
	KT1_CHECK(r.error.empty());
	KT1_CHECK_EQ(r.differences, uint64_t(0));
	KT1_CHECK(r.compared > 40 && r.skipped.empty());
	EconomyReplay spoiled;
	const Trace::ReplayResult d = Trace::Replay(Recorded(0.25f), spoiled);
	KT1_CHECK_EQ(d.differences, uint64_t(1));
	KT1_CHECK_EQ(d.firstDiffStep, 9);
}

KT1_CASE("ECOR-INPUTS", "every change keeps its fields through its trace form; a short one is refused") {
	Trace::Bytes b;
	for (KT1::Core::Economy::Input change : Changes()) {
		b.Clear();
		Put(b, change);
		Trace::ByteReader in(b.View());
		KT1::Core::Economy::Input back;
		KT1_CHECK(Get(in, back));
		KT1_CHECK(back.op == change.op && back.unit == change.unit && back.team == change.team && back.tag == change.tag);
		KT1_CHECK(back.amount.m == change.amount.m && back.amount.e == change.amount.e);
		KT1_CHECK(back.def.production.e == change.def.production.e && back.def.radar == change.def.radar);
		Trace::ByteReader cut(b.View().subspan(0, b.Size() - 1));
		KT1_CHECK(!Get(cut, back));
	}
}

KT1_CASE("ECOR-PRODUCERS", "replay keeps converter, infinite and natural production independent") {
	for (int kind = 0; kind < 4; ++kind) {
		KT1::Core::Economy::Input change;
		change.op = Op::Finished;
		change.def.converter = kind == 1;
		change.def.infinite = kind == 2;
		change.def.natural = kind == 3;
		change.def.productionCap = {10, 20};
		Trace::Bytes bytes;
		Put(bytes, change);
		Trace::ByteReader in(bytes.View());
		KT1::Core::Economy::Input back;
		KT1_CHECK(Get(in, back));
		KT1_CHECK_EQ(back.def.converter, change.def.converter);
		KT1_CHECK_EQ(back.def.infinite, change.def.infinite);
		KT1_CHECK_EQ(back.def.natural, change.def.natural);
		KT1_CHECK_EQ(back.def.productionCap.m, 10.0f);
		KT1_CHECK_EQ(back.def.productionCap.e, 20.0f);
	}
}
