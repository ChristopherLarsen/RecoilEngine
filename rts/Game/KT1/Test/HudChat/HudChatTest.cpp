/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudChat/PublicLine.h"
#include "Game/KT1/Core/HudChat/Chat.h"
#include "Game/KT1/Core/HudChat/Said.h"
#include "Game/KT1/Core/HudPanels/Pings.h"

using namespace KT1::Core::HudChat;
using K = Action::Kind;

KT1_CASE("HUD-CHAT-PUBLIC", "the public channel travels with the console row, even for identical private text") {
	const std::string raw = "<Ann> Private: wire-public";
	bool recorded = false;
	{
		const PublicLog producer("<Ann> ", "Private: wire-public");
		recorded = PublicLog::Matches(raw);
		KT1_CHECK(recorded && !PublicLog::Matches("<Ann> other") && !PublicLog::Matches("<Bob> Private: wire-public"));
		{
			const PublicLog nested("<Bob> ", "nested");
			KT1_CHECK(!PublicLog::Matches(raw) && PublicLog::Matches("<Bob> nested"));
		}
		KT1_CHECK(PublicLog::Matches(raw));
	}
	KT1_CHECK(!PublicLog::Matches(raw) && !PublicDelivery::Matches(raw));
	std::map<std::string, Link> sent;
	const auto line = [&](const std::string& text, bool tagged, const char* kind, const char* heading, Link::Kind link) {
		const PublicDelivery delivery(tagged, text);
		const bool isPublic = PublicDelivery::Matches(text);
		const auto channel = Classify(text, isPublic);
		const auto shown = Head(text, isPublic);
		KT1_CHECK(channel.name == "Ann" && channel.kind == kind && shown.sender == "Ann" && shown.line == heading);
		KT1_CHECK(TakeLink(sent, channel.name, channel.kind).kind == link);
	};
	using L = Link::Kind;
	sent["Ann"] = MarkerView("kardashev", 1, 2, 3);
	line("<Ann> wire-control", true, "chat", "Ann to all: wire-control", L::View);
	sent["Ann"] = MarkerView("kardashev", 4, 5, 6);
	{
		const PublicDelivery outer(recorded, raw);
		KT1_CHECK(PublicDelivery::Matches(raw) && !PublicDelivery::Matches("<Bob> test"));
		line(raw, false, "whisper", "Ann to you: wire-public", L::None);
		KT1_CHECK(PublicDelivery::Matches(raw) && sent.size() == 1);
	}
	KT1_CHECK(!PublicDelivery::Matches(raw));
	line(raw, recorded, "chat", "Ann to all: Private: wire-public", L::View);
	line("<Ann> wire-next", true, "chat", "Ann to all: wire-next", L::None);
	KT1_CHECK(sent.empty());
	line("<Ann> Allies: hi", true, "chat", "Ann to all: Allies: hi", L::None);
	line("<Ann> Allies: hi", false, "ally", "Ann to allies: hi", L::None);
	line("<Ann> Spectators: hi", true, "chat", "Ann to all: Spectators: hi", L::None);
	line("<Ann> Spectators: hi", false, "spec", "Ann to observers: hi", L::None);
	line("<Ann>  whispered Bob Li: hi", true, "chat", "Ann to all:  whispered Bob Li: hi", L::None);
	line("<Ann> whispered Bob Li: hi", true, "chat", "Ann to all: whispered Bob Li: hi", L::None);
	KT1_CHECK(Classify("<Ann>  whispered Bob Li: hi", false).kind == "whisper");
	KT1_CHECK(Classify("You whispered Bob: hi", false).kind == "whisper");
	KT1_CHECK(Head("You whispered Bob: hi", false).line == "You whispered Bob: hi");
	KT1_CHECK(ObserverLine("[Ann (replay)] Spectators: hi", "Ann") == "<Ann> Spectators: hi");
	KT1_CHECK(Head("<Ann> ordinary", true).line == Head("<Ann> ordinary").line);
}

KT1_CASE("HUD-CHAT-MARKER-CAMERA", "a marker link cancels follow and pending zoom and restores a fixed view") {
	const auto link = MarkerView("kardashev", 300, 7, 900);
	KT1_CHECK(link.kind == Link::Kind::View && link.view.at("px") == 300 && link.view.at("pz") == 900);
	KT1_CHECK(link.view.at("zoom") == 211.12f && link.view.at("rx") > 2.85f && link.view.at("ry") == 0);
	KT1_CHECK(link.view.at("restoreView") == 1 && link.view.at("track") == 0 && !link.view.contains("dist"));
	KT1_CHECK(MarkerView("ta", 300, 7, 900).view.contains("height"));
}

// The rules KT1HudPings (Allied) and KT1HudChat (Marker) ask. Three real clients: manifests 2026-12-06-uigap027l-{ally,obs}
KT1_CASE("UI-GAP-027-L", "UI-GAP-027 v3: a marker named Expand: the ally's line has the camera icon; enemy and observer get nothing") {
	using KT1::Core::HudPanels::ReceivesPing;
	KT1_CHECK(ReceivesPing(false, false, false, true, true));                // ally
	KT1_CHECK(!ReceivesPing(false, false, false, false, false));             // enemy
	KT1_CHECK(!ReceivesPing(true, false, false, true, true));                // observer on the sender's own side
	KT1_CHECK(!ReceivesPing(true, false, false, false, false) && !ReceivesPing(true, false, true, true, true, false, true));
	const auto line = MarkerLine("alice", "Expand");
	KT1_CHECK_EQ(line, std::string("alice to allies: Expand"));
	const auto rows = Rows(line, 60, true, "alice");
	KT1_CHECK(rows.size() == 1 && rows[0].camera && rows[0].name == "alice" && rows[0].text == "to allies: Expand");
	KT1_CHECK(MarkerView("kardashev", 300, 7, 900).kind == Link::Kind::View);     // what the icon opens
}

