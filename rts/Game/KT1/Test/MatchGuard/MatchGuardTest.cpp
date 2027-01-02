/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/HudSession/Eject.h"
#include "Game/KT1/Core/MatchGuard/Guard.h"
#include "Game/KT1/Core/MatchGuard/Waiting.h"
#include "Game/KT1/Core/MatchGuard/CheatArgs.h"
#include "Game/KT1/Core/MatchGuard/PathSums.h"
#include "Game/KT1/Core/MatchGuard/PauseOwner.h"
#include "Game/KT1/Core/MatchGuard/SyncDiagnostics.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::MatchGuard;

KT1_CASE("GUARD-OBSERVER-JOIN", "24-084: either a closed lobby or server refuses new observers, legacy launches use the server policy") {
	std::map<std::string, std::string> options;
	KT1_CHECK(MayJoinAsObserver(options, true) && !MayJoinAsObserver(options, false));
	options["opt_allow_observers"] = "0";
	KT1_CHECK(!MayJoinAsObserver(options, true));
	options["opt_observers"] = "1";
	KT1_CHECK(MayJoinAsObserver(options, true) && !MayJoinAsObserver(options, false));
	options["observers"] = "false";
	KT1_CHECK(!MayJoinAsObserver(options, true));
}

KT1_CASE("GUARD-SYNC-DIAGNOSTICS", "01-007: retain late peers and both digests through notice cooldown without repeating an outstanding frame") {
	SyncDiagnostics d;
	KT1_CHECK(!d.Record(120, 0, 0, 42, 42) && d.history.empty());
	KT1_CHECK(d.Record(120, 1, 2, 42, 60));
	KT1_CHECK(!d.Record(120, 1, 2, 42, 60));
	KT1_CHECK(d.Record(120, 2, 3, 42, 61));
	KT1_CHECK(d.history.at(120).size() == 2);
	KT1_CHECK(d.NotifySpectator(1, 120, 400));
	KT1_CHECK(!d.NotifySpectator(1, 520, 400) && d.NotifySpectator(2, 520, 400));
	KT1_CHECK(d.Record(520, 1, 2, 12, 80) && d.NotifySpectator(1, 521, 400));
	const auto& entry = d.history.at(520).at(1);
	KT1_CHECK(entry.team == 2 && entry.expected == 12 && entry.received == 80);
	for (int frame = 521; frame <= 647; ++frame) d.Record(frame, 2, 3, 8, 9);
	KT1_CHECK(d.history.size() == 128 && d.history.begin()->first == 520);
	KT1_CHECK(!d.Record(120, 1, 2, 42, 60));
}

KT1_CASE("GUARD-CHEAT-ARGS", "27-096/102: malformed commands cannot select team zero or inject another target") {
	KT1_CHECK(CheatTarget("0") == 0 && CheatTarget("003") == 3);
	for (auto text: {"", "-1", "all", "2b", "1.5", "2147483648"}) KT1_CHECK(CheatTarget(text) == -1);
	KT1_CHECK(CheatNumber("-3.5") == -3.5f && CheatNumber("+42") == 42.0f);
	for (auto text: {"", "nan", "inf", "1e500", "42 55", "+-3"}) KT1_CHECK(!CheatNumber(text));
}

KT1_CASE("GUARD-TELEPORT", "27-018: preserve surface or seabed offset over a shoreline") {
	float x = 0, z = 0;
	KT1_CHECK(TeleportPoint("@2,3.5", x, z) && x == 2.0f && z == 3.5f);
	for (auto text: {"2,3", "@nan,5", "@1,3,5", "@,1", "@2,"}) KT1_CHECK(!TeleportPoint(text, x, z));
	KT1_CHECK(TeleportHeight(25, 5, -80, true) == 20);
	KT1_CHECK(TeleportHeight(0, -80, 5, true) == 5);
	KT1_CHECK(TeleportHeight(-80, -80, -30, false) == -30);
}

