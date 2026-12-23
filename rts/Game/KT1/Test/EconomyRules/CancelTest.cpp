/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, engine-free: cancel and decay. Numbers and ids are the tests' own.

#include "Game/KT1/Core/EconomyRules/Cancel.h"
#include "Game/KT1/Test/KT1Test.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace KT1::Core::EconomyRules;
using namespace KT1::Core::EconomyRules::Cancel;

enum Defs { BUILDER, FACTORY, SITE, MOVER, DEFS };
constexpr int ITEM_ORDER = -MOVER;

std::vector<DefInput> Inputs() {
	std::vector<DefInput> d(DEFS);
	d[BUILDER] = {true, false, true, 10, 20};
	d[FACTORY] = {true, true, false, 50, 60};
	d[SITE] = {false, false, false, 100, 800};
	d[MOVER] = {false, false, true, 20, 40};
	return d;
}

std::string Num(float v) {
	char text[32];
	std::snprintf(text, sizeof(text), "%g", static_cast<double>(v));   // KT1 lint: allow double printf's argument
	return text;
}

struct Unit {
	int def = SITE;
	int team = 0;
	Health h = {50, 100, 0.5f};
	UnitId building = NONE;
	int queued = 0;
};

class Fake : public World {
public:
	std::map<UnitId, Unit> units;
	std::vector<std::string> did;
	std::function<void(UnitId)> removed;       // the call-ins of a removal
	int frame = 100;
	float stored[2] = {10, 20};
	float storage[2] = {100, 100};

	bool Valid(UnitId u) override { return units.count(u) != 0; }
	int Def(UnitId u) override { return Valid(u) ? units[u].def : NONE; }
	int Team(UnitId u) override { return Valid(u) ? units[u].team : NONE; }
	bool BeingBuilt(UnitId u) override { return Valid(u) && units[u].h.build < 1; }
	bool Read(UnitId u, Health& out) override {
		if (!Valid(u)) return false;
		out = units[u].h;
		return true;
	}
	UnitId Building(UnitId b) override { return Valid(b) ? units[b].building : NONE; }
	int Queued(UnitId f, int command) override { return Valid(f) && command == ITEM_ORDER ? units[f].queued : 0; }
	int Frame() override { return frame; }
	void AllUnits(std::vector<UnitId>& out) override {
		for (const auto& [id, u] : units) out.push_back(id);
	}
	void Destroy(UnitId u) override {
		did.push_back("destroy " + std::to_string(u));
		if (removed) removed(u);
		units.erase(u);
	}
	void Decay(UnitId u, float health, float build) override {
		did.push_back("decay " + std::to_string(u) + " " + Num(health) + " " + Num(build));
		units[u].h.health = health;
		units[u].h.build = build;
	}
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
	void Total(int team, const Refunded& r) override {
		did.push_back("total " + std::to_string(team) + " " + Num(r.m) + " " + Num(r.e));
	}
	bool Take(const std::vector<std::string>& want) {
		const bool same = did == want;
		did.clear();
		return same;
	}
};

Settings Values(float stepsPerSecond = 10) {
	Settings s;
	s.decayPerSecond = 0.125f;
	s.decaySteps = 4;
	s.stepsPerSecond = stepsPerSecond;
	s.confirmSteps = 3;
	s.takeShift = 5;
	s.takeCtrl = 5;
	return s;
}

// a factory, 1, building the item, 2
void Factory(Fake& w, int queued) {
	w.units[1] = {FACTORY, 0, {100, 100, 1}, 2, queued};
	w.units[2] = {MOVER, 0, {25, 100, 0.25f}};
}

} // namespace

