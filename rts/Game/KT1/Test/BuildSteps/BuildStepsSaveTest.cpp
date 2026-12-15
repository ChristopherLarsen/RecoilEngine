/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core cases (LUA-FREE H06 pattern): a busy walk saved and loaded into a fresh one writes the same bytes and
// goes on the same; a walk inside a step, other sizes, ids out of range and a cut chunk are refused.

#include <string>
#include <vector>

#include "Game/KT1/Core/BuildSteps/BuildStepsSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::BuildSteps;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr int32_t UNITS = 40;
constexpr int32_t TEAMS = 2;
constexpr int32_t BUILDER_DEF = 0, SITE_DEF = 1, FACTORY_DEF = 2;
constexpr int32_t BUILDER = 3, SITE = 4, CAPTOR = 5, TARGET = 6, FACTORY = 7, PRODUCT = 8, RECLAIMER = 9, OLD = 10;

std::vector<DefFacts> Defs() {
	std::vector<DefFacts> d(3);
	d[BUILDER_DEF].builder = true;
	d[BUILDER_DEF].buildSpeed = 10;
	d[BUILDER_DEF].buildDistance = 100;
	d[SITE_DEF].buildTime = 100;
	d[SITE_DEF].metal = 200;
	d[SITE_DEF].energy = 400;
	d[SITE_DEF].capturable = true;
	d[SITE_DEF].reclaimable = true;
	d[FACTORY_DEF] = d[BUILDER_DEF];
	d[FACTORY_DEF].factory = true;
	d[FACTORY_DEF].hasGap = true;
	return d;
}

Values Active() {
	Values v;
	v.settleSteps = 3;
	v.stepsPerSecond = 30;
	v.settlesPerSecond = 10;
	v.startHealth = 4;
	v.reclaimFactor = 4;
	v.captureFactor = 2;
	v.repairFactor = 0.5f;
	v.unitReclaimFactor = 10;
	v.captureGrace = 90;
	v.workLatency = 6;
	v.restartS = 0.5f;
	return v;
}

// answers from a few fixed units and logs what is written
struct Plain: World {
	std::vector<std::string> log;

	static int32_t DefOf(UnitId id) {
		if (id == BUILDER || id == CAPTOR || id == RECLAIMER) return BUILDER_DEF;
		return id == FACTORY ? FACTORY_DEF : SITE_DEF;
	}
	void Say(const std::string& what, int32_t id, float a = 0, float b = 0) {
		log.push_back(what + " " + std::to_string(id) + " " + std::to_string(a) + " " + std::to_string(b));
	}
	UnitFacts Unit(UnitId id) override {
		UnitFacts u;
		u.exists = id >= BUILDER && id <= OLD;
		u.def = DefOf(id);
		u.team = id == TARGET ? 1 : 0;
		u.health = 50;
		u.maxHealth = 100;
		u.progress = (id == SITE || id == PRODUCT) ? 0.5f : 1.0f;
		u.beingBuilt = u.progress < 1;
		return u;
	}
	Place Where(UnitId) override { return {}; }
	UnitId Building(UnitId id) override { return id == BUILDER ? SITE : (id == FACTORY ? PRODUCT : NONE); }
	bool Paused(UnitId) override { return false; }
	bool Queued(UnitId) override { return true; }
	bool HasOrders(UnitId) override { return true; }
	Guards GuardsOf(UnitId) override { return {}; }
	CommandFacts Order(UnitId) override { return {}; }
	FeatureFacts Feature(int32_t id) override {
		FeatureFacts f;
		f.exists = id == 12;
		f.left = {50, 20};
		f.maxima = {60, 30};
		return f;
	}
	Amounts Stored(int32_t) override { return {0, 0}; }
	Amounts Storage(int32_t) override { return {1000, 1000}; }
	float TeamValue(int32_t, Param) override { return 0; }
	void Near(const KT1::Core::Placement::Rect&, std::vector<NearUnit>&) override {}
	void SetHealth(UnitId id, float h) override { Say("health", id, h); }
	void SetBuild(UnitId id, float h, float p) override { Say("build", id, h, p); }
	void SetMaxHealth(UnitId id, float h) override { Say("max", id, h); }
	void SetCapture(UnitId id, float p) override { Say("capture", id, p); }
	void Destroy(UnitId id) override { Say("destroy", id); }
	UnitId Create(int32_t, const Place&, int32_t, int32_t) override { return NONE; }
	void DestroyFeature(int32_t id) override { Say("gone", id); }
	void SetFeature(int32_t id, Amounts left, float, Amounts) override { Say("feature", id, left.m, left.e); }
	void Request(int32_t, Amounts a, UnitId, uint32_t tag) override { Say("ask", static_cast<int32_t>(tag), a.m, a.e); }
	void Gain(int32_t team, Amounts a) override { Say("gain", team, a.m, a.e); }
	void ReclaimOrder(UnitId b, int32_t f) override { Say("order", b, static_cast<float>(f)); }
	void UnitValue(UnitId id, Param p, float v) override { Say("param", id, static_cast<float>(p), v); }
	void SetTeamValue(int32_t team, Param p, float v, bool) override { Say("team", team, static_cast<float>(p), v); }
	void Rolled(const RollLine& line) override { Say("rolled", line.unit); }
	void Note(Column, int32_t, int32_t, float) override {}
};