KT1_CASE("GUARD-CHEAT-SETUP", "15-040: server respects explicit match settings and leaves legacy launches alone") {
	std::map<std::string, std::string> options;
	KT1_CHECK(!SetupCheats(options).has_value());
	options["opt_cheats"] = "1";
	KT1_CHECK(SetupCheats(options) == true);
	options["cheats"] = "0";
	KT1_CHECK(SetupCheats(options) == false);
	options["cheats"] = "";
	KT1_CHECK(SetupCheats(options) == true);
	options["opt_cheats"] = "invalid";
	KT1_CHECK(SetupCheats(options) == false);
}

KT1_CASE("GUARD-RATE-POLL", "24-011: a lower client wins a tie but a later poll supersedes it") {
	RatePoll rates;
	KT1_CHECK(!rates.player);
	rates.Submit(3, 2.0f);
	rates.Submit(1, 0.5f);
	rates.Submit(3, 3.0f);
	rates.Submit(0, 0.0f);
	KT1_CHECK(rates.player == 1u && rates.rate == 0.5f);
	rates.Submit(1, 1.0f);
	KT1_CHECK(rates.player == 1u && rates.rate == 1.0f);
	rates = {};
	rates.Submit(3, 2.0f);
	KT1_CHECK(rates.player == 3u && rates.rate == 2.0f);
}

KT1_CASE("GUARD-HOST-SPEED", "01-068: only the local host can move the speed pin in adjustable host-only play") {
	std::map<std::string, std::string> o{{"game_speed","adjustable"}, {"speed_host_only","1"}};
	KT1_CHECK(HostControlsRate(o, false) && !HostControlsRate(o, true));
	KT1_CHECK(HostRate(true, 1.5f) == 1.5f && HostRate(true, 1.0f) == 1.0f);
	KT1_CHECK(HostRate(true, 0.01f) == 0.1f && HostRate(true, 30.0f) == 20.0f);
	KT1_CHECK(!HostRate(false, 2.0f) && !HostRate(true, 0.0f));
	o["speed_host_only"] = "0";
	KT1_CHECK(!HostControlsRate(o, false));
	o["speed_host_only"] = "1";
	o["game_speed"] = "fast";
	KT1_CHECK(!HostControlsRate(o, false));
	o["game_speed"] = "normal";
	KT1_CHECK(!HostControlsRate(o, false));
}

KT1_CASE("GUARD-OPENING-SPEED", "15-045: only Fast starts at +4, adjustable starts at normal") {
	KT1_CHECK(std::abs(std::stof(OpeningRate("fast")) - std::pow(10.0f, 0.4f)) < 0.000001f);
	KT1_CHECK(std::string(OpeningRate("adjustable")) == "1" && std::string(OpeningRate("normal")) == "1");
	KT1_CHECK(std::string(OpeningRate("")) == "1");
}

KT1_CASE("GUARD-DRIVEN", "a run that sets its own speed keeps it") {
	KT1_CHECK(Driven({{"m1_speed", "10"}}) && Driven({{"simspeed", "1"}}) && Driven({{"frm_test", "1"}}) && Driven({{"test_speed", "5"}}));
	KT1_CHECK(!Driven({}) && !Driven({{"game_speed", "normal"}}) && !Driven({{"opt_game_speed", "x"}}) && !Driven({{"_speed", "1"}}));
	KT1_CHECK(!Driven({{"test_speed", "5"}, {"game_speed", "normal"}}));
}

KT1_CASE("GUARD-DISCONNECT-DELAY", "15-081: the disconnection delay drops a silent player at twice the delay, at least 90 s") {
	KT1_CHECK(DropAfter("10") == 90 && DropAfter("30") == 90 && DropAfter("90") == 180 && !DropAfter("") && !DropAfter("45"));
	std::map<std::string, std::string> delays;
	KT1_CHECK(PeerTimeout(delays) == 0);
	delays["opt_disconnect_delay"] = "90";
	KT1_CHECK(PeerTimeout(delays) == 180);
	delays["disconnect_delay"] = "10";
	KT1_CHECK(PeerTimeout(delays) == 90);
	delays["disconnect_delay"] = "invalid";
	KT1_CHECK(PeerTimeout(delays) == 0);
}

