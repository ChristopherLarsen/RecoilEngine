/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 music player wiring with a fake sink (no sound device).
// Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only MUSICP-

#include "../KT1Test.h"

#include <string>
#include <vector>

#include "Game/KT1/Audio/Manager/MusicPlayer.h"

using namespace KT1::Audio;

namespace {
struct FakeSink final : MusicSink {
	std::vector<std::string> calls;
	bool playing = false;
	void Play(const std::string& f) override { calls.push_back("play:" + f); playing = true; }
	void Pause() override { calls.push_back("pause"); }
	void Resume() override { calls.push_back("resume"); }
	void Stop() override { calls.push_back("stop"); playing = false; }
	bool Playing() const override { return playing; }
};
const std::vector<std::string> P = {"p1", "p2"};
const std::vector<std::string> B = {"b1", "b2"};
void Hit(MusicPlayer& m, int n, bool own = true) { for (int i = 0; i < n; ++i) { m.Damage(own); m.Frame(0.1, false, 1.0f); } }
}

KT1_CASE("MUSICP-01", "no files: silent, no sink call, inactive") {
	FakeSink s; MusicPlayer m(&s);
	m.SetCatalog({}, {});
	m.MatchStart(); Hit(m, 50);
	for (int i = 0; i < 1000; ++i) m.Frame(0.5, i % 7 == 0, 0.5f);
	m.MatchEnd();
	KT1_CHECK(!m.Active());
	KT1_CHECK(s.calls.empty());
	KT1_CHECK(m.Plays() == 0);
}

KT1_CASE("MUSICP-02", "no sink: no crash, inactive") {
	MusicPlayer m; m.SetCatalog(P, B);
	m.MatchStart(); m.Damage(true); m.Frame(1.0, false, 1.0f);
	KT1_CHECK(!m.Active());
}

KT1_CASE("MUSICP-03", "match start plays the first peace file") {
	FakeSink s; MusicPlayer m(&s); m.SetCatalog(P, B);
	m.MatchStart();
	KT1_CHECK(s.calls.size() == 1 && s.calls[0] == "play:p1");
	m.MatchStart();                       // a second start does nothing
	KT1_CHECK(s.calls.size() == 1);
}

KT1_CASE("MUSICP-04", "damage to the own army inside the gap switches to battle") {
	FakeSink s; MusicPlayer m(&s); m.SetCatalog(P, B); m.MatchStart();
	Hit(m, 25);
	KT1_CHECK(m.Switch().Mode() == MusicMode::Battle);
	KT1_CHECK(s.calls.back() == "play:b1");
}

KT1_CASE("MUSICP-05", "damage to other armies does not switch") {
	FakeSink s; MusicPlayer m(&s); m.SetCatalog(P, B); m.MatchStart();
	Hit(m, 60, false);
	KT1_CHECK(m.Switch().Mode() == MusicMode::Peace);
	KT1_CHECK(s.calls.size() == 1);
}

KT1_CASE("MUSICP-06", "end of track plays the next file of the same set") {
	FakeSink s; MusicPlayer m(&s); m.SetCatalog(P, B); m.MatchStart();
	s.playing = false;                    // p1 ended
	m.Frame(0.5, false, 1.0f);
	KT1_CHECK(s.calls.back() == "play:p2");
	s.playing = false;
	m.Frame(0.5, false, 1.0f);
	KT1_CHECK(s.calls.back() == "play:p1");   // wraps
}

KT1_CASE("MUSICP-07", "game pause pauses, unpause resumes, track end while paused is not acted on") {
	FakeSink s; MusicPlayer m(&s); m.SetCatalog(P, B); m.MatchStart();
	m.Frame(0.1, true, 1.0f);
	KT1_CHECK(s.calls.back() == "pause");
	const size_t n = s.calls.size();
	s.playing = false;
	m.Frame(0.1, true, 1.0f);
	KT1_CHECK(s.calls.size() == n);
	m.Frame(0.1, false, 1.0f);
	KT1_CHECK(s.calls.size() > n);
}

