/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host: whether an object's model belongs on the minimap. Engine-free.

#ifndef KT1_CORE_DRAWHOST_MINIMAPMODEL_H
#define KT1_CORE_DRAWHOST_MINIMAPMODEL_H

namespace KT1::Core::DrawHost {

struct MinimapModelFacts {
	bool hidden = false;      // not drawn in the world: noDraw, or out of it (stored in a carrier, transported inside)
	bool noMinimap = false;   // a unit kept off the minimap by script
	bool inSight = true;      // the viewer sees it now
};

// DS-000087. PARITY: faf-re Mesh.cpp:5104-5110: the minimap's mesh pass skips every hidden instance, as the world's does
constexpr bool OnMinimap(const MinimapModelFacts& facts) { return !facts.hidden && !facts.noMinimap && facts.inSight; }

} // namespace KT1::Core::DrawHost

#endif
