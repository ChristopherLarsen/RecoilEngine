/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HullTurn core cases (LUA-FREE H06 pattern): the tracked units and switches come back; bad ids, other defs and a cut
// chunk are refused.

#include <string>
#include <vector>

#include "Game/KT1/Core/HullTurn/HullTurnSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::HullTurn;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr size_t UNITS = 32;

Saved Busy() {
	Saved s;
	s.units = {{4, 1, {true, false}}, {9, 2, {false, true}}, {31, 1, {true, true}}};
	s.shared.switchOK = false;
	s.luaSteps = true;
	return s;
}

std::string Bytes(const Saved& s) {
	Writer w;
	SaveHullTurn(s, w);
	return w.Bytes();
}

bool Loads(const std::string& bytes, Saved& out, size_t units = UNITS, const std::vector<uint8_t>& has = {0, 1, 1}) {
	Reader r(bytes);
	return LoadHullTurn(out, units, has, r) && r.Ok() && r.AtEnd();
}

} // namespace

KT1_CASE("HULL-SAVE-ROUNDTRIP", "the tracked units, switchOK and CallsStep come back") {
	const std::string bytes = Bytes(Busy());
	Saved s;
	KT1_CHECK(Loads(bytes, s));
	KT1_CHECK(Bytes(s) == bytes);
	KT1_CHECK(s.luaSteps && !s.shared.switchOK && s.units.size() == 3);
	KT1_CHECK(s.units[1].id == 9 && s.units[1].def == 2 && !s.units[1].s.turning && s.units[1].s.free);
}

KT1_CASE("HULL-SAVE-REFUSALS", "ids out of range or order, defs that are not tracked, and a cut chunk are refused") {
	const std::string bytes = Bytes(Busy());
	Saved s;
	KT1_CHECK(!Loads(bytes, s, 31));
	KT1_CHECK(!Loads(bytes, s, UNITS, {0, 1, 0}) && !Loads(bytes, s, UNITS, {0, 1}));
	Saved twice = Busy();
	twice.units[1].id = 4;
	KT1_CHECK(!Loads(Bytes(twice), s));
	for (size_t cut = 0; cut < bytes.size(); ++cut) KT1_CHECK(!Loads(bytes.substr(0, cut), s));
	KT1_CHECK(!Loads(bytes + std::string(1, '\0'), s));
}
