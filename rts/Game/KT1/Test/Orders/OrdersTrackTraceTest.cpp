/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: the tracking pass recorded and replayed (TrackRecord.h, TrackTrace.h): the row's round trip, damage, and a
// scenario of several steps run again from the rows alone, at 30 and at 10 steps per second.

#include <string>
#include <vector>

#include "../KT1Test.h"
#include "OrdersTrackFake.h"

using namespace KT1::Test::Track;
namespace Trace = KT1::Core::Trace;

namespace {
	TrackInit Init(int stepsPerSecond, const State& s) {
		TrackInit init;
		init.stepsPerSecond = stepsPerSecond;
		init.maxUnits = UNITS;
		init.arrivalRadiusMu = 1.2f;
		init.giveUpS = 5;
		init.settings.mapX = MAP;
		init.settings.mapZ = MAP;
		init.ids = {1, 2, 10, 128};
		for (const DefFacts& d: s.defs)
			init.defFlags.push_back(d.flags);
		return init;
	}

	std::vector<uint8_t> Written(const TrackInput& in) {
		Trace::Bytes b;
		Put(b, in);
		return {b.View().begin(), b.View().end()};
	}

	bool Read(std::span<const uint8_t> bytes, TrackInput& in) {
		Trace::ByteReader r(bytes);
		return Get(r, in);
	}

	std::string Columns(const TrackOutput& out, const TrackOrderIds& ids) {
		Trace::Outputs columns;
		GiveTrackColumns(out, ids, columns);
		std::string text;
		for (const auto& [name, rows]: columns.Rows()) {
			for (const Trace::Value& row: rows) {
				text += name + " " + std::to_string(row.key[0]) + "," + std::to_string(row.key[2]) + ":";
				for (const float v: row.v)
					text += " " + std::to_string(v);
				text += "\n";
			}
		}
		return text;
	}

	// a stuck unit, a closed goal, a dropped move, a far goal and an immobile mark, over the run's first seconds
	void Prepare(World& w, std::vector<UnitId>& movers) {
		w.Add(3, LAND, 100, 100);
		w.Order(3, 900, 100);
		w.Add(4, SHIP, 100, 300).fill = Fill(Reach::Unreachable, 700, 300);
		w.Order(4, 900, 300);
		w.Add(5, LAND, 100, 500);
		w.Order(5, 900, 500);
		w.Add(6, FOLLOWER, 100, 700).ahead = {{3, 5}};
		w.Order(6, 3500, 700);
		movers = {5, 3, 4, 6};
	}

	// what the world does between the passes
	void Change(World& w, Step now, Step period, std::vector<TrackEvent>& events) {
		if (now == period) {
			w.units[5].queue.clear();
			w.units[5].fill = Fill(Reach::Undecided, 400, 500, SQUARES);
			events.push_back({TrackEventKind::Mark, NO_UNIT, 0, 900, 100, 16, now});
		}
		if (now == period * 2)
			w.units[4].queue.clear();   // the redirect is dropped once
		if (now == period * 3) {
			w.units.erase(3);
			events.push_back({TrackEventKind::Leave, 3, 0, 0, 0, 0, now});
		}
		if (now == period * 4) {
			w.Order(5, 200, 500);
			events.push_back({TrackEventKind::Fresh, 5, LAND, 0, 0, 0, now});
		}
	}
}

