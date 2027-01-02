/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end cases: a table of lobbies joined by pipes instead of sockets.

#ifndef KT1_TEST_FRONT_LOBBY_FIXTURE_H
#define KT1_TEST_FRONT_LOBBY_FIXTURE_H

#include "Game/KT1/Core/Front/Lobby.h"

namespace KT1::Test::Front {

using namespace KT1::Core::Front;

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
struct LostSocket final: LobbySocket {                // a host name nobody knows
	bool Connected() override { return false; }
	bool Failed(std::string& why) override { why = "host not found"; return true; }
	int Send(std::string_view) override { return 0; }
	int Receive(char*, int) override { return 0; }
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
	bool listening = true, known = true;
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
			if (!known) return std::make_unique<LostSocket>();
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

inline Value V(const char* key, const Value& v) {
	Value t = Value::Table();
	t.Set(key, v);
	return t;
}

} // namespace KT1::Test::Front

#endif
