/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/HostLeaves/OrderCopies.h"
#include "Game/KT1/Core/HostLeaves/Takeover.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cstring>
#include <random>

using namespace KT1::Core::HostLeaves;
using Message = std::vector<uint8_t>;
using Do = Takeover::Do;

namespace {

constexpr double TICK_S = 0.02f;

// the network between the players: late, lossy, but every question is repeated
struct Net {
	struct Mail { double due; int32_t from, to; bool announces; Report report; Announcement announcement; };
	std::mt19937& random;
	double lateS, loss;
	std::vector<Mail> mail;

	double Chance() { return random() / 4294967296.0; }
	void Send(int32_t from, int32_t to, const Report& r, double now) { if (Chance() >= loss) mail.push_back({now + Chance() * lateS, from, to, false, r, {}}); }
	void Send(int32_t from, int32_t to, const Announcement& a, double now) { if (Chance() >= loss) mail.push_back({now + Chance() * lateS, from, to, true, {}, a}); }
};

struct Player {
	int32_t id = 0;
	bool alive = true;
	double noticed = 0;
	Journal list;
	OrderCopies copies;
	std::vector<Message> given;   // every order this player gave, in order
	std::optional<Takeover> talk;

	void Receive(Bytes m) { list.Add(m); copies.Came(m); }
	Message Give(uint32_t number) {
		Message m{Type::COMMAND, 8, 0, static_cast<uint8_t>(id), 0, 0, 0, 0};
		std::memcpy(m.data() + 4, &number, sizeof(number));
		given.push_back(m);
		copies.Sent(m);
		return m;
	}
};

std::vector<Message> Contents(const Journal& j) {
	std::vector<Message> out;
	j.After({}, [&](Bytes m) { out.emplace_back(m.begin(), m.end()); });
	return out;
}
void Fill(const Player& from, Player& to) {
	const Position at = to.list.End();
	from.list.After(at, [&](Bytes m) { to.Receive(m); });
}

// one match: the host orders everything, then dies with orders on their way
struct Match {
	std::mt19937 random;
	std::vector<Player> players;
	int32_t host = 0, round = 1, step = -1;
	uint32_t number = 0;

	Match(uint32_t seed, int count): random(seed), players(count) { for (int i = 0; i < count; ++i) players[i].id = i; }
	uint32_t Dice(uint32_t sides) { return random() % sides; }

