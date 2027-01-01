/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, engine-free: structure upgrades and unit enhancements. Names, numbers and ids are the tests' own.

#include "Game/KT1/Core/Economy/EconomySave.h"
#include "Game/KT1/Core/EconomyRules/EconomyRulesSave.h"
#include "Game/KT1/Core/EconomyRules/Upgrade.h"
#include "Game/KT1/Core/Shields/ShieldState.h"
#include "Game/KT1/Test/KT1Test.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace KT1::Core::EconomyRules;
using namespace KT1::Core::EconomyRules::Upgrade;

enum Defs { MEX1, MEX2, MEX3, PLANT, LOST, TUNE, BUILDER, PLAIN, HIVE1, HIVE2, HIVE3, SONAR1, SONAR2, SONARSHIP, DEFS };
constexpr int UP = 100;
constexpr int ENH = 101;
constexpr int WAIT = 5;
constexpr int STOP = 0;
constexpr int GUARD = 25;

std::vector<DefInput> Inputs() {
	std::vector<DefInput> d(DEFS);
	d[MEX1].name = "mex1";
	d[MEX1].upgradeTo = "mex2";
	d[MEX1].extractor = true;
	d[MEX2].name = "mex2";
	d[MEX2].upgradeTo = "mex3";
	d[MEX2].buildTime = 8;
	d[MEX2].metal = 40;
	d[MEX2].energy = 80;
	d[MEX3].name = "mex3";
	d[MEX3].buildTime = 16;
	d[MEX3].metal = 100;
	d[MEX3].energy = 200;
	d[PLANT].name = "plant";
	d[PLANT].upgradeTo = "mex2";
	d[PLANT].plant = true;
	d[LOST].name = "lost";
	d[LOST].upgradeTo = "nothing";
	d[TUNE].name = "tune";
	d[TUNE].enhanceWork = 4.0f;
	d[TUNE].enhanceUpkeep = 3.0f;
	d[BUILDER].name = "builder";
	d[BUILDER].buildDistance = 20;
	d[PLAIN].name = "plain";
	d[PLAIN].enhanceWork = 0.0f;
	d[HIVE1].name = "hive1";
	d[HIVE1].upgradeTo = "hive2";
	d[HIVE1].immediateUpgrade = true;
	d[HIVE2].name = "hive2";
	d[HIVE2].upgradeTo = "hive3";
	d[HIVE2].immediateUpgrade = true;
	d[HIVE2].buildTime = 10;
	d[HIVE2].metal = 50;
	d[HIVE2].energy = 100;
	d[HIVE3].name = "hive3";
	d[HIVE3].buildTime = 12;
	d[HIVE3].metal = 70;
	d[HIVE3].energy = 140;
	d[SONAR1].name = "sonar1";
	d[SONAR1].upgradeTo = "sonar2";
	d[SONAR2].name = "sonar2";
	d[SONAR2].upgradeTo = "sonarship";
	d[SONAR2].buildTime = 819;
	d[SONAR2].metal = 315;
	d[SONAR2].energy = 7560;
	d[SONARSHIP].name = "sonarship";
	d[SONARSHIP].buildTime = 1260;
	d[SONARSHIP].metal = 1050;
	d[SONARSHIP].energy = 12600;
	return d;
}

std::string Num(float v) {
	char text[32];
	std::snprintf(text, sizeof(text), "%g", static_cast<double>(v));   // KT1 lint: allow double printf's argument
	return text;
}

struct Unit {
	Unit(int def = MEX1, int team = 0, float built = 1, Point at = {}, float radius = 5, bool dead = false,
		int guards = NONE, int orderAt = 0):
		def(def), team(team), built(built), at(at), radius(radius), dead(dead), guards(guards), orderAt(orderAt) {}
	int def;
	int team;
	float built;
	Point at;
	float radius;
	bool dead;
	int guards;              // the unit its first order guards
	int orderAt;             // how far down that order stands
};

class Fake : public World {
public:
	std::map<UnitId, Unit> units;
	std::vector<std::string> did;
	int frame = 7;
	float stored[2] = {10, 20};
	float storage[2] = {100, 100};
	int looked = 0;
	float radius = 0;
	float massFactor = 1, energyFactor = 1;   // DS-000160
	void Discount(UnitId, float& m, float& e) override { m *= massFactor; e *= energyFactor; }

	bool Alive(UnitId u) override { return units.count(u) != 0 && !units[u].dead; }
	int Def(UnitId u) override { return units.count(u) != 0 ? units[u].def : NONE; }
	int Team(UnitId u) override { return units.count(u) != 0 ? units[u].team : NONE; }
	std::set<UnitId> producing;   // DS-000018
	bool Producing(UnitId u) override { return producing.count(u) != 0; }
	bool Built(UnitId u, float& progress) override {
		if (units.count(u) == 0) return false;
		progress = units[u].built;
		return true;
	}
	bool Position(UnitId u, Point& out) override {
		if (units.count(u) == 0) return false;
		out = units[u].at;
		return true;
	}
	float Radius(UnitId u) override { return units.count(u) != 0 ? units[u].radius : 0; }
	float Side(UnitId u) override { return units.count(u) != 0 ? units[u].radius : 0; }   // the radius stands for a side here
	void Near(const Point&, float r, std::vector<UnitId>& out) override {
		radius = r;
		for (const auto& [id, u] : units) out.push_back(id);
	}
	// armies 0 and 2 are allied
	bool Allied(int team, int other) override { return team % 2 == other % 2; }
	bool Guards(UnitId b, UnitId target, int look) override {
		looked = look;
		return units[b].guards == target && units[b].orderAt < look;
	}
	int Frame() override { return frame; }
	void State(UnitId u, Param p, float v) override {
		did.push_back("state " + std::to_string(u) + " " + std::to_string(static_cast<int>(p)) + " " + Num(v));
	}
	void Suspend(UnitId u, bool on) override { did.push_back("suspend " + std::to_string(u) + (on ? " 1" : " 0")); }
	void Clear(UnitId u) override { did.push_back("clear " + std::to_string(u)); }
	std::vector<std::pair<UnitId, int>> offers;
	void Offer(UnitId u, int target) override { offers.emplace_back(u, target); }
	void AddUpkeep(UnitId u, float e) override { did.push_back("upkeep " + std::to_string(u) + " " + Num(e)); }
	void Started(UnitId u, const Task& t) override {
		did.push_back("started " + std::to_string(u) + " " + std::to_string(t.target) + " " + Num(t.work) + " " + Num(t.m) +
			" " + Num(t.e));
	}
	void Chained(UnitId u, float step) override { did.push_back("chained " + std::to_string(u) + " " + Num(step)); }
	bool Store(int team, int res, float& s, float& cap) override {
		if (team < 0) return false;
		s = stored[res];
		cap = storage[res];
		return true;
	}
	void SetStore(int team, int res, float v) override {
		stored[res] = v;
		did.push_back("store " + std::to_string(team) + " " + std::to_string(res) + " " + Num(v));
	}
	void Button(UnitId u, int cmd, const std::string& name, const std::string& action, const std::string& tip) override {
		did.push_back("button " + std::to_string(u) + " " + std::to_string(cmd) + " " + name + " " + action + " " + tip);
	}
	bool Take(const std::vector<std::string>& want) {
		const bool same = did == want;
		did.clear();
		return same;
	}
};

Settings Values(float stepsPerSecond = 10) {
	Settings s;
	s.upgradeCommand = UP;
	s.enhanceCommand = ENH;
	s.waitCommand = WAIT;
	s.stopCommand = STOP;
	s.guardCommand = GUARD;
	s.assistRadius = 300;
	s.assistLook = 2;
	s.stepsPerSecond = stepsPerSecond;
	s.upgradeName = "U";
	s.upgradeAction = "ua";
	s.upgradeTip = "to ";
	s.enhanceName = "E";
	s.enhanceAction = "ea";
	s.enhanceTip = "tune";
	return s;
}

const std::vector<std::string> NOTHING;

} // namespace

