/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core OrderGeom: the queued waypoint being dragged (bug 26), engine-free. While the left button holds a waypoint the order
// lines read every matching order as if it stood at the pointer, so the legs into and out of the point follow it each frame;
// the queues themselves change once, at the release (UI/Input/KT1InputQueue.cpp MoveWaypoint, DropRally, DropFerryPoint).
//
// PARITY:faf-re CWldSession.cpp:6002-6163 (ProcessCommandDrag): the original moves the command graph node to the mouse while
// dragging and issues the order once on release. Ours keeps the queues and substitutes the point at the draw's read.
//
// Written by the input panel, read by the ribbon draw, the move preview and the factory rally draw; one per process.

#ifndef KT1_CORE_ORDERGEOM_DRAG_PREVIEW_H
#define KT1_CORE_ORDERGEOM_DRAG_PREVIEW_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace KT1 {
namespace Core {
namespace OrderGeom {

class DragPreview {
public:
	static constexpr float SAME = 0.01f;     // DESIGN: elmos; the order's own floats, read back unchanged
	static constexpr float HOLD_S = 1.0f;    // DESIGN: seconds the dropped point is kept until the changed order is read back

	// what is dragged: an order (cmd) at a point (x, z), or on a unit or feature (target >= 0)
	struct Grab {
		int cmd = 0;
		float x = 0.0f, z = 0.0f;
		float target = -1.0f;
	};
	// a ferry route's point: index 0 the beacon, then the route's points, then its end
	struct FerryPlace { int beacon = 0; int index = 0; };
	// Own orders and the published rally can both belong to one mobile factory. A rally never advances on its own.
	struct Holder { int unit = 0; int index = -1; float x = 0, z = 0; bool rally = false; std::size_t later = 0; };

	// the press on a waypoint: holders, the own units and factories (rallies) whose lists hold the order; ferries, the beacons'
	// points that move with it
	void Begin(const Grab& g, std::vector<Holder> holders, std::vector<FerryPlace> ferries) {
		Touch();
		grab = g;
		std::sort(holders.begin(), holders.end(), [](const Holder& a, const Holder& b) { return a.unit < b.unit; });
		held = std::move(holders);
		owners.clear();
		for (const Holder& h : held) if (owners.empty() || owners.back() != h.unit) owners.push_back(h.unit);
		places = std::move(ferries);
		on = true;
		placed = false;
		hold = 0.0f;
	}
	// the pointer's ground point; the revision moves only when the point does
	void To(float x, float y, float z) {
		if (!on) return;
		if (placed && x == tx && y == ty && z == tz) return;
		tx = x; ty = y; tz = z;
		placed = true;
		Touch();
	}
	// the release: moved, the drop shows until the order reads back changed (or HOLD_S); else nothing more shows
	void Release(bool moved) {
		if (!on) return;
		if (!moved || !placed) { Clear(); return; }
		hold = HOLD_S;
	}
	void Age(float dt) {
		if (!on || hold <= 0.0f) return;
		hold -= dt;
		if (hold <= 0.0f) Clear();
	}
	void Clear() {
		if (!on) return;
		Touch();
		on = false;
		placed = false;
		hold = 0.0f;
	}

	bool Shown() const { return on && placed; }
	unsigned Revision() const { return revision; }
	// every unit whose lines read through this (the current and the last drag's): the ribbon cache rereads them on a revision
	const std::vector<int>& Units() const { return owners; }
	const std::vector<int>& LastUnits() const { return lastOwners; }
	bool Ferries() const { return !places.empty() || lastFerries; }

	// the unit's list as read for drawing: only the held visit moves to the pointer, and so does
	// an order the engine adds at that point itself (internal: the bit in options, as the patrol's leading fight). C has id,
	// nParams, params[] and options. True when one moved.
	template <typename C> bool Apply(int unit, std::vector<C>& cmds, int internalBit = 0, bool rally = false) const {
		if (!Shown()) return false;
		auto h = std::lower_bound(held.begin(), held.end(), unit, [](const Holder& a, int u) { return a.unit < u; });
		while (h != held.end() && h->unit == unit && h->rally != rally) ++h;
		if (h == held.end() || h->unit != unit) return false;
		const auto put = [&](C& c) {
			if (c.nParams < 3) c.nParams = 3;
			c.params[0] = tx; c.params[1] = ty; c.params[2] = tz;
		};
		// Draw reads have no command tags. Never move a new order merely because it occupies the old index.
		if (h->index >= 0) {
			const auto here = [&](const C& c) { return c.nParams >= 3 && Near(c.params[0], h->x) && Near(c.params[2], h->z); };
			const auto matches = [&](const C& c) { return c.id == grab.cmd && !(c.options & internalBit) && here(c); };
			C* hit = nullptr;
			if (h->later > 0) {
				// A product may complete its first A during the drag. Never transfer the preview onto its return visit.
				auto later = h->later;
				for (auto i = cmds.size(); i-- > 0;) {
					if (!matches(cmds[i]) || cmds[i].params[0] != h->x || cmds[i].params[2] != h->z) continue;
					if (later > 0) { --later; continue; }
					if (static_cast<int>(i) > h->index || (hold > 0.0f && static_cast<int>(i) != h->index)) return false;
					hit = &cmds[i];
					break;
				}
			} else if (h->index < static_cast<int>(cmds.size()) && matches(cmds[h->index])) hit = &cmds[h->index];
			else if (rally || hold > 0.0f) return false;   // never transfer a confirmed drop to a later visit
			else for (C& c: cmds) if (matches(c)) {   // a completed prefix can shift the slot
				if (hit != nullptr) return false;       // ambiguous repeat
				hit = &c;
			}
			if (hit == nullptr) return false;
			put(*hit);
			if (internalBit != 0) for (C& c: cmds) if ((c.options & internalBit) && here(c)) put(c);
			return true;
		}
		// Legacy callers without an index may preview only one matching player order.
		for (C& c : cmds) {
			if (c.options & internalBit) continue;
			bool hit = false;
			if (grab.target >= 0.0f) hit = c.id == grab.cmd && c.nParams == 1 && c.params[0] == grab.target;
			else if (c.nParams >= 3 && Near(c.params[0], grab.x) && Near(c.params[2], grab.z))
				hit = c.id == grab.cmd;
			if (!hit) continue;
			put(c);
			if (internalBit && grab.target < 0.0f) for (C& inner : cmds)
				if ((inner.options & internalBit) && inner.nParams >= 3 && Near(inner.params[0], grab.x) && Near(inner.params[2], grab.z)) put(inner);
			return true;
		}
		return false;
	}
	// a ferry beacon's point (see FerryPlace) as read for drawing; true when it moved to the pointer
	template <typename N> bool Ferry(int beacon, int index, N& x, N& z) const {
		if (!Shown()) return false;
		for (const FerryPlace& p : places) if (p.beacon == beacon && p.index == index) { x = tx; z = tz; return true; }
		return false;
	}

private:
	static bool Near(float a, float b) { return std::fabs(a - b) <= SAME; }
	void Touch() {
		++revision;
		lastOwners = owners;
		lastFerries = !places.empty();
	}

	Grab grab{};
	std::vector<Holder> held;
	std::vector<int> owners, lastOwners;
	std::vector<FerryPlace> places;
	bool lastFerries = false;
	float tx = 0.0f, ty = 0.0f, tz = 0.0f;
	float hold = 0.0f;
	unsigned revision = 0;
	bool on = false;
	bool placed = false;
};

// the process's one drag (the input panel writes it, the draw reads it)
inline DragPreview& TheDragPreview() {
	static DragPreview preview;
	return preview;
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