KT1_CASE("HUD-CHAT-UNKNOWN", "DS-000192: an unknown command is a local error to every target; a lone slash is chat") {
	for (const auto kind : {Target::Kind::All, Target::Kind::Allies, Target::Kind::Player}) {
		const Context ctx{{kind, kind == Target::Kind::Player ? "Bob" : "", 2, 3}, false, {"Ann", "Bob"}, 1};
		const auto a = Parse("/Nothing x", ctx);
		KT1_CHECK(a.kind == K::Error && a.text == "There is no command /Nothing. /help lists them.");
		for (const char* line : {"/surender", "/alll hi", "/123", "/ hello", "//"}) KT1_CHECK(Parse(line, ctx).kind == K::Error);
		const auto lone = Parse(" / ", ctx);
		KT1_CHECK(lone.kind == (kind == Target::Kind::Player ? K::Whisper : K::Say) && lone.text == "/");
		KT1_CHECK(Parse("1/2", ctx).kind != K::Error && Parse("/help", ctx).kind == K::Help);
	}
	KT1_CHECK(Parse("/nothing", {{}, false, {}, 1, true}).kind == K::Engine);   // console mode runs any line
}

KT1_CASE("HUD-CHAT-PARSE", "a typed line as one action") {
	const Context ctx{{}, false, {"Ann", "Anton", "Bob"}, 2};
	KT1_CHECK(Parse("  ", ctx).kind == K::None);
	const auto say = Parse(" hello ", ctx);
	KT1_CHECK(say.kind == K::Say && say.text == "hello" && !say.allies);
	KT1_CHECK(Parse("/allies go", ctx).allies && Parse("/all ", ctx).kind == K::Recipient);
	const auto w = Parse("/w bob hi there", ctx);
	KT1_CHECK(w.kind == K::Whisper && w.name == "Bob" && w.text == "hi there");
	KT1_CHECK(Parse("/w an hi", ctx).text == "No player an." && Parse("/w ann hi", ctx).name == "Ann");
	KT1_CHECK(Parse("/w bob hi", {{}, true, {"Bob"}, 1}).kind == K::Error);
	KT1_CHECK(Parse("/taunt", ctx).text == TAUNTS[1] && Parse("/taunt ha", ctx).text == "ha");
	KT1_CHECK(Parse("/taunt 3", ctx).text == TAUNTS[2] && Parse("/taunt 9", ctx).kind == Action::Kind::Error);   // 18-115
	KT1_CHECK(Parse("/gift-resources bob 50", ctx).share == 0.5f && !Parse("/gift-resources bob", ctx).share);
	KT1_CHECK(Parse("/mute bob", ctx).kind == K::Mute && Parse("/surrender", ctx).kind == K::Recall && Parse("/clear", ctx).kind == K::Clear);
	KT1_CHECK(Parse("hi", {{Target::Kind::Player, "Bob", 2, 3}, false, {"Bob"}, 1}).kind == K::Whisper);
	KT1_CHECK(SayCommand(say, true) == "say s:hello" && SayCommand(Parse("/allies go", ctx), false) == "say a:go");
}

KT1_CASE("HUD-CHAT-DEFEATED", "a defeated player with a playing ally whispers, taunts and talks to allies, without army commands") {
	const Context ctx{.players = {"Bob"}, .defeated = true};
	KT1_CHECK(Parse("/w Bob hi", ctx).kind == K::Whisper && Parse("/taunt 1", ctx).kind == K::Taunt);
	KT1_CHECK(SayCommand(Parse("/allies go", ctx), false) == "say a:go");
	for (const char* line : {"/gift-units Bob", "/gift-units", "/gift-resources Bob", "/recall", "/surrender"})
		KT1_CHECK(Parse(line, ctx).kind == K::Error);
}

KT1_CASE("HUD-CHAT-ROUTING", "view links follow the chat audience and observers cannot issue player actions") {
	using K = Action::Kind;
	Context ctx{{}, false, {"Bob"}, 1};
	KT1_CHECK(CameraAudience(Parse("/all hello", ctx), false).empty());
	KT1_CHECK(CameraAudience(Parse("/allies here", ctx), false) == "allies");
	KT1_CHECK(CameraAudience(Parse("A:here", ctx), false) == "allies");
	KT1_CHECK(CameraAudience(Parse("s:here", ctx), false) == "spectators");
	KT1_CHECK(CameraAudience(Parse("/allies s:here", ctx), false) == "allies");
	for (const char* line : {"/speed 2x", "/speed inf", "/speed nan", "/gift-resources Bob wrong", "/gift-resources Bob nan", "/to-tick 200"})
		KT1_CHECK(Parse(line, ctx).kind == K::Error);
	ctx.spectator = true;
	for (const char* line : {"/gift-units Bob", "/gift-resources Bob", "/w Bob hi", "/recall", "/surrender", "/taunt 1"})
		KT1_CHECK(Parse(line, ctx).kind == K::Error);
	KT1_CHECK(CameraAudience(Parse("/allies hello", ctx), true) == "spectators");
	ctx.replay = true;
	ctx.frame = 150;
	const auto seek = Parse("/to-tick 200", ctx);
	KT1_CHECK(seek.kind == K::Seek && seek.text == "200");   // the replay bar's fast-forward, not the disabled /skip
	for (const char* line : {"/to-tick", "/to-tick -1", "/to-tick 150", "/to-tick 149", "/to-tick 1.5", "/to-tick 999999999999"})
		KT1_CHECK(Parse(line, ctx).kind == K::Error);
}

