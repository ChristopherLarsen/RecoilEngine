/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: coordinated attacks (port 17-074; PARITY:faf-re CUnitCommand's coordinating orders and
// CUnitAttackTargetTask). Attack orders linked by a double click on a queued attack: a unit that reaches its order holds
// it, neither moving nor firing on it, until every other linked command has a unit that reached its own. No engine include.

#ifndef KT1_CORE_ORDERS_COORDINATEDATTACK_H
#define KT1_CORE_ORDERS_COORDINATEDATTACK_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

namespace KT1::Core::Orders {

struct LinkedOrder {                 // one unit's copy of a command, by its queue tag
	int32_t unit = -1;
	uint32_t tag = 0;
	bool operator==(const LinkedOrder&) const = default;
};
struct LinkedCommand {               // one order as it was given: every unit that has it
	bool started = false;            // one of its units has reached it
	std::vector<LinkedOrder> orders;
};
using LinkedGroup = std::vector<LinkedCommand>;

class CoordinatedAttacks {
public:
	bool Empty() const { return groups.empty(); }
	void Clear() { groups.clear(); }
	const std::vector<LinkedGroup>& Groups() const { return groups; }
	void Restore(std::vector<LinkedGroup> saved) { groups = std::move(saved); }
	bool Has(const LinkedOrder& order) const { return GroupOf(order) != groups.end(); }

	// `joining` is linked with the command `hovered` belongs to, and with everything that one is linked with already.
	// An order is in one group only: one of `joining` that is linked already is left out.
	void Link(const LinkedOrder& hovered, LinkedCommand hoveredCommand, LinkedCommand joining) {
		std::erase_if(joining.orders, [&](const LinkedOrder& o) { return Has(o); });
		if (joining.orders.empty()) return;
		const auto known = GroupOf(hovered);
		if (known != groups.end()) {
			groups[static_cast<size_t>(std::distance(groups.cbegin(), known))].push_back(std::move(joining));
			return;
		}
		std::erase_if(hoveredCommand.orders, [&](const LinkedOrder& o) { return Has(o); });
		if (hoveredCommand.orders.empty()) return;
		groups.push_back({std::move(hoveredCommand), std::move(joining)});
	}

	// A unit has reached this order. True: it holds. holds(order): the order is still in its living unit's queue; one
	// that is not, blocks nothing.
	template<typename Holds> bool Wait(const LinkedOrder& order, const Holds& holds) {
		const auto known = GroupOf(order);
		if (known == groups.end()) return false;
		const auto at = groups.begin() + std::distance(groups.cbegin(), known);
		for (LinkedCommand& c : *at) {
			if (std::find(c.orders.begin(), c.orders.end(), order) != c.orders.end()) c.started = true;
			std::erase_if(c.orders, [&](const LinkedOrder& o) { return !(o == order) && !holds(o); });
		}
		std::erase_if(*at, [](const LinkedCommand& c) { return c.orders.empty(); });
		if (std::any_of(at->begin(), at->end(), [](const LinkedCommand& c) { return !c.started; })) return true;
		groups.erase(at);            // all ready: nothing waits on it again
		return false;
	}

	void Forget(int32_t unit) {      // the unit is gone; its id may be used again
		for (LinkedGroup& g : groups) {
			for (LinkedCommand& c : g) std::erase_if(c.orders, [&](const LinkedOrder& o) { return o.unit == unit; });
			std::erase_if(g, [](const LinkedCommand& c) { return c.orders.empty(); });
		}
		std::erase_if(groups, [](const LinkedGroup& g) { return g.size() < 2; });   // DESIGN: one command alone waits on nothing
	}

private:
	std::vector<LinkedGroup>::const_iterator GroupOf(const LinkedOrder& order) const {
		return std::find_if(groups.begin(), groups.end(), [&](const LinkedGroup& g) {
			return std::any_of(g.begin(), g.end(), [&](const LinkedCommand& c) {
				return std::find(c.orders.begin(), c.orders.end(), order) != c.orders.end();
			});
		});
	}

	std::vector<LinkedGroup> groups;   // in the order they were linked
};

} // namespace KT1::Core::Orders

#endif
