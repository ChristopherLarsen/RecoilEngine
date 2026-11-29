/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderRules core (LUA-FREE S18b): which features an area reclaim order gathers (REQ ECO-019 v2 R3, and ord_edge.lua):
// props only, wrecks among them; never a tree; only a prop with mass strictly above the data set's minimum. A unit is not a
// feature and is never asked. The adapter gathers the facts; SortAreaFeatures (GuardLogic.h) orders what is gathered.
// No engine include.

#ifndef KT1_CORE_ORDER_RULES_AREA_SELECT_H
#define KT1_CORE_ORDER_RULES_AREA_SELECT_H

#include <string_view>

namespace KT1::Core::OrderRules {

// Names shared with the game, not tunables: the feature def's custom parameter that marks a tree, the text that marks it,
// and the minimum's name in Spring.KT1.OrderRules.Value (the game's eco.area_reclaim_prop_min_worth)
inline constexpr const char* TREE_PARAM = "is_tree";
inline constexpr std::string_view TREE_MARK = "1";
inline constexpr std::string_view AREA_MIN_WORTH = "area_reclaim_prop_min_worth";

struct AreaProp {
	bool reclaimable = false;
	bool tree = false;
	float massLeft = 0;   // DESIGN: a prop's worth is the mass left in it now (R3 does not say left or full; OUT-0049)
};

// With no minimum handed over (0) a prop without mass is still left out.
inline bool AreaGathers(const AreaProp& prop, float minWorth) {
	return prop.reclaimable && !prop.tree && prop.massLeft > minWorth;
}

} // namespace KT1::Core::OrderRules

#endif