KT1_CASE("ECOR-CANCEL-ORDER", "a factory's right click takes the running item when its count reaches it") {
	Cancels c;
	Fake w;
	auto Order = [&](bool shift, bool ctrl, bool alt, int queued) {
		c.Reset(Values(), Inputs());
		Factory(w, queued);
		const UnitId item = c.Command(1, FACTORY, ITEM_ORDER, true, shift, ctrl, alt, w);
		KT1_CHECK(c.Has(Flag::FactoryCancel, 2) == (item == 2) && c.Pending() == (item == 2 ? 1u : 0u));
		return item;
	};
	KT1_CHECK(Order(false, false, false, 1) == 2 && Order(false, false, false, 2) == NONE);
	KT1_CHECK(Order(true, false, false, 5) == 2 && Order(true, false, false, 6) == NONE);
	KT1_CHECK(Order(false, true, false, 5) == 2 && Order(false, true, false, 6) == NONE);
	KT1_CHECK(Order(true, true, false, 5) == 2 && Order(true, true, false, 6) == NONE);   // PARITY:MOVE-ATK-5
	KT1_CHECK(Order(false, false, true, 50) == 2);                                    // Alt takes from the front
	c.Reset(Values(), Inputs());
	Factory(w, 1);
	KT1_CHECK(c.Command(1, FACTORY, ITEM_ORDER, false, false, false, false, w) == NONE);     // no right click
	KT1_CHECK(c.Command(1, BUILDER, ITEM_ORDER, true, false, false, false, w) == NONE);      // no factory
	KT1_CHECK(c.Command(1, FACTORY, -SITE, true, false, false, false, w) == NONE);           // another item
	KT1_CHECK(c.Command(1, FACTORY, -ITEM_ORDER, true, false, false, false, w) == NONE);     // no build order
	w.units[1].building = NONE;
	KT1_CHECK(c.Command(1, FACTORY, ITEM_ORDER, true, false, false, false, w) == NONE);
	KT1_CHECK(c.Pending() == 0);
}

KT1_CASE("ECOR-QUEUE-TAKE", "Shift or Ctrl takes 5, both together 5, none 1, as the original") {
	KT1_CHECK(Take(false, false, 5, 5) == 1 && Take(true, false, 5, 5) == 5);
	KT1_CHECK(Take(false, true, 5, 5) == 5 && Take(true, true, 5, 5) == 5);
	KT1_CHECK(Take(true, true, 5, 20) == 20);                                          // the larger, never a product
}

KT1_CASE("ECOR-PAUSED-QUEUE", "tail edits preserve the paused product and priority orders leave WAIT in front") {
	struct Item { int id; int GetID() const { return id; } };
	constexpr int wait = 5;
	std::vector<Item> q;
	KT1_CHECK(PriorityPosition(q, wait, true) == 0);
	q.push_back({wait});
	KT1_CHECK(PriorityPosition(q, wait, true) == 1);
	q.push_back({ITEM_ORDER});
	q.insert(q.begin() + PriorityPosition(q, wait, true), Item{-SITE});
	KT1_CHECK(q.front().id == wait && q[BuildFront(q, wait)].id == ITEM_ORDER && q[2].id == -SITE);
	q.insert(q.begin() + PriorityPosition(q, wait, false), Item{-SITE});
	KT1_CHECK(q.front().id == wait && q[BuildFront(q, wait)].id == -SITE);
	q.erase(q.begin());
	KT1_CHECK(BuildFront(q, wait) == 0 && PriorityPosition(q, wait, true) == 1);
}

KT1_CASE("ECOR-CANCEL-TAG", "removing the current build behind WAIT stops it and never refunds it") {
	KT1_CHECK(RemovesPausedBuild(ITEM_ORDER, true, 1));
	KT1_CHECK(!RemovesPausedBuild(ITEM_ORDER, true, 2));
	KT1_CHECK(!RemovesPausedBuild(ITEM_ORDER, false, 1));
	KT1_CHECK(!RemovesPausedBuild(0, true, 1));
	Cancels c;
	c.Reset(Values(), Inputs());
	c.FactoryCancelled(2);   // StopBuild after a tagged removal, with no right-click command to confirm
	c.Destroyed(2);
	KT1_CHECK(c.NoRefund(2) && !c.NoRefund(3) && c.Pending() == 0);
	c.Forget(2);
	KT1_CHECK(!c.NoRefund(2));
}