KT1_CASE("HUD-CHAT-SESSION", "chat commands use session screens and recipient-only commands set a destination") {
	Context ctx{{}, false, {"Ann", "Anton"}, 1};
	for (const auto* line: {"/save", "/load", "/restart", "/end-mission"}) {
		const auto a = Parse(line, ctx);
		KT1_CHECK(a.kind == K::Session && a.text == std::string(line + 1) && a.name.empty());
	}
	KT1_CHECK(Parse("/save checkpoint", ctx).name == "checkpoint" && Parse("/load last", ctx).name == "last");
	KT1_CHECK(Parse("/speed 0.5", ctx).text == "setspeed 0.5" && Parse("/speed 2", ctx).name.empty());
	KT1_CHECK(Parse("/team", ctx).kind == K::Recipient && Parse("/team", ctx).allies);
	KT1_CHECK(Parse("/pm ann", ctx).kind == K::Recipient && Parse("/pm ann", ctx).name == "Ann");
	KT1_CHECK(Parse("/pm ant hello", ctx).kind == K::Whisper);
	const auto gift = Parse("/gift-resources 1 m ann", ctx);
	KT1_CHECK(gift.name == "Ann" && gift.share == 0.01f && gift.resource == Action::Resource::Material);
	ctx.target = {Target::Kind::Player, "Anton", 2, 3};
	const auto energy = Parse("/gift-resources 100 energy", ctx);
	KT1_CHECK(energy.name == "Anton" && energy.share == 1.0f && energy.resource == Action::Resource::Power);
	KT1_CHECK(Parse("/gift-resources 101 mass Ann", ctx).kind == K::Error && Parse("/gift-resources 0 energy", ctx).kind == K::Error);
	KT1_CHECK(Parse("/gift-units", ctx).kind == K::GiftUnits);
	ctx.multiplayer = true;
	for (const auto* line: {"/save", "/load", "/restart", "/end-mission", "/pause", "/resume", "/speed 2"})
		KT1_CHECK(Parse(line, ctx).kind == K::Error);
	ctx.multiplayer = false;
	ctx.replay = true;
	KT1_CHECK(Parse("/restart", ctx).kind == K::Error && Parse("/load last", ctx).kind == K::Error);
}

KT1_CASE("HUD-CHAT-DELIVERY", "long lines keep UTF-8 and channel and taunt filters only drop full presets") {
	const Context ctx{};
	const std::string line = "ab\xc3\xa9" "cd";
	for (const auto* key: {"a:", "s:"}) {
		const auto parts = SayCommands(Parse(key + line, ctx), false, 3);
		const auto prefix = std::string("say ") + key;
		KT1_CHECK(parts.size() == 3 && parts[0] == prefix + "ab" && parts[1] == prefix + "\xc3\xa9" "c" && parts[2] == prefix + "d");
	}
	const auto all = SayCommands(Parse("worda:ok", ctx), false, 4);
	KT1_CHECK(all.size() == 3 && all[0] == "say wor" && all[1] == "say da:o" && all[2] == "say k");
	KT1_CHECK(ObserverLine("[[KT]Ann] Spectators: hi", "[KT]Ann") == "<[KT]Ann> Spectators: hi");
	KT1_CHECK(ObserverLine("[Ann (replay)] hi", "Ann") == "<Ann> hi" && !ObserverLine("[Anna] hi", "Ann"));
	const std::string longLine(200, 'x');
	const auto ally = SayCommands(Parse("/allies " + longLine, ctx), false, 127);
	const auto spec = SayCommands(Parse(longLine, ctx), true, 127);
	KT1_CHECK(ally.size() == 2 && ally[1] == "say a:" + longLine.substr(127));
	KT1_CHECK(spec.size() == 2 && spec[1] == "say s:" + longLine.substr(127));
	KT1_CHECK(PresetTaunt("<Ann> Nice try.") && !PresetTaunt("<Ann> Private: Nice try.") && !PresetTaunt("<Ann> Thanks. Nice try."));
}