KT1_CASE("ECOR-UP-HEALTH", "the upgraded structure carries the old one's damage by the original's formula") {
	KT1_CHECK(std::fabs(CarriedHealth(1000.0f, 1000.0f, 2000.0f) - 2000.0f) < 1e-3f);   // undamaged: full
	KT1_CHECK(std::fabs(CarriedHealth(500.0f, 1000.0f, 2000.0f) - 1500.0f) < 1e-3f);   // 500 damage stays 500 damage
	KT1_CHECK(std::fabs(CarriedHealth(1.0f, 1000.0f, 1000.0f) - 1.0f) < 1e-3f);        // nearly dead stays alive
	KT1_CHECK(std::fabs(CarriedHealth(900.0f, 1000.0f, 500.0f) - 400.0f) < 1e-3f);     // a smaller new maximum
	KT1_CHECK(std::fabs(CarriedHealth(1200.0f, 1000.0f, 2000.0f) - 2000.0f) < 1e-3f);  // capped at the new maximum
	KT1_CHECK(CarriedHealth(0.0f, 1000.0f, 1000.0f) >= 1.0f);
}

KT1_CASE("ECOR-UP-DEFS", "the buttons of a def: an upgrade by name, reject a non-factory plant target or unknown name, an enhancement") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	up.Created(1, MEX1, w);
	KT1_CHECK(w.Take({"button 1 100 U ua to mex2"}));
	up.Created(2, TUNE, w);
	KT1_CHECK(w.Take({"button 2 101 E ea tune"}));
	up.Created(3, PLAIN, w);                                    // a work of nothing is still an enhancement
	KT1_CHECK(w.Take({"button 3 101 E ea tune"}));
	up.Created(4, PLANT, w);
	up.Created(5, LOST, w);
	up.Created(6, MEX3, w);
	up.Created(7, -1, w);
	up.Created(8, DEFS, w);
	KT1_CHECK(w.Take(NOTHING));
}

KT1_CASE("ECOR-UP-GUARDS", "02-101 retarget guards in place without changing unrelated orders") {
	struct Order {
		int id, count, target, tag;
		int GetID() const { return id; }
		int GetNumParams() const { return count; }
		float GetParam(int) const { return static_cast<float>(target); }
		bool SetParam(int, float value) { target = static_cast<int>(value); return true; }
	};
	std::vector<Order> q{{1, 1, 7, 100}, {2, 1, 7, 101}, {1, 1, 9, 102}, {1, 3, 7, 103}, {1, 1, 7, 104}};
	std::vector<int> attached;
	RetargetGuards(q, 1, 7, 11, [&](const Order& c) { attached.push_back(c.tag); });
	KT1_CHECK(attached == std::vector<int>({100, 104}));
	KT1_CHECK(q[0].target == 11 && q[4].target == 11);
	KT1_CHECK(q[1].target == 7 && q[2].target == 9 && q[3].target == 7);
}

KT1_CASE("ECOR-UP-SUPPORT", "choose the support price only for the configured factory alternative") {
	auto inputs = Inputs();
	inputs[MEX2].plant = inputs[MEX3].plant = true;
	inputs[PLANT].supportTo = "mex3";
	for (const int requested : {MEX2, MEX3}) {
		Upgrades up;
		Fake w;
		up.Reset(Values(), inputs);
		w.units[1] = {PLANT, 0, 1.0f};
		up.Command(1, PLANT, UP, false, false, static_cast<float>(requested), w);
		const Task* job = up.Find(1);
		KT1_CHECK(job && job->target == requested && !job->chainTo);
		KT1_CHECK(job && job->m == inputs[requested].metal && job->work == inputs[requested].buildTime);
	}
}

KT1_CASE("ECOR-UP-START", "an order starts the target's cost; a structure being built and an idle extractor refuse") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1, 0, 0.5f};
	Answer a = up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(!a.allowed && a.refusal == Refusal::Unfinished && !a.refund && up.Count() == 0 && w.did.empty());
	KT1_CHECK(std::string(Reason(a.refusal)) == "upgrade_unfinished");
	a = up.Command(1, MEX1, WAIT, false, false, std::nullopt, w);
	KT1_CHECK(!a.allowed && a.refusal == Refusal::PauseIdle && std::string(Reason(a.refusal)) == "pause_idle");
	KT1_CHECK(up.Command(1, MEX1, WAIT, false, true, std::nullopt, w).allowed);       // the engine's own WAIT
	w.units[1].built = 1;
	a = up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(!a.allowed && a.refusal == Refusal::None && up.Count() == 1);
	KT1_CHECK(w.Take({"started 1 1 8 40 80", "state 1 0 2", "suspend 1 0", "state 1 1 0"}));
	const Task* t = up.Find(1);
	KT1_CHECK(t != nullptr && t->kind == Kind::Upgrade && t->start == 7 && t->progress == 0 && !t->chainTo);
	KT1_CHECK(std::string(KindName(t->kind)) == "upgrade");
	KT1_CHECK(up.Command(1, MEX1, UP, false, false, static_cast<float>(MEX3), w).allowed == false);
	KT1_CHECK(!up.Find(1)->chainTo && w.did.empty());              // running: the order changes nothing
	KT1_CHECK(up.Command(1, MEX1, WAIT, false, false, std::nullopt, w).allowed);     // a running upgrade may be paused
	KT1_CHECK(up.Command(1, MEX1, 77, false, false, std::nullopt, w).allowed);
	KT1_CHECK(up.Command(1, PLANT, UP, false, false, std::nullopt, w).allowed);      // no target: not this order
	KT1_CHECK(up.Command(1, MEX1, ENH, false, false, std::nullopt, w).allowed);      // no enhancement
}

KT1_CASE("ECOR-UP-QUEUE-UNBUILT", "a flagged def queues its upgrade while built; the cost waits for the finish (11-125)") {
	Upgrades up;
	Fake w;
	std::vector<DefInput> in = Inputs();
	in[MEX1].queueUnbuilt = true;
	up.Reset(Values(), in);
	w.units[1] = {MEX1, 0, 0.5f};
	const Answer a = up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(a.refusal != Refusal::Unfinished && up.Count() == 1);
	Cost c;
	KT1_CHECK(!up.CostOf(1, 2, std::nullopt, w, c));
	w.units[1].built = 1;
	KT1_CHECK(up.CostOf(1, 2, std::nullopt, w, c));
}

KT1_CASE("ECOR-UP-DS18-QUEUED-BEHIND-PRODUCT", "DS-000018: a factory upgrade waits behind the product in progress, as FAF queues it (clear false)") {
	KT1_CHECK(UpgradeRuns(false) && !UpgradeRuns(true));
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1, 0, 1};
	w.producing.insert(1);
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(up.Count() == 1);
	Cost c;
	KT1_CHECK(!up.CostOf(1, 2, std::nullopt, w, c));    // the product finishes first: no cost, no progress
	w.producing.clear();
	KT1_CHECK(up.CostOf(1, 2, std::nullopt, w, c));     // then the upgrade runs
}

KT1_CASE("ECOR-UP-CHAIN-WANT", "a later step of the chain is kept; the target itself is not") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	w.units[2] = {MEX1};
	up.Command(1, MEX1, UP, false, false, static_cast<float>(MEX2), w);
	KT1_CHECK(up.Find(1) != nullptr && !up.Find(1)->chainTo);
	w.did.clear();
	up.Command(2, MEX1, UP, false, false, 99.0f, w);                // any other number is kept, as the Lua
	KT1_CHECK(up.Find(2)->chainTo && *up.Find(2)->chainTo == 99.0f);
	KT1_CHECK(!w.did.empty() && w.did.back() == "chained 2 99");
}

KT1_CASE("ECOR-UP-OFFER", "owner 2027-01-01: the target's products are offered from the order on, taken back at a cancel, and left alone at a completion") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	using Offers = std::vector<std::pair<UnitId, int>>;
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(w.offers == Offers({{1, MEX2}}));
	up.Command(1, MEX1, UP, true, false, std::nullopt, w);
	KT1_CHECK(w.offers == Offers({{1, MEX2}, {1, NONE}}));
	w.offers.clear();
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(up.Grant(1, up.Find(1)->serial, 1.0f, 1.0f, w).done);   // the new factory takes the queue over, so nothing is dropped
	KT1_CHECK(w.offers == Offers({{1, MEX2}}));
	w.units[2] = {TUNE};
	up.Command(2, TUNE, ENH, false, false, std::nullopt, w);
	KT1_CHECK(w.offers.size() == 1);                                  // an enhancement builds nothing new
}

