/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/Boxes.h"
#include "Game/KT1/Core/Front/Demo.h"
#include "Game/KT1/Core/Front/ResumedFrom.h"
#include "Game/KT1/Core/Front/Displays.h"
#include "Game/KT1/Core/Front/OptionChoices.h"
#include "Game/KT1/Core/Front/Presets.h"
#include "Game/KT1/Core/Front/Saves.h"
#include "Game/KT1/Core/Front/SaveRequest.h"
#include "Game/KT1/Core/Front/Score.h"

using namespace KT1::Core::Front;
namespace HudScore = KT1::Core::HudScore;

KT1_CASE("FRONT-USER-FILES", "save and recording dialogs keep relative keys and omit the open recorder") {
	const auto demos = DialogFiles("demos/", {"C:\\profile\\demos\\live.sdfz", "C:/profile/demos/old.sdfz"}, "live.sdfz");
	KT1_CHECK(demos.size() == 1 && demos.front() == "demos/old.sdfz");
	const auto saves = DialogFiles("Saves/", {"/home/player/Saves/slot.ssf"});
	KT1_CHECK(saves.size() == 1 && saves.front() == "Saves/slot.ssf");
}

KT1_CASE("FRONT-SAVE-DELETE", "a failed save deletion preserves the version and UI files") {
	std::vector<std::string> attempts;
	const auto erase = [&](const std::string& file, bool required) {
		attempts.push_back(file);
		return !required;
	};
	KT1_CHECK(!Saves::Remove("Saves/slot.ssf", erase));
	KT1_CHECK(attempts.size() == 1 && attempts.front() == "Saves/slot.ssf");
	attempts.clear();
	KT1_CHECK(!Saves::Remove("Saves/slot.ssf", [&](const std::string& file, bool required) {
		attempts.push_back(file);
		return required || file.ends_with(".ui.lua");
	}));
	KT1_CHECK(attempts.size() == 3 && attempts[1] == "Saves/slot.meta.lua" && attempts[2] == "Saves/slot.ui.lua");
	KT1_CHECK(Saves::Remove("Saves/slot.ssf", [](const auto&, bool) { return true; }));
}

KT1_CASE("FRONT-SAVE-RECEIPT", "wait for the correct async writer, including a same-second overwrite") {
	using S = SaveRequest::Status;
	auto first = SaveRequest::Prepare("Saves/slot.ssf");
	first->note = "version";
	auto capture = SaveRequest::Prepare("Saves/slot.ssf");
	capture->ui = "camera";
	KT1_CHECK(!SaveRequest::Take("Saves/other.ssf"));
	KT1_CHECK(first->Failed(true) && !first->Failed(false));
	auto writer = SaveRequest::Take("Saves/slot.ssf");
	KT1_CHECK(writer && writer == first && writer->note == "version" && writer->ui == "camera");
	KT1_CHECK(!first->Failed(true) && first->status == S::Writing);
	writer->status = S::Saved;
	auto second = SaveRequest::Prepare("Saves/slot.ssf");
	KT1_CHECK(second != first && second->status == S::Waiting && second->ui.empty());
	auto third = SaveRequest::Prepare("Saves/another.ssf");
	KT1_CHECK(second->Failed(false) && first->status == S::Saved);
	KT1_CHECK(SaveRequest::Take("Saves/another.ssf") == third);
	third->status = S::Failed;
	KT1_CHECK(third->Failed(false));
}

KT1_CASE("FRONT-PRESETS", "presets are written, matched, migrated and recommended") {
	std::map<std::string, std::string> cfg;
	std::vector<std::string> commands;
	const Presets p({[](const std::string& f) -> std::optional<std::string> {
		if (f == "gamedata/presets/high.cfg") return "# High\r\nShadows=1\r\nShadowMapSize = 2048\nBad=x\nKardashevFxScale=2\n";
		if (f == "gamedata/presets/low.cfg") return "Shadows=0\nKardashevFxScale=0.5\n";
		return std::nullopt;
	}, [&](const std::string& k) { return cfg[k]; }, [&](const std::string& k, const std::string& v) { cfg[k] = v; }, [&](const std::string& c) { commands.push_back(c); }});
	Hardware nv;
	nv.vendor = "NVIDIA Corporation";
	KT1_CHECK(p.Load("high").size() == 4 && p.Load("ultra").empty() && !p.Apply("ultra", nv));
	KT1_CHECK(p.Apply("High", nv) && cfg["GrassDetail"] == "7" && cfg["KardashevGfxChosen"] == "1" && p.Current(nv) == "high");
	KT1_CHECK(commands.size() == 2 && commands[0] == "shadows 1 2048" && commands[1] == "grounddetail 120");
	p.Set("KardashevFxScale", "0", nv);
	KT1_CHECK(cfg["KardashevGfxPreset"] == "custom");
	cfg["KardashevFxGuardLimiting"] = "1";
	KT1_CHECK(p.Current(nv) == "high");
	cfg["KardashevGfxPreset"] = "ultra";
	cfg["KardashevGfxChosen"] = "0";
	KT1_CHECK(p.Migrate(nv) == Presets::Migration::Migrated && cfg["KardashevGfxPreset"] == "high" && p.Migrate(nv) == Presets::Migration::Current);
	KT1_CHECK(!Presets::Amd(nv) && Presets::Amd({.gpu = "ATI X"}) && Presets::Grass("high", {.vendor = "AMD"}) == 8);
	Hardware hw{.gpu = "GeForce", .vendor = "NVIDIA", .vram = 12000, .cores = 16, .ram = 32000};
	KT1_CHECK(Presets::Recommend(hw).preset == "high" && Presets::Recommend(hw).reasons[0].code == "fast");
	hw.nativePixels = 5120.0f * 2880.0f;
	KT1_CHECK(Presets::Recommend(hw).preset == "medium");
	hw.vram = 3000;
	KT1_CHECK(Presets::Recommend(hw).preset == "low" && Presets::Recommend(hw).reasons[0].args[0] == 3000);
	KT1_CHECK(Presets::Integrated({.gpu = "AMD Vega 8 Graphics"}) && !Presets::Integrated({.gpu = "Vega 64"}) && !Presets::Integrated({.gpu = "Intel Arc"}));
	KT1_CHECK(EffectOn(" TRUE ", false) && !EffectOn("0", true) && EffectOn("", true));
}

