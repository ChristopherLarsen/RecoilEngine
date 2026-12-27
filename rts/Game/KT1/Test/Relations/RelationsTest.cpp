/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Relations core cases (LUA-FREE S27): mch_alliance.lua's, mch_pings.lua's and mch_defeat.lua's sums, by hand from the Lua.

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Relations/Relations.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Relations;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;
}

KT1_CASE("RELATIONS-SHARE-PAIR", "overflow and manual gifts require reciprocal allied status and both armies in play") {
	KT1_CHECK(MayShare(true, true, false, false, false));
	KT1_CHECK(!MayShare(false, true, false, false, false));
	KT1_CHECK(!MayShare(true, false, false, false, false));
	KT1_CHECK(!MayShare(true, true, true, false, false));
	KT1_CHECK(!MayShare(true, true, false, true, false));
	KT1_CHECK(!MayShare(true, true, false, false, true));
}

KT1_CASE("RELATIONS-PACKET-GIFT", "RR-2: an engine share packet gives to an ally only, and units only as the match options allow") {
	const auto pass = [](bool observer, bool allied, bool alliedBack, const char* mode) {
		const auto g = PacketGiftAllowed(observer, MayShare(allied, alliedBack, false, false, false), mode);
		return std::pair(g.resources, g.units);
	};
	KT1_CHECK(pass(false, true, true, "all") == std::pair(true, true));             // an ally
	KT1_CHECK(pass(false, true, true, "no_builders") == std::pair(true, true));     // each unit is asked by GiftAllowed
	KT1_CHECK(pass(false, false, false, "all") == std::pair(false, false));         // an enemy
	KT1_CHECK(pass(false, true, false, "all") == std::pair(false, false));          // one that is no ally of ours in turn
	KT1_CHECK(pass(false, true, true, "none") == std::pair(true, false));           // unit sharing off: resources still go
	KT1_CHECK(pass(true, true, true, "all") == std::pair(false, false));            // an observer has nothing to give
}

KT1_CASE("RELATIONS-UNIT-NAME", "02-089 preserve full UTF-8 characters and unit punctuation within the name limit") {
	const std::string name = "A:\xC3\xA9\nB";
	KT1_CHECK(CleanName(name, 3, false) == "A:\xC3\xA9");
	KT1_CHECK(CleanName(name, 5, false) == "A:\xC3\xA9 B");
	KT1_CHECK(CleanName(name, 3, true) == "A \xC3\xA9");
	KT1_CHECK(CleanName("", 40, false).empty());
}

KT1_CASE("RELATIONS-CARGO-GIFT", "a passenger has to satisfy the same gift policy as its transport") {
	KT1_CHECK(GiftAllowed("all", true, false, false, 1, 1));
	KT1_CHECK(!GiftAllowed("all", true, false, false, 1, 1, true));
	KT1_CHECK(GiftAllowed("no_builders", false, false, false, 1, 1));
	KT1_CHECK(!GiftAllowed("no_builders", true, false, false, 1, 1));
	KT1_CHECK(!GiftAllowed("none", false, false, false, 1, 1));
	KT1_CHECK(!GiftAllowed("all", false, true, false, 1, 1));
	KT1_CHECK(!GiftAllowed("all", false, false, true, 1, 1));
	KT1_CHECK(!GiftAllowed("all", false, false, false, 2, 1));
}

// PARITY:FAF lua/SimUtils.lua:17 and 259-260
KT1_CASE("RELATIONS-NO-GIFT", "a def flagged mch_no_gift (the original's insignificant units) is never given, in any mode") {
	KT1_CHECK(GiftAllowed("all", false, false, false, 1, 1, false, false));
	KT1_CHECK(!GiftAllowed("all", false, false, false, 1, 1, false, true));
	KT1_CHECK(!GiftAllowed("no_builders", false, false, false, 1, 1, false, true));
	KT1_CHECK(!GiftAllowed("all", true, false, false, 1, 1, false, true));
}

