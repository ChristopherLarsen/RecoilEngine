/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: what a stun holds (RR-6). The engine has one flag for a stunned unit and for cargo inside a transport. No engine include.

#ifndef KT1_CORE_LIFECYCLE_STUN_H
#define KT1_CORE_LIFECYCLE_STUN_H

namespace KT1::Core::Lifecycle {

// PARITY:faf-re the stun ticks are read only by movement, steering, aim, the choice of a target and the start of a shot (the
// readers are listed in Core/Intel/IntelReasons.h). Cargo carried inside a transport is held whole, as before.
constexpr bool HeldAboard(bool stunned, bool carried) { return stunned && carried; }

// one frame more on a gun's ready frame: the reload stands still
constexpr int ReloadPush(bool stunned, bool carried) { return HeldAboard(stunned, carried) ? 1 : 0; }

// may a unit's front order run? A stunned builder goes on with work it can reach; a stunned factory with its queue
constexpr bool OrdersRun(bool stunned, bool carried, bool factory, bool workInReach) {
	return !stunned || (!carried && (factory || workInReach));
}

} // namespace KT1::Core::Lifecycle

#endif
