/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The carried units the player marked in the selection panel, and the orders a ground click then gives. No engine include.
// PARITY:UI20 lua/ui/game/construction.lua:1493-1504, 2437-2444, 2527; faf-re CWldSession.cpp:7740-7800, 9921-9941: a click on a
// carried unit marks it, or takes the mark away, and arms the unload; the next ground click puts the marked units down there and
// nothing else; without a mark left the order ends; another selection forgets them.

#ifndef KT1_CORE_HUD_SELECT_CARRIED_MARKS_H
#define KT1_CORE_HUD_SELECT_CARRIED_MARKS_H

#include <algorithm>
#include <set>
#include <vector>

namespace KT1::Core::HudSelect {

struct Aboard {
	int carrier = 0, unit = 0;
	bool operator==(const Aboard&) const = default;
};
struct SetDown {
	int carrier = 0, unit = 0;
	bool queued = false;     // behind the carrier's other orders
};

class CarriedMarks {
public:
	bool Empty() const { return units.empty(); }
	bool Has(int unit) const { return units.contains(unit); }
	void Clear() { units.clear(); }
	void Toggle(int unit) { if (units.erase(unit) == 0) units.insert(unit); }
	// units that left their carrier, or died, are marked no more
	void Keep(const std::vector<Aboard>& list) {
		std::erase_if(units, [&](int u) { return std::none_of(list.begin(), list.end(), [u](const Aboard& a) { return a.unit == u; }); });
	}
	// one order a marked unit, in the list's order; a carrier's first replaces its queue unless the player queues. A carrier without a
	// marked unit gets none
	std::vector<SetDown> Orders(const std::vector<Aboard>& list, bool queue) const {
		std::vector<SetDown> out;
		std::set<int> begun;
		for (const auto& a: list) if (Has(a.unit)) out.push_back({a.carrier, a.unit, !begun.insert(a.carrier).second || queue});
		return out;
	}
private:
	std::set<int> units;
};

} // namespace KT1::Core::HudSelect

#endif
