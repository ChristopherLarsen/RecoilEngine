/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core: where a teleport pad's units land (TeleportPad.h).
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Abilities/TeleportPad.h"

#include <algorithm>

namespace KT1::Core::Abilities {

std::vector<PadLanding> PadLandings(std::vector<PadUnit> units, float x, float z, const std::function<bool(int32_t, float, float)>& free) {
	const auto far = [](const PadUnit& u) { return u.dx * u.dx + u.dz * u.dz; };
	std::sort(units.begin(), units.end(), [&](const PadUnit& a, const PadUnit& b) { return far(a) != far(b) ? far(a) < far(b) : a.id < b.id; });
	struct Taken { PadUnit unit; float x, z; };
	std::vector<Taken> taken;
	std::vector<PadLanding> out;
	for (const PadUnit& u : units) {
		const auto apart = [&](float px, float pz) {
			for (const Taken& t : taken) {
				const float ox = u.dx - t.unit.dx, oz = u.dz - t.unit.dz, nx = px - t.x, nz = pz - t.z;
				const float both = u.reach + t.unit.reach, least = std::min(both * both, ox * ox + oz * oz);
				if (nx * nx + nz * nz < least - 0.01f) return false;   // DESIGN: the rounding of the map's far side is no overlap
			}
			return true;
		};
		const Landing l = FindLanding(x + u.dx, z + u.dz, [&](float px, float pz) { return apart(px, pz) && free(u.id, px, pz); });
		if (!l.found) continue;
		taken.push_back({u, l.x, l.z});
		out.push_back({u.id, l.x, l.z});
	}
	return out;
}

} // namespace KT1::Core::Abilities
