/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: see HostLine.h.

#include "HostLine.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <sstream>
#include <utility>

namespace KT1::Core::HostLeaves {

namespace {

constexpr float STOOD_S = 1;         // DESIGN: this process itself stood still: the time does not count as the host's silence
constexpr float OWN_ECHO_S = 1;      // DESIGN: a closed port may be that of a player this one just wrote to
constexpr float VOTE_AGAIN_S = 0.5f, SEEK_AFTER_S = 1, SEEK_AGAIN_S = 0.5f;   // DESIGN

bool Early(uint8_t type) { return type == Type::PLAYERNAME || type == Type::PATH_CHECKSUM || type == Type::STARTPOS; }

// the player that "/kt1eject <player>" asks to drop. The command message: type, size (2), player (4), command, 0, extra, 0
std::optional<int32_t> VoteAgainst(Bytes m) {
	static const std::string COMMAND = "kt1eject";
	constexpr std::size_t HEAD = 7, ENDS = 2;   // REQ: the message's type, size and player; the zeros after its two texts
	if (m.size() < HEAD + COMMAND.size() + ENDS || m[0] != Type::CCOMMAND) return {};
	const auto* text = reinterpret_cast<const char*>(m.data()) + HEAD;
	const auto* end = reinterpret_cast<const char*>(m.data()) + m.size();
	if (std::string(text, std::find(text, end, '\0')) != COMMAND) return {};
	const char* extra = text + COMMAND.size() + 1;
	int32_t id = -1;
	const auto got = std::from_chars(extra, std::find(extra, end, '\0'), id);
	return got.ec == std::errc{} ? std::optional(id) : std::nullopt;
}

} // namespace

HostLine::HostLine(std::string version, Address host, Rules rules, float now)
	: version(std::move(version)), hostAt(host), rules(rules), notice(now), started(now), updated(now), hosts{host} {}

void HostLine::Remembered(const Memory& m) {
	if (std::find(m.hosts.begin(), m.hosts.end(), hostAt) == m.hosts.end()) return;
	seeking = m;
	hosts = m.hosts;
}

Address HostLine::AddressOf(int32_t id) const {
	if (const auto it = learned.find(id); it != learned.end()) return it->second;
	const Person* p = table ? table->Find(id) : nullptr;
	return p == nullptr ? Address{} : p->at.SeenFrom(hostAt);
}

// ---- the line

HostLine::Take HostLine::Read(Bytes m, float now) {
	if (m.empty()) return Take::PASS;
	const auto ours = FromTheLine(m);
	if (hosting) return ours ? Take::EAT : Take::PASS;
	if (ours) return Ours(ours->first, ours->second, now);
	if (m[0] == Type::SETPLAYERNUM && m.size() > 1) me = m[1];
	if (m[0] == Type::PAUSE) pausedAt = now;
	if (list.Add(m)) copies.Came(m);
	return Take::PASS;
}

HostLine::Take HostLine::Ours(Line kind, Bytes body, float now) {
	switch (kind) {
		case Line::TABLE: {
			auto t = TableOf(body);
			if (!t || t->round < round || (table && t->key != table->key)) return Take::EAT;
			if (joining) {   // the new host has sent everything up to here
				again = true;
				sameHost = false;
				joining.reset();
				takeover.reset();
				voted = false;
				notice = Notice(now);
			} else if (table) {   // someone came back from another address
				for (const Person& p : t->people) if (const Person* was = table->Find(p.id); was != nullptr && was->at != p.at) learned.erase(p.id);
			}
			round = t->round;
			table = std::move(t);
			toRemember = true;
			return Take::EAT;
		}
		case Line::LEAVING:
			if (over || !Able()) return Take::EAT;   // then its "quit" follows, and ends the match as before
			notice.Left();
			why = Gone::LEFT;
			Begin(now);
			return Take::STOP;
		case Line::REFUSED:
			lost = true;
			return Take::STOP;
		default:
			return Take::EAT;
	}
}

bool HostLine::Sent(Bytes m, float now) {
	if (hosting || over || m.empty()) return true;
	if (const auto against = VoteAgainst(m); against && table && *against == table->host && Able()) {
		voted = notice.Silence(now) >= rules.voteS;
		notice.Vote(me, now, rules.voteS);
		return false;
	}
	const bool held = Halted() || joining.has_value();
	if (Early(m[0])) early[m[0]] = {Raw(m.begin(), m.end()), held};
	copies.Sent(m);
	if (!held || !(Early(m[0]) || OrderCopies::Kept(m[0]))) return true;
	withheld.emplace_back(m.begin(), m.end());
	return false;
}

std::vector<Raw> HostLine::Again() {
	if (!std::exchange(again, false)) return {};
	std::vector<Raw> all = std::exchange(withheld, {});
	if (sameHost) return all;   // the rest is still on its way: the line loses nothing
	all.clear();
	for (auto& [_, e] : early) {
		if (e.held || !list.End().Begun()) all.push_back(e.bytes);   // until the match begins the new host cannot know who is ready
		e.held = false;
	}
	for (Raw& m : copies.Take()) {
		copies.Sent(m);
		all.push_back(std::move(m));
	}
	return all;
}

void HostLine::Heard(float now) {
	seeking.reset();
	if (joining) joinHeard = true;
	if (takeover && !joining) {
		if (why == Gone::LEFT) return;   // what it had sent before it said so
		hostBack = true;
		takeover->HostBack();
		return;
	}
	notice.Heard(now);
}

void HostLine::Closed(float now) {
	if (now - letterAt >= OWN_ECHO_S) notice.Closed(now);
}

Raw HostLine::Hello() const {
	return OnTheLine(Line::JOIN, Pack(Join{table ? table->key : 0, me, round, Place(), version}));
}

// ---- letters

void HostLine::Post(int32_t to, Letter l) {
	const Address at = AddressOf(to);
	if (!table || !at.Known()) return;
	l.key = table->key;
	l.from = me;
	out.push_back({at, Pack(l)});
}
void HostLine::PostAll(const Letter& l) {
	for (const Person& p : table->people) if (p.here && p.id != me && p.id != table->host) Post(p.id, l);
}
Letter HostLine::Mine(bool hears) const {
	Letter l;
	l.round = round;
	l.at = Place();
	l.hearsHost = hears;
	l.told = !hears && why == Gone::LEFT;
	return l;
}

void HostLine::Open(const Address& from, const Letter& l, float now) {
	using Kind = Letter::Kind;
	if (!table) {
		if (!seeking || l.key != seeking->key || l.kind != Kind::HOST_IS) return;
		const Address there = l.host.Known() ? l.host.SeenFrom(from) : from;
		if (there == hostAt) return;
		hostAt = there;
		hosts.push_back(there);
		started = now;
		redirect = true;
		return;
	}
	if (l.key != table->key) return;
	if (l.kind == Kind::SEEK) {   // it may be this player's own number: a player that came back has it again
		if (takeover) return;
		Letter answer;
		answer.kind = Kind::HOST_IS;
		answer.round = round;
		if (!hosting) answer.host = hostAt;
		answer.key = table->key;
		answer.from = me;
		out.push_back({from, Pack(answer)});
		return;
	}
	if (l.from == me || table->Find(l.from) == nullptr) return;
	learned[l.from] = from;
	switch (l.kind) {
		case Kind::REPORT: Reported(l, now); break;
		case Kind::ANNOUNCE: Announced(l, now); break;
		case Kind::ACCEPT: if (takeover && !joining && l.round == round + 1) takeover->Joined(l.from); break;
		case Kind::VOTE: if (l.round == round) notice.Vote(l.from, now, rules.voteS); break;
		default: break;
	}
}

void HostLine::Reported(const Letter& l, float now) {
	if (hosting) {
		if (!l.hearsHost) ShowSelf(l.from, l.round);
		return;
	}
	if (joining) return;
	const auto Pass = [&] {
		Report r{l.round, l.at, l.hearsHost};
		if (l.round < round) {   // it missed a host or two, but what it has is the beginning of the same list
			Rounds rounds(round);
			for (const auto& [ended, at] : table->ends) rounds.Ended(ended, at);
			if (!rounds.MayJoin(l.round, l.at)) return;
			r = {round, l.at, false};
		}
		takeover->Heard(l.from, r, now);
	};
	if (takeover) return Pass();
	if (l.round == round && !l.hearsHost) {
		if (l.told) {
			notice.Left();
			why = Gone::LEFT;
		} else if (notice.Silence(now) >= QUIET_S) why = Gone::SILENT;
		if (l.told || notice.Silence(now) >= QUIET_S) {
			Begin(now);
			return Pass();
		}
	}
	if (!l.hearsHost && l.round <= round) Post(l.from, Mine(true));
}

// To one who still looks for a host, or would become one: here it is, if it has not played on without us
void HostLine::ShowSelf(int32_t to, int32_t itsRound) {
	if (itsRound >= round) return;
	Letter a;
	a.kind = Letter::Kind::ANNOUNCE;
	a.round = round;
	a.gone = true;
	for (const auto& [ended, at] : table->ends) if (ended == itsRound) a.at = at;
	Post(to, a);
}

void HostLine::Announced(const Letter& l, float now) {
	if (hosting) {
		if (!l.gone) ShowSelf(l.from, l.round - 1);
		return;
	}
	if (joining || l.round <= round) return;
	const auto Refuse = [&](bool hears) { if (!l.gone) Post(l.from, Mine(hears)); };   // one that has begun cannot be stopped
	if (!takeover) {
		if (l.told && l.round == round + 1) notice.Left();
		else if (notice.Silence(now) < QUIET_S) return Refuse(true);
		why = l.told ? Gone::LEFT : Gone::SILENT;
		Begin(now);
	}
	const int32_t before = takeover->Host();
	if (!takeover->Announced(l.from, {l.round, l.at, l.gone})) return Refuse(takeover->Mine().hearsHost);
	if (takeover->Host() != before) followedSince = now;
	announcedAt = now;
	begunThere = l.gone;
	Letter yes;
	yes.kind = Letter::Kind::ACCEPT;
	yes.round = l.round;
	Post(l.from, yes);
}

// ---- the takeover

std::set<int32_t> HostLine::Voters() const {
	std::set<int32_t> all;
	for (const Person& p : table->people) if (p.here && p.plays && p.id != table->host) all.insert(p.id);
	return all;
}

void HostLine::Begin(float now) {
	std::vector<Member> others;
	for (const Person& p : table->people) if (p.here && p.id != me && p.id != table->host) others.push_back({p.id, p.plays});
	takeover.emplace(Member{me, table->Find(me)->plays}, others, round, Place(), now);
	begunThere = hostBack = ownLineBroken = false;
}

HostLine::Do HostLine::Seek(float now) {
	if (std::exchange(redirect, false)) return Do::REDIRECT;
	if (!seeking || now - started < SEEK_AFTER_S || now - soughtAt < SEEK_AGAIN_S) return Do::NOTHING;
	soughtAt = now;
	Letter l;
	l.kind = Letter::Kind::SEEK;
	l.key = seeking->key;
	l.from = seeking->me;
	for (const Address& a : seeking->others) out.push_back({a, Pack(l)});
	letterAt = now;
	return Do::NOTHING;
}

HostLine::Do HostLine::Update(float now, bool canLead) {
	if (now - updated > STOOD_S && !hosting) notice.Stood(now - updated, now);
	updated = now;
	for (const Mailed& m : std::exchange(inbox, {})) if (const auto l = LetterOf(m.bytes); l && !over) Open(m.from, *l, now);
	const std::size_t answers = out.size();   // to players who have just written: their ports are open, so no echo comes from them
	const Do what = over || hosting ? Do::NOTHING : lost ? Do::LOST : !table ? Seek(now) : !Able() ? Do::NOTHING : Talk(now, canLead);
	if (out.size() > answers) letterAt = now;
	return what;
}

HostLine::Do HostLine::Talk(float now, bool canLead) {
	const float limit = list.End().step < 0 ? rules.loadingLimitS : rules.limitS;
	if (joining) {
		const bool closed = notice.Is(now, limit, {}) != Gone::NO;
		if (!closed && (joinHeard || now - *joining < JOIN_S)) return Do::NOTHING;
		joining.reset();
		takeover->Filled(Place());
		takeover->HostFailed(now);
	}
	if (!takeover) {
		if (voted && now - votedAt >= VOTE_AGAIN_S) {
			voted = notice.Silence(now) >= rules.voteS;   // heard again: the vote lapses
			votedAt = now;
			Letter v;
			v.kind = Letter::Kind::VOTE;
			v.round = round;
			if (voted) PostAll(v);
		}
		const Gone gone = notice.Is(now, limit, Voters());
		if (gone == Gone::NO) return Do::NOTHING;
		why = gone;
		Begin(now);
	}
	const Takeover::Do what = takeover->Decide(now);
	ownLineBroken = what == Takeover::Do::RECONNECT;
	if (takeover->AskNow(now)) {
		Letter l = Mine(takeover->Mine().hearsHost);
		if (what == Takeover::Do::LEAD) {
			const Announcement a = takeover->Announce();
			l = {};
			l.kind = Letter::Kind::ANNOUNCE;
			l.round = a.round;
			l.at = a.at;
			l.told = why == Gone::LEFT;
		}
		PostAll(l);
	}
	switch (what) {
		case Takeover::Do::RECONNECT:
			if (!hostBack) return Do::NOTHING;
			takeover.reset();   // the host speaks to this player again: play on
			again = sameHost = true;
			notice = Notice(now);
			ownLineBroken = false;
			why = Gone::NO;
			return Do::NOTHING;
		case Takeover::Do::LATE:
			lost = true;
			return Do::LOST;
		case Takeover::Do::FOLLOW:
			if (!begunThere && (now - announcedAt > ANSWER_S || now - followedSince > (list.End().Begun() ? LEAD_S + JOIN_S : rules.loadingLimitS))) takeover->HostSilent(now);
			else if (begunThere) {
				hostAt = AddressOf(takeover->Host());
				hosts.push_back(hostAt);
				joining = now;
				joinHeard = false;
				notice = Notice(now);
				if (!list.End().Begun()) list = {};   // the new host sends everything again
				return Do::FOLLOW;
			}
			return Do::NOTHING;
		case Takeover::Do::LEAD:
			if (!canLead) return Do::NOTHING;
			if (takeover->Overdue(now)) takeover->AskAgain(now);
			if (!takeover->MayBegin(now)) return Do::NOTHING;
			Lead();
			return Do::LEAD;
		default:
			return Do::NOTHING;
	}
}

void HostLine::Lead() {
	Letter a;
	a.kind = Letter::Kind::ANNOUNCE;
	a.round = round + 1;
	a.at = Place();
	a.gone = true;
	a.told = why == Gone::LEFT;
	PostAll(a);
	left = table->host;
	table->ends.emplace_back(round, Place());
	table->round = ++round;
	table->host = me;
	for (Person& p : table->people) if (p.id == left) p.here = false;
	hosting = again = true;
	sameHost = false;
	fresh = !list.End().Begun();
	takeover.reset();
}

// ---- for a player who comes back

std::optional<Memory> HostLine::ToRemember(const std::string& name) {
	if (!toRemember || !Able()) return {};
	toRemember = false;
	Memory m{table->key, me, name, hosts, {hostAt}};
	for (const Person& p : table->people) if (p.here && p.id != me && p.id != table->host && AddressOf(p.id).Known()) m.others.push_back(AddressOf(p.id));
	return m;
}

namespace {
constexpr const char* TITLE = "kt1-host-leaves-1";
constexpr const char* HEX = "0123456789abcdef";
std::string Show(const Address& a) {
	std::string s;
	for (const uint8_t b : a.ip) { s += HEX[b >> 4]; s += HEX[b & 15]; }
	return s + ' ' + std::to_string(a.port);
}
std::optional<Address> AddressIn(std::istream& in) {
	std::string hex;
	Address a;
	constexpr std::size_t DIGITS = 2;   // REQ: of a byte
	constexpr int BASE = 16;            // REQ: hexadecimal
	if (!(in >> hex >> a.port) || hex.size() != DIGITS * a.ip.size()) return {};
	const char* at = hex.data();
	for (uint8_t& b : a.ip) {
		const auto got = std::from_chars(at, at + DIGITS, b, BASE);
		if (got.ec != std::errc{} || got.ptr != at + DIGITS) return {};
		at += DIGITS;
	}
	return a;
}
} // namespace

std::string Text(const Memory& m) {
	std::ostringstream s;
	s << TITLE << '\n' << m.key << ' ' << m.me << '\n' << m.name << '\n';
	for (const Address& a : m.hosts) s << "host " << Show(a) << '\n';
	for (const Address& a : m.others) s << "player " << Show(a) << '\n';
	return s.str();
}

std::optional<Memory> MemoryOf(const std::string& text) {
	std::istringstream s(text);
	std::string word, line;
	Memory m;
	if (!(s >> word >> m.key >> m.me) || word != TITLE) return {};
	std::getline(s, line);
	if (!std::getline(s, m.name)) return {};
	while (s >> word) {
		const auto a = AddressIn(s);
		if (!a) return {};
		(word == "host" ? m.hosts : m.others).push_back(*a);
	}
	return m;
}

} // namespace KT1::Core::HostLeaves
