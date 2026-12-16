/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (SPC-016): the Kennel's drone kind, its live drones' share of the station's rate, and the save.

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;
}

KT1_CASE("ABILITIES-KENNEL-KIND", "a station's drone kind: its configured one wins, else the drone def's work and costs (SPC-016)") {
	const std::optional<Kind> derived = StationKind(std::nullopt, Kind{520, 105, 1050});
	KT1_CHECK(derived.has_value());
	if (derived) KT1_CHECK(derived->work == 520.0f && derived->mass == 105.0f && derived->energy == 1050.0f);
	const std::optional<Kind> configured = StationKind(Kind{1, 2, 3}, Kind{520, 105, 1050});
	KT1_CHECK(configured.has_value());
	if (configured) KT1_CHECK(configured->work == 1.0f && configured->mass == 2.0f && configured->energy == 3.0f);
	KT1_CHECK(!StationKind(std::nullopt, std::nullopt).has_value());
}

KT1_CASE("ABILITIES-KENNEL-SCALE", "a station assists at its live drones' exact share of its rate, capped at one (SPC-016)") {
	KT1_CHECK_EQ(AssistScale(0, 1), 0.0f);
	KT1_CHECK_EQ(AssistScale(1, 1), 1.0f);
	KT1_CHECK_EQ(AssistScale(1, 2), 0.5f);
	KT1_CHECK_EQ(AssistScale(2, 2), 1.0f);
	KT1_CHECK_EQ(AssistScale(3, 2), 1.0f);
	KT1_CHECK_EQ(AssistScale(0, 0), 1.0f);
	KT1_CHECK_EQ(AssistScale(3, 0), 1.0f);
}

KT1_CASE("ABILITIES-DRONE-PAID", "a blocked station or command drone retries delivery without a second rebuild") {
	std::optional<float> station = 0.5f;
	int attempts = 0;
	const auto blocked = [&] { ++attempts; return false; };
	KT1_CHECK(!DeliverDrone(station, *station, blocked));
	KT1_CHECK_EQ(attempts, 0);
	station = 1.0f;
	KT1_CHECK(DeliverDrone(station, *station, blocked));
	KT1_CHECK(station && *station == 1.0f);
	std::optional<Job> carrier{Job{}};
	carrier->progress = 1.0f;
	KT1_CHECK(DeliverDrone(carrier, carrier->progress, blocked));
	KT1_CHECK(carrier && carrier->progress == 1.0f);
	KT1_CHECK_EQ(attempts, 2);
	const auto open = [&] { ++attempts; return true; };
	KT1_CHECK(DeliverDrone(station, 1.0f, open));
	KT1_CHECK(DeliverDrone(carrier, 1.0f, open));
	KT1_CHECK(!station && !carrier);
	KT1_CHECK(!DeliverDrone(carrier, 1.0f, open));
	KT1_CHECK_EQ(attempts, 4);
}

KT1_CASE("ABILITIES-KENNEL-SAVE", "a Kennel's def kind and its station's want save and read back to the same bytes (SPC-016)") {
	State s;
	s.defs.resize(2);
	s.defs[1].drones = 2;
	s.defs[1].kind = Kind{520, 105, 1050};
	s.stations[4].want = 2;
	s.stations[4].job = 1.0f;
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
	KT1_CHECK(t.defs[1].drones == 2 && t.defs[1].kind.has_value());
	KT1_CHECK_EQ(t.defs[1].kind->work, 520.0f);
	KT1_CHECK_EQ(t.defs[1].kind->mass, 105.0f);
	KT1_CHECK_EQ(t.defs[1].kind->energy, 1050.0f);
	KT1_CHECK_EQ(t.stations.at(4).want, 2);
	KT1_CHECK(t.stations.at(4).job == 1.0f);
}
