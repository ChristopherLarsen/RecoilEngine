/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/Lobby.h"
#include "Game/KT1/Core/Front/Script.h"

using namespace KT1::Core::Front;

namespace {

struct Pipe {
	std::string bytes;
	bool closed = false;
};
struct FakeSocket final: LobbySocket {
	FakeSocket(std::shared_ptr<Pipe> i, std::shared_ptr<Pipe> o): in(std::move(i)), out(std::move(o)) {}
	~FakeSocket() override { in->closed = out->closed = true; }
	bool Connected() override { return true; }
	int Send(std::string_view b) override {
		if (out->closed) return -1;
		out->bytes += b;
		return static_cast<int>(b.size());
	}
	int Receive(char* to, int most) override {
		const int n = std::min(most, static_cast<int>(in->bytes.size()));
		if (n == 0) return in->closed ? -1 : 0;
		std::copy_n(in->bytes.begin(), n, to);
		in->bytes.erase(0, n);
		return n;
	}
	std::shared_ptr<Pipe> in, out;
};
using Waiting = std::vector<std::unique_ptr<LobbySocket>>;
struct FakeListener final: LobbyListener {
	explicit FakeListener(std::shared_ptr<Waiting> w): waiting(std::move(w)) {}
	std::unique_ptr<LobbySocket> Accept() override {
		if (waiting->empty()) return nullptr;
		auto s = std::move(waiting->front());
		waiting->erase(waiting->begin());
		return s;
	}
	std::shared_ptr<Waiting> waiting;
};

struct Table {
	std::shared_ptr<Waiting> waiting = std::make_shared<Waiting>();
	Catalog catalog;
	bool listening = true;
	std::vector<Value> errors;
	std::vector<Value> joins;
	std::optional<Config> started;
	std::vector<std::unique_ptr<Lobby>> all;

	Table() {
		catalog.sides = {"Grey", "Red"};
		Map big, small;
		big.name = "Big 0.0.1";
		big.maxOpponents = 3;
		small.name = "Small 0.0.1";
		catalog.maps = {big, small};
	}
	Lobby& Add(const std::string& name, const std::string& game = "G 1", const std::string& opt = "a=1") {
		LobbyWorld w;
		w.listen = [this](const std::string&, int, std::string& why) -> std::unique_ptr<LobbyListener> {
			why = "taken";
			return listening ? std::make_unique<FakeListener>(waiting) : nullptr;
		};
		w.connect = [this](const std::string&, int, std::string&) -> std::unique_ptr<LobbySocket> {
			auto a = std::make_shared<Pipe>(), b = std::make_shared<Pipe>();
			waiting->push_back(std::make_unique<FakeSocket>(a, b));
			return std::make_unique<FakeSocket>(b, a);
		};
		w.text = [](const char* key, const std::vector<std::string>&) { return std::string(key); };
		w.optionsText = [opt](const auto&) { return std::optional(opt); };
		w.rated = [](const auto&) { return true; };
		w.pick = [](int) { return 0; };
		w.log = [](const std::string&) {};
		w.catalog = &catalog;
		w.game = game;
		w.engine = "E";
		LobbyEvents e;
		e.room = e.chat = e.status = [] {};
		e.error = [this](const Value& v) { errors.push_back(v); };
		e.host = [this](const Config& c) { started = c; };
		e.join = [this](const Value& v) { joins.push_back(v); };
		all.push_back(std::make_unique<Lobby>(w, e, name));
		return *all.back();
	}
	void Run(float seconds) {
		for (float t = 0; t < seconds; t += 0.25f) for (auto& l: all) l->Pump(0.25f);
	}
	std::string LastCode() const { return errors.empty() ? "" : errors.back().At("code").Str(); }
};

Value V(const char* key, const Value& v) {
	Value t = Value::Table();
	t.Set(key, v);
	return t;
}

} // namespace

KT1_CASE("FRONT-WIRE", "one line of the lobby's wire") {
	Value t = Value::Table(), list = Value::Table();
	list.Set(1, "a\"\n\x01");
	list.Set(2, true);
	t.Set("b", list);
	t.Set("a", Value::Float(2.5f));
	const auto text = Wire::Encode(t);
	KT1_CHECK(text == "{\"a\":2.5,\"b\":[\"a\\\"\\n\\u0001\",true]}");
	KT1_CHECK(Wire::Encode(*Wire::Decode(text)) == text && Wire::Encode(Value::Table()) == "[]");
	KT1_CHECK(Wire::Decode(" { \"x\" : [ 1 , -2e1 ] } ")->At("x").At(2).n == -20.0f);
	KT1_CHECK(Wire::Decode("\"\\u00e9\\u0041\"")->s == "?A");
	for (const char* bad: {"", "{", "[1,]", "{\"a\" 1}", "1 2", "nul", "\"x", "-"}) KT1_CHECK(!Wire::Decode(bad));
	KT1_CHECK(!Wire::Decode(std::string(20, '[') + std::string(20, ']')) && !Wire::Decode(std::string(70000, ' ') + "1"));
}

