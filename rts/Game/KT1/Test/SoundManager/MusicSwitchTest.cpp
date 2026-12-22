/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 battle and peace music switch, engine-free, with silent stand-in tracks (counts only).
// Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only MUSIC-

#include "../KT1Test.h"

#include <string>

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

KT1_CASE("MUSIC-REPLAY", "the same events give the same commands whatever the step size (replay at any speed)") {
	auto run = [](double step) {
		MusicSwitch m = Started();
		std::string log;
		double t = 0.0;
		for (int ev = 0; ev < 25; ++ev) {            // 25 hits, 0.2 s apart
			for (; t < ev * 0.2 - 1e-9; t += step) m.Tick(step);
			log += char('0' + static_cast<int>(m.Damage()));
		}
		for (int i = 0; i < 400; ++i) {
			const MusicCmd c = m.Tick(0.1);
			log += char('0' + static_cast<int>(c));
			if (m.Mode() == MusicMode::Battle && i == 50) m.TrackEnded();
		}
		return log;
	};
	KT1_CHECK(run(0.05) == run(0.05));
	const std::string a = run(0.05), b = run(0.01);
	KT1_CHECK(a.find('2') != std::string::npos && b.find('1') != std::string::npos);   // battle and peace each started
	KT1_CHECK(a.size() == b.size());
}

KT1_CASE("MUSIC-PEACE-LOOP", "a finished peace cue is followed by the next, none when silent") {
	MusicSwitch m = Started();
	KT1_CHECK(m.TrackEnded() == MusicCmd::PlayPeace);
	m.SetVolume(0.0f);
	KT1_CHECK(m.TrackEnded() == MusicCmd::None && m.SetVolume(1.0f) == MusicCmd::PlayPeace);
	KT1_CHECK(m.Stop() == MusicCmd::Stop && m.Mode() == MusicMode::Off && m.Stop() == MusicCmd::None);
}