KT1_CASE("RELATIONS-QUEUED-GIFT", "a queued gift still needs the same owner, order and recipient when it executes") {
	const Arrived reached{10, 2};
	KT1_CHECK(CurrentGift(reached, CMD_GIVE, 2, 1, 1));
	KT1_CHECK(!CurrentGift(reached, 0, 2, 1, 1));
	KT1_CHECK(!CurrentGift(reached, CMD_GIVE, 3, 1, 1));
	KT1_CHECK(!CurrentGift(reached, CMD_GIVE, 2, 1, 3));
}

KT1_CASE("RELATIONS-GIFT", "09-039: the chosen share is debited even if the ally lacks room") {
	const auto enough = Gift(100, 0.5f, 0, 1000);
	const auto partial = Gift(100, 0.5f, 980, 1000);
	const auto full = Gift(100, 0.25f, 1000, 1000);
	KT1_CHECK(enough.spent == 50 && enough.received == 50);
	KT1_CHECK(partial.spent == 50 && partial.received == 20);
	KT1_CHECK(full.spent == 25 && full.received == 0);
	KT1_CHECK(Gift(0, 0.5f, 0, 10).spent == 0);
	KT1_CHECK(Gift(10, 1, 20, 10).received == 0);
	KT1_CHECK(Gift(10, -0.5f, 0, 100).spent == 0 && Gift(10, 2, 0, 100).spent == 0);
}

KT1_CASE("RELATIONS-BOOKS", "R4: record exact overflow on the first settlement and after a gift resets the previous balance") {
	Books b;
	Book(b, 0, 100, 5, 3);
	KT1_CHECK(b.wasted[0] == 5.0f && b.delivered[0] == 3.0f);
	b.stored[0].reset();
	Book(b, 0, 100, 1, 2);
	Book(b, 0, 50, 0, 0);
	Book(b, 1, 20, 4, 0);
	KT1_CHECK(b.wasted[0] == 6.0f && b.delivered[0] == 5.0f && b.stored[0] == 50.0f);
	KT1_CHECK(b.wasted[1] == 4.0f && b.delivered[1] == 0.0f);
}

KT1_CASE("RELATIONS-PING-KINDS", "a player sends alert, move, attack and need; the rules' own kinds and anything unknown are refused") {
	for (const char* kind: {"alert", "move", "attack", "need"}) KT1_CHECK_MSG(PingKind(kind), kind);
	for (const char* kind: {"launch", "marker", "dance", "Need", ""}) KT1_CHECK_MSG(!PingKind(kind), kind);
	State s;
	s.values.pingRate = 30;
	// need counts as any other: one a second
	KT1_CHECK(PingKind("alert") && s.Ping(1, 10) && PingKind("need") && !s.Ping(1, 11));
}

KT1_CASE("RELATIONS-PINGS", "one ping a second; launches close in time and place are one; markers up to the cap, names cleaned") {
	State s;
	s.values.pingRate = 30;
	s.values.launchMerge = 240;
	s.values.mergeElmos = 80;
	s.values.markerCap = 2;
	s.values.nameMax = 5;
	KT1_CHECK(s.Ping(1, 10) && !s.Ping(1, 39) && s.Ping(1, 40) && s.Ping(2, 40));
	KT1_CHECK(s.LaunchPing(1, 0, 0, 0) && !s.LaunchPing(1, 80, 0, 239) && s.LaunchPing(1, 81, 0, 239) && s.LaunchPing(1, 0, 0, 240));
	KT1_CHECK(s.AddMarker(1, 0, 0, "early", 69) == -1 && s.Mark(1, 1) == nullptr);
	KT1_CHECK(s.AddMarker(1, 0, 0, "a:b\ncdef", 70) == 1 && s.Mark(1, 1)->name == "a b c");
	KT1_CHECK(!s.Ping(1, 99) && s.AddMarker(1, 0, 0, "second", 100) == 2);
	KT1_CHECK(s.AddMarker(1, 0, 0, "full", 130) == 0);
	s.markers[1].erase(1);
	KT1_CHECK(s.AddMarker(1, 0, 0, "reused", 130) == 1 && s.Mark(1, 2) != nullptr);
	KT1_CHECK(s.AddMarker(2, 0, 0, "ally", 70) == 1);
	KT1_CHECK(s.Clean("abcd\xc3\xa9" "f") == "abcd\xc3\xa9");
	KT1_CHECK((s.ClearMarkers(1) == std::vector<int32_t>{1, 2}) && s.Mark(1, 1) == nullptr && s.Mark(2, 1) != nullptr);
	KT1_CHECK(s.ClearMarkers(1).empty() && s.AddMarker(1, 0, 0, "again", 200) == 1);
	using R = std::vector<std::pair<int32_t, int32_t>>;
	KT1_CHECK((s.Renewals(1, 2) == R{{1, 1}, {2, 1}}) && (s.Renewals(2, 2) == R{{2, 1}}) && s.Renewals(3, 4).empty());
}

