/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core tests: an entry kept by a caller is the one a lookup by name finds, over every build of the table.

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "Game/KT1/Core/Registry/KeptEntry.h"
#include "Game/KT1/Core/Registry/NameIndex.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::Registry::KeptEntry;

// as KT1::Registry: built in one go, emptied by Reset; `build` is 0 while it is not whole
struct Table {
	std::vector<std::unique_ptr<std::string>> rules;
	KT1::Core::Registry::NameIndex<std::string> byName;
	uint32_t build = 0, builds = 0;
	std::atomic<int> asked{0};
	void Add(const char* name) {
		rules.push_back(std::make_unique<std::string>(name));
		byName.Add(*rules.back(), rules.back().get());
	}
	void Built() { build = ++builds; }
	void Reset() {
		build = 0;
		byName.Clear();
		rules.clear();
	}
	std::string* Find(const char* name) { ++asked; return byName.Find(name); }
	std::string* Get(const KeptEntry<std::string>& kept) { return kept.Get(build, [this](const char* name) { return Find(name); }); }
};

} // namespace

KT1_CASE("REG-KEPT", "a kept rule is the one its name finds, looked up once a build; a missing one is none, also looked up once") {
	static constinit KeptEntry<std::string> toggles{"Toggles"}, missing{"Missing"};
	Table t;
	t.Add("economy");
	t.Add("toggles");
	t.Built();
	for (int i = 0; i < 100; ++i) {
		KT1_CHECK(t.Get(toggles) == t.rules[1].get());
		KT1_CHECK(t.Get(missing) == nullptr);
	}
	KT1_CHECK(t.asked == 2);
}

KT1_CASE("REG-KEPT-REBUILD", "after a reset the old rule is not answered: none while the table is empty or half made, then the new one") {
	static constinit KeptEntry<std::string> economy{"Economy"};
	Table t;
	KT1_CHECK(t.Get(economy) == nullptr);   // asked before the first build: not kept
	for (int game = 0; game < 3; ++game) {
		KT1_CHECK(t.Get(economy) == nullptr);
		t.Add("toggles");
		KT1_CHECK(t.Get(economy) == nullptr);   // a rule that asks while the rules are made
		t.Add("economy");
		KT1_CHECK(t.Get(economy) == t.rules[1].get());
		t.Built();
		KT1_CHECK(t.Get(economy) == t.rules[1].get());
		KT1_CHECK(t.Get(economy) == t.Find("Economy"));
		t.Reset();
	}
}

KT1_CASE("REG-KEPT-THREADS", "threads that ask at once all get the rule, on the first ask of a build too") {
	static constinit KeptEntry<std::string> intel{"Intel"};
	Table t;
	std::atomic<int> wrong{0};
	for (int game = 0; game < 50; ++game) {
		t.Add("intel");
		t.Built();
		std::vector<std::thread> threads;
		for (int i = 0; i < 4; ++i)
			threads.emplace_back([&] {
				for (int k = 0; k < 200; ++k)
					if (t.Get(intel) != t.rules[0].get()) ++wrong;
			});
		for (std::thread& thread : threads) thread.join();
		t.Reset();
	}
	KT1_CHECK(wrong == 0);
}
