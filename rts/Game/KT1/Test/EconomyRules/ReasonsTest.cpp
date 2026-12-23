/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, engine-free: build item availability reasons. Texts, periods and ids are the tests' own.

#include "Game/KT1/Core/EconomyRules/Reasons.h"
#include "Game/KT1/Test/KT1Test.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace KT1::Core::EconomyRules;
using namespace KT1::Core::EconomyRules::Reasons;

constexpr int PERIOD = 10;
constexpr int REFRESH = 90;
constexpr int A = 100;        // options (def ids)
constexpr int B = 101;
constexpr int GONE = 102;     // an option with no button
constexpr int UNIT = 23;      // slot 3

struct Fake: World {
	std::set<int> built{UNIT};
	std::optional<float> need;
	std::set<int> restricted;
	std::vector<int> options{A, B, GONE};
	std::map<int, std::string> tooltips{{A, "make a"}, {B, "make b"}};
	std::vector<std::string> edits;
	int looks = 0;
	int open = NONE;              // the option no primary is needed for
	int team = 1;
	bool Builder(UnitId unit, int& def, int& out) override {
		def = 5;
		out = team;
		return built.count(unit) != 0;
	}
	std::span<const int> Options(int) override { return options; }
	std::optional<float> Needed(UnitId) override { return need; }
	std::optional<float> NeededFor(UnitId, int option) override { return option == open ? std::nullopt : need; }
	bool Restricted(int def) override { return restricted.count(def) != 0; }
	void Looked(UnitId, int, int, const std::optional<float>&) override { ++looks; }
	int Find(UnitId, int option) override { return option == GONE ? NONE : option - A; }
	std::string Tooltip(UnitId, int, int option) override { return tooltips[option]; }
	void Edit(UnitId unit, int index, int option, Reason reason, const std::string& tooltip) override {
		tooltips[option] = tooltip;
		edits.push_back(std::to_string(unit) + " " + std::to_string(index) + " " + std::to_string(option) + " " +
			std::to_string(static_cast<int>(reason)) + " " + tooltip);
	}
	std::vector<std::string> Take() {
		std::vector<std::string> out;
		out.swap(edits);
		return out;
	}
};

Settings Test() {
	Settings s;
	s.period = PERIOD;
	s.refresh = REFRESH;
	s.textRestricted = "R";
	s.textCap = "C";
	s.textTier = {{2.0f, "T2"}, {3.0f, "T3"}};
	return s;
}

} // namespace

KT1_CASE("ECOR-WHY-PICK", "one reason, restricted before tier before cap") {
	KT1_CHECK(Pick(true, 2.0f, true) == Reason::Restricted);
	KT1_CHECK(Pick(false, 2.0f, true) == Reason::Tier);
	KT1_CHECK(Pick(false, 0.0f, true) == Reason::Tier);      // a tier of 0 is still a tier (the Lua's truth)
	KT1_CHECK(Pick(false, std::nullopt, true) == Reason::Cap);
	KT1_CHECK(Pick(false, std::nullopt, false) == Reason::None);
}

KT1_CASE("ECOR-WHY-SHARE", "a builder is looked at on its share of a period, and edited only when its reason changes") {
	Reasons::Reasons r;
	Fake w;
	r.Reset(Test());
	r.Created(UNIT, true);
	r.Created(UNIT, true);                       // once only
	r.Created(UNIT + 1, false);                  // no build options
	KT1_CHECK(r.Slot(3).size() == 1 && r.Slot(4).empty());
	r.Pass(92, "t1", w);
	KT1_CHECK(w.looks == 0);
	r.Pass(93, "t1", w);
	KT1_CHECK(w.looks == 1 && w.Take().empty());            // nothing to say: no edit
	w.restricted = {B};
	r.Pass(103, "t1", w);                        // the same inputs, outside the refresh window: skipped
	KT1_CHECK(w.looks == 1 && w.Take().empty());
	r.Pass(183, "t1", w);                        // 183 % 90 = 3: redone
	KT1_CHECK(w.looks == 2 && w.Take() == std::vector<std::string>{"23 1 101 1 R"});
	r.Pass(273, "t1", w);
	KT1_CHECK(w.looks == 3 && w.Take().empty());
	w.restricted.clear();
	r.Pass(283, "t2", w);                        // a new restrictions table: redone at once
	KT1_CHECK(w.Take() == std::vector<std::string>{"23 1 101 0 make b"});
}

