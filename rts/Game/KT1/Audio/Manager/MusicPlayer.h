/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 music player (row music-battle-peace): drives MusicSwitch from the game's events and plays through a sink.
// Engine-free: the sink is an interface (the engine glue uses the BGMusic channel, the tests use a fake). With no tracks
// the player is inactive: every call returns at the first line and costs one branch.

#ifndef KT1_AUDIO_MUSIC_PLAYER_H
#define KT1_AUDIO_MUSIC_PLAYER_H

#include <string>
#include <vector>

#include "MusicSwitch.h"

namespace KT1::Audio {

struct MusicSink {
	virtual ~MusicSink() = default;
	virtual void Play(const std::string& file) = 0;   // starts this cue now (replaces the playing one)
	virtual void Pause() = 0;
	virtual void Resume() = 0;
	virtual void Stop() = 0;
	virtual bool Playing() const = 0;                 // a cue is playing (false once it ended; false while paused is the sink's to handle)
};

// Starts a cue on a stream channel (IAudioChannel, or the tests' fake). Stop first: a play over a running stream makes the
// channel forget its source, and the cue then runs on out of reach of volume and stop. The volume again after the start: a new
// stream starts at its own gain, without the channel's volume.
template<class Channel>
void StartCue(Channel& ch, const std::string& file) {
	ch.StreamStop();
	ch.StreamPlay(file, 1.0f, false);
	ch.SetVolume(ch.GetVolume());
}

// The engine's music channel as a sink. The channel is gone (null) from the moment the sound shuts down: on the way back to the menu that is
// before the match ends, and the match's end still stops the music.
template<class Channel>
struct ChannelSink final : MusicSink {
	explicit ChannelSink(Channel*& c): channel(c) {}
	void Play(const std::string& file) override {
		if (channel == nullptr) return;
		StartCue(*channel, file);
		paused = false; started = true; grace = 30;
	}
	void Pause() override { if (channel != nullptr && started && !paused) { channel->StreamPause(); paused = true; } }
	void Resume() override { if (channel != nullptr && started && paused) { channel->StreamPause(); paused = false; } }
	void Stop() override { if (channel != nullptr) channel->StreamStop(); paused = started = false; }
	// a finished stream drops its source: play time reads 0 again; give a new cue a few polls to start
	bool Playing() const override {
		if (channel == nullptr || !started) return false;
		if (paused || channel->StreamGetPlayTime() > 0.0f) { grace = 30; return true; }
		return grace-- > 0;
	}
	Channel*& channel;
	mutable int grace = 30;
	bool paused = false, started = false;
};

class MusicPlayer {
public:
	explicit MusicPlayer(MusicSink* s = nullptr, MusicRules r = {}): sink(s), sw(r) {}

	void SetSink(MusicSink* s) { sink = s; }
	// the files of each set; empty peace set: no music at all
	void SetCatalog(std::vector<std::string> peaceFiles, std::vector<std::string> battleFiles) {
		peace = std::move(peaceFiles); battle = std::move(battleFiles);
		sw.SetTracks(int(peace.size()), int(battle.size()));
		nextPeace = nextBattle = 0;
	}
	bool Active() const { return sink != nullptr && sw.Active(); }

	// match start
	void MatchStart() { if (!Active()) return; Do(sw.Start()); }
	void MatchEnd() { if (!Active()) return; Do(sw.Stop()); }
	// one hit on a unit; the caller says whether it belongs to the focus army
	void Damage(bool ownArmy) { if (!Active() || !ownArmy) return; Do(sw.Damage()); }
	// each frame: real seconds since the last call, game pause, music volume 0..1
	void Frame(double dt, bool paused, float volume) {
		if (!Active()) return;
		if (volume != sw.Volume()) Do(sw.SetVolume(volume));
		if (paused != pausedLast) { pausedLast = paused; Do(sw.SetPaused(paused)); }
		if (sw.Mode() == MusicMode::Off) return;
		if (!sw.Paused() && playing && !sink->Playing()) { playing = false; Do(sw.TrackEnded()); }
		Do(sw.Tick(dt));
	}

	const MusicSwitch& Switch() const { return sw; }
	const std::string& Current() const { return current; }
	int Plays() const { return plays; }

private:
	void Do(MusicCmd c) {
		switch (c) {
			case MusicCmd::PlayPeace:  Play(peace, nextPeace); break;
			case MusicCmd::PlayBattle: Play(battle, nextBattle); break;
			case MusicCmd::Pause:      sink->Pause(); break;
			case MusicCmd::Resume:     sink->Resume(); break;
			case MusicCmd::Stop:       sink->Stop(); playing = false; current.clear(); break;
			case MusicCmd::None: break;
		}
	}
	void Play(const std::vector<std::string>& set, size_t& next) {
		if (set.empty()) return;
		current = set[next % set.size()];
		++next;
		++plays;
		playing = true;
		sink->Play(current);
	}

	MusicSink* sink;
	MusicSwitch sw;
	std::vector<std::string> peace, battle;
	std::string current;
	size_t nextPeace = 0, nextBattle = 0;
	int plays = 0;
	bool pausedLast = false, playing = false;
};

// Engine glue (MusicPlayerEngine.cpp): one player for the match, BGMusic channel sink, tracks from the archive
// sounds/music/peace/*.ogg and sounds/music/battle/*.ogg. No files: nothing happens.
void MusicMatchStart();
void MusicMatchEnd();
void MusicDamage(int team);       // a hit on a unit of this team
void MusicFrame(bool paused);     // each unsynced frame

} // namespace KT1::Audio

#endif
