/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/HostLeaves/HostLine.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <random>
#include <set>

using namespace KT1::Core::HostLeaves;
using Do = HostLine::Do;

namespace {

constexpr double TICK_S = 0.02f, STEP_S = 0.1f, KNOCK_S = 0.2f, TABLE_S = 0.5f;
constexpr uint8_t PLAYERLEFT = 39, NAME = 6;
constexpr uint64_t KEY = 0x1122334455667788;
const Raw MATCH_ID{Type::GAMEID, 7, 7, 7}, START{Type::STARTPLAYING, 0, 0, 0, 0};

Address At(int32_t id, uint16_t port = 0) { return {{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 10, 0, 0, static_cast<uint8_t>(id + 1)}, static_cast<uint16_t>(port == 0 ? 8000 + id : port)}; }

struct Mail { double due; Raw bytes; };

// a host's server, as the engine's works: one list for all, and to each player its part of it, in order
struct Server {
	int32_t host = 0, step = -1;
	bool alive = true, begun = true, started = false;
	std::vector<Raw> list;
	Table table;
	double nextStep = 0, nextTable = 0;
};

struct Node {
	int32_t id = 0;
	bool alive = true, loaded = true, here = true, cut = false, noHost = false;   // cut: no line to anybody; noHost: none to the host
	Address at;
	std::unique_ptr<HostLine> line;     // none: the first host
	std::vector<Raw> played, given;
	std::deque<Mail> down, up;          // the line to the host it is on: whole, in order, late
	int32_t on = 0;                     // whose line that is
	double knocked = 0, lastDue = 0;
	Do last = Do::NOTHING;
	int lost = 0, redirected = 0, followed = 0;
	std::set<int32_t> closedTo;         // who cannot connect to a server here, though letters come through
	double hearsSince = 0;              // the first host, without a break
};

struct World {
	std::mt19937 random;
	std::vector<Node> nodes;
	std::map<int32_t, Server> servers;
	struct Letters { double due; Address from, to; Raw bytes; };
	std::vector<Letters> letters;
	double now = 0, lateS, loss;
	uint32_t number = 0;
	HostLine::Rules rules;
	bool tellsClosed = true;            // whether a closed port is reported (a firewall may swallow it)
	bool orders = true;
	int early = 0;                      // takeovers while another player had the living host back

	World(uint32_t seed, int count, double lateS, double loss, HostLine::Rules rules = {120, 30, 60}): random(seed), nodes(count), lateS(lateS), loss(loss), rules(rules) {
		Server& s = servers[0];
		for (int32_t i = 0; i < count; ++i) {
			nodes[i].id = i;
			nodes[i].at = At(i);
			s.table.people.push_back({i, i % 3 != 2, true, i == 0 ? Address{} : At(i), "Mock" + std::to_string(i + 1), {}});
			if (i > 0) nodes[i].line = std::make_unique<HostLine>("v1", At(0), rules, 0);
		}
		s.table.key = KEY;
		for (Node& n : nodes) if (n.id > 0) {
			Post(n, {Type::SETPLAYERNUM, static_cast<uint8_t>(n.id)});
			SendTable(s, n);
		}
		Broadcast(s, MATCH_ID);
		for (uint8_t i = 0; i < count; ++i) Broadcast(s, {NAME, 4, i, 0});
	}
	double Chance() { return random() / 4294967296.0; }
	void Post(Node& to, const Raw& m) {     // on the line, which keeps the order
		to.lastDue = std::max(to.lastDue, now + Chance() * lateS);
		to.down.push_back({to.lastDue, m});
	}
	void SendTable(const Server& s, Node& to) { Post(to, OnTheLine(Line::TABLE, Pack(s.table))); }
	bool OnLine(const Server& s, const Node& n) const { return n.id != s.host && n.on == s.host && n.here; }
	void Broadcast(Server& s, const Raw& m) {
		s.list.push_back(m);
		for (Node& n : nodes) if (OnLine(s, n)) Post(n, m);
		Node& own = nodes[s.host];
		if (own.line == nullptr) own.played.push_back(m);   // the first host plays at once
		else Post(own, m);
	}
	bool Reaches(const Node& a, const Node& b) const {
		if (a.cut || b.cut || !a.alive || !b.alive) return false;
		return !(a.noHost && b.line == nullptr) && !(b.noHost && a.line == nullptr) && !b.closedTo.contains(a.id);
	}
	void Lose(Node& n, bool lost) {
		n.noHost = lost;
		if (!lost) n.hearsSince = now;
	}

