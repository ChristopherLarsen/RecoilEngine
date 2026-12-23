/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: what is said when a host leaves, as bytes. Two ways: messages on the line between a player and the host
// (type HOSTLINE), and datagrams straight from player to player, which need no line. All numbers low byte first.
// Everything that comes in is checked: a reader that runs out of bytes gives nothing. No engine include.

#ifndef KT1_CORE_HOSTLEAVES_WIRE_H
#define KT1_CORE_HOSTLEAVES_WIRE_H

#include <algorithm>
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/HostLeaves/Journal.h"
#include "Game/KT1/Core/HostLeaves/Takeover.h"

namespace KT1::Core::HostLeaves {

class Writer {
public:
	template<std::integral T> Writer& Put(T value) {
		const auto bits = static_cast<uint64_t>(value);
		for (std::size_t i = 0; i < sizeof(T); ++i) out.push_back(static_cast<uint8_t>(bits >> (8 * i)));
		return *this;
	}
	template<std::size_t N> Writer& Put(const std::array<uint8_t, N>& raw) { out.insert(out.end(), raw.begin(), raw.end()); return *this; }
	Writer& Put(const std::string& text) {   // at most 255 bytes
		const auto length = std::min<std::size_t>(text.size(), 255);
		Put(static_cast<uint8_t>(length));
		out.insert(out.end(), text.begin(), text.begin() + static_cast<std::ptrdiff_t>(length));
		return *this;
	}
	Writer& Put(Position at) { return Put(at.step).Put(at.after); }
	std::vector<uint8_t> out;
};

class Reader {
public:
	explicit Reader(Bytes bytes): left(bytes) {}
	template<std::integral T> Reader& Get(T& value) {
		uint64_t bits = 0;
		const Bytes raw = Next(sizeof(T));
		for (std::size_t i = 0; i < raw.size(); ++i) bits |= static_cast<uint64_t>(raw[i]) << (8 * i);
		value = static_cast<T>(bits);
		return *this;
	}
	Reader& Get(bool& value) { uint8_t b = 0; Get(b); value = b != 0; return *this; }
	template<std::size_t N> Reader& Get(std::array<uint8_t, N>& value) { const Bytes raw = Next(N); std::copy(raw.begin(), raw.end(), value.begin()); return *this; }
	Reader& Get(std::string& value) {
		uint8_t length = 0;
		Get(length);
		const Bytes raw = Next(length);
		value.assign(raw.begin(), raw.end());
		return *this;
	}
	Reader& Get(Position& at) { return Get(at.step).Get(at.after); }
	bool Good() const { return good; }

private:
	Bytes Next(std::size_t count) {
		if (count > left.size()) { good = false; left = {}; return {}; }
		const Bytes raw = left.first(count);
		left = left.subspan(count);
		return raw;
	}
	Bytes left;
	bool good = true;
};

// An address on the network. Always 16 bytes: an old-style one (1.2.3.4) stands as ::ffff:1.2.3.4
struct Address {
	std::array<uint8_t, 16> ip{};
	uint16_t port = 0;
	auto operator<=>(const Address&) const = default;
	bool Known() const { return port != 0; }
	bool Old() const { return std::all_of(ip.begin(), ip.begin() + 10, [](uint8_t b) { return b == 0; }) && ip[10] == 0xff && ip[11] == 0xff; }
	bool Loopback() const {   // the sender's own machine
		return Old() ? ip[12] == 127 : ip[15] == 1 && std::all_of(ip.begin(), ip.begin() + 15, [](uint8_t b) { return b == 0; });
	}
	// as someone else sees it: the host names a player on its own machine by the loopback address
	Address SeenFrom(const Address& host) const { return Loopback() && host.Known() && !host.Loopback() ? Address{host.ip, port} : *this; }
};

using Secret = std::array<uint8_t, 32>;   // the hash of a player's password; all zero: none is asked

struct Person {
	int32_t id = -1;
	bool plays = false, here = false;
	Address at;               // known only while the player is here, and never the host's own
	std::string name;
	Secret password{};
	uint8_t barred = 0;       // Barred: what the host has forbidden this player
};
namespace Barred { constexpr uint8_t CHAT = 1, DRAW = 2, COMPUTER_PLAYERS = 4; }
// what the host has switched in the running match and tells nobody, or only the players' games
namespace Switched { constexpr uint8_t NO_PAUSE = 1, NO_HELPERS = 2, NO_WATCHERS_DRAW = 4; }

// What every player must know before the host is gone. The host sends it when a player comes, and after every change.
struct Table {
	uint64_t key = 0;         // of this match: a datagram without it is not ours
	int32_t round = 1, host = 0;
	uint8_t switched = 0;     // Switched
	std::vector<std::pair<int32_t, Position>> ends;   // where the lists of the earlier hosts ended (Rounds)
	std::vector<Person> people;
	const Person* Find(int32_t id) const {
		const auto it = std::find_if(people.begin(), people.end(), [&](const Person& p) { return p.id == id; });
		return it == people.end() ? nullptr : &*it;
	}
};

// To a new host: "I am player `id`, this is how far I have played. Send me the rest." version: the engine's, which must be the same
struct Join { uint64_t key = 0; int32_t id = -1, round = 1; Position at; std::string version; };

enum class Line : uint8_t {
	TABLE = 1,
	LEAVING = 2,      // from a host that ends its game: a takeover may begin at once
	JOIN = 3,
	REFUSED = 4,      // to one who cannot come in any more
};

inline std::vector<uint8_t> OnTheLine(Line kind, const std::vector<uint8_t>& body = {}) {
	Writer w;
	w.Put(Type::HOSTLINE).Put(static_cast<uint16_t>(body.size() + 4)).Put(static_cast<uint8_t>(kind));
	w.out.insert(w.out.end(), body.begin(), body.end());
	return std::move(w.out);
}
// what kind of ours it is, and its body
inline std::optional<std::pair<Line, Bytes>> FromTheLine(Bytes m) {
	if (m.size() < 4 || m[0] != Type::HOSTLINE) return {};
	return std::pair{static_cast<Line>(m[3]), m.subspan(4)};
}

inline std::vector<uint8_t> Pack(const Table& t) {
	Writer w;
	w.Put(t.key).Put(t.round).Put(t.host).Put(t.switched).Put(static_cast<uint8_t>(t.ends.size()));
	for (const auto& [round, at] : t.ends) w.Put(round).Put(at);
	w.Put(static_cast<uint8_t>(t.people.size()));
	for (const Person& p : t.people)
		w.Put(p.id).Put(static_cast<uint8_t>(p.plays)).Put(static_cast<uint8_t>(p.here)).Put(p.at.ip).Put(p.at.port).Put(p.name).Put(p.password).Put(p.barred);
	return std::move(w.out);
}
inline std::optional<Table> TableOf(Bytes body) {
	Reader r(body);
	Table t;
	uint8_t count = 0;
	r.Get(t.key).Get(t.round).Get(t.host).Get(t.switched).Get(count);
	for (; count > 0 && r.Good(); --count) { auto& [round, at] = t.ends.emplace_back(); r.Get(round).Get(at); }
	r.Get(count);
	for (; count > 0 && r.Good(); --count) {
		Person& p = t.people.emplace_back();
		r.Get(p.id).Get(p.plays).Get(p.here).Get(p.at.ip).Get(p.at.port).Get(p.name).Get(p.password).Get(p.barred);
	}
	return r.Good() ? std::optional(std::move(t)) : std::nullopt;
}

inline std::vector<uint8_t> Pack(const Join& j) {
	Writer w;
	w.Put(j.key).Put(j.id).Put(j.round).Put(j.at).Put(j.version);
	return std::move(w.out);
}
inline std::optional<Join> JoinOf(Bytes body) {
	Reader r(body);
	Join j;
	r.Get(j.key).Get(j.id).Get(j.round).Get(j.at).Get(j.version);
	return r.Good() ? std::optional(std::move(j)) : std::nullopt;
}

// A datagram from player to player. May be lost, doubled or late, so everything in it is said again until it no longer matters.
struct Letter {
	enum class Kind : uint8_t {
		REPORT = 1,       // Report. told: the host itself said that it leaves
		ANNOUNCE = 2,     // Announcement
		ACCEPT = 3,       // to the one who announced itself: "I shall join you"
		VOTE = 4,         // "drop the host, it is silent"
		SEEK = 5,         // from one who came back: "who is the host now?"
		HOST_IS = 6,      // the answer. host unknown: the sender itself
	};
	Kind kind = Kind::REPORT;
	uint64_t key = 0;
	int32_t from = -1, round = 1;
	Position at;
	bool hearsHost = false, told = false, gone = false;
	Address host;
};

// The first bytes of every letter. The engine's own datagrams begin with the number of the last piece received, and never get this far.
constexpr std::array<uint8_t, 4> LETTER{'K', 'T', '1', 'H'};

inline std::vector<uint8_t> Pack(const Letter& l) {
	Writer w;
	w.Put(LETTER).Put(static_cast<uint8_t>(l.kind)).Put(l.key).Put(l.from).Put(l.round).Put(l.at);
	w.Put(static_cast<uint8_t>((l.hearsHost ? 1 : 0) | (l.told ? 2 : 0) | (l.gone ? 4 : 0))).Put(l.host.ip).Put(l.host.port);
	return std::move(w.out);
}
inline bool IsLetter(Bytes datagram) { return datagram.size() > LETTER.size() && std::equal(LETTER.begin(), LETTER.end(), datagram.begin()); }
inline std::optional<Letter> LetterOf(Bytes datagram) {
	if (!IsLetter(datagram)) return {};
	Reader r(datagram.subspan(LETTER.size()));
	Letter l;
	uint8_t kind = 0, flags = 0;
	r.Get(kind).Get(l.key).Get(l.from).Get(l.round).Get(l.at).Get(flags).Get(l.host.ip).Get(l.host.port);
	if (!r.Good() || kind < 1 || kind > static_cast<uint8_t>(Letter::Kind::HOST_IS)) return {};
	l.kind = static_cast<Letter::Kind>(kind);
	l.hearsHost = (flags & 1) != 0;
	l.told = (flags & 2) != 0;
	l.gone = (flags & 4) != 0;
	return l;
}

} // namespace KT1::Core::HostLeaves

#endif
