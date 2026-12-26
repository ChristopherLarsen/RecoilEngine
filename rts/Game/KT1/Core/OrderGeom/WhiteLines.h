/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core OrderGeom: order lines handed to the ribbon draw as white ribbons (bug 27, owner 2026-12-26: "I don't like these thin
// white lines for pathing. Make a white ribbon"), engine-free. A HUD system that once drew a thin GL line from a unit to where
// its order takes it (a builder to its job: UI/HudBuildSites) lists the segment here each frame it draws; the ribbon draw
// (Draw/OrderLines/RibbonPreviewDraw.cpp RallyFrame) turns each into a white ribbon with grey edges. A list not renewed for
// STALE drawn frames is dropped, so a system that stops drawing leaves no line behind.
//
// Written by the HUD panels, read by the ribbon draw; one per process.

#ifndef KT1_CORE_ORDERGEOM_WHITE_LINES_H
#define KT1_CORE_ORDERGEOM_WHITE_LINES_H

#include <vector>

namespace KT1 {
namespace Core {
namespace OrderGeom {

class WhiteLines {
public:
	static constexpr int STALE = 3;      // DESIGN: drawn frames a list outlives its last renewal
	static constexpr int MAX = 256;      // DESIGN: segments a frame
	struct Segment { float ax = 0, az = 0, bx = 0, bz = 0, alpha = 1.0f; };

	void Begin() { next.clear(); }
	void Add(float ax, float az, float bx, float bz, float alpha) {
		if (static_cast<int>(next.size()) < MAX) next.push_back({ax, az, bx, bz, alpha});
	}
	void End() { shown.swap(next); age = 0; }
	// the drawn frame's read: the last list, or nothing once it is stale
	const std::vector<Segment>& Frame() {
		if (age < STALE) age += 1;
		else shown.clear();
		return shown;
	}

private:
	std::vector<Segment> next, shown;
	int age = STALE;
};

inline WhiteLines& TheWhiteLines() { static WhiteLines one; return one; }

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
