/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The match result's sound, engine-free.
// Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only RESULT-

#include "../KT1Test.h"

#include "Game/KT1/Audio/Manager/MatchResult.h"

using KT1::Audio::MatchResult;
using Sound = KT1::Audio::MatchResult::Sound;

namespace {
bool Dead(int) { return true; }
bool Alive(int) { return false; }
}

KT1_CASE("RESULT-DEFEAT", "a beaten player, made an observer before the match ends, hears the defeat once") {
	MatchResult r;
	KT1_CHECK(r.Step(false, 3, Alive) == Sound::None);
	int asked = -1;
	KT1_CHECK(r.Step(true, 0, [&](int army) { asked = army; return true; }) == Sound::Defeat);
	KT1_CHECK(asked == 3);                                   // the army that was played, not the one watched
	KT1_CHECK(r.Step(true, 0, Dead) == Sound::None);
	KT1_CHECK(r.Over(true, false) == Sound::None);
}

KT1_CASE("RESULT-SAME-STEP", "the match ends before the next update: the defeat still sounds, after it") {
	MatchResult r;
	r.Step(false, 1, Alive);
	KT1_CHECK(r.Over(true, false) == Sound::None);
	KT1_CHECK(r.Step(true, 1, Dead) == Sound::Defeat);
}

KT1_CASE("RESULT-VICTORY", "the winner hears the victory once, and no defeat when they watch on") {
	MatchResult r;
	r.Step(false, 1, Alive);
	KT1_CHECK(r.Over(false, true) == Sound::Victory);
	KT1_CHECK(r.Over(false, true) == Sound::None);
	KT1_CHECK(r.Step(true, 1, Dead) == Sound::None);
}

KT1_CASE("RESULT-DRAW", "a match that ends with my army standing and no win gives the lost sound") {
	MatchResult r;
	r.Step(false, 1, Alive);
	KT1_CHECK(r.Over(false, false) == Sound::Defeat);
	KT1_CHECK(r.Step(true, 1, Dead) == Sound::None);
}

KT1_CASE("RESULT-WATCHER", "one who only watches, or leaves an army that lives on, hears nothing") {
	MatchResult watcher;
	KT1_CHECK(watcher.Step(true, 0, Dead) == Sound::None);
	KT1_CHECK(watcher.Over(true, true) == Sound::None);
	MatchResult left;
	left.Step(false, 2, Alive);
	KT1_CHECK(left.Step(true, 2, Alive) == Sound::None);
}
