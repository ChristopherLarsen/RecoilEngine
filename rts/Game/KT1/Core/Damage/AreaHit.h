/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage core: which unit is taking its share of an area hit right now. The unit's pre-damage rules see an amount and a
// weapon, not how the damage got there; cargo hanging under a transport asks this. Engine-free.
// Set only round one unit's damage, inside one step: nothing to save.

#ifndef KT1_CORE_DAMAGE_AREAHIT_H
#define KT1_CORE_DAMAGE_AREAHIT_H

#include <cstdint>

namespace KT1::Core::Damage {

class AreaHit {
public:
	explicit AreaHit(int32_t unit, bool area = true): before(target) { target = area ? unit : NOBODY; }
	~AreaHit() { target = before; }   // a death inside the hit may have set off another area
	AreaHit(const AreaHit&) = delete;
	AreaHit& operator=(const AreaHit&) = delete;

	static bool On(int32_t unit) { return target == unit; }

private:
	static constexpr int32_t NOBODY = -1;
	static inline int32_t target = NOBODY;
	int32_t before;
};

// the narrowest blast is one elmo (CGameHelper::Explosion): a weapon without a damage area of its own
inline constexpr float BLAST_POINT = 1.0f;   // DESIGN

// PARITY: moho/sim/CDamage.cpp:850-900 takes every collision shape in reach and does not ask whether it is attached;
// lua/sim/Unit.lua:4643-4652 shields only what is in a carrier's storage. So an area hit reaches cargo hanging in the open, and a shot
// at the transport is the transport's alone (REQ CMB-020 v2 R1)
inline bool CargoTakes(bool stowed, bool area) { return area && !stowed; }

} // namespace KT1::Core::Damage

#endif // KT1_CORE_DAMAGE_AREAHIT_H
