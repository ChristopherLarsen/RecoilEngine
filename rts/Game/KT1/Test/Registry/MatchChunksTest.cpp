/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core cases: the match rules' chunks of a running match, through the path a load takes: read in full, written again the same,
// refused when cut short or too long.

#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/Registry/SaveBlock.h"
#include "Game/KT1/Core/AiRefit/AiRefitState.h"
#include "Game/KT1/Core/EcoFrame/EcoFrameState.h"
#include "Game/KT1/Core/MatchEnd/MatchEnd.h"
#include "Game/KT1/Core/MatchFreeze/FreezeState.h"
#include "Game/KT1/Core/MatchObservers/Observers.h"
#include "Game/KT1/Core/MatchStart/StartState.h"
#include "Game/KT1/Core/MatchStats/StatsState.h"
#include "Game/KT1/Core/Pickup/PickupState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Relations/Relations.h"
#include "Game/KT1/Core/Tutorial/Tutorial.h"
#include "Game/KT1/Core/VersionGuard/VersionGuardState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core;
using Registry::Chunk;
using Registry::Reader;

template<class State> std::string Bytes(State s) {
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	return w.Bytes();
}
template<class State> std::string Restore(const std::string& bytes, State& into) {
	const std::vector<Chunk> chunks = {{"Other", 1, "x"}, {"Rule", 1, bytes}};
	return Registry::RestoreChunk(chunks, "Rule", 1, 1, [&into](Reader& r, uint32_t) {
		Registry::WalkIn a(r);
		a(into);
		return a.Ok();
	});
}
template<class State> std::string RoundTrip(const State& s) {   // "": as it should be
	const std::string bytes = Bytes(s);
	State back;
	if (Bytes(back) == bytes) return "an empty state";
	if (const std::string why = Restore(bytes, back); !why.empty()) return why;
	if (Bytes(back) != bytes) return "other bytes";
	State over = s;                    // onto what Start made
	if (!Restore(bytes, over).empty() || Bytes(over) != bytes) return "not over an older state";
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		State part;
		if (Restore(bytes.substr(0, cut), part).empty()) return "a cut chunk read";
	}
	State longer;
	return Restore(bytes + "x", longer).empty() ? "a longer chunk read" : "";
}
} // namespace

KT1_CASE("SAVE-MATCH-RELATIONS", "Relations, Pickup: mid-match chunks") {
	Relations::State r;
	r.values = {0.5f, 30, 64, 10, 20, 5, 32};
	r.control = "common";
	r.offers[0] = {1, 2};
	r.never[3];
	r.focus[0] = -1;
	r.disconnected = {4};
	r.overflow = {{0, true}, {1, false}};
	r.books[1].stored[1] = 12.5f;
	r.books[1].wasted = {1, 2};
	r.start = {{0, 1, true}};
	r.lastPing = {{0, 100}};
	r.nextMark = {{0, 3}};
	r.markers[0][2] = {1, 2, "hill, \"x\""};
	r.launches = {{1, 90, 3, 4}};
	r.signature = "0:1";
	r.pending = {{300.5f, 2, true}};
	r.queued = {2};
	KT1_CHECK(RoundTrip(r).empty());
	Pickup::State p;
	p.kinds[7] = {40, 80};
	Pickup::Job job;
	job.hasGoal = true;
	Pickup::Member m;
	m.unit = 5;
	m.way = Pickup::WALK;
	m.best = INFINITY;
	m.right = 8;
	m.front = -6;
	m.waits = true;
	m.batch = 2;
	job.seq = {m, Pickup::Member{}};
	p.jobs[9] = job;
	p.jobOf = {{5, 9}};
	p.dropped = {{6, "gone"}};
	KT1_CHECK(RoundTrip(p).empty());
}