KT1_CASE("ECOR-WHY-OPTION", "BP2c: only the options that need the lost primary go grey") {
	Reasons::Reasons r;
	Fake w;
	r.Reset(Test());
	r.Created(UNIT, true);
	w.need = 2.0f;
	w.open = A;
	r.Pass(103, "t", w);
	KT1_CHECK(w.Take() == std::vector<std::string>{"23 1 101 2 T2"});
}

KT1_CASE("ECOR-WHY-INPUTS", "the tier needed and the cap change the signature; the button's own tooltip comes back") {
	Reasons::Reasons r;
	Fake w;
	r.Reset(Test());
	r.Created(UNIT, true);
	r.Pass(103, "t", w);
	w.need = 2.0f;
	r.Pass(113, "t", w);
	KT1_CHECK(w.Take() == (std::vector<std::string>{"23 0 100 2 T2", "23 1 101 2 T2"}));
	w.need = 3.0f;                               // the reason is the same: no edit, as the Lua (C-ECO-R5)
	r.Pass(123, "t", w);
	KT1_CHECK(w.looks == 3 && w.Take().empty());
	w.need.reset();
	r.Caps({false, true});
	r.Pass(133, "t", w);
	KT1_CHECK(w.Take() == (std::vector<std::string>{"23 0 100 3 C", "23 1 101 3 C"}));
	r.Caps({false, false});
	r.Pass(143, "t", w);
	KT1_CHECK(w.Take() == (std::vector<std::string>{"23 0 100 0 make a", "23 1 101 0 make b"}));
}

KT1_CASE("ECOR-WHY-UNKNOWN", "before the caps were read the signature differs from an army below its cap") {
	Reasons::Reasons r;
	Fake w;
	r.Reset(Test());
	r.Created(UNIT, true);
	r.Pass(103, "t", w);
	r.Caps({false, false});
	r.Pass(113, "t", w);
	KT1_CHECK(w.looks == 2);
	r.Pass(123, "t", w);
	KT1_CHECK(w.looks == 2);
	w.built.clear();                             // being built: not looked at
	r.Pass(183, "t", w);
	KT1_CHECK(w.looks == 2);
	KT1_CHECK(r.CapStep(120) && !r.CapStep(121));
}

KT1_CASE("ECOR-WHY-REMOVE", "a destroyed builder leaves its slot, the last one takes its place, its state goes") {
	Reasons::Reasons r;
	Fake w;
	r.Reset(Test());
	for (const int u : {3, 13, 23}) r.Created(u, true);
	r.Destroyed(3);
	KT1_CHECK(r.Slot(3) == (std::vector<UnitId>{23, 13}));
	r.Destroyed(13);
	KT1_CHECK(r.Slot(3) == std::vector<UnitId>{23});
	r.Destroyed(13);
	r.Destroyed(23);
	KT1_CHECK(r.Slot(3).empty());
	w.restricted = {A};
	r.Created(UNIT, true);
	r.Pass(93, "t", w);
	KT1_CHECK(w.Take() == std::vector<std::string>{"23 0 100 1 R"});
	r.Destroyed(UNIT);                           // forgotten: a new unit of the id starts afresh
	w.tooltips[A] = "make a anew";
	r.Created(UNIT, true);
	r.Pass(103, "t", w);
	KT1_CHECK(w.Take() == std::vector<std::string>{"23 0 100 1 R"});
	w.restricted.clear();
	r.Pass(183, "t", w);
	KT1_CHECK(w.Take() == std::vector<std::string>{"23 0 100 0 make a anew"});
}
