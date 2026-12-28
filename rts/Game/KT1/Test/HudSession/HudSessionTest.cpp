/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include <chrono>

#include "../KT1Test.h"
#include "Game/KT1/Core/HudSession/Controls.h"
#include "Game/KT1/Core/HudSession/Menu.h"
#include "Game/KT1/Core/HudSession/LineKeeper.h"
#include "Game/KT1/Core/HudSession/PaceRule.h"
#include "Game/KT1/Core/HudSession/Pause.h"

using namespace KT1::Core::HudSession;

KT1_CASE("HUD-EJECT-PACED", "24-009/020/091: a capped frame lead still becomes silent, replies and departing voters reset the vote") {
	EjectVotes e;
	KT1_CHECK(e.ReportPing(5, 1000, true, 20) == 1000);
	KT1_CHECK(e.ReportPing(5, 1000, true, 24.5f) == 1000);
	KT1_CHECK(e.ReportPing(5, 1000, true, 25) == 5000 && e.Silent(5, 25));
	KT1_CHECK(e.Quiet(5, 30) == DropGrace("strict"));
	KT1_CHECK(!e.Vote(1, 5, {1, 2, 3}).passed);
	e.Left(1);
	KT1_CHECK(!e.Vote(2, 5, {1, 2, 3}).passed);
	e.Forget(5);
	KT1_CHECK(e.Quiet(5, 60) == 0 && e.ReportPing(5, 9000, true, 60) < 5000);
	KT1_CHECK(e.ReportPing(5, 1000, true, 90) == 30000 && e.Quiet(5, 90) == DropGrace("quick"));
	KT1_CHECK(!e.Vote(3, 5, {1, 2, 3}).passed);
	KT1_CHECK(e.Vote(1, 5, {1, 2, 3}).passed);
	KT1_CHECK(e.ReportPing(5, 1000, false, 99) == 1000 && e.Quiet(5, 99) == 0);
}

KT1_CASE("HUD-SESSION-CONTROLS", "18-040: the tab row and map controls retain their choices through F11") {
	Controls controls;
	const auto visible = [&](bool hidden) {
		std::map<std::string, bool> parts;
		controls.Paint(hidden, [&](const char* id, bool on) { parts[id] = on; });
		return parts;
	};
	const auto initial = visible(false);
	KT1_CHECK(initial.at("session") && initial.at("pingbar") && initial.at("sc-eye"));
	KT1_CHECK(controls.Toggle(Group::Map, false));
	const auto tabs = visible(false);
	KT1_CHECK(tabs.at("session") && !tabs.at("pingbar") && !tabs.at("sc-eye"));
	const auto none = visible(true);
	KT1_CHECK(!none.at("session") && !none.at("pingbar") && !none.at("sc-eye"));
	KT1_CHECK(!controls.Toggle(Group::Tabs, true) && !controls.Toggle(Group::Map, true));
	KT1_CHECK(visible(false) == tabs);
	KT1_CHECK(controls.Toggle(Group::Tabs, false) && visible(false) == none);
	controls.Reveal(false);   // Menu or Relations brings back the session row.
	KT1_CHECK(visible(false) == tabs);
	controls.Reveal(true);   // Visibility also brings back the map controls.
	KT1_CHECK(visible(false) == initial);
	KT1_CHECK(controls.Toggle(Group::Tabs, false));
	const auto map = visible(false);
	KT1_CHECK(!map.at("session") && map.at("pingbar") && !map.at("sc-eye"));
	KT1_CHECK(visible(true) == none && visible(false) == map);
	KT1_CHECK(controls.Toggle(Group::Map, false) && visible(false) == none);
	KT1_CHECK(controls.Toggle(Group::Map, false) && visible(false) == initial);
}

