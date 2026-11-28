/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: the family's calls into target choice (OrdersTargetPick.h; LUA-FREE S04), answered by COMBAT's
// TargetingApi.h; a native system never calls Lua. PickTarget stays empty: the attack-move picks in Core/AMove
// (PickEnemy), over the strip it finds itself, and no other system asks.

#include "OrdersTargetPick.h"

#include "OrdersInternal.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/Targeting/TargetingApi.h"

namespace KT1::Orders {

AMovePick PickTarget(const SimContext&, int, const AMovePickQuery&) { return {}; }

EngageAnswer Engage(const SimContext&, int unit, int target, bool ignoreLine, int onlyWeapon) {
	const Core::Targeting::Engagement e = Targeting::Engage(unit, target, ignoreLine, onlyWeapon);
	return {e.found, e.reach, e.rank};
}

void SetFocus(const SimContext&, int unit, int target) { Targeting::SetFocus(unit, target); }

int ScanSteps(const SimContext&, int unitDefID) {
	const auto& defs = Internal::Defs();
	if (unitDefID < 0 || unitDefID >= static_cast<int>(defs.size())) return 0;
	const float seconds = defs[unitDefID].scanPeriodS;
	return seconds > 0 ? Targeting::ScanSteps(seconds) : 0;
}

} // namespace KT1::Orders
