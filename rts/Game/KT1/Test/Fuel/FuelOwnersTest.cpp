/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Fuel Owners: a fuel state never passes to a new unit that reuses the old one's id and address (saveload-fix finding).

#include "../KT1Test.h"

#include "Game/KT1/Core/Fuel/FuelOwners.h"

using KT1::Core::Fuel::Owners;

namespace {
struct FakeUnit { int id; };
}

KT1_CASE("FUEL-OWNER-REUSE", "a unit reusing a dead unit's id and address does not own its fuel state") {
	Owners<FakeUnit> o;
	o.Grow(8);
	FakeUnit slot{3};                 // the pool hands this address out again
	o.Bind(3, &slot);
	KT1_CHECK(o.Is(3, &slot));
	o.Drop(3, &slot);                 // the engine's UnitCreated of the new unit
	KT1_CHECK(!o.Is(3, &slot));       // the new unit (same id, same address) starts its own state
	o.Bind(3, &slot);
	KT1_CHECK(o.Is(3, &slot));
}

KT1_CASE("FUEL-OWNER-OTHER", "a creation under another id or address leaves the binding") {
	Owners<FakeUnit> o;
	o.Grow(8);
	FakeUnit a{2}, b{2};
	o.Bind(2, &a);
	o.Drop(2, &b);                    // another address
	o.Drop(5, &a);                    // another id
	o.Drop(99, &a);                   // beyond the table: nothing
	KT1_CHECK(o.Is(2, &a));
	KT1_CHECK(!o.Is(2, &b) && !o.Is(2, nullptr) && !o.Is(-1, &a) && !o.Is(40, &a));
	o.Grow(4);                        // never shrinks
	KT1_CHECK_EQ(o.Size(), (size_t)8);
}
