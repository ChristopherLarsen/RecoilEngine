/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudSession/Pause.h"

using namespace KT1::Core::HudSession;

KT1_CASE("HUD-SESSION-PAUSE", "who may pause and resume") {
	PauseState s;
	KT1_CHECK(CanPause(s));
	s.allowance = 0.0f;
	KT1_CHECK(!CanPause(s));
	s.solo = true;
	KT1_CHECK(CanPause(s));
	s.gameOver = true;
	KT1_CHECK(!CanPause(s));
	PauseState r;
	r.paused = true;
	r.elapsed = 3.5f;
	KT1_CHECK(!CanPause(r) && !CanResume(r).ok);
	KT1_CHECK_EQ(CanResume(r).wait.value(), 7);
	r.elapsed = 10.5f;
	KT1_CHECK(CanResume(r).ok);
	r.elapsed = 0.0f;
	r.mine = true;
	KT1_CHECK(CanResume(r).ok);
	r.mine = false;
	r.observer = true;
	KT1_CHECK(!CanResume(r).ok && !CanResume(r).wait);
	KT1_CHECK(Banner(true, false, "Ann") == "Game Paused\nBy Ann" && Banner(false, true, "Ann") == "Game Resumed");
}
KT1_CASE("HUD-CONNECTION-PAGE", "silent clients open the overlay, count their silence and become droppable after the grace") {
	Connection c;
	const std::vector<Client> clients{{1, "Ann", 0.05f, true, false}, {2, "Bob", 4.0f, true, true}, {3, "Cid", 0.0f, false, false}};
	auto page = c.Render(clients, 100.0f, 10.0f);
	KT1_CHECK_EQ(page.lagging, 1);
	KT1_CHECK(page.rml.find("50 ms") != std::string::npos && page.rml.find("silent 3 s") != std::string::npos);
	KT1_CHECK(page.rml.find("Bob (defeated)") != std::string::npos && page.rml.find("not connected") != std::string::npos);
	KT1_CHECK(!page.canDrop[1]);
	page = c.Render(clients, 107.5f, 10.0f);
	KT1_CHECK(page.canDrop[1] && !page.canDrop[0] && !page.canDrop[2] && page.rml.find("silent 10 s") != std::string::npos);
	KT1_CHECK_EQ(DropGrace("strict"), 10.0f);
	KT1_CHECK_EQ(DropGrace(""), 60.0f);
}
