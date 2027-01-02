/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OwnPass core cases (LUA-FREE H06 part 2): every value the rule keeps between calls (per id moving and open flags, last
// moving frame, listed place; the list in its order with walkAt rebuilt; the units listed so far; the unpulled pairs; Drive's
// flag and the last frame stepped), saved and loaded into a fresh state, comes back and writes the same bytes; the held ids
// come back as the ids to bind; another unit limit, bad ids, a list that disagrees with the places and a cut chunk are refused.

#include <string>
#include <vector>

#include "Game/KT1/Core/OwnPass/OwnPassState.h"
#include "Game/KT1/Core/OwnPass/Approach.h"
#include "Game/KT1/Core/PassHold/PassHoldState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::OwnPass::State;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr size_t UNITS = 64;

// as the rule's List
void List(State& s, int id) {
	s.listed[id] = ++s.appeared;
	s.walk.push_back(id);
	s.walkAt[id] = static_cast<int32_t>(s.walk.size());
}
// as the rule's Unlist: the last one takes the place
void Unlist(State& s, int id) {
	s.listed[id] = 0;
	const int at = s.walkAt[id];
	if (at == 0) return;
	const int last = s.walk.back();
	s.walk[at - 1] = last;
	s.walkAt[last] = at;
	s.walk.pop_back();
	s.walkAt[id] = 0;
}

// units listed out of id order, one unlisted since (the last took its place); one gone since the last step (id 9: not held,
// its flags left); two pairs waiting for the gadget's pull
State Busy(std::vector<char>& held) {
	State s;
	s.luaDriven = true;
	s.stepped = 777;
	s.Grow(UNITS);
	held.assign(UNITS, 0);
	List(s, 40); List(s, 3); List(s, 11); List(s, 5); List(s, 9);
	Unlist(s, 11);                                                // 9 takes 11's place
	s.moveRead[3] = 1; s.movingAt[3] = 777; held[3] = 1;          // a moving heavy
	s.isOpen[5] = 1; s.movingAt[5] = 90; held[5] = 1;             // a light held open
	s.moveRead[9] = 1; s.isOpen[9] = 1; s.movingAt[9] = 100;      // gone since the last step
	held[40] = 1;                                                // standing, never moved
	s.events = {5, 3, 40, 3};
	return s;
}

std::string Saved(const State& s, const std::vector<char>& held) {
	Writer w;
	s.Save(w, held);
	return w.Bytes();
}

bool Refused(const std::string& bytes, size_t units = UNITS) {
	State b;
	std::vector<int32_t> ids;
	Reader r(bytes);
	return !b.Load(r, units, ids) || !r.Ok();
}

} // namespace

KT1_CASE("OWNP-APPROACH", "03-024 a passing pair opens only while closing within both radii") {
	// Played OwnPass ahead and search margin are 24 and 64 elmos.
	KT1::Core::OwnPass::Mover h{1, 0, 120.0f, 8.0f, 100.0f, 100.0f, 1.0f, 0.0f, 1};
	KT1_CHECK(h.Approaches(136.0f, 100.0f, 4.0f, 24.0f, 64.0f));
	KT1_CHECK(!h.Approaches(137.0f, 100.0f, 4.0f, 24.0f, 64.0f));
	KT1_CHECK(!h.Approaches(136.0f, 100.0f, 4.0f, 24.0f, 3.0f));
	KT1_CHECK(!h.Approaches(80.0f, 100.0f, 4.0f, 24.0f, 64.0f));
	KT1_CHECK(!h.Approaches(100.0f, 80.0f, 4.0f, 24.0f, 64.0f));
	h.vx = 0.0f;
	h.vz = -1.0f;
	KT1_CHECK(h.Approaches(100.0f, 80.0f, 4.0f, 24.0f, 64.0f));
	KT1_CHECK(!h.Approaches(100.0f, 120.0f, 4.0f, 24.0f, 64.0f));
}