KT1_CASE("HUD-CHAT-BOUND", "a saved name is never a fresh prefix for chat or an implicit resource gift") {
	using T = Target::Kind;
	const Target ann{T::Player, "Ann", 4, 1}, anna{T::Player, "Anna", 7, 2};
	Context ctx{ann, false, {"Ann", "Anna"}};
	KT1_CHECK(Eligible(4, 3, true, true) && !Eligible(4, 3, false, true));
	KT1_CHECK(!Eligible(4, 3, true, false) && !Eligible(4, 4, true, true));
	for (const auto* text: {"secret", "/gift-resources 20 mass", "/gift-resources 40 energy"}) {
		ctx.players = {"Ann", "Anna"};
		const auto a = Parse(text, ctx);
		KT1_CHECK(a.saved == ann && Deliverable(a, ann, true));
		KT1_CHECK(!Deliverable(a, anna, true));
		KT1_CHECK(!Deliverable(a, {T::Player, "Ann", 7, 1}, true));   // name reused
		KT1_CHECK(!Deliverable(a, {T::Player, "Anna", 4, 1}, true));  // slot reused
		KT1_CHECK(!Deliverable(a, {T::Player, "Ann"}, true));         // absent or ambiguous
		KT1_CHECK(Deliverable(a, ann, false) == !a.Gift());            // former ally
		KT1_CHECK(Deliverable(a, {T::Player, "Ann", 4, 2}, true) == !a.Gift());
		for (const auto& roster: std::vector<std::vector<std::string>>{{"Anna"}, {"Anna", "Annika"}, {}, {"ann"}, {"Ann", "Ann"}}) {
			ctx.players = roster;
			KT1_CHECK(Parse(text, ctx).kind == K::Error);
		}
	}
	ctx.players = {"Anna", "Anton"};
	for (const auto* text: {"/pm ann", "/pm ann secret", "/gift-resources 20 mass ann", "/gift-resources ann 10", "/gift-units ann"}) {
		const auto a = Parse(text, ctx);
		KT1_CHECK(!a.saved && Deliverable(a, anna, true));
		KT1_CHECK(Deliverable(a, anna, false) == !a.Gift());
	}
	KT1_CHECK(Parse("/pm ant hello", ctx).name == "Anton");
	KT1_CHECK(!Parse("/gift-units", ctx).Addressed());              // explicit cursor gift
	ctx.players.push_back("Ann");
	ctx.spectator = true;
	KT1_CHECK(Parse("secret", ctx).kind == K::Error);
	KT1_CHECK(Parse("/gift-resources 20 mass", ctx).kind == K::Error);
}

KT1_CASE("HUD-CHAT-NAME", "fresh commands prefer unique literal names and never resolve an empty or ambiguous address") {
	const Target saved{Target::Kind::Player, "Nil", 4, 1};
	const auto fails = [](const Action& a) {
		return a.kind == K::Error && !a.Addressed() && !a.saved && !a.Gift() && !a.share && a.name.empty();
	};
	for (const auto& names: std::vector<std::vector<std::string>>{{"Nil"}, {"Nils"}, {"Nil", "Nils"}}) {
		const Context ctx{saved, false, names};
		for (const auto* line: {"/gift-resources", "/gift-resources  \t", "/pm", "/w", "/whisper", "/mute", "/unmute"})
			KT1_CHECK(fails(Parse(line, ctx)));
		KT1_CHECK(!FindPlayer(names, "") && !FindPlayer(names, " \t "));
		KT1_CHECK(Parse("/gift-resources nil", ctx).name == names.front());
		const auto cursor = Parse("/gift-units", ctx);
		KT1_CHECK(cursor.kind == K::GiftUnits && !cursor.Addressed() && !cursor.saved);
	}
	Context ctx{saved, false, {"Nil", "Nils"}};
	const auto implicitGift = Parse("/gift-resources 20 energy", ctx);
	KT1_CHECK(implicitGift.saved == saved && Deliverable(implicitGift, saved, true));
	KT1_CHECK(Parse("/gift-resources Nils", ctx).name == "Nils");
	ctx.players = {"Ann", "ann", "Anna", "Anton"};
	for (int pass = 0; pass < 2; ++pass) {
		for (const auto* command: {"/w ", "/pm ", "/whisper ", "/gift-units ", "/gift-resources ", "/gift-resources 20 mass ", "/mute ", "/unmute "}) {
			const std::string prefix(command);
			KT1_CHECK(Parse(prefix + "Ann", ctx).name == "Ann" && Parse(prefix + "ann", ctx).name == "ann");
			KT1_CHECK(Parse(prefix + "ANNA", ctx).name == "Anna" && Parse(prefix + "AnT", ctx).name == "Anton");
			KT1_CHECK(fails(Parse(prefix + "ANN", ctx)) && fails(Parse(prefix + "An", ctx)));
		}
		KT1_CHECK(Parse("/pm ann secret", ctx).name == "ann" && fails(Parse("/w ANN secret", ctx)));
		KT1_CHECK(Parse("/gift-resources ann 50", ctx).name == "ann" && fails(Parse("/gift-resources ANN 50", ctx)));
		std::reverse(ctx.players.begin(), ctx.players.end());
	}
	ctx.players = {"Anna", "Annika", "Ann"};
	KT1_CHECK(Parse("/pm aNN secret", ctx).name == "Ann");   // unique folded exact over two longer names
	ctx.players.push_back("Ann");
	KT1_CHECK(fails(Parse("/pm Ann secret", ctx)) && fails(Parse("/gift-units Ann", ctx)));
	KT1_CHECK(fails(Parse("/gift-resources 20 energy ANN", ctx)));
}

KT1_CASE("HUD-CHAT-TARGET", "the target picker: all, allies, each player") {
	KT1_CHECK(TargetLabel({}, true) == "Observers:" && TargetLabel({Target::Kind::Allies}, true) == "Observers:");
	KT1_CHECK(TargetLabel({Target::Kind::Player, "Ann", 1, 4}, true) == "To Ann:");
	const std::vector<std::string> p = {"Ann", "Bob"};
	Target t;
	t = NextTarget(t, p, false);
	KT1_CHECK(TargetLabel(t) == "Allies:");
	t = NextTarget(t, p, false);
	KT1_CHECK(TargetLabel(t) == "To Ann:");
	t = NextTarget(NextTarget(t, p, false), p, false);
	KT1_CHECK(TargetLabel(t) == "All:" && TargetLabel(NextTarget({Target::Kind::Allies}, p, true)) == "All:");
}