KT1_CASE("GUARD-START-WAITS", "rr-051: the start waits for every player, however long it takes, and goes on without one who was dropped") {
	const Seat here{true, true, false, true, true};
	KT1_CHECK(Start(here, false) == StartVote::Ready);
	KT1_CHECK(Start({}, false) == StartVote::Waits);                             // never connected: no 30 s limit any more
	KT1_CHECK(Start({true, false, false, true, true}, false) == StartVote::Waits);   // connected and loading
	KT1_CHECK(Start({true, true, false, true, false}, false) == StartVote::Waits);   // no start position yet
	KT1_CHECK(Start({true, true, false, true, false}, true) == StartVote::Ready);
	KT1_CHECK(Start({true, true, false, false, false}, false) == StartVote::Ready);  // an observer
	KT1_CHECK(Start({true, false, true, true, false}, false) == StartVote::Absent);  // dropped, or left while loading
}

KT1_CASE("GUARD-AWAITED", "rr-051, rr-046: before the start everyone who is not in the game counts, in the match only a player who had caught up") {
	const Seat missing{}, loading{true, false, false, true, false}, player{true, true, false, true, true}, observer{true, true}, gone{true, true, true, true, true};
	KT1_CHECK(Awaited(missing, false, false) && Awaited(loading, false, false) && Awaited(player, false, false));
	KT1_CHECK(!Awaited(observer, false, false) && Awaited({true}, false, false));   // an observer only while it loads
	KT1_CHECK(Awaited(player, true, false) && !Awaited(player, true, true));
	KT1_CHECK(!Awaited(missing, true, false) && !Awaited(loading, true, false) && !Awaited(observer, true, false));
	KT1_CHECK(!Awaited(gone, false, false) && !Awaited(gone, true, false));
}

KT1_CASE("GUARD-START-PANEL", "rr-028: the waiting panel stands from this player's arrival until everyone is in, observers too, and never in a match alone") {
	const Place in{true, true, true}, loading{false, true, false}, choosing{true, true, false}, watcher{true, false, false}, lateWatcher{};
	const Place recorded{false, true, false, true};
	const auto shows = [](std::vector<Place> places, int own) { return ShowsWait(places, own); };
	KT1_CHECK(shows({in, loading}, 0) && !shows({in, loading}, 1));             // the one who is in sees it, the late one never
	KT1_CHECK(shows({in, in, choosing}, 0) && shows({in, in, lateWatcher}, 1));
	KT1_CHECK(!shows({in, in, watcher}, 0) && shows({watcher, in, loading}, 0));  // an observer who is in holds nobody, and sees it too
	KT1_CHECK(!shows({in}, 0) && !shows({in, in}, 1));
	KT1_CHECK(!shows({loading, loading}, 0) && !shows({choosing, in}, 0));      // before the first messages; one's own choice is no wait
	KT1_CHECK(!shows({watcher, recorded}, 0) && !shows({}, 0) && !shows({in, loading}, -1) && !shows({in, loading}, 2));
}

KT1_CASE("GUARD-LINE-LIMIT", "rr-051: a dead line is given the match's time before the start too, and one who joins a running match the engine's") {
	const Seat loading{true, false, false, true, false}, player{true, true, false, true, true}, gone{true, true, true, true, true};
	KT1_CHECK(LineLimit(loading, false, 180) == 180 && LineLimit(player, false, 180) == 180 && LineLimit(player, true, 180) == 180);
	KT1_CHECK(LineLimit(loading, true, 180) == 0 && LineLimit(gone, true, 180) == 0 && LineLimit({}, false, 180) == 0);
	KT1_CHECK(LineLimit(player, true, 0) == 0);   // no delay in the setup
}

KT1_CASE("GUARD-START-DEAD-LINE", "rr-051: before the start a dead line shows after 5 s, may be voted out after the delay, and is dropped at the match's limit") {
	using namespace KT1::Core::HudSession;
	const Seat loading{true, false, false, true, false};
	const int limit = LineLimit(loading, false, DropAfter("90").value());
	EjectVotes e;
	int shown = -1, votable = -1, dropped = -1;
	for (int now = 0; now < 400 && dropped < 0; ++now) {
		const float quiet = now < 20 ? 0.2f : static_cast<float>(now - 20);   // it dies 20 s into the loading
		const int told = e.ReportLine(3, 0, Awaited(loading, false, false) ? quiet : 0.0f, static_cast<float>(now));
		if (shown < 0 && told >= 5000) shown = now;
		if (votable < 0 && e.Quiet(3, static_cast<float>(now)) >= 90) votable = now;
		if (quiet > static_cast<float>(limit)) dropped = now;
	}
	KT1_CHECK(shown == 25 && votable == 110 && dropped == 201);
}