namespace SettingKeys = KT1::Core::SettingKeys;
KT1_CASE("FRONT-OLD-SETTING-KEYS", "a scale saved under the old key counts until the new key is set") {
	std::map<std::string, std::string> cfg{{"SplinterFxScale", "0.5"}, {"SplinterDecalScale", "2"}, {"GrassDetail", "7"}, {"GroundDetail", "120"}};
	const auto get = [&](const std::string& k) { return cfg[k]; };
	const auto isSet = [&](const std::string& k) { return !cfg[k].empty(); };
	const Presets p({[](const std::string& f) -> std::optional<std::string> {
		if (f == "gamedata/presets/high.cfg") return "KardashevFxScale=0.5\nKardashevDecalScale=2\n";
		return std::nullopt;
	}, get, [&](const std::string& k, const std::string& v) { cfg[k] = v; }, [](const std::string&) {}});
	Hardware nv;
	nv.vendor = "NVIDIA Corporation";
	KT1_CHECK(p.Current(nv) == "high");
	KT1_CHECK(SettingKeys::Read(get, "KardashevFxScale") == "0.5" && SettingKeys::Holder(isSet, "KardashevDecalScale") == "SplinterDecalScale");
	cfg["KardashevFxScale"] = "1";   // the new key wins
	KT1_CHECK(SettingKeys::Read(get, "KardashevFxScale") == "1" && SettingKeys::Holder(isSet, "KardashevFxScale") == "KardashevFxScale");
	KT1_CHECK(p.Current(nv) == "custom");
	KT1_CHECK(SettingKeys::Read(get, "KardashevTrackScale").empty() && SettingKeys::Holder(isSet, "KardashevTrackScale") == "KardashevTrackScale");
}

KT1_CASE("FRONT-VIDEO", "shadow changes resize live maps, terrain presets honour explicit overrides") {
	std::map<std::string, std::string> cfg;
	std::vector<std::string> commands;
	const Presets p({[](const std::string& file) -> std::optional<std::string> {
		if (file.ends_with("medium.cfg")) return "Water=1\n";
		if (file.ends_with("ultra.cfg")) return "GroundDetail=150\n";
		return "Water=0\n";
	}, [&](const auto& k) { return cfg[k]; }, [&](const auto& k, const auto& v) { cfg[k] = v; }, [&](const auto& c) { commands.push_back(c); }});
	p.SetShadows(3);
	KT1_CHECK(cfg["Shadows"] == "1" && commands.back() == "shadows 1");
	p.SetShadows(1);
	KT1_CHECK(cfg["Shadows"] == "26" && commands.back() == "shadows 26");      // models only
	p.SetShadowSize(2048);
	KT1_CHECK(cfg["ShadowMapSize"] == "2048" && commands.back() == "shadows 26 2048");
	p.SetShadows(0);
	KT1_CHECK(cfg["Shadows"] == "0" && commands.back() == "shadows 0");
	p.SetShadowSize(512);
	KT1_CHECK(cfg["ShadowMapSize"] == "512" && commands.back() == "shadows 0");     // off: the size is kept for later
	KT1_CHECK(Presets::ShadowQualityOf(1) == 3 && Presets::ShadowQualityOf(8) == 2 && Presets::ShadowQualityOf(-1) == 0);
	KT1_CHECK(Presets::ShadowSizeOf(4096) == 2048 && Presets::ShadowSizeOf(1500) == 1280 && Presets::ShadowSizeOf(32) == 512);
	KT1_CHECK(p.Apply("Low", {}) && cfg["GroundDetail"] == "30");
	KT1_CHECK(p.Apply("Medium", {}) && cfg["Water"] == "1" && commands.back() == "grounddetail 60" && p.Current({}) == "medium");
	KT1_CHECK(p.Apply("Ultra", {}) && cfg["GroundDetail"] == "150" && commands.back() == "grounddetail 150");
}

