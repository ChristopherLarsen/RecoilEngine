/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Port 10-013, 10-014: where the pieces of a ring go around a structure. Offsets are from the structure's centre, elmos;
// a half size is half a footprint's width (x) or depth (z).
#pragma once
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::Input {

enum class Ring {
	Sides,       // one piece against the middle of each side
	Corners,     // inner fabricators between the storage sites
	Second,      // eight pieces round the Sides ones: one at each corner, one beyond each side's piece
	Perimeter,   // pieces edge to edge along all four sides
};

// Successive Shift-assists on a T3 extractor, or a T2 upgrading
// to T3, build the fabricator ring after the storages.
struct CapTaps {
	int last = -1, count = 0;
	void Press(int target) {
		count = target != last ? 1 : count < 3 ? count + 1 : 3;
		last = target;
	}
	// The first assist on an upgrade belongs to the upgrade itself.
	bool BasicRing(int tier, bool upgrading, bool shift) const {
		return tier == 3 || (tier == 2 && !upgrading) ||
			((tier == 1 || tier == 2) && upgrading && shift && count >= 2);
	}
	bool Fabricators(int tier, bool upgrading, bool shift, std::string_view setting) const {
		if (!shift || setting == "off") return false;
		return (tier == 2 && upgrading && count >= 3) || (tier == 3 && count >= 2);
	}
};

// UI-195: the ring shortcuts. A quick second storage press on an extractor asks for the fabricator ring instead; any other
// quick repeat on the same structure does nothing. An ignored extractor press still restarts its wait.
enum class RingKind { Storages, Fabricators, Power };
class RingPresses {
public:
	std::optional<RingKind> Press(int target, RingKind asked, bool extractor, int frame, float framesPerSecond) {
		constexpr int PER_SECOND = 2;      // PARITY: a repeat is a press less than half a second after the last
		auto& last = at[target];
		const auto quick = [&](RingKind kind) {
			const auto it = last.find(kind);
			return it != last.end() && static_cast<float>((frame - it->second) * PER_SECOND) < framesPerSecond;
		};
		auto kind = asked;
		bool repeat = quick(asked);
		if (extractor && asked == RingKind::Storages && repeat) {
			last[asked] = frame;
			kind = RingKind::Fabricators;
			repeat = quick(kind);
		}
		if (!repeat || extractor) last[kind] = frame;
		return repeat ? std::nullopt : std::optional(kind);
	}
private:
	std::map<int, std::map<RingKind, int>> at;   // the last press per structure and ring
};

struct Half { float x = 0, z = 0; };

inline std::vector<std::pair<float, float>> RingSpots(Ring ring, Half target, Half piece) {
	const float x = target.x + piece.x, z = target.z + piece.z;
	if (ring == Ring::Sides) return {{0, -z}, {x, 0}, {0, z}, {-x, 0}};
	if (ring == Ring::Corners) return {{-x, -z}, {x, -z}, {x, z}, {-x, z}};
	if (ring == Ring::Second) {
		const float fx = x + 2 * piece.x, fz = z + 2 * piece.z;
		return {{-x, -z}, {0, -fz}, {x, -z}, {fx, 0}, {x, z}, {0, fz}, {-x, z}, {-fx, 0}};
	}
	std::vector<std::pair<float, float>> spots;
	if (piece.x <= 0 || piece.z <= 0) return spots;
	// clockwise from the north west, so the builder walks round once
	for (float at = piece.x - target.x; at - piece.x < target.x; at += 2 * piece.x) spots.emplace_back(at, -z);
	for (float at = piece.z - target.z; at - piece.z < target.z; at += 2 * piece.z) spots.emplace_back(x, at);
	for (float at = target.x - piece.x; at + piece.x > -target.x; at -= 2 * piece.x) spots.emplace_back(at, z);
	for (float at = target.z - piece.z; at + piece.z > -target.z; at -= 2 * piece.z) spots.emplace_back(-x, at);
	return spots;
}

} // namespace KT1::Core::Input
