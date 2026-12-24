/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Pickup core: a transport guarding a factory ferries the factory's output (port 11-079, Q-PORT11D-A). Parity with the
// original's guard of a factory (faf-re CUnitGuardTask sets the ferry preference, CUnitFerryTask runs it with the factory as
// the ferry owner), read for reference. No engine include.
//
// The transport waits by the factory. It loads the land units the factory made that fit and while it has room; it leaves
// when it is full, or when it carries some and the factory's next order is not a build it could wait for. It sets them
// down at the mean of their own orders' goals and comes back to guard the factory.

#ifndef KT1_CORE_PICKUP_FACTORY_FERRY_H
#define KT1_CORE_PICKUP_FACTORY_FERRY_H

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace KT1::Core::Pickup {

struct FactoryFerry {   // by transport; saved
	int32_t factory = 0;
	bool onTrip = false;   // carrying riders out, the guard queued behind the unload
	template<class A> void Walk(A& a) { a(factory, onTrip); }
};

// an order the rules give for themselves: marked so, or put ahead of the queue by an insert (place, command, options, ...) and marked so in
// there. The step to a guard's place comes that way; taken for a player's order, it ended the ferry three steps after it began (L21981)
inline bool OwnStep(bool marked, bool insert, const std::vector<float>& params, int32_t mark) {
	constexpr std::size_t OPTIONS = 2;   // DESIGN (engine fact): an insert's third parameter
	return marked || (insert && params.size() > OPTIONS && (static_cast<int32_t>(params[OPTIONS]) & mark) != 0);
}

enum class FerryStep : int32_t { Wait = 0, Load = 1, Go = 2, Back = 3 };

struct FerryFacts {
	bool onTrip = false;
	bool pickingUp = false;        // its pickups still run
	bool guarding = false;         // its front order is the guard of the factory
	int32_t loaded = 0, room = 0;  // riders aboard; riders it can still take
	int32_t waiting = 0;           // riders by the factory that it fits
	bool factoryBuilding = false;  // the factory's front order is a build
};

// PARITY:faf-re CUnitFerryTask HasNextUnitToLoad / HasNewUnit: load while there is a rider and room; wait while the factory
// builds and there is room; else go with what it carries. Back: the trip is over (guarding again, empty)
inline FerryStep NextFerryStep(const FerryFacts& f) {
	if (f.onTrip) return (f.guarding && f.loaded == 0) ? FerryStep::Back : FerryStep::Wait;
	if (f.pickingUp) return FerryStep::Wait;
	if (f.waiting > 0 && f.room > 0) return FerryStep::Load;
	if (f.loaded > 0 && (f.room <= 0 || !f.factoryBuilding)) return FerryStep::Go;
	return FerryStep::Wait;
}

// PARITY:faf-re CUnitAssistMoveTask::Start: the unload goal is the mean of the carried units' own goals; none: no goal
inline bool MeanGoal(const std::vector<std::pair<float, float>>& goals, float& x, float& z) {
	if (goals.empty()) return false;
	double sx = 0, sz = 0;
	for (const auto& [gx, gz] : goals) { sx += gx; sz += gz; }
	x = static_cast<float>(sx / goals.size());
	z = static_cast<float>(sz / goals.size());
	return true;
}

} // namespace KT1::Core::Pickup

#endif
