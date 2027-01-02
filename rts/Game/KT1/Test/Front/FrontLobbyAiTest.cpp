/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end cases: computer armies in the lobby.

#include "../KT1Test.h"
#include "FrontLobbyFixture.h"
#include "Game/KT1/Core/Front/Script.h"

using namespace KT1::Core::Front;
using namespace KT1::Test::Front;

namespace {
Value Ai(const char* what, const std::string& name = {}, const Value& v = Value()) {
	Value a = V("do", what);
	if (!name.empty()) a.Set("name", name);
	a.Set("value", v);
	return a;
}
} // namespace

KT1_CASE("FRONT-LOBBY-AI", "the host seats computer armies and sets them; every page shows them, a guest cannot touch them, and the match has them") {
	Table t;
	auto& host = t.Add("Host");
	auto& guest = t.Add("Guest");
	auto& third = t.Add("Third");
	host.Host("Big 0.0.1", {{"ai_level", Value("hard")}}, 9000, false);
	host.Send("ai", Ai("add"));
	guest.Join("x", false);
	t.Run(1);
	third.Join("x", false);
	t.Run(1);
	const auto seat = [](const Lobby& l, size_t i) { return l.Now()->players.at(i); };
	KT1_CHECK(guest.Now()->players.size() == 4 && seat(guest, 1).ai && seat(guest, 1).ready && seat(guest, 1).faction == "Random" && seat(guest, 1).level == "hard");
	KT1_CHECK(seat(guest, 1).team == 2 && seat(guest, 1).colour == 2 && seat(guest, 2).colour == 3 && !seat(guest, 2).ai);
	host.Send("ai", Ai("add"));
	KT1_CHECK(t.errors.size() == 1 && t.errors.back().At("text").s == "lobby.refuse_full" && host.Now()->players.size() == 4);
	const auto name = seat(host, 1).name;
	// a guest may not
	for (const char* what: {"add", "remove", "faction", "team", "colour", "difficulty", "level"}) guest.Send("ai", Ai(what, name, Value(4)));
	host.Send("observe", V("name", name));
	t.Run(1);
	KT1_CHECK(host.Now()->players.size() == 4 && seat(host, 1).faction == "Random" && seat(host, 1).team == 2 && seat(host, 1).difficulty == "normal" && host.Now()->observers.empty());
	// the host may; a colour in use, a person's seat and an unknown name stay
	guest.Send("ready", V("value", true));
	host.Send("ai", Ai("faction", name, Value("Red")));
	host.Send("ai", Ai("team", name, Value(4)));
	host.Send("ai", Ai("colour", name, Value(3)));
	host.Send("ai", Ai("colour", name, Value(7)));
	host.Send("ai", Ai("difficulty", name, Value("cheating")));
	host.Send("ai", Ai("level", name, Value("tech")));
	host.Send("ai", Ai("level", name, Value("nonsense")));
	host.Send("ai", Ai("team", "Guest", Value(4)));
	host.Send("ai", Ai("level", "Guest", Value("low")));
	host.Send("ai", Ai("remove", "Guest"));
	host.Send("ai", Ai("remove", "Nobody"));
	t.Run(1);
	for (const auto* l: {&host, &guest, &third}) {
		const auto p = seat(*l, 1);
		KT1_CHECK(p.name == name && p.ai && p.ready && p.faction == "Red" && p.team == 4 && p.colour == 7 && p.difficulty == "cheating" && p.level == "tech");
		KT1_CHECK(seat(*l, 2).name == "Guest" && seat(*l, 2).team == 3 && seat(*l, 2).ready && seat(*l, 2).level.empty() && l->Now()->rated == false);
	}
	host.Send("ready", V("value", true));
	third.Send("ready", V("value", true));
	t.Run(1);
	host.Send("start");
	host.Send("ai", Ai("remove", name));
	KT1_CHECK(t.errors.back().At("text").s == "lobby.options_frozen");
	t.Run(6);
	KT1_CHECK(t.started && t.started->slots.size() == 4 && t.joins.size() == 2);
	const auto& s = t.started->slots[1];
	KT1_CHECK(s.kind == "ai" && s.name == name && s.faction == "Red" && s.team == 4 && s.colour == 7 && s.difficulty == "cheating" && s.level == "tech" && s.password.empty());
	KT1_CHECK(t.started->slots[2].kind == "human" && !t.started->slots[2].password.empty());
	const auto script = MatchScript::Text(*t.started, {});
	KT1_CHECK(script.find("[AI0]") != std::string::npos && script.find("[AI1]") == std::string::npos && script.find("Name=" + name + ";") != std::string::npos);
}

KT1_CASE("FRONT-LOBBY-AI-ALONE", "a host starts against computer armies alone, seated or observing; its own vote decides at once") {
	for (const bool watches: {false, true}) {
		Table t;
		auto& host = t.Add("Host");
		host.Host("Big 0.0.1", {{"allow_observers", Value(1)}}, 9000, false);
		host.Send("ai", Ai("add"));
		if (watches) {
			host.Send("observe");
			host.Send("ai", Ai("add"));
		} else {
			Value vote = V("kind", "option");
			vote.Set("key", "unit_cap");
			vote.Set("value", 500);
			host.Send("propose", vote);
			KT1_CHECK(host.Now()->votes.empty() && host.Now()->options.at("unit_cap").n == 500 && host.Now()->players[1].ready);
			host.Send("ready", V("value", true));
		}
		KT1_CHECK(host.Now()->players.size() == 2 && host.Now()->AllReady());
		host.Send("start");
		t.Run(6);
		KT1_CHECK(t.started && t.started->watch == watches && t.started->Armies() == 2 && t.errors.empty());
	}
}

KT1_CASE("FRONT-LOBBY-AI-YIELDS", "people come before computer armies: for a seat, for a name, in a vote and on a smaller map") {
	Table t;
	auto& host = t.Add("Host");
	host.Host("Big 0.0.1", {}, 9000, false);
	for (int i = 0; i < 3; ++i) host.Send("ai", Ai("add"));
	std::set<std::string> names;
	std::set<int> colours, teams;
	for (const auto& p: host.Now()->players) names.insert(p.name), colours.insert(p.colour), teams.insert(p.team);
	KT1_CHECK(names.size() == 4 && colours.size() == 4 && teams.size() == 4);
	const auto taken = host.Now()->players[1].name;
	auto& guest = t.Add(taken);
	guest.Join("x", false);
	t.Run(1);
	KT1_CHECK(t.errors.empty() && host.Now()->Observes(taken) && host.Now()->players.size() == 4 && host.Now()->players[1].name != taken);
	guest.Send("seat");
	t.Run(1);
	KT1_CHECK(host.Now()->observers.empty() && host.Now()->players.size() == 4 && host.Now()->Humans() == 2 && host.Now()->players[3].name == taken);
	Value vote = V("kind", "map");
	vote.Set("value", "Small");
	host.Send("propose", vote);
	KT1_CHECK(host.Now()->votes.size() == 1 && host.Now()->votes[0].needed == 2);
	Value yes = V("id", 1);
	yes.Set("yes", true);
	guest.Send("vote", yes);
	t.Run(1);
	KT1_CHECK(host.Now()->map == "Small" && host.Now()->max == 2 && host.Now()->players.size() == 2 && host.Now()->Humans() == 2 && guest.Now()->observers.empty());
}
