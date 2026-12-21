/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core: what a teleport's arrival does to its surroundings (DS-000260). No engine include. PARITY-VALUES
#ifndef KT1_CORE_ABILITIES_TELEPORT_ARRIVAL_H
#define KT1_CORE_ABILITIES_TELEPORT_ARRIVAL_H

#include <cstdint>

namespace KT1::Core::Abilities {

constexpr float ARRIVAL_FELL_MU = 9;   // PARITY:faf the arrival's push fells the trees this far out, without other damage

// CMD-008 v5 R5: one blast in the ground's three dimensions. Shield bubbles of every army take it first and shelter who is
// under them; then every unit but the one arriving, and every wreck and prop, takes the full damage. At last the trees fall.
// World: Shield() -> a blast's handle, Units() and Features() -> ids the sphere reaches, Shelter(blast, unit) -> the damage
// left for the unit, Unit(id, damage), Feature(id), Fell()
template<class World>
void Arrive(int32_t self, float damage, World&& world) {
	if (damage > 0) {
		const int32_t blast = world.Shield();
		for (const int32_t id : world.Units()) {
			if (id == self) continue;
			const float left = world.Shelter(blast, id);
			if (left > 0) world.Unit(id, left);
		}
		for (const int32_t id : world.Features()) world.Feature(id);
	}
	world.Fell();
}

}

#endif
