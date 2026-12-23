/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core tests: a rule found through the name index is the one the old walk over every rule found.

#include <algorithm>
#include <cctype>
#include <memory>
#include <string>
#include <vector>

#include "Game/KT1/Core/Registry/NameIndex.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using Index = KT1::Core::Registry::NameIndex<const std::string>;

std::string Lower(std::string s) {
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return s;
}

struct Rules {
	std::vector<std::unique_ptr<std::string>> keys;   // as the registry: the lower-case names, in run order
	Index index;
	void Add(const char* name) {
		keys.push_back(std::make_unique<std::string>(Lower(name)));
		index.Add(*keys.back(), keys.back().get());
	}
	const std::string* Walk(const std::string& name) const {   // what Registry::Find did
		for (const auto& k : keys)
			if (*k == Lower(name)) return k.get();
		return nullptr;
	}
};

} // namespace

KT1_CASE("REG-NAME-INDEX", "the index answers as the walk did: any case, a missing name, a name that is part of another, none") {
	Rules r;
	const std::vector<std::string> names = {"Census", "Intel", "IntelLos", "IntelFacts", "IntelCoverage", "IntelMemory", "Toggles", "Economy",
		"EcoFrame", "StillHide", "Orders", "UnitAnim", "Move", "A", "Ab", "Ba"};
	for (const std::string& n : names) r.Add(n.c_str());
	for (const std::string& n : names) {
		std::string upper = n;
		std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
		for (const std::string& asked : {n, Lower(n), upper}) {
			KT1_CHECK(r.index.Find(asked) != nullptr);
			KT1_CHECK(r.index.Find(asked) == r.Walk(asked));
		}
		for (const std::string& asked : {n + "x", n.substr(0, n.size() - 1), "x" + n, n + " "})
			KT1_CHECK(r.index.Find(asked) == r.Walk(asked));
	}
	KT1_CHECK(r.index.Find("") == nullptr);
	KT1_CHECK(r.index.Find("Intel[") == nullptr && r.index.Find("Intel{") == nullptr);   // only letters fold
}

KT1_CASE("REG-NAME-INDEX-CLEAR", "after a clear nothing is found, and the next match's rules are") {
	Rules r;
	r.Add("Intel");
	r.index.Clear();
	KT1_CHECK(r.index.Find("Intel") == nullptr);
	r.keys.clear();
	r.Add("Intel");
	KT1_CHECK(r.index.Find("intel") == r.keys.front().get());
}