	void Step() {
		Message m{Type::NEW_FRAME};
		if (++step % 16 == 0) {
			m.assign(1 + sizeof(step), Type::KEYFRAME);
			std::memcpy(m.data() + 1, &step, sizeof(step));
		}
		players[host].Receive(m);
	}
	// the host's list grows; the others receive some of it, and their orders reach the host after a while
	void Play(int ticks, std::vector<std::vector<Message>> onTheWay) {
		onTheWay.resize(players.size());
		for (int t = 0; t < ticks; ++t) {
			for (Player& p : players) {
				if (!p.alive) continue;
				auto& line = onTheWay[p.id];
				if (Dice(3) == 0) line.push_back(p.Give(++number));
				for (uint32_t n = Dice(3); n > 0 && !line.empty(); --n) {
					players[host].Receive(line.front());
					line.erase(line.begin());
				}
				if (p.id == host) continue;
				const Position at = p.list.End();
				uint32_t most = Dice(6);
				players[host].list.After(at, [&](Bytes m) { if (most > 0) { --most; p.Receive(m); } });
			}
			Step();
		}
	}
	// the host is gone: talk until the new one begins. Returns the seconds it took, or -1
	double TakeOver(double lateS, double loss, double apartS) {
		Net net{random, lateS, loss, {}};
		players[host].alive = false;
		std::vector<Member> all;
		for (const Player& p : players) if (p.alive) all.push_back({p.id, p.id % 3 != 2});
		for (Player& p : players) p.noticed = apartS * net.Chance();
		for (double now = 0; now < 30; now += TICK_S) {
			for (Player& p : players) {
				if (!p.alive || now < p.noticed) continue;
				if (!p.talk) p.talk.emplace(Member{p.id, p.id % 3 != 2}, all, round, p.list.End(), now);
				for (std::size_t i = 0; i < net.mail.size();) {
					if (net.mail[i].to != p.id || net.mail[i].due > now) { ++i; continue; }
					const auto m = net.mail[i];
					net.mail.erase(net.mail.begin() + i);
					if (!m.announces) p.talk->Heard(m.from, m.report, now);
					else if (!p.talk->Announced(m.from, m.announcement)) net.Send(p.id, m.from, p.talk->Mine(), now);
				}
				const Do what = p.talk->Decide(now);
				if (p.talk->AskNow(now)) {
					for (const Member& other : all) {
						if (other.id == p.id) continue;
						if (what == Do::LEAD) net.Send(p.id, other.id, p.talk->Announce(), now);
						else net.Send(p.id, other.id, p.talk->Mine(), now);
					}
				}
				if (what == Do::FOLLOW) {
					Player& h = players[p.talk->Host()];
					if (h.talk && h.talk->Host() == h.id && net.Chance() * lateS < 0.02f) {
						Fill(h, p);
						p.talk->Filled(p.list.End());
						h.talk->Joined(p.id);
					}
				}
				if (what == Do::LEAD && p.talk->MayBegin(now)) {
					Begin(p.id);
					return now;
				}
			}
		}
		return -1;
	}
	void Begin(int32_t leader) {
		players[leader].talk->Begin();
		const uint8_t gone = static_cast<uint8_t>(host);
		host = leader;
		++round;
		step = players[host].list.End().step;
		players[host].Receive(Message{39, gone, 0});
		std::vector<std::vector<Message>> again(players.size());
		for (Player& p : players) {
			if (!p.alive) continue;
			Fill(players[host], p);
			p.talk.reset();
			again[p.id] = p.copies.Take();
			for (const Message& m : again[p.id]) p.copies.Sent(m);
		}
		Play(40, again);
	}
	void Finish(KT1::Test::Case& testCase) {
		// everything still on its way arrives: first what the host has sent, then what it has not had yet
		for (Player& p : players) if (p.alive) Fill(players[host], p);
		for (Player& p : players) if (p.alive) for (const Message& m : p.copies.Take()) players[host].Receive(m);
		for (Player& p : players) if (p.alive) Fill(players[host], p);
		const auto all = Contents(players[host].list);
		for (const Player& p : players) {
			if (p.alive) KT1_CHECK_MSG(Contents(p.list) == all, "player " + std::to_string(p.id) + " has another list");
			std::vector<Message> mine;
			for (const Message& m : all) if (m[0] == Type::COMMAND && m[3] == p.id) mine.push_back(m);
			if (p.alive) KT1_CHECK_MSG(mine == p.given, "player " + std::to_string(p.id) + ": orders lost, doubled or out of order");
			else KT1_CHECK(mine.size() <= p.given.size() && std::equal(mine.begin(), mine.end(), p.given.begin()));
		}
		int32_t steps = -1;
		for (const Message& m : all) steps += m[0] == Type::NEW_FRAME || m[0] == Type::KEYFRAME;
		KT1_CHECK_EQ(steps, step);
	}
};

Report At(Position at) { return {1, at, false}; }

} // namespace

