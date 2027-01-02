/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/HudHost/Dialogs.h, engine-free: a dialog opened over another leaves none behind it

#include "../KT1Test.h"

#include "Game/KT1/Core/HudHost/Dialogs.h"

using KT1::Core::HudHost::CloseWhole;

KT1_CASE("HUDHOST-DIALOG-WHOLE", "the options with an explanation over them close whole before the next dialog opens") {
	bool explaining = true, options = true;
	int asked = 0;
	const auto close = [&] { ++asked; (explaining ? explaining : options) = false; };   // KT1HudOptions.cpp, event "close"
	CloseWhole([&] { return options; }, close);
	KT1_CHECK(!explaining && !options);
	KT1_CHECK_EQ(asked, 2);
	CloseWhole([&] { return options; }, close);   // none open: nothing is asked
	KT1_CHECK_EQ(asked, 2);
}

KT1_CASE("HUDHOST-DIALOG-REFUSES", "a dialog that does not close does not hang the game") {
	int asked = 0;
	CloseWhole([] { return true; }, [&] { ++asked; });
	KT1_CHECK(asked > 1 && asked < 10);
}
