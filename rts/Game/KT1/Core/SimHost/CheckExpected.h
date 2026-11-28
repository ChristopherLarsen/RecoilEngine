/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 SimHost core: a system's intended differences between its Core and the Lua it replaces (the port process,
// LUA-FREE-PLAN 3.4: a difference too large for a small Lua fix is recorded, with its reason, and the proof expects it).
// No engine include. The engine check and the trace replay use one definition, written in Core/<System>:
//   void Expect(Core::SimHost::Expected& list) {
//       list.Add("front_class", "why, and the rule doc's entry", [](const Core::SimHost::Difference& d) {
//           return d.Has(d.native) && d.native[0] == 5.0f;
//       });
//   }
// A difference that a rule matches is counted for that rule and not in diffs; every rule's count is printed with the
// totals, 0 included (a rule that no longer matches is stale). A condition names exactly the difference it explains: a
// wide one hides port bugs. It excuses the matching values only: where an intended difference changes later state (a
// list's order, a timer), the values that follow still differ, and that Core needs an "as the Lua" setting to be proved.

#ifndef KT1_CHECK_EXPECTED_H
#define KT1_CHECK_EXPECTED_H

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::SimHost {

// One value on which the two sides do not agree. A side that gave no value under this key is empty.
struct Difference {
	std::string_view column;
	std::array<int32_t, 3> id{};
	std::span<const float> native;   // Core's
	std::span<const float> lua;

	static bool Has(std::span<const float> side) { return !side.empty(); }
};

class Expected {
public:
	using When = std::function<bool(const Difference&)>;

	void Add(std::string_view column, std::string_view reason, When when) {
		rules.push_back({std::string(column), std::string(reason), std::move(when), 0});
	}

	// true: intended, and counted for the first rule that says so
	bool Take(const Difference& d) {
		for (Rule& r : rules) {
			if (r.column != d.column || !r.when(d)) continue;
			++r.count;
			return true;
		}
		return false;
	}

	// fn("<who> expected <column> n=<count> reason: <reason>") for every rule, in the order added
	template<class F> void Lines(const std::string& who, F&& fn) const {
		for (const Rule& r : rules)
			fn(who + " expected " + r.column + " n=" + std::to_string(r.count) + " reason: " + r.reason);
	}

	bool Empty() const { return rules.empty(); }

private:
	struct Rule {
		std::string column, reason;
		When when;
		int64_t count;
	};
	std::vector<Rule> rules;
};

} // namespace KT1::Core::SimHost

#endif