KT1_CASE("ECOR-UP-CANCEL", "a right click or STOP returns the paid share, clipped to the storage") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1, 3};
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	w.did.clear();
	Answer a = up.Command(1, MEX1, UP, true, false, std::nullopt, w);
	KT1_CHECK(!a.allowed && !a.refund && up.Count() == 0);          // nothing paid yet
	KT1_CHECK(w.Take({"state 1 0 0", "suspend 1 0", "state 1 1 0", "state 1 2 0"}));
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	const uint32_t serial = up.Find(1)->serial;
	up.Grant(1, serial, 0.5f, 1.0f, w);
	w.storage[1] = 50;
	w.did.clear();
	a = up.Command(1, MEX1, STOP, false, false, std::nullopt, w);
	KT1_CHECK(a.allowed && !a.refund);   // PARITY: a cancelled upgrade pays nothing back
	KT1_CHECK(w.Take({"state 1 0 0", "suspend 1 0", "state 1 1 0", "state 1 2 0"}));
	KT1_CHECK(up.Command(1, MEX1, STOP, false, false, std::nullopt, w).allowed && w.did.empty());
	KT1_CHECK(!up.Command(1, MEX1, UP, true, false, std::nullopt, w).allowed && w.did.empty());   // nothing to remove
	// an enhancement costs nothing: no store is written
	w.units[2] = {TUNE};
	up.Command(2, TUNE, ENH, false, false, std::nullopt, w);
	up.Grant(2, up.Find(2)->serial, 0.5f, 1.0f, w);
	w.did.clear();
	a = up.Command(2, TUNE, STOP, false, false, std::nullopt, w);
	KT1_CHECK(!a.refund);
	KT1_CHECK(w.Take({"state 2 0 0", "suspend 2 0", "state 2 1 0", "state 2 2 0"}));
}

KT1_CASE("ECOR-UP-LOSE", "a gone unit and an army change lose the task with no refund") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	for (UnitId u = 1; u <= 3; ++u) {
		w.units[u] = {MEX1};
		up.Command(u, MEX1, UP, false, false, std::nullopt, w);
		up.Grant(u, up.Find(u)->serial, 0.5f, 1.0f, w);
	}
	w.did.clear();
	KT1_CHECK(up.Taken(1, w) && !up.Taken(1, w) && up.Count() == 2);
	KT1_CHECK(w.Take({"state 1 0 0", "suspend 1 0", "state 1 1 0", "state 1 2 0"}));
	const auto previous = up.Find(3)->serial;
	KT1_CHECK(up.Carried(3, true, w) && !up.Grant(3, previous, 0.25f, 1.0f, w).live);
	const Answer cleanup = up.Command(3, MEX1, STOP, false, true, std::nullopt, w);
	KT1_CHECK(cleanup.allowed && !cleanup.refund && up.Find(3) != nullptr && up.Find(3)->progress == 0.5f);
	Cost finish;
	KT1_CHECK(up.CostOf(3, 1, std::nullopt, w, finish) && finish.serial != previous);
	KT1_CHECK(up.Grant(3, finish.serial, 1.0f, 1.0f, w).done && up.Count() == 1);   // 15-037: the new owner finishes it
	w.did.clear();
	up.Command(3, MEX1, UP, false, false, std::nullopt, w);
	w.did.clear();
	up.Destroyed(2);
	KT1_CHECK(up.Count() == 1 && up.Visit(3, w) != nullptr && up.Visit(2, w) == nullptr);
	w.units[3].dead = true;
	KT1_CHECK(up.Visit(3, w) == nullptr && up.Count() == 0 && w.did.empty());
}

// PARITY:FAF lua/SimUtils.lua:257, 346-353 and 201-231
KT1_CASE("ECOR-UP-GIFT-KEEP", "a 40 % upgrade given away stays 40 %, unrefunded, and asks for the pause") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	up.Grant(1, up.Find(1)->serial, 0.4f, 1.0f, w);
	w.did.clear();
	KT1_CHECK(up.Carried(1, true, w));                                   // kept: the caller pauses the unit
	KT1_CHECK(up.Find(1) != nullptr && up.Find(1)->progress == 0.4f);
	KT1_CHECK(w.Take({"state 1 2 0.4"}));                                // no store written: nothing refunded
	KT1_CHECK(KeepsOnGift(true, 0.4f, true) && !KeepsOnGift(true, GIFT_KEEP_ABOVE, true));
}

KT1_CASE("ECOR-UP-GIFT-DROP", "a given upgrade at <= 5 %, under share until death, or an enhancement is lost unrefunded") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	for (UnitId u = 1; u <= 2; ++u) {
		w.units[u] = {MEX1};
		up.Command(u, MEX1, UP, false, false, std::nullopt, w);
	}
	up.Grant(1, up.Find(1)->serial, 0.05f, 1.0f, w);                     // exactly 5 %: not above it
	up.Grant(2, up.Find(2)->serial, 0.6f, 1.0f, w);
	w.units[3] = {TUNE};
	up.Command(3, TUNE, ENH, false, false, std::nullopt, w);
	up.Grant(3, up.Find(3)->serial, 0.6f, 1.0f, w);
	w.did.clear();
	KT1_CHECK(!up.Carried(1, true, w) && up.Find(1) == nullptr);
	KT1_CHECK(!up.Carried(2, false, w) && up.Find(2) == nullptr);       // until death: upgrades are not shared
	KT1_CHECK(!up.Carried(3, true, w) && up.Find(3) == nullptr);        // only upgrades carry their progress
	KT1_CHECK(up.Count() == 0 && std::none_of(w.did.begin(), w.did.end(), [](const std::string& s) { return s.rfind("store", 0) == 0; }));
}

KT1_CASE("ECOR-UP-ASSIST", "allied builders guarding the unit within reach, with what was seen of every guard") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1, 0, 1, {0, 0}, 5};
	w.units[2] = {BUILDER, 2, 1, {25, 0}, 5, false, 1, 0};     // allied, gap 25 - 5 - 5 = 15 within 20 (PARITY:faf-re CUnitRepairTask)
	w.units[3] = {BUILDER, 0, 1, {30, 40}, 5, false, 1, 1};    // guards from 50: gap 40, beyond reach
	w.units[4] = {BUILDER, 1, 1, {1, 0}, 5, false, 1, 0};      // an enemy
	w.units[5] = {BUILDER, 0, 1, {1, 0}, 5, false, 1, 2};      // the guard order too far down
	w.units[6] = {BUILDER, 0, 1, {1, 0}, 5, false, 9, 0};      // guards another
	w.units[1].guards = 1;                                     // the unit itself never counts
	std::vector<UnitId> builders{99};
	up.Assist(1, w, builders);                                 // no task: the list alone
	KT1_CHECK((builders == std::vector<UnitId>{2}) && w.radius == 300 && w.looked == 2);
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(up.Find(1)->guardSteps == 0);
	up.Assist(1, w, builders);
	up.Assist(1, w, builders);
	const Task* t = up.Find(1);
	KT1_CHECK(t->guardSteps == 4 && t->assistSteps == 2 && t->maxAssistDist == 20);   // gap 40 - build distance 20
	w.units[3].guards = NONE;
	Task before = *t;
	up.Assist(1, w, builders);
	KT1_CHECK(t->guardSteps == 5 && t->assistSteps == 3 && t->maxAssistDist == before.maxAssistDist);
}

KT1_CASE("ECOR-UP-HELPS", "exactly the builders a running upgrade counts have no rate left for a repair") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1, 0, 1, {0, 0}, 5};
	w.units[2] = {BUILDER, 2, 1, {25, 0}, 5, false, 1, 0};
	w.units[3] = {BUILDER, 0, 1, {30, 40}, 5, false, 1, 1};    // beyond reach
	w.units[4] = {BUILDER, 1, 1, {1, 0}, 5, false, 1, 0};      // an enemy
	w.units[6] = {BUILDER, 0, 1, {1, 0}, 5, false, 9, 0};      // guards another
	KT1_CHECK(!up.Helps(2, 1, w));                             // no upgrade yet
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	std::vector<UnitId> builders;
	up.Assist(1, w, builders);
	for (const UnitId b : {2, 3, 4, 6})
		KT1_CHECK(up.Helps(b, 1, w) == (std::find(builders.begin(), builders.end(), b) != builders.end()));
	KT1_CHECK(up.Helps(2, 1, w));
	w.producing.insert(1);                                     // it waits for the product on its pad
	KT1_CHECK(!up.Helps(2, 1, w));
}

