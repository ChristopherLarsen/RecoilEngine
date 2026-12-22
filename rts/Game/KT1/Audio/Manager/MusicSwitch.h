/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 battle and peace music (row music-battle-peace), engine-free. The original's rule (UserMusic.lua, audit-music-ambient.md):
// each hit on the focus army is one battle event; a gap of more than 3 s resets the count; more than 20 events start the battle
// music at once (it cuts the peace music); after 20 s without an event the game waits for the battle cue to end, then 3 s more,
// and goes back to peace music; checked once a second. Music volume 0 pauses the music; so does game pause.
// The player gives the clock (real seconds, game speed does not change it) and plays what the commands say. A set with no
// tracks, or none given, makes the whole class do nothing. No engine include; header only.

#ifndef KT1_AUDIO_MUSIC_SWITCH_H
#define KT1_AUDIO_MUSIC_SWITCH_H

#include <cmath>
#include <utility>

namespace KT1::Audio {

enum class MusicCmd { None, PlayPeace, PlayBattle, Pause, Resume, Stop };
enum class MusicMode { Off, Peace, Battle };

struct MusicRules {                 // PARITY: the original's values
	int battleEvents = 20;          // battle starts when the count passes this
	double eventGap = 3.0;          // seconds; a longer gap resets the count
	double calm = 20.0;             // seconds without an event before it goes back
	double tail = 3.0;              // seconds after the battle cue ends
	double check = 1.0;             // seconds between checks
};

class MusicSwitch {
public:
	explicit MusicSwitch(MusicRules r = {}): rules(r) {}

	// which sets exist; nothing without peace tracks (a set with only battle music has no peace to go back to)
	void SetTracks(int peaceTracks, int battleTracks) { peace = peaceTracks; battle = battleTracks; }
	bool Active() const { return peace > 0; }

	// match start: peace music starts
	MusicCmd Start() {
		if (!Active() || mode != MusicMode::Off) return MusicCmd::None;
		mode = MusicMode::Peace;
		return Issue(MusicCmd::PlayPeace);
	}
	MusicCmd Stop() {
		if (mode == MusicMode::Off) return MusicCmd::None;
		mode = MusicMode::Off; calming = false; count = 0; pending = MusicCmd::None;
		return MusicCmd::Stop;
	}

	// the music volume option, 0..1: zero pauses, more resumes
	MusicCmd SetVolume(float v) { volume = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); return PauseEdge(); }
	// game pause
	MusicCmd SetPaused(bool p) { gamePaused = p; return PauseEdge(); }
	float Volume() const { return volume; }
	// the game speed is kept for the readout only: the rule counts real seconds
	void SetSpeed(float s) { speed = s; }
	float Speed() const { return speed; }

	// one hit on the focus army
	MusicCmd Damage() {
		if (!Active() || battle <= 0 || mode == MusicMode::Off || gamePaused) return MusicCmd::None;
		if (count == 0 || now - lastEvent > rules.eventGap) count = 0;
		++count;
		lastEvent = now;
		calming = false;
		if (count > rules.battleEvents && mode != MusicMode::Battle) {
			mode = MusicMode::Battle;
			battleEnded = false;
			return Issue(MusicCmd::PlayBattle);
		}
		return MusicCmd::None;
	}

	// the playing cue finished (the player reports it)
	MusicCmd TrackEnded() {
		if (mode == MusicMode::Battle) { battleEnded = true; endedAt = now; return MusicCmd::None; }
		if (mode == MusicMode::Peace) return Issue(MusicCmd::PlayPeace);
		return MusicCmd::None;
	}

	// real seconds since the last call; frozen while the game is paused. Returns the command the second's check gives.
	MusicCmd Tick(double dt) {
		if (mode == MusicMode::Off || dt <= 0.0) return MusicCmd::None;
		if (gamePaused) return MusicCmd::None;
		now += dt;
		MusicCmd out = MusicCmd::None;
		sinceCheck += dt;
		while (sinceCheck >= rules.check) {
			sinceCheck -= rules.check;
			if (mode == MusicMode::Battle && now - lastEvent >= rules.calm) calming = true;
		}
		if (mode == MusicMode::Battle && calming && battleEnded && now - endedAt >= rules.tail) {
			mode = MusicMode::Peace;
			calming = false; battleEnded = false; count = 0;
			out = Issue(MusicCmd::PlayPeace);
		}
		return out;
	}

	MusicMode Mode() const { return mode; }
	int Count() const { return count; }
	bool Paused() const { return gamePaused || volume <= 0.0f; }
	double Clock() const { return now; }

private:
	bool Audible() const { return !Paused(); }
	// a play while paused is kept and issued when the music resumes, so a cue of the old mode never comes back
	MusicCmd Issue(MusicCmd c) {
		if (Audible()) { pending = MusicCmd::None; return c; }
		pending = c;
		return MusicCmd::None;
	}
	MusicCmd PauseEdge() {
		const bool p = Paused();
		if (mode == MusicMode::Off || p == wasPaused) { wasPaused = p; return MusicCmd::None; }
		wasPaused = p;
		if (p) return MusicCmd::Pause;
		return std::exchange(pending, MusicCmd::None) != MusicCmd::None ? Resumed() : MusicCmd::Resume;
	}

	MusicCmd Resumed() const { return mode == MusicMode::Battle ? MusicCmd::PlayBattle : MusicCmd::PlayPeace; }

	MusicRules rules;
	int peace = 0, battle = 0;
	MusicMode mode = MusicMode::Off;
	MusicCmd pending = MusicCmd::None;
	bool gamePaused = false, wasPaused = false, calming = false, battleEnded = false;
	float volume = 1.0f, speed = 1.0f;
	int count = 0;
	double now = 0.0, lastEvent = 0.0, endedAt = 0.0, sinceCheck = 0.0;
};

} // namespace KT1::Audio

#endif
