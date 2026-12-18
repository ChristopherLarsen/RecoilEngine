/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 single-click hit priority between a factory and a unit under the same ray (GuiTraceRay). No engine include.
// Stock Recoil ranks a unit inside a factory above the factory. In the original (FAF 3840, factory pilot P5) a single
// click on a factory selects the factory while its unit is being built or still on the pad; a unit that has left the
// pad is picked as stock does.

#pragma once

namespace KT1::Core::HudSelect {

struct RayHit {
	float ingress = 0;   // ray distance to the selection volume's entry
	float egress = 0;    // and exit
	bool factory = false;
};

// Whether `next` takes the hit from `best` (nullptr: nothing hit yet). `held`: one of the pair is a factory and the
// other is being built by it or still on its pad (the factory's roll-off watch names it, Rolloff::Watching).
inline bool ClickReplaces(const RayHit* best, const RayHit& next, bool held) {
	if (best == nullptr) return true;
	if (held && best->factory != next.factory) return next.factory;   // F2: the factory wins its held unit
	// stock: "give units in a factory higher priority than the factory itself"
	if (next.factory) return best->factory ? next.ingress < best->ingress : next.egress < best->ingress;
	return best->factory ? next.ingress < best->egress : next.ingress < best->ingress;
}

} // namespace KT1::Core::HudSelect