KT1_CASE("OWNP-SAVE-ROUNDTRIP", "a loaded OwnPass state writes the same bytes; every kept value comes back, walkAt rebuilt") {
	std::vector<char> held;
	const State a = Busy(held);
	const std::string bytes = Saved(a, held);

	State b;
	std::vector<int32_t> ids;
	Reader r(bytes);
	KT1_CHECK(b.Load(r, UNITS, ids));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(b.Size() == UNITS);
	KT1_CHECK((ids == std::vector<int32_t>{3, 5, 40}));
	KT1_CHECK(b.luaDriven && b.stepped == 777 && b.appeared == 5);
	KT1_CHECK((b.walk == std::vector<int32_t>{40, 3, 9, 5}));
	KT1_CHECK(b.moveRead == a.moveRead && b.isOpen == a.isOpen && b.movingAt == a.movingAt);
	KT1_CHECK(b.listed == a.listed && b.walkAt == a.walkAt);
	KT1_CHECK(b.listed[11] == 0 && b.walkAt[11] == 0 && b.listed[9] == 5 && b.walkAt[9] == 3);
	KT1_CHECK((b.events == std::vector<int32_t>{5, 3, 40, 3}));

	std::vector<char> heldB(UNITS, 0);
	for (const int32_t id : ids) heldB[id] = 1;
	KT1_CHECK(Saved(b, heldB) == bytes);
}

KT1_CASE("OWNP-SAVE-EMPTY", "a state saved before the rule's first step loads back empty, with its flags") {
	State a;
	a.luaDriven = true;   // Drive called before the first step
	const std::string bytes = Saved(a, {});
	State b = [] { std::vector<char> h; return Busy(h); }();
	b.luaDriven = false;
	std::vector<int32_t> ids;
	Reader r(bytes);
	KT1_CHECK(b.Load(r, UNITS, ids));
	KT1_CHECK(b.Size() == 0 && b.walk.empty() && b.appeared == 0 && b.events.empty() && ids.empty());
	KT1_CHECK(b.luaDriven && b.stepped == -1);
}

KT1_CASE("OWNP-SAVE-REFUSE", "another unit limit, bad ids, a list that disagrees with the places and a cut chunk are refused") {
	std::vector<char> held;
	const State a = Busy(held);
	const std::string bytes = Saved(a, held);
	KT1_CHECK(!Refused(bytes));
	KT1_CHECK(Refused(bytes, UNITS * 2));

	State event = a;
	event.events.push_back(static_cast<int32_t>(UNITS));
	event.events.push_back(3);
	KT1_CHECK(Refused(Saved(event, held)));

	State twice = a;   // an id in the list twice
	twice.walk.push_back(3);
	KT1_CHECK(Refused(Saved(twice, held)));

	State unlisted = a;   // a listed place with no place in the list
	unlisted.walk.pop_back();
	KT1_CHECK(Refused(Saved(unlisted, held)));

	State place = a;   // a place past the units listed so far
	place.listed[40] = 6;
	KT1_CHECK(Refused(Saved(place, held)));

	State frame = a;
	frame.movingAt[3] = -2;
	KT1_CHECK(Refused(Saved(frame, held)));

	KT1_CHECK(Refused(bytes.substr(0, bytes.size() - 3)));
	KT1_CHECK(Refused(bytes.substr(0, bytes.size() / 2)));
}

KT1_CASE("PASSHOLD-LET-GO", "a held unit that another rule takes gets its own flags back, once, and no other hold ends") {
	KT1::Core::PassHold::State s;
	s.open = {{5, {9, true, true}}, {6, {9, true, true}}};
	const auto mine = s.LetGo(5);
	KT1_CHECK(mine && mine->blocking && mine->solid && mine->heavy == 9);
	KT1_CHECK(!s.LetGo(5) && !s.LetGo(7) && s.open.size() == 1 && s.open.count(6) == 1);
}

KT1_CASE("PASSHOLD-MAY-HOLD", "a tank still in its mobile factory's bay (not solid) is not held: the release would leave it not solid") {
	using KT1::Core::PassHold::MayHold;
	KT1_CHECK(MayHold(true, true, true));
	KT1_CHECK(!MayHold(true, true, false));
	KT1_CHECK(!MayHold(false, true, false) && !MayHold(true, false, true));
}
