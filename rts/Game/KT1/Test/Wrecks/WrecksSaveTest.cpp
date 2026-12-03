/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core cases (LUA-FREE H06 pattern): a busy book saved and loaded into a fresh one writes the same bytes and
// makes the same wrecks; a book inside its pass, other defs, ids out of range and a cut chunk are refused.

#include <string>
#include <vector>

#include "Game/KT1/Core/Wrecks/WrecksSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Wrecks;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr int UNITS = 64;
constexpr int FEATURES = 64;
constexpr int NOW = 40;      // the step of the save

struct Plain: World {
	std::vector<std::string> log;
	int feature = 0;

	void Say(const std::string& what, int id, float a = 0) { log.push_back(what + " " + std::to_string(id) + " " + std::to_string(a)); }
	UnitFacts Unit(int id) override {
		UnitFacts u;
		u.exists = true;
		u.health = 80;
		u.maxHealth = 100;
		u.x = static_cast<float>(id) * 8;
		u.z = 16;
		u.heading = id;
		return u;
	}
	Cost UnitCost(int) override { return {100, 400}; }
	float Ground(float x, float) override { return x > 100 ? -5.0f : 5.0f; }
	FeatureFacts Feature(int) override { return {true, 100, 10, 20, 30, 40}; }
	int Make(const Creation& c) override {
		Say("make", c.unit, c.x);
		return feature++;
	}
	void Block(int, const Creation&) override {}
	Angles Rotation(int) override { return {0, 1, 0}; }
	void Lay(int id, int, const Angles& a) override { Say("lay", id, a[0]); }
	void Keep(int id, const Angles& a) override { Say("keep", id, a[0]); }
	void Finish(int id, const Wreck& w) override { Say("finish", id, w.metal + w.energy + w.health); }
	void Shrink(int id, float m, float, float, float) override { Say("shrink", id, m); }
};

std::vector<DefFacts> Defs() {
	std::vector<DefFacts> d(2);
	for (DefFacts& f : d) {
		f.leaves = true;
		f.ownModel = true;
		f.wreck = 9;
	}
	d[1].deathDelay = 5.0f;   // due past the wheel's ring
	return d;
}

void Reset(Book& b, bool rateFix, float damageScale, size_t defs = 2) {
	Settings s;
	s.stepsPerSecond = 30;
	s.rateFix = rateFix;
	s.damageScale = damageScale;
	s.poseHold = 2;
	s.posePeriod = 1;
	std::vector<DefFacts> d = Defs();
	d.resize(defs);
	b.Reset(s, d, true, 0);
}

void Pass(Book& b, World& w, int frame) {
	b.Begin(frame);
	for (Pause p = b.Next(w); p.kind != Pause::Kind::None; p = b.Next(w)) {
		if (p.kind == Pause::Kind::Pose) b.Pose({true, 0.5f, 0.25f}, w);
		if (p.kind == Pause::Kind::Poses) {
			std::vector<PoseNow> answers(p.features.size());
			for (PoseNow& a : answers) a = {true, false, {0.5f, 1, 0.25f}};
			b.Poses(answers, w);
		}
	}
}

void Kill(Book& b, World& w, int unit, int def, int frame, Cargo::Kind cargo = Cargo::Kind::Absent) {
	Death d;
	d.unit = unit;
	d.def = def;
	d.frame = frame;
	d.cargo.kind = cargo;
	b.Died(d, w);
}

// a placed and posed wreck, two waiting (one far off), one held, marks, and a hit
void Busy(Book& b, World& w) {
	Reset(b, false, 0.25f);
	Values v;
	v.eco = true;
	v.massFactor = 0.8f;
	v.energyFactor = 0.25f;
	v.healthFactor = 0.5f;
	v.tierFactor = {1.0f, 0.75f};
	v.waterFactor = 0.5f;
	v.overkillLimit = 1;
	v.minBuilt = 0.5f;
	v.delay = 1;
	v.deathTicks = 4;
	b.SetValues(v);
	Kill(b, w, 10, 0, 1);
	for (int f = 1; f < NOW; ++f) Pass(b, w, f);
	b.Damaged(11, 1.0f / 3.0f, false, w);
	b.MarkNoWreck(12);
	b.MarkNoOverkill(13);
	Kill(b, w, 14, 0, 30);
	Kill(b, w, 15, 1, 30);
	Kill(b, w, 16, 0, 30, Cargo::Kind::Hold);
	Kill(b, w, 12, 0, 30);
	Pass(b, w, NOW);
}

