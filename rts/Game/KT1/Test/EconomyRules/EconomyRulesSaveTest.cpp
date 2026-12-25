/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core cases (LUA-FREE H06 pattern): each part, saved and loaded into a fresh one, writes the same bytes
// and answers the same; cut and corrupt chunks and other unit defs are refused.

#include <map>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/EconomyRules/EconomyRulesSave.h"
#include "Game/KT1/Core/Registry/SaveLists.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::EconomyRules;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

template<class Part> std::string Saved(const Part& part) {
	Writer w;
	SaveAccess::Save(part, w);
	return w.Bytes();
}

template<class Part> bool Loaded(Part& part, const std::string& bytes) {
	Reader r(bytes);
	return SaveAccess::Load(part, r) && r.Ok() && r.AtEnd();
}

// the part loads, saves the same bytes again, and every cut of it is refused. fresh(part): made as the adapter makes it
template<class Part, class Fresh> bool RoundTrip(const Part& from, Part& into, Fresh&& fresh) {
	const std::string bytes = Saved(from);
	fresh(into);
	if (!Loaded(into, bytes) || Saved(into) != bytes) return false;
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		Part part;
		fresh(part);
		if (Loaded(part, bytes.substr(0, cut))) return false;
	}
	Part part;
	fresh(part);
	return !Loaded(part, bytes + std::string(1, '\0'));
}

struct ScoutWorld: T36::World {
	bool wanted = false;
	std::vector<std::string> did;
	bool Valid(UnitId) override { return true; }
	bool Position(UnitId, Point& out) override {
		out = {10, 20};
		return true;
	}
	bool MoveWanted(UnitId) override { return wanted; }
	void Hold(UnitId unit, bool on) override { did.push_back("hold " + std::to_string(unit) + (on ? " on" : " off")); }
	void Deployed(UnitId unit, bool on) override { did.push_back("deployed " + std::to_string(unit) + (on ? " 1" : " 0")); }
};

struct ButtonWorld: Reasons::World {
	std::set<int> restricted{101};
	std::vector<int> options{100, 101};
	std::vector<std::string> edits;
	bool Builder(UnitId, int& def, int& team) override {
		def = 5;
		team = 1;
		return true;
	}
	std::span<const int> Options(int) override { return options; }
	std::optional<float> Needed(UnitId) override { return std::nullopt; }
	std::optional<float> NeededFor(UnitId, int) override { return std::nullopt; }
	bool Restricted(int def) override { return restricted.count(def) != 0; }
	void Looked(UnitId, int, int, const std::optional<float>&) override {}
	int Find(UnitId, int option) override { return option; }
	std::string Tooltip(UnitId, int, int) override { return "own"; }
	void Edit(UnitId unit, int, int option, Reasons::Reason reason, const std::string& tooltip) override {
		edits.push_back(std::to_string(unit) + " " + std::to_string(option) + " " + std::to_string(static_cast<int>(reason))
			+ " " + tooltip);
	}
};

struct UpgradeWorld: Upgrade::World {
	bool Alive(UnitId) override { return true; }
	int Def(UnitId) override { return 0; }
	int Team(UnitId) override { return 0; }
	bool Built(UnitId, float& progress) override {
		progress = 1;
		return true;
	}
	bool Position(UnitId, Point&) override { return true; }
	float Radius(UnitId) override { return 1; }
	void Near(const Point&, float, std::vector<UnitId>&) override {}
	bool Allied(int, int) override { return true; }
	bool Guards(UnitId, UnitId, int) override { return false; }
	int Frame() override { return 7; }
	void State(UnitId, Upgrade::Param, float) override {}
	void Suspend(UnitId, bool) override {}
	void Clear(UnitId) override {}
	void AddUpkeep(UnitId, float) override {}
	void Started(UnitId, const Upgrade::Task&) override {}
	void Chained(UnitId, float) override {}
	bool Store(int, int, float&, float&) override { return false; }
	void SetStore(int, int, float) override {}
	void Button(UnitId, int, const std::string&, const std::string&, const std::string&) override {}
};

