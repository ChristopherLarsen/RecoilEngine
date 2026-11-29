/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core (LUA-FREE S15): group guard rings (REQ FRM-005 v1 R3) - gamedata/frm_guard.lua (BaseFootprint,
// Places) and the place choice of LuaRules/Gadgets/frm_guard_rings.lua GameFrame. Pure; no engine include, no trig:
// the rule hands in cos and sin of each place's angle (math.rad then math.cos / math.sin, the engine's synced math).
// Not here: R4 (shields spread over the rings), not built in the Lua either.

#ifndef KT1_CORE_FORMATIONS_GUARD_RINGS_H
#define KT1_CORE_FORMATIONS_GUARD_RINGS_H

#include <cstdint>
#include <span>
#include <vector>

#include "FormationLayout.h"

namespace KT1::Core::Formations {

// frm_guard_values (G0-PFB guard table): P = { first_ring, ring_places, squeeze, spacing_extra }, map units
struct GuardValues {
	int32_t firstRing = 1;
	int32_t ringPlaces = 6;
	Num squeeze = 0;
	Num spacingExtra = 0;
};

// one place: { ring, distance (map units), angle (degrees, 0 = +x) }
struct RingPlace {
	int32_t ring = 0;
	Num distance = 0;
	Num angle = 0;
	bool operator==(const RingPlace&) const = default;
};

// frm_guard.lua M.BaseFootprint
Num BaseFootprint(std::span<const Num> footprints);
// frm_guard.lua M.Places: inner rings first; fewer than two units: none
void Places(std::span<const Num> footprints, const GuardValues& P, std::vector<RingPlace>& out);

// a guard's place (GG.FrmGuard.place[u]): offset from the guarded unit, elmos
struct GuardPlace {
	UnitId unit = -1;
	int32_t place = -1;    // index into the places; -1: none left
	Num dx = 0, dz = 0;
};
struct GuardUnit {
	UnitId id = -1;
	Num x = 0, z = 0;
};
// frm_guard_rings.lua GameFrame: units in ascending id (the Lua's table.sort), each takes the nearest free place (first
// on a tie). cosA, sinA: of each place's angle.
void ChoosePlaces(std::span<const RingPlace> places, std::span<const Num> cosA, std::span<const Num> sinA, Num gx, Num gz,
                  std::span<const GuardUnit> units, Num mu, std::vector<GuardPlace>& out);

// frm_guard_rings.lua: a group needs two or more units guarding one target in the same frame
bool RingsWanted(int32_t units);

} // namespace KT1::Core::Formations

#endif