KT1_CASE("GUARD-STALL", "rr-046: the match stands still once a player is a second behind, at any speed, and goes on when it answers") {
	KT1_CHECK(!Behind(100, 100, 30, 1.0f) && !Behind(129, 100, 30, 1.0f));
	KT1_CHECK(Behind(130, 100, 30, 1.0f));
	KT1_CHECK(!Behind(130, 101, 30, 1.0f));                                  // one answer lets it go on
	KT1_CHECK(Behind(130, 100, 30, 0.5f));                                   // a slowed match keeps the same steps under way
	KT1_CHECK(!Behind(159, 100, 30, 2.0f) && Behind(160, 100, 30, 2.0f));    // twice the speed, twice the steps in a second

	// a line that carries steps with a delay each way: the match runs at full rate as long as the way there and back is under a second
	const auto run = [](int delay, int stallAt, int stallFor) {
		std::vector<int> sentAt;   // the tick of each step
		int sent = 0, answered = 0, most = 0;
		for (int tick = 0; tick < 600; ++tick) {
			const bool silent = tick >= stallAt && tick < stallAt + stallFor;
			while (!silent && answered < sent && sentAt[answered] + delay <= tick) ++answered;
			if (!Behind(sent, answered, 30, 1.0f)) {
				sentAt.push_back(tick);
				++sent;
			}
			most = std::max(most, sent - answered);
		}
		return std::pair(sent, most);
	};
	KT1_CHECK(run(24, 0, 0).first == 600);
	const auto held = run(3, 100, 300);
	KT1_CHECK(held.second == 30 && held.first >= 300 && held.first <= 330);   // ten seconds of silence cost the match ten seconds
}

KT1_CASE("GUARD-STALL-MIXES", "RR-26: no mix of a silent player, one coming back, an observer, a pause and a host alone stops the match for good") {
	struct Peer { bool answers = true, local = false, observer = false, back = false, gone = false; int answered = 0; };
	struct Result { int sent = 0, held = 0; bool atEnd = false; };   // steps made, ticks stood still, still standing still
	// CGameServer's rules as they stand: KT1WatchSilence twice a second, isReconn each 2 s (LagProtection), KT1StalledPlayer each tick
	const auto run = [](std::vector<Peer> peers, int pauseFrom, int pauseTo) {
		constexpr int fps = 30, seconds = 400;
		const float limit = static_cast<float>(DropAfter("10").value());
		KT1::Core::HudSession::EjectVotes silence;
		Result r{3000};   // in the middle of a match; who comes back starts from its first step
		for (Peer& p: peers) p.answered = p.back ? 0 : r.sent;
		for (int tick = 0; tick < seconds * fps; ++tick) {
			const bool paused = tick >= pauseFrom * fps && tick < pauseTo * fps;
			const float now = static_cast<float>(tick) / fps;
			bool waits = false;
			for (int id = 0; id < static_cast<int>(peers.size()); ++id) {
				Peer& p = peers[id];
				if (p.gone) continue;
				if (p.answers && p.answered < r.sent) {
					p.answered = std::min(r.sent, p.answered + 8);
					silence.Forget(id);
				}
				if (tick % (2 * fps) == 0 && !Behind(r.sent, p.answered, fps, 1.0f)) p.back = false;
				const bool counts = !p.local && !p.observer && !p.back;
				if (tick % (fps / 2) == 0) {
					silence.ReportPing(id, 0, counts && !p.answers, now);   // its line is dead, whatever the match does
					p.gone = silence.Quiet(id, now) >= limit;
				}
				waits |= counts && !p.gone && Behind(r.sent, p.answered, fps, 1.0f);
			}
			r.atEnd = !paused && waits;
			r.held += r.atEnd;
			r.sent += !paused && !waits;
		}
		return r;
	};
	const Peer host{true, true}, player{}, silent{false}, observer{false, false, true}, coming{true, false, false, true}, lost{false, false, false, true};
	const int never = 1 << 20, drop = 90 * 30;
	const auto goesOn = [&](std::vector<Peer> peers, int least, int most, int from, int to) {
		const Result r = run(peers, from, to);
		KT1_CHECK(!r.atEnd && r.held >= least && r.held <= most);
	};
	goesOn({host}, 0, 0, never, never);                                    // alone
	goesOn({host, observer}, 0, 0, never, never);                          // an observer who does not answer
	goesOn({host, player, coming}, 0, 0, never, never);
	goesOn({host, player, lost}, 0, 0, never, never);                      // came back and went silent before it caught up
	goesOn({host, silent}, drop - 60, drop + 60, never, never);
	goesOn({host, silent, silent, observer}, drop - 60, drop + 60, never, never);   // the one voter left is no majority: the time limit ends it
	goesOn({host, silent, coming}, drop - 20 * 30 - 60, drop - 20 * 30 + 60, 40, 60);   // the silence counts on in a pause, which holds the match anyway
}