KT1_CASE("HUD-CHAT-HINT", "the command hint and Tab") {
	KT1_CHECK(Hints("/").size() == COMMANDS.size() && Hints("/gift").size() == 2 && Hints("/all x").empty() && Hints("x").empty());
	auto c = Complete("hi a", {"Ann", "Anton"}, std::nullopt);
	KT1_CHECK(c && c->result == "hi Ann");
	c = Complete("hi Ann", {"Ann", "Anton"}, c);
	KT1_CHECK(c && c->result == "hi Anton");
	KT1_CHECK(Complete("/wh", {}, std::nullopt)->result == "/whisper" && !Complete("zz", {"Ann"}, std::nullopt));
}

KT1_CASE("HUD-CHAT-LINE", "a console line's kind, sender and heading") {
	KT1_CHECK(IsLog("[CAS::X] a") && IsLog("Warning: [KT1] a") && IsLog(" [~t] a") && !IsLog("plain") && !IsLog("<[KT]Ann> a"));
	KT1_CHECK(LogOption("ui_test_quit", "1") && LogOption("devmode", "1") && !LogOption("dev", "0") && !LogOption("map", "1"));
	KT1_CHECK(Classify("<Ann> Allies: hi").kind == "ally" && Classify("<Ann> Spectators: hi").kind == "spec" && Classify("<Ann> hi").name == "Ann" && Classify("hi").kind == "system");
	KT1_CHECK(Gift("[MCH] Ann sent 20 mass") && Gift("[MCH] Ann gave 3 units") && !Gift("[MCH] Ann sent mass") && !Gift("Ann sent 20 mass"));
	KT1_CHECK(Head("<Ann> Allies: hi").line == "Ann to allies: hi" && Head("<Ann> hi").line == "Ann to all: hi" && !Head("hi").sender);
	KT1_CHECK(CopyText("Ann to allies: hi", "Ann") == "hi" && CopyText("<Ann> hi", std::nullopt) == "hi" && CopyText("plain", std::nullopt) == "plain");
	KT1_CHECK(BadgeFor("human", false).letter == "H" && BadgeFor("", false).observer && BadgeFor("human", true).letter == "O");
}

KT1_CASE("HUD-CHAT-GIFT-PRIVACY", "gift links respect original audience, current alliances, observer view and mute") {
	KT1_CHECK(ReceivesGift(false, false, false, false, true, true, true));
	KT1_CHECK(!ReceivesGift(false, false, false, false, false, true, true));
	KT1_CHECK(!ReceivesGift(false, false, false, false, true, true, false));
	KT1_CHECK(!ReceivesGift(false, false, false, false, true, false, true));
	KT1_CHECK(!ReceivesGift(false, true, false, false, true, true, true));
	KT1_CHECK(ReceivesGift(false, true, true, false, true, true, true));
	KT1_CHECK(!ReceivesGift(false, true, true, false, false, false, false));
	KT1_CHECK(ReceivesGift(false, true, false, true, false, false, false));
	KT1_CHECK(!ReceivesGift(true, true, false, true, true, true, true));
	KT1_CHECK(std::string(GiftOption(true)) == "chatgifts" && std::string(GiftOption(false)) == "chatgifts_resources");
}
KT1_CASE("HUD-CHAT-ROWS", "word wrap; badge and camera on the first row") {
	const auto w = Wrap("aa bb cccccc", 5);
	KT1_CHECK(w.size() == 3 && w[0] == "aa bb" && w[1] == "ccccc" && w[2] == "c" && Wrap("", 5).size() == 1);
	const auto r = Rows("Ann to all: hi there", 12, true, "Ann");
	KT1_CHECK(r.size() == 2 && r[0].name == "Ann" && r[0].text == "to all:" && r[0].badge && r[0].camera && !r[1].badge && r[1].text == "hi there");
}

KT1_CASE("HUD-CHAT-VIEW", "a camera view as a message, a place, an area, a whisper") {
	const auto l = Decode(EncodeView("ki:tt", {{"px", 1.5f}, {"ry", -2.0f}}));
	KT1_CHECK(l && l->kind == Link::Kind::View && l->camera == "kitt" && l->view.at("px") == 1.5f && l->view.at("ry") == -2.0f && !l->view.contains("dist"));
	const auto p = Decode("chc:1:-2:3");
	KT1_CHECK(p && p->kind == Link::Kind::Point && p->at[1] == -2.0f && !Decode("chc:1:2") && !Decode("chc:1:2:x") && !Decode("other"));
	const auto a = AreaView({Link::Kind::Area, {0, 0, 200, 100}, {}, {}}, {{"dist", 5.0f}, {"fov", 90.0f}}, 2.0f);
	KT1_CHECK(a.at("px") == 100.0f && a.at("pz") == 50.0f && std::abs(a.at("dist") - 50.0f) < 0.01f && !a.contains("height"));
	const auto parts = WhisperCommands(12, "ab\xc3\xa9:cd", 3);
	KT1_CHECK(parts.size() == 3 && parts[0] == "wbynum 12 ab" && parts[1] == "wbynum 12 \xc3\xa9:" && parts[2] == "wbynum 12 cd");
	KT1_CHECK(WhisperCommands(-1, "text", 10).empty() && WhisperCommands(2, "", 10).empty());
	KT1_CHECK(Classify("<Ann> Private: hi").kind == "whisper" && Head("<Ann> Private: hi").line == "Ann to you: hi");
	KT1_CHECK(Classify("You whispered Bob: hi").kind == "whisper");
	KT1_CHECK(Classify("<Ann>  whispered Bob: hi").kind == "whisper" && Classify("<Ann>  whispered Bob: hi").name == "Ann");   // as an observer reads it (UI8c)
}