Input Change(Op op, int32_t unit, int32_t other = NONE, int32_t def = NONE) {
	Input in;
	in.op = op;
	in.unit = unit;
	in.other = other;
	in.def = def;
	return in;
}

// one step's inputs and its whole walk
void Settle(Walk& w, World& world, int32_t now) {
	w.Apply(Change(Op::CaptureStep, CAPTOR, TARGET));
	w.Apply(Change(Op::FeatureStep, RECLAIMER, 12));
	if (now % 2 == 0) w.Apply(Change(Op::ReclaimStep, RECLAIMER, OLD));
	Pending p;
	for (int i = 0; i < 100 && w.Step(now, world, p); ++i) {}
}

void Init(Walk& w, int32_t units = UNITS, int32_t teams = TEAMS) { w.Init(units, teams, Active(), Defs(), CommandIds{130}); }

// two seconds of work, with the last settle's requests not yet granted
void Busy(Walk& w, World& world) {
	Init(w);
	for (const int32_t id : {BUILDER, CAPTOR, RECLAIMER}) w.Apply(Change(Op::Existing, id, NONE, BUILDER_DEF));
	Input made = Change(Op::Created, PRODUCT, FACTORY, SITE_DEF);
	made.otherDef = FACTORY_DEF;
	made.now = 5;
	w.Apply(Change(Op::Existing, FACTORY, NONE, FACTORY_DEF));
	w.Apply(made);
	Input in = Change(Op::WreckMult, 12);
	in.on = true;
	in.value = 1.5f;
	w.Apply(in);
	in = Change(Op::PairHold, FACTORY_DEF, NONE, SITE_DEF);
	in.value = 0.25f;
	w.Apply(in);
	in = Change(Op::IdealClear, SITE_DEF);
	in.value = 0.75f;
	w.Apply(in);
	in = Change(Op::Points, NONE);
	in.points = {{160, 320, 2, 4}};
	w.Apply(in);
	in = Change(Op::HydroPoints, NONE);
	in.points = {{320, 160}};
	w.Apply(in);
	in = Change(Op::Facts, NONE);
	in.facts.carriers = {CAPTOR};
	in.facts.fixed = {{1, 2.0f}};
	w.Apply(in);
	in = Change(Op::Values, NONE);
	in.values = Active();
	in.values.startHealth = 7;
	in.values.captureGrace = 45;
	w.Apply(in);
	w.Apply(Change(Op::WreckMade, OLD, 12));
	for (int32_t now = 0; now < 60; ++now) {
		Settle(w, world, now);
		if (now < 57) {
			for (uint32_t tag = 0; tag < 4; ++tag) w.Grant(tag, 0.5f, now, world);
		}
	}
}

std::string Saved(const Walk& w) {
	Writer out;
	SaveAccess::Save(w, out);
	return out.Bytes();
}

bool Loads(const std::string& bytes, int32_t units = UNITS, int32_t teams = TEAMS) {
	Walk w;
	Init(w, units, teams);
	Reader r(bytes);
	return SaveAccess::Load(w, r) && r.Ok() && r.AtEnd();
}

} // namespace

KT1_CASE("BST-SAVE-CAPTURE", "unused room in an older save gives no free energy and a partial grant survives a save") {
	Writer old;
	old.U32(1); old.I32(TARGET);
	old.U32(1); old.I32(CAPTOR); old.F32(0.25f);
	old.F32(0.25f); old.F32(0.75f); old.I32(3); old.I32(0); old.Bool(true); old.Bool(false);
	old.U32(1); old.I32(CAPTOR); old.I32(TARGET);
	Capture c;
	c.Init(UNITS, 90);
	const auto legacy = old.Bytes();
	Reader input(legacy);
	KT1_CHECK(SaveAccess::Load(c, input) && input.AtEnd() && c.Prepaid(TARGET) == 0);
	KT1_CHECK(!c.Fund(TARGET, 0.25f, 0.125f));
	Writer saved;
	SaveAccess::Save(c, saved);
	const auto bytes = saved.Bytes();
	Reader resume(bytes);
	Capture restored;
	restored.Init(UNITS, 90);
	KT1_CHECK(SaveAccess::Load(restored, resume) && resume.AtEnd());
	KT1_CHECK(restored.Prepaid(TARGET) == 0.125f && restored.Fund(TARGET, 0.25f, 0.125f));
	KT1_CHECK(restored.Prepaid(TARGET) == 0);
}

