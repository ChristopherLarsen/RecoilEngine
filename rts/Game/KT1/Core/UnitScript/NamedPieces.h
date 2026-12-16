/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: named model pieces for cargo, docks, the launcher muzzle and bay doors. A model may name
// attach_point_01.., dock_01.., muzzle_launcher, bay_door_l/r; one without them keeps the old behaviour (the caller
// falls back). placeholder_* pieces are never chosen, moved or animated (owner). No engine include.

#ifndef KT1_CORE_UNITSCRIPT_NAMEDPIECES_H
#define KT1_CORE_UNITSCRIPT_NAMEDPIECES_H

#include <cstdio>
#include <string>
#include <vector>

namespace KT1::Core::UnitScript {

constexpr float BAY_DOOR_ANGLE = 1.5707964f;   // DESIGN: doors swing 90 degrees open
constexpr float BAY_DOOR_SPEED = 3.1415927f;   // DESIGN: 180 degrees a second

struct BayPair { int left = -1, right = -1; float angle = BAY_DOOR_ANGLE; };

// 22-005: the split cargo doors pivot on the port (-X) and starboard rails.
// The clamp pair's left hinge is on +X. Preserve the original bay-door convention.
template<class Find>
BayPair FindBayDoors(Find find) {
	const BayPair bay{find("bay_door_l"), find("bay_door_r")};
	if (bay.left >= 0 || bay.right >= 0) return bay;
	const BayPair doors{find("cargo_l"), find("cargo_r"), -BAY_DOOR_ANGLE / 2};   // DESIGN: open 45 degrees
	if (doors.left >= 0 && doors.right >= 0) return doors;
	const BayPair clamps{find("clamp_l"), find("clamp_r"), BAY_DOOR_ANGLE / 3};   // DESIGN: spread 30 degrees
	if (clamps.left >= 0 && clamps.right >= 0) return clamps;
	return {};
}

inline std::string NumberedPiece(const char* prefix, int n) {   // 1-based, two digits: attach_point_01
	char buf[48];
	std::snprintf(buf, sizeof(buf), "%s_%02d", prefix, n);
	return buf;
}
inline std::string AttachPointName(int n) { return NumberedPiece("attach_point", n); }
inline std::string DockName(int n) { return NumberedPiece("dock", n); }   // n = slot index + 1

inline bool IsPlaceholder(const std::string& name) { return name.rfind("placeholder_", 0) == 0; }

// pieces prefix_01, prefix_02 ... up to the first missing one; find(name) gives the piece index or -1
template <class Find>
std::vector<int> NumberedList(const char* prefix, Find find) {
	std::vector<int> out;
	for (int n = 1;; ++n) {
		const int p = find(NumberedPiece(prefix, n));
		if (p < 0) break;
		out.push_back(p);
	}
	return out;
}

// the first attach point no carried unit holds; -1: none left (the caller keeps the old piece choice)
inline int FreeAttachPoint(const std::vector<int>& points, const std::vector<int>& used) {
	for (const int p : points) {
		bool taken = false;
		for (const int u : used) taken = taken || u == p;
		if (!taken) return p;
	}
	return -1;
}

} // namespace KT1::Core::UnitScript

#endif
