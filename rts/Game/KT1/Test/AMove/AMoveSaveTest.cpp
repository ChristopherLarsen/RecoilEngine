/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core cases (LUA-FREE H06 part 2): a busy attack-move state (tasks fighting, a seen cache built, attackers,
// a target that died) saved and loaded into a fresh Init writes the same bytes, and the loaded run then goes on step for
// step as the one never saved (the wheel made again from due and pickDue gives the same units); another unit limit and a
// cut chunk are refused.

#include <string>

#include "../KT1Test.h"

#include "AMoveFake.h"
#include "Game/KT1/Core/AMove/AMoveSave.h"

using namespace AMoveTest;
using KT1::Core::AMove::LoadState;
using KT1::Core::AMove::SaveState;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

std::string Saved(const State& s) {
	Writer w;
	SaveState(s, w);
	return w.Bytes();
}

// two attack-movers, one fighting an enemy, a third unit whose pick is far out; a few steps run
void Busy(Run& run) {
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 300, 100, Soldier(), 1);
	run.world.Add(5, 0, 50, Soldier(30));
	run.world.Add(50, 0, -50, Soldier());
	run.Start(1, 1000, 0);
	run.Start(5, 1000, 50);
	run.Start(50, 1000, -50);
	run.Steps(3);
	run.world.At(1).x = 120;
	run.state.MarkFrontChanged(5);
	run.state.picked[run.state.SlotOf(50)] = {4, 9};   // map objects its leg took
}

} // namespace

KT1_RATE_CASE("AM-SAVE-ROUNDTRIP", "a loaded AMove state writes the same bytes and runs on as the one never saved") {
	Run a(1000);
	Busy(a);
	KT1_CHECK(a.ModeOf(1) == Mode::Fight);
	KT1_CHECK(a.state.SlotOf(50) != KT1::Core::DenseIndex::NONE);
	const std::string bytes = Saved(a.state);

	Run b(1000);
	b.world = a.world;
	b.now = a.now;
	Reader r(bytes);
	KT1_CHECK(LoadState(b.state, r));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(Saved(b.state) == bytes);

	// the same steps on both: the same orders given, the same events, the same state
	for (int i = 0; i < 3 * a.params.tick; ++i) {
		if (i == 2) {
			a.world.At(2).alive = false;
			b.world.At(2).alive = false;
			Walker wa = a.W();
			Walker wb = b.W();
			UnitDestroyed(wa, 2);
			UnitDestroyed(wb, 2);
		}
		a.Step();
		b.Step();
		KT1_CHECK_EQ(a.Events(), b.Events());
		KT1_CHECK_EQ(a.world.Take(), b.world.Take());
	}
	KT1_CHECK(Saved(a.state) == Saved(b.state));
}

KT1_RATE_CASE("AM-SAVE-REFUSE", "another unit limit, a non-fresh state and a cut chunk are refused") {
	Run a(1000);
	Busy(a);
	const std::string bytes = Saved(a.state);

	State other;
	other.Init(UNITS * 2, 4, a.params);
	Reader r1(bytes);
	KT1_CHECK(!LoadState(other, r1));

	Run used;
	used.world.Add(3, 0, 0, Soldier());
	used.Start(3, 500, 0);
	Reader r2(bytes);
	KT1_CHECK(!LoadState(used.state, r2));

	for (const size_t cut : {size_t(0), size_t(4), size_t(40), bytes.size() / 2, bytes.size() - 1}) {
		const std::string part = bytes.substr(0, cut);
		Run fresh;
		Reader r(part);
		KT1_CHECK_MSG(!LoadState(fresh.state, r) || !r.Ok(), "a chunk cut short is refused");
	}
}
