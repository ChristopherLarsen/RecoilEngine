/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StillHide core cases (port leaf 12-007): the wait, hiding, ending on a move, and the saved state.

#include <string>

#include "Game/KT1/Core/Intel/IntelContact.h"
#include "Game/KT1/Core/StillHide/StillHide.h"
#include "Game/KT1/Core/Toggles/ToggleCaps.h"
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

KT1_CASE("HIDE-END", "moving or the toggle off ends hiding at once and restarts the wait") {
	State s;
	s.Step(1, STILL, 0, 16);
	KT1_CHECK(s.Step(1, STILL, 16, 16) == Action::Hide);
	KT1_CHECK(s.Step(1, BUSY, 20, 16) == Action::Show);
	KT1_CHECK(s.Step(1, BUSY, 21, 16) == Action::None);
	KT1_CHECK(s.Step(1, STILL, 22, 16) == Action::None);
	KT1_CHECK(s.Step(1, STILL, 38, 16) == Action::Hide);
	KT1_CHECK(s.Step(1, OFF, 39, 16) == Action::Show);
}

KT1_CASE("HIDE-ATTACK", "V19 T1-LAND-SCOUT-Z: 1.5 s; on an attack order when the wait ends it stays shown until it moves; a later order does not reveal") {
	constexpr Input ATTACK{true, false, true};
	KT1_CHECK(Config{}.wait_s == 1.5f);
	State s;
	s.Step(1, ATTACK, 0, 15);
	KT1_CHECK(s.Step(1, ATTACK, 15, 15) == Action::None);
	KT1_CHECK(s.Step(1, STILL, 40, 15) == Action::None);    // the order over, without a move: it has given up
	s.Step(1, BUSY, 41, 15);
	s.Step(1, STILL, 42, 15);
	KT1_CHECK(s.Step(1, STILL, 57, 15) == Action::Hide);
	KT1_CHECK(s.Step(1, ATTACK, 58, 15) == Action::None && s.units[1].hidden);
}

KT1_CASE("HIDE-SHOT", "V19 XSL0101_script.lua:17-21: after giving up, a shot starts the wait again without a move") {
	constexpr Input ATTACK{true, false, true};
	State s;
	s.Step(1, ATTACK, 0, 15);
	s.Step(1, ATTACK, 15, 15);                               // gave up
	s.Fired(1);
	KT1_CHECK(s.Step(1, STILL, 20, 15) == Action::None);
	KT1_CHECK(s.Step(1, STILL, 34, 15) == Action::None);
	s.Fired(1);                                              // a wait is running: not restarted
	KT1_CHECK(s.Step(1, STILL, 35, 15) == Action::Hide);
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

KT1_CASE("HIDE-SWITCH", "DS-000211: the scout is built with its cloak off, hides only once it is switched on, and off reveals it") {
	namespace T = KT1::Core::Toggles;
	const uint32_t caps = T::MaskFromKinds("cloak");
	uint32_t bits = T::StartBits(caps, true);
	KT1_CHECK(!T::Working(bits, T::Cap::Cloak));
	KT1_CHECK(T::Working(T::StartBits(caps, false), T::Cap::Cloak));   // an ordinary cloak still starts on
	KT1_CHECK(T::Working(T::StartBits(T::MaskFromKinds("shield, cloak"), true), T::Cap::Shield));

	State s;
	const auto step = [&](int32_t frame) { return s.Step(1, {SwitchOn(true, T::Working(bits, T::Cap::Cloak), true), false}, frame, 16); };
	KT1_CHECK(step(0) == Action::None && step(100) == Action::None);   // still activated, but switched off
	bits = T::Flip(bits, T::Cap::Cloak);
	KT1_CHECK(step(101) == Action::None && step(110) == Action::None);
	bits = T::Flip(bits, T::Cap::Cloak);   // off during the wait: it starts again
	KT1_CHECK(step(111) == Action::None);
	bits = T::Flip(bits, T::Cap::Cloak);
	KT1_CHECK(step(112) == Action::None && step(127) == Action::None && step(128) == Action::Hide);
	bits = T::Flip(bits, T::Cap::Cloak);
	KT1_CHECK(step(129) == Action::Show);
	KT1_CHECK(SwitchOn(false, false, true) && !SwitchOn(false, true, false));   // no switch: the engine's activation
}

KT1_CASE("HIDE-RADAR-STEALTH", "DS-000212: enemy radar sees the scout until it is hidden, and again once it moves") {
	State s;
	const auto seen = [&]() {
		const KT1::Core::IntelDetect::Target target{false, false, false, FollowsHiding(true, s.units[1].hidden, true), false};
		return target.Radar(false, false, false);
	};
	s.Step(1, STILL, 0, 16);
	KT1_CHECK(seen());
	s.Step(1, STILL, 16, 16);
	KT1_CHECK(!seen());
	s.Step(1, BUSY, 17, 16);
	KT1_CHECK(seen());
	KT1_CHECK(FollowsHiding(false, false, true) && !FollowsHiding(false, true, false));   // any other unit: its own switch
}

KT1_RATE_CASE("STILLHIDE-MOVES-RATE", "a unit moves above 0.3 elmos a second, at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	const auto moves = [sps](float elmosPerSecond) { return KT1::Core::StillHide::Moves(elmosPerSecond / sps * (elmosPerSecond / sps), sps); };
	KT1_CHECK(!moves(0) && !moves(0.25f) && moves(0.35f));
}