std::string Saved(const Book& b) {
	Writer w;
	SaveAccess::Save(b, w);
	return w.Bytes();
}

bool Loads(const std::string& bytes, size_t defs = 2, int units = UNITS, int features = FEATURES) {
	Book b;
	Reset(b, true, 1, defs);
	Reader r(bytes);
	return SaveAccess::Load(b, units, features, NOW, r) && r.Ok() && r.AtEnd();
}

} // namespace

KT1_CASE("WRK-SAVE-ROUNDTRIP", "a loaded book writes the same bytes and makes the same wrecks") {
	Book a;
	Plain wa;
	Busy(a, wa);
	KT1_CHECK(a.Pending() == 2 && a.Posed() == 1 && a.Holds(16));
	const std::string bytes = Saved(a);
	Book b;
	Reset(b, true, 1);
	Reader r(bytes);
	KT1_CHECK(SaveAccess::Load(b, UNITS, FEATURES, NOW, r));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(Saved(b) == bytes);
	KT1_CHECK(b.Pending() == 2 && b.Posed() == 1 && b.Holds(16) && b.Ours(0));
	int feature = NONE;
	KT1_CHECK(b.MadeOf(10, feature) == Made::Placed && feature == 0);
	KT1_CHECK(b.MadeOf(16, feature) == Made::Held);
	Plain wb;
	wa.log.clear();
	wb.feature = wa.feature;
	Wreck out;
	KT1_CHECK(a.Release(16, 8, 5, 8, NOW, wa, out) && b.Release(16, 8, 5, 8, NOW, wb, out));
	for (Book* book : {&a, &b}) {
		Plain& w = book == &a ? wa : wb;
		KT1_CHECK(book->FeatureDamaged(0, 8, true, w) == 2);   // the saved damage scale
		Kill(*book, w, 11, 0, NOW + 1);
		Kill(*book, w, 13, 0, NOW + 1);
		for (int f = NOW + 1; f < NOW + 250; ++f) Pass(*book, w, f);
	}
	KT1_CHECK(a.Pending() == 0);
	KT1_CHECK(wa.log == wb.log);
	KT1_CHECK(Saved(a) == Saved(b));
}

KT1_CASE("WRK-SAVE-REFUSALS", "a book inside its pass, other defs, ids out of range and a cut chunk are refused") {
	Book a;
	Plain world;
	Busy(a, world);
	const std::string bytes = Saved(a);
	KT1_CHECK(Loads(bytes));
	KT1_CHECK(!Loads(bytes, 1) && !Loads(bytes, 2, 12) && !Loads(bytes, 2, UNITS, 0));
	{   // not fresh
		Reader r(bytes);
		KT1_CHECK(!SaveAccess::Load(a, UNITS, FEATURES, NOW, r));
	}
	{   // inside its pass
		Book b;
		Plain w;
		Busy(b, w);
		b.Begin(NOW + 1);
		KT1_CHECK(b.Next(w).kind == Pause::Kind::Poses);
		KT1_CHECK(!Loads(Saved(b)));
	}
	for (size_t cut = 0; cut < bytes.size(); ++cut) KT1_CHECK(!Loads(bytes.substr(0, cut)));
	KT1_CHECK(!Loads(bytes + std::string(1, '\0')));
	for (size_t at = 0; at < bytes.size(); ++at) {   // a corrupt byte: refused, or a book that can be run
		for (const unsigned char value : {0x7f, 0xff}) {
			std::string bad = bytes;
			bad[at] = static_cast<char>(value);
			Book b;
			Reset(b, true, 1);
			Reader r(bad);
			if (!SaveAccess::Load(b, UNITS, FEATURES, NOW, r) || !r.Ok() || !r.AtEnd()) continue;
			Plain w;
			Pass(b, w, NOW + 1);
		}
	}
}
