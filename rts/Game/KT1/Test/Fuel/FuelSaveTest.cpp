/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Fuel core cases (LUA-FREE H06 part 2): every value the rule keeps between calls (per id fuel, gauge, dock, empty, last
// step and begin frames, tracked; the walk order with its duplicates; the unpulled events; the low-fuel default; Drive's flag
// and the last frame stepped), saved and loaded into a fresh state, comes back bit for bit and writes the same bytes; the held
// ids come back as the ids to bind; another unit limit, bad values and a cut chunk are refused.

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "Game/KT1/Core/Fuel/FuelState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::Fuel::NO_FRAME;
using KT1::Core::Fuel::State;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr size_t UNITS = 64;

bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// as the rule's Begin: full, not docked, stepped and begun now, tracked, appended to the walk order
void Begin(State& s, int id, float cap, int frame) {
	s.fuel[id] = cap; s.mult[id] = -1.0f; s.at[id] = frame; s.begun[id] = frame; s.tracked[id] = 1;
	s.ord.push_back(id);
}

// four aircraft tracked: one docked, one empty, one destroyed (tracked, its frames dropped, not held), one gone and forgotten
// (fuel left behind); an id begun twice since the last renewal (a duplicate in the walk order); events of every kind waiting
State Busy(std::vector<char>& held) {
	State s;
	s.lowDefault = 0.25f;
	s.luaDriven = true;
	s.stepped = 4321;
	s.Grow(UNITS);
	held.assign(UNITS, 0);
	Begin(s, 2, 60.0f, 4300); held[2] = 1;
	s.fuel[2] = 60.0f - 1.0f / 3.0f;   // burnt a few frames: a value with all its bits
	s.sent[2] = 60.0f;
	s.at[2] = 4320;
	Begin(s, 7, 40.0f, 4310); held[7] = 1;
	s.mult[7] = 1.5f;
	Begin(s, 33, 30.0f, 100); held[33] = 1;
	s.fuel[33] = 0.0f;
	s.sent[33] = 0.0f;
	s.empty[33] = 1;
	Begin(s, 8, 40.0f, 200);   // destroyed: Destroyed dropped its frames, gauge and dock; tracked until its next due step
	s.at[8] = NO_FRAME; s.begun[8] = NO_FRAME;
	s.fuel[12] = 17.5f; s.mult[12] = 2.0f;   // forgotten: the fuel and dock stay behind
	Begin(s, 7, 40.0f, 4319);                // begun again under the same id: stands twice in the walk order
	s.Push(4, 2, s.fuel[2]);
	s.Push(1, 33, 0.0f);
	s.Push(3, 2, s.fuel[2]);
	s.Push(2, 7, 40.0f);
	s.Push(5, 12, 0.0f);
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

KT1_RATE_CASE("FUEL-ATTACH-BATCH", "13-033/048: a late batch credits exactly one frame at the new pad rate") {
	using KT1::Core::Fuel::Advance;
	const int fps = testCase.StepsPerSecond();
	const float start = 36.0f;
	const float cap = 360.0f;
	// SPC-012 E: four frames approaching the pad, then one frame at 100 fuel per second.
	const float level = Advance(start, cap, 5, fps, -1, 100);
	const float approach = Advance(start, cap, 4, fps, -1, -1);
	KT1_CHECK(std::abs(level - (start + 96.0f / fps)) < 1e-5f);
	KT1_CHECK(level == Advance(approach, cap, 1, fps, -1, 100));
	KT1_CHECK(Advance(0, cap, 5, fps, -1, 100) == 100.0f / fps);
	KT1_CHECK(Advance(359, cap, 1, fps, -1, 100) == cap);
	KT1_CHECK(Advance(start, cap, fps, fps, 0, -1) == start);   // aboard a transport
	KT1_CHECK(Advance(start, cap, fps, fps, 0.5f, -1) == start + 0.5f);
	KT1_CHECK(Advance(start, cap, fps, fps, -1, -1) == start - 1);
}

KT1_CASE("FUEL-SURFACE-SET", "03-009: aircraft parked over water recharge and explicit fuel writes reset the batch clock") {
	using KT1::Core::Fuel::AboveSurface;
	using KT1::Core::Fuel::SetFrame;
	KT1_CHECK(!AboveSurface(0, -100, 4));
	KT1_CHECK(!AboveSurface(14, 10, 4));
	KT1_CHECK(AboveSurface(5, -100, 4));
	KT1_CHECK(AboveSurface(15, 10, 4));
	KT1_CHECK(SetFrame(40, 44) == 44);
	KT1_CHECK(SetFrame(45, 44) == 45);   // a newly created aircraft
	KT1_CHECK(SetFrame(0, -1) == 0);
}

KT1_CASE("FUEL-SAVE-ROUNDTRIP", "a loaded Fuel state writes the same bytes; every kept value comes back bit for bit") {
	std::vector<char> held;
	const State a = Busy(held);
	const std::string bytes = Saved(a, held);

	State b;
	std::vector<int32_t> ids;
	Reader r(bytes);
	KT1_CHECK(b.Load(r, UNITS, ids));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK((ids == std::vector<int32_t>{2, 7, 33}));
	KT1_CHECK(SameBits(b.lowDefault, 0.25f) && b.luaDriven && b.stepped == 4321);
	KT1_CHECK(b.Size() == UNITS);
	for (size_t id = 0; id < UNITS && id < b.Size(); ++id) {
		KT1_CHECK(SameBits(b.fuel[id], a.fuel[id]) && SameBits(b.sent[id], a.sent[id]) && SameBits(b.mult[id], a.mult[id]));
		KT1_CHECK(b.empty[id] == a.empty[id] && b.at[id] == a.at[id] && b.begun[id] == a.begun[id] && b.tracked[id] == a.tracked[id]);
	}
	KT1_CHECK((b.ord == std::vector<int32_t>{2, 7, 33, 8, 7}));   // in order, the duplicate kept
	KT1_CHECK(b.tracked[8] == 1 && b.at[8] == NO_FRAME && SameBits(b.fuel[12], 17.5f) && SameBits(b.mult[12], 2.0f));
	KT1_CHECK(b.events.size() == a.events.size());
	for (size_t i = 0; i < a.events.size() && i < b.events.size(); ++i) KT1_CHECK(SameBits(b.events[i], a.events[i]));

	std::vector<char> heldB(UNITS, 0);
	for (const int32_t id : ids) heldB[id] = 1;
	KT1_CHECK(Saved(b, heldB) == bytes);
}

KT1_CASE("FUEL-SAVE-EMPTY", "a state saved before the rule's first use loads back empty, with its flags") {
	State a;
	a.lowDefault = 0.3f;
	a.luaDriven = true;
	const std::string bytes = Saved(a, {});
	std::vector<char> h;
	State b = Busy(h);
	b.luaDriven = false;
	std::vector<int32_t> ids;
	Reader r(bytes);
	KT1_CHECK(b.Load(r, UNITS, ids));
	KT1_CHECK(r.AtEnd() && b.Size() == 0 && b.ord.empty() && b.events.empty() && ids.empty());
	KT1_CHECK(b.luaDriven && b.stepped == -1 && SameBits(b.lowDefault, 0.3f));
}

KT1_CASE("FUEL-SAVE-REFUSE", "another unit limit, bad events, values, walk ids or flags and a cut chunk are refused") {
	std::vector<char> held;
	const State a = Busy(held);
	const std::string bytes = Saved(a, held);
	KT1_CHECK(!Refused(bytes));
	KT1_CHECK(Refused(bytes, UNITS / 2));

	State kind = a;
	kind.events.push_back(6.0f); kind.events.push_back(2.0f); kind.events.push_back(1.0f);
	KT1_CHECK(Refused(Saved(kind, held)));

	State unit = a;
	unit.events.push_back(4.0f); unit.events.push_back(2.5f); unit.events.push_back(1.0f);
	KT1_CHECK(Refused(Saved(unit, held)));

	State tank = a;
	tank.fuel[7] = -1.0f;
	KT1_CHECK(Refused(Saved(tank, held)));

	State dock = a;
	dock.mult[7] = -0.5f;
	KT1_CHECK(Refused(Saved(dock, held)));

	State frame = a;
	frame.at[2] = -7;
	KT1_CHECK(Refused(Saved(frame, held)));

	State walk = a;
	walk.ord.push_back(static_cast<int32_t>(UNITS));
	KT1_CHECK(Refused(Saved(walk, held)));

	State step = a;
	step.stepped = -2;
	KT1_CHECK(Refused(Saved(step, held)));

	std::vector<char> untracked = held;   // a held id with no fuel state
	untracked[40] = 1;
	KT1_CHECK(Refused(Saved(a, untracked)));

	KT1_CHECK(Refused(bytes.substr(0, bytes.size() / 2)));
	KT1_CHECK(Refused(bytes.substr(0, bytes.size() - 1)));
}

KT1_CASE("FUEL-HOVER", "MO9: a transport that hovers in place refuels at the ground rate; in flight it burns (CUnitMotion.cpp:658-661)") {
	using KT1::Core::Fuel::UndockedRate;
	KT1_CHECK(UndockedRate(false, false, 7) == 7);     // landed
	KT1_CHECK(UndockedRate(true, true, 7) == 7);       // hovering with cargo
	KT1_CHECK(UndockedRate(true, false, 7) == -1);     // flying
	// UEA0107: rate 70, a tenth of it without a pad, tank 800 s: ten seconds of hovering
	KT1_CHECK(KT1::Core::Fuel::Advance(100, 800, 300, 30, UndockedRate(true, true, 7), -1) == 170);
}