KT1_CASE("RELATIONS-CONTROL", "R3: who may order an ally's units") {
	State s;
	KT1_CHECK(s.MayOrder(0, 1) != nullptr);
	s.control = "common";
	KT1_CHECK(s.MayOrder(0, 1) == nullptr);
	s.control = "focus";
	KT1_CHECK(s.MayOrder(0, 1) != nullptr);
	s.focus[0] = 1;
	KT1_CHECK(s.MayOrder(0, 1) == nullptr && s.MayOrder(1, 0) != nullptr);
	s.control = "union_on_disconnect";
	s.disconnected.insert(1);
	KT1_CHECK(s.MayOrder(0, 1) == nullptr && s.MayOrder(0, 2) != nullptr);
}

KT1_CASE("RELATIONS-UNION", "PARITY:EC14d under union every ally commands every ally's army from the start, a computer's too; a left army lives on while an ally is there") {
	State s;
	s.control = "union";
	KT1_CHECK(s.MayOrder(0, 1) == nullptr && s.MayOrder(1, 0) == nullptr);
	KT1_CHECK(s.Commands(0, 1) && s.Commands(1, 0) && s.Commands(0, 2));   // of allies: the caller asks for the alliance
	KT1_CHECK(!s.HandedOver(1));                                           // no hand-over: nobody has left
	KT1_CHECK(State::OutlivesItsPlayers("union") && State::OutlivesItsPlayers("union_on_disconnect"));
	for (const char* c : {"separate", "focus", "common"}) KT1_CHECK(!State::OutlivesItsPlayers(c));
	KT1_CHECK(State::TakesOver(1, 0, true, true, false) && !State::TakesOver(1, 0, false, true, false));
	KT1_CHECK(State::Beaten(true, true, true) && !State::Beaten(true, false, true));   // a lobby spectator sits on army 0 and commands nothing
	KT1_CHECK(!State::Beaten(false, true, true) && !State::Beaten(true, true, false));
	// beaten: command stays while a human ally is in the match, and goes with the last one
	KT1_CHECK(State::KeepsCommand(false, false) && State::KeepsCommand(true, true) && !State::KeepsCommand(true, false));
}

KT1_CASE("RELATIONS-UNION-SELECT", "PARITY:EC14d in every mode a click or a box takes only the units of the army in view (faf-re CWldSession.cpp:10678)") {
	// inView, fullSelect, cheat, commands
	KT1_CHECK(!State::Selectable(false, false, false, true));   // an ally I command, not in view
	KT1_CHECK(State::Selectable(true, false, false, true) && State::Selectable(true, false, false, false));   // in view
	KT1_CHECK(State::Selectable(false, false, true, true) && State::Selectable(false, true, false, false));   // cheats, an observer
	KT1_CHECK(!State::Selectable(false, false, true, false) && !State::Selectable(false, false, false, false));
}

