/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/SimHost UnitColumns (LUA-FREE-WORKPACKAGES F05), engine-free.

#include "../KT1Test.h"

#include "Game/KT1/Core/SimHost/UnitColumns.h"

using namespace KT1::Core::SimHost;

KT1_CASE("SIMHOST-COLUMNS", "one removal moves every owned column") {
	UnitColumns units;
	KT1::Core::Column<float> a;
	KT1::Core::Column<int> b;
	units.Init(16);
	units.Own(a, -1.0f);
	units.Own(b);
	for (const int id : {5, 2, 9}) {
		const auto slot = units.AddUnit(id);
		a[slot] = static_cast<float>(id);
		b[slot] = 10 * id;
	}
	units.RemoveUnit(5);   // the first slot: the last one moves into it
	units.RemoveUnit(77);  // not there: nothing moves
	KT1_CHECK_EQ(units.index.Size(), 2);
	for (const int id : {2, 9})
		KT1_CHECK(a[units.index.SlotOf(id)] == static_cast<float>(id) && b[units.index.SlotOf(id)] == 10 * id);
	const auto reused = units.AddUnit(5);
	KT1_CHECK(a[reused] == -1.0f && b[reused] == 0);
}