KT1_CASE("ECOR-CANCEL-CONFIRM", "a kept item is removed a moment later, with the call-ins asking meanwhile") {
	Cancels c;
	Fake w;
	c.Reset(Values(), Inputs());
	Factory(w, 1);
	c.Command(1, FACTORY, ITEM_ORDER, true, false, false, false, w);
	KT1_CHECK(c.Confirm(2, 102, w) == Outcome::NotDue && c.Confirm(9, 200, w) == Outcome::NotDue && c.Pending() == 1);
	w.units[1].building = NONE;
	bool asked = false;
	w.removed = [&](UnitId u) {
		c.Destroyed(u);
		asked = c.NoRefund(u);                       // as game_eco inside UnitDestroyed
		c.Forget(u);
		KT1_CHECK(c.Confirm(u, 300, w) == Outcome::NotDue);
	};
	KT1_CHECK(c.Confirm(2, 103, w) == Outcome::Destroyed);
	KT1_CHECK(asked && c.Pending() == 0 && !c.Has(Flag::FactoryCancel, 2) && w.Take({"destroy 2"}));
	KT1_CHECK(c.Confirm(2, 104, w) == Outcome::NotDue);
	// still being built, finished, gone
	w.removed = nullptr;
	Factory(w, 1);
	c.Command(1, FACTORY, ITEM_ORDER, true, false, false, false, w);
	KT1_CHECK(c.Confirm(2, 103, w) == Outcome::Kept && !c.Has(Flag::FactoryCancel, 2) && c.Pending() == 0);
	c.Command(1, FACTORY, ITEM_ORDER, true, false, false, false, w);
	w.units[1].building = NONE;
	w.units[2].h.build = 1;
	KT1_CHECK(c.Confirm(2, 103, w) == Outcome::Kept && !c.Has(Flag::FactoryCancel, 2));
	Factory(w, 1);
	c.Command(1, FACTORY, ITEM_ORDER, true, false, false, false, w);
	w.units.erase(2);
	KT1_CHECK(c.Confirm(2, 103, w) == Outcome::Gone && c.Has(Flag::FactoryCancel, 2) && w.did.empty());
	// an item destroyed before it is due is not asked again
	Factory(w, 1);
	c.Command(1, FACTORY, ITEM_ORDER, true, false, false, false, w);
	c.Destroyed(2);
	KT1_CHECK(c.Pending() == 0);
}

KT1_CASE("ECOR-CANCEL-DECAY", "an abandoned site, mobile unit or factory loses progress; a worked one does not (PARITY:10-089)") {
	Cancels c;
	Fake w;
	c.Reset(Values(), Inputs());
	w.units[1] = {BUILDER, 0, {100, 100, 1}, 2};
	w.units[2] = {SITE};                                         // worked by the builder
	w.units[3] = {SITE, 0, {90, 100, 0.5f}};                     // abandoned
	w.units[4] = {SITE};                                         // worked by the economy
	w.units[5] = {FACTORY, 0, {50, 100, 0.5f}};
	w.units[6] = {MOVER};
	w.units[7] = {SITE, 0, {100, 100, 1}};                       // finished
	w.units[8] = {SITE, 0, {0, 100, 0}};                         // not started
	w.units[9] = {SITE, 0, {2, 100, 0.03125f}};                  // nearly nothing left
	w.removed = [&](UnitId id) {
		KT1_CHECK(id == 9 && c.NoRefund(id));
		c.Destroyed(id);
		c.Forget(id);
	};
	const UnitId targets[] = {4};
	c.Decay(targets, w);                                         // the units there already are taken up
	const float build = 0.5f - 0.125f * 4 / 10;
	KT1_CHECK(w.Take({"decay 3 45 " + Num(build), "decay 5 45 " + Num(build), "decay 6 45 " + Num(build), "destroy 9"}));
	KT1_CHECK(!w.Valid(9) && w.Valid(8));
	KT1_CHECK(c.Abandoned() == 3 && c.Has(Flag::Abandoned, 3) && c.Unfinished() == 6);
	c.Decay(targets, w);
	KT1_CHECK(w.did.size() == 3 && w.units[3].h.health == w.units[3].h.build * 100);   // never above the progress's share
	w.did.clear();
	w.units[1].building = 3;                                     // worked again: no longer abandoned
	c.Decay(targets, w);
	KT1_CHECK(!c.Has(Flag::Abandoned, 3));
	c.Finished(3, w);
	KT1_CHECK(c.Unfinished() == 5);
	// seeded once: a unit that comes later is known from its call-in alone
	w.units[10] = {SITE};
	w.did.clear();
	c.Decay(targets, w);
	KT1_CHECK(c.Unfinished() == 5);
	c.Created(10, SITE, w);
	KT1_CHECK(c.Unfinished() == 6 && !c.DecayOne(99, w) && c.DecayOne(10, w));
}