struct CancelWorld: Cancel::World {
	Cancel::Health site{50, 100, 0.5f};
	int building = NONE;
	bool Valid(UnitId) override { return true; }
	int Def(UnitId unit) override { return unit < 3 ? 0 : 1; }
	int Team(UnitId) override { return 0; }
	bool BeingBuilt(UnitId unit) override { return unit >= 3; }
	bool Read(UnitId unit, Cancel::Health& out) override {
		out = unit == 4 ? site : Cancel::Health{50, 100, 0.5f};
		return true;
	}
	UnitId Building(UnitId) override { return building; }
	int Queued(UnitId, int) override { return 1; }
	int Frame() override { return 100; }
	void AllUnits(std::vector<UnitId>& out) override { out = {1, 4}; }
	void Destroy(UnitId) override {}
	void Decay(UnitId unit, float health, float build) override {
		if (unit == 4) site = {health, site.maxHealth, build};
	}
	bool Store(int, int, float&, float&) override { return false; }
	void SetStore(int, int, float) override {}
	void Total(int, const Cancel::Refunded&) override {}
};

std::vector<Upgrade::DefInput> UpgradeDefs() {
	std::vector<Upgrade::DefInput> d(2);
	d[0].name = "one";
	d[0].upgradeTo = "two";
	d[0].enhanceWork = 4.0f;
	d[1].name = "two";
	d[1].buildTime = 8;
	d[1].metal = 40;
	d[1].energy = 80;
	return d;
}

std::vector<Cancel::DefInput> CancelDefs() {
	return {{true, true, false, 50, 60}, {false, false, false, 100, 800}};
}

Cancel::Settings CancelValues() {
	Cancel::Settings s;
	s.decayPerSecond = 0.125f;
	s.decaySteps = 4;
	s.stepsPerSecond = 10;
	s.confirmSteps = 3;
	s.takeShift = 5;
	s.takeCtrl = 20;
	return s;
}

} // namespace

// a saved scout pass of a version that still held its scouts (up to 1247): both are held until step 84
std::string HeldScouts(int period) {
	Writer w;
	w.I32(period);
	KT1::Core::Registry::PutMap(w, std::map<UnitId, int>{{3, 0}, {20, 0}}, [&w](int) { w.F32(10); w.F32(20); w.F32(0); w.Bool(false); });
	KT1::Core::Registry::PutMap(w, std::map<UnitId, int>{{3, 84}, {20, 84}}, [&w](int until) { w.I32(until); });
	return w.Bytes();
}

KT1_CASE("ECOR-SAVE-SCOUTS", "scouts, packs, the period and the values handed in come back") {
	T36::Values v;
	v.deployIdle = 1;
	v.deployPack = 0.8f;
	v.launchDist = 1.0f / 3.0f;
	T36::Values v2;
	KT1_CHECK(RoundTrip(v, v2, [](T36::Values&) {}));
	KT1_CHECK(v2.launchDist == v.launchDist);
	T36::Scouts a, b;
	ScoutWorld w;
	a.Reset(30, 15);
	const auto none = [](const T36::Seen&) {};
	KT1_CHECK(Loaded(a, HeldScouts(15)) && a.Packs().size() == 2);
	KT1_CHECK(RoundTrip(a, b, [](T36::Scouts& s) { s.Reset(30, 0); }));
	ScoutWorld wb;
	w.did.clear();
	w.wanted = false;
	for (int f = 61; f <= 130; ++f) {
		a.Frame(f, v, w, none);
		b.Frame(f, v, wb, none);
	}
	KT1_CHECK(w.did == wb.did && w.did.size() == 4);   // the two old holds end, two deploy
}

KT1_CASE("ECOR-SAVE-SCOUTS-OLD", "a hold of an older save ends without a write for a unit that is gone, and a destroyed scout is forgotten") {
	struct Gone: ScoutWorld {
		bool Valid(UnitId unit) override { return unit != 20; }
		bool Position(UnitId unit, Point& out) override { return unit != 20 && ScoutWorld::Position(unit, out); }
	} w;
	const auto none = [](const T36::Seen&) {};
	T36::Scouts s;
	s.Reset(30, 0);
	KT1_CHECK(Loaded(s, HeldScouts(15)));
	s.Frame(76, {}, w, none);
	KT1_CHECK(s.Packs().size() == 1 && s.Packs().count(3) == 1 && w.did.empty());
	s.Destroyed(3);
	KT1_CHECK(s.Packs().empty() && s.All().count(3) == 0);
}