KT1_CASE("ORD-TRK-TRACE-ROUNDTRIP", "an input row reads back as written; short, long or foreign bytes are refused") {
	Rate::SetStepsPerSecond(KT1::Test::STEP_RATES[0]);
	auto s = NewState();
	TrackInput in;
	in.hasInit = true;
	in.init = Init(10, *s);
	in.init.schedule = false;
	in.init.skipFarOrderFill = false;
	in.init.skipFarRefill = false;
	in.init.fillBudget = false;
	in.init.settings.terrainDeforms = true;
	in.init.settings.routeFollow = false;
	in.init.values = {0.1f, 5, 8};
	in.now = 91;
	in.events = {{TrackEventKind::Fresh, 5, 2, 1, 2, 3, 90}, {TrackEventKind::Mark, 6, 0, 4, 5, 6, 91}};
	in.movers = {5, 9};
	TrackUnit u;
	u.facts = {5, 2, true, true, true, CommandKind::Move, true, 44, 1, 2, 3, 4, 0.5f};
	u.asked = ASKED_FACTORY | ASKED_BOXED | ASKED_INSIDE | ASKED_AHEAD | ASKED_FILL | ASKED_ROUTE | ASKED_HEIGHT
		| ASKED_FRONT | ASKED_SHAPE | ASKED_KNOWN;
	u.inFactory = u.boxed = u.inside = true;
	u.ahead = {{7, 0.25f}, {8, 3}};
	u.fill = Fill(Reach::Unreachable, 10, 11, 12);
	u.fill.shape = 1;
	u.fill.offGrid = true;
	u.fill.area = {4, 9, 12};
	u.shape = 2;
	u.known = true;
	u.probes = {{3, 1.5f, 2.5f, Fill(Reach::Reachable, 13, 14, 15)}};
	u.route = {true, 88, true};
	u.groundY = 12.5f;
	u.hasFrontTag = true;
	u.frontTag = 99;
	in.units = {u, TrackUnit{}};
	in.units[1].facts.unit = 9;
	const std::vector<uint8_t> bytes = Written(in);
	TrackInput back;
	KT1_CHECK(Read(bytes, back));
	KT1_CHECK(Written(back) == bytes);
	KT1_CHECK_EQ(back.units.size(), 2u);
	KT1_CHECK(back.units[0].facts.speed == 0.5f && back.units[0].probes[0].answer.nz == 14.0f);
	KT1_CHECK(back.units[0].fill.area == u.fill.area && back.units[0].fill.offGrid && back.units[0].shape == 2 && back.units[0].known);
	KT1_CHECK(back.units[0].frontTag == 99u && back.units[0].route.endStep == 88);
	KT1_CHECK(back.init.defFlags == in.init.defFlags && back.init.ids.alt == 128);
	KT1_CHECK(back.init.values == in.init.values);
	KT1_CHECK(back.init.settings.terrainDeforms && !back.init.settings.routeFollow && !back.init.fillBudget);
	for (size_t cut = 0; cut < bytes.size(); ++cut)
		KT1_CHECK(!Read(std::span<const uint8_t>(bytes.data(), cut), back));
	std::vector<uint8_t> longer = bytes;
	longer.push_back(0);
	KT1_CHECK(!Read(longer, back));
	std::vector<uint8_t> foreign = bytes;
	foreign[0] = 2;   // hasInit is neither 0 nor 1
	KT1_CHECK(!Read(foreign, back));
}