KT1_CASE("GUARD-PAUSES", "the pause allowance") {
	KT1_CHECK(Allowance("none", "unlimited", 3) == 0 && Allowance("few", "", 3) == 3 && !Allowance("unlimited", "none", 3));
	std::map<std::string, std::string> room;
	KT1_CHECK(!MatchAllowance(room));
	room["pause"] = "a few";
	KT1_CHECK(MatchAllowance(room) == 3);
	room["opt_timeouts"] = "none";
	KT1_CHECK(MatchAllowance(room) == 0);
	room["timeouts"] = "unlimited";
	KT1_CHECK(!MatchAllowance(room));
	KT1_CHECK(Allowance("", "a few", 3) == 3 && Allowance("", "none", 3) == 0 && !Allowance("", "", 3));
	Pauses p;
	KT1_CHECK(!p.Refused(1, 1, 1, false) && !p.Refused(1, 1, 2, false) && p.Refused(1, 1, 2, false) && !p.Refused(2, 1, 2, false));
	KT1_CHECK(!p.Refused(1, std::nullopt, 2, false) && !p.Refused(3, 1, 1, true) && p.Refused(3, 1, 1, true));
}

KT1_CASE("GUARD-CHEATS", "the setup's cheats row decides; the match value wins; a bare run keeps its cheats") {
	KT1_CHECK(!CheatsAllowed("", "0") && CheatsAllowed("", "1") && CheatsAllowed("", ""));
	KT1_CHECK(CheatsAllowed("1", "0") && !CheatsAllowed("0", "1") && !CheatsAllowed("0", ""));
	KT1_CHECK(CheatsAtStart("", "1") && !CheatsAtStart("", "") && !CheatsAtStart("", "0") && !CheatsAtStart("0", "1"));
}

KT1_CASE("MATCHGUARD-PAUSE-RACE", "15-061/062: simultaneous requests produce one pause, one owner and one resume") {
	PauseOwner p;
	bool paused = false;
	KT1_CHECK(p.Request(1, paused, true, false) && paused && p.by == 1);
	KT1_CHECK(!p.Request(1, paused, true, false) && !p.Request(2, paused, true, false));
	KT1_CHECK(paused && p.by == 1 && !p.Left(2));
	KT1_CHECK(p.Request(1, paused, false, false) && !paused && p.by == PauseOwner::NONE);
	KT1_CHECK(!p.Request(1, paused, false, false));
	KT1_CHECK(p.Request(1, paused, true, true) && paused);
	KT1_CHECK(p.Request(1, paused, true, true) && !paused);
}