KT1_CASE("FRONT-LOBBY-NAME-OBSERVER", "a name held by a seated observer is refused to a joining player and to a second observer") {
	Table t;
	auto& host = t.Add("Host");
	host.Host("Big 0.0.1", {{"allow_observers", Value(1)}}, 9000, false);
	auto& watcher = t.Add("Watcher");
	watcher.Join("x", true);
	t.Run(1);
	KT1_CHECK(host.Now()->players.size() == 1 && host.Now()->observers.size() == 1);
	for (const bool observer: {false, true}) {
		auto& twin = t.Add("Watcher");
		twin.Join("x", observer);
		t.Run(1);
		KT1_CHECK(t.LastCode() == "name");
		KT1_CHECK(host.Now()->players.size() == 1 && host.Now()->observers.size() == 1);
	}
}

KT1_CASE("FRONT-LOBBY-REPLAY", "a returning player joins as a viewer without colliding with the recorded roster") {
	Table t;
	auto& host = t.Add("Host");
	auto& guest = t.Add("Guest");
	host.Host("Big 0.0.1", {}, 9000, false);
	guest.Join("127.0.0.1:9000", false);
	t.Run(1);
	KT1_CHECK(!guest.StartReplay("demos/game.sdfz"));
	KT1_CHECK(!host.StartReplay("demos/bad;name.sdfz"));
	KT1_CHECK(host.StartReplay("demos/game.sdfz"));
	KT1_CHECK(!host.StartReplay("demos/game.sdfz"));
	t.Run(3);
	KT1_CHECK(t.started && t.started->replay == "demos/game.sdfz" && t.started->port == 9001);
	KT1_CHECK(t.joins.size() == 1 && t.joins.front().At("name").s == "Guest (spec)" && t.joins.front().At("port").n == 9001);
}

KT1_CASE("FRONT-LOBBY-ROOM", "a room: join, ready, votes, chat, the start") {
	Table t;
	auto& host = t.Add("Host");
	auto& guest = t.Add("Guest");
	host.Host("Big 0.0.1", {{"unit_cap", Value(1000)}}, 9000, false);
	KT1_CHECK(host.Now() != nullptr && host.Now()->max == 4 && host.Now()->players[0].faction == "Grey" && host.Now()->rated == true);
	guest.Join(" 127.0.0.1:9000 ", false);
	t.Run(1);
	KT1_CHECK(guest.Now() != nullptr && guest.Now()->players.size() == 2 && guest.Now()->players[1].colour == 2 && guest.Now()->options.at("unit_cap").n == 1000);
	guest.Send("colour", V("value", 1));
	t.Run(1);
	KT1_CHECK(host.Now()->players[1].colour == 2);
	guest.Send("colour", V("value", 99));
	t.Run(1);
	KT1_CHECK(host.Now()->players[1].colour == 2);
	guest.Send("colour", V("value", 3));
	t.Run(1);
	KT1_CHECK(host.Now()->players[1].colour == 3);
	guest.Send("say", V("text", "hi"));
	guest.Send("faction", V("value", "Red"));
	guest.Send("ready", V("value", true));
	host.Send("start");
	KT1_CHECK(t.errors.size() == 1 && t.LastCode().empty());
	t.Run(1);
	KT1_CHECK(host.Chat().back().text == "hi" && host.Now()->players[1].faction == "Red" && host.Now()->players[1].ready);
	Value vote = V("kind", "map");
	vote.Set("value", "Small");
	host.Send("propose", vote);
	host.Send("propose", vote);
	t.Run(1);
	KT1_CHECK(t.errors.size() == 2 && guest.Now()->votes.size() == 1 && guest.Now()->votes[0].needed == 2 && guest.Now()->votes[0].mine.empty() && host.Now()->votes[0].mine == "yes");
	Value yes = V("id", 1);
	yes.Set("yes", true);
	guest.Send("vote", yes);
	t.Run(1);
	KT1_CHECK(host.Now()->map == "Small" && host.Now()->max == 2 && host.Now()->votes.empty() && !host.Now()->players[1].ready);
	host.Send("ready", V("value", true));
	guest.Send("ready", V("value", true));
	t.Run(1);
	host.Send("start");
	t.Run(1);
	guest.Send("ready", V("value", false));
	t.Run(1);
	KT1_CHECK(host.Now()->status == "waiting" && !t.started);
	guest.Send("ready", V("value", true));
	t.Run(1);
	host.Send("start");
	host.Send("team", V("value", 2));
	KT1_CHECK(t.errors.size() == 3 && t.errors.back().At("text").s == "lobby.options_frozen");
	t.Run(6);
	KT1_CHECK(t.started && t.started->map == "Small 0.0.1" && t.started->port == 9001 && t.started->slots.size() == 2 && t.started->slots[1].password == "aaaaaaaaaa");
	KT1_CHECK(t.started && t.started->Option("observers") == "0");   // PARITY: lua.nx2 lua/ui/lobby/lobbyOptions.lua:361 the default is No
	KT1_CHECK(t.joins.size() == 1 && t.joins[0].At("password").s == "aaaaaaaaaa" && t.joins[0].At("hostIP").s == "127.0.0.1" && t.joins[0].At("wait").n == 14 && t.errors.size() == 3);
}