KT1_CASE("ECOR-UP-ASSIST-INACTIVE", "dead, unfinished and upgrading helpers cannot contribute their own rate") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	w.units[2] = {BUILDER, 0, 1, {}, 5, true, 1};
	w.units[3] = {BUILDER, 0, 0.5f, {}, 5, false, 1};
	w.units[4] = {HIVE1, 0, 1, {}, 5, false, 1};
	up.Command(4, HIVE1, UP, false, false, std::nullopt, w);
	std::vector<UnitId> guards;
	up.Assist(1, w, guards);
	KT1_CHECK(guards.empty());
	w.units[3].built = 1;
	up.Assist(1, w, guards);
	KT1_CHECK(guards == std::vector<UnitId>{3});
}

KT1_CASE("ECOR-UP-CAPACITY", "a fully paid upgrade waits for replacement capacity and completes once without further spending") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	const auto serial = up.Find(1)->serial;
	const auto held = up.Grant(1, serial, 1, 1, w, false);
	KT1_CHECK(held.live && !held.done && up.Find(1) && up.Find(1)->progress == 1);
	KT1_CHECK(!up.Grant(1, serial, 0, 1, w, false).done);
	KT1_CHECK(up.Grant(1, serial, 0, 1, w, true).done);
	KT1_CHECK(!up.Grant(1, serial, 0, 1, w, true).live);
}

KT1_CASE("ECOR-UP-REMAINDER", "only unrequested work is charged on an assisted upgrade's last steps and after a shortage") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	const uint32_t serial = up.Find(1)->serial;
	up.Grant(1, serial, 0.75f, 1, w);
	Cost c;
	KT1_CHECK(up.CostOf(1, 40, std::nullopt, w, c, 0.125f));
	KT1_CHECK(c.part == 0.125f && c.m == 5 && c.e == 10);
	KT1_CHECK(!up.CostOf(1, 40, std::nullopt, w, c, 0.25f));
	up.Grant(1, serial, 0.25f, 0.5f, w);
	KT1_CHECK(up.CostOf(1, 40, std::nullopt, w, c));
	KT1_CHECK(c.part == 0.125f && c.m == 5 && c.e == 10);
	KT1_CHECK(up.Grant(1, serial, c.part, 1, w).done);
}

KT1_CASE("ECOR-UP-COST", "a step's request: the rate's share of the work, or an army's own time (God Mode, a test), at the whole cost") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1, 4};
	Cost c;
	KT1_CHECK(!up.CostOf(1, 2, std::nullopt, w, c));
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(up.CostOf(1, 2, std::nullopt, w, c));
	const float part = 2.0f / 8.0f / 10.0f;
	KT1_CHECK(c.team == 4 && c.part == part && c.m == 40 * part && c.e == 80 * part && c.serial == up.Find(1)->serial);
	KT1_CHECK(up.CostOf(1, 2, 5.0f, w, c));
	KT1_CHECK(c.part == 1.0f / 50.0f && c.m == 40 * c.part);
}

KT1_RATE_CASE("ECOR-UP-RATE", "an upgrade takes its work over its rate in seconds at every step rate") {
	const int sps = testCase.StepsPerSecond();
	Upgrades up;
	Fake w;
	up.Reset(Values(static_cast<float>(sps)), Inputs());
	w.units[1] = {MEX1};
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	int steps = 0;
	Granted g;
	while (up.Find(1) != nullptr && steps < 1000) {
		Cost c;
		up.CostOf(1, 2, std::nullopt, w, c);
		g = up.Grant(1, c.serial, c.part, 1.0f, w);
		++steps;
	}
	KT1_CHECK(g.done && g.task.progress == 1);
	KT1_CHECK(std::abs(steps - 4 * sps) <= 1);                  // 8 of work at 2 a second
}

KT1_CASE("ECOR-UP-GRANT", "a grant adds its share; a grant for a task gone does nothing; no work is done at once") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	const uint32_t first = up.Find(1)->serial;
	w.did.clear();
	Granted g = up.Grant(1, first, 0.5f, 0.5f, w);
	KT1_CHECK(g.live && !g.done && g.task.progress == 0.25f && g.task.share && *g.task.share == 0.5f);
	KT1_CHECK(w.Take({"state 1 2 0.25"}));
	up.Command(1, MEX1, STOP, false, false, std::nullopt, w);
	KT1_CHECK(!up.Grant(1, first, 0.5f, 1, w).live);
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	w.did.clear();
	KT1_CHECK(!up.Grant(1, first, 0.5f, 1, w).live && w.did.empty() && up.Find(1)->serial != first);
	g = up.Grant(1, up.Find(1)->serial, 3.0f, 1, w);
	KT1_CHECK(g.live && g.done && g.task.progress == 1 && up.Count() == 0);
	KT1_CHECK(w.Take({"state 1 2 1", "state 1 0 0", "suspend 1 0", "state 1 1 0", "state 1 2 0"}));
	// the Lua's math.min(1, x) of no number is 1
	w.units[2] = {PLAIN};
	up.Command(2, PLAIN, ENH, false, false, std::nullopt, w);
	Cost c;
	up.CostOf(2, 0, std::nullopt, w, c);
	KT1_CHECK(c.part != c.part);
	g = up.Grant(2, c.serial, c.part, 1, w);
	KT1_CHECK(g.done && g.task.progress == 1);
	// just under one is not done
	w.units[3] = {MEX1};
	up.Command(3, MEX1, UP, false, false, std::nullopt, w);
	g = up.Grant(3, up.Find(3)->serial, std::nextafter(1.0f, 0.0f), 1, w);
	KT1_CHECK(g.live && !g.done);
}

KT1_CASE("ECOR-UP-AFTER", "the chain goes on until the named step or the end; an enhancement adds its upkeep") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	w.units[2] = {MEX2};
	w.units[3] = {MEX3};
	w.units[4] = {TUNE};
	KT1_CHECK(!up.After(1, 2, Kind::Upgrade, std::nullopt, w) && up.Count() == 0 && w.did.empty());
	up.After(1, 2, Kind::Upgrade, static_cast<float>(MEX2), w);             // the step named is reached
	up.After(2, 3, Kind::Upgrade, 99.0f, w);                                // the end of the chain
	up.After(1, NONE, Kind::Upgrade, 99.0f, w);                             // nothing was made
	KT1_CHECK(up.Count() == 0 && w.did.empty());
	up.After(1, 2, Kind::Upgrade, 99.0f, w);
	KT1_CHECK(up.Find(2) != nullptr && *up.Find(2)->chainTo == 99.0f);
	KT1_CHECK(w.Take({"started 2 2 16 100 200", "state 2 0 2", "suspend 2 0", "state 2 1 0", "chained 2 99"}));
	const std::optional<float> added = up.After(4, NONE, Kind::Enhance, std::nullopt, w);
	KT1_CHECK(added && *added == 3 && w.Take({"upkeep 4 3"}));
	KT1_CHECK(!up.After(4, NONE, Kind::Upgrade, std::nullopt, w) && !up.After(1, NONE, Kind::Enhance, std::nullopt, w));
	KT1_CHECK(w.did.empty());
	up.Reset(Values(), Inputs());
	KT1_CHECK(up.Count() == 0);
}