KT1_CASE("HUD-SESSION-MENU", "Bulkhead: the menu's button unfolds the row, the key opens the list with its row and takes both away again") {
	Menu menu;
	menu.List(true);
	KT1_CHECK(menu.row && menu.list);
	menu.List(false);
	KT1_CHECK(!menu.row && !menu.list);
	menu.Row(true);
	menu.List(true);
	menu.List(false);                     // the player opened the row: it stays
	KT1_CHECK(menu.row && !menu.list);
	menu.List(true);
	menu.Row(false);
	KT1_CHECK(!menu.row && !menu.list);
	menu.List(false);
	KT1_CHECK(!menu.row && !menu.list);
}

KT1_CASE("HUD-SESSION-CLOCK-MODAL", "Bulkhead: queued clock clicks do not outlive a modal even if it closed before delivery") {
	Menu menu;
	menu.List(true);
	menu.ModalOpened();
	KT1_CHECK(!menu.row && !menu.list);
	int edits = 0;
	const auto clicks = [&](bool blocked) {
		if (menu.AcceptClick(blocked)) menu.Row(!menu.row);
		if (menu.AcceptClick(blocked)) menu.List(!menu.list);
		if (menu.AcceptClick(blocked)) ++edits;
	};
	clicks(false);                        // already dismissed, but these clicks predate it
	KT1_CHECK(!menu.row && !menu.list && edits == 0);
	menu.List(true);                     // a fresh direct key does not wait for the mouse
	clicks(false);                        // stale clicks must not undo it either
	KT1_CHECK(menu.row && menu.list && edits == 0);
	menu.ModalOpened();
	menu.ClicksDrained();
	clicks(true);                         // a modal or field still has focus
	KT1_CHECK(!menu.row && !menu.list && edits == 0);
	clicks(false);                        // a fresh batch after dismissal
	KT1_CHECK(menu.row && menu.list && edits == 1);
}

KT1_CASE("HUD-SESSION-UNFOLD", "Bulkhead: the row goes right, or left where the right has no room; the hover box stays on the screen") {
	KT1_CHECK(!UnfoldsLeft(886, 148, 1920) && !UnfoldsLeft(1628, 148, 1920));
	KT1_CHECK(UnfoldsLeft(1629, 148, 1920) && UnfoldsLeft(1772, 148, 1920));
	KT1_CHECK(!UnfoldsLeft(100, 148, 300));
	KT1_CHECK_EQ(Centred(960, 300, 1920), 810.0f);
	KT1_CHECK_EQ(Centred(74, 300, 1920), 0.0f);
	KT1_CHECK_EQ(Centred(1846, 300, 1920), 1620.0f);
}

KT1_CASE("HUD-SESSION-PAUSE", "who may pause and resume") {
	PauseState s;
	KT1_CHECK(CanPause(s));
	s.allowance = 0.0f;
	KT1_CHECK(!CanPause(s));
	s.solo = true;
	KT1_CHECK(CanPause(s));
	s.gameOver = true;
	KT1_CHECK(!CanPause(s));
	PauseState r;
	r.paused = true;
	r.elapsed = 3.5f;
	KT1_CHECK(!CanPause(r) && !CanResume(r).ok);
	KT1_CHECK(CanResume(r).wait.value() == 7);
	r.elapsed = RESUME_MIN;
	KT1_CHECK(CanResume(r).ok && !CanResume(r).wait);
	r.elapsed = 10.5f;
	KT1_CHECK(CanResume(r).ok);
	r.elapsed = 0.0f;
	r.mine = true;
	KT1_CHECK(CanResume(r).ok);
	r.mine = false;
	r.observer = true;
	KT1_CHECK(!CanResume(r).ok && CanResume(r).wait.value() == 10);   // PARITY: pause.lua:77-100, an observer waits as a player does
	r.elapsed = 10.5f;
	KT1_CHECK(CanResume(r).ok);
	r.elapsed = 0.0f;
	r.solo = true;   // Only one active player remains. A spectator still waits.
	KT1_CHECK(!CanResume(r).ok);
	r.observer = false;
	KT1_CHECK(CanResume(r).ok);
	PauseState w;    // the lone watcher of an all-AI match
	w.observer = w.solo = true;
	KT1_CHECK(!CanPause(w));
	w.alone = true;
	KT1_CHECK(CanPause(w));
	w.paused = true;
	KT1_CHECK(!CanPause(w) && CanResume(w).ok);
	w.paused = false;
	w.gameOver = true;
	KT1_CHECK(!CanPause(w));
	r.replay = r.observer = true;
	KT1_CHECK(CanResume(r).ok);
	KT1_CHECK(Banner(true, false, "Ann") == "Game Paused\nBy Ann" && Banner(false, true, "Ann") == "Game Resumed");
}
KT1_CASE("HUD-CONNECTION-REJOIN", "18-109/114: a returning player can go silent or disconnect again") {
	Connection c;
	std::vector<Client> peers{{1, "Ann", 0.04f, true, false}};
	auto page = [&](float now) { return c.Render(peers, now, 10.0f); };
	KT1_CHECK_EQ(page(0).lagging, 0);
	peers[0].active = false;
	KT1_CHECK_EQ(page(1).lagging, 1);
	KT1_CHECK_EQ(page(1 + GONE_S).lagging, 0);
	peers[0].active = true;
	peers[0].ping = SILENT_S;
	KT1_CHECK_EQ(page(20).lagging, 1);
	KT1_CHECK(!page(29).canDrop.front());   // a stale 5s report cannot advance on local time
	peers[0].ping = 10.0f;
	KT1_CHECK(page(30).canDrop.front());
	peers[0].ping = 0.05f;
	KT1_CHECK_EQ(page(31).lagging, 0);
	KT1_CHECK(!page(32).canDrop.front());
	peers[0].active = false;
	KT1_CHECK_EQ(page(33).lagging, 1);
	KT1_CHECK_EQ(page(33 + GONE_S).lagging, 0);
}