KT1_CASE("FRONT-LOBBY-RETRY", "invalid teams, or an observer the host has not agreed to remove, block all starts until corrected in the same room") {
	for (const bool spectator: {false, true}) {
		Table t;
		auto& host = t.Add("Host");
		auto& guest = t.Add("Guest");
		host.Host("Big 0.0.1", {{"allow_observers", Value(1)}}, 9000, false);
		guest.Join("x", false);
		t.Run(1);
		auto launch = [&]() {
			host.Send("ready", V("value", true));
			guest.Send("ready", V("value", true));
			t.Run(1);
			host.Send("start");
			t.Run(7);
		};
		Lobby* viewer = nullptr;
		if (spectator) {
			viewer = &t.Add("Viewer");
			viewer->Join("x", true);
			t.Run(1);
			Value proposal = V("kind", "option");
			proposal.Set("key", "allow_observers");
			proposal.Set("value", 0);
			host.Send("propose", proposal);
			t.Run(1);
			Value yes = V("id", 1);
			yes.Set("yes", true);
			guest.Send("vote", yes);
			t.Run(1);
			KT1_CHECK(!host.Now()->ObserversAllowed() && host.Now()->Observes("Viewer"));
		} else {
			guest.Send("team", V("value", 1));
			t.Run(1);
		}
		launch();
		KT1_CHECK(!t.started && t.joins.empty());
		KT1_CHECK(host.Now() && host.Now()->status == "waiting" && guest.Now() && guest.Now()->status == "waiting");
		if (spectator) KT1_CHECK(t.errors.back().At("text").s == "lobby.refuse_observing" && host.Now()->Observes("Viewer"));
		else KT1_CHECK(host.Chat().back().text == "lobby.cannot_start");
		if (viewer) viewer->Leave();
		else guest.Send("team", V("value", 2));
		t.Run(1);
		launch();
		KT1_CHECK(t.started && t.started->slots.size() == 2 && t.joins.size() == 1);
		if (spectator) KT1_CHECK(t.started && t.started->Option("observers") == "0");
	}
}

KT1_CASE("FRONT-LOBBY-RANDOM", "15-051: the host chooses before peers leave, or cancels when no map fits") {
	for (bool available: {false, true}) {
		Table t;
		t.catalog.maps[1].official = available;
		auto& host = t.Add("Host");
		auto& guest = t.Add("Guest");
		host.Host("Big 0.0.1", {{"random_map", Value(2)}, {"allow_observers", Value(0)}}, 9000, false);
		guest.Join("x", false);
		t.Run(1);
		host.Send("ready", V("value", true));
		guest.Send("ready", V("value", true));
		t.Run(1);
		host.Send("start");
		t.Run(7);
		if (available) {
			KT1_CHECK(t.started && t.started->map == "Small 0.0.1" && t.joins.size() == 1);
			KT1_CHECK(t.started && t.started->Option("observers") == "0");
		} else {
			KT1_CHECK(!t.started && t.joins.empty() && host.Now() && host.Now()->status == "waiting");
			KT1_CHECK(host.Chat().back().text == "skirmish.no_random_map");
		}
	}
}