KT1_CASE("BST-SAVE-FIXED", "instant build follows the saved team and resets on a new match") {
	Walk a, b;
	Init(a);
	Input in = Change(Op::CheatFixed, NONE, 1);
	in.value = 0.1f;
	a.Apply(in);
	const auto bytes = Saved(a);
	Init(b);
	Reader r(bytes);
	KT1_CHECK(SaveAccess::Load(b, r));
	KT1_CHECK(!b.FixedTime(0) && b.FixedTime(1));
	in.value = 0.0f;
	b.Apply(in);
	KT1_CHECK(!b.FixedTime(1));
	Init(a);
	KT1_CHECK(!a.FixedTime(1));
}

KT1_CASE("BST-SAVE-ROUNDTRIP", "a loaded walk writes the same bytes and goes on as the saved one") {
	Walk a;
	Plain wa;
	Busy(a, wa);
	const std::string bytes = Saved(a);
	Walk b;
	Init(b);
	Reader r(bytes);
	KT1_CHECK(SaveAccess::Load(b, r));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(Saved(b) == bytes);
	Amounts paidA, paidB;
	KT1_CHECK(a.PaidOf(SITE, paidA) && b.PaidOf(SITE, paidB) && paidA.m == paidB.m && paidA.m > 0);
	float progressA = 0, progressB = 0;
	KT1_CHECK(a.CaptureProgress(TARGET, progressA) && b.CaptureProgress(TARGET, progressB) && progressA == progressB);
	KT1_CHECK(b.BuiltBy(PRODUCT) == FACTORY && b.ActiveValues().startHealth == 7);
	wa.log.clear();
	Plain wb;
	for (uint32_t tag = 0; tag < 4; ++tag) {   // the requests open at the save are granted after the load
		a.Grant(tag, 0.5f, 60, wa);
		b.Grant(tag, 0.5f, 60, wb);
	}
	KT1_CHECK(!wb.log.empty());
	for (int32_t now = 60; now < 120; ++now) {
		Settle(a, wa, now);
		Settle(b, wb, now);
		for (uint32_t tag = 0; tag < 4; ++tag) {
			a.Grant(tag, 0.5f, now, wa);
			b.Grant(tag, 0.5f, now, wb);
		}
	}
	a.Apply(Change(Op::Destroyed, FACTORY));
	b.Apply(Change(Op::Destroyed, FACTORY));
	KT1_CHECK(wa.log == wb.log);
	KT1_CHECK(Saved(a) == Saved(b));
}

KT1_CASE("BST-SAVE-REFUSALS", "a walk inside a step, other sizes, bad ids and values, and a cut chunk are refused") {
	Walk a;
	Plain world;
	Busy(a, world);
	const std::string bytes = Saved(a);
	KT1_CHECK(Loads(bytes));
	KT1_CHECK(!Loads(bytes, UNITS * 2) && !Loads(bytes, UNITS, TEAMS + 1));
	{   // inside a step
		Pending p;
		KT1_CHECK(a.Step(60, world, p));
		KT1_CHECK(!Loads(Saved(a)));
	}
	for (size_t cut = 0; cut < bytes.size(); ++cut) KT1_CHECK(!Loads(bytes.substr(0, cut)));
	KT1_CHECK(!Loads(bytes + std::string(1, '\0')));
	{   // settleSteps 0 (after the flag and the three counts)
		std::string bad = bytes;
		for (int i = 0; i < 4; ++i) bad[13 + i] = 0;
		KT1_CHECK(!Loads(bad));
	}
	// any byte set to its highest: refused or loaded, and what loads can be saved again and stepped
	for (size_t at = 0; at < bytes.size(); ++at) {
		std::string bad = bytes;
		bad[at] = static_cast<char>(0xff);
		Walk w;
		Init(w);
		Reader r(bad);
		if (!SaveAccess::Load(w, r) || !r.Ok() || !r.AtEnd()) continue;
		Plain quiet;
		Settle(w, quiet, 60);
	}
}