KT1_CASE("MATCHGUARD-PAUSE-RESUME", "PARITY pause.lua: in multiplayer only the pauser resumes at once; others wait past 10 s") {
	PauseOwner p;
	bool paused = false;
	KT1_CHECK(p.Request(1, paused, true, false, 100.0, true) && p.by == 1);
	KT1_CHECK(!p.Request(2, paused, false, false, 101.0, true) && paused && p.by == 1);   // another player, too soon
	KT1_CHECK(!p.Request(2, paused, false, false, 110.0, true) && paused);               // exactly 10 s: still waits
	KT1_CHECK(p.Request(2, paused, false, false, 110.5, true) && !paused);               // past 10 s: allowed
	KT1_CHECK(p.Request(1, paused, true, false, 200.0, true));
	KT1_CHECK(p.Request(1, paused, false, false, 200.1, true) && !paused);               // the pauser resumes at once
	KT1_CHECK(p.Request(1, paused, true, false, 300.0, false) && p.Request(2, paused, false, false, 300.1, false) && !paused);   // solo: free
	paused = true; p.Set(PauseOwner::NONE, true);
	KT1_CHECK(p.Request(3, paused, false, false, 302.0, true) && !paused);                 // nobody holds it: anyone resumes
}

KT1_CASE("MATCHGUARD-PAUSE-OBSERVER", "UI8b: an observer resumes another's pause past 10 s, at once only when alone") {
	KT1_CHECK(PauseOwner::Shared(2, 2, false) && !PauseOwner::Shared(1, 2, false));
	KT1_CHECK(PauseOwner::Shared(1, 2, true) && PauseOwner::Shared(2, 3, true) && !PauseOwner::Shared(0, 1, true));
	PauseOwner p;
	bool paused = false;
	KT1_CHECK(p.Request(1, paused, true, false, 100.0, true));
	KT1_CHECK(!p.Request(7, paused, false, false, 105.0, PauseOwner::Shared(1, 2, true)) && paused);
	KT1_CHECK(p.Request(7, paused, false, false, 110.5, PauseOwner::Shared(1, 2, true)) && !paused);
}

KT1_CASE("MATCHGUARD-PAUSE-LEAVE", "recheck 01-019: a player who leaves while holding the pause resumes the game; anyone else leaving does not") {
	KT1::Core::MatchGuard::PauseOwner p;
	KT1_CHECK(!p.Left(0));                       // running: nothing to resume
	p.Set(1, true);
	KT1_CHECK(!p.Left(2) && p.by == 1);          // another player leaves: the pause holds
	KT1_CHECK(p.Left(1) && p.by == KT1::Core::MatchGuard::PauseOwner::NONE);
	KT1_CHECK(!p.Left(1));                       // once only
	p.Set(1, true);
	p.Set(2, false);                             // unpaused by hand
	KT1_CHECK(!p.Left(1));
	p.Set(KT1::Core::MatchGuard::PauseOwner::NONE, true);   // the host interface's pause has no player
	KT1_CHECK(!p.Left(0) && !p.Left(1));
}

KT1_CASE("GUARD-PATH-SUMS", "players with different map data do not start together, and one who comes back with other data stays out") {
	KT1_CHECK(!SplitOf({}));
	KT1_CHECK(!SplitOf({{0, 7}}));
	KT1_CHECK(!SplitOf({{0, 7}, {1, 7}, {2, 7}}));
	KT1_CHECK(SplitOf({{0, 7}, {1, 8}}) == (PathSplit{1, 0}));            // two players: both are named
	KT1_CHECK(SplitOf({{0, 8}, {1, 7}, {2, 7}}) == (PathSplit{0, 1}));    // the one on its own is named first, wherever it stands
	KT1_CHECK(SplitOf({{3, 7}, {4, 7}, {6, 8}}) == (PathSplit{6, 3}));
	KT1_CHECK(!SplitOf({{0, 7}, {1, NO_SUM}}));                             // not sent, or no file could be written: nothing to compare
	KT1_CHECK(!SplitOf({{0, NO_SUM}, {1, NO_SUM}}));
	KT1_CHECK(SplitOf({{0, NO_SUM}, {1, 7}, {2, 8}}) == (PathSplit{2, 1}));
	KT1_CHECK(MayReturn({{0, 7}, {1, 7}}, 7));
	KT1_CHECK(!MayReturn({{0, 7}, {1, 7}}, 8));
	KT1_CHECK(MayReturn({{0, 7}, {1, 7}}, NO_SUM) && MayReturn({}, 8) && MayReturn({{0, NO_SUM}}, 8));
}
