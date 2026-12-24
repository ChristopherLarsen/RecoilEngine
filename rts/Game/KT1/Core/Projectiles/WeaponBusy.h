#pragma once
// DS-000054, CO1: the original's unit-wide Busy flag. A weapon holds its unit busy through its charge, its salvo and its
// rack reload, and while it unpacks and packs, unless it is NotExclusive (customparams not_exclusive = "1"); while the
// unit is busy no other weapon starts firing.
// PARITY:lua DefaultProjectileWeapon (RackSalvoChargeState, RackSalvoFiringState, RackSalvoReloadState and the two
// unpack states set the flag; RackSalvoFireReadyState and IdleState clear it), faf-re UnitWeapon::CanFire reads it
#include <algorithm>
#include <cstddef>

#include "Game/KT1/Core/Common/Rate.h"

namespace Core::Projectiles {

// PARITY: a state's script runs after the weapons of its tick have fired, so weapons that are ready in the same tick
// all start; only later ones wait
constexpr float BUSY_TICK_S = 0.1f;
inline int BusyTick() { return KT1::Core::Rate::Every(BUSY_TICK_S); }
// PARITY: a ready weapon resets its target after 1 / RateOfFire + 3 seconds, and that clears the flag
constexpr float BUSY_RESET_S = 3.0f;

struct BusyHold { int from = 0, until = 0; };   // frames; the salvo itself is read from salvoLeft

// a hold until the frame `until`; at once when it follows the weapon's own hold (a charge after the rack reload)
inline void ExtendHold(BusyHold& h, int frame, int until, bool atOnce) {
	if (h.until < frame) h.from = atOnce ? frame : frame + BusyTick();
	h.until = std::max(h.until, until);
}

// a salvo starts: the other weapons of this tick still go
inline void StartHold(BusyHold& h, int frame) { h.from = frame + BusyTick(); h.until = frame; }

// the last shot has left: the rack reloads. The original waits out the salvo delay after the last shot too, with or without a
// rack reload, and the firing state keeps the flag meanwhile (DefaultProjectileWeapon.lua 1130-1139)
// readyAt: the frame the weapon's own reload is over. The data puts the tick a weapon fires after its rack reload or its charge
// into the reload, so it ends a tick after the rack; no other weapon starts in between. A reload that is longer than that leaves
// the unit free: the weapon stands ready and waits for its rate of fire.
// PARITY:lua DefaultProjectileWeapon.lua 1255-1268 (the charge state follows the rack reload at once), 837 (and sets the flag)
inline void RackHold(BusyHold& h, int frame, int salvoDelay, int rackReload, int readyAt) {
	if (rackReload <= 0 && salvoDelay <= 0) return;
	h.from = frame;
	h.until = frame + salvoDelay + std::max(rackReload, 0);
	if (rackReload > 0 && readyAt > h.until && readyAt <= h.until + BusyTick()) h.until = readyAt;
}

// `burning`: a beam in the middle of its lifetime. Its firing state is over once the beam is lit, so it holds nothing
inline bool HoldsBusy(int salvoLeft, bool burning, bool notExclusive, const BusyHold& h, int frame) {
	return !notExclusive && frame >= h.from && ((salvoLeft > 0 && !burning) || frame < h.until);
}

// a weapon that has stood ready long enough has reset its target, and fires past another's hold. salvoSpan: with the delay after
// the last shot, for the weapon is ready only after it (DefaultProjectileWeapon.lua 1130-1134, 1176, 932)
inline bool PastHold(int readyAt, int salvoSpan, int frame) { return frame >= readyAt + salvoSpan + KT1::Core::Rate::Steps(BUSY_RESET_S); }

// any weapon other than `self` holds the unit busy; holds(weapon) reads one
template <class List, class Holds>
bool BusyByOther(const List& weapons, std::size_t self, Holds holds) {
	for (std::size_t i = 0; i < weapons.size(); ++i)
		if (i != self && holds(weapons[i])) return true;
	return false;
}

}