KT1_CASE("ECOR-UP-ONLY", "upgrade-only: an upgrade target no builder lists; a listed target is not, including factory tiers") {
	Upgrades up;
	{
		std::vector<DefInput> in = Inputs();
		in[MEX2].listed = true;                                     // a builder fresh-builds mex2
		up.Reset(Values(), in);
		KT1_CHECK(!up.UpgradeOnly(MEX2));
		KT1_CHECK(up.UpgradeOnly(MEX3));                            // mex2's target is still unlisted
	}
	{
		std::vector<DefInput> in = Inputs();
		in[MEX3].listed = true;
		up.Reset(Values(), in);
		KT1_CHECK(up.UpgradeOnly(MEX2) && !up.UpgradeOnly(MEX3) && !up.UpgradeOnly(MEX1) && !up.UpgradeOnly(PLANT));
		KT1_CHECK((up.UpgradeOnlyDefs() == std::vector<int>{MEX2, HIVE2, HIVE3, SONAR2, SONARSHIP}));  // mex2 and the hive and sonar chains' unlisted steps
	}
	{
		std::vector<DefInput> in(4);                                // nothing listed
		in[0].name = "plantSrc";
		in[0].upgradeTo = "plantTgt";
		in[0].plant = true;
		in[1].plant = true;
		in[1].name = "plantTgt";
		in[2].name = "lostSrc";
		in[2].upgradeTo = "missing";                                // no such def
		in[3].name = "plain";
		up.Reset(Values(), in);
		KT1_CHECK(up.UpgradeOnlyDefs().size() == 1 && up.UpgradeOnly(1));
		Fake w;
		up.Created(4, 0, w);
		KT1_CHECK(w.Take({"button 4 100 U ua to plantTgt"}));
	}
	{
		std::vector<DefInput> in = Inputs();
		for (DefInput& d : in) d.listed = true;                     // every target listed
		up.Reset(Values(), in);
		KT1_CHECK(up.UpgradeOnlyDefs().empty());
		KT1_CHECK(!up.UpgradeOnly(-1) && !up.UpgradeOnly(DEFS));
	}
}

KT1_CASE("ECOR-UP-HIVE-CLEAR", "a plain order on a flagged def clears the queue first; Shift, and an unflagged def, do not (10-082)") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {HIVE1};
	Answer a = up.Command(1, HIVE1, UP, false, false, static_cast<float>(HIVE2), w);
	KT1_CHECK(!a.allowed && a.refusal == Refusal::None && up.Find(1) != nullptr && up.Find(1)->target == HIVE2);
	KT1_CHECK(w.Take({"clear 1", "started 1 9 10 50 100", "state 1 0 2", "suspend 1 0", "state 1 1 0"}));
	w.units[2] = {HIVE1};
	a = up.Command(2, HIVE1, UP, false, false, static_cast<float>(HIVE2), w, true);
	KT1_CHECK(!a.allowed && up.Find(2) != nullptr && up.Find(2)->target == HIVE2);
	KT1_CHECK(w.Take({"started 2 9 10 50 100", "state 2 0 2", "suspend 2 0", "state 2 1 0"}));
	w.units[3] = {MEX1};
	a = up.Command(3, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(!a.allowed && up.Find(3) != nullptr && up.Find(3)->target == MEX2);
	KT1_CHECK(w.Take({"started 3 1 8 40 80", "state 3 0 2", "suspend 3 0", "state 3 1 0"}));
}

KT1_CASE("ECOR-UP-HIVE-DEFER", "a shifted hive upgrade waits behind existing work and chains only at its turn") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {HIVE1};
	const auto target = static_cast<float>(HIVE3);
	const auto queued = up.Command(1, HIVE1, UP, false, false, target, w, true, true);
	KT1_CHECK(queued.allowed && !up.Find(1) && w.did.empty());
	const auto start = up.Command(1, HIVE1, UP, false, false, target, w, true, false);
	KT1_CHECK(!start.allowed && up.Find(1) && up.Find(1)->target == HIVE2 && up.Find(1)->chainTo == target);
}

KT1_CASE("ECOR-UP-HIVE-CHAIN", "a plain order naming the last step clears, starts the next step and chains on to it (10-082)") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {HIVE1};
	Answer a = up.Command(1, HIVE1, UP, false, false, static_cast<float>(HIVE3), w);
	KT1_CHECK(!a.allowed);
	KT1_CHECK(w.Take({"clear 1", "started 1 9 10 50 100", "state 1 0 2", "suspend 1 0", "state 1 1 0", "chained 1 10"}));
	const Task* t = up.Find(1);
	KT1_CHECK(t != nullptr && t->target == HIVE2 && t->chainTo && *t->chainTo == static_cast<float>(HIVE3));
	const std::optional<float> chain = t->chainTo;
	w.units[5] = {HIVE2};
	up.After(1, 5, Kind::Upgrade, chain, w);
	KT1_CHECK(up.Find(5) != nullptr && up.Find(5)->target == HIVE3);
	KT1_CHECK(w.Take({"started 5 10 12 70 140", "state 5 0 2", "suspend 5 0", "state 5 1 0", "chained 5 10"}));
}

KT1_CASE("ECOR-UP-HIVE-RUNNING", "an order on a running flagged upgrade chains the later step only; an unfinished one is refused (10-082)") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {HIVE1};
	up.Command(1, HIVE1, UP, false, false, std::nullopt, w);
	const uint32_t serial = up.Find(1)->serial;
	w.did.clear();
	Answer a = up.Command(1, HIVE1, UP, false, false, static_cast<float>(HIVE3), w);
	KT1_CHECK(!a.allowed && up.Find(1)->serial == serial && up.Find(1)->target == HIVE2);
	KT1_CHECK(up.Find(1)->chainTo && *up.Find(1)->chainTo == static_cast<float>(HIVE3));
	KT1_CHECK(w.Take({"chained 1 10"}));
	a = up.Command(1, HIVE1, UP, false, false, static_cast<float>(HIVE2), w);
	KT1_CHECK(!a.allowed && up.Find(1)->serial == serial && up.Find(1)->chainTo
		&& *up.Find(1)->chainTo == static_cast<float>(HIVE3) && w.did.empty());
	w.units[2] = {HIVE1};
	up.Command(2, HIVE1, UP, false, false, std::nullopt, w, true);
	const uint32_t other = up.Find(2)->serial;
	w.did.clear();
	a = up.Command(2, HIVE1, UP, false, false, static_cast<float>(HIVE3), w, true);
	KT1_CHECK(!a.allowed && up.Find(2)->serial == other && up.Find(2)->chainTo
		&& *up.Find(2)->chainTo == static_cast<float>(HIVE3));
	KT1_CHECK(w.Take({"chained 2 10"}));
	w.units[3] = {HIVE1, 0, 0.5f};
	a = up.Command(3, HIVE1, UP, false, false, static_cast<float>(HIVE2), w);
	KT1_CHECK(!a.allowed && a.refusal == Refusal::Unfinished && up.Find(3) == nullptr && w.did.empty());
}

KT1_CASE("ECOR-UP-SONAR", "a finished T2 sonar starts the mobile ship upgrade at the ship's full cost; an unfinished one refuses") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	up.Created(1, SONAR2, w);
	KT1_CHECK(w.Take({"button 1 100 U ua to sonarship"}));
	w.units[1] = {SONAR2, 0, 0.5f};
	Answer a = up.Command(1, SONAR2, UP, false, false, std::nullopt, w);
	KT1_CHECK(!a.allowed && a.refusal == Refusal::Unfinished && up.Count() == 0 && w.did.empty());
	KT1_CHECK(std::string(Reason(a.refusal)) == "upgrade_unfinished");
	w.units[1].built = 1;
	a = up.Command(1, SONAR2, UP, false, false, std::nullopt, w);
	KT1_CHECK(!a.allowed && a.refusal == Refusal::None && up.Count() == 1);
	KT1_CHECK(w.Take({"started 1 " + std::to_string(SONARSHIP) + " 1260 1050 12600", "state 1 0 2", "suspend 1 0", "state 1 1 0"}));
	const Task* t = up.Find(1);
	KT1_CHECK(t != nullptr && t->kind == Kind::Upgrade && t->target == SONARSHIP && t->work == 1260 && t->m == 1050 &&
		t->e == 12600 && t->progress == 0 && !t->chainTo);
}