KT1_CASE("FRONT-LOBBY-FULL", "a joiner of a full room observes, with observers off too; the host agrees to the start and they are removed") {
	Table t;
	auto& host = t.Add("Host");
	host.Host("Small 0.0.1", {{"allow_observers", Value(0)}}, 9000, true);
	t.Add("Guest").Join("x", false);
	t.Run(1);
	KT1_CHECK(host.Now()->players.size() == 2);
	auto& late = t.Add("Late");
	late.Join("x", false);
	t.Run(1);
	KT1_CHECK(t.errors.empty() && host.Now()->players.size() == 2 && host.Now()->Observes("Late") && late.Now() != nullptr);
	host.Send("ready", V("value", true));
	t.all[1]->Send("ready", V("value", true));
	t.Run(1);
	host.Send("start");                                     // not agreed: nothing starts, the observer stays
	t.Run(6);
	KT1_CHECK(!t.started && t.errors.size() == 1 && t.errors.back().At("text").s == "lobby.refuse_observing" && host.Now()->Observes("Late"));
	host.Send("start", V("kick", true));
	t.Run(1);
	KT1_CHECK(host.Now()->status == "countdown" && host.Now()->Observes("Late"));   // still there while the start can be called off
	t.Run(6);
	KT1_CHECK(t.started && t.started->Count() == 2 && t.started->Option("observers") == "0" && t.joins.size() == 1);
	KT1_CHECK(t.LastCode() == "observers" && t.errors.back().At("reason").s == "lobby.refuse_kicked" && late.Now() == nullptr);
}

KT1_CASE("FRONT-LOBBY-HOST-SEAT", "with observers off an observing host cannot start, agreed or not") {
	Table t;
	auto& host = t.Add("Host");
	auto& a = t.Add("A");
	auto& b = t.Add("B");
	host.Host("Big 0.0.1", {}, 9000, false);
	host.Send("observe");
	for (auto* l: {&a, &b}) l->Join("x", false);
	t.Run(1);
	KT1_CHECK(host.Now()->Observes("Host") && host.Now()->players.size() == 2);
	for (auto* l: {&a, &b}) l->Send("ready", V("value", true));
	t.Run(1);
	host.Send("start", V("kick", true));
	t.Run(6);
	KT1_CHECK(!t.started && host.Now()->status == "waiting" && t.errors.size() == 1 && t.errors.back().At("text").s == "lobby.host_needs_seat");
}

KT1_CASE("FRONT-LOBBY-SMALLER-MAP", "players beyond the seats of a new map become observers, with observers off too") {
	Table t;
	auto& host = t.Add("Host");
	auto& a = t.Add("A");
	auto& b = t.Add("B");
	host.Host("Big 0.0.1", {}, 9000, false);
	for (auto* l: {&a, &b}) {
		l->Join("x", false);
		t.Run(1);
	}
	Value vote = V("kind", "map");
	vote.Set("value", "Small");
	host.Send("propose", vote);
	Value yes = V("id", 1);
	yes.Set("yes", true);
	a.Send("vote", yes);
	t.Run(1);
	KT1_CHECK(host.Now()->map == "Small" && host.Now()->players.size() == 2 && host.Now()->Observes("B") && b.Now() != nullptr && t.errors.empty());
	b.Leave();                                              // left as an observer
	t.Run(1);
	KT1_CHECK(host.Now()->players.size() == 2 && host.Now()->observers.empty());
}

