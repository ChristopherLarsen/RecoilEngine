/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

// KT1 engine-free (march-speed 2026-12-22): the one place that copies an order's numbers into a command, for both ways
// a formation gives its orders: a vector built per order (the old way) and the braced list itself (SupComGiveNoAlloc,
// no vector built). Both walk the numbers in order, so the command is the same.
namespace KT1::Core::GiveParams {

template<class Cmd, class Range>
void PushAll(Cmd& command, const Range& params) {
	for (const float p : params) command.PushParam(p);
}

} // namespace KT1::Core::GiveParams
