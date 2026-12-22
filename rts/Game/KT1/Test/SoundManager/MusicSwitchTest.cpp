/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 battle and peace music switch, engine-free, with silent stand-in tracks (counts only).
// Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only MUSIC-

#include "../KT1Test.h"

#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Audio/Manager/MusicSwitch.h"

using namespace KT1::Audio;

namespace {
MusicSwitch Started(int peace = 3, int battle = 3) {
	MusicSwitch m;
	m.SetTracks(peace, battle);
	m.Start();
	return m;
}
// n hits one second apart-or-less: all inside the 3 s gap
MusicCmd Hits(MusicSwitch& m, int n, double spacing = 0.1) {
	MusicCmd last = MusicCmd::None;
	for (int i = 0; i < n; ++i) {
		const MusicCmd c = m.Damage();
		if (c != MusicCmd::None) last = c;
		m.Tick(spacing);
	}
	return last;
}
}

KT1_CASE("MUSIC-START", "match start plays peace music") {
	MusicSwitch m;
	m.SetTracks(3, 3);
	KT1_CHECK(m.Start() == MusicCmd::PlayPeace && m.Mode() == MusicMode::Peace);
}

KT1_CASE("MUSIC-NONE", "with no music set the switch does nothing") {
	MusicSwitch m;
	KT1_CHECK(!m.Active() && m.Start() == MusicCmd::None && m.Mode() == MusicMode::Off);
	KT1_CHECK(Hits(m, 40) == MusicCmd::None && m.Tick(30.0) == MusicCmd::None && m.TrackEnded() == MusicCmd::None);
	KT1_CHECK(m.SetVolume(0.0f) == MusicCmd::None && m.SetPaused(true) == MusicCmd::None && m.Mode() == MusicMode::Off);
	MusicSwitch b;
	b.SetTracks(0, 4);   // battle tracks alone have no peace to return to
	KT1_CHECK(!b.Active() && b.Start() == MusicCmd::None);
}

KT1_CASE("MUSIC-SWITCH", "more than 20 events inside the gap start battle music at once; 20 do not") {
	MusicSwitch m = Started();
	KT1_CHECK(Hits(m, 20) == MusicCmd::None && m.Mode() == MusicMode::Peace && m.Count() == 20);
	KT1_CHECK(m.Damage() == MusicCmd::PlayBattle && m.Mode() == MusicMode::Battle);
}

KT1_CASE("MUSIC-GAP-RESET", "a gap longer than 3 s resets the count") {
	MusicSwitch m = Started();
	Hits(m, 15);
	m.Tick(3.5);
	KT1_CHECK(m.Damage() == MusicCmd::None && m.Count() == 1);
	Hits(m, 25, 2.9);   // each hit inside the gap: the count keeps climbing
	KT1_CHECK(m.Mode() == MusicMode::Battle);
}

KT1_CASE("MUSIC-NO-BATTLE-SET", "a set without battle tracks stays on peace music") {
	MusicSwitch m = Started(3, 0);
	KT1_CHECK(Hits(m, 40) == MusicCmd::None && m.Mode() == MusicMode::Peace);
}

KT1_CASE("MUSIC-CALM-DOWN", "20 s of calm, the battle cue's end and 3 s more return to peace") {
	MusicSwitch m = Started();
	Hits(m, 21);
	KT1_CHECK(m.Mode() == MusicMode::Battle);
	m.Tick(25.0);                                  // calm, but the battle cue still plays
	KT1_CHECK(m.Mode() == MusicMode::Battle);
	KT1_CHECK(m.TrackEnded() == MusicCmd::None);
	KT1_CHECK(m.Tick(2.9) == MusicCmd::None && m.Mode() == MusicMode::Battle);
	KT1_CHECK(m.Tick(0.2) == MusicCmd::PlayPeace && m.Mode() == MusicMode::Peace && m.Count() == 0);
}

KT1_CASE("MUSIC-CALM-BROKEN", "a hit during the wait keeps the battle music") {
	MusicSwitch m = Started();
	Hits(m, 21);
	m.Tick(21.0);
	m.Damage();                                    // a new event cancels the return
	m.TrackEnded();
	KT1_CHECK(m.Tick(10.0) == MusicCmd::None && m.Mode() == MusicMode::Battle);
	KT1_CHECK(m.Tick(15.0) == MusicCmd::PlayPeace);
}

