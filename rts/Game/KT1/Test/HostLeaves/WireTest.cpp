/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/HostLeaves/HostLine.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cstring>

using namespace KT1::Core::HostLeaves;

namespace {

constexpr uint8_t NAME = 6;
constexpr uint64_t KEY = 0x1122334455667788;

Address At(int32_t id, uint16_t port = 0) { return {{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 10, 0, 0, static_cast<uint8_t>(id + 1)}, static_cast<uint16_t>(port == 0 ? 8000 + id : port)}; }

} // namespace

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
	const std::vector<Raw> list{{NAME, 4, 0, 0}, {Type::NEW_FRAME}, {Type::COMMAND, 4, 0, 1}, {Type::PING, 0}, {Type::COMMAND, 4, 0, 2}, {Type::NEW_FRAME}};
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
