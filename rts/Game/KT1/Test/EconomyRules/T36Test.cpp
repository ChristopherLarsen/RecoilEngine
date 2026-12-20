/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, engine-free: the deferred unit rules. Names, numbers and ids are the tests' own.

#include "Game/KT1/Core/EconomyRules/T36.h"
#include "Game/KT1/Test/KT1Test.h"

#include <map>
#include <string>
#include <vector>

namespace {

using namespace KT1::Core::EconomyRules;
using namespace KT1::Core::EconomyRules::T36;

constexpr int SCOUT = 20;
constexpr int OTHER = 21;

Values Test() {
	Values v;
	v.deployIdle = 2;
	v.deployPack = 0.8f;
	v.launchDist = 100;
	v.floatBase = 40;
	v.floatStep = 0.5f;
	v.exitMargin = 10;
	return v;
}

struct Fake: World {
	std::map<int, Point> at;
	std::map<int, bool> wanted;
	std::vector<std::string> did;
	bool Valid(UnitId unit) override { return at.count(unit) != 0; }
	bool Position(UnitId unit, Point& out) override {
		const auto it = at.find(unit);
		if (it == at.end()) return false;
		out = it->second;
		return true;
	}
	bool MoveWanted(UnitId unit) override { return wanted[unit]; }
	void Hold(UnitId unit, bool on) override { did.push_back("hold " + std::to_string(unit) + (on ? " on" : " off")); }
	void Deployed(UnitId unit, bool on) override {
		did.push_back("deployed " + std::to_string(unit) + (on ? " 1" : " 0"));
	}
};

// runs the pass for every step of (from, to]; returns the scouts seen in the last step that saw any
std::vector<Seen> Run(Scouts& s, Fake& w, int from, int to, const Values& v) {
	std::vector<Seen> last;
	for (int f = from + 1; f <= to; ++f) {
		std::vector<Seen> now;
		s.Frame(f, v, w, [&now](const Seen& seen) { now.push_back(seen); });
		if (!now.empty()) last = now;
	}
	return last;
}

bool Near(float a, float b) { return a - b < 1e-3f && b - a < 1e-3f; }

} // namespace

KT1_CASE("ECOR-T36-KIND", "which unit names carry which rule") {
	KT1_CHECK(KindOf("t1_land_scout_a") == Kind::Scout);
	KT1_CHECK(KindOf("t3_fac_air_a") == Kind::AirFactory);
	KT1_CHECK(KindOf("t2_sfac_air_b") == Kind::AirFactory);
	KT1_CHECK(KindOf("t1_fac_nav_a") == Kind::Dock);
	KT1_CHECK(KindOf("t2_sfac_nav_a") == Kind::Dock);
	KT1_CHECK(KindOf("t1_fac_land_a") == Kind::None);
	KT1_CHECK(KindOf("tx_land_scout_a") == Kind::None);
	KT1_CHECK(KindOf("a_t1_land_scout_a") == Kind::None);
	KT1_CHECK(KindOf("t1_land_scout") == Kind::None);
	KT1_CHECK(KindOf("t") == Kind::None);
}

KT1_RATE_CASE("ECOR-T36-DEPLOY", "a still scout deploys after the idle time and holds the pack time on a move") {
	const int sps = testCase.StepsPerSecond();
	const int period = sps / 2;
	const Values v = Test();
	Scouts s;
	Fake w;
	s.Reset(sps, period);
	w.at[SCOUT] = {100, 100};
	s.Finished(SCOUT, {100, 100}, w);
	KT1_CHECK(w.did == std::vector<std::string>{"deployed 20 0"});
	// three checks: 1.5 s still, not yet; the fourth: 2 s, deployed
	std::vector<Seen> seen = Run(s, w, 0, 3 * period, v);
	KT1_CHECK(seen.size() == 1 && !seen[0].deployed && Near(seen[0].still, 1.5f));
	seen = Run(s, w, 3 * period, 4 * period, v);
	KT1_CHECK(seen.size() == 1 && seen[0].deployed && seen[0].until == -1);
	KT1_CHECK(w.did.back() == "deployed 20 1");
	// a move order: packs for 0.8 s (to the nearest step)
	w.wanted[SCOUT] = true;
	seen = Run(s, w, 4 * period, 5 * period, v);
	const int until = 5 * period + static_cast<int>(0.8f * sps + 0.5f);
	KT1_CHECK(seen.size() == 1 && !seen[0].deployed && seen[0].still == 0 && seen[0].until == until);
	KT1_CHECK(w.did.size() == 4 && w.did[2] == "hold 20 on" && w.did[3] == "deployed 20 0");
	Run(s, w, 5 * period, until - 1, v);
	KT1_CHECK(w.did.size() == 4);
	Run(s, w, until - 1, until, v);
	KT1_CHECK(w.did.size() == 5 && w.did.back() == "hold 20 off");
	KT1_CHECK(s.Packs().empty());
}

KT1_CASE("ECOR-T36-MOVED", "more than one elmo of movement or a move order resets the still time") {
	const Values v = Test();
	Scouts s;
	Fake w;
	s.Reset(30, 15);
	w.at[SCOUT] = {100, 100};
	s.Finished(SCOUT, {100, 100}, w);
	w.at[SCOUT] = {101, 100};          // one elmo: not moved
	std::vector<Seen> seen = Run(s, w, 0, 15, v);
	KT1_CHECK(seen.size() == 1 && Near(seen[0].still, 0.5f));
	w.at[SCOUT] = {102.1f, 100};
	seen = Run(s, w, 15, 30, v);
	KT1_CHECK(seen.size() == 1 && seen[0].still == 0);
	w.at[SCOUT] = {102.9f, 100.9f};    // 0.8 and 0.9: together more than one
	seen = Run(s, w, 30, 45, v);
	KT1_CHECK(seen[0].still == 0);
	seen = Run(s, w, 45, 60, v);
	KT1_CHECK(Near(seen[0].still, 0.5f));
	w.wanted[SCOUT] = true;
	seen = Run(s, w, 60, 75, v);
	KT1_CHECK(seen[0].still == 0);
	// the value handed in now decides
	w.wanted[SCOUT] = false;
	Values quick = v;
	quick.deployIdle = 0.5f;
	seen = Run(s, w, 75, 90, quick);
	KT1_CHECK(seen[0].deployed);
}