	void Kill(int32_t id) {
		nodes[id].alive = false;
		if (const auto it = servers.find(id); it != servers.end()) it->second.alive = false;
		for (Node& n : nodes) if (n.on == id) while (!n.down.empty() && n.down.back().due > now + lateS / 2) n.down.pop_back();   // some of it never left
	}
	void Quit(int32_t id) {
		for (Node& n : nodes) if (OnLine(servers.at(id), n)) Post(n, OnTheLine(Line::LEAVING));
		nodes[id].alive = false;
		servers.at(id).alive = false;
	}

	void Serve(Server& s) {
		if (!s.alive) return;
		for (Node& n : nodes) {
			if (!n.alive || n.on != s.host || (n.id != s.host && !Reaches(n, nodes[s.host]))) continue;
			while (!n.up.empty() && n.up.front().due <= now) {
				const Raw m = n.up.front().bytes;
				n.up.pop_front();
				if (const auto ours = FromTheLine(m); ours && ours->first == Line::JOIN) {
					const auto j = JoinOf(ours->second);
					Rounds r(s.table.round);
					for (const auto& [round, at] : s.table.ends) r.Ended(round, at);
					if (!j || !r.MayJoin(j->round, j->at) || !Missing(s.list, [](const Raw& b) { return Bytes(b); }, j->at, [&](const Raw& b) { Post(n, b); })) {
						Post(n, OnTheLine(Line::REFUSED));
						continue;
					}
					const bool was = std::exchange(n.here, true);
					for (Person& p : s.table.people) if (p.id == n.id) { p.here = true; p.at = n.at; }
					SendTable(s, n);
					if (!was) Broadcast(s, {NAME, 4, static_cast<uint8_t>(n.id), 0});
				} else Broadcast(s, m);
			}
		}
		if (now >= s.nextTable) {
			s.nextTable = now + TABLE_S;
			for (Node& n : nodes) if (OnLine(s, n)) SendTable(s, n);
		}
		for (; s.begun && now >= s.nextStep; s.nextStep += STEP_S) {
			if (!std::exchange(s.started, true)) Broadcast(s, START);
			Raw m{Type::NEWFRAME};
			if (++s.step % 16 == 0) {
				m.assign(1 + sizeof(s.step), Type::KEYFRAME);
				std::memcpy(m.data() + 1, &s.step, sizeof(s.step));
			}
			Broadcast(s, m);
		}
	}
	void Give(Node& n) {
		Raw m{Type::COMMAND, 8, 0, static_cast<uint8_t>(n.id), 0, 0, 0, 0};
		std::memcpy(m.data() + 4, &++number, sizeof(number));
		n.given.push_back(m);
		Send(n, m);
	}
	void Send(Node& n, const Raw& m) {
		if (n.line == nullptr) Broadcast(servers.at(n.id), m);
		else if (n.line->Sent(m, now)) n.up.push_back({now + Chance() * lateS, m});
	}
	void Lead(Node& n) {
		const int32_t left = n.line->Left();
		for (const Node& o : nodes) early += left == 0 && o.id != n.id && o.line != nullptr && o.on == 0 && Reaches(o, nodes[0]) && now - o.hearsSince > 2 * KNOCK_S + 2 * lateS;
		if (n.line->Fresh()) for (const Mail& m : n.down) n.line->Rest(m.bytes);
		Server s;
		s.host = n.id;
		s.table = *n.line->Known();
		n.line->List().After({}, [&](Bytes m) { s.list.emplace_back(m.begin(), m.end()); });
		s.step = n.line->List().End().step;
		s.nextStep = now;
		s.begun = s.started = n.line->List().End().Begun();
		n.on = n.id;
		n.down.clear();
		n.up.clear();
		if (n.line->Fresh()) {
			n.played.clear();
			for (const Raw& m : s.list) Post(n, m);
		}
		for (Node& o : nodes) if (o.id != n.id && o.on != n.id) o.here = false;   // until it joins
		servers[n.id] = std::move(s);
		Broadcast(servers[n.id], {PLAYERLEFT, static_cast<uint8_t>(left), 0});
		for (const Raw& m : n.line->Again()) n.up.push_back({now, m});
	}
	void Run(Node& n) {
		if (!n.alive || n.line == nullptr) return;
		HostLine& line = *n.line;
		const bool own = n.on == n.id;
		const auto server = servers.find(n.on);
		const bool reached = own || (server != servers.end() && server->second.alive && Reaches(n, nodes[n.on]));
		// the line's own small talk: it shows that the host is there, or that nobody listens
		if (!own && now - n.knocked >= KNOCK_S) {
			n.knocked = now;
			if (reached) line.Heard(now);
			else if (!nodes[n.on].alive && !n.cut && tellsClosed) line.Closed(now);
		}
		// what the server had sent before it died still arrives
		if (n.loaded && !n.cut && !(n.noHost && n.on == 0)) {
			while (!n.down.empty() && n.down.front().due <= now && !line.Halted()) {
				const Raw m = n.down.front().bytes;
				n.down.pop_front();
				if (line.Read(m, now) == HostLine::Take::PASS && Listed(m[0])) n.played.push_back(m);
				for (const Raw& a : line.Again()) n.up.push_back({now, a});
			}
		}
		n.last = line.Update(now, n.loaded);
		if (n.last != Do::LEAD) for (const Raw& a : line.Again()) n.up.push_back({now, a});
		for (const auto& o : line.Mail()) if (!n.cut && Chance() >= loss) letters.push_back({now + Chance() * lateS, n.at, o.to, o.bytes});
		switch (n.last) {
			case Do::FOLLOW: case Do::REDIRECT:
				for (const Node& h : nodes) if (h.at == line.At()) n.on = h.id;
				n.down.clear();
				n.up.clear();
				n.lastDue = now;
				if (n.last == Do::FOLLOW) {
					++n.followed;
					if (!line.List().End().Begun()) n.played.clear();
					n.up.push_back({now + Chance() * lateS, line.Hello()});
				} else ++n.redirected;
				break;
			case Do::LEAD: Lead(n); break;
			case Do::LOST: ++n.lost; break;
			default: break;
		}
	}
	void Tick() {
		now += TICK_S;
		for (auto& [_, s] : servers) Serve(s);
		for (std::size_t i = 0; i < letters.size();) {
			if (letters[i].due > now) { ++i; continue; }
			const Letters l = letters[i];
			letters.erase(letters.begin() + static_cast<std::ptrdiff_t>(i));
			for (Node& n : nodes) {
				if (n.at != l.to || !n.alive || n.cut || n.line == nullptr) continue;
				n.line->Letters(l.from, l.bytes);
			}
		}
		for (Node& n : nodes) {
			if (orders && n.alive && n.loaded && n.id % 3 != 2 && Chance() < 0.1f && (n.line == nullptr || !n.lost)) Give(n);
			Run(n);
		}
	}
	void For(double seconds) { for (const double end = now + seconds; now < end;) Tick(); }
	// seconds until `done`, or -1
	double Until(const std::function<bool()>& done, double most = 60) {
		for (const double from = now; now - from < most; Tick()) if (done()) return now - from;
		return -1;
	}
	int Leaders() const { int n = 0; for (const auto& [id, s] : servers) n += s.alive && s.host != 0; return n; }
	Server* Current() { for (auto& [id, s] : servers) if (s.alive) return &s; return nullptr; }
	// everyone still in the match is on the one server
	bool Settled() {
		const Server* s = Current();
		if (s == nullptr || Leaders() > 1) return false;
		for (const Node& n : nodes) if (n.alive && !n.lost && !n.cut && (n.on != s->host || (n.line != nullptr && n.line->Halted()) || (n.id != s->host && !n.here))) return false;
		return true;
	}
	void Same(KT1::Test::Case& testCase, const std::string& where) {
		orders = false;
		For(3 + 4 * lateS);
		Server* s = Current();
		KT1_CHECK_MSG(s != nullptr, where + ": no server");
		if (s == nullptr) return;
		s->begun = false;
		For(2 + 4 * lateS);
		KT1_CHECK_MSG(std::count(s->list.begin(), s->list.end(), START) == 1 && std::count(s->list.begin(), s->list.end(), MATCH_ID) == 1, where + ": the start or the match's number is lost or doubled");
		for (const Node& n : nodes) {
			if (!n.alive || n.lost) continue;
			KT1_CHECK_MSG(n.played == s->list, where + ": player " + std::to_string(n.id) + " has another list (" + std::to_string(n.played.size()) + " of " + std::to_string(s->list.size()) + ")");
			std::vector<Raw> mine;
			for (const Raw& m : s->list) if (m[0] == Type::COMMAND && m[3] == n.id) mine.push_back(m);
			KT1_CHECK_MSG(mine == n.given, where + ": player " + std::to_string(n.id) + ": orders lost, doubled or out of order (" + std::to_string(mine.size()) + " of " + std::to_string(n.given.size()) + ")");
		}
	}
};

} // namespace