KT1_CASE("RELATIONS-UNION-FOCUS", "PARITY:EC14d a player turns their view to any army they command and back to their own (lua/ui/game/score.lua:398-400)") {
	// running, cheat, own, commands
	KT1_CHECK(State::MayFocus(true, false, false, true));    // an ally, also for a beaten player who still commands it
	KT1_CHECK(State::MayFocus(true, false, true, false));    // back to my own, beaten or not
	KT1_CHECK(!State::MayFocus(true, false, false, false));  // an enemy, or an ally I do not command
	KT1_CHECK(!State::MayFocus(false, false, false, true));  // before the start, a replay
	KT1_CHECK(!State::MayFocus(true, true, false, true));    // cheats join the army instead (UI-371)
}

KT1_CASE("RELATIONS-HANDOVER", "recheck 01-019: a disconnected army is handed over only under union_on_disconnect, and only while disconnected") {
	State s;
	s.disconnected.insert(1);
	KT1_CHECK(!s.HandedOver(1));
	s.control = "union_on_disconnect";
	KT1_CHECK(s.HandedOver(1) && !s.HandedOver(2));
	s.disconnected.erase(1);
	KT1_CHECK(!s.HandedOver(1));
}

KT1_CASE("RELATIONS-FOCUS-CONTROL", "DS-000150, MCH-004 R3: focus grants real control of the focused army only, until released or defeated") {
	State s;
	s.focus[0] = 1;
	KT1_CHECK(!s.Commands(0, 1));                            // separate
	s.control = "focus";
	KT1_CHECK(s.Commands(0, 1) && !s.Commands(1, 0) && !s.Commands(0, 2));
	s.focus[0] = 2;
	KT1_CHECK(s.Commands(0, 2) && !s.Commands(0, 1));
	s.focus[3] = 0;
	s.focus[4] = 5;
	s.DropFocus(0);
	KT1_CHECK(!s.Commands(0, 2) && !s.Commands(3, 0) && s.Commands(4, 5));
	s.control = "union_on_disconnect";
	KT1_CHECK(!s.Commands(4, 5));
	s.disconnected.insert(5);
	KT1_CHECK(s.Commands(4, 5) && s.Commands(3, 5));
}

KT1_CASE("RELATIONS-TAKEOVER", "recheck 01-019: a connected ally takes over an abandoned army, a defeated one too; never itself, an enemy or an abandoned ally") {
	KT1_CHECK(State::TakesOver(1, 0, true, true, false));    // defeat is no input: a defeated, connected ally qualifies
	KT1_CHECK(!State::TakesOver(1, 0, false, true, false));  // gone
	KT1_CHECK(!State::TakesOver(1, 1, true, true, false));   // itself
	KT1_CHECK(!State::TakesOver(1, 2, true, false, false));  // not allied both ways
	KT1_CHECK(!State::TakesOver(1, 3, true, true, true));    // abandoned itself
}

KT1_CASE("RELATIONS-RECIPIENT", "killer credit never falls back to another enemy or an ally, and defectors skip neutrals") {
	KT1_CHECK(EligibleRecipient("killer", false, false, true));
	KT1_CHECK(!EligibleRecipient("killer", false, false, false) && !EligibleRecipient("killer", true, false, true));
	KT1_CHECK(!EligibleRecipient("defect", false, true, false) && EligibleRecipient("defect", false, false, false));
	KT1_CHECK(EligibleRecipient("partial", true, false, false) && !EligibleRecipient("share", false, false, false));
	const Recipient weak{0, std::nullopt, 5}, strong{1, std::nullopt, 10}, rated{2, 1200, 1}, best{3, 1400, 0};
	KT1_CHECK(strong.BetterThan(weak) && rated.BetterThan(strong) && best.BetterThan(rated));
	KT1_CHECK((strong.BetterThan(Recipient{4, std::nullopt, 10})));
	const std::vector<Recipient> ranked{best, rated, strong, weak};
	KT1_CHECK(RecipientWithRoom(ranked, [](int32_t t) { return t < 3; }) == rated.team);
	KT1_CHECK(RecipientWithRoom(ranked, [](int32_t) { return false; }) == -1);
}