KT1_CASE("ECOR-T36-ENDS", "a pack ends early for a unit that is gone, and a destroyed scout is forgotten") {
	const Values v = Test();
	Scouts s;
	Fake w;
	s.Reset(30, 15);
	w.at[SCOUT] = {0, 0};
	w.at[OTHER] = {50, 0};
	s.Finished(OTHER, {50, 0}, w);
	s.Finished(SCOUT, {0, 0}, w);
	std::vector<Seen> seen = Run(s, w, 0, 60, v);
	KT1_CHECK(seen.size() == 2 && seen[0].unit == SCOUT && seen[1].unit == OTHER);
	w.wanted[SCOUT] = w.wanted[OTHER] = true;
	Run(s, w, 60, 75, v);
	KT1_CHECK(s.Packs().size() == 2);
	w.at.erase(SCOUT);                 // gone without a call-in: no write for it
	w.did.clear();
	Run(s, w, 75, 76, v);
	KT1_CHECK(s.Packs().size() == 1 && w.did.empty());
	s.Destroyed(OTHER);
	KT1_CHECK(s.Packs().empty() && s.All().count(OTHER) == 0);
	seen = Run(s, w, 76, 90, v);       // the unit without a position is not read
	KT1_CHECK(seen.empty());
}

KT1_CASE("ECOR-T36-AIR", "an aircraft from an air factory flies straight out along its facing") {
	Leaver l;
	l.factory = Kind::AirFactory;
	l.flies = true;
	l.at = {500, 600};
	const float dx[] = {0, 100, 0, -100};
	const float dz[] = {100, 0, -100, 0};
	for (int facing = 0; facing < 4; ++facing) {
		l.facing = facing;
		const Leg leg = Leave(l, {}, Test());
		KT1_CHECK(leg.move && !leg.turn && leg.to.x == 500 + dx[facing] && leg.to.z == 600 + dz[facing]);
	}
	l.flies = false;
	KT1_CHECK(!Leave(l, {}, Test()).move);
	l.factory = Kind::Dock;
	l.flies = true;
	KT1_CHECK(!Leave(l, {}, Test()).move);
	l.factory = Kind::Scout;
	KT1_CHECK(!Leave(l, {}, Test()).move);
}

KT1_CASE("ECOR-DS47-DOCK-ONE-EXIT", "DS-000047: a land or hover product of a dock gets no T36 float-out; Rally owns its exit") {
	Leaver l;
	l.factory = Kind::Dock;
	l.unitX = 2;
	l.unitZ = 2;
	l.factoryX = 16;
	l.factoryZ = 16;
	l.at = {1000, 2000};
	l.facing = 0;
	l.land = true;
	const std::vector<Point> patrol{{1000, 2000}, {1000, 1840}};
	KT1_CHECK(!Leave(l, patrol, Test()).move);
	KT1_CHECK(!Leave(l, {}, Test()).move);
	// a ship from the same dock still floats out, toward the exit nearest its (patrol) rally: the back
	l.land = false;
	const Leg leg = Leave(l, patrol, Test());
	KT1_CHECK(leg.move && leg.hasRally && leg.facing == 2 && leg.to.z < 2000);
}

KT1_CASE("ECOR-T36-DOCK", "a ship floats out the exit nearest the rally, clear of the dock") {
	Leaver l;
	l.factory = Kind::Dock;
	l.unitX = 4;
	l.unitZ = 10;
	l.factoryX = 12;
	l.factoryZ = 20;
	l.at = {1000, 2000};
	l.facing = 0;
	// offset 40 * (1 + 0.5 * 5) = 140; clear of the dock 20*8/2 + 10*8/2 + 10 = 130
	Leg leg = Leave(l, {}, Test());
	KT1_CHECK(leg.move && !leg.turn && leg.to.x == 1000 && leg.to.z == 2140 && leg.minOffset == 130 && !leg.hasRally);
	// one move only (no rally): the front, whatever its target
	const std::vector<Point> one{{1000, 0}};
	leg = Leave(l, one, Test());
	KT1_CHECK(!leg.hasRally && leg.to.z == 2140);
	// the last of two or more is the rally: behind the dock, so the back exit and a turn
	const std::vector<Point> two{{1000, 3000}, {1000, 0}};
	leg = Leave(l, two, Test());
	KT1_CHECK(leg.hasRally && leg.turn && leg.facing == 2 && leg.to.z == 1860);
	// a rally as far from either exit: the front
	const std::vector<Point> even{{0, 0}, {3000, 2000}};
	leg = Leave(l, even, Test());
	KT1_CHECK(!leg.turn && leg.facing == 0);
	// facing east: the dock's x side is along the facing: 12*8/2 + 40 + 10 = 98, below the 140 offset
	l.facing = 1;
	leg = Leave(l, {}, Test());
	KT1_CHECK(leg.minOffset == 98 && leg.to.x == 1140 && leg.to.z == 2000);
	// a long dock pushes the exit past the offset
	l.factoryX = 40;
	leg = Leave(l, {}, Test());
	KT1_CHECK(leg.to.x == 1210);
}
