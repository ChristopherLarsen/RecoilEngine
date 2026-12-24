/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: aim points (port 06-072). PARITY: the original's unit blueprints list AI.TargetBones and a
// weapon aims at one of them picked at random, keeping to bones above or below the water to suit the weapon.
// Ours: a unit def's customParams.target_pieces (comma-separated piece names) is that list. As it gets a target
// (and, retarget_on_miss, after a miss) the weapon draws one of the pieces on its side of the water with the synced RNG.
// Engine-free: names are split here, heights come in from the adapter.

#ifndef KT1_CORE_PROJECTILES_AIMBONES_H
#define KT1_CORE_PROJECTILES_AIMBONES_H

#include <charconv>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::Projectiles {

// the piece names of a target_pieces value: comma-separated, spaces trimmed, empty entries dropped
inline std::vector<std::string> SplitAimPieces(std::string_view s) {
	std::vector<std::string> out;
	size_t i = 0;
	while (i <= s.size()) {
		size_t j = s.find(',', i);
		if (j == std::string_view::npos) j = s.size();
		std::string_view p = s.substr(i, j - i);
		while (!p.empty() && (p.front() == ' ' || p.front() == '\t')) p.remove_prefix(1);
		while (!p.empty() && (p.back() == ' ' || p.back() == '\t')) p.remove_suffix(1);
		if (!p.empty()) out.emplace_back(p);
		i = j + 1;
	}
	return out;
}

// an entry that is a point and no piece: "@x;y;z", each number the share of the model's extent from its origin on
// that side (x and z: -1 the min face, 1 the max face; y: 0 the origin, 1 the top), so it follows a rescaled model.
// false: not a point, or malformed (the entry is then looked up as a piece name and matches none)
inline bool ParseAimPoint(std::string_view s, float (&out)[3]) {
	if (s.empty() || s.front() != '@') return false;
	const char* p = s.data() + 1;
	const char* const end = s.data() + s.size();
	for (int i = 0; i < 3; ++i) {
		const auto [q, ec] = std::from_chars(p, end, out[i]);
		if (ec != std::errc() || !(out[i] >= -1.0f && out[i] <= 1.0f)) return false;
		if (i == 2) return q == end;
		if (q == end || *q != ';') return false;
		p = q + 1;
	}
	return false;
}

// a share on one axis in model units, between the model's min and max on that axis
inline float AimPointAxis(float share, float mins, float maxs) { return share >= 0.0f ? share * maxs : -share * mins; }

// whether a piece at world height y suits the weapon: a water weapon keeps to pieces below the surface (y < 0),
// any other weapon to pieces at or above it
inline bool AimPieceSuits(float y, bool waterWeapon) { return waterWeapon ? (y < 0.0f) : (y >= 0.0f); }

// pick among the pieces (their world heights) that suit the weapon; rnd is one synced draw. Returns the position in
// ys, or -1 when none suits (the weapon keeps the stock aim point)
inline int PickAimPiece(std::span<const float> ys, bool waterWeapon, uint32_t rnd) {
	int n = 0;
	for (float y : ys) n += AimPieceSuits(y, waterWeapon) ? 1 : 0;
	if (n == 0) return -1;
	int k = static_cast<int>(rnd % static_cast<uint32_t>(n));
	for (int i = 0; i < static_cast<int>(ys.size()); ++i) {
		if (!AimPieceSuits(ys[i], waterWeapon)) continue;
		if (k-- == 0) return i;
	}
	return -1;
}

} // namespace KT1::Core::Projectiles

#endif