KT1_CASE("RELATIONS-SHARED-LOANS", "full and partial shares keep only eligible loans") {
	KT1_CHECK(KeepLoan("share", false) && KeepLoan("share", true));
	KT1_CHECK(!KeepLoan("partial", false) && KeepLoan("partial", true));
	KT1_CHECK(!KeepLoan("until_death", true) && !KeepLoan("keep", false));
}

KT1_CASE("RELATIONS-PARTIAL-KIND", "partial share hands over structures and engineers; a mobile factory or repair ship is destroyed, a commander is never handed over") {
	KT1_CHECK(PartialHandover(true, false, false) && PartialHandover(false, true, false));
	KT1_CHECK(!PartialHandover(false, false, false));                                   // a carrier, whatever it builds
	KT1_CHECK(!PartialHandover(false, true, true) && !PartialHandover(false, false, true));
	KT1_CHECK(KeepLoan("partial", PartialKind(false, true, true)));                     // a lent commander is an engineer and stays
	KT1_CHECK(!KeepLoan("partial", PartialKind(false, false, false)));
}

KT1_CASE("RELATIONS-WALLS", "MR6b: a beaten army's walls go over only under partial share; full share, killer, defect and civilian leave them standing") {
	for (const char* how : {"share", "killer", "defect", "civilian"}) {
		KT1_CHECK(FateOf(how, true, true, false, false) == HandoverFate::Stay);
		KT1_CHECK(FateOf(how, false, true, false, false) == HandoverFate::Give);
		KT1_CHECK(FateOf(how, false, false, false, false) == HandoverFate::Give);
		KT1_CHECK(FateOf(how, false, false, true, true) == HandoverFate::Kill);
	}
	KT1_CHECK(FateOf("partial", true, true, false, false) == HandoverFate::Give);
	KT1_CHECK(FateOf("partial", false, false, false, false) == HandoverFate::Kill);
	KT1_CHECK(FateOf("until_death", true, true, false, false) == HandoverFate::Kill);
	KT1_CHECK(FateOf("neutral", true, true, false, false) == HandoverFate::Give);
}

KT1_CASE("RELATIONS-ABANDON", "recheck 01-019: disconnect_command decides an abandoned army's commanders; they explode before the rest is handed over") {
	KT1_CHECK(AbandonedCommand("destroy") == CommandFate::Explode);
	KT1_CHECK(AbandonedCommand("share") == CommandFate::Share);
	KT1_CHECK(AbandonedCommand("keep") == CommandFate::Keep);
	KT1_CHECK(AbandonedCommand("") == CommandFate::Keep);
	KT1_CHECK(AbandonedCommand("recall") == CommandFate::Recall);
	KT1_CHECK(AbandonedCommand("delayed") == CommandFate::Delayed);
	KT1_CHECK(ABANDON_EXPLODE_S < ABANDON_SHARE_S);
}

KT1_CASE("RELATIONS-RECALL", "delayed recall lasts to minute five or two minutes after departure, whichever is later") {
	for (const int32_t fps : {10, 30}) {
		const int32_t early = RecallAt(60 * fps, fps), late = RecallAt(270 * fps, fps);
		KT1_CHECK(early == 300 * fps && late == 390 * fps);
		const SharedArmy delayed{60 * fps, early, "partial", {8, 9}};
		KT1_CHECK(!delayed.Due(early - 1) && delayed.Due(early));
		KT1_CHECK(delayed.EarlyLoss(early - 1, fps) && !delayed.EarlyLoss(early, fps));
		const SharedArmy permanent{60 * fps, -1, "partial", {8}};
		KT1_CHECK(!permanent.Due(600 * fps));
		KT1_CHECK(permanent.EarlyLoss(180 * fps - 1, fps) && !permanent.EarlyLoss(180 * fps, fps));
		KT1_CHECK(SafeToRecall(early, -200, fps));
		KT1_CHECK(SafeToRecall(early, early - 120 * fps, fps));
		KT1_CHECK(!SafeToRecall(early, early - 120 * fps + 1, fps));
		KT1_CHECK(!SafeToRecall(early, early, fps));
	}
}