KT1_CASE("FRONT-DISPLAYS", "windows on displays") {
	Displays d;
	d.list.push_back({1, "A", {0, 0, 2560, 1440}, {0, 0, 2560, 1400}, 0.0f, {{1920, 1080, 60}, {2560, 1440, 144}}});
	d.list.push_back({2, "B", {2560, 0, 1920, 1080}, {2560, 0, 1920, 1040}, 0.0f, {}});
	d.Scales("0,0,2560,1440,144;2560,0,1920,1080,96");
	d.SortModes();
	KT1_CHECK(d.list[0].scale == 1.5f && d.list[1].scale == 1.0f && d.list[0].modes[0].w == 2560);
	WindowState w{.box = {2500, 0, 200, 100}};
	d.Locate(w);
	KT1_CHECK(w.display == 2 && w.share == 1.0f);
	const auto full = d.Plan("fullscreen", 1, 1910, 1080);
	KT1_CHECK(full.box.w == 1920 && Displays::Keys(full)[2].first == "XResolution" && Displays::Keys(full)[5].second == 1);
	const auto win = d.Plan("windowed", 2, 0, 0);
	KT1_CHECK(win.box.w == 1440 && win.box.h == 810 && win.box.x == 2560 + 240);
	KT1_CHECK(d.Plan("borderless", 7, 0, 0).display == 1 && d.Plan("windowed", 2, 4000, 2000).box.w == 1904);
	WindowState lost{.mode = "windowed", .box = {4700, 100, 1280, 720}};
	d.Locate(lost);
	const auto back = d.Rescue(lost);
	KT1_CHECK(lost.share == 0.0f && back && back->display == 1 && back->mode == "windowed" && back->box.w == 1280);
	lost.box.x = -32000;
	KT1_CHECK(!d.Rescue(lost) && !d.Rescue(w) && d.Signature() == "0,0,2560x1440;2560,0,1920x1080");
	WindowState less{.mode = "borderless", .box = {0, 0, 1920, 1080}};
	d.Locate(less);
	const auto fit = d.Refit(less);
	KT1_CHECK(fit && fit->box == d.list[0].box && d.ScaleOf(less) == 0.0f);
	less.box = d.list[0].box;
	KT1_CHECK(!d.Refit(less));
	less.mode = "windowed";
	KT1_CHECK(d.ScaleOf(less) == 1.5f && Presets::Below("High") == "medium" && Presets::Below("low").empty() && Presets::Below("custom").empty());
	d.list[0].modes.push_back({1920, 1080, 144});
	d.list[0].modes.push_back({1920, 1080, 60});
	d.list[0].modes.push_back({1920, 1080, 0});
	const std::vector<int> desktopRates{0, 60, 144};
	KT1_CHECK(d.Rates(1, "1920x1080") == desktopRates && d.Rates(1, "1910x1080") == desktopRates);
	KT1_CHECK(d.Rates(2, "1920x1080").size() == 1 && d.Rates(1, "2560x1440").size() == 2);
	KT1_CHECK(d.Rates(1, "missing").front() == 0);
	KT1_CHECK(d.Sizes(1, {1600, 900})[0] == "1600x900" && d.Sizes(1, {1600, 900}).size() == 3 && d.Sizes(2, {1600, 900}).size() == 5);
}

namespace {
void Put(std::string& s, size_t at, int v) {
	for (int i = 0; i < 4; ++i) s[at + i] = static_cast<char>(v >> (8 * i));
}
std::string Demo(int gameTime, int winners, const std::string& stamp = {}, const std::string& more = {}) {
	const std::string script = "[game]\n{\n" + more + "gametype=K 1;\nmapname=Flat 0.0.3;\n[player0]\n{\nname=Me;\nteam=0;\n}\n[player1]{\nname=Eye;\nspectator=1;\n}\n[ai0]\n{\nname=Bot;\nteam=1;\n}\n"
		"[team0]{\nallyteam=0;\n}\n[team1]{\nallyteam=1;\n}\n}\n";
	std::string s(352, '\0');
	s.replace(0, 15, "spring demofile");
	if (!stamp.empty()) s.replace(24, stamp.size(), stamp);
	Put(s, 20, 352);
	Put(s, 296, 1000);
	Put(s, 304, static_cast<int>(script.size()));
	Put(s, 308, 10);
	Put(s, 312, gameTime);
	Put(s, 348, winners);
	s += script;
	std::string chunk(10, '\0');
	const float t = 12.6f;
	std::memcpy(chunk.data(), &t, 4);
	Put(chunk, 4, 2);
	return s + chunk + std::string(winners, '\1');
}
}

