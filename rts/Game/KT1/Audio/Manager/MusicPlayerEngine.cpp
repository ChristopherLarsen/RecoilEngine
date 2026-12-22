// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "MusicPlayer.h"

#include <algorithm>
#include <memory>

#include "Game/GlobalUnsynced.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"
#include "System/Sound/ISoundChannels.h"
#include "System/Sound/IAudioChannel.h"

namespace KT1::Audio {
namespace {

struct ChannelSink final : MusicSink {
	void Play(const std::string& file) override { Channels::BGMusic->StreamPlay(file, 1.0f, false); paused = false; started = true; grace = 30; }
	void Pause() override { if (started && !paused) { Channels::BGMusic->StreamPause(); paused = true; } }
	void Resume() override { if (started && paused) { Channels::BGMusic->StreamPause(); paused = false; } }
	void Stop() override { Channels::BGMusic->StreamStop(); paused = started = false; }
	// a finished stream drops its source: play time reads 0 again; give a new cue a few polls to start
	bool Playing() const override {
		if (!started) return false;
		if (paused || Channels::BGMusic->StreamGetPlayTime() > 0.0f) { grace = 30; return true; }
		return grace-- > 0;
	}
	mutable int grace = 30;
	bool paused = false, started = false;
};

std::vector<std::string> Files(const std::string& dir) {
	std::vector<std::string> out;
	if (vfsHandler == nullptr) return out;
	for (const auto& f: vfsHandler->GetFilesInDir(dir, false, CVFSHandler::Section::Mod))
		if (FileSystem::GetExtensionLowerCase(f) == "ogg") out.push_back(dir + f);
	std::sort(out.begin(), out.end());
	return out;
}

struct State {
	ChannelSink sink;
	MusicPlayer player{&sink};
	spring_time last = spring_notime;
	bool loaded = false;
};
State& S() { static State s; return s; }

} // namespace

void MusicMatchStart() {
	State& s = S();
	s.loaded = true;
	s.player.SetCatalog(Files("sounds/music/peace/"), Files("sounds/music/battle/"));
	s.last = spring_gettime();
	if (s.player.Active()) LOG("[KT1] music: %d peace, %d battle", int(Files("sounds/music/peace/").size()), int(Files("sounds/music/battle/").size()));
	s.player.MatchStart();
}

void MusicMatchEnd() {
	State& s = S();
	s.player.MatchEnd();
	s.loaded = false;
}

void MusicDamage(int team) {
	State& s = S();
	if (!s.loaded) return;
	s.player.Damage(!gu->spectating && team == gu->myTeam);
}

void MusicFrame(bool paused) {
	State& s = S();
	if (!s.loaded || !s.player.Active()) return;
	const spring_time now = spring_gettime();
	const double dt = s.last == spring_notime ? 0.0 : (now - s.last).toSecsd();
	s.last = now;
	const float vol = std::clamp(configHandler->GetInt("snd_volmusic") * 0.01f, 0.0f, 1.0f);
	s.player.Frame(dt, paused, vol);
}

} // namespace KT1::Audio