KT1_CASE("ECOR-SAVE-TECH", "the primaries come back; other unit defs are refused") {
	std::vector<Tech::DefInput> d(2);
	d[0].role = "primary";
	d[0].domain = "land";
	d[0].tier = 2;
	d[1].role = "secondary";
	d[1].domain = "land";
	d[1].tier = 2;
	Tech::Tech a, b, other;
	a.Reset(d);
	a.Add(9, 0, 1);
	a.Add(4, 0, 0);
	a.Drop(4, 0, 0);
	KT1_CHECK(RoundTrip(a, b, [&d](Tech::Tech& t) { t.Reset(d); }));
	KT1_CHECK(!b.Frozen(1, 1) && b.Frozen(1, 0));
	b.Drop(9, 0, 1);
	KT1_CHECK(b.Frozen(1, 1));
	d[1].domain = "air";
	other.Reset(d);
	KT1_CHECK(!Loaded(other, Saved(a)));
}

KT1_CASE("ECOR-SAVE-ADJACENCY", "the structures come back; a def that is never placed is refused") {
	std::vector<Adjacency::DefInput> d(2);
	d[0].code = "gen";
	d[0].gives.energy = 0.25f;
	d[0].width = d[0].depth = 4;
	d[1].code = "mex";
	d[1].productionEnergy = 10;
	d[1].width = d[1].depth = 4;
	const auto none = [](UnitId, const Adjacency::Factors&) {};
	Adjacency::Adjacency a, b, other;
	a.Reset(d);
	a.Add(12, 1, 0, 0, 0, 1, none);
	a.Add(5, 0, 0, 32, 0, 1, none);
	KT1_CHECK(RoundTrip(a, b, [&d](Adjacency::Adjacency& x) { x.Reset(d); }));
	KT1_CHECK(b.Bonus(b.All().at(12), 1).energy == 1.25f);
	KT1_CHECK(a.SetGiving(5, false, 1, none));        // a giver switched off stays off in the save (version 3)
	Adjacency::Adjacency c;
	KT1_CHECK(RoundTrip(a, c, [&d](Adjacency::Adjacency& x) { x.Reset(d); }));
	KT1_CHECK(!c.All().at(5).giving);
	KT1_CHECK(c.Bonus(c.All().at(12), 1).energy == 1.0f);
	d.resize(1);
	other.Reset(d);
	KT1_CHECK(!Loaded(other, Saved(a)));
}

KT1_CASE("ECOR-SAVE-REASONS", "settings, slot order, caps, what buttons show and their own tooltips come back") {
	Reasons::Settings s;
	s.period = 10;
	s.refresh = 90;
	s.textRestricted = "R";
	s.textCap = "C";
	s.textTier = {{2.0f, "T2"}, {3.0f, "T3"}};
	Reasons::Reasons a, b;
	ButtonWorld w;
	a.Reset(s);
	for (const int unit : {13, 23, 33, 7}) a.Created(unit, true);
	a.Destroyed(13);                                  // 33 takes its place, before 23
	a.Caps({false, true});
	a.Pass(3, "t", w);
	KT1_CHECK(w.edits.size() == 4);
	const auto fresh = [](Reasons::Reasons& r) { r.Reset({}); };
	KT1_CHECK(RoundTrip(a, b, fresh));
	KT1_CHECK(b.Slot(3) == a.Slot(3) && b.Slot(3).front() == 33 && b.Slot(7).size() == 1);
	ButtonWorld wb;
	b.Pass(13, "other", wb);                          // redone after the load: nothing is written again
	KT1_CHECK(wb.edits.empty());
	wb.restricted.clear();
	w.restricted.clear();
	w.edits.clear();
	a.Caps({false, false});
	b.Caps({false, false});
	a.Pass(23, "u", w);
	b.Pass(23, "u", wb);
	KT1_CHECK(w.edits == wb.edits && !w.edits.empty());
	a.Destroyed(33);
	b.Destroyed(33);
	KT1_CHECK(b.Slot(3) == a.Slot(3));
	s.refresh = 0;                                    // a division by it
	a.Reset(s);
	Reasons::Reasons bad;
	fresh(bad);
	KT1_CHECK(!Loaded(bad, Saved(a)));
}