KT1_CASE("ECOR-UP-SONAR-CHAIN", "a T1 sonar ordered to the ship chains through the T2 sonar to the ship, and the ship ends the chain") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {SONAR1};
	w.units[2] = {SONAR2};
	w.units[3] = {SONARSHIP};
	up.Command(1, SONAR1, UP, false, false, static_cast<float>(SONARSHIP), w);
	KT1_CHECK(up.Find(1) != nullptr && up.Find(1)->target == SONAR2 && up.Find(1)->chainTo &&
		*up.Find(1)->chainTo == static_cast<float>(SONARSHIP));
	const Granted first = up.Grant(1, up.Find(1)->serial, 1.0f, 1.0f, w);
	KT1_CHECK(first.live && first.done && first.task.target == SONAR2 && first.task.chainTo &&
		*first.task.chainTo == static_cast<float>(SONARSHIP));
	w.did.clear();
	KT1_CHECK(!up.After(1, 2, Kind::Upgrade, first.task.chainTo, w));
	const Task* t = up.Find(2);
	KT1_CHECK(t != nullptr && t->target == SONARSHIP && t->work == 1260 && t->m == 1050 && t->e == 12600 &&
		t->chainTo && *t->chainTo == static_cast<float>(SONARSHIP));
	KT1_CHECK(w.Take({"started 2 " + std::to_string(SONARSHIP) + " 1260 1050 12600", "state 2 0 2", "suspend 2 0", "state 2 1 0",
		"chained 2 " + std::to_string(SONARSHIP)}));
	const Granted second = up.Grant(2, t->serial, 1.0f, 1.0f, w);
	KT1_CHECK(second.live && second.done && second.task.target == SONARSHIP);
	w.did.clear();
	KT1_CHECK(!up.After(2, 3, Kind::Upgrade, second.task.chainTo, w) && up.Count() == 0 && w.did.empty());
}

KT1_CASE("ECOR-UP-SONAR-COST", "the ship step's request is the rate's share of the ship's work; cancelling at half refunds nothing") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {SONAR2, 4};
	Cost c;
	KT1_CHECK(!up.CostOf(1, 126, std::nullopt, w, c));
	up.Command(1, SONAR2, UP, false, false, std::nullopt, w);
	KT1_CHECK(up.CostOf(1, 126, std::nullopt, w, c));
	const float part = 126.0f / 1260.0f / 10.0f;
	KT1_CHECK(c.team == 4 && c.part == part && c.m == 1050 * part && c.e == 12600 * part &&
		c.serial == up.Find(1)->serial);
	up.Grant(1, up.Find(1)->serial, 0.5f, 1.0f, w);
	w.storage[0] = 10000;
	w.storage[1] = 20000;
	w.did.clear();
	Answer a = up.Command(1, SONAR2, STOP, false, false, std::nullopt, w);
	KT1_CHECK(a.allowed && !a.refund);
	KT1_CHECK(w.Take({"state 1 0 0", "suspend 1 0", "state 1 1 0", "state 1 2 0"}));
	KT1_CHECK(up.Count() == 0);
}

KT1_CASE("ECOR-UP-HQ-GUARD", "BLD-MECH-3: a factory refuses Guard during its HQ upgrade, not before, after or on a support upgrade") {
	auto inputs = Inputs();
	inputs[MEX2].plant = inputs[MEX3].plant = true;
	inputs[PLANT].supportTo = "mex3";
	Upgrades up;
	Fake w;
	up.Reset(Values(), inputs);
	w.units[1] = {PLANT, 0, 1.0f};
	KT1_CHECK(up.Command(1, PLANT, GUARD, false, false, std::nullopt, w).allowed);           // not upgrading
	up.Command(1, PLANT, UP, false, false, std::nullopt, w);
	KT1_CHECK(up.Find(1) && up.Find(1)->target == MEX2);
	Answer a = up.Command(1, PLANT, GUARD, false, false, std::nullopt, w);
	KT1_CHECK(!a.allowed && a.refusal == Refusal::None && !a.refund && up.Find(1) != nullptr);   // refused; upgrade runs on
	up.Command(1, PLANT, STOP, false, false, std::nullopt, w);
	KT1_CHECK(up.Find(1) == nullptr && up.Command(1, PLANT, GUARD, false, false, std::nullopt, w).allowed);
	up.Command(1, PLANT, UP, false, false, static_cast<float>(MEX3), w);                    // the support upgrade
	KT1_CHECK(up.Find(1) && up.Find(1)->target == MEX3);
	KT1_CHECK(up.Command(1, PLANT, GUARD, false, false, std::nullopt, w).allowed);
	w.units[2] = {MEX1, 0, 1.0f};                                                            // not a factory
	up.Command(2, MEX1, UP, false, false, std::nullopt, w);
	KT1_CHECK(up.Find(2) && up.Command(2, MEX1, GUARD, false, false, std::nullopt, w).allowed);
}

KT1_CASE("UPG-DS19-ALLY-PAYS-OWN-SHARE", "DS-000019: an allied assistant's army pays its own rate's share of an upgrade, as FAF") {
	std::vector<TeamRate> out;
	RatesByTeam(0, 20, {{1, 5}}, out);                       // factory on army 0, allied engineer on army 1
	KT1_CHECK(out.size() == 2 && out[0].team == 0 && out[0].rate == 20 && out[1].team == 1 && out[1].rate == 5);
	RatesByTeam(0, 20, {{0, 5}}, out);                       // same army: one payer at 25
	KT1_CHECK(out.size() == 1 && out[0].rate == 25);
	RatesByTeam(0, 20, {}, out);                             // no assistant
	KT1_CHECK(out.size() == 1 && out[0].team == 0 && out[0].rate == 20);
	RatesByTeam(0, 20, {{1, 5}, {2, 5}, {1, 5}}, out);       // two allies, one with two engineers
	KT1_CHECK(out.size() == 3 && out[1].rate == 10 && out[2].team == 2 && out[2].rate == 5);
}

KT1_CASE("UPG-DS199-PAUSED-ASSISTANTS", "DS-000199: a paused upgrade goes on at its assistants' rate and only they pay") {
	std::vector<TeamRate> out;
	float own = 20;
	KT1_CHECK(PausedShare(false, false, 0, own) && own == 20);   // not paused: its own rate
	KT1_CHECK(PausedShare(true, true, 5, own) && own == 0);
	RatesByTeam(0, own, {{1, 5}}, out);
	KT1_CHECK(out.size() == 2 && out[0].rate == 0 && out[1].team == 1 && out[1].rate == 5);   // the owner pays nothing
	own = 20;
	KT1_CHECK(!PausedShare(true, true, 0, own));            // paused alone: it stops
	KT1_CHECK(!PausedShare(true, false, 5, own));                // paused before it began: nothing to assist
}

KT1_CASE("UPG-DS267-UNPAID-FIRST-STEP", "DS-000267 PARITY:faf-re CUnitUpgradeTask: a first step that got nothing still begins the upgrade, so assistants build on through a pause") {
	Upgrades up;
	Fake w;
	up.Reset(Values(), Inputs());
	w.units[1] = {MEX1};
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	float own = 10;
	KT1_CHECK(!up.Find(1)->Begun() && !PausedShare(true, up.Find(1)->Begun(), 5, own));   // paused before any step
	KT1_CHECK(up.Grant(1, up.Find(1)->serial, 0.01f, 0.0f, w).live);                      // an empty store
	KT1_CHECK(up.Find(1)->progress == 0 && up.Find(1)->Begun());
	own = 10;
	KT1_CHECK(PausedShare(true, up.Find(1)->Begun(), 5, own) && own == 0);
}

KT1_CASE("ECOR-UP-DIFFERENTIAL", "a target flagged differential costs its cost less the source's, not below 0; the work stays whole") {
	Upgrades up;
	Fake w;
	std::vector<DefInput> in = Inputs();
	in[MEX1].metal = 15;
	in[MEX1].energy = 100;                                           // above the target's energy: clamps to 0
	in[MEX2].differential = true;
	up.Reset(Values(), in);
	w.units[1] = {MEX1};
	up.Command(1, MEX1, UP, false, false, std::nullopt, w);
	const Task* t = up.Find(1);
	KT1_CHECK(t != nullptr && t->work == 8 && t->m == 25 && t->e == 0);
	w.units[2] = {MEX2};
	up.Command(2, MEX2, UP, false, false, std::nullopt, w);          // mex3 is not flagged: its whole cost
	KT1_CHECK(up.Find(2) != nullptr && up.Find(2)->m == 100 && up.Find(2)->e == 200);
}