KT1_CASE("HOSTLEAVES-RANDOM", "the host dies at any moment: the longest list leads, all go on alike, no order is lost or doubled") {
	for (uint32_t seed = 1; seed <= 400; ++seed) {
		Match m(seed, 3 + seed % 6);
		m.Play(30 + m.Dice(60), {});
		Position most;
		for (const Player& p : m.players) if (p.id != m.host) most = std::max(most, p.list.End());
		const double took = m.TakeOver(0.2f, 0.2f, 1.0f);
		KT1_CHECK_MSG(took >= 0, "seed " + std::to_string(seed) + ": nobody took over");
		if (took < 0) return;
		bool found = false;
		const int32_t leader = m.host;
		m.players[leader].list.After(most, [&](Bytes b) { found = found || b[0] == 39; });
		KT1_CHECK_MSG(found, "seed " + std::to_string(seed) + ": a played step was lost");
		m.Finish(testCase);
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-AGAIN", "the new host dies too, and the one after it") {
	for (uint32_t seed = 1; seed <= 200; ++seed) {
		Match m(seed, 5 + seed % 4);
		m.Play(40, {});
		for (int i = 0; i < 3; ++i) {
			const double took = m.TakeOver(0.2f, 0.1f, 0.5f);
			KT1_CHECK_MSG(took >= 0, "seed " + std::to_string(seed) + ": nobody took over");
			if (took < 0) return;
		}
		m.Finish(testCase);
		if (testCase.Failed()) return;
	}
}

KT1_CASE("HOSTLEAVES-FAST", "after a crash on a local network the others go on within a second") {
	for (uint32_t seed = 1; seed <= 50; ++seed) {
		Match m(seed, 4);
		m.Play(40, {});
		const double took = m.TakeOver(0.01f, 0, 0.1f);
		KT1_CHECK_MSG(took >= 0 && took < 1, "seed " + std::to_string(seed) + ": " + std::to_string(took) + " s");
	}
}

KT1_CASE("HOSTLEAVES-CHOICE", "the furthest leads; then a player before an observer, then the lowest number") {
	const Candidate longest{5, false, {10, 2}}, shorter{1, true, {10, 1}}, watcher{1, false, {10, 1}}, later{2, true, {10, 1}};
	KT1_CHECK(Before(longest, shorter) && !Before(shorter, longest));
	KT1_CHECK(Before(later, watcher) && !Before(watcher, later));
	KT1_CHECK(Before(shorter, later) && !Before(later, shorter) && !Before(shorter, shorter));
}

KT1_CASE("HOSTLEAVES-HEARD", "nobody takes over while one of them still hears the host") {
	Takeover t({1}, {{1}, {2}, {3}}, 1, {10, 0}, 0);
	t.Heard(3, At({10, 0}), 0.1f);
	for (double now = 0.1f; now < 20; now += 0.1f) {
		t.Heard(2, {1, {}, true}, now);
		KT1_CHECK(t.Decide(now) == Do::RECONNECT);
	}
	KT1_CHECK(t.Decide(22) == Do::WAIT);       // now 2 is silent as well: three seconds more for it
	KT1_CHECK(t.Decide(24) == Do::LEAD);
	Takeover back({1}, {{1}, {2}}, 1, {10, 0}, 0);
	back.HostBack();
	KT1_CHECK(back.Mine().hearsHost && back.Decide(9) == Do::RECONNECT);
}

KT1_CASE("HOSTLEAVES-SILENT", "one who does not answer is waited for three seconds; a chosen one that falls silent is skipped") {
	Takeover t({3}, {{1}, {2}, {3}}, 1, {10, 0}, 0);
	t.Heard(2, At({10, 5}), 0.1f);
	KT1_CHECK(t.Decide(2.9f) == Do::WAIT);
	KT1_CHECK(t.Decide(3) == Do::WAIT && t.Host() == -1);      // 2 should lead, but does not
	KT1_CHECK(t.Decide(7.9f) == Do::WAIT);
	KT1_CHECK(t.Decide(8) == Do::LEAD && t.Host() == 3);
	KT1_CHECK(t.Announce().round == 2 && (t.Announce().at == Position{10, 0}) && !t.Announce().gone);
	KT1_CHECK(t.MayBegin(8));                                  // nobody left to wait for
	t.Begin();
	KT1_CHECK(t.Announce().gone);
	Takeover alone({3}, {{3}}, 1, {10, 0}, 0);
	KT1_CHECK(alone.Decide(0) == Do::LEAD);
}

KT1_CASE("HOSTLEAVES-REFUSE", "one with more than the new host refuses, and leads instead; too late, it cannot join") {
	Takeover one({1}, {{1}, {2}}, 1, {10, 0}, 0);
	KT1_CHECK(one.Decide(3) == Do::LEAD);
	Takeover two({2}, {{1}, {2}}, 1, {11, 0}, 2);
	KT1_CHECK(!two.Announced(1, one.Announce()));
	one.Heard(2, two.Mine(), 3.2f);
	KT1_CHECK(one.Decide(3.2f) == Do::WAIT);
	two.Heard(1, one.Mine(), 3.3f);
	KT1_CHECK(two.Decide(3.3f) == Do::LEAD && !two.MayBegin(3.3f));
	KT1_CHECK(one.Announced(2, two.Announce()) && one.Decide(3.4f) == Do::FOLLOW && one.Host() == 2);
	two.Joined(1);
	KT1_CHECK(two.MayBegin(3.5f));

	Takeover late({3}, {{1}, {2}, {3}}, 1, {12, 0}, 0);
	KT1_CHECK(!late.Announced(2, {2, {11, 0}, true}) && late.Decide(1) == Do::LATE);
}

KT1_CASE("HOSTLEAVES-NEXT", "a new host that fails before it begins is followed by the next one") {
	Takeover t({3}, {{1}, {2}, {3}}, 1, {10, 0}, 0);
	t.Heard(1, At({10, 1}), 0.1f);
	t.Heard(2, At({10, 0}), 0.1f);
	KT1_CHECK(t.Announced(1, {2, {10, 1}, false}) && t.Decide(0.2f) == Do::FOLLOW);
	KT1_CHECK(!t.Announced(2, {2, {10, 0}, false}));     // worse than the one it follows
	t.HostFailed(1);
	KT1_CHECK(t.Decide(1) == Do::WAIT && t.Host() == -1);      // 2 has the lower number
	KT1_CHECK(t.Announced(2, {2, {10, 0}, false}) && t.Decide(1.1f) == Do::FOLLOW && t.Host() == 2);
}

KT1_CASE("HOSTLEAVES-BEHIND", "one who notices late does not start a match of its own while the others already have a new host") {
	Takeover t({3}, {{1}, {2}, {3}}, 1, {10, 0}, 0);
	for (double now = 0; now < 6; now += 0.5f) {
		t.Heard(2, {2, {40, 0}, true}, now);
		KT1_CHECK(t.Decide(now) == Do::WAIT);
	}
	KT1_CHECK(t.Announced(1, {2, {10, 4}, true}) && t.Decide(6) == Do::FOLLOW);

	Rounds r(3);
	r.Ended(1, {10, 4});
	r.Ended(2, {90, 0});
	Rounds joinedLater(3);         // a host that does not know how the first round ended lets nobody in from there
	joinedLater.Ended(2, {90, 0});
	KT1_CHECK(!joinedLater.MayJoin(1, {10, 0}) && joinedLater.MayJoin(2, {90, 0}) && !joinedLater.MayJoin(4, {90, 0}));
	KT1_CHECK(r.MayJoin(1, {10, 4}) && !r.MayJoin(1, {10, 5}));   // it played on with the old host
	KT1_CHECK(r.MayJoin(2, {50, 0}) && !r.MayJoin(2, {90, 1}) && r.MayJoin(3, {500, 0}));
}

KT1_CASE("HOSTLEAVES-ALIVE", "until the new host has begun, one player who hears the old one stops the takeover, for good or until it is silent too") {
	const Report hears{1, {10, 0}, true};
	Takeover t({1}, {{1}, {2}, {3}}, 1, {10, 0}, 0);
	for (const int32_t id : {2, 3}) t.Heard(id, At({10, 0}), 0.1f);
	KT1_CHECK(t.Decide(0.2f) == Do::LEAD);
	for (const int32_t id : {2, 3}) t.Heard(id, hears, 0.3f);
	KT1_CHECK(t.Decide(0.3f) == Do::RECONNECT && t.Host() == -1 && !t.MayBegin(0.3f) && !t.MayBegin(20));
	KT1_CHECK(t.Decide(2) == Do::WAIT);                         // both have fallen silent: their three seconds
	KT1_CHECK(t.Decide(3.4f) == Do::LEAD);
	t.Begin();
	t.Heard(2, hears, 3.5f);
	KT1_CHECK(t.Decide(3.5f) == Do::LEAD);                       // too late: it has begun

	Takeover leads({1}, {{1}, {2}}, 1, {10, 0}, 0);              // the host speaks to the one who leads
	leads.Heard(2, At({10, 0}), 0.1f);
	KT1_CHECK(leads.Decide(0.2f) == Do::LEAD);
	leads.HostBack();
	KT1_CHECK(leads.Decide(0.3f) == Do::RECONNECT && leads.Mine().hearsHost && !leads.MayBegin(9));

	Takeover follows({2}, {{1}, {2}, {3}}, 1, {10, 0}, 0);       // and to one who follows
	KT1_CHECK(follows.Announced(1, {2, {10, 0}, false}) && follows.Decide(0.1f) == Do::FOLLOW);
	follows.Heard(3, hears, 0.2f);
	KT1_CHECK(follows.Decide(0.2f) == Do::RECONNECT && !follows.Announced(1, {2, {10, 0}, false}));
	KT1_CHECK(follows.Announced(1, {2, {10, 0}, true}) && follows.Decide(0.3f) == Do::FOLLOW);   // it has begun
	follows.HostBack();
	follows.Heard(3, hears, 0.4f);
	KT1_CHECK(follows.Decide(0.4f) == Do::FOLLOW);

	for (const int32_t step : {9, 10, 11}) for (const bool gone : {false, true}) {   // it hears the host: no new one, whatever that one has
		Takeover healthy({2}, {{1}, {2}}, 1, {10, 0}, 0);
		healthy.HostBack();
		KT1_CHECK(!healthy.Announced(1, {2, {step, 0}, gone}) && healthy.Decide(0.1f) == Do::RECONNECT);
	}
}

KT1_CASE("HOSTLEAVES-UNREACHED", "a new host that this player cannot connect to is not tried again, whatever it says; the next one leads") {
	Takeover t({2}, {{1}, {2}, {3}}, 1, {10, 0}, 0);
	t.Heard(3, At({10, 0}), 0.1f);
	KT1_CHECK(t.Announced(1, {2, {10, 5}, true}) && t.Decide(0.2f) == Do::FOLLOW);
	t.HostFailed(5);
	for (double now = 5; now < 20; now += 0.1f) {
		KT1_CHECK(!t.Announced(1, {2, {10, 5}, true}) && !t.Announced(1, {2, {10, 5}, false}));
		t.Heard(1, At({10, 5}), now);
		KT1_CHECK(t.Decide(now) == Do::LEAD);
	}
	t.Joined(3);
	KT1_CHECK(t.MayBegin(5.1f));

	// but when others play with it, it is there: this player tries for a while, and then knows that it is out of the match
	Takeover out({2}, {{1}, {2}, {3}}, 1, {10, 0}, 0);
	double now = 0;
	int tries = 0;
	for (; now < 100 && out.Decide(now) != Do::LATE; now += 0.1f) {
		out.Heard(3, {2, {40, 0}, true}, now);
		if (out.Announced(1, {2, {10, 5}, true})) {
			++tries;
			now += 5;
			out.HostFailed(now);
		}
		KT1_CHECK(out.Decide(now) != Do::LEAD);
	}
	KT1_CHECK_MSG(tries > 2 && now > 20 && now < 45, std::to_string(tries) + " tries, " + std::to_string(now) + " s");
}

KT1_CASE("HOSTLEAVES-OVERDUE", "one who should have begun long ago asks the others again before it does") {
	Takeover t({1}, {{2}, {3}}, 1, {10, 0}, 0);
	for (const int32_t id : {2, 3}) t.Heard(id, At({10, 0}), 0.1f);
	KT1_CHECK(t.Decide(0.2f) == Do::LEAD && !t.Overdue(5.2f) && t.MayBegin(5.3f));
	KT1_CHECK(t.Overdue(8));
	t.AskAgain(8);
	KT1_CHECK(!t.MayBegin(8) && t.Decide(8) == Do::WAIT && !t.Overdue(8));
	Takeover went = t;
	for (const int32_t id : {2, 3}) t.Heard(id, At({10, 0}), 8.1f);
	KT1_CHECK(t.Decide(8.2f) == Do::LEAD && !t.MayBegin(8.2f));
	KT1_CHECK(went.Announced(2, {2, {10, 0}, true}) && went.Decide(8.2f) == Do::FOLLOW && went.Host() == 2);
}