KT1_CASE("FRONT-DEMO-RESUMED", "a resumed match is played only from the save it was resumed from") {
	const auto info = DemoReader::Read(Demo(90, 1, {}, "savefile=Saves/quicksave.ssf;\nsavestamp=0102030405060708-99;\n"));
	KT1_CHECK(info && info->save == "Saves/quicksave.ssf" && info->saveStamp == "0102030405060708-99" && info->map == "Flat 0.0.3");
	KT1_CHECK(DemoReader::Read(Demo(90, 1))->save.empty());
	const std::string tail("\x01\x02\x03\x04\x05\x06\x07\x08", 8), other("\x01\x02\x03\xff\x05\x06\x07\x08", 8);
	KT1_CHECK(SaveStamp(tail, 99) == info->saveStamp && SaveStamp(other, 99) == "010203ff05060708-99" && SaveStamp("", 0).empty());
	KT1_CHECK(CheckResumed(info->save, info->saveStamp, SaveStamp(tail, 99)) == ResumedFrom::Fits);
	KT1_CHECK(CheckResumed(info->save, info->saveStamp, SaveStamp(other, 99)) == ResumedFrom::Overwritten);
	KT1_CHECK(CheckResumed(info->save, info->saveStamp, "") == ResumedFrom::Gone);
	KT1_CHECK(CheckResumed(info->save, "", SaveStamp(other, 99)) == ResumedFrom::Fits);   // recorded before the stamps
	KT1_CHECK(CheckResumed("", "", "") == ResumedFrom::Fits);
}

