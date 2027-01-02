/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core: the teleport pad, a building that sends everything on its disc to one place. No engine include.
// DESIGN (the owner, 2027-01-02): ours; the original has none. It charges by the commander teleport's own formula (TeleportPay.h).
#ifndef KT1_CORE_ABILITIES_TELEPORT_PAD_H
#define KT1_CORE_ABILITIES_TELEPORT_PAD_H

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/Abilities/TeleportLanding.h"

namespace KT1::Core::Abilities {

constexpr std::array<float, 5> PAD_LIGHTS = {0.05f, 0.30f, 0.50f, 0.70f, 0.95f};   // DESIGN: the charge at which each light comes on
inline int32_t LightsOn(float charge) {
	int32_t n = 0;
	for (const float at : PAD_LIGHTS) n += charge >= at - DONE ? 1 : 0;
	return n;
}

// The transport space is a cylinder: the centre inside the disc's edge, the lowest point no more than `clear` over the disc's top.
// dx, dz: from the pad's centre; bottom: over the pad's own ground.
inline bool OnDisc(const Pad& p, float dx, float dz, float bottom) {
	return dx * dx + dz * dz <= p.radius * p.radius && bottom <= p.top + p.clear;
}

struct PadUnit {
	int32_t id = 0;
	float dx = 0, dz = 0;      // from the pad's centre
	float reach = 0;           // half its footprint's wider side
};
struct PadLanding { int32_t id = 0; float x = 0, z = 0; };

// Where each lands: its own offset from the asked place, so that the group keeps its formation; if it can not stand there or an earlier
// one is in its way, the first free spot around (FindLanding). The nearest to the centre choose first, then the lower id.
// A pair may stand as close as it stood on the pad, and never closer than both footprints otherwise. One without a spot is not in the answer.
std::vector<PadLanding> PadLandings(std::vector<PadUnit> units, float x, float z, const std::function<bool(int32_t, float, float)>& free);

} // namespace KT1::Core::Abilities

#endif