KT1_CASE("UPG-DS160-ADJACENT-UPGRADE-COST", "DS-000160: an upgrade costs each builder its own neighbours' price") {
	std::vector<TeamRate> out;
	RatesByTeam(0, 20, {{1, 5}}, out, 0.9f, 0.875f);         // the helper stands beside nothing
	KT1_CHECK(out.size() == 2 && out[0].mass == 0.9f && out[0].energy == 0.875f && out[1].mass == 1 && out[1].energy == 1);
	RatesByTeam(0, 15, {{0, 5}}, out, 1, 0.5f);              // one army: (15 * 0.5 + 5) / 20
	KT1_CHECK(out.size() == 1 && out[0].rate == 20 && out[0].mass == 1 && std::fabs(out[0].energy - 0.625f) < 1e-6f);
	RatesByTeam(0, 0, {{0, 0}}, out, 1, 0.5f);               // no rate at all: no division
	KT1_CHECK(out.size() == 1 && out[0].rate == 0 && out[0].energy == 0.5f);
}

namespace {

namespace AD = KT1::Core::EconomyRules::Adjacency;
namespace EC = KT1::Core::Economy;
namespace SH = KT1::Core::Shields;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

// one army with a full store and no income, and a radar of 20 energy a second that upgrades itself: 780 of work at 13 a second,
// 180 mass and 3600 energy (the original's T1 to T2 radar), so 60 energy a second on top
struct RadarArmy : EC::World {
	static constexpr int RADAR = 3;
	EC::Amounts stored{5000, 50000};
	bool on = true;
	bool Active(EC::UnitId) const override { return on; }
	int32_t Team(EC::UnitId u) const override { return u == RADAR ? 0 : -1; }
	bool Free(int32_t) const override { return false; }
	EC::Amounts Stored(int32_t) const override { return stored; }
	EC::Amounts Storage(int32_t) const override { return {5000, 50000}; }
	bool Passes(int32_t) const override { return false; }
	bool Takes(int32_t, int32_t) const override { return false; }
};

EC::DefEconomy Upkeep20() {
	EC::DefEconomy d;
	d.upkeep = {0, 20};
	return d;
}

EC::DefEconomy Radar() {
	EC::DefEconomy d = Upkeep20();
	d.radar = 920;
	return d;
}

EC::DefEconomy Sonar() {
	EC::DefEconomy d = Upkeep20();
	d.sonar = 920;
	return d;
}

struct RadarUpgrade {
	struct Units : Fake {
		EC::EconomyStep* economy = nullptr;
		void Suspend(UnitId u, bool off) override { economy->Units().SetWorkSuspended(u, off); }   // as UpgradeWorld::Suspend
	};
	explicit RadarUpgrade(int stepsPerSecond, const EC::DefEconomy& def = Radar()) {
		EC::StepValues v;
		v.stepsPerSecond = static_cast<float>(stepsPerSecond);
		v.stepsPerSettle = stepsPerSecond / 10;
		v.settlesPerSecond = 10;
		economy.Init(10, 1, v);
		units.economy = &economy;
		std::vector<DefInput> d(2);
		d[0].name = "radar1";
		d[0].upgradeTo = "radar2";
		d[1].name = "radar2";
		d[1].buildTime = 780;
		d[1].metal = 180;
		d[1].energy = 3600;
		up.Reset(Values(10), d);                     // asks once a settle
		units.units[RadarArmy::RADAR] = {0};
		economy.Units().Finished(RadarArmy::RADAR, def);
	}
	float Progress() const { return up.Find(RadarArmy::RADAR) != nullptr ? up.Find(RadarArmy::RADAR)->progress : -1.0f; }
	bool Covers() const { return economy.FieldScale(RadarArmy::RADAR) == 1.0f; }
	// the game goes on from another's saved economy and upgrades
	bool LoadFrom(const RadarUpgrade& other) {
		Writer e, u;
		EC::SaveAccess::Save(other.economy, e);
		KT1::Core::EconomyRules::SaveAccess::Save(other.up, u);
		const std::string economyBytes = e.Bytes(), upgradeBytes = u.Bytes();
		Reader er(economyBytes), ur(upgradeBytes);
		army = other.army;
		now = other.now;
		return EC::SaveAccess::Load(economy, er) && er.Ok() && er.AtEnd() &&
			KT1::Core::EconomyRules::SaveAccess::Load(up, ur) && ur.Ok() && ur.AtEnd();
	}
	void Order(int command) { up.Command(RadarArmy::RADAR, 0, command, false, false, std::nullopt, units); }
	// runs for these seconds; the energy taken a second
	float Run(int seconds) {
		const float before = army.stored.e;
		for (int i = 0; i < seconds * 10; ++i) {
			Cost c;
			if (up.CostOf(RadarArmy::RADAR, 13, std::nullopt, units, c)) economy.Request({0, {c.m, c.e}, RadarArmy::RADAR, 0, c.serial});
			economy.Open(now, army);
			EC::Grant g;
			while (economy.Next(g)) { up.Grant(RadarArmy::RADAR, g.tag, c.part, g.share, units); economy.Done(true); }
			economy.Close(now, army);
			army.stored = economy.Store(0);
			now += economy.Values().stepsPerSettle;
			covers = covers && economy.FieldScale(RadarArmy::RADAR) == 1.0f && economy.Units().UpkeepOn(RadarArmy::RADAR);
			for (const EC::FieldWrite& f : economy.FieldWrites()) { covers = covers && f.range > 0; sonar = f.sonar; }
		}
		return (before - army.stored.e) / static_cast<float>(seconds);
	}
	RadarArmy army;
	EC::EconomyStep economy;
	Units units;
	Upgrades up;
	EC::Step now = 0;
	bool covers = true;                              // at every settle since it was last set
	bool sonar = false;                              // the last field written was a sonar's
};

} // namespace

KT1_RATE_CASE("UPG-RADAR-ON", "a radar keeps its whole coverage while it upgrades and after a cancel; its own switch still turns it off") {
	RadarUpgrade r(testCase.StepsPerSecond());
	r.Run(1);
	r.covers = true;
	r.Order(UP);
	r.Run(3);
	KT1_CHECK(r.up.Find(RadarArmy::RADAR) != nullptr && r.up.Find(RadarArmy::RADAR)->progress > 0);
	KT1_CHECK(r.covers);
	r.Order(STOP);
	r.Run(1);
	KT1_CHECK(r.up.Count() == 0 && r.covers);
	// the original leaves the radar's button in place meanwhile
	r.Order(UP);
	r.army.on = false;
	r.Run(1);
	KT1_CHECK(r.up.Count() == 1 && r.economy.FieldScale(RadarArmy::RADAR) == 0.0f);
}

KT1_RATE_CASE("UPG-RADAR-DRAW", "WINDOW-2026-11-12-B U4: a radar draws 20 energy a second, 80 while it upgrades") {
	RadarUpgrade r(testCase.StepsPerSecond());
	r.Run(1);
	KT1_CHECK(std::fabs(r.Run(2) - 20.0f) < 0.2f);
	r.Order(UP);
	r.Run(1);
	KT1_CHECK(std::fabs(r.Run(2) - 80.0f) < 0.5f);
}

KT1_RATE_CASE("UPG-SONAR-ON", "a sonar keeps its coverage and its one upkeep while it upgrades, by the rule a radar has") {
	RadarUpgrade r(testCase.StepsPerSecond(), Sonar());
	r.Run(1);
	KT1_CHECK(r.sonar && r.covers);
	r.Order(UP);
	r.Run(1);
	KT1_CHECK(std::fabs(r.Run(2) - 80.0f) < 0.5f);
	KT1_CHECK(r.covers && r.Progress() > 0);
	r.Order(STOP);
	r.Run(1);
	KT1_CHECK(r.covers && r.up.Count() == 0);
	KT1_CHECK(std::fabs(r.Run(2) - 20.0f) < 0.2f);
}

KT1_RATE_CASE("UPG-RADAR-WHOLE-COST", "a whole upgrade costs its price and one upkeep: none paid twice, none left out") {
	RadarUpgrade r(testCase.StepsPerSecond());
	r.Run(1);
	const EC::Amounts before = r.army.stored;
	r.Order(UP);
	r.Run(59);                                       // 780 of work at 13 a second: 60 s
	KT1_CHECK(r.up.Count() == 1);
	r.Run(2);
	KT1_CHECK(r.up.Count() == 0 && r.covers);
	KT1_CHECK(std::fabs((before.e - r.army.stored.e) - (3600.0f + 61 * 20.0f)) < 3.0f);
	KT1_CHECK(std::fabs((before.m - r.army.stored.m) - 180.0f) < 0.5f);
}