KT1_CASE("FRONT-DEMO", "a recording's start script, length and result") {
	KT1_CHECK(Saves::ReplaySuggestion("Iron Badlands 0.0.1") == "Iron_Badlands_0_0_1");
	KT1_CHECK(Saves::ReplaySuggestion("AUX") == "Replay" && Saves::ReplaySuggestion("") == "Replay");
	KT1_CHECK(Saves::Wrong(Saves::ReplaySuggestion(std::string(42, 'x'))).empty());
	Value cache = Value::Table();
	for (const char* key: {"a.sdfz|10", "a.sdfz|11", "ba.sdfz|10"}) cache.Set(Value(key), Value(1));
	ForgetDemo(cache, "a.sdfz");
	KT1_CHECK(cache.entries.size() == 1 && cache.At(Value("ba.sdfz|10")).Int(0) == 1);
	const auto won = DemoReader::Read(Demo(90, 1));
	KT1_CHECK(won && won->game == "K 1" && won->map == "Flat 0.0.3" && won->players.size() == 2 && won->length == 90 && won->startTime == 1000);
	KT1_CHECK(won && won->Result() == "won:Bot");
	const auto cut = DemoReader::Read(Demo(0, 0));
	KT1_CHECK(cut && cut->length == 13 && cut->Result() == "unfinished" && DemoReader::Read(Demo(5, 0))->Result() == "none");
	KT1_CHECK(!DemoReader::Read("x") && DemoReader::Read(std::string_view("spring demofile")).has_value());
	const auto n = DemoName::Read("2026-11-30_12-34-56-789_Iron_Badlands 0.0.4_2026.09.01-5-gabc supcom.sdfz");
	KT1_CHECK(n.date == "2026-11-30 12:34:56" && n.map == "Iron_Badlands 0.0.4" && n.version == "2026.09.01-5-gabc supcom");
	KT1_CHECK(DemoName::Read("odd.sdfz").date == "odd.sdfz" && DemoName::Read("odd.sdfz").version == "?");
	// a copy under a name of the player's own: what the recording says; the recorder's own name stands
	KT1_CHECK(DemoName::Date(0) == "1970-01-01 00:00:00" && DemoName::Date(1709210096) == "2024-02-29 12:34:56");
	DemoInfo inside;
	inside.startTime = 1709210096;
	inside.map = "Iron Badlands 0.0.4";
	inside.engine = "2026.09.01-5-gabc supcom";
	auto copy = DemoName::Read("my_fight.sdfz"), kept = n;
	KT1_CHECK(copy.own == "my_fight" && n.own.empty());
	copy.Tell(inside);
	kept.Tell(inside);
	KT1_CHECK(copy.date == "2024-02-29 12:34:56" && copy.map == inside.map && copy.version == inside.engine && copy.own == "my_fight");
	KT1_CHECK(kept.date == n.date && kept.map == n.map && kept.version == n.version);
	copy = DemoName::Read("my_fight.sdfz");
	copy.Tell({});                            // a recording that says nothing: as before
	KT1_CHECK(copy.date == "my_fight.sdfz" && copy.map == "?" && copy.version == "?");
	// 40 letters in any script, none cut in two
	std::string thirty, fifty;
	for (int i = 0; i < 50; ++i) (i < 30 ? thirty : fifty) += "\xD0\x96";
	fifty += thirty;
	KT1_CHECK(FirstLetters(thirty, 40) == thirty && FirstLetters(fifty, 40) == fifty.substr(0, 80) && FirstLetters("abc", 2) == "ab" && FirstLetters("", 40).empty());
	KT1_CHECK(FirstLetters("\xE6\x88\xA6\xF0\x9F\x8E\xAE" "a", 2) == "\xE6\x88\xA6\xF0\x9F\x8E\xAE");
	const std::string mine = "2026.09.01-5-gabc supcom", other = "2026.08.01-1-g000 supcom";
	const auto stamped = DemoReader::Read(Demo(90, 1, mine));
	KT1_CHECK(stamped && stamped->engine == mine && stamped->amounts == 1);                 // recorded before the mark
	using KT1::Core::AMOUNTS_FORM;
	using KT1::Core::SplitAmounts;
	using KT1::Core::WithAmounts;
	const auto marked = DemoReader::Read(Demo(90, 1, WithAmounts(mine + " gs10")));
	KT1_CHECK(marked && marked->engine == mine + " gs10" && marked->amounts == AMOUNTS_FORM);
	KT1_CHECK(SplitAmounts(WithAmounts(mine, 12)).amounts == 12 && SplitAmounts(WithAmounts(mine, 12)).engine == mine);
	for (const char* odd: {" kt1-amounts", " kt1-amountsX", " kt1-amounts2x", " kt1-amounts0"})
		KT1_CHECK(SplitAmounts(mine + odd).amounts == 1 && SplitAmounts(mine + odd).engine == mine + odd);
	const auto play = stamped ? Decide(stamped->engine, stamped->game, mine, "K 1", false) : DemoDecision();
	KT1_CHECK(play.outcome == DemoDecision::Outcome::Play && play.played == mine && play.failed.empty());
	KT1_CHECK(Decide(mine, "", mine, "K 1", false).outcome == DemoDecision::Outcome::Play);   // an unknown game passes, as before
	const auto wrongEngine = Decide(other, "K 1", mine, "K 1", false), asCurrent = Decide(other, "K 1", mine, "K 1", true);
	KT1_CHECK(wrongEngine.outcome == DemoDecision::Outcome::Refuse && wrongEngine.failed == "engine");
	KT1_CHECK(asCurrent.outcome == DemoDecision::Outcome::PlayAsCurrent && asCurrent.played == mine && asCurrent.failed == "engine");
	const auto wrongGame = Decide(mine, "Other 2", mine, "K 1", false), asCurrentGame = Decide(mine, "Other 2", mine, "K 1", true);
	KT1_CHECK(wrongGame.outcome == DemoDecision::Outcome::Refuse && wrongGame.failed == "game");
	KT1_CHECK(asCurrentGame.outcome == DemoDecision::Outcome::PlayAsCurrent && asCurrentGame.played == mine && asCurrentGame.failed == "game");
	const auto empty = DemoReader::Read(Demo(90, 1));
	KT1_CHECK(empty && empty->engine.empty() && Decide("", "K 1", mine, "K 1", true).outcome == DemoDecision::Outcome::Refuse);
	const auto fast = DemoReader::Read(Demo(90, 1, mine + " gs31"));
	KT1_CHECK(fast && fast->engine == mine + " gs31");
	const auto rate = Decide(mine + " gs31", "K 1", mine, "K 1", true);
	KT1_CHECK(rate.outcome == DemoDecision::Outcome::Refuse && rate.failed == "rate");
	const std::string ten = mine + " gs10";   // a 10 Hz engine: its own recordings play, those of 30 do not, allowed or not
	KT1_CHECK(Decide(ten, "K 1", ten, "K 1", false).outcome == DemoDecision::Outcome::Play);
	KT1_CHECK(Decide(other + " gs10", "K 1", ten, "K 1", false).failed == "engine");
	KT1_CHECK(Decide(mine, "K 1", ten, "K 1", true).outcome == DemoDecision::Outcome::Refuse && Decide(mine, "K 1", ten, "K 1", true).failed == "rate");
	KT1_CHECK(Decide(ten, "K 1", mine, "K 1", true).outcome == DemoDecision::Outcome::Refuse && Decide(ten, "K 1", mine, "K 1", true).failed == "rate");
	// the engine reader has no game from the header: it judges the engine stamp alone
	KT1_CHECK(Decide(mine, "", mine, "", false).outcome == DemoDecision::Outcome::Play);
	KT1_CHECK(Decide(other, "", mine, "", true).outcome == DemoDecision::Outcome::PlayAsCurrent);
	std::string capped = Demo(90, 1, std::string(256, 'x'));
	capped[280] = 'y';                        // the game id follows the version field
	const auto wide = DemoReader::Read(capped);
	KT1_CHECK(wide && wide->engine == std::string(256, 'x'));
}