KT1_CASE("HUD-CONNECTION-SYNC", "18-108: only the server notice opens the desync dialog") {
	const std::string message = "Sync error for A in frame B, Sid in frame 73 (got ef, correct is cd)";
	KT1_CHECK_EQ(DesyncWho(message), std::string("A in frame B, Sid"));
	KT1_CHECK(DesyncWho("Allies: <Bob> " + message).empty());
	KT1_CHECK(DesyncWho("Info: " + message).empty());
	KT1_CHECK(DesyncWho("Sync error for Sid in frame ").empty());
	KT1_CHECK(DesyncNotice(message, false).find("frame 73 (got ef, correct is cd)") != std::string::npos);
	KT1_CHECK(DesyncNotice(message, true).find("[x] Hide future warnings") != std::string::npos);
}

KT1_CASE("HUD-CONNECTION-ROLES", "24-017/018/089: the local player and observers have diagnostics and no drop button") {
	Connection c;
	const std::vector<Client> peers{{1, "Own", 0.1f, true, false, 0, true, false, true},
		{2, "Viewer", 0.1f, true, false, 0, true, true}, {3, "Player", 6.0f, true, false, 0, false}};
	c.Render(peers, 0, 10);
	const auto page = c.Render(peers, 12, 10);
	KT1_CHECK(page.lagging == 1 && page.canDrop.size() == 3 && !page.canDrop[2]);
	KT1_CHECK(page.rml.find("Viewer (observer)") != std::string::npos);
	KT1_CHECK(page.rml.find("cn-drop-") == std::string::npos);
}

KT1_CASE("HUD-CONNECTION-MISSING", "rr-051: a player who has not connected before the start opens the overlay and can be voted out, an observer too") {
	Connection c;
	std::vector<Client> peers{{1, "Own", 0.0f, true, false, 0, true, false, true}, {2, "Late", 0.0f, false, false},
		{3, "Viewer", 0.0f, false, false, 0, true, true}};
	peers[1].missing = peers[2].missing = true;
	KT1_CHECK_EQ(c.Render(peers, 0, 10).lagging, 0);
	peers[1].ping = peers[2].ping = SILENT_S;
	const auto open = c.Render(peers, 5, 10);
	KT1_CHECK(open.lagging == 2 && !open.canDrop[1] && !open.canDrop[2]);
	KT1_CHECK(open.rml.find("not connected, ") != std::string::npos);
	peers[1].ping = peers[2].ping = 10.0f;
	const auto late = c.Render(peers, 10, 10);
	KT1_CHECK(!late.canDrop[0] && late.canDrop[1] && late.canDrop[2]);
	KT1_CHECK(c.RequestVote(2, 10) && !c.Render(peers, 11, 10).canDrop[1]);
	peers[1].missing = false;   // the match runs
	KT1_CHECK(!c.Render(peers, 12, 10).canDrop[1]);
}