KT1_CASE("HUD-CHAT-CONSOLE-HISTORY", "console lines: older and newer, no repeats, the last 50, the typed draft kept") {
	History h;
	KT1_CHECK(!h.Older("x") && !h.Newer());
	h.Push("pause 1");
	h.Push("pause 1");
	h.Push("  ");
	h.Push("speed 3");
	KT1_CHECK(h.lines.size() == 2);
	KT1_CHECK(h.Older("dra") == "speed 3" && h.Older("") == "pause 1" && h.Older("") == "pause 1");
	KT1_CHECK(h.Newer() == "speed 3" && h.Newer() == "dra" && !h.Newer());
	for (int i = 0; i < 70; ++i) h.Push("c" + std::to_string(i));
	KT1_CHECK(h.lines.size() == CONSOLE_HISTORY && h.lines.front() == "c20" && h.lines.back() == "c69");
	const auto c = Parse("pause 1", {{}, false, {}, 1, true});
	KT1_CHECK(c.kind == Action::Kind::Engine && c.text == "pause 1" && Parse("/console", {{}, false, {}, 1, true}).kind == Action::Kind::Console);
}

KT1_CASE("HUD-CHAT-SENT-HISTORY", "sent lines: the last 32 recalled by Up and Down, a flip of the default channel, the feed fade ramp") {
	History h;
	h.cap = SENT_HISTORY;
	for (int i = 0; i < 40; ++i) h.Push("m" + std::to_string(i));
	KT1_CHECK(h.lines.size() == 32 && h.lines.front() == "m8" && h.Older("") == "m39" && h.Older("") == "m38");
	KT1_CHECK(ToAllies(false, false) == false && ToAllies(false, true) == true && ToAllies(true, false) == true && ToAllies(true, true) == false);
	KT1_CHECK(FeedOpacity(0.0f, 15.0f) == 1.0f && FeedOpacity(12.9f, 15.0f) == 1.0f && FeedOpacity(14.0f, 15.0f) == 0.5f && FeedOpacity(15.0f, 15.0f) == 0.0f);
	KT1_CHECK(FeedOpacity(4.0f, 5.0f) == 0.5f && FeedOpacity(2.0f, 5.0f) == 1.0f);   // a 5 s fade ramps over 2 s
}

KT1_CASE("HUD-CHAT-FEED", "keep developer output in scrollback and leave the HUD clear") {
	// RR-17: only chat and the listed notes, in our words
	const auto feed = [](const char* line) { return FeedLine(line).value_or("-"); };
	KT1_CHECK(feed("<Ann> Scanning: west") == "<Ann> Scanning: west" && feed("<Bob> Spectators: go") == "<Bob> Spectators: go" && feed("You whispered Bob: hi") == "You whispered Bob: hi");
	KT1_CHECK(feed("Speed set to 2.0 [Ann]") == "Ann: game speed +3" && feed("Speed set to 1.0 [[KT]Ann]") == "[KT]Ann: game speed +0" && feed("Speed set to 0.5 [server]") == "Game speed -3");
	KT1_CHECK(feed("Speed set to fast [Ann]") == "-" && feed("Speed set to 2.0") == "-" && feed("<Ann> Speed set to 2.0 [Ann]") == "<Ann> Speed set to 2.0 [Ann]");
	KT1_CHECK(feed("Ann paused the game") == "Ann paused the match" && feed("Ann unpaused the game") == "Ann resumed the match" && feed(" paused the game") == "-");
	KT1_CHECK(feed("Player Ann left the game:  normal quit") == "Ann left the match" && feed("Player Ann left the game:  timeout") == "Ann lost the connection");
	KT1_CHECK(feed("Spectator Bo Li left the game: kicked") == "Bo Li was removed from the match" && feed("Player Ann resigned from the game: forced spec") == "Ann resigned");
	KT1_CHECK(feed("[MCH] A surrender vote is open.") == "A surrender vote is open." && feed("[MCH] Ann offers an alliance to Bob") == "Ann offers an alliance to Bob");
	KT1_CHECK(feed("[MCH] Ann broke the alliance with Bob") == "Ann broke the alliance with Bob");
	KT1_CHECK(feed("No pauses remaining") == "You have no pauses left" && feed("Zoom locked: wheel zoom off, zoom keys still work") != "-");
	for (const auto* line: {"Scanning: C:/games", "Set \"shadows\" config-parameter to 1", "[GiveUnits] spawned", "[FXGUARD] limiting", "Warning: enemy nearby", "Cheating is enabled!",
	                        "[MCH] options (valid): all defaults", "[MCH] unit cap 2000 per army", "[MCH] match frozen at frame 49470", "[MCH] armies 0 and 1 are allied", "[MCH] Ann sent 2 units",
	                        "[MCH] start layout (fixed): army 0 -> point 1", "GameID: 1234", " -> Version: test", "Connection attempt from Owner", "Kill: client disconnecting...",
	                        "Warning: [KT1] shading", "[KT1 defs] loaded", "small digital clock is disabled!", "Sound is muted", "Use shift-esc to quit",
	                        "Player Ann finished loading and is now ingame", ""})
		KT1_CHECK(!FeedLine(line));
	KT1_CHECK(!ShowLine(true, false) && ShowLine(true, false, true) && ShowLine(true, true) && ShowLine(false, false));
	for (const int height: {720, 900, 1080, 2160})
		for (const int lift: {0, 100, 400})
			for (const bool open: {true, false}) {
				const auto page = ChatPage(height, 23, lift, open);
				KT1_CHECK(page.rows >= 1 && page.rows <= (open ? WINDOW_LINES : FEED_LINES));
				KT1_CHECK(page.rows * 23 + page.lift + 344 + 210 <= height);
			}
}