KT1_CASE("FRONT-SAVES", "saved games: names and the note of the build") {
	KT1_CHECK(Saves::Wrong("Mine-1").empty() && Saves::Wrong("") == "empty" && Saves::Wrong(std::string(31, 'a')) == "long" && Saves::Wrong(" a") == "edge");
	KT1_CHECK(Saves::Wrong("a;b") == "chars" && Saves::Wrong("a\tb") == "chars" && Saves::Wrong("a\nb") == "chars");
	KT1_CHECK(Saves::Wrong("a:b") == "chars" && Saves::Wrong("a b") == "space" && Saves::Wrong("LPT1") == "reserved" && Saves::Wrong("com12").empty());
	const SaveNote mine{"K", "1", "E"};
	KT1_CHECK(mine.Fits(std::nullopt) && mine.Fits(mine.Write()) && !mine.Fits("x") && !SaveNote({"K", "2", "E"}).Fits(mine.Write()));
	KT1_CHECK(SaveNote({"K", "1", "E (Headless)"}).Fits(mine.Write()) && !SaveNote({"K", "1", "F (Headless)"}).Fits(mine.Write()));
	KT1_CHECK(mine.Fits("return { game = \"K\" }") && !mine.Fits("return { _v = 2, game = \"K\" }"));
}

KT1_CASE("FRONT-SCORE-OUTCOME", "a defeated army keeps its result when remaining armies win or draw") {
	KT1_CHECK(Score::ArmyResult("resigned", true, true, "resign") == "resigned");
	KT1_CHECK(Score::ArmyResult("recalled", true, false, "draw") == "recalled");
	KT1_CHECK(Score::ArmyResult("mode", true, true, "allied") == "defeated");
	KT1_CHECK(Score::ArmyResult("", false, false, "draw") == "draw");
	KT1_CHECK(Score::ArmyResult("", false, true, "mode") == "won");
	KT1_CHECK(Score::Banner(0, true, {0}, "mode") == "defeat");
	KT1_CHECK(Score::Banner(0, true, {}, "draw") == "defeat");
	KT1_CHECK(Score::Banner(0, false, {0}, "mode") == "victory");
	KT1_CHECK(Score::Banner(-1, false, {0}, "mode") == "unknown");
}

KT1_CASE("FRONT-SCORE-HISTORY", "archived fighting values stay with their sample including early commander bonuses") {
	// REQ SCO-001 v1 fixture. The first of two kills is a commander, the second much more expensive.
	const HudScore::ScoreValues v{0.5f, 10.0f, 100.0f, 1000.0f, 500.0f};
	ScoreArmy a;
	a.totals = {2500, 100, 2000, 0, 1};
	a.history = {
		{.time = 0, .fighting = HudScore::Totals{}},
		{.time = 10, .metalUsed = 1000, .energyUsed = 20000, .died = 1, .killed = 1, .fighting = HudScore::Totals{500, 100, 2000, 0, 1}},
		{.time = 20, .metalUsed = 1000, .energyUsed = 20000, .died = 1, .killed = 2}
	};
	const auto line = Score::Line(a, "score", {}, &v);
	KT1_CHECK(line.size() == 3 && line[0].second == 0 && line[1].second == 2200 && line[2].second == 3200);
	a.totals.massLost = 6000;
	const auto later = Score::Line(a, "score", {}, &v);
	KT1_CHECK(later[1].second == 2200 && later[2].second == 2000);
	// The final totals may include a partial unit without a corresponding whole kill.
	ScoreArmy old;
	old.history = {{.time = 0}, {.time = 10}};
	old.totals.massDestroyed = 100;
	const auto legacy = Score::Line(old, "score", {}, &v);
	KT1_CHECK(legacy.front().second == 0 && legacy.back().second == 50);
}

KT1_CASE("FRONT-SCORE", "the score screen: pages, rows, lines and charts") {
	Score s;
	KT1_CHECK(s.page == "graph" && !s.SetPage("graph") && s.SetPage("dual") && s.chart == "overview" && !s.SetPage("other"));
	s.SetSub("units");
	KT1_CHECK(s.view == "kills" && s.SetView("losses") && !s.SetView("rate"));
	s.ClickHeader(2);
	KT1_CHECK(s.column == 2 && s.descending);
	s.ClickHeader(2);
	KT1_CHECK(!s.descending);
	s.SetSub("general");
	ScoreArmy a, b;
	b.team = 1, b.ally = 1;
	a.values["general/count/score"] = 5.9f, b.values["general/count/score"] = 7.0f;
	s.SetView("mass_value");
	KT1_CHECK(s.Cell(a, "score") == 5.0f && s.Rows({a, b})[0]->team == 1);
	a.history = {{.time = 0.0f, .metalUsed = 0.0f}, {.time = 10.0f, .metalUsed = 100.0f, .metalProduced = 50.0f, .produced = 4.0f, .died = 1.0f}};
	a.classes = {{"built_commander", 1.0f}, {"kills_commander", 3.0f}, {"kills_air", 2.0f}};
	const HudScore::ScoreValues v{0.5f, 10.0f, 0.0f, 0.0f, 0.0f};
	KT1_CHECK(Score::Line(a, "mass_rate", {}, &v)[1].second == 5.0f && Score::Line(a, "score", {}, &v)[1].second == 50.0f && Score::Line(a, "units_alive", {}, &v)[1].second == 3.0f);
	KT1_CHECK(Score::Line(a, "killed_air", {}, &v)[0].second == 2.0f && Score::Sample(Score::Line(a, "mass_spent", {}, &v), 5.0f) == 50.0f);
	const std::vector<CommandDeath> deaths{{5.0f, 1, 0}};
	{   // 15-073: the score line counts the fighting as it happens, not as a jump at the end
		ScoreArmy f;
		f.history = {{.time = 0.0f}, {.time = 10.0f, .killed = 1.0f}, {.time = 20.0f, .died = 2.0f, .killed = 2.0f}};
		f.totals = {200.0f, 100.0f, 0.0f, 0.0f, 2.0f};
		const auto mid = Score::FightingAt(f, f.history[1]), end = Score::FightingAt(f, f.history[2]);
		KT1_CHECK(mid.massDestroyed == 100.0f && mid.massLost == 0.0f && mid.kills == 1.0f && end.massDestroyed == 200.0f && end.massLost == 100.0f);
	}
	KT1_CHECK(Score::Marks({a, b}, deaths, a) == 1 && Score::Marks({a, b}, deaths, b) == 0 && Score::Line(a, "commanders_killed", deaths, &v)[1].second == 1.0f);
	KT1_CHECK(Score::Detail(a, "kills")[4].second == 1.0f && Score::Overview(a, "kills")[4].second == 3.0f && Score::Total(Score::Overview(a, "kills")) == 5.0f);
	KT1_CHECK(Score::WastedRate(5.0f, 2.0f, 10.0f, 20.0f) == 0.0f && Score::Stats().size() == 30);
}

