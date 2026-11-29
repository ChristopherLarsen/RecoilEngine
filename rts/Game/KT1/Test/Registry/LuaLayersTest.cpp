/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core tests (LUA-FREE H07): native passes take their Lua original's place among the gadgets.

#include "Game/KT1/Core/Registry/LuaLayers.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Registry;

// a slice of the game's synced gadget list (docs/engine/LUA-FREE-RUN-ORDER.md), out of order on purpose
const std::vector<Gadget> GADGETS = {
	{"Command gun", 0}, {"Intel coverage", -5}, {"Orders", 0}, {"Space staging", -1}, {"Hull turn", 10},
	{"Damage", -10}, {"Economy", 1000}, {"Crush", 0},
};

std::vector<std::string> Sorted(const std::vector<Gadget>& gs) {
	std::vector<Gadget> g = gs;
	std::sort(g.begin(), g.end(), [](const Gadget& a, const Gadget& b) { return LayerBefore(a.layer, a.name, b.layer, b.name); });
	std::vector<std::string> out;
	for (const Gadget& x : g) out.push_back(x.name);
	return out;
}

} // namespace

KT1_CASE("REG-LAYER-ORDER", "passes are listed as the gadget handler calls them: layer, then name") {
	LayerPasses p;
	KT1_CHECK(p.Add("Orders +native", 0, 1));
	KT1_CHECK(p.Add("Fuel +native", -1, 2));
	KT1_CHECK(p.Add("Hull turn +native", 10, 3));
	KT1_CHECK(p.Add("Amove +native", 0, 4));
	const auto& all = p.All();
	KT1_CHECK(all.size() == 4);
	KT1_CHECK(all.size() == 4 && all[0].name == "Fuel +native" && all[1].name == "Amove +native" && all[2].name == "Orders +native"
		&& all[3].name == "Hull turn +native");
}

KT1_CASE("REG-LAYER-PLACE", "a pass named after a gadget runs right after it, before the next gadget of the layer") {
	LayerPass orders{"Orders +native", 0, 1};
	const std::vector<std::string> list = Sorted(GADGETS);
	const size_t at = PlaceAmong(orders, GADGETS);
	KT1_CHECK(at > 0 && at < list.size());
	KT1_CHECK(at > 0 && list[at - 1] == "Orders");                  // after the gadget whose place it takes
	KT1_CHECK(at < list.size() && list[at] == "Hull turn");          // and before the next layer: nothing of layer 0 sorts after it
	LayerPass crush{"Crush +native", 0, 2};                          // a name that extends a gadget's sorts right after it
	const size_t c = PlaceAmong(crush, GADGETS);
	KT1_CHECK(c > 0 && c < list.size() && list[c - 1] == "Crush" && list[c] == "Orders");
	KT1_CHECK(PlaceAmong({"x", 2000, 3}, GADGETS) == list.size());   // past every layer: last
	KT1_CHECK(PlaceAmong({"x", -100, 4}, GADGETS) == 0);             // below every layer: first
}

KT1_CASE("REG-LAYER-NAMES", "a taken or empty name is refused and the first pass of the name stays") {
	LayerPasses p;
	KT1_CHECK(p.Add("Orders +native", 0, 1));
	KT1_CHECK(!p.Add("Orders +native", 5, 2));
	KT1_CHECK(!p.Add("", 0, 3));
	KT1_CHECK(p.All().size() == 1 && p.Find("Orders +native") != nullptr && p.Find("Orders +native")->id == 1);
}

KT1_CASE("REG-LAYER-CALLINS", "a pass keeps the call-ins it lists, in order; none listed means GameFrame alone (empty)") {
	LayerPasses p;
	KT1_CHECK(p.Add("Orders +native", 0, 1, {"AllowCommand", "AllowUnitBuildStep"}));
	KT1_CHECK(p.Add("Intel coverage +native", -5, 2));
	const LayerPass* o = p.Find("Orders +native");
	KT1_CHECK(o != nullptr && o->callins.size() == 2 && o->callins[0] == "AllowCommand" && o->callins[1] == "AllowUnitBuildStep");
	KT1_CHECK(p.Find("Intel coverage +native")->callins.empty());
	KT1_CHECK(p.All()[0].name == "Intel coverage +native");   // sorting carries the call-ins with their pass
	KT1_CHECK(p.All()[1].callins.size() == 2);
}