KT1_CASE("HOSTLEAVES-QUIT", "the host quits: within two seconds the others play on, alike, with every order once") {
	for (uint32_t seed = 1; seed <= 60; ++seed) {
		const std::string where = "seed " + std::to_string(seed);
		World w(seed, 2 + seed % 7, 0.03f, 0.02f);
		w.For(4 + seed % 5);
		w.Quit(0);
		const double took = w.Until([&] { return w.Settled(); });
		KT1_CHECK_MSG(took >= 0 && took < 2, where + ": " + std::to_string(took) + " s");
		w.For(3);
		w.Same(testCase, where);
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-KILL", "the host's process is killed, on a line with lag and loss; then the next host, and the next") {
	for (uint32_t seed = 1; seed <= 60; ++seed) {
		const std::string where = "seed " + std::to_string(seed);
		World w(seed, 5 + seed % 4, 0.15f, 0.1f);
		w.For(4 + seed % 5);
		for (int i = 0; i < 3; ++i) {
			w.Kill(w.Current()->host);
			const double took = w.Until([&] { return w.Settled(); });
			KT1_CHECK_MSG(took >= 0 && took < 12, where + ", host " + std::to_string(i + 1) + ": " + std::to_string(took) + " s");
			if (took < 0) return;
			w.For(2);
		}
		w.Same(testCase, where);
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-WALL", "a firewall hides that the host is gone: it is dropped by the rule for a silent player, or by vote") {
	World w(7, 4, 0.03f, 0.02f, {20, 30, 8});
	w.tellsClosed = false;
	w.For(4);
	w.Kill(0);
	const double took = w.Until([&] { return w.Settled(); });
	KT1_CHECK_MSG(took > 18 && took < 23, std::to_string(took) + " s");
	w.Same(testCase, "silent");

	World v(8, 5, 0.03f, 0.02f, {60, 30, 8});
	v.tellsClosed = false;
	v.For(4);
	v.Kill(0);
	const auto Vote = [&](Node& n, const char* text) {
		Raw m{54, 0, 0, 0, 0, 0, 0};
		for (const char* c = text; *c != 0; ++c) m.push_back(static_cast<uint8_t>(*c));
		m.push_back(0);
		m.push_back('0');
		m.push_back(0);
		KT1_CHECK(!n.line->Sent(m, v.now));   // never on the dead line
	};
	v.For(5);
	for (Node& n : v.nodes) if (n.line) Vote(n, "kt1eject");   // too early: counts for nothing
	v.For(5);
	KT1_CHECK_EQ(v.Leaders(), 0);
	const auto Quiet = [&](int player) { return v.nodes[1].line->Silence(player, v.now); };   // the connection window counts by this
	KT1_CHECK(Quiet(0) > 9 && Quiet(0) < 11);
	KT1_CHECK_EQ(Quiet(3), 0.0f);
	Vote(v.nodes[1], "kt1eject");              // 1, 3 and 4 play: two of three
	v.For(1);
	KT1_CHECK_EQ(v.Leaders(), 0);
	Vote(v.nodes[4], "kt1eject");
	const double voted = v.Until([&] { return v.Settled(); });
	KT1_CHECK_MSG(voted >= 0 && voted < 2, std::to_string(voted) + " s");
	v.Same(testCase, "vote");
	KT1_CHECK_EQ(Quiet(0), 0.0f);
}

KT1_CASE("HOSTLEAVES-OWNLINE", "a player whose own line to the host is broken takes nothing over, and plays on when it is back") {
	World w(3, 4, 0.03f, 0, {10, 30, 8});
	w.For(4);
	w.nodes[1].noHost = true;
	w.For(20);
	KT1_CHECK_EQ(w.Leaders(), 0);
	KT1_CHECK(w.nodes[1].line->Halted() && !w.nodes[1].line->Handles());   // the engine's own timeout counts
	KT1_CHECK(w.nodes[2].line->Handles() && !w.nodes[2].line->Halted());
	w.nodes[1].noHost = false;
	w.For(2);
	KT1_CHECK(!w.nodes[1].line->Halted() && w.nodes[1].line->Handles());
	w.Same(testCase, "back");

	// nobody can be reached any more: as in the original, each side goes on without the other
	World c(4, 4, 0.03f, 0, {10, 30, 8});
	c.For(4);
	c.nodes[3].cut = true;
	c.For(20);
	KT1_CHECK_EQ(c.Leaders(), 1);
	KT1_CHECK(c.nodes[3].on == 3 && c.nodes[1].on == 0 && c.nodes[2].on == 0);
}

KT1_CASE("HOSTLEAVES-BACK", "the host lives: whoever has its line back stops the takeover, and those who hear it stay with it") {
	for (uint32_t seed = 1; seed <= 60; ++seed) {
		const std::string where = "seed " + std::to_string(seed);
		World w(seed, 3 + seed % 4, 0.1f, seed % 2 == 0 ? 0.3f : 0, {10, 30, 60});
		w.For(3);
		std::vector<double> back(w.nodes.size(), 0);     // when each has the host again; 0: its line never broke
		for (std::size_t i = 1; i < back.size(); ++i) if (i > 1 || seed % 3 == 0) {
			w.Lose(w.nodes[i], true);
			back[i] = w.now + 9 + 8 * w.Chance();
		}
		for (const double end = w.now + 20; w.now < end; w.Tick())
			for (std::size_t i = 1; i < back.size(); ++i) if (w.nodes[i].noHost && w.now >= back[i]) w.Lose(w.nodes[i], false);
		w.For(20);
		if (seed % 3 != 0) KT1_CHECK_MSG(w.Leaders() == 0, where + ": a takeover, though player 1 heard the host all the time");
		if (seed % 2 != 0) KT1_CHECK_MSG(w.early == 0, where + ": a takeover, though a player had the host back");
		for (const Node& n : w.nodes) KT1_CHECK_MSG(n.line == nullptr || (n.lost == 0 && !n.line->Halted()), where + ": player " + std::to_string(n.id) + " does not play on");
		if (w.Leaders() == 0) w.Same(testCase, where);
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-CLOSED", "the best player's server cannot be reached, though its letters arrive: the others go on with the next one") {
	for (uint32_t seed = 1; seed <= 40; ++seed) {
		const std::string where = "seed " + std::to_string(seed);
		const auto Play = [&](int32_t closed, const std::set<int32_t>& to) {
			auto w = std::make_unique<World>(seed, 4 + seed % 3, 0.1f, 0.05f);
			if (closed > 0) w->nodes[closed].closedTo = to;
			w->For(4);
			w->Kill(0);
			w->Until([&] { return w->Leaders() > 0; });
			return w;
		};
		const int32_t best = Play(0, {})->Current()->host;    // who leads with this seed
		std::set<int32_t> all;
		for (int32_t i = 1; i < 4 + static_cast<int32_t>(seed % 3); ++i) if (i != best) all.insert(i);
		auto w = Play(best, all);
		KT1_CHECK_EQ(w->Current()->host, best);
		const auto Together = [&] {     // all but that one, on one server
			int32_t on = -1;
			for (const int32_t id : all) {
				const Node& n = w->nodes[id];
				if (n.on == best || n.on == 0 || (on >= 0 && n.on != on) || n.line->Halted()) return false;
				on = n.on;
			}
			return true;
		};
		const double took = w->Until(Together);
		KT1_CHECK_MSG(took >= 0 && took < 12, where + ": " + std::to_string(took) + " s");
		w->For(100);
		KT1_CHECK_MSG(Together(), where + ": they did not stay together");
		for (const int32_t id : all) KT1_CHECK_MSG(w->nodes[id].followed <= 3, where + ": " + std::to_string(w->nodes[id].followed) + " changes of host");
		w->Kill(best);
		w->Same(testCase, where);

		// one of the others can reach it: they are a match, and nobody waits for ever
		all.erase(all.begin());
		auto half = Play(best, all);
		half->For(60);
		for (const Node& n : half->nodes) if (n.alive) KT1_CHECK_MSG(n.lost > 0 || !n.line->Halted(), where + ": player " + std::to_string(n.id) + " waits for ever");
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-LOADING", "the host leaves while the match loads: all who still load are waited for, and hear everything again") {
	for (uint32_t seed = 1; seed <= 20; ++seed) {
		const std::string where = "seed " + std::to_string(seed);
		World w(seed, 5, 0.05f, 0.05f);
		w.orders = false;
		w.servers[0].begun = false;
		for (Node& n : w.nodes) n.loaded = n.id == 0;
		w.For(1);
		w.Quit(0);
		for (const int32_t id : {4, 2, 1, 3}) {
			w.For(2);
			w.nodes[id].loaded = true;
			w.Send(w.nodes[id], {NAME, 4, static_cast<uint8_t>(id), 0});
		}
		const double took = w.Until([&] { return w.Settled(); });
		KT1_CHECK_MSG(took >= 0 && took < 6, where + ": " + std::to_string(took) + " s");
		if (took < 0) return;
		w.For(2);
		Server& s = *w.Current();
		for (uint8_t id = 1; id < 5; ++id) {   // the new host has heard from each that it is ready
			std::size_t left = 0;
			while (left < s.list.size() && s.list[left][0] != PLAYERLEFT) ++left;
			KT1_CHECK_MSG(std::find(s.list.begin() + static_cast<std::ptrdiff_t>(left), s.list.end(), Raw{NAME, 4, id, 0}) != s.list.end(), where + ": nobody knows that " + std::to_string(id) + " is ready");
		}
		s.nextStep = w.now;
		s.begun = w.orders = true;
		w.For(3);
		w.Same(testCase, where);
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-STUCK", "the one who should lead says so, but cannot begin: the others go on without it, and it comes in later") {
	for (uint32_t seed = 1; seed <= 20; ++seed) for (const bool loading : {true, false}) {
		const std::string where = "seed " + std::to_string(seed) + (loading ? " loading" : " playing");
		World w(seed, 4, 0.05f, 0.05f, {120, 10, 60});
		w.orders = false;
		w.servers[0].begun = !loading;
		w.For(loading ? 1 : 4);
		w.servers[0].begun = false;
		w.For(1);                       // all have the same list: the lowest number leads
		w.nodes[1].loaded = false;
		w.Quit(0);
		w.For(1);
		w.nodes[1].line->Read(OnTheLine(Line::LEAVING), w.now);   // it has heard that too, and then its game stands still
		const double took = w.Until([&] { return w.Leaders() == 1 && w.nodes[2].on == w.nodes[3].on && w.nodes[3].on > 1; });
		KT1_CHECK_MSG(took >= 0 && took < 30, where + ": " + std::to_string(took) + " s");
		if (took < 0) return;
		w.nodes[1].loaded = true;
		const bool in = w.Until([&] { return w.Settled(); }, 10) >= 0;
		std::string how = " leaders " + std::to_string(w.Leaders()) + " took " + std::to_string(took);
		for (const Node& n : w.nodes) if (n.line) how += "; " + std::to_string(n.id) + " on " + std::to_string(n.on) + (n.here ? " here" : "") + (n.line->Halted() ? " halted" : "") + (n.lost > 0 ? " lost" : "") + " follows " + std::to_string(n.followed);
		KT1_CHECK_MSG(in, where + ": it does not come in:" + how);
		if (!in) return;
		Server& s = *w.Current();
		s.nextStep = w.now;
		s.begun = w.orders = true;
		w.For(3);
		w.Same(testCase, where);
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-START", "the host leaves around the first step: the match starts once for everyone, and all go on alike") {
	for (uint32_t seed = 1; seed <= 150; ++seed) {
		const std::string where = "seed " + std::to_string(seed);
		World w(seed, 4, 0.2f, 0.05f);
		w.orders = false;
		w.servers[0].begun = false;
		w.For(1);
		w.servers[0].nextStep = w.now;
		w.servers[0].begun = true;
		w.For(w.Chance() * 0.4f);
		if (seed % 2 == 0) w.Kill(0);
		else w.Quit(0);
		const double took = w.Until([&] { return w.Settled(); });
		KT1_CHECK_MSG(took >= 0 && took < 12, where + ": " + std::to_string(took) + " s");
		if (took < 0) return;
		Server& s = *w.Current();
		if (!s.begun) s.nextStep = w.now;
		s.begun = w.orders = true;
		w.For(3);
		w.Same(testCase, where);
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-REJOIN", "a player drops out, the host leaves, the player comes back to the old address and finds the new host") {
	World w(5, 5, 0.03f, 0.05f);
	w.For(4);
	Node& gone = w.nodes[4];
	const auto memory = gone.line->ToRemember("Mock5");
	KT1_CHECK(memory && !gone.line->ToRemember("Mock5"));   // only when it has changed
	if (!memory) return;
	KT1_CHECK(memory->others.size() == 4 && memory->me == 4 && memory->hosts == std::vector<Address>{At(0)});
	w.Kill(4);
	w.For(1);
	for (Person& p : w.servers[0].table.people) if (p.id == 4) p.here = false;
	gone.here = false;
	w.For(1);
	w.Quit(0);
	KT1_CHECK(w.Until([&] { return w.Settled(); }) >= 0);
	const auto read = MemoryOf(Text(*memory));
	KT1_CHECK(read && read->key == memory->key && read->me == 4 && read->name == "Mock5" && read->others == memory->others && read->hosts == memory->hosts);
	gone.line = std::make_unique<HostLine>("v1", At(0), w.rules, w.now);
	gone.line->Remembered(*read);
	gone.down.clear();         // a new process
	gone.up.clear();
	gone.alive = true;
	gone.at = At(4, 9000);     // another port than before
	gone.on = 0;
	KT1_CHECK(w.Until([&] { return gone.redirected == 1; }, 5) >= 0);
	KT1_CHECK(gone.line->At() == w.nodes[w.Current()->host].at);
	HostLine other("v1", At(9), w.rules, 0);
	other.Remembered(*read);                                  // another match's host
	KT1_CHECK(other.Update(5, true) == Do::NOTHING && other.Mail().empty());
}

KT1_CASE("HOSTLEAVES-OVER", "a host that leaves after the match has been decided, or before a table came, ends it as before") {
	HostLine a("v1", At(0), {120, 30, 60}, 0);
	KT1_CHECK(!a.Handles() && a.Read(OnTheLine(Line::LEAVING), 1) == HostLine::Take::EAT && !a.Halted());
	World w(6, 3, 0.03f, 0);
	w.For(2);
	HostLine& b = *w.nodes[1].line;
	KT1_CHECK(b.Handles());
	b.Over();
	KT1_CHECK(b.Read(OnTheLine(Line::LEAVING), w.now) == HostLine::Take::EAT && !b.Halted() && !b.Handles());
	KT1_CHECK(b.Read(Raw{Type::QUIT, 3, 0}, w.now) == HostLine::Take::PASS);
}

KT1_CASE("HOSTLEAVES-WIRE", "what is packed comes out alike, and a cut or foreign message gives nothing") {
	Table t{KEY, 3, 2, Switched::NO_PAUSE, {{1, {500, 4}}, {2, {900, 0}}}, {{0, true, false, {}, "", {}}, {7, false, true, At(7), "Ann\xc3\xa9", {}}}};
	t.people[1].password[31] = 9;
	t.people[1].barred = Barred::DRAW;
	const Raw m = OnTheLine(Line::TABLE, Pack(t));
	uint16_t size = 0;
	std::memcpy(&size, m.data() + 1, sizeof(size));
	KT1_CHECK(m[0] == Type::HOSTLINE && size == m.size());
	const auto line = FromTheLine(m);
	const auto back = line ? TableOf(line->second) : std::nullopt;
	KT1_CHECK(back && back->key == t.key && back->round == 3 && back->host == 2 && back->ends == t.ends && back->people.size() == 2);
	if (back) KT1_CHECK(back->Find(7)->name == t.people[1].name && back->Find(7)->at == At(7) && back->Find(7)->password == t.people[1].password && back->Find(7)->barred == Barred::DRAW && back->switched == Switched::NO_PAUSE && !back->Find(7)->plays && back->Find(5) == nullptr);
	for (std::size_t n = 0; line && n < line->second.size(); ++n) KT1_CHECK(!TableOf(line->second.first(n)));
	KT1_CHECK(!FromTheLine(Raw{Type::COMMAND, 4, 0, 1}));

	Letter l;
	l.kind = Letter::Kind::HOST_IS;
	l.key = KEY;
	l.from = 3;
	l.round = 2;
	l.at = {77, 5};
	l.told = l.gone = true;
	l.host = At(2);
	const Raw d = Pack(l);
	const auto r = LetterOf(d);
	KT1_CHECK(r && r->kind == l.kind && r->key == KEY && r->from == 3 && r->round == 2 && r->at == l.at && r->told && r->gone && !r->hearsHost && r->host == At(2));
	for (std::size_t n = 0; n < d.size(); ++n) KT1_CHECK(!LetterOf(Bytes(d).first(n)));
	KT1_CHECK(!LetterOf(Raw(40, 0xff)));

	const Address own{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 127, 0, 0, 1}, 5000};
	KT1_CHECK(own.Loopback() && !At(1).Loopback());
	KT1_CHECK((own.SeenFrom(At(3)) == Address{At(3).ip, 5000}) && own.SeenFrom(own) == own && At(1).SeenFrom(At(3)) == At(1));
}

KT1_CASE("HOSTLEAVES-SEAT", "nobody takes the place of a player who is there: not with its number and the match's key alone") {
	const Address owner = At(2), thief = At(3);
	KT1_CHECK(!MayTake({false, false, 0.2f, owner}, thief) && !MayTake({false, false, 4.9f, owner}, Address{}) && !MayTake({}, {}));
	KT1_CHECK(MayTake({false, false, 0.2f, owner}, owner));                // the owner, on a new line from the same address
	KT1_CHECK(MayTake({false, false, 5, owner}, At(2, 9000)));             // its old line is dead: from another address
	KT1_CHECK(MayTake({true, false, 0, owner}, At(2, 9000)) && MayTake({false, true, 0, {}}, At(2, 9000)));
}

KT1_CASE("HOSTLEAVES-MISSING", "the new server finds what a player misses, and refuses a place that is not in its list") {
	const std::vector<Raw> list{{NAME, 4, 0, 0}, {Type::NEWFRAME}, {Type::COMMAND, 4, 0, 1}, {Type::PING, 0}, {Type::COMMAND, 4, 0, 2}, {Type::NEWFRAME}};
	const auto From = [&](Position at) {
		int n = 0;
		return Missing(list, [](const Raw& b) { return Bytes(b); }, at, [&](const Raw&) { ++n; }) ? n : -1;
	};
	KT1_CHECK_EQ(From({}), 5);
	KT1_CHECK_EQ(From({-1, 7}), 5);     // before step 0 places do not count: everything
	KT1_CHECK_EQ(From({0, 0}), 3);
	KT1_CHECK_EQ(From({0, 1}), 2);
	KT1_CHECK_EQ(From({0, 2}), 1);
	KT1_CHECK_EQ(From({1, 0}), 0);
	KT1_CHECK_EQ(From({0, 3}), -1);
	KT1_CHECK_EQ(From({1, 1}), -1);
}
