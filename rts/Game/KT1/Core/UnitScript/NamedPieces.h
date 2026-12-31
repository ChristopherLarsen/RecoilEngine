/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: named model pieces for cargo, docks, the launcher muzzle and bay doors. A model may name
// attach_point_01.., dock_01.., muzzle_launcher, bay_door_l/r; one without them keeps the old behaviour (the caller
// falls back). placeholder_* pieces are never chosen, moved or animated (owner). No engine include.

#ifndef KT1_CORE_UNITSCRIPT_NAMEDPIECES_H
#define KT1_CORE_UNITSCRIPT_NAMEDPIECES_H

#include <array>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::UnitScript {

constexpr float BAY_DOOR_ANGLE = 1.5707964f;   // DESIGN: doors swing 90 degrees open
constexpr float BAY_DOOR_SPEED = 3.1415927f;   // DESIGN: 180 degrees a second

// Two mounts that share weapon 1 and turn together: the Wolf's shoulders, and the ball turrets of two T1 anti-air tanks.
// An older model without the whole pair keeps its one turning mount.
struct DeputyCannons {
	int yaw = -1, barrel = -1, muzzle = -1;
	bool Active() const { return yaw >= 0; }
};

template<class Find>
DeputyCannons FindDeputyCannons(std::string_view unit, std::size_t weapons, Find find) {
	const bool balls = unit == "t1_land_aa_y" || unit == "t1_land_aa_z";
	if ((unit != "t3_land_deputy_a" && !balls) || weapons != 1) return {};
	if (find("turret1") < 0 || find("barrel1") < 0 || find("muzzle1") < 0) return {};
	const DeputyCannons other{find("turret2"), find(balls ? "barrel1b" : "barrel2"), find(balls ? "muzzle1b" : "muzzle2")};
	if (other.yaw < 0 || other.barrel < 0 || other.muzzle < 0) return {};
	return other;
}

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

// Transport points by rider class (PARITY: the original's transport attach lists, read for reference). attach_point_NN take
// a small rider; attach_point_med_NN and attach_point_lrg_NN a medium or large one, which also covers the small points
// nearest it. A point is free for a rider when nothing it would cover is covered already.
struct AttachSpot { int piece = -1; float x = 0, y = 0, z = 0; };
using AttachSpots = std::array<std::vector<AttachSpot>, 3>;   // small, medium, large
constexpr std::array<int, 3> ATTACH_COVER{1, 2, 4};           // PARITY: blueprint Class2AttachSize 2, Class3AttachSize 4

// the small points (indices) that spot i of class `size` covers
inline std::vector<int> CoveredSmall(const AttachSpots& s, int size, std::size_t i) {
	std::vector<int> out;
	if (size == 0) { out.push_back(static_cast<int>(i)); return out; }
	const AttachSpot& at = s[size][i];
	std::vector<bool> taken(s[0].size(), false);
	while (static_cast<int>(out.size()) < ATTACH_COVER[size] && out.size() < s[0].size()) {
		int best = -1;
		float bestD = 0.0f;
		for (std::size_t k = 0; k < s[0].size(); ++k) {
			const float dx = s[0][k].x - at.x, dy = s[0][k].y - at.y, dz = s[0][k].z - at.z;
			const float d = dx * dx + dy * dy + dz * dz;
			if (!taken[k] && (best < 0 || d < bestD)) { best = static_cast<int>(k); bestD = d; }   // ties: the lower number
		}
		taken[best] = true;
		out.push_back(best);
	}
	return out;
}

// the piece for a rider of class `size` (0, 1, 2) beside the riders on the pieces `used`; -1: none left. A model without
// points of that class gives its first free small point, as before.
inline int PickAttachPoint(const AttachSpots& s, int size, const std::vector<int>& used) {
	std::vector<int> small;
	for (const AttachSpot& p : s[0]) small.push_back(p.piece);
	if (size <= 0 || size > 2) size = 0;
	if (size > 0 && s[size].empty()) return FreeAttachPoint(small, used);
	std::vector<bool> covered(s[0].size(), false);
	for (const int u : used)
		for (int k = 0; k < 3; ++k)
			for (std::size_t i = 0; i < s[k].size(); ++i)
				if (s[k][i].piece == u)
					for (const int c : CoveredSmall(s, k, i)) covered[c] = true;
	const auto isUsed = [&used](int piece) {
		for (const int u : used) if (u == piece) return true;
		return false;
	};
	// PARITY:faf-re ai/CAiTransportImpl.cpp:1395-1402 the first of its list that is free. The larger riders of a load have theirs before it
	// (CKT1UnitScript::QueryTransport)
	for (std::size_t i = 0; i < s[size].size(); ++i) {
		if (isUsed(s[size][i].piece)) continue;
		const std::vector<int> mine = CoveredSmall(s, size, i);
		bool free = true;
		for (const int c : mine) free = free && !covered[c];
		if (free) return s[size][i].piece;
	}
	for (const AttachSpot& p : s[size]) if (!isUsed(p.piece)) return p.piece;   // DESIGN: the room counters let it aboard
	return -1;
}

} // namespace KT1::Core::UnitScript

#endif