KT1_CASE("MUSIC-PAUSE", "game pause freezes the timers and pauses the cue; events are ignored") {
	MusicSwitch m = Started();
	Hits(m, 21);
	KT1_CHECK(m.SetPaused(true) == MusicCmd::Pause);
	m.Tick(60.0);
	KT1_CHECK(m.Damage() == MusicCmd::None && m.Clock() < 5.0 && m.Mode() == MusicMode::Battle);
	KT1_CHECK(m.SetPaused(false) == MusicCmd::Resume);
	m.TrackEnded();
	KT1_CHECK(m.Tick(19.0) == MusicCmd::None && m.Mode() == MusicMode::Battle);   // the pause did not count
	KT1_CHECK(m.Tick(5.0) == MusicCmd::PlayPeace);
}

KT1_CASE("MUSIC-VOLUME", "music volume 0 pauses, more resumes; a pause and zero volume need both lifted") {
	MusicSwitch m = Started();
	KT1_CHECK(m.SetVolume(0.0f) == MusicCmd::Pause && m.Paused());
	KT1_CHECK(m.SetPaused(true) == MusicCmd::None);
	KT1_CHECK(m.SetPaused(false) == MusicCmd::None);   // volume is still 0
	KT1_CHECK(m.SetVolume(0.4f) == MusicCmd::Resume && m.Volume() == 0.4f);
	KT1_CHECK(m.SetVolume(5.0f) == MusicCmd::None && m.Volume() == 1.0f);
}

KT1_CASE("MUSIC-VOLUME-SWITCH", "the state keeps counting at volume 0 but plays nothing") {
	MusicSwitch m = Started();
	m.SetVolume(0.0f);
	KT1_CHECK(Hits(m, 25) == MusicCmd::None && m.Mode() == MusicMode::Battle);
	m.TrackEnded();
	KT1_CHECK(m.Tick(40.0) == MusicCmd::None && m.Mode() == MusicMode::Peace);
	KT1_CHECK(m.SetVolume(1.0f) == MusicCmd::PlayPeace);   // not the old battle cue
}

KT1_CASE("MUSIC-SPEED", "game speed does not change the real-second rule") {
	for (float speed : {0.5f, 1.0f, 4.0f, 8.0f}) {
		MusicSwitch m = Started();
		m.SetSpeed(speed);
		Hits(m, 21);
		m.TrackEnded();
		KT1_CHECK(m.Speed() == speed);
		KT1_CHECK(m.Tick(19.0) == MusicCmd::None && m.Mode() == MusicMode::Battle);
		KT1_CHECK(m.Tick(5.0) == MusicCmd::PlayPeace);
	}
}

KT1_CASE("MUSIC-REPLAY", "the same events give the same commands at the same times whatever the step size (replay at any speed)") {
	struct Entry { MusicCmd cmd; double at; };
	// 60 s in fifths of a second, each cut into n steps: 25 hits 0.2 s apart from 0 s, the battle cue ends at 10 s
	auto run = [](int n) {
		MusicSwitch m = Started();
		std::vector<Entry> log;
		const double step = 0.2 / n;
		const auto note = [&](MusicCmd c, double at) { if (c != MusicCmd::None) log.push_back({c, at}); };
		for (int fifth = 0; fifth < 300; ++fifth) {
			const double t = fifth * 0.2;
			if (fifth < 25) note(m.Damage(), t);
			if (fifth == 50) note(m.TrackEnded(), t);
			for (int k = 1; k <= n; ++k) note(m.Tick(step), t + k * step);
		}
		return log;
	};
	for (const int n : {1, 2, 4, 12, 20}) {
		const std::vector<Entry> log = run(n);
		const std::string at = "steps per fifth " + std::to_string(n);
		KT1_CHECK_MSG(log.size() == 2, at + ": " + std::to_string(log.size()) + " commands");
		if (log.size() != 2) continue;
		// the 21st hit, at 4.0 s
		KT1_CHECK_MSG(log[0].cmd == MusicCmd::PlayBattle && std::fabs(log[0].at - 4.0) < 1e-6, at + ": battle at " + std::to_string(log[0].at));
		// the last hit at 4.8 s, 20 s of calm, seen by the next whole second's check: 25 s, one step late at most (rounding)
		KT1_CHECK_MSG(log[1].cmd == MusicCmd::PlayPeace && log[1].at > 25.0 - 1e-6 && log[1].at < 25.0 + 0.2 / n + 1e-6,
			at + ": peace at " + std::to_string(log[1].at));
	}
}

KT1_CASE("MUSIC-PEACE-LOOP", "a finished peace cue is followed by the next, none when silent") {
	MusicSwitch m = Started();
	KT1_CHECK(m.TrackEnded() == MusicCmd::PlayPeace);
	m.SetVolume(0.0f);
	KT1_CHECK(m.TrackEnded() == MusicCmd::None && m.SetVolume(1.0f) == MusicCmd::PlayPeace);
	KT1_CHECK(m.Stop() == MusicCmd::Stop && m.Mode() == MusicMode::Off && m.Stop() == MusicCmd::None);
}