KT1_CASE("HUD-CHAT-GLASS-MOVE", "the passive glass feed clears Move at every compact height without dropping extra rows") {
	// DESIGN #652: Move reaches 47% of the view width. Its vertical clearance is 52dp each side of centre.
	// hud_glass.rcss puts the feed 344dp above the bottom. ChatPage reserves 210dp above it for alerts.
	for (int height = 720; height <= 1080; ++height) {
		for (const int row: {17, 19, 23}) {  // min, default and max chatfont plus 5dp row padding
			const auto page = GlassChatPage(1280, height, row, 0, false, false);
			const int bottom = 344 + page.lift;
			const int top = bottom + page.rows * row;
			KT1_CHECK_MSG(2 * bottom >= height + 104 || 2 * top <= height - 104,
				Fmt("Move obscured at height %d, row %d, feed %d..%d from bottom", height, row, bottom, top));
			KT1_CHECK(page.rows >= 4 && page.rows <= FEED_LINES);
			KT1_CHECK(top <= height - 210);
			KT1_CHECK(page.rows == FEED_LINES || top + row > height - 210);
		}
	}
	// DESIGN #652: smallest viewport, automatic scale, odd middle height, last compact width.
	const auto small = GlassChatPage(1280, 720, 19, 0, false, false);
	KT1_CHECK_EQ(small.lift, 68);
	KT1_CHECK_EQ(small.rows, 5);
	const auto scaled = GlassChatPage(1365, 768, 19, 0, false, false);
	KT1_CHECK_EQ(scaled.lift, 92);
	KT1_CHECK_EQ(scaled.rows, 6);
	KT1_CHECK_EQ(GlassChatPage(1456, 819, 19, 0, false, false).lift, 118);
	KT1_CHECK_EQ(GlassChatPage(1535, 864, 19, 0, false, false).lift, 140);
	// Eight short rows clear Move from below until a small requested lift brings them into the band.
	KT1_CHECK_EQ(GlassChatPage(1280, 1080, 17, 0, false, false).lift, 0);
	KT1_CHECK_EQ(GlassChatPage(1280, 1080, 17, 10, false, false).lift, 248);
}

KT1_CASE("HUD-CHAT-GLASS-POSITION", "open chat, saved positions, clear screens and higher user lifts keep their page") {
	// DESIGN #652: a saved chatwin owns its position even at the smallest viewport.
	for (const bool open: {false, true}) {
		for (const int lift: {0, 1, 100, 400}) {
			const auto saved = GlassChatPage(1280, 720, 19, lift, open, true);
			const auto manual = ChatPage(720, 19, lift, open);
			KT1_CHECK_EQ(saved.lift, manual.lift);
			KT1_CHECK_EQ(saved.rows, manual.rows);
			const auto wide = GlassChatPage(1920, 1080, 19, lift, open, false);
			const auto normal = ChatPage(1080, 19, lift, open);
			KT1_CHECK_EQ(wide.lift, normal.lift);
			KT1_CHECK_EQ(wide.rows, normal.rows);
			const auto scaled = GlassChatPage(1536, 864, 19, lift, open, false);  // 1920 x 1080 at 125%
			KT1_CHECK_EQ(scaled.lift, ChatPage(864, 19, lift, open).lift);
			KT1_CHECK_EQ(scaled.rows, ChatPage(864, 19, lift, open).rows);
		}
		const auto higher = GlassChatPage(1280, 720, 19, 100, open, false);
		KT1_CHECK_EQ(higher.lift, 100);
		KT1_CHECK_EQ(higher.rows, 3);
		const auto limited = GlassChatPage(1280, 720, 23, 400, open, false);
		KT1_CHECK_EQ(limited.lift, 143);  // 720 - 344 controls - 210 alerts - one 23dp row
		KT1_CHECK_EQ(limited.rows, 1);
	}
	const auto typing = GlassChatPage(1280, 720, 19, 0, true, false);
	KT1_CHECK_EQ(typing.lift, 0);
	KT1_CHECK_EQ(typing.rows, 8);
}

KT1_CASE("HUD-CHAT-GLASS-CAPTION", "a visible caption trims only old rows above the raised passive feed") {
	const auto page = GlassChatPage(1280, 720, 19, 0, false, false);
	KT1_CHECK_EQ(page.rows, 5);
	KT1_CHECK_EQ(GlassCaptionRows(page, 720, 19, 0), page.rows);   // hidden
	KT1_CHECK_EQ(GlassCaptionRows(page, 720, 19, 224), 4);         // one line
	KT1_CHECK_EQ(GlassCaptionRows(page, 720, 19, 252), 2);         // wrapped
	KT1_CHECK_EQ(GlassCaptionRows(page, 720, 19, 312), 1);         // keep the newest
	KT1_CHECK_EQ(GlassCaptionRows(page, 720, 19, 0), 5);           // gone again
}