KT1_CASE("HUD-EJECT-MIDGAME", "rr-046, rr-host-leaves: figures that start empty in the middle of a match call nobody silent, and count from there") {
	EjectVotes fresh;
	KT1_CHECK(fresh.Quiet(5, 5000) == 0 && !fresh.Silent(5, 5000));
	KT1_CHECK(fresh.ReportPing(5, 600000, true, 5000) < 5000);   // far behind, but not silent for as long as we know
	KT1_CHECK(!fresh.Silent(5, 5004) && fresh.Silent(5, 5005));
	KT1_CHECK(!fresh.Vote(1, 5, {1, 2, 3}).passed && fresh.Vote(2, 5, {1, 2, 3}).passed);
}

// PARITY:faf-re net/CNetUDPConnector.cpp:162-163, CNetUDPConnection.cpp:119-124, 1094-1095; lua.nx2 lua/ui/dialogs/disconnect.lua:133, 205
KT1_CASE("HUD-HUNG-GAME-WAITS", "rr-046: a player whose game hangs on a live line is never silent, so nobody can drop it; one whose line is dead is") {
	EjectVotes e;
	for (float now = 0; now < 600; now += 0.5f) {                    // ten minutes without an answer, a packet 0.2 s old at each look
		KT1_CHECK(e.ReportLine(5, static_cast<int>(now * 1000.0f), 0.2f, now) < 5000);
		KT1_CHECK(!e.Silent(5, now) && e.Quiet(5, now) == 0);
	}
	KT1_CHECK(e.ReportLine(5, 0, 4.9f, 604.9f) < 5000 && !e.Silent(5, 604.9f));
	KT1_CHECK(e.ReportLine(5, 0, 5, 605) == 5000 && e.Silent(5, 605));
	KT1_CHECK(e.ReportLine(5, 0, 30, 630) == 30000 && e.Quiet(5, 630) == DropGrace("quick"));
	KT1_CHECK(!e.Vote(1, 5, {1, 2, 3}).passed);
	KT1_CHECK(e.ReportLine(5, 40000, 0.1f, 631) < 5000 && e.Quiet(5, 631) == 0);   // heard again: the vote lapses
	KT1_CHECK(e.Vote(2, 5, {1, 2, 3}).yes == 1);
	KT1_CHECK(!KeepsLine(0) && !KeepsLine(GAME_HANGS_MS - 1) && KeepsLine(GAME_HANGS_MS));
	KT1_CHECK(GAME_HANGS_MS < static_cast<int64_t>(SILENT_S * 1000) / 2);
}