KT1_RATE_CASE("UPG-RADAR-SWITCHED-OFF", "a radar off before its upgrade stays off and pays no upkeep; switching it does not stop the upgrade") {
	RadarUpgrade r(testCase.StepsPerSecond()), untouched(testCase.StepsPerSecond());
	r.army.on = false;
	r.Run(1);
	untouched.Run(1);
	KT1_CHECK(!r.Covers());
	r.Order(UP);
	untouched.Order(UP);
	r.Run(1);
	untouched.Run(1);
	KT1_CHECK(!r.Covers() && !r.economy.Units().UpkeepOn(RadarArmy::RADAR));
	KT1_CHECK(std::fabs(r.Run(2) - 60.0f) < 0.5f);   // the upgrade alone
	untouched.Run(2);
	KT1_CHECK(!r.Covers());
	r.army.on = true;
	r.Run(1);
	untouched.Run(1);
	KT1_CHECK(r.Covers());
	r.army.on = false;
	r.Run(1);
	untouched.Run(1);
	KT1_CHECK(!r.Covers());
	KT1_CHECK(r.Progress() > 0 && r.Progress() == untouched.Progress());
	r.Order(STOP);
	r.Run(1);
	KT1_CHECK(r.up.Count() == 0 && !r.Covers());     // the end of the upgrade does not switch it on
}

KT1_RATE_CASE("UPG-RADAR-LOW-ENERGY", "an empty store switches an upgrading radar off, and it returns at the return level; the upgrade stays") {
	RadarUpgrade r(testCase.StepsPerSecond());
	r.Order(UP);
	r.Run(1);
	KT1_CHECK(r.Covers());
	r.army.stored.e = 0;
	r.Run(2);
	const float held = r.Progress();
	KT1_CHECK(!r.Covers() && !r.economy.Units().UpkeepOn(RadarArmy::RADAR) && held > 0);
	r.army.stored.e = 4000;                          // below a tenth of the 50000 store, and past the field's restart wait
	r.Run(8);
	KT1_CHECK(!r.Covers() && r.Progress() > held);
	r.army.stored.e = 20000;
	r.Run(1);
	KT1_CHECK(r.Covers() && r.up.Count() == 1);
}

KT1_RATE_CASE("UPG-RADAR-SAVE", "a game saved in the middle of an upgrade goes on alike: coverage, energy a second and progress") {
	RadarUpgrade a(testCase.StepsPerSecond()), b(testCase.StepsPerSecond());
	a.Run(1);
	a.Order(UP);
	a.Run(3);
	KT1_CHECK(b.LoadFrom(a));
	KT1_CHECK(b.Covers() && b.Progress() == a.Progress() && b.Progress() > 0);
	const float drawA = a.Run(3), drawB = b.Run(3);
	KT1_CHECK(b.covers && drawA == drawB && b.Progress() == a.Progress());
	KT1_CHECK(std::fabs(drawB - 80.0f) < 0.5f);
}

KT1_RATE_CASE("UPG-RADAR-OLD-SAVE", "a save from under the old rule holds the radar suspended until that upgrade is cancelled; it is not rewritten") {
	RadarUpgrade a(testCase.StepsPerSecond()), b(testCase.StepsPerSecond());
	a.Run(1);
	a.Order(UP);
	a.economy.Units().SetWorkSuspended(RadarArmy::RADAR, true);   // as the old rule left it
	a.Run(2);
	KT1_CHECK(b.LoadFrom(a));
	b.Run(2);
	KT1_CHECK(!b.Covers() && b.Progress() > a.Progress());
	b.Order(STOP);
	b.Run(1);
	KT1_CHECK(b.Covers() && b.up.Count() == 0);
	b.Order(UP);                                     // the next one is under the new rule
	b.Run(1);
	KT1_CHECK(b.Covers());
}

KT1_RATE_CASE("UPG-SHIELD-UP", "BLD-003 case P: a shield keeps its bubble and its one upkeep while it upgrades, and drains with an empty store") {
	RadarUpgrade r(testCase.StepsPerSecond(), Upkeep20());
	constexpr int DEF = 1;
	SH::ShieldState shields;
	shields.stepsPerSecond = testCase.StepsPerSecond();
	shields.defs.resize(2);
	shields.hasDef = {false, true};
	SH::ShieldDef& d = shields.defs[DEF];
	d.kind = SH::Kind::Bubble;
	d.max = 1000;
	d.radius = 100;
	d.decay = 1;
	d.paidUpkeep = true;
	shields.UnitCreated(RadarArmy::RADAR, DEF);
	int step = 0;
	// as the rule steps a shield: the army's power, never whether the unit upgrades
	const auto second = [&] {
		const float draw = r.Run(1);
		for (int i = 0; i < shields.stepsPerSecond; ++i) {
			SH::StepInputs in;
			in.upkeepRequested = true;
			in.powerFraction = r.economy.PowerFraction(0);
			in.depleted = r.economy.Depleted(0);
			SH::StepShield(shields, *shields.Find(RadarArmy::RADAR), step++, in);
		}
		return draw;
	};
	second();
	r.Order(UP);
	second();
	KT1_CHECK(std::fabs(second() - 80.0f) < 0.5f);
	const SH::Shield& s = *shields.Find(RadarArmy::RADAR);
	KT1_CHECK(s.up && s.health == 1000.0f && r.Progress() > 0);
	r.army.stored.e = 0;
	for (int i = 0; i < 4; ++i) second();
	KT1_CHECK(!s.up && r.up.Count() == 1);
}

KT1_RATE_CASE("UPG-GIVER-ON", "BLD-003 case Q: an upgrading extractor produces and gives its neighbour the bonus; switched off it gives none") {
	EC::DefEconomy extractor = Upkeep20();
	extractor.production = {2, 0};
	RadarUpgrade r(testCase.StepsPerSecond(), extractor);
	r.army.stored.m = 1000;
	std::vector<AD::DefInput> defs(2);
	for (AD::DefInput& in : defs) in.width = in.depth = 2;
	defs[0].code = "extractor";
	defs[0].gives.mass = 0.5f;
	defs[1].code = "maker";
	defs[1].productionMass = 1;
	AD::Adjacency adjacency;
	adjacency.Reset(defs);
	constexpr int MAKER = 4;
	float bonus = 0;
	const auto set = [&](int unit, const AD::Factors& f) { if (unit == MAKER) bonus = f.mass; };
	// the giver's rule, as the system asks it before each settle
	const auto second = [&] {
		const float before = r.army.stored.m;
		r.Run(1);
		adjacency.SetGiving(RadarArmy::RADAR, r.economy.Units().UpkeepOn(RadarArmy::RADAR), 1, set);
		return r.army.stored.m - before;
	};
	adjacency.Add(RadarArmy::RADAR, 0, 0, 80, 80, 1, set);
	adjacency.Add(MAKER, 1, 0, 96, 80, 1, set);
	KT1_CHECK(std::fabs(second() - 2.0f) < 0.01f && bonus == 1.5f);
	r.Order(UP);
	second();
	KT1_CHECK(std::fabs(second() - (2.0f - 3.0f)) < 0.05f && bonus == 1.5f);   // 2 made, 3 a second for the upgrade
	r.army.on = false;
	second();
	KT1_CHECK(bonus == 1.0f && r.up.Count() == 1);
}

KT1_CASE("ECOR-UP-PARTS", "each army building a thing pays its rate's part of the step, at its own neighbours' factors") {
	const std::vector<TeamPart> p = PartsByTeam(1, 10, {{2, 5, 0.5f, 0.75f}, {1, 5}}, 0.2f);
	KT1_CHECK_EQ(static_cast<int>(p.size()), 2);
	KT1_CHECK(p[0].team == 1 && std::fabs(p[0].part - 0.15f) < 1e-6f && p[0].mass == 1.0f);
	KT1_CHECK(p[1].team == 2 && std::fabs(p[1].part - 0.05f) < 1e-6f && p[1].mass == 0.5f && p[1].energy == 0.75f);
	const std::vector<TeamPart> alone = PartsByTeam(1, 0, {}, 0.2f);
	KT1_CHECK(alone.size() == 1 && alone[0].team == 1 && alone[0].part == 0.2f);
}
