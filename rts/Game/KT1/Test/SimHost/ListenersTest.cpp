/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/SimHost/Listeners.h: the synchronous listeners' order, check mode, fakes, claims and nested calls.

#include "../KT1Test.h"

#include "Game/KT1/Core/SimHost/Listeners.h"

#include <functional>
#include <string>

using namespace KT1::Core::SimHost;

namespace {
	using Fn = std::function<bool()>;

	struct Run {
		ListenerChain<Fn> chain;
		WriteGate gate;
		CheckTally tally;
		std::string heard;

		void Add(const char* system, int order, bool check, bool seesFakes, bool claim) {
			chain.Add(order, system, {system, check, seesFakes, 0, [this, system, claim] {
				heard += std::string(system) + (gate.Allow(tally) ? "+w " : "-w ");
				return claim;
			}});
		}
		bool Tell(bool hidden = false) {
			heard.clear();
			return Hear(chain, gate, hidden, [](const auto& l) { return l.fn(); });
		}
	};
}

KT1_CASE("HOOKS-ORDER", "every listener hears, by order then name, and a claim stops nobody") {
	Run r;
	r.Add("Zed", 0, false, false, true);
	r.Add("Late", 5, false, false, false);
	r.Add("Able", 0, false, false, false);
	KT1_CHECK(r.Tell());
	KT1_CHECK_EQ(r.heard, std::string("Able+w Zed+w Late+w "));
}

KT1_CASE("HOOKS-CHECK", "a check listener writes nothing and its claim does not count") {
	Run r;
	r.Add("Shadow", 0, true, false, true);
	KT1_CHECK(!r.Tell());
	KT1_CHECK_EQ(r.heard, std::string("Shadow-w "));
	r.Add("Live", 1, false, false, true);
	KT1_CHECK(r.Tell());
	KT1_CHECK_EQ(r.heard, std::string("Shadow-w Live+w "));
}

KT1_CASE("HOOKS-FAKES", "a hidden call-in reaches only the listeners that see fakes") {
	Run r;
	r.Add("Blind", 0, false, false, true);
	r.Add("Intel", 1, false, true, false);
	KT1_CHECK(!r.Tell(true));
	KT1_CHECK_EQ(r.heard, std::string("Intel+w "));
}

KT1_CASE("HOOKS-NESTED", "an event raised inside a listener is heard inside it, and the outer system's gate comes back") {
	ListenerChain<Fn> inner, outer;
	WriteGate gate;
	CheckTally tally;
	std::string heard;
	inner.Add(0, "Real", {"Real", false, false, 0, [&] {
		heard += gate.Allow(tally) ? "inner+w " : "inner-w ";
		return false;
	}});
	outer.Add(0, "Shadow", {"Shadow", true, false, 0, [&] {
		Hear(inner, gate, false, [](const auto& l) { return l.fn(); });
		heard += gate.Allow(tally) ? "outer+w " : "outer-w ";
		return false;
	}});
	Hear(outer, gate, false, [](const auto& l) { return l.fn(); });
	KT1_CHECK_EQ(heard, std::string("inner+w outer-w "));
}