namespace {
// a line served by a LineKeeper whose game has hung since time 0; a serve can be held open, as one that waits for a lock
struct ServedLine {
	std::atomic<int64_t> nowMs{GAME_HANGS_MS};
	std::atomic<int> served{0}, looks{0};
	std::atomic<bool> hold{false}, inside{false};
	LineKeeper keeper;   // last: its thread ends before the rest goes
	static void Nap() { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
	void Start() {
		keeper.Start(0, [this] { return std::thread([this] {
			keeper.Run([this] { return nowMs.load(); }, [this] {
				inside = true;
				while (hold) Nap();
				++served;
				inside = false;
			}, [this] { ++looks; Nap(); });
		}); });
	}
	template<class Done> static bool Within(Done done) {   // up to 10 s
		for (int i = 0; i < 10000 && !done(); ++i) Nap();
		return done();
	}
};
} // namespace

KT1_CASE("HUD-CRASH-DIALOG-DROPS", "rr-046: a game that gives its line up (a crash dialog) sends nothing more, and giving up waits for nobody") {
	ServedLine line;
	line.Start();
	KT1_CHECK(line.Within([&] { return line.served > 2; }));   // the game hangs: the thread serves the line
	line.hold = true;
	KT1_CHECK(line.Within([&] { return line.inside.load(); }));
	line.keeper.GiveUp();                                      // returns although a serve is stuck
	KT1_CHECK(line.inside);
	const int before = line.served;
	line.hold = false;
	line.keeper.Stop();
	KT1_CHECK(line.served == before + 1);                      // the stuck one ends, no other follows
}

KT1_CASE("HUD-LINE-REPLACED", "rr-046: once the thread is stopped nobody serves the old line, so another connection can take its place") {
	ServedLine line;
	line.Start();
	line.hold = true;
	KT1_CHECK(line.Within([&] { return line.inside.load(); }));
	std::atomic<bool> stopped{false};
	std::thread stop([&] { line.keeper.Stop(); stopped = true; });
	for (int i = 0; i < 20; ++i) line.Nap();
	KT1_CHECK(!stopped);                                       // it waits for the serve that runs
	line.hold = false;
	stop.join();
	const int served = line.served, looks = line.looks;
	for (int i = 0; i < 20; ++i) line.Nap();
	KT1_CHECK(!line.inside && line.served == served && line.looks == looks);
	line.nowMs = 0;                                            // started again, with a game that serves the line itself
	line.Start();
	KT1_CHECK(line.Within([&] { return line.looks > looks + 5; }));
	KT1_CHECK(line.served == served);
	line.keeper.Stop();
}

KT1_CASE("HUD-CONNECTION-OPENS", "rr-163: the window opens at 5 s of silence, for the others, for observers and for the player who hears nothing") {
	Connection c;
	std::vector<Client> peers{{1, "Own", 0.0f, true, false, 0, true, false, true}, {2, "Bob", 4.9f, true, false}};
	KT1_CHECK_EQ(c.Render(peers, 0, 10).lagging, 0);
	peers[1].ping = 5.0f;
	KT1_CHECK_EQ(c.Render(peers, 1, 10).lagging, 1);
	for (auto& p: peers) p.votable = false;   // an observer's view
	const auto watched = c.Render(peers, 2, 10);
	KT1_CHECK(watched.lagging == 1 && !watched.canDrop[1]);
	peers[1].ping = 0.1f;
	HostQuiet host;
	KT1_CHECK(host.Seconds(false, 50) == 0.0f && host.Seconds(true, 60) == SILENT_S);
	const auto cut = c.Render(peers, 63, 10, false, false, host.Seconds(true, 63));
	KT1_CHECK(cut.lagging == 1 && cut.rml.find("No answer from the host, 8 s") != std::string::npos);
	KT1_CHECK_EQ(c.Render(peers, 64, 10, false, false, host.Seconds(false, 64)).lagging, 0);
}

KT1_CASE("HUD-CONNECTION-VOTE", "24-089: suppress repeated votes until recovery and allow retry without a server count") {
	Connection c;
	std::vector<Client> peers{{1, "Own", 0.1f, true, false, 0, true, false, true}, {2, "Lee A", 10.0f, true, false}};
	const auto page = [&](float now) { return c.Render(peers, now, 10); };
	KT1_CHECK(c.Render(peers, 0, 10, false, true).canDrop[1]);   // in a pause too: lua.nx2 lua/ui/dialogs/disconnect.lua:133 counts on
	KT1_CHECK(page(1).canDrop[1]);
	KT1_CHECK(c.RequestVote(2, 1) && !c.RequestVote(2, 1));
	const auto pending = page(2);
	KT1_CHECK(!pending.canDrop[1] && pending.rml.find(">Pending<") != std::string::npos);
	KT1_CHECK(!c.ConfirmVote("<Bob> Own voted to drop Lee A (1 of 3)", peers));
	KT1_CHECK(!c.ConfirmVote("Own voted to drop Lee (1 of 3)", peers));
	KT1_CHECK(!c.ConfirmVote("Own voted to drop Lee A (oops)", peers));
	KT1_CHECK(c.ConfirmVote("Own voted to drop Lee A (1 of 3)", peers));
	const auto counted = page(20);
	KT1_CHECK(!counted.canDrop[1] && counted.rml.find(">Voted<") != std::string::npos);
	peers[1].ping = 0.03f;
	KT1_CHECK(page(21).rml.find(">Voted<") == std::string::npos);
	peers[1].ping = 10.0f;
	KT1_CHECK(page(31).canDrop[1] && c.RequestVote(2, 31));
	const auto retry = page(31 + VOTE_RETRY_S);
	KT1_CHECK(retry.canDrop[1] && retry.rml.find(">Retry<") != std::string::npos);
	KT1_CHECK(c.ConfirmVote("Own voted to drop Lee A (1 of 3)", peers));  // late acknowledgement
	KT1_CHECK(!page(40).canDrop[1]);
	peers[1].active = false;
	KT1_CHECK(page(41).rml.find(">Voted<") == std::string::npos);
}

KT1_CASE("HUD-CONNECTION-ASKED", "24-017: everyone's window names who asked to drop a silent player, an observer's too, until it answers") {
	Connection c;
	std::vector<Client> peers{{1, "Own", 0.1f, true, false, 0, true, false, true}, {2, "Lee A", 12.0f, true, false},
		{3, "Cid <b>", 0.1f, true, false}, {4, "Lee", 12.0f, true, false}};
	const auto shows = [&](float now, const char* text) { return c.Render(peers, now, 10).rml.find(text) != std::string::npos; };
	KT1_CHECK(!shows(0, "Voted to drop: "));
	KT1_CHECK(c.ConfirmVote("Cid <b> voted to drop Lee A (1 of 3)", peers));
	KT1_CHECK(shows(1, "Voted to drop: Cid &lt;b&gt; (1 of 3)") && c.Render(peers, 1, 10).canDrop[1]);   // our own vote is still open
	KT1_CHECK(!c.ConfirmVote("Cid <b> voted to drop Lee A (1 of 3)", peers));   // the same line again changes nothing
	KT1_CHECK(c.ConfirmVote("Own voted to drop Lee A (2 of 3)", peers) && shows(2, "Voted to drop: Own, Cid &lt;b&gt; (2 of 3)"));
	KT1_CHECK(!c.ConfirmVote("Cid <b>: Own voted to drop Lee (2 of 3)", peers));   // somebody says it
	KT1_CHECK(!c.ConfirmVote("Lee A voted to drop Own (1 of 3)", peers));
	peers[1].ping = 0.1f;
	KT1_CHECK(!shows(3, "Voted to drop: "));
	peers[1].ping = 12.0f;
	KT1_CHECK(!shows(4, "Voted to drop: "));
	for (auto& p: peers) p.votable = false;   // an observer's view
	KT1_CHECK(c.ConfirmVote("Own voted to drop Lee A (1 of 3)", peers) && shows(5, "Voted to drop: Own (1 of 3)"));
	KT1_CHECK(!c.Render(peers, 6, 10).canDrop[1]);
	peers[1].active = false;
	KT1_CHECK(!shows(7, "Voted to drop: "));
}

KT1_CASE("HUD-EJECT-RECOUNT", "24-009: votes given count again when a player who has not voted leaves or falls silent") {
	// CGameServer's rules: who may vote about the target (KT1Voters), counted twice a second (KT1WatchSilence)
	struct Server {
		EjectVotes e;
		std::set<int> here{1, 2, 3, 4};
		std::vector<int> Voters(int target, float now) const {
			std::vector<int> out;
			for (const int id: here) if (id != target && !e.Silent(id, now)) out.push_back(id);
			return out;
		}
		bool Drops(int target, float now) { return e.Quiet(target, now) >= 10 && e.Count(target, Voters(target, now)).passed; }
	};
	const auto quiet = [](Server& s, int id, float now) { s.e.ReportLine(id, 0, now, now); };   // its line died at 0
	Server silent;
	quiet(silent, 4, 12);
	KT1_CHECK(!silent.Drops(4, 12));                                       // nobody has asked
	const auto first = silent.e.Vote(1, 4, silent.Voters(4, 12));
	KT1_CHECK(first.counted && !first.passed && first.yes == 1 && first.of == 3 && !silent.Drops(4, 12));
	silent.e.ReportLine(3, 0, 5, 20);
	KT1_CHECK(!silent.Drops(4, 20));                                       // one of two
	silent.e.ReportLine(2, 0, 5, 25);
	KT1_CHECK(silent.Drops(4, 25));                                        // the one who asked is the only one who still answers
	KT1_CHECK(!silent.Drops(4, 25.5f));                                    // once

	Server left;
	quiet(left, 4, 12);
	left.e.Vote(1, 4, left.Voters(4, 12));
	for (const int id: {2, 3}) {
		KT1_CHECK(!left.Drops(4, 13));
		left.e.Left(id);
		left.here.erase(id);
	}
	KT1_CHECK(left.Drops(4, 14));

	Server gone;   // the vote of a player who has fallen silent does not count, and does again once it answers
	quiet(gone, 4, 12);
	gone.e.Vote(1, 4, gone.Voters(4, 12));
	gone.e.ReportLine(1, 0, 5, 20);
	KT1_CHECK(!gone.Drops(4, 20) && gone.e.Vote(2, 4, gone.Voters(4, 20)).yes == 1);
	gone.e.ReportLine(1, 0, 0.1f, 21);
	KT1_CHECK(gone.Drops(4, 21));
}

KT1_CASE("HUD-EJECT-WATCHERS", "24-009: with only observers left to answer, the silent player goes when the delay is over; one who plays decides by vote") {
	KT1_CHECK(!WatchersDrop(29.9f, 30, 0, 1) && WatchersDrop(30, 30, 0, 1));
	KT1_CHECK(!WatchersDrop(300, 30, 1, 1) && !WatchersDrop(300, 30, 0, 0));
}

KT1_CASE("HUD-CONNECTION-PACE", "24-001: sustained slowdown names the most loaded active player and clears on recovery") {
	Connection c;
	const std::vector<Client> peers{{1, "Ann", 0.05f, true, false, 0.75f}, {2, "Bo", 0.05f, true, false, 0.8f},
		{3, "Viewer", 0.05f, true, false, 1.0f, true, true}};
	KT1_CHECK_EQ(c.Render(peers, 0, 10, true).lagging, 0);
	const auto page = c.Render(peers, SLOW_S, 10, true);
	KT1_CHECK_EQ(page.lagging, 1);
	KT1_CHECK(page.rml.find("cn-lag\">Bo</span>") != std::string::npos);
	KT1_CHECK(page.rml.find("slow computer") != std::string::npos);
	KT1_CHECK_EQ(c.Render(peers, SLOW_S + 1, 10).lagging, 0);
	KT1_CHECK_EQ(c.Render(peers, SLOW_S + 2, 10, true).lagging, 0);
	c.Render({}, SLOW_S + 3, 10, true);
	KT1_CHECK_EQ(c.Render(peers, 2 * SLOW_S + 4, 10, true).lagging, 0);
	KT1_CHECK_EQ(c.Render(peers, 3 * SLOW_S + 4, 10, true).lagging, 1);
	KT1_CHECK_EQ(c.Render(peers, 0, 10, true).lagging, 0);
	KT1_CHECK_EQ(c.Render(peers, SLOW_S, 10, true).lagging, 1);
}

KT1_CASE("HUD-CONNECTION-PAGE", "silent clients open the overlay, count their silence and become droppable after the grace") {
	Connection c;
	std::vector<Client> clients{{1, "Ann", 0.05f, true, false}, {2, "Bob", 6.0f, true, true}, {3, "Cid", 0.0f, false, false}};
	auto page = c.Render(clients, 100.0f, 10.0f);
	KT1_CHECK_EQ(page.lagging, 1);
	KT1_CHECK(page.rml.find("50 ms") != std::string::npos && page.rml.find("silent 6 s") != std::string::npos);
	KT1_CHECK(page.rml.find("Bob (defeated)") != std::string::npos && page.rml.find("not connected") != std::string::npos);
	KT1_CHECK(!page.canDrop[1]);
	clients[1].ping = 10.5f;
	page = c.Render(clients, 107.5f, 10.0f);
	KT1_CHECK(page.canDrop[1] && !page.canDrop[0] && !page.canDrop[2] && page.rml.find("silent 10 s") != std::string::npos);
	KT1_CHECK_EQ(DropGrace("strict"), 10.0f);
	KT1_CHECK_EQ(DropGrace(""), 60.0f);
	std::map<std::string, std::string> options{{"opt_drop_grace", "quick"}};
	const auto read = [&](const std::string& key) { return options[key]; };
	KT1_CHECK_EQ(VoteDelay(read), 30.0f);
	options["opt_disconnect_delay"] = "90";
	KT1_CHECK_EQ(VoteDelay(read), 90.0f);
	options["disconnect_delay"] = "10";
	KT1_CHECK_EQ(VoteDelay(read), 10.0f);
}

KT1_CASE("NET-PACE-LAG-MARK", "SIM-10HZ D11: 0.25 s behind at 30 steps a second, four steps at 10") {
	KT1_CHECK_EQ(PaceLagLow(30), 0.25f);
	KT1_CHECK_EQ(PaceLagLow(10), 0.4f);
	// the hitch of the trial, 0.32 s: slows no match at 10
	const std::vector<PaceClient> hitch{{0.32f, 0.9f, 0.5f}, {0.0f, 1.0f, 0.3f}};
	KT1_CHECK_EQ(PaceTarget(hitch, 1.0f, 1.0f, PaceLagLow(10), 0.95f, 2.0f), 1.0f);
	KT1_CHECK(PaceTarget(hitch, 1.0f, 1.0f, PaceLagLow(30), 0.95f, 2.0f) < 1.0f);
}

KT1_CASE("NET-PACE-KEEP-UP", "rr-044/045: a match slows only for a client that falls behind, to the rate it achieves") {
	const auto at = [](std::vector<PaceClient> c, float current) { return PaceTarget(c, 1.0f, current, 0.25f, 0.95f, 2.0f); };
	KT1_CHECK_EQ(at({{0.0f, 1.0f, 0.99f}}, 1.0f), 1.0f);                            // 99 % load and keeping up: no slowdown
	KT1_CHECK_EQ(at({{0.2f, 1.0f, 0.8f}, {0.0f, 1.0f, 0.3f}}, 1.0f), 1.0f);         // within the lag allowance
	KT1_CHECK(std::abs(at({{0.25f, 0.5f, 1.0f}, {0.0f, 1.0f, 0.3f}}, 1.0f) - 1.0f) < 1e-6f);
	KT1_CHECK(std::abs(at({{0.65f, 0.6f, 1.0f}}, 1.0f) - 0.37f) < 1e-6f);           // 0.6 * 0.95 less 0.4 s over 2 s
	KT1_CHECK_EQ(at({{0.0f, 0.5f, 1.0f}}, 0.5f), 0.5f);                             // full: hold
	KT1_CHECK(std::abs(at({{0.0f, 0.5f, 0.8f}}, 0.5f) - 0.625f) < 1e-6f);           // rises only as far as its load allows
	KT1_CHECK_EQ(at({{0.0f, -1.0f, 0.0f}}, 0.5f), 1.0f);                            // nothing reported
	KT1_CHECK_EQ(at({{9.0f, 0.0f, 1.0f}}, 1.0f), 0.1f);
	// a stalled client is not a slow one: the speed stays as it was
	KT1_CHECK_EQ(at({{1.0f, 0.0f, 1.0f, true}, {0.0f, 0.8f, 0.5f}}, 0.8f), 0.8f);
	// at 10x, 2 game seconds behind is 0.2 s of wall time: within the allowance
	KT1_CHECK_EQ(PaceTarget({{2.0f, 9.0f, 0.9f}}, 10.0f, 10.0f, 0.25f, 0.95f, 2.0f), 10.0f);
}
