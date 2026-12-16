/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: hold ground (port 06-033). Only the free state lets an idle unit take up an attack (and chase).

#include "../KT1Test.h"
#include <map>
#include <string>

#include "Game/KT1/Core/Orders/OrderTypes.h"

using namespace KT1::Core::Orders;

KT1_CASE("ORD-SCRIPT-FIRE-CONTROL", "06-032/036: a manual scripted order source exposes a mode even without native attack orders") {
	std::map<std::string, std::string> params;
	KT1_CHECK(!ManualFireControl(true, params));
	params["spc_silo_manual"] = "false";
	KT1_CHECK(!ManualFireControl(true, params));
	params["spc_silo_manual"] = "true";
	KT1_CHECK(ManualFireControl(true, params) && !ManualFireControl(false, params));
}

KT1_CASE("ORD-HOLDGROUND-IDLE", "06-033: hold ground and hold fire never start an idle attack; free does") {
	KT1_CHECK(IdleEngages(FireState::Free));
	KT1_CHECK(!IdleEngages(FireState::Ground));
	KT1_CHECK(!IdleEngages(FireState::Hold));
}