KT1_RATE_CASE("ECOR-CANCEL-DECAY-RATE", "a pass takes the decay rate times the handed-in steps over the step rate (C-ECO-R8)") {
	const int sps = testCase.StepsPerSecond();
	Cancels c;
	Fake w;
	c.Reset(Values(static_cast<float>(sps)), Inputs());
	w.units[3] = {SITE, 0, {100, 100, 0.5f}};
	c.Decay({}, w);
	KT1_CHECK(w.units[3].h.build == 0.5f - 0.125f * 4 / static_cast<float>(sps));
}

KT1_RATE_CASE("ECOR-FAST-DECAY", "02-110 weak frames lose extra HP only and recover once without healing combat damage") {
	const int sps = testCase.StepsPerSecond();
	const int interval = sps / 5;
	Settings settings = Values(static_cast<float>(sps));
	settings.decayPerSecond = 0.0006f;
	settings.decaySteps = 6;
	const float natural = settings.decayPerSecond * settings.decaySteps / settings.stepsPerSecond;
	auto defs = Inputs();
	defs[SITE].fastBelow = 15.0f / 300.0f;
	defs[SITE].fastPerSecond = 0.75f / 300.0f;
	Cancels c;
	Fake w;
	c.Reset(settings, defs);
	w.units[1] = {SITE, 0, {40, 1000, 0.04f}};
	w.units[2] = {SITE, 0, {50, 1000, defs[SITE].fastBelow}};
	w.units[3] = {SITE, 0, {0.4f, 1000, 0.0004f}};
	w.removed = [&](UnitId id) {
		KT1_CHECK(c.NoRefund(id));
		c.Destroyed(id);
		c.Forget(id);
	};
	c.Decay({}, w, interval);
	KT1_CHECK(!w.Valid(3));
	KT1_CHECK(w.units[1].h.build == 0.04f - natural);
	KT1_CHECK(std::fabs(w.units[1].h.health - 39.5f) < 0.0001f);
	KT1_CHECK(w.units[2].h.health == w.units[2].h.build * 1000);   // exactly at the threshold
	c.Decay({}, w, interval);
	KT1_CHECK(std::fabs(w.units[1].h.health - 39.0f) < 0.0001f);
	w.units[1].h.health -= 2;
	const UnitId active[] = {1};
	c.Decay(active, w, interval);
	const float restored = w.units[1].h.health;
	KT1_CHECK(std::fabs(restored - (1000 * w.units[1].h.build - 2)) < 0.0001f);
	c.Decay(active, w, interval);
	KT1_CHECK(w.units[1].h.health == restored && !c.NoRefund(1));

	// A large construction pulse may finish before another decay pass.
	c.Decay({}, w, interval);
	w.units[1].h = {990, 1000, 1};
	c.Finished(1, w);
	const float penalty = (0.75f / 300.0f * static_cast<float>(interval) / settings.stepsPerSecond - natural) * 1000;
	KT1_CHECK(!c.NoRefund(1));
	KT1_CHECK(std::fabs(w.units[1].h.health - (990 + penalty)) < 0.0001f);
}