KT1_CASE("FRONT-BOXES", "the launch screen: stages, progress, cards") {
	namespace B = Boxes;
	B::Progress load;
	load.Message("Loading Sound Definitions");
	KT1_CHECK(load.Step() == 3);
	load.Message("Loading Weapon Definitions");
	load.Message("Loading Feature Definitions");
	load.Message("Loading Map Tiles");
	for (int i = 0; i < 50; ++i) load.Message("Reading Estimate PathCosts [16]");
	KT1_CHECK(load.Percent() < 64 && load.Step() == 6);
	load.Message("Loading Synced LuaRules");
	KT1_CHECK(load.Percent() == 64);
	load.Message("Loading Synced LuaGaia");
	load.Message("Loading Unsynced LuaRules");
	KT1_CHECK(load.Step() == 8);
	load.Message("Loading LuaUI");
	load.Message("Loading Skirmish AIs");
	KT1_CHECK(!load.Finished() && load.Step() == 9);
	load.Message("Loading complete");
	KT1_CHECK(load.Finished() && load.Percent() == 100 && load.Step() == 10);
	B::Progress p;
	p.Message("Loading LuaRules");
	KT1_CHECK(p.step == 7 && !p.Finished() && p.Percent() == 64);
	p.Message("other");
	KT1_CHECK(p.Percent() == 66 && B::States(B::MATCH, p.Step(), false, false)[1].state == B::State::Active);
	p.Message("Waiting for players");
	KT1_CHECK(p.Finished() && p.Step() == 10 && p.Percent() == 100);
	const auto row = B::States(B::MATCH, 10, true, false);
	KT1_CHECK(row[2].state == B::State::Done && row[3].state == B::State::Active && row[4].state == B::State::Waiting);
	KT1_CHECK(B::States(B::MATCH, 10, true, true)[4].state == B::State::Active && B::States(B::BOOT, 0, false, false)[0].state == B::State::Done);
	B::Row cover;
	KT1_CHECK(B::ForKind("menu", cover) && cover[0].state == B::State::Done && !B::ForKind("quit", cover) && B::Fixed(B::MATCH, 4)[4].state == B::State::Active);
	const B::Cards few(2, 1.0f), many(16, 2.0f);
	KT1_CHECK(few.w == 420.0f && few.h == 32.0f && few.more == 0 && few.Y(1) == 798.0f && many.h >= B::Cards::H_MIN && many.shown + many.more == 16);
	KT1_CHECK(B::UiScale("[\"uiscale\"] = 125,") == 1.25f && B::UiScale("uiscale=300") == 2.0f && B::UiScale("") == 1.0f && B::Chars("a\xc3\xa9").size() == 2);
	KT1_CHECK(B::Hex("#ff000080", {}).r == 1.0f && B::Hex("#ff0000", {}).a == 1.0f && B::Hex("x", {0.5f}).r == 0.5f);
}

KT1_CASE("FRONT-SAVE-LOAD-RULES", "save and load are single player only, no replay; no save after the end") {
	KT1_CHECK(Saves::CanSave(false, false, false));
	KT1_CHECK(!Saves::CanSave(true, false, false));
	KT1_CHECK(!Saves::CanSave(false, true, false));
	KT1_CHECK(!Saves::CanSave(false, false, true));
	KT1_CHECK(Saves::CanLoad(false, false));
	KT1_CHECK(!Saves::CanLoad(true, false));
	KT1_CHECK(!Saves::CanLoad(false, true));
}