KT1_CASE("RELATIONS-NEUTRAL", "15-003: a neutral pair holds both ways and clears both ways; an army is never neutral to itself") {
	State s;
	KT1_CHECK(!s.Neutral(0, 1));
	s.SetNeutral(0, 1, true);
	KT1_CHECK(s.Neutral(0, 1) && s.Neutral(1, 0) && !s.Neutral(0, 2));
	s.SetNeutral(2, 2, true);
	KT1_CHECK(!s.Neutral(2, 2));
	s.SetNeutral(1, 0, false);
	KT1_CHECK(!s.Neutral(0, 1) && !s.Neutral(1, 0) && s.neutral.empty());
}

KT1_CASE("RELATIONS-CIVILIAN", "15-012, 15-025: the start script's civilian key; the civilian alliance option") {
	KT1_CHECK(CivilianKey("1") && CivilianKey("true") && CivilianKey("yes"));
	KT1_CHECK(!CivilianKey("") && !CivilianKey("0") && !CivilianKey("false"));
	KT1_CHECK(CivilianNeutral("neutral") && !CivilianNeutral("hostile") && !CivilianNeutral(""));
}

KT1_CASE("RELATIONS-DS205-LOAD-MARKERS", "DS-000205: every army's markers are there to be shown again after a load") {
	State s;
	KT1_CHECK(s.AllMarkers().empty());
	s.markers[2][1] = {5, 6, "b"};
	s.markers[1][3] = {3, 4, "c"};
	s.markers[1][2] = {1, 2, "a"};
	Writer w;
	WalkOut out(w);
	out(s);
	Reader rd(w.Bytes());
	State t;
	WalkIn in(rd);
	in(t);
	using R = std::vector<std::pair<int32_t, int32_t>>;
	KT1_CHECK(in.Ok() && (t.AllMarkers() == R{{1, 2}, {1, 3}, {2, 1}}));
	KT1_CHECK(t.Mark(2, 1) != nullptr && t.Mark(2, 1)->name == "b" && t.Mark(2, 1)->x == 5.0f);
}

KT1_CASE("RELATIONS-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	State s;
	s.offers[1] = {2};
	s.books[0].stored[1] = 4.0f;
	s.markers[1][2] = {1, 2, "x"};
	s.pending.push_back({4, 1, true, true, "share"});
	s.explode.push_back({3, 2, false, false, std::string()});
	s.shared[5] = {120, 9000, "partial", {8, 9}};
	s.departures.push_back({3, 110, true});
	s.attempted[1] = {2, 3};
	s.overflow[1] = true;
	s.SetNeutral(1, 3, true);
	Writer w;
	WalkOut a(w);
	a(s);
	Reader rd(w.Bytes());
	State t;
	WalkIn in(rd);
	in(t);
	KT1_CHECK(in.Ok() && rd.AtEnd());
	KT1_CHECK(t.shared.at(5).until == 9000 && t.shared.at(5).commanders.size() == 2);
	KT1_CHECK(t.departures.at(0).recall && t.attempted.at(1).contains(2));
	Writer old;
	WalkOut save(old);
	s.WalkV4(save);
	Reader legacy(old.Bytes());
	State restored;
	WalkIn load(legacy);
	restored.WalkV4(load);
	KT1_CHECK(load.Ok() && legacy.AtEnd() && restored.shared.empty() && restored.pending.size() == 1);
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State u;
	WalkIn broken(cut);
	broken(u);
	KT1_CHECK(!broken.Ok());
}