KT1_CASE("ECOR-CANCEL-REFUND", "a cancelled site pays nothing (ECO-016 R5); Credit fills the stores to their cap; the totals are written") {
	Cancels c;
	Fake w;
	c.Reset(Values(), Inputs());
	w.units[3] = {SITE, 2, {25, 100, 0.25f}};
	UnitRefund r = c.RefundUnit(99, false, true, w);
	KT1_CHECK(!r.answer && !r.pays);
	r = c.RefundUnit(3, true, true, w);                          // the economy returns it
	KT1_CHECK(r.answer && !r.pays && w.did.empty());
	r = c.RefundUnit(3, false, false, w);                        // the check: computed, not paid
	KT1_CHECK(r.answer && !r.pays && r.team == 2 && r.m == 0 && r.e == 0 && w.did.empty() && c.TotalOf(2) == nullptr);
	r = c.RefundUnit(3, false, true, w);
	KT1_CHECK(r.answer && !r.pays && w.did.empty() && c.TotalOf(2) == nullptr);
	c.Credit(2, 30, 200, w);
	KT1_CHECK(w.Take({"store 2 0 40", "store 2 1 100", "total 2 30 200"}));
	c.Count(2, 1, 1, w);
	KT1_CHECK(w.Take({"total 2 31 201"}) && c.TotalOf(2)->m == 31 && c.TotalOf(2)->e == 201 && c.TotalOf(0) == nullptr);
	c.CreditStore(2, 0, -1, w);
	c.CreditStore(-1, 0, 1, w);
	KT1_CHECK(w.did.empty());
	for (const float build : {0.0f, 1.0f}) {
		w.units[3].h.build = build;
		KT1_CHECK(!c.RefundUnit(3, false, true, w).answer);
	}
	KT1_CHECK(w.did.empty());
}

KT1_CASE("ECOR-CANCEL-SITE", "a player's cancel of its own started structure; neither it nor an abandoned one refunds (ECO-016 R3, R5)") {
	Cancels c;
	Fake w;
	c.Reset(Values(), Inputs());
	w.units[3] = {SITE, 2, {25, 100, 0.25f}};
	w.units[5] = {FACTORY, 2, {50, 100, 0.5f}};
	w.units[6] = {MOVER, 2};
	KT1_CHECK(!c.CancelSite(3, 1, false, w) && !c.CancelSite(3, std::nullopt, false, w));
	KT1_CHECK(!c.CancelSite(5, 2, false, w) && !c.CancelSite(6, 2, false, w) && !c.CancelSite(3, 2, true, w));
	w.units[3].h.build = 1;
	KT1_CHECK(!c.CancelSite(3, 2, false, w) && !c.Has(Flag::Cancelled, 3));
	w.units[3].h.build = 0.25f;
	c.Decay({}, w);
	KT1_CHECK(c.NoRefund(3));                                    // abandoned
	KT1_CHECK(c.CancelSite(3, 2, false, w) && c.Has(Flag::Cancelled, 3) && c.NoRefund(3));
	w.did.clear();
	c.Forget(3);
	KT1_CHECK(!c.Has(Flag::Abandoned, 3) && !c.Has(Flag::Cancelled, 3) && !c.NoRefund(3));
	// a factory's cancel returns nothing
	Factory(w, 1);
	c.Command(1, FACTORY, ITEM_ORDER, true, false, false, false, w);
	KT1_CHECK(c.NoRefund(2));
	c.Reset(Values(), Inputs());
	KT1_CHECK(!c.NoRefund(2) && c.Pending() == 0 && c.Unfinished() == 0 && c.TotalOf(2) == nullptr);
}