KT1_CASE("FRONT-LOBBY-REFUSE", "the lobby's failures") {
	Table t;
	auto& host = t.Add("Host");
	t.listening = false;
	host.Host("Small 0.0.1", {}, 9000, true);
	KT1_CHECK(t.LastCode() == "listen" && host.Now() == nullptr);
	t.listening = true;
	host.Host("Small 0.0.1", {{"allow_observers", Value(1)}}, 9000, true);
	auto& other = t.Add("Other", "G 2");
	other.Join("x", false);
	t.Run(1);
	KT1_CHECK(t.LastCode() == "version" && t.errors.back().At("yourGame").s == "G 2");
	auto& twin = t.Add("Host");
	twin.Join("x", false);
	t.Run(1);
	KT1_CHECK(t.LastCode() == "name");
	twin.Join("not an address", false);
	KT1_CHECK(t.LastCode() == "address");
	auto& guest = t.Add("Guest", "G 1", "a=2");
	guest.Join("x", false);
	auto& watcher = t.Add("Watcher");
	watcher.Join("x", true);
	t.Run(1);
	KT1_CHECK(host.Now()->players.size() == 2 && host.Now()->observers.size() == 1);
	auto& late = t.Add("Late");
	late.Join("x", false);
	t.Run(1);
	KT1_CHECK(host.Now()->players.size() == 2 && host.Now()->observers.size() == 2);   // a full room seats them as an observer
	late.Leave();
	t.Run(1);
	KT1_CHECK(host.Now()->observers.size() == 1);
	guest.Send("ready", V("value", true));
	watcher.Send("ready", V("value", true));
	t.Run(1);
	KT1_CHECK(!host.Now()->players[1].ready && guest.Chat()[guest.Chat().size() - 2].kind == "error");
	watcher.Leave();
	t.Run(1);
	KT1_CHECK(host.Now()->observers.empty());
	host.Leave();
	t.Run(1);
	KT1_CHECK(t.LastCode() == "closed" && guest.Now() == nullptr && host.Now() == nullptr && host.Chat().empty());
	KT1_CHECK(CompareOptionTexts("a=1;b=2", "a=1;b=3")->id == "b" && CompareOptionTexts("a=1", std::nullopt)->player == "nil" && !CompareOptionTexts("x", "x"));
	KT1_CHECK(LobbyName("a b!_-") == "ab_-");
}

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
	for (const char* what: {"add", "remove", "faction", "team", "colour", "difficulty"}) guest.Send("ai", Ai(what, name, Value(4)));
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
	host.Send("ai", Ai("team", "Guest", Value(4)));
	host.Send("ai", Ai("remove", "Guest"));
	host.Send("ai", Ai("remove", "Nobody"));
	t.Run(1);
	for (const auto* l: {&host, &guest, &third}) {
		const auto p = seat(*l, 1);
		KT1_CHECK(p.name == name && p.ai && p.ready && p.faction == "Red" && p.team == 4 && p.colour == 7 && p.difficulty == "cheating");
		KT1_CHECK(seat(*l, 2).name == "Guest" && seat(*l, 2).team == 3 && seat(*l, 2).ready && l->Now()->rated == false);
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
	KT1_CHECK(s.kind == "ai" && s.name == name && s.faction == "Red" && s.team == 4 && s.colour == 7 && s.difficulty == "cheating" && s.level == "hard" && s.password.empty());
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

KT1_CASE("FRONT-ROOM-OBSERVERS-NOCAP", "OBS-05: a room takes any number of observers, as the original's lobby") {
	Room r;
	KT1_CHECK(!r.ObserversAllowed());   // off by default, which counts at the start only
	r.max = 2;
	for (int i = 0; i < 40; ++i) KT1_CHECK(std::string(r.AddObserver("Watcher" + std::to_string(i))).empty());
	KT1_CHECK(r.observers.size() == 40 && std::string(r.AddObserver("Watcher3")) == "lobby.refuse_name");
}

KT1_CASE("FRONT-LOBBY-OBSERVING-HOST", "OBS-06: a host that sits with the observers starts the match and watches it") {
	Table t;
	auto& host = t.Add("Host");
	auto& a = t.Add("A");
	auto& b = t.Add("B");
	host.Host("Big 0.0.1", {{"allow_observers", Value(1)}}, 9000, false);
	host.Send("observe");
	for (auto* l: {&a, &b}) l->Join("x", false);
	t.Run(1);
	KT1_CHECK(host.Now()->Observes("Host") && host.Now()->players.size() == 2);
	a.Send("ready", V("value", true));
	t.Run(1);
	host.Send("start");                                     // B is not ready
	t.Run(1);
	KT1_CHECK(host.Now()->status == "waiting" && t.errors.size() == 1 && t.errors.back().At("text").s == "lobby.all_ready");
	b.Send("ready", V("value", true));
	t.Run(1);
	a.Send("start");                                        // only the host starts
	t.Run(1);
	KT1_CHECK(host.Now()->status == "waiting" && !t.started);
	host.Send("start");
	t.Run(7);
	KT1_CHECK(t.started && t.started->watch && t.started->Own() == -1 && t.started->Armies() == 2 && t.started->Count() == 3 && t.joins.size() == 2 && t.errors.size() == 1);
}

KT1_CASE("FRONT-LOBBY-FREE-TEAM", "lobby-free-team: who takes a seat gets the lowest team number nobody has") {
	Table t;
	auto& host = t.Add("Host");
	auto& guest = t.Add("Guest");
	const auto team = [&host](const std::string& name) {
		for (const auto& p: host.Now()->players) if (p.name == name) return p.team;
		return 0;
	};
	host.Host("Big 0.0.1", {}, 9000, false);
	guest.Join("x", false);
	t.Run(1);
	KT1_CHECK(team("Host") == 1 && team("Guest") == 2);
	host.Send("observe");
	host.Send("seat");
	t.Run(1);
	KT1_CHECK(team("Host") == 1 && team("Guest") == 2);
	t.Add("Third").Join("x", false);
	t.Run(1);
	KT1_CHECK(team("Third") == 3);
	guest.Leave();                                          // its number is free again
	t.Run(1);
	t.Add("Fourth").Join("x", false);
	t.Run(1);
	KT1_CHECK(team("Fourth") == 2 && team("Third") == 3);
}

KT1_CASE("FRONT-LOBBY-PING", "lobby-ping: the host measures each member; every page shows it, and a member's row for the host its own") {
	Table t;
	auto& host = t.Add("Host");
	auto& guest = t.Add("Guest");
	const auto ping = [](const Lobby& l, const std::string& name) {
		for (const auto& p: l.Now()->players) if (p.name == name) return p.ping;
		return -2;
	};
	host.Host("Small 0.0.1", {}, 9000, false);
	KT1_CHECK_EQ(ping(host, "Host"), -1);                   // not measured: no number
	guest.Join("x", false);
	t.Run(2);
	KT1_CHECK_EQ(ping(host, "Guest"), 250);                 // there and back in one of the table's steps
	KT1_CHECK_EQ(ping(guest, "Guest"), 250);
	KT1_CHECK_EQ(ping(guest, "Host"), 250);
	guest.Send("ready", V("value", true));                  // a whole room later the numbers stay
	t.Run(1);
	KT1_CHECK(ping(guest, "Host") == 250 && ping(host, "Guest") == 250);
}

KT1_CASE("FRONT-LOBBY-SEAT-MOVES", "OBS-06: the host moves a player to the observers; an observer takes a free seat") {
	Table t;
	auto& host = t.Add("Host");
	const auto player = [&host](const std::string& name) -> const RoomPlayer* {
		for (const auto& p: host.Now()->players) if (p.name == name) return &p;
		return nullptr;
	};
	auto& guest = t.Add("Guest");
	auto& watcher = t.Add("Watcher");
	host.Host("Small 0.0.1", {{"allow_observers", Value(1)}}, 9000, false);
	guest.Join("x", false);
	watcher.Join("x", true);
	t.Run(1);
	KT1_CHECK(host.Now()->players.size() == 2 && host.Now()->Observes("Watcher"));
	watcher.Send("seat");                                   // both seats taken: refused
	guest.Send("observe", V("name", "Host"));               // only the host moves others
	t.Run(1);
	KT1_CHECK(host.Now()->players.size() == 2 && host.Now()->Observes("Watcher") && player("Host") != nullptr);
	host.Send("observe", V("name", "Guest"));
	t.Run(1);
	KT1_CHECK(player("Guest") == nullptr && host.Now()->Observes("Guest") && guest.Now()->Observes("Guest"));
	guest.Send("ready", V("value", true));                  // now an observer's command
	watcher.Send("seat");
	t.Run(1);
	const auto* seated = player("Watcher");
	KT1_CHECK(seated != nullptr && !host.Now()->Observes("Watcher") && seated->faction == "Grey" && seated->colour == 2 && !seated->ready);
	KT1_CHECK(host.Chat().back().text == "lobby.now_player");
	watcher.Send("observe");                                // a player steps out on their own
	t.Run(1);
	KT1_CHECK(host.Now()->Observes("Watcher") && host.Now()->players.size() == 1);
	watcher.Leave();                                        // left as an observer: removed from the observers
	t.Run(1);
	KT1_CHECK(!host.Now()->Observes("Watcher") && host.Now()->Observes("Guest"));
	Room r;
	r.max = 1;
	r.status = "countdown";
	r.players.push_back({"A", "Grey"});
	KT1_CHECK(std::string(r.ToObserver("A")) == "lobby.refuse_started");
	r.status = "waiting";
	r.options["allow_observers"] = Value(0);                // does not matter for a seat
	KT1_CHECK(std::string(r.ToObserver("B")) == "lobby.refuse_name" && std::string(r.ToObserver("A")).empty() && std::string(r.ToPlayer("A", "Red")).empty());
	KT1_CHECK(r.players.size() == 1 && r.players[0].faction == "Red" && r.observers.empty());
}