#include "Game/KT1/Core/MatchEnd/ComputerArmy.h"
KT1_CASE("REL-DS59-TAKEOVER-IS-AI", "an army the computer took over counts as AI for offers, share rank and the HUD") {
	using KT1::Core::MatchEnd::ComputerArmy;
	using KT1::Core::MatchEnd::RankRating;
	KT1_CHECK(ComputerArmy(false, false));        // taken over: no AI entry, human override false
	KT1_CHECK(ComputerArmy(std::nullopt, true));  // lobby AI
	KT1_CHECK(!ComputerArmy(std::nullopt, false));
	KT1_CHECK(!ComputerArmy(true, false));
	// a taken-over army keeps no human rating, so a rated human ally outranks it
	KT1::Core::Relations::Recipient taken{1, RankRating(2000.0f, ComputerArmy(false, false)), 50.0f};
	KT1::Core::Relations::Recipient human{2, RankRating(1500.0f, ComputerArmy(std::nullopt, false)), 10.0f};
	KT1_CHECK(!taken.rating.has_value());
	KT1_CHECK(human.BetterThan(taken) && !taken.BetterThan(human));
}

KT1_CASE("RELATIONS-DS64-HANDOVER-ORDERS", "a defeated ally holding a handed-over army may order; a lobby spectator may not") {
	KT1_CHECK(ClientMayOrder(false, false, true));    // a player in the game
	KT1_CHECK(ClientMayOrder(true, false, true));     // defeated, controls the disconnected ally's army
	KT1_CHECK(!ClientMayOrder(true, false, false));   // lobby spectator, or defeated with nothing handed over
	KT1_CHECK(ClientMayOrder(true, true, false));     // god mode
	KT1_CHECK(State::TakesOver(1, 0, true, true, false));    // the defeated connected ally is a valid taker
}

KT1_CASE("RELATIONS-COMMANDER-NAME", "audit-match-start: a player's starting commander carries the player's name, an AI's none") {
	KT1_CHECK(CommanderName("Ann", false, 40) == "Ann" && CommanderName("Ann\nB", false, 40) == "Ann B");
	KT1_CHECK(CommanderName("abcdef", false, 3) == "abc");
	KT1_CHECK(!CommanderName("Ann", true, 40) && !CommanderName("", false, 40) && !CommanderName(" ", false, 40));
}

KT1_CASE("SHARE-SITES-FIRST", "PARITY:EC14c a beaten army's unfinished sites take room under the cap before its finished units, then the dearest first") {
	std::vector<std::pair<Offered, int>> units{{{false, 50}, 1}, {{true, 10}, 2}, {{false, 900}, 3}, {{true, 700}, 4}, {{false, 50}, 5}};
	std::stable_sort(units.begin(), units.end(), [](const auto& a, const auto& b) { return OfferedBefore(a.first, b.first); });
	const int want[] = {4, 2, 3, 1, 5};
	for (size_t i = 0; i < units.size(); ++i) KT1_CHECK_EQ(units[i].second, want[i]);
}

KT1_CASE("SHARE-6-KILLER", "the credited killer by victory mode: the command unit's, the last one's on the side, else the last unit's") {
	const std::vector<KillerRow> rows{{0, true, 100, 3, 4}, {1, true, 200, 4, 3}, {2, false, 300, 1, 1}, {3, false, 0, 0, 0}};
	KT1_CHECK_EQ(KillerChoice("command", 0, rows), 2);
	KT1_CHECK_EQ(KillerChoice("team_command", 0, rows), 3);    // army 1's command unit died last; the enemy's 300 does not count
	KT1_CHECK_EQ(KillerChoice("team_command", 1, rows), 3);    // its own was the last
	KT1_CHECK_EQ(KillerChoice("annihilation", 0, rows), 3);    // the last unit's killer
	KT1_CHECK_EQ(KillerChoice("command", 3, rows), -1);        // no killer: nobody is credited
	KT1_CHECK_EQ(KillerChoice("command", 7, rows), -1);
}