KT1_CASE("ECOR-DS28-PER-DEF-DECAY", "DS-000028: abandoned progress falls at 1 / max(energy, mass, build time) a second, health with it") {
	// t1_wall_a 3/20/15: 0.05 a second; t1_pgen_a 75/750/125: 1/750; t1_fac_land_x 240/2100/300: 1/2100
	KT1_CHECK(std::fabs(NaturalPerSecond(3, 20, 15, 0.0006f) - 0.05f) < 1e-7f);
	KT1_CHECK(std::fabs(NaturalPerSecond(75, 750, 125, 0.0006f) - 1.0f / 750) < 1e-9f);
	KT1_CHECK(std::fabs(NaturalPerSecond(240, 2100, 300, 0.0006f) - 1.0f / 2100) < 1e-9f);
	KT1_CHECK(NaturalPerSecond(0, 0, 0, 0.0006f) == 0.0006f);   // no def facts: the flat rate
	// a damaged site loses the same fraction of maximum health
	KT1_CHECK(std::fabs(DecayedHealth(200, 500, 0.01f, 0.49f) - 195) < 1e-4f);
	KT1_CHECK(DecayedHealth(500, 500, 0.01f, 0.49f) == 245);   // never above the built fraction
	KT1_CHECK(DecayedHealth(3, 500, 0.01f, 0.49f) < 0);         // destroyed early, as FAF OnDecayed
}

// Original: ECO-016 v3 R5, faf-re CUnitMobileBuildTask.cpp:740-776 and Unit.cpp:12902-12913: the player's cancel of a started site
// only ends the builders' orders; the site stays, decays and returns nothing.
KT1_CASE("ECO-016-C", "a started site whose orders are cancelled stays, loses progress and leaves the stores unchanged") {
	Cancels c;
	Fake w;
	c.Reset(Values(), Inputs());
	w.units[3] = {SITE, 2, {40, 100, 0.4f}};
	c.Created(3, SITE, w);
	c.Decay({}, w);                                              // no builder works on it any more
	KT1_CHECK(w.units.count(3) == 1);
	KT1_CHECK(w.units[3].h.build < 0.4f && w.units[3].h.build > 0);
	KT1_CHECK(w.stored[0] == 10 && w.stored[1] == 20);
}

// The removal door (dev checks only; the game's cancel does not use it) pays nothing back.
KT1_CASE("ECOR-CANCEL-SITE-DOOR", "a site removed through the cancel door returns nothing") {
	Cancels c;
	Fake w;
	c.Reset(Values(), Inputs());
	w.units[3] = {SITE, 2, {40, 100, 0.4f}};
	KT1_CHECK(c.CancelSite(3, 2, false, w));                     // true: the caller removes it
	KT1_CHECK(c.NoRefund(3));
	const UnitRefund r = c.RefundUnit(3, false, true, w);
	KT1_CHECK(!r.pays && r.m == 0 && r.e == 0);
	KT1_CHECK(w.stored[0] == 10 && w.stored[1] == 20);
}

// Original: ECO-016 v2 R2 (PARITY:10-089) and FAF Unit::MotionTick (DS-000028): an unfinished unit nobody works on loses
// 1 / max(energy, mass, build time) of its progress a second; a mobile unit like any other.
KT1_CASE("ECO-016-D", "a mobile unit at 0.4 left by its engineer remains and its progress falls at the decay rate") {
	std::vector<DefInput> defs = Inputs();
	defs[MOVER].metal = 3;
	defs[MOVER].energy = 20;
	defs[MOVER].buildTime = 15;
	const Settings s = Values();
	Cancels c;
	Fake w;
	c.Reset(s, defs);
	w.units[6] = {MOVER, 2, {40, 100, 0.4f}};
	c.Created(6, MOVER, w);
	c.Decay({}, w);
	const float lost = s.decaySteps / s.stepsPerSecond / 20.0f;
	KT1_CHECK(w.units.count(6) == 1);
	KT1_CHECK(std::fabs(w.units[6].h.build - std::max(0.0f, 0.4f - lost)) < 1e-6f);
}
