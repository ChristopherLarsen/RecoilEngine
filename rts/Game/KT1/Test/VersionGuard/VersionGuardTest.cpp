/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rules VersionGuard and AiRefit.
#include "Game/KT1/Core/AiRefit/AiRefitState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/VersionGuard/VersionGuardState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace VG = KT1::Core::VersionGuard;
namespace AR = KT1::Core::AiRefit;
namespace Registry = KT1::Core::Registry;

namespace {
template<class S> bool Back(S& s, S& t) {
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn b(r);
	b(t);
	return b.Ok();
}
}

KT1_CASE("VERGUARD-TAKE", "the first signature is the reference; the first that differs ends the game, once") {
	VG::State s;
	KT1_CHECK(s.Take(3, "a") == VG::Verdict::First);
	KT1_CHECK(s.Take(4, "a") == VG::Verdict::Same);
	KT1_CHECK(s.Take(5, "b") == VG::Verdict::Differs);
	KT1_CHECK(s.Take(6, "c") == VG::Verdict::Ended);
	VG::State t;
	KT1_CHECK(Back(s, t));
	KT1_CHECK(t.ended && t.player == 3 && t.signature == "a");
}

KT1_CASE("AIREFIT-BATCH", "14-068: queued aircraft cannot block a full staging pad or join another pad's batch") {
	AR::State s;
	s.refitting = {{1, 10}, {2, 10}, {3, 10}, {4, 11}};
	const auto batches = s.Docked({{1, 10}, {2, 10}, {4, 10}, {5, 11}});
	KT1_CHECK(batches.size() == 1 && batches.at(10).size() == 2);
	KT1_CHECK(batches.at(10)[0] == 1 && batches.at(10)[1] == 2);
}

KT1_CASE("AIREFIT-SAVE", "the refitting aircraft and the values come back") {
	AR::State s;
	s.values = {0.25f, 0.5f, 0.9f, 100.0f, 15};
	s.kinds[7] = 60.0f;
	s.refitting[11] = 12;
	AR::State t;
	KT1_CHECK(Back(s, t));
	KT1_CHECK(t.values.every == 15 && t.values.health == 0.5f);
	KT1_CHECK(t.kinds.at(7) == 60.0f && t.refitting.at(11) == 12);
}