KT1_CASE("HUD-CHAT-CONSOLE-SHARED", "with other people in the match console mode runs display commands only (RR-10)") {
	using K = Action::Kind;
	Context ctx;
	ctx.console = true;
	for (const char* line: {"take", "/take", "Take 1", "controlunit", "aikill 2", "spectator", "cheat", "luarules x", "", "fps\ntake"}) {
		ctx.multiplayer = true;
		const auto shared = Parse(line, ctx).kind;
		ctx.multiplayer = false;
		KT1_CHECK(shared == (*line == 0 ? K::None : K::Error));
		KT1_CHECK(Parse(line, ctx).kind == (*line == 0 ? K::None : K::Engine));
	}
	ctx.multiplayer = true;
	for (const char* line: {"fps", "/FPS", "screenshot png", "vsync 1"}) KT1_CHECK(Parse(line, ctx).kind == K::Engine);
	KT1_CHECK(Parse("console", ctx).kind == K::Console && Parse("help", ctx).kind == K::Help);
}

KT1_CASE("HUD-CHAT-PARTS", "a line in its parts: for whom, by whom, and the words, wrapped with room for the first two") {
	const auto observed = Head("<Ann>  whispered Bob Li: hi");
	const auto plain = InParts(observed.line, observed.sender, 60);
	const auto glass = Rows(observed.line, 60, false, observed.sender);
	KT1_CHECK(observed.line == "Ann whispered Bob Li: hi" && observed.sender == "Ann");
	KT1_CHECK(plain.name == "Ann" && plain.to.empty() && plain.rows.front() == "whispered Bob Li: hi");
	KT1_CHECK(glass.front().name == "Ann" && glass.front().text == "whispered Bob Li: hi");
	const auto echo = Head("You whispered Bob: hi");
	KT1_CHECK(!echo.sender && InParts(echo.line, echo.sender, 60).rows.front() == "You whispered Bob: hi");
	KT1_CHECK(Head("<Ann> whispered a secret").line == "Ann to all: whispered a secret");
	const auto visible = Classify("<Ann> whispered a secret");
	KT1_CHECK(visible.kind == "chat" && visible.name == "Ann");
	std::map<std::string, Link> sent{{"Ann", MarkerView("kardashev", 1, 2, 3)}};
	const auto privateLine = Classify("<Ann>  whispered Bob Li: hi");
	KT1_CHECK(TakeLink(sent, privateLine.name, privateLine.kind).kind == Link::Kind::None && sent.size() == 1);
	KT1_CHECK(TakeLink(sent, visible.name, visible.kind).kind == Link::Kind::View && sent.empty());
	KT1_CHECK(TakeLink(sent, visible.name, visible.kind).kind == Link::Kind::None);
	const auto ally = InParts(Head("<Ann> Allies: second shield is up, push the crossing").line, "Ann", 31);
	KT1_CHECK_EQ(ally.to, std::string("allies"));
	KT1_CHECK_EQ(ally.name, std::string("Ann"));
	KT1_CHECK_EQ(ally.rows.size(), size_t{2});
	KT1_CHECK_EQ(ally.rows[0], std::string("second shield is up,"));   // 10 for "allies Ann", then at most 31 in all
	KT1_CHECK_EQ(ally.rows[1], std::string("push the crossing"));
	for (const auto& [raw, to]: {std::pair{"<Ann> hi", "all"}, {"<Ann> Spectators: hi", "observers"}, {"<Ann> Private: hi", "you"}}) {
		const auto said = InParts(Head(raw).line, "Ann", 60);
		KT1_CHECK_EQ(said.to, std::string(to));
		KT1_CHECK_EQ(said.rows.front(), std::string("hi"));
	}
	const auto note = InParts("Ann paused the match", std::nullopt, 60);
	KT1_CHECK(note.to.empty() && note.name.empty());
	KT1_CHECK_EQ(note.rows.front(), std::string("Ann paused the match"));
	const auto marker = InParts(MarkerLine("Ann", "ridge"), "Ann", 60);
	KT1_CHECK(marker.to == "allies" && marker.name == "Ann" && !marker.rows.front().starts_with("x"));
	const auto longName = InParts("Abcdefghijklmnopqrstuvwxyz to all: hello there", "Abcdefghijklmnopqrstuvwxyz", 20);
	KT1_CHECK(longName.rows == (std::vector<std::string>{"hello", "there"}));   // the name takes half a row at most
}

KT1_CASE("HUD-CHAT-ROOM", "the lines keep clear of the panels at the screen's edge, on every screen, with the map at its largest") {
	KT1_CHECK_EQ(RoomRows(790, 818, 1080, true, 0, 32, FEED_LINES), FEED_LINES);
	KT1_CHECK_EQ(RoomRows(790, 818, 1080, true, 38, 32, WINDOW_LINES), 19);
	const int small = RoomRows(214, 242, 720, true, 38, 32, WINDOW_LINES);   // 1280 x 720, the map at 420
	KT1_CHECK(small >= 1 && 214 - 38 - small * 32 >= 0);
	KT1_CHECK_EQ(RoomRows(40, 68, 1080, false, 0, 32, WINDOW_LINES), WINDOW_LINES);
	KT1_CHECK_EQ(RoomRows(10, 38, 720, true, 0, 32, WINDOW_LINES), 1);
}