KT1_CASE("SAVE-MATCH-SCORE", "score samples retain progress-scaled value and older chunks discard absent columns") {
	MatchStats::State source;
	source.begun = true;
	source.counts = {{0, 1}};
	source.Named(0, "Units_History").Set(17, 1);
	source.Named(1, "Objectives.Held").Set(0, 2.5f);
	source.Sample(0, 90);
	source.fighting[0][90] = {42.5f, 3, 1000, 5, 1};
	KT1_CHECK(RoundTrip(source).empty());
	for (uint32_t version = 1; version <= MatchStats::SAVE_VERSION; ++version) {
		Registry::Writer writer;
		Registry::WalkOut out(writer);
		out(source.begun, source.commandDeaths, source.counts);
		if (version >= 2) out(source.series);
		if (version >= 3) out(source.fighting);
		if (version == 4) {
			std::map<int32_t, std::vector<MatchStats::StatV4>> old;
			for (const auto& [team, rows] : source.stats)
				for (const auto& row : rows) old[team].push_back(row);
			out(old);
		} else if (version >= 5) out(source.stats);
		MatchStats::State loaded;
		loaded.Sample(7, 100);
		loaded.fighting[7][100] = {};
		const auto bytes = writer.Bytes();
		Reader reader(bytes);
		Registry::WalkIn in(reader);
		KT1_CHECK(loaded.Read(in, version) && reader.AtEnd());
		KT1_CHECK(loaded.counts == source.counts && loaded.At(7, 100) == nullptr && loaded.At(0, 89) == nullptr);
		KT1_CHECK(version == 1 ? loaded.series.empty() : loaded.series == source.series);
		KT1_CHECK(loaded.Get(0, "Units_History") == 1 && loaded.Get(0, "Units_History", 17) == (version >= 4 ? 1 : 0));
		KT1_CHECK(loaded.Get(1, "Objectives.Held") == (version >= 4 ? 2.5f : 0.0f));
		const auto* score = loaded.At(0, 90);
		if (version < 3) KT1_CHECK(score == nullptr);
		else KT1_CHECK(score && score->massDestroyed == 42.5f && score->commanders == 1);
	}
}

KT1_CASE("MATCH-STAT-TREE", "army stat paths retain independent parents, types, order and category sums") {
	MatchStats::State s;
	s.Named(2, "Economy_Total_Mass").Set(0, 1.25f);
	s.Named(2, "Economy_Total_Power").SetInteger(16777217);
	s.Named(2, "Economy_Total").SetInteger(7);
	s.Named(2, "Economy_TotalOther").SetInteger(9);
	s.Named(3, "Economy_Total_Mass").Set(0, 99.5f);
	const auto tree = s.Tree(2, "Economy_Total");
	KT1_CHECK(tree.name == "Total" && tree.row && tree.row->integer == 7);
	KT1_CHECK(tree.children.size() == 2);
	KT1_CHECK(tree.children.at(0).name == "Mass" && tree.children.at(0).row->value == 1.25f && !tree.children.at(0).row->integer);
	KT1_CHECK(tree.children.at(1).name == "Power" && tree.children.at(1).row->integer == 16777217);
	KT1_CHECK(s.Tree(3, "").children.size() == 1 && s.Tree(0, "Economy").children.empty());
	s.Bump(2, MatchStats::Built, MatchStats::Air, 5);
	s.Bump(2, MatchStats::Built, MatchStats::Air, 7);
	const auto* row = s.Find(2, "Units_History");
	KT1_CHECK(row && row->integer == 2);
	KT1_CHECK(row && row->Sum([](int id) { return MatchStats::HasTag(id == 5 ? "MOBILE AIR" : "AIRBASE", "air"); }) == 1);
	KT1_CHECK(MatchStats::HasTag("first,second,third", "SECOND") && !MatchStats::HasTag("first,second,third", "sec"));
	KT1_CHECK(RoundTrip(s).empty());
}

