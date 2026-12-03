/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core: native passes that run at a Lua gadget layer (LUA-FREE H07). No engine include.
//
// A native rule that reads state Lua gadgets write in the same step must run where its Lua original ran: between the
// gadgets, at the original's layer (docs/engine/LUA-FREE-RUN-ORDER.md). Calling it from the original's own gadget works
// until that gadget is deleted. Instead a rule registers a pass here with the original's layer and a name that sorts it
// among the gadgets of that layer, and the game's gadget handler gives each pass a place of its own in the gadget list
// (code/LuaRules/main.lua, kt1_passes): the handler's own sort (layer, then name) then calls it in its Lua place.
//
// Names: a pass's name is compared with the gadget names of its layer (their GetInfo().name), so it is chosen to sort just
// after the gadget whose place it takes: the gadget's name extended ("Orders" -> "Orders +native"), since a name sorts right
// after its own prefix. Names are unique; the list is in the handler's order. The handler sorts by its order list between
// layer and name; in synced LuaRules every active gadget has the same order value (12345), and the passes get it too.
//
// Call-ins (ORDERS 2026-11-29): a pass lists the gadget call-ins its gadget defines; none means GameFrame alone. Each call-in
// of a pass is called where the handler calls that call-in for a gadget of its place: the handler calls every call-in in
// one order, layer then name (its lists are stored and walked in reverse, base gadgets.lua), and an Allow* call-in
// (AllowCommand and the rest) stops at the first false, so the pass answers where the Lua original did (H07-CALLIN).

#ifndef KT1_CORE_REGISTRY_LUALAYERS_H
#define KT1_CORE_REGISTRY_LUALAYERS_H

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::Registry {

struct LayerPass {
	std::string name;     // sorts it among the gadgets of its layer; unique
	double layer = 0;      // the gadget layer of the Lua original; KT1 lint: allow double (a Lua number: a float could tie layers Lua orders)
	int32_t id = -1;      // the host's handle for the pass (the rule's own index); -1: none
	std::vector<std::string> callins;   // the gadget call-ins the pass defines; empty: GameFrame
	std::vector<int32_t> shots, blasts; // the weapon defs whose projectiles and explosions it watches
};

// the gadget handler's order (base content gadgets.lua Initialize): ascending layer, then name
inline bool LayerBefore(double la, const std::string& na, double lb, const std::string& nb) {   // KT1 lint: allow double a gadget layer is a Lua number (double), compared as the handler compares it; no sim maths
	return la != lb ? la < lb : na < nb;
}

class LayerPasses {
public:
	// false when the name is taken or empty: a second pass of that name is refused, the first stays
	bool Add(const std::string& name, double layer, int32_t id, std::vector<std::string> callins = {},
		std::vector<int32_t> shots = {}, std::vector<int32_t> blasts = {}) {   // KT1 lint: allow double a gadget layer is a Lua number (double), compared as the handler compares it; no sim maths
		if (name.empty() || Find(name) != nullptr) return false;
		passes.push_back({name, layer, id, std::move(callins), std::move(shots), std::move(blasts)});
		std::sort(passes.begin(), passes.end(), [](const LayerPass& a, const LayerPass& b) {
			return LayerBefore(a.layer, a.name, b.layer, b.name);
		});
		return true;
	}
	const LayerPass* Find(const std::string& name) const {
		for (const LayerPass& p : passes) if (p.name == name) return &p;
		return nullptr;
	}
	const std::vector<LayerPass>& All() const { return passes; }   // in the handler's order
	void Clear() { passes.clear(); }

private:
	std::vector<LayerPass> passes;
};

// where a pass runs among gadgets (name, layer) given in any order: the index of the first gadget it runs before
// (gadgets.size() when it runs last). What the engine case checks against the handler's real list.
struct Gadget { std::string name; double layer = 0; };   // KT1 lint: allow double a gadget layer is a Lua number (double), compared as the handler compares it; no sim maths
inline size_t PlaceAmong(const LayerPass& p, const std::vector<Gadget>& gadgets) {
	std::vector<Gadget> g = gadgets;
	std::sort(g.begin(), g.end(), [](const Gadget& a, const Gadget& b) { return LayerBefore(a.layer, a.name, b.layer, b.name); });
	size_t i = 0;
	while (i < g.size() && LayerBefore(g[i].layer, g[i].name, p.layer, p.name)) ++i;
	return i;
}

} // namespace KT1::Core::Registry

#endif
