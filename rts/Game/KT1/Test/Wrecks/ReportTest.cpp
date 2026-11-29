/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core, engine-free: the numbers of wreck_none and every report's keys and values, as the Lua stub answers them.

#include "Game/KT1/Core/Wrecks/Book.h"
#include "Game/KT1/Core/Wrecks/WrecksReport.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

using namespace KT1::Core::Wrecks;

constexpr int LAND = 20;       // our own unit id

// the reported rows, each "column id index count=value"
struct Said {
	std::vector<std::string> rows;
	auto Give() {
		return [this](const char* column, int id, int index, int count, float value) {
			char text[32];
			std::snprintf(text, sizeof(text), "%g", static_cast<double>(value));   // KT1 lint: allow double printf's argument
			rows.push_back(std::string(column) + " " + std::to_string(id) + " " + std::to_string(index) + " " +
				std::to_string(count) + "=" + text);
		};
	}
	bool Are(const std::vector<std::string>& want) const { return rows == want; }
};

// a wreck whose every reported field differs from the others
Wreck Told() {
	Wreck w;
	w.metal = 11;
	w.energy = 12;
	w.health = 13;
	w.dryMetal = 14;
	w.dryEnergy = 15;
	w.x = 16;
	w.z = 17;
	w.water = true;
	w.overkill = 0.5f;
	w.heading = 18;
	w.def = 3;
	w.unit = LAND;
	w.at = 19;
	return w;
}

const std::vector<std::string> TOLD_ROWS = {"wreck_value 20 0 0=11", "wreck_value 20 1 0=12", "wreck_value 20 2 0=13",
	"dry 20 0 0=14", "dry 20 1 0=15", "place 20 0 0=16", "place 20 1 0=17", "place 20 2 0=1", "place 20 3 0=0.5",
	"place 20 4 0=18"};

std::vector<std::string> With(std::vector<std::string> head, const std::vector<std::string>& middle,
	const std::vector<std::string>& tail = {}) {
	head.insert(head.end(), middle.begin(), middle.end());
	head.insert(head.end(), tail.begin(), tail.end());
	return head;
}

} // namespace

KT1_CASE("WRECK-CODES", "the numbers of wreck_none, which the Lua stub's table answers") {
	const Outcome all[] = {Outcome::Pending, Outcome::Held, Outcome::NoFeature, Outcome::Removed, Outcome::LeavesFalse,
		Outcome::Overkill, Outcome::HalfBuilt, Outcome::UnfinishedStructure, Outcome::UnfinishedGiant, Outcome::Cargo};
	int code = 0;
	for (const Outcome o : all) KT1_CHECK_EQ(static_cast<int>(o), code++);
	const char* words[] = {"no wreck feature", "removed (capture, upgrade or test)", "leaves_wreck false", "overkill",
		"less than half built", "unfinished structure or in its factory", "unfinished giant unit"};
	for (int i = 0; i < 7; ++i) KT1_CHECK(std::string(Reason(all[i + 2])) == words[i]);
	KT1_CHECK(Reason(Outcome::Pending) == nullptr && Reason(Outcome::Held) == nullptr && Reason(Outcome::Cargo) == nullptr);
}

KT1_CASE("WRECK-REPORT", "a death's values under the keys the Lua answers: why none, the wreck, its step") {
	Result r;
	r.outcome = Outcome::Pending;
	r.wreck = Told();
	Said pending;
	ReportDeath(LAND, r, pending.Give());
	KT1_CHECK(pending.Are(With({"wreck_none 20 0 0=0"}, TOLD_ROWS, {"pending_step 20 0 0=19"})));
	r.outcome = Outcome::Held;
	Said held;
	ReportDeath(LAND, r, held.Give());
	KT1_CHECK(held.Are(With({"wreck_none 20 0 0=1"}, TOLD_ROWS)));
	for (const Outcome o : {Outcome::NoFeature, Outcome::Overkill, Outcome::Cargo}) {
		r.outcome = o;
		Said none;
		ReportDeath(LAND, r, none.Give());
		KT1_CHECK(none.Are({"wreck_none 20 0 0=" + std::to_string(static_cast<int>(o))}));
	}
}

KT1_CASE("WRECK-REPORT-PARTS", "a release, a hit, a creation, a finish and a damaged wreck's resources") {
	Said release;
	ReportRelease(Told(), release.Give());
	KT1_CHECK(release.Are(With(TOLD_ROWS, {"pending_step 20 0 0=19"})));
	Said hit;
	ReportHit(LAND, {true, 600, 700}, hit.Give());
	KT1_CHECK(hit.Are({"hit 20 0 0=600", "hit 20 1 0=700"}));
	Said missed;
	ReportHit(LAND, {}, missed.Give());
	KT1_CHECK(missed.Are({}));
	Creation c;
	c.unit = LAND;
	c.def = 90;
	c.x = 1;
	c.y = 2;
	c.z = 3;
	c.heading = 4;
	Said creation;
	ReportCreation(c, creation.Give());
	KT1_CHECK(creation.Are({"create 20 0 0=90", "create 20 1 0=1", "create 20 2 0=2", "create 20 3 0=3", "create 20 4 0=4"}));
	Said finish;
	ReportFinish(Told(), finish.Give());
	KT1_CHECK(finish.Are({"set 20 0 0=13", "set 20 1 0=11", "set 20 2 0=12"}));
	Said resources;
	ReportResources(3, 1, 2, 5, 6, resources.Give());
	KT1_CHECK(resources.Are({"wreck_resources 3 0 1=4", "wreck_resources 3 0 0=1", "wreck_resources 3 1 0=2",
		"wreck_resources 3 2 0=5", "wreck_resources 3 3 0=6"}));
}