KT1_CASE("MATCH-STAT-BLUEPRINT", "same-class definitions retain independent counts per army and event") {
	MatchStats::State s;
	s.Bump(0, MatchStats::Built, MatchStats::Air, 5);
	s.Bump(0, MatchStats::Built, MatchStats::Air, 7);
	s.Bump(0, MatchStats::Lost, MatchStats::Air, 5);
	s.Bump(1, MatchStats::Kills, MatchStats::Air, 5);
	KT1_CHECK(s.Get(0, "Units_History") == 2 && s.Get(0, "Units_History", 7) == 1);
	KT1_CHECK(s.Get(0, "Units_Killed", 5) == 1 && s.Get(0, "Units_Killed", 7) == 0);
	KT1_CHECK(s.Get(1, "Enemies_Killed", 5) == 1 && s.Get(0, "Enemies_Killed") == 0);
	s.Named(1, "Custom.Mass").Set(5, 12.25f);
	s.Named(1, "Custom.Mass").Set(5, 3.5f);
	KT1_CHECK(s.Get(1, "Custom.Mass") == 3.5f && s.Get(0, "Custom.Mass") == 0);
	KT1_CHECK(RoundTrip(s).empty());
}

KT1_CASE("SAVE-MATCH-END", "MatchEnd, MatchFreeze, MatchStats, MatchStart, MatchObservers: mid-match chunks") {
	MatchEnd::State e;
	e.kinds = {0, 1, 2};
	e.inPlay = {0, 1};
	e.offers = {1};
	e.defeatedAt = {{2, 400}, {3, MatchEnd::NEVER}};
	e.defeatHow = {{2, "recall"}};
	e.proposal = MatchEnd::Proposal{{0}, {0, 1}, 500};
	e.drawAt = 600;
	MatchEnd::Vote v;
	v.yes = {0};
	v.set = {1, 0};
	v.allies = "0,1";
	e.votes = {v};
	e.ownWait = {{0, INFINITY}};
	e.human = {{1, false}};
	KT1_CHECK(RoundTrip(e).empty());
	MatchFreeze::State f;
	f.at = 77;
	f.stores[0] = {1, 2};
	KT1_CHECK(RoundTrip(f).empty());
	MatchStats::State st;
	st.begun = true;
	st.counts = {{0, 4}, {31, 1}};
	KT1_CHECK(RoundTrip(st).empty());
	MatchStart::State ms;
	ms.revealed = true;
	ms.positions[0] = {1, 2, 3};
	ms.pointOf[0] = 1;
	ms.spawned[0] = {1, 2, 3};
	KT1_CHECK(RoundTrip(ms).empty());
	MatchObservers::State o;
	o.roles = {{0, {false, 0, ""}}, {3, {true, MatchObservers::NONE, "army(2)"}}};
	o.armies = 2;
	KT1_CHECK(RoundTrip(o).empty());
}

KT1_CASE("SAVE-MATCH-OTHERS", "EcoFrame, AiRefit, VersionGuard, Tutorial: mid-match chunks") {
	EcoFrame::State e;
	e.asked[4] = {EcoFrame::SHIELD, 9, 0, 1.5f};
	e.lastTag = 4;
	e.noBlast = {8};
	e.fixed = {{0, 0.1f}};
	KT1_CHECK(RoundTrip(e).empty());
	AiRefit::State a;
	a.kinds = {{3, 360}};
	a.refitting = {{10, 11}};
	KT1_CHECK(RoundTrip(a).empty());
	VersionGuard::State g;
	g.player = 0;
	g.signature = "abc";
	KT1_CHECK(RoundTrip(g).empty());
	Tutorial::State t;
	t.step = 6;
	t.quitAt = Tutorial::NONE;
	t.ring = {true, 1, 2, 80};
	t.at = t.ring;
	t.seen = {"pan"};
	t.order = {"welcome", "camera"};
	t.targets = {12, 13};
	KT1_CHECK(RoundTrip(t).empty());
}