KT1_CASE("ECOR-SAVE-UPGRADES", "settings, tasks and the serial come back; an unknown target is refused") {
	Upgrade::Settings s;
	s.upgradeCommand = 100;
	s.enhanceCommand = 101;
	s.waitCommand = 5;
	s.assistRadius = 30;
	s.assistLook = 3;
	s.stepsPerSecond = 30;
	s.upgradeName = "Up";
	s.enhanceTip = "tip";
	Upgrade::Upgrades a, b;
	UpgradeWorld w;
	a.Reset(s, UpgradeDefs());
	a.Command(8, 0, 100, false, false, std::nullopt, w);
	a.Command(6, 0, 101, false, false, std::nullopt, w);
	KT1_CHECK(a.Count() == 2);
	a.Grant(8, a.Find(8)->serial, 0.25f, 0.5f, w);
	const auto fresh = [](Upgrade::Upgrades& u) {
		Upgrade::Settings engine;
		engine.waitCommand = 5;
		u.Reset(engine, UpgradeDefs());
	};
	KT1_CHECK(RoundTrip(a, b, fresh));
	KT1_CHECK(b.Count() == 2 && b.Find(8)->progress == a.Find(8)->progress && b.Find(8)->progress > 0);
	KT1_CHECK(b.Find(8)->share == a.Find(8)->share && b.Values().waitCommand == 5 && b.Values().upgradeName == "Up");
	a.Command(9, 0, 100, false, false, std::nullopt, w);
	b.Command(9, 0, 100, false, false, std::nullopt, w);
	KT1_CHECK(b.Find(9)->serial == a.Find(9)->serial);
	Upgrade::Upgrades bad;
	std::vector<Upgrade::DefInput> fewer = UpgradeDefs();
	fewer.resize(1);
	bad.Reset({}, fewer);
	KT1_CHECK(!Loaded(bad, Saved(a)));
}

KT1_CASE("ECOR-SAVE-FAST-DECAY", "02-110 an abandoned frame retains its reversible HP loss across load") {
	Cancel::Cancels a, b;
	CancelWorld w;
	auto defs = CancelDefs();
	defs[1].fastBelow = 0.75f;
	defs[1].fastPerSecond = 0.25f;
	a.Reset(CancelValues(), defs);
	a.Decay({}, w);
	KT1_CHECK(w.site.health == 40 && w.site.build == 0.45f);
	KT1_CHECK(RoundTrip(a, b, [&](Cancel::Cancels& c) { c.Reset({}, defs); }));
	w.building = 4;
	b.Decay({}, w);
	KT1_CHECK(w.site.health == 45 && w.site.build == 0.45f);

	// v1 ended at the seeded flag, before the empty map's count.
	std::string old = Saved(b);
	old.resize(old.size() - sizeof(uint32_t));
	Reader in(old);
	KT1_CHECK(SaveAccess::Load(a, in, 1) && in.AtEnd());
	a.Decay({}, w);
	KT1_CHECK(w.site.health == 45);
}

KT1_CASE("ECOR-SAVE-CANCELS", "settings, builders, sites, cancelled items, flags and totals come back") {
	Cancel::Cancels a, b;
	CancelWorld w;
	a.Reset(CancelValues(), CancelDefs());
	a.Created(1, 0, w);
	a.Created(2, 0, w);
	a.Created(5, 1, w);
	a.Created(6, 1, w);
	a.Decay({}, w);                                   // seeds, and marks the sites abandoned
	w.building = 4;
	KT1_CHECK(a.Command(1, 0, -1, true, false, false, false, w) == 4);
	KT1_CHECK(a.CancelSite(6, 0, false, w));
	a.Count(1, 10, 1.0f / 3.0f, w);
	KT1_CHECK(RoundTrip(a, b, [](Cancel::Cancels& c) { c.Reset({}, CancelDefs()); }));
	KT1_CHECK(b.Pending() == 1 && b.Unfinished() == 3 && b.Abandoned() == 3);
	KT1_CHECK(b.NoRefund(4) && b.NoRefund(5) && b.NoRefund(6));   // ECO-016 R5: a cancelled site returns nothing
	KT1_CHECK(b.TotalOf(1) != nullptr && b.TotalOf(1)->e == a.TotalOf(1)->e);
	KT1_CHECK(b.Confirm(4, 102, w) == Cancel::Outcome::NotDue);
	KT1_CHECK(b.Confirm(4, 103, w) == Cancel::Outcome::Kept);
}
