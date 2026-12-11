/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StillHide core cases (port leaf 12-007): the wait, hiding, ending on move or fire, and the saved state.

#include <string>

#include "Game/KT1/Core/StillHide/StillHide.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::StillHide;
constexpr Input STILL{true, false}, BUSY{true, true}, OFF{false, false};
}

KT1_CASE("HIDE-WAIT", "a still unit hides once the wait has passed, once") {
	State s;
	KT1_CHECK(s.Step(1, STILL, 100, 16) == Action::None);
	KT1_CHECK(s.Step(1, STILL, 115, 16) == Action::None);
	KT1_CHECK(s.Step(1, STILL, 116, 16) == Action::Hide);
	KT1_CHECK(s.Step(1, STILL, 117, 16) == Action::None);
}

KT1_CASE("HIDE-END", "moving, firing or the toggle off ends hiding at once and restarts the wait") {
	State s;
	s.Step(1, STILL, 0, 16);
	KT1_CHECK(s.Step(1, STILL, 16, 16) == Action::Hide);
	KT1_CHECK(s.Step(1, BUSY, 20, 16) == Action::Show);
	KT1_CHECK(s.Step(1, BUSY, 21, 16) == Action::None);
	KT1_CHECK(s.Step(1, STILL, 22, 16) == Action::None);
	KT1_CHECK(s.Step(1, STILL, 38, 16) == Action::Hide);
	KT1_CHECK(s.Step(1, OFF, 39, 16) == Action::Show);
}

KT1_CASE("HIDE-SAVE", "the saved state comes back and writes the same bytes; a cut chunk is refused") {
	State a;
	a.Step(3, STILL, 0, 16); a.Step(3, STILL, 16, 16); a.Step(7, BUSY, 5, 16);
	a.units[3].vision = 22.5f; a.units[3].radar = 40; a.units[3].fireState = 2;
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	State b;
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(b.Load(r) && r.AtEnd());
	KT1_CHECK(b.units[3].hidden && b.units[3].vision == 22.5f && b.units[3].fireState == 2);
	KT1::Core::Registry::Writer w2; b.Save(w2);
	KT1_CHECK(w2.Bytes() == bytes);
	State c;
	const std::string part = bytes.substr(0, bytes.size() - 3);
	KT1::Core::Registry::Reader cut(part);
	KT1_CHECK(!c.Load(cut));
}
