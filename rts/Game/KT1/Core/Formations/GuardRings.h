/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core (LUA-FREE S15): group guard rings (REQ FRM-005 v1 R3) - gamedata/frm_guard.lua (BaseFootprint,
// Places) and the original's guard formation (FI = ai/CAiFormationInstance.cpp): who takes which place and how the places move.
// Pure; no engine include: the rule hands in the engine's synced cos and sin.
// FRM-001 v10: shields spread over the rings (GuardFormation's shield shares at the section-2 values).

#ifndef KT1_CORE_FORMATIONS_GUARD_RINGS_H
#define KT1_CORE_FORMATIONS_GUARD_RINGS_H

#include <cstdint>
#include <span>
#include <vector>

#include "FormationLayout.h"

namespace KT1::Core::Formations {

// frm_guard_values (G0-PFB guard table): P = { first_ring, ring_places, squeeze, spacing_extra }, map units;
// FRM-001 v10 shield shares (section 2)
struct GuardValues {
	// Q-FRM (owner): with no guard table in the data set the ring still runs, on the built values
	int32_t firstRing = 2;                       // PLACEHOLDER (Q-FRM: the built value)
	int32_t ringPlaces = 6;                      // PLACEHOLDER (Q-FRM: the built value)
	Num squeeze = static_cast<Num>(1.167);       // PLACEHOLDER (Q-FRM: the built value)
	Num spacingExtra = 2;                        // PLACEHOLDER (Q-FRM: the built value)
	Num shieldHalfShare = static_cast<Num>(0.193);
	Num shieldThirdShare = static_cast<Num>(0.133);
	Num shieldPoolOffset = static_cast<Num>(6.1);
	Num shieldStepEpsilon = static_cast<Num>(0.011);
};

// one place: { ring, distance (map units), angle (degrees, 0 = straight behind the unit, 90 = its +x side when it faces +z) }
struct RingPlace {
	int32_t ring = 0;
	Num distance = 0;
	Num angle = 0;
	bool operator==(const RingPlace&) const = default;
};

// frm_guard.lua M.BaseFootprint
Num BaseFootprint(std::span<const Num> footprints);
// frm_guard.lua M.Places: inner rings first, each in the script's own order: its last place is straight behind
void Places(std::span<const Num> footprints, const GuardValues& P, std::vector<RingPlace>& out);

// FRM-001 v10 (GuardFormation's shield shares): the place indices designated for shields, stepped evenly
// through each ring. The first ring (index 0) always qualifies for half its places; later rings qualify at
// shieldHalfShare (half) or shieldThirdShare (a third) of the unplaced pool, raised so no shield is left
// unpackable in the rings that remain.
void ShieldIndices(std::span<const RingPlace> places, int32_t shieldCount, const GuardValues& P, std::vector<int32_t>& out);
// a guard as the formation takes it: every living, built, mobile guard of the unit, engineers and aircraft too
struct GuardUnit {
	UnitId id = -1;
	Num x = 0, z = 0;
	Num footprint = 0;
	bool shield = false;
	Num headX = 0, headZ = 0;   // the way it faces
};
// one filled slot. across and behind: map units in the script's own shape; turn: how far it has eased round since the build, radians;
// x, z: its place in the world now, elmos
struct GuardSlot {
	UnitId unit = -1;
	Num across = 0, behind = 0, turn = 0, x = 0, z = 0;
	template<class A> void Walk(A& a) { a(unit, across, behind, turn, x, z); }
};
struct GuardForm {                   // one guarded unit's guard formation
	std::vector<int32_t> guards;     // ascending; another set: laid anew
	Num heading = 0;                 // the guarded unit's at the build, radians
	std::vector<GuardSlot> ground, air;   // laid out apart
	template<class A> void Walk(A& a) { a(guards, heading, ground, air); }
};
struct GuardTrig {                   // the engine's synced math
	Num (*cos)(Num) = nullptr;
	Num (*sin)(Num) = nullptr;
};
struct GuardedNow {
	Num x = 0, z = 0;
	Num heading = 0;
};
// PARITY:faf-re ai/CAiFormationInstance.cpp:3000-3170; lua.nx2 formations.lua:745-826: the slots of one layer, filled by slot order with the
// nearest guard of the slot's kind, shield or other, shape against shape (Assign). A guard left over has no slot
std::vector<GuardSlot> LayGuards(std::span<const GuardUnit> units, const GuardedNow& at, Num mu, const GuardValues& P, const GuardTrig& trig);
// PARITY:faf-re ai/CAiFormationInstance.cpp:1477-1486, 3870-3915: one update, ten a second. A slot stands at the guarded unit + its own offset -
// the filled slots' mean, so a lone guard's is the unit itself; it turns with the unit, the far ones slower, and trails it a little.
// The sign of the turn is not read: taken as with the unit
void MoveGuards(std::vector<GuardSlot>& slots, const GuardedNow& at, Num builtHeading, Num mu, const GuardTrig& trig);

} // namespace KT1::Core::Formations

#endif
