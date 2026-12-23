/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/MockPlayers/Outbox.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::MockPlayers;

KT1_CASE("MOCK-MODE", "the option names the network, the sim or nothing") {
	KT1_CHECK(ModeOf("1") == Mode::Net && ModeOf("net") == Mode::Net && ModeOf("sim") == Mode::Sim);
	KT1_CHECK(ModeOf("") == Mode::Off && ModeOf("0") == Mode::Off && ModeOf("true") == Mode::Off);
}

KT1_CASE("MOCK-GROUP", "one order for several units is one packet, and each unit's orders keep their order") {
	const Order move{1, 10, 0, {1, 2, 3}};
	auto second = move, other = move;
	second.unit = 2;
	other.unit = 3;
	other.params[2] = 4;
	const auto g = Group({move, second, other, move});
	KT1_CHECK(g.size() == 3 && g[0].units == std::vector<int32_t>({1, 2}) && g[1].units == std::vector<int32_t>({3}));
	KT1_CHECK(g[2].units == std::vector<int32_t>({1}));
	KT1_CHECK(Group({move, move}).size() == 2);            // the same unit twice: two orders
	KT1_CHECK(Group({}).empty());
	std::vector<Order> many;
	for (int32_t u = 0; u < 2001; ++u) many.push_back({u, 10, 0, {}});
	const auto parts = Group(many);
	KT1_CHECK(parts.size() == 3 && parts[0].units.size() == UNITS_PER_BATCH && parts[2].units.size() == 1);
}

KT1_CASE("MOCK-CLOCK", "the delay of each order, and the ones the server threw away") {
	OrderClock c;
	const auto Of = [](int32_t unit, int32_t cmd) { return Batch{{unit, cmd, 0, {}}, {unit}}; };
	c.Sent(Of(1, 10), 100);
	c.Sent(Of(2, 10), 110);
	c.Sent(Of(3, 20), 120);
	KT1_CHECK(c.Arrived(1, 1, 10, 250) == 150 && c.Lost() == 0 && c.Waiting() == 2);
	KT1_CHECK(c.Arrived(3, 1, 20, 300) == 180 && c.Lost() == 1 && c.Waiting() == 0);
	KT1_CHECK(c.Arrived(9, 1, 20, 300) == -1 && c.Lost() == 1 && c.OldestSince() == -1);
}

KT1_CASE("MOCK-SPREAD", "smallest, mean and largest, and an empty interval") {
	Spread s;
	KT1_CHECK(s.Mean() == 0 && s.Count() == 0);
	for (const float v: {4.0f, 2.0f, 6.0f}) s.Add(v);
	KT1_CHECK(s.Low() == 2 && s.Mean() == 4 && s.High() == 6);
	s.Clear();
	KT1_CHECK(s.Count() == 0 && s.High() == 0);
}

KT1_CASE("MOCK-CATCHUP", "a player who comes back sends nothing until it has caught up; a slow moment does not silence it") {
	CatchUp fresh(10);
	KT1_CHECK(!fresh.Step(0, 0) && !fresh.Behind());
	fresh.ServerFrame(200, 198);
	KT1_CHECK(!fresh.Step(199, 80) && !fresh.Behind());    // a stall in a running match
	CatchUp back(10);
	back.ServerFrame(3000, 0);
	KT1_CHECK(back.Behind() && !back.Step(2999, 0) && back.Behind());
	KT1_CHECK(!back.Step(3000, 40) && back.Step(3040, 1) && !back.Behind());
	CatchUp early(10);                                            // the steps came before the server's number
	KT1_CHECK(!early.Step(0, 31) && early.Behind());
}

KT1_CASE("MOCK-PLANTED", "the planted difference names a step and a player") {
	const auto p = PlantedOf("600:Mock 2");
	KT1_CHECK(p.frame == 600 && p.player == "Mock 2");
	for (const char* text: {"", "600", ":x", "a:b", "-1:x", "123456789:x"}) KT1_CHECK(PlantedOf(text).frame == -1);
}
