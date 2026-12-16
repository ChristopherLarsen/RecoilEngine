/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sub auto-surface cases (port 13-006).

#include <string>
#include <vector>
#include "Game/KT1/Core/SubDive/AutoSurface.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::SubDive;

KT1_CASE("13-006-SAVE", "a saved off mode remains active, but a unit without the button has no auto-surface mode") {
	struct Button { int id; std::vector<std::string> params; };
	Button other{1, {"1"}}, mode{2, {"0", "Stay down", "Auto-surface"}};
	const Button* buttons[] = {&other, &mode};
	const auto off = SavedSurfaceMode(buttons, 2);
	KT1_CHECK(off.has_value() && !*off);
	KT1_CHECK(DropsAttack({off.value_or(true), true, true, false}));
	mode.params[0] = "1";
	KT1_CHECK(SavedSurfaceMode(buttons, 2).value_or(false));
	mode.params.clear();
	KT1_CHECK(!SavedSurfaceMode(buttons, 2).has_value());
	KT1_CHECK(!SavedSurfaceMode(buttons, 3).has_value());
}

KT1_CASE("13-006", "a submerged sub in auto-surface mode surfaces to attack what its weapons cannot reach") {
	KT1_CHECK(SurfacesToAttack({true, true, true, false}));
}

KT1_CASE("13-006-B", "it stays down when a weapon can engage, when idle, when already up, or when the mode is off") {
	KT1_CHECK(!SurfacesToAttack({true, true, true, true}));
	KT1_CHECK(!SurfacesToAttack({true, true, false, false}));
	KT1_CHECK(!SurfacesToAttack({true, false, true, false}));
	KT1_CHECK(!SurfacesToAttack({false, true, true, false}));
}

}