KT1_CASE("FRONT-FIDELITY", "fidelity has three levels, medium by default, each matching its own water and ground detail") {
	KT1_CHECK(std::string(FIDELITY[FIDELITY_DEFAULT].name) == "medium");
	for (int i = 0; i < 3; ++i) KT1_CHECK(FidelityOf(FIDELITY[i].water, FIDELITY[i].groundDetail) == i);
	KT1_CHECK(FIDELITY[0].water < FIDELITY[1].water && FIDELITY[1].water < FIDELITY[2].water);
	KT1_CHECK(FIDELITY[0].groundDetail < FIDELITY[1].groundDetail && FIDELITY[1].groundDetail < FIDELITY[2].groundDetail);
	KT1_CHECK(FidelityOf(4, 30) == -1);
}


KT1_CASE("OPTIONS-CHOICE-STATES", "the multi-state option rows read as the original's states, older on/off values included") {
	KT1_CHECK(UnpauseChoice("On") == Unpause::On && UnpauseChoice("true") == Unpause::On);
	KT1_CHECK(UnpauseChoice("ExtractorsAndRadars") == Unpause::ExtractorsAndRadars);
	KT1_CHECK(UnpauseChoice("Off") == Unpause::Off && UnpauseChoice("false") == Unpause::Off && UnpauseChoice("") == Unpause::Off);
	KT1_CHECK(UnpauseAllowed(Unpause::On, false) && UnpauseAllowed(Unpause::ExtractorsAndRadars, true));
	KT1_CHECK(!UnpauseAllowed(Unpause::ExtractorsAndRadars, false) && !UnpauseAllowed(Unpause::Off, true));
	KT1_CHECK(CopyChoice("OnlyEngineers") == CopyQueue::Engineers && CopyChoice("true") == CopyQueue::Engineers);
	KT1_CHECK(CopyChoice("OnlyEngineersAddToSelection") == CopyQueue::EngineersAddToSelection);
	KT1_CHECK(CopyChoice("Off") == CopyQueue::Off && CopyChoice("false") == CopyQueue::Off);
	KT1_CHECK(StrategicLevel("0") == 0 && StrategicLevel("false") == 0 && StrategicLevel("1") == 1 && StrategicLevel("true") == 1 && StrategicLevel("2") == 2);
}

KT1_CASE("OPTIONS-PLAYER-NAMES", "allies only shows an enemy as Player n; on shows every name") {
	KT1_CHECK(PlayerName("on", "Ann", true, 3) == std::optional<std::string>("Ann"));
	KT1_CHECK(PlayerName("true", "Ann", true, 3) == std::optional<std::string>("Ann"));
	KT1_CHECK(PlayerName("allies-only", "Ann", false, 3) == std::optional<std::string>("Ann"));
	KT1_CHECK(PlayerName("allies-only", "Bob", true, 3) == std::optional<std::string>("Player 3"));
	KT1_CHECK(!PlayerName("false", "Ann", false, 1).has_value());
}

KT1_CASE("OPTIONS-STEPS", "the volume sliders step by 1 and shadow resolution runs 512 to 2048 by 256") {
	KT1_CHECK(VOLUME_FULL == 100 && VOLUME_STEP == 1);
	const auto res = ShadowResolutions();
	KT1_CHECK(res.size() == 7 && res.front() == 512 && res.back() == 2048 && res[2] == SHADOW_RES_DEFAULT);
}

KT1_CASE("OPTIONS-ANTIALIAS", "anti-aliasing offers 16 samples only where the device has them") {
	KT1_CHECK(AntiAliasSamples(16) == std::vector<int>({0, 2, 4, 8, 16}) && AntiAliasSamples(32) == AntiAliasSamples(16));
	KT1_CHECK(AntiAliasSamples(8) == std::vector<int>({0, 2, 4, 8}) && AntiAliasSamples(1) == AntiAliasSamples(8));
}

KT1_CASE("OPTIONS-HUD-VIDEO", "the in-game options dialog gets the Video tab once, and every video row but the display's") {
	using Tabs = std::vector<std::string>;
	KT1_CHECK(TabsWithVideo({"Gameplay", "Interface", "Accessibility", "Camera", "Sound"}) == Tabs({"Gameplay", "Interface", "Accessibility", "Camera", "Video", "Sound"}));
	KT1_CHECK(TabsWithVideo({"Gameplay", "Accessibility", "Sound"}) == Tabs({"Gameplay", "Accessibility", "Video", "Sound"}));
	KT1_CHECK(TabsWithVideo({"Gameplay"}) == Tabs({"Gameplay", "Video"}));
	KT1_CHECK(TabsWithVideo({"Video", "Sound"}) == Tabs({"Video", "Sound"}));
	for (const char* id: {"v_display", "v_monitor", "v_res", "v_refresh"}) KT1_CHECK(!HudVideoRow(id));
	for (const char* id: {"v_preset", "v_shadows", "v_shadowres", "v_aa", "v_lod", "v_texture", "fx_bloom"}) KT1_CHECK(HudVideoRow(id));
}