KT1_RATE_CASE("ORD-TRK-TRACE-SCENARIO", "recorded passes replayed from their rows give the same columns and state") {
	const int rate = testCase.StepsPerSecond();
	auto live = NewState();
	TrackRun run = NewRun(rate);
	World w;
	std::vector<UnitId> movers;
	Prepare(w, movers);
	std::vector<std::vector<uint8_t>> rows;
	std::vector<std::string> columns;
	std::vector<TrackEvent> events;
	TrackOutput out;
	size_t orders = 0;
	for (Step now = 0; now <= rate * 12; ++now) {
		Change(w, now, run.params.period, events);
		const bool fresh = !events.empty() && events.back().kind == TrackEventKind::Fresh;
		if (!TrackingDue(now, fresh || !live->freshUnits.Empty(), run.params))
			continue;
		TrackInput record;
		record.hasInit = rows.empty();
		if (record.hasInit)
			record.init = Init(rate, *live);
		record.now = now;
		record.events = events;
		for (const TrackEvent& e: events)
			ApplyTrackEvent(*live, e);
		events.clear();
		for (const UnitId id: movers) {
			if (w.units.count(id) != 0)
				record.movers.push_back(id);
		}
		RecordingTrackPort port(w, record);
		WalkTracking(*live, run.params, run.settings, now, record.movers, port, out);
		rows.push_back(Written(record));
		columns.push_back(Columns(out, run.ids));
		orders += out.orders.size();
	}
	KT1_CHECK(orders >= 4);
	auto again = std::make_unique<State>();
	TrackRun replay;
	replay.params.trig = StdTrig();
	for (size_t i = 0; i < rows.size(); ++i) {
		TrackInput in;
		KT1_CHECK(Read(rows[i], in));
		std::vector<std::pair<UnitId, uint16_t>> unanswered;
		RunTrackStep(*again, replay, in, out, &unanswered);
		KT1_CHECK_MSG(unanswered.empty(), "unanswered questions at row " + std::to_string(i));
		KT1_CHECK_MSG(out.missing.empty(), "missing units at row " + std::to_string(i));
		KT1_CHECK_EQ(Columns(out, replay.ids), columns[i]);
	}
	KT1_CHECK(again->failures.size() == live->failures.size() && !live->failures.empty());
	KT1_CHECK(std::equal(again->moveUnits.begin(), again->moveUnits.end(), live->moveUnits.begin(),
	                     live->moveUnits.end()));
}

KT1_CASE("ORD-TRK-TRACE-VALUES", "the data layer's tracking values travel in the init; the run's own values win") {
	OrdersConfig data;
	data.track.progress_min_elmo = 12;
	data.track.retry_max = 7;
	data.refill.max_s = 4;
	data.boxed.directions = 6;
	data.track.give_up_s = 9;
	TrackInit init;
	init.arrivalRadiusMu = 1.2f;
	init.giveUpS = 5;
	init.values = TrackValues(data);
	const OrdersConfig got = TrackConfigOf(OrdersConfig{}, init);
	KT1_CHECK(got.track.progress_min_elmo == 12 && got.track.retry_max == 7);
	KT1_CHECK(got.refill.max_s == 4 && got.boxed.directions == 6);
	KT1_CHECK(got.track.give_up_s == 5);
	KT1_CHECK(TrackValues(got).size() == init.values.size() && !init.values.empty());
	init.values.clear();
	KT1_CHECK(TrackConfigOf(OrdersConfig{}, init).track.progress_min_elmo == OrdersConfig{}.track.progress_min_elmo);
}

KT1_CASE("ORD-TRK-TRACE-COLUMNS", "the columns' keys and the orders in the engine's form") {
	TrackOutput out;
	out.due = {{3, 75, NO_STEP}};
	out.stops = {{3, 700, 100}};
	out.orders = {{3, TrackOrderKind::InsertMove, 0, 710, 8, 100}, {3, TrackOrderKind::Remove, 101, 0, 0, 0}};
	out.failed = {{3, 75, FailReason::NoProgress}};
	const TrackOrderIds ids{1, 2, 10, 128};
	Trace::Outputs columns;
	GiveTrackColumns(out, ids, columns);
	auto& rows = columns.Rows();
	KT1_CHECK_EQ(rows["stale_due"][0].v[0], 75.0f);
	KT1_CHECK_EQ(rows["giveup_due"][0].v[0], -1.0f);
	KT1_CHECK_EQ(rows["stop_x"][0].v[0], 700.0f);
	KT1_CHECK_EQ(rows["stop_z"][0].v[0], 100.0f);
	KT1_CHECK_EQ(rows["order_failed"][0].v[0], 75.0f);
	KT1_CHECK_EQ(rows["orders_given"].size(), 2u);
	KT1_CHECK((rows["orders_given"][0].v == std::vector<float>{1, 128, 0, 10, 0, 710, 8, 100}));
	KT1_CHECK((rows["orders_given"][1].v == std::vector<float>{2, 0, 101}));
	KT1_CHECK_EQ(rows["orders_given"][1].key[0], 3);
}