KT1_CASE("MUSICP-08", "volume 0 pauses, volume back resumes, no calls when volume is steady") {
	FakeSink s; MusicPlayer m(&s); m.SetCatalog(P, B); m.MatchStart();
	m.Frame(0.1, false, 0.0f);
	KT1_CHECK(s.calls.back() == "pause");
	const size_t n = s.calls.size();
	for (int i = 0; i < 20; ++i) m.Frame(0.1, false, 0.0f);
	KT1_CHECK(s.calls.size() == n);
	m.Frame(0.1, false, 0.8f);
	KT1_CHECK(s.calls.back() == "resume");
	KT1_CHECK(m.Switch().Volume() > 0.79f && m.Switch().Volume() < 0.81f);
}

KT1_CASE("MUSICP-09", "steady frames with a playing track make no sink calls") {
	FakeSink s; MusicPlayer m(&s); m.SetCatalog(P, B); m.MatchStart();
	for (int i = 0; i < 200; ++i) m.Frame(0.016, false, 1.0f);
	KT1_CHECK(s.calls.size() == 1);
}

KT1_CASE("MUSICP-10", "match end stops, later events do nothing") {
	FakeSink s; MusicPlayer m(&s); m.SetCatalog(P, B); m.MatchStart();
	m.MatchEnd();
	KT1_CHECK(s.calls.back() == "stop");
	const size_t n = s.calls.size();
	Hit(m, 30); m.Frame(5.0, false, 1.0f);
	KT1_CHECK(s.calls.size() == n);
}

namespace {
// behaves as AudioChannel and CSoundSource do: a play over a running stream clears the channel's current source, and a new
// stream's gain leaves out the channel's volume until SetVolume
struct FakeChannel {
	struct Src { std::string file; float gain = 0.0f; bool runs = false; };
	std::vector<Src> srcs = std::vector<Src>(4);
	int cur = -1;
	float volume = 1.0f;
	void StreamStop() { if (cur >= 0) { srcs[size_t(cur)].runs = false; cur = -1; } }
	void StreamPlay(const std::string& f, float v, bool) {
		int use = cur;
		if (use < 0) { for (use = 0; srcs[size_t(use)].runs; ++use) {} cur = use; }
		if (srcs[size_t(use)].runs) cur = -1;
		srcs[size_t(use)] = Src{f, v, true};
	}
	void SetVolume(float v) { volume = v; if (cur >= 0) srcs[size_t(cur)].gain = v; }
	float GetVolume() const { return volume; }
	void StreamPause() { ++pauses; }
	float StreamGetPlayTime() const { return cur >= 0 ? 1.0f : 0.0f; }
	int pauses = 0;
	int Running() const { int n = 0; for (const Src& s : srcs) n += s.runs ? 1 : 0; return n; }
};
}

KT1_CASE("MUSICP-11", "a new cue replaces the running one: one stream runs, and volume and stop still reach it") {
	FakeChannel ch;
	for (const char* f : {"p1", "b1", "p2", "b2"}) {
		StartCue(ch, f);
		KT1_CHECK(ch.Running() == 1);
		KT1_CHECK(ch.cur >= 0 && ch.srcs[size_t(ch.cur)].file == f);
	}
	ch.StreamStop();
	KT1_CHECK(ch.Running() == 0);
}

KT1_CASE("MUSICP-12", "a new cue starts at the music volume, not at full volume") {
	FakeChannel ch;
	ch.SetVolume(0.3f);
	for (const char* f : {"p1", "b1"}) {
		StartCue(ch, f);
		KT1_CHECK(ch.cur >= 0 && ch.srcs[size_t(ch.cur)].gain == 0.3f);
	}
	KT1_CHECK(ch.GetVolume() == 0.3f);
}

KT1_CASE("MUSICP-13", "the way back to the menu: the sound shuts down before the match ends, and the music's stop finds no channel") {
	FakeChannel real;
	FakeChannel* ch = &real;
	ChannelSink<FakeChannel> sink(ch);
	MusicPlayer m(&sink);
	m.SetCatalog({"p1"}, {"b1"});
	m.MatchStart();
	KT1_CHECK(real.Running() == 1 && sink.Playing());
	ch = nullptr;
	m.Frame(1.0, true, 0.5f);
	m.Frame(1.0, false, 1.0f);
	m.MatchEnd();
	KT1_CHECK(!sink.Playing() && !sink.started && real.pauses == 0);
	FakeChannel next;   // the next match has a new channel
	ch = &next;
	m.MatchStart();
	KT1_CHECK(next.Running() == 1 && sink.Playing());
	m.MatchEnd();
	KT1_CHECK(next.Running() == 0);
}
