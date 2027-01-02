/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/Profile.h"
#include "Game/KT1/Core/Front/SaveFolder.h"
#include "Game/KT1/Core/Front/Script.h"

#include <chrono>
#include <filesystem>
#include <fstream>

using namespace KT1::Core::Front;

namespace {

Catalog Maps() {
	Catalog c;
	c.sides = {"Human", "Arachnid", "The Grey"};
	c.races = {{"human", "Human", "Human", {}}, {"arachnid", "Arachnid", "Arachnid", {"asi"}}, {"grey", "The Grey", "The Grey", {}}};
	c.AddRevision("Flat 0.0.1", "Flat 0.0.3", {"Flat 0.0.2"});
	Map flat;
	flat.name = "Flat 0.0.3";
	flat.maxOpponents = 3;
	flat.size = 8192;
	flat.sizeLabel = "Huge";
	flat.biome = "meadow";
	flat.options = {{"props", "Props", "", "dense", {{"none", "None"}, {"dense", "Dense"}}}};
	Map duel;
	duel.name = "Duel 1.2.3";
	duel.size = 3072;
	duel.aiReady = false;
	c.maps = {flat, duel};
	return c;
}
bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

} // namespace

KT1_CASE("FRONT-PROFILE-NAME", "26-045/046 profile folders reject device aliases, separators and blank names") {
	for (const auto* name : {"", " N", "A ", "a/b", "a..b", "cOn", "nul", "PRN", "Aux", "com1", "LpT9", "1234567890123456789012345"})
		KT1_CHECK(!Profile::UsableName(name));
	for (const auto* name : {"Player 1", "Team_B-3", "Com10", "Auxiliary", "123456789012345678901234"})
		KT1_CHECK(Profile::UsableName(name));
}

KT1_CASE("FRONT-PROFILE-FLAGS", "26-008/019 preserve explicit opt-outs only") {
	const auto wrong = Profile::Read("return { _v = 2, quickexit = 'false', loadingtips = 0 }");
	KT1_CHECK(wrong.data.At("quickexit").IsNil() && wrong.data.At("loadingtips").IsNil() && wrong.LoadingTips());
	const auto valid = Profile::Read("return { _v = 2, quickexit = true, loadingtips = false }");
	KT1_CHECK(valid.data.At("quickexit").Truthy() && !valid.LoadingTips());
}

KT1_CASE("FRONT-PROFILE-ZOOM", "an old choice of the two zoom rows keeps its name: Near, Medium or Far") {
	const auto old = Profile::Read("return { _v = 3, overlayzoom = 300, reclaimzoom = 800 }");
	KT1_CHECK(old.data.At("overlayzoom").n == 130.0f && old.data.At("reclaimzoom").n == 150.0f);
	const auto again = Profile::Read(old.Write());
	KT1_CHECK(again.data.At("overlayzoom").n == 130.0f && again.data.At("reclaimzoom").n == 150.0f);
	const auto kept = Profile::Read("return { _v = 3, overlayzoom = 0, reclaimzoom = 300 }");   // a new step, or none
	KT1_CHECK(kept.data.At("overlayzoom").n == 0.0f && kept.data.At("reclaimzoom").n == 300.0f);
	KT1_CHECK(Profile::Read("return { _v = 3 }").data.At("reclaimzoom").IsNil());
}

KT1_CASE("FRONT-PROFILE-TIPS", "DS-000194 one loading-tips option, on until switched off; the old hide option carries over") {
	KT1_CHECK(Profile::Read(std::nullopt).LoadingTips() && Profile::Read("return { _v = 2 }").LoadingTips());
	KT1_CHECK(Profile::Read("return { _v = 2, loadingtips = true }").LoadingTips());
	KT1_CHECK(!Profile::Read("return { _v = 2, loadingtips = false }").LoadingTips());
	const auto hidden = Profile::Read("return { _v = 2, hidetips = true, loadingtips = true }");
	KT1_CHECK(!hidden.LoadingTips() && hidden.data.At("hidetips").IsNil() && !Profile::Read(hidden.Write()).LoadingTips());
	KT1_CHECK(Profile::Read("return { _v = 2, hidetips = false }").LoadingTips());
	KT1_CHECK(!Profile::Read("return { _v = 2, hidetips = false, loadingtips = false }").LoadingTips());
	KT1_CHECK(Profile::Read("return { _v = 2, hidetips = 0 }").LoadingTips());
}

KT1_CASE("FRONT-PROFILE", "the profile is read without running it, migrated, and written as the Lua writes it") {
	const std::string text = "return {\n\t[\"_v\"] = 3,\n\t[\"fe\"] = {\n\t\t[\"setup\"] = {\n\t\t\t[1] = 0.5,\n\t\t\t[\"a\\\"b\"] = true,\n\t\t},\n\t},\n}\n";
	auto p = Profile::Read(text);
	KT1_CHECK(!p.keep && p.Write() == text);
	KT1_CHECK(p.Recall("setup").At("a\"b").b && p.Recall("none").IsNil());
	p.Remember("tutorialOffered", Value("later"));
	KT1_CHECK(Has(p.Write(), "[\"tutorialOffered\"] = \"later\""));
	const auto old = Profile::Read("return { bars = 3, iconscale = 1.25, layout = 'c' } -- old");
	KT1_CHECK(!old.keep && old.data.At("bars").IsNil() && old.data.At("iconscale").n == 1.0f && old.data.At("layout").s == "c");
	const auto icons = Profile::Read("return { _v = 2, alwaysicons = true }");
	KT1_CHECK(icons.data.At("alwaysIcons").b && icons.data.At("alwaysicons").IsNil());
	const auto both = Profile::Read("return { _v = 2, alwaysicons = true, alwaysIcons = false }");
	KT1_CHECK(both.data.At("alwaysIcons").kind == Value::Kind::Bool && !both.data.At("alwaysIcons").b);
	KT1_CHECK(Profile::Read(both.Write()).data.At("alwaysicons").IsNil());
	KT1_CHECK(Profile::Read("return { _v = 2, alwaysicons = 'no' }").data.At("alwaysIcons").IsNil());
	KT1_CHECK(Profile::Read("return { _v = 9 }").keep && Profile::Read("return os.exit()").keep && Profile::Read("{").keep);
	KT1_CHECK(!Profile::Read(std::nullopt).keep);
	KT1_CHECK(LuaReader::Read("return { 1, 'x\\065\\n', [3] = {} }")->At(2).s == "xA\n");
}

KT1_CASE("FRONT-ICON-SIZE", "bug 8: a saved icon size keeps its size on screen when the old 150 % becomes 100 %") {
	const auto size = [](const char* text) { return Profile::Read(text).data.At("iconscale"); };
	KT1_CHECK_EQ(size("return { _v = 2, iconscale = 1.0 }").n, 0.8f);
	KT1_CHECK_EQ(size("return { _v = 2, iconscale = 1.5 }").n, 1.0f);
	KT1_CHECK_EQ(size("return { _v = 2, iconscale = 2.0 }").n, 1.2f);
	KT1_CHECK(size("return { _v = 2 }").IsNil());                        // never chosen: the default
	KT1_CHECK_EQ(size("return { _v = 3, iconscale = 1.0 }").n, 1.0f);    // moved once only
	KT1_CHECK_EQ(size("return { _v = 2, iconscale = 1.0, layoutPreset = 'classic' }").n, 1.0f);
	KT1_CHECK_EQ(size("return { _v = 2, iconscale = 1.5, layoutPreset = 'large' }").n, 1.2f);
	KT1_CHECK_EQ(size("return { _v = 2, iconscale = 2.0, layoutPreset = 'classic' }").n, 1.2f);   // chosen after the preset
	KT1_CHECK_EQ(size(Profile::Read("return { _v = 2, iconscale = 1.5 }").Write().c_str()).n, 1.0f);
}

KT1_CASE("FRONT-RANDOM-MAP", "15-051: random maps respect occupied positions, filters and installation") {
	auto c = Maps();
	c.maps[0].official = true;
	Setup setup(c, SkirmishOptions(false));
	auto cfg = setup.Fresh(c.maps[0].name);
	KT1_CHECK(!RandomAtStart(cfg));
	cfg.options["random_map"] = Value(1);
	KT1_CHECK(RandomAtStart(cfg) && RandomMaps(cfg, c, {}, {}).size() == 2);
	// The army in slot four must survive even though there are only two armies.
	std::swap(cfg.slots[1], cfg.slots[3]);
	const auto maps = RandomMaps(cfg, c, {}, {});
	KT1_CHECK(maps.size() == 1 && maps.front() == &c.maps[0]);
	KT1_CHECK(RandomMaps(cfg, c, {}, [](const std::string&) { return false; }).empty());
	std::swap(cfg.slots[1], cfg.slots[3]);
	cfg.options["random_map"] = Value(2);
	MapFilter filter;
	filter.kind = "Custom";
	KT1_CHECK(RandomAtStart(cfg) && RandomMaps(cfg, c, filter, {}).empty());
	KT1_CHECK(RandomMaps(cfg, c, {}, {}).size() == 1);
	MatchKeys(cfg);
	KT1_CHECK(cfg.Option("random_map") == "1");
}

KT1_CASE("FRONT-CATALOG", "map names, sizes, races and filters") {
	const auto c = Maps();
	KT1_CHECK(ShortName("Iron Badlands 0.0.4") == "Iron Badlands" && ShortName("Plain") == "Plain" && VersionOf("A 0.12.3") == "0.12.3");
	KT1_CHECK(c.MapName("Flat 0.0.1") == "Flat 0.0.3" && c.MapName("Flat 0.0.2") == "Flat 0.0.3" && c.PreviousMapName("Flat 0.0.1") == "Flat 0.0.1");
	KT1_CHECK(c.SideName("A.S.I.") == "Arachnid" && c.SideName("the grey") == "The Grey" && c.SideName("Random") == "Random");
	MapFilter f;
	KT1_CHECK(c.Rows(f).size() == 2 && c.Rows(f)[0]->name == "Duel 1.2.3");   // fewest armies first
	f.players = "3-4";
	KT1_CHECK(c.Rows(f).size() == 1 && c.Rows(f)[0]->name == "Flat 0.0.3");
	f = {};
	f.ai = "AI-ready";
	KT1_CHECK(c.Rows(f).size() == 1);
	f = {};
	f.text = "MEAD";
	KT1_CHECK(c.Rows(f).size() == 1);
	f = {};
	f.size = "Small";
	KT1_CHECK(c.Rows(f).size() == 1 && SizeClass(nullptr) == "unknown");
}

KT1_CASE("FRONT-SETUP", "slots, occupants, teams, maps and what is remembered") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	KT1_CHECK(s.cfg.Count() == 4 && s.cfg.slots[0].kind == "me" && s.cfg.slots[1].kind == "ai" && s.cfg.slots[1].faction == "Arachnid");
	KT1_CHECK(s.cfg.Option("unit_cap") == "1000" && s.cfg.Option("pause") == "a few" && !s.cfg.options.contains("dev_mode"));
	KT1_CHECK(s.cfg.Option("unit_cap_share") == "allies");
	KT1_CHECK(SkirmishOptions(true).back().key == "dev_mode");
	for (const auto& row: SkirmishOptions(false)) {
		KT1_CHECK(MatchValue(row, {}) == row.def.Text());
		KT1_CHECK(MatchValue(row, {{"opt_" + row.key, "0"}}) == "0");
		KT1_CHECK(MatchValue(row, {{row.key, "1"}, {"opt_" + row.key, "0"}}) == "1");
	}
	s.SetOccupant(0, "Open");
	KT1_CHECK(s.cfg.slots[0].kind == "me");
	s.SetOccupant(2, "Me");
	KT1_CHECK(s.cfg.slots[0].kind == "open" && s.cfg.slots[2].kind == "me");
	s.SetOccupant(3, "AI Cheating");
	KT1_CHECK(s.cfg.slots[3].Occupant() == "AI Cheating");
	s.AutoTeams("me against all");
	KT1_CHECK(s.cfg.slots[2].team == 1 && s.cfg.slots[1].team == 2 && s.cfg.slots[3].team == 2);
	s.AutoTeams("free for all");
	KT1_CHECK(s.cfg.slots[3].team == 4);
	s.Place(2, 2);                                     // the army there takes the place left
	KT1_CHECK(s.cfg.slots[2].start == 2 && s.cfg.slots[1].start == 3);
	s.SetOption("ai_difficulty", Value("normal"));
	KT1_CHECK(s.cfg.slots[3].difficulty == "normal");
	const auto again = s.Restore(LuaReader::Read(WriteTable(s.cfg.ToValue())).value());
	KT1_CHECK(again && again->ToValue() == s.cfg.ToValue());
	s.SelectMap("Duel 1.2.3");
	KT1_CHECK(s.cfg.Count() == 2 && s.cfg.slots[0].kind == "me" && s.cfg.slots[0].start == 1);
	KT1_CHECK(!s.Restore(Value()) && !s.Restore(LuaReader::Read("return { map = 'Gone', slots = { {} } }").value()));
	KT1_CHECK(std::string(NextAiName("Ingot")) == "Anvil" && std::string(NextAiName("?")) == "Beacon");
}

KT1_CASE("FRONT-MAP-RESTORE", "26-027/028/052 map revisions keep valid options and non-overlapping starts") {
	const auto catalog = Maps();
	Setup s(catalog, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	s.Place(0, 3);
	s.SetOccupant(2, "AI Normal");
	KT1_CHECK(s.cfg.slots[0].start == 3 && s.cfg.slots[2].start == 1);
	s.cfg.slots[2].start = 3;
	s.cfg.slots[3].start = 9;
	s.cfg.mapOptions = {{"props", Value("removed")}, {"obsolete", Value("yes")}};
	const auto restored = s.Restore(s.cfg.ToValue());
	KT1_CHECK(restored && restored->slots[0].start == 3 && restored->slots[2].start == 1 && restored->slots[3].start == 4);
	KT1_CHECK(restored->mapOptions.size() == 1 && restored->mapOptions.at("props").Text() == "dense");
	KT1_CHECK(ForStart(s.cfg, catalog).mapOptions.at("props").Text() == "dense");
	s.cfg.mapOptions["props"] = Value("none");
	KT1_CHECK(ForStart(s.cfg, catalog).mapOptions.at("props").Text() == "none");
}

KT1_CASE("FRONT-COLOURS", "20-058: activating open slots preserves other armies' selected colours") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	s.SetOccupant(1, "Open");
	s.SetOccupant(3, "Remote");
	s.cfg.slots[3].colour = 2;
	s.SetOccupant(1, "AI Normal");
	KT1_CHECK(s.cfg.slots[3].colour == 2 && s.cfg.slots[1].colour == 3);
	s.SetOccupant(2, "Remote");
	KT1_CHECK(s.cfg.slots[2].colour == 4 && s.cfg.slots[1].colour == 3);
	s.cfg.slots[1].colour = 1;
	const auto restored = s.Restore(s.cfg.ToValue());
	KT1_CHECK(restored && restored->slots[0].colour == 1 && restored->slots[1].colour == 3 && restored->slots[3].colour == 2);
}

KT1_CASE("FRONT-WATCH-SETUP", "the watch-only seat: the slot opens, open slots fill with computer armies, a seat is taken back") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	KT1_CHECK(s.Watch(true) && s.cfg.watch && s.cfg.Own() == -1 && s.cfg.slots[0].kind == "open" && s.cfg.Armies() == 1);
	KT1_CHECK(Check(s.cfg, c, true).key == "launch.need_armies");
	s.cfg.options["m1_victory"] = Value("sandbox");
	KT1_CHECK(Check(s.cfg, c, true).key == "launch.need_armies");      // one army alone is no match to watch
	s.cfg.options["m1_victory"] = Value("command");
	s.cfg.slots[2].kind = "closed";
	s.cfg.options["ai_level"] = Value("tech");
	s.FillWithAi();
	KT1_CHECK(s.cfg.Armies() == 3 && s.cfg.slots[2].kind == "closed" && s.cfg.slots[0].level == "tech" && s.cfg.slots[0].faction == "Random");
	KT1_CHECK(s.cfg.slots[1].faction == "Arachnid" && s.cfg.slots[0].colour != s.cfg.slots[3].colour);
	KT1_CHECK(Check(s.cfg, c, true).ok);
	KT1_CHECK(!s.Watch(false) && s.cfg.watch);                          // no open slot to take
	s.AutoTeams("me against all");                                      // the first army stands in for the player's
	KT1_CHECK(s.cfg.slots[0].team == 1 && s.cfg.slots[1].team == 2 && s.cfg.slots[3].team == 2);
	const auto again = s.Restore(LuaReader::Read(WriteTable(s.cfg.ToValue())).value());
	KT1_CHECK(again && again->watch && again->Own() == -1 && again->ToValue() == s.cfg.ToValue());
	s.SelectMap("Duel 1.2.3");
	KT1_CHECK(s.cfg.watch && s.cfg.Own() == -1 && s.cfg.Count() == 2 && Check(s.cfg, c, true).ok);
	s.ClearAi();
	KT1_CHECK(s.cfg.Armies() == 0 && s.Watch(false) && !s.cfg.watch && s.cfg.slots[0].kind == "me");
	s.Watch(true);
	s.SetOccupant(1, "Me");
	KT1_CHECK(!s.cfg.watch && s.cfg.Own() == 1);
	auto both = s.cfg.ToValue();
	both.Set("watch", true);
	KT1_CHECK(!Config::FromValue(both).watch);                          // a seat with an army wins
}

KT1_CASE("FRONT-CHECK", "why a match cannot start") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Duel 1.2.3");
	KT1_CHECK(Check(s.cfg, c).ok);
	s.cfg.slots[1].team = 1;
	KT1_CHECK(Check(s.cfg, c).key == "launch.need_teams");
	s.cfg.slots[1].kind = "open";
	KT1_CHECK(Check(s.cfg, c).key == "launch.need_opponent");
	KT1_CHECK(Check(s.cfg, c, true).key == "launch.need_opponent");   // local, but not Sandbox
	s.cfg.options["m1_victory"] = Value("sandbox");
	KT1_CHECK(Check(s.cfg, c, true).ok && SoloSandbox(s.cfg, true));   // 15: local Sandbox alone
	KT1_CHECK(Check(s.cfg, c).key == "launch.need_opponent" && !SoloSandbox(s.cfg, false));   // a room stays strict
	s.cfg.options["m1_victory"] = Value("command");
	s.cfg = s.Fresh("Flat 0.0.3");
	for (auto& slot: s.cfg.slots) if (slot.kind == "open") slot.kind = "ai";
	s.cfg.map = "Duel 1.2.3";
	KT1_CHECK(Check(s.cfg, c).key == "launch.map_room" && Check(s.cfg, c).arg == "2");
	s.cfg.map = "Gone";
	KT1_CHECK(Check(s.cfg, c).key == "launch.unknown_map");
	s.cfg.slots[0].kind = "open";
	KT1_CHECK(Check(s.cfg, c).key == "launch.need_self");
}

KT1_CASE("FRONT-RESTRICTIONS", "the skirmish summary and script both keep named and per-unit bans") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	KT1_CHECK(!s.cfg.CustomRestrictions());
	for (const auto& [key, value]: std::map<std::string, std::string>{{"restrict_presets", "shields,hover"}, {"restrict_codes", "T1-HOVER-TANK,T3-LAND-LTANK"}}) {
		s.cfg.options[key] = Value(value);
		const auto saved = Config::FromValue(s.cfg.ToValue());
		KT1_CHECK(saved.CustomRestrictions());
		const auto match = Resolve(ForStart(saved, c), c, [](int) { return 0; });
		const auto script = MatchScript::Text(match, {"Game 1", {}, {}});
		KT1_CHECK(Has(script, "\t\t" + key + "=" + value + ";"));
		s.cfg.options[key] = Value("");
		KT1_CHECK(!s.cfg.CustomRestrictions());
	}
}

KT1_CASE("FRONT-COMMON-PLAYERS", "PARITY:lua.nx2 lua/simInit.lua:479-538: a common army's script names each further player's side and spot") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	ScriptFacts facts{"Game 1", {}, {}};
	const auto Text = [&] { return MatchScript::Text(Resolve(ForStart(s.cfg, c), c, [](int) { return 0; }), facts); };
	KT1_CHECK(!Has(Text(), "common_players="));
	s.cfg.options["army_control"] = Value("common");
	s.cfg.slots[1].kind = "human";
	s.cfg.slots[1].name = "Ally";
	s.cfg.slots[1].password = "pw";
	s.cfg.slots[1].faction = "Human";
	s.cfg.slots[1].team = s.cfg.slots[0].team = 1;
	s.cfg.slots[1].start = 4;
	KT1_CHECK_MSG(Has(Text(), "common_players=0:Human:3;"), Text().c_str());
}

KT1_CASE("FRONT-DISCONNECT-SHARE", "the default follows defeat rules even when the disconnect registry lacks killer") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	KT1_CHECK(s.cfg.Option("disconnect_share") == "same");
	s.SetOption("share_on_defeat", Value("killer"));
	MatchKeys(s.cfg);
	KT1_CHECK(s.cfg.Option("disconnect_same") == "1" && s.cfg.Option("share_on_defeat") == "killer");
	KT1_CHECK(s.cfg.Option("disconnect_share") == "share");
	for (const auto& row : SkirmishOptions(false)) if (row.key == "disconnect_share")
		KT1_CHECK(MatchValue(row, {{"opt_disconnect_share", "share"}, {"opt_disconnect_same", "1"}}) == "same");
}

KT1_CASE("FRONT-DISCONNECT-COMMAND", "the commander option round-trips without invalid legacy values") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	KT1_CHECK(s.cfg.Option("disconnect_command") == "destroy");
	s.SetOption("disconnect_command", Value("recall"));
	MatchKeys(s.cfg);
	KT1_CHECK(s.cfg.Option("disconnect_command") == "keep" && s.cfg.Option("disconnect_recall") == "1");
	for (const auto& row : SkirmishOptions(false)) if (row.key == "disconnect_command")
		KT1_CHECK(MatchValue(row, {{"opt_disconnect_command", "keep"}, {"opt_disconnect_recall", "1"}}) == "recall");
	s.SetOption("disconnect_command", Value("delayed"));
	MatchKeys(s.cfg);
	KT1_CHECK(s.cfg.Option("disconnect_recall") == "2" && s.cfg.Option("disconnect_command") == "keep");
	for (const auto& row : SkirmishOptions(false)) if (row.key == "disconnect_command")
		KT1_CHECK(MatchValue(row, {{"opt_disconnect_recall", "2"}}) == "delayed");
}

KT1_CASE("FRONT-CIVILIANS", "civilian removal uses the presence switch and suppresses structure reveal") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	KT1_CHECK(s.cfg.Option("civilian_reveal") == "1");
	s.SetOption("civilian_alliance", Value("removed"));
	MatchKeys(s.cfg);
	KT1_CHECK(s.cfg.Option("civilians") == "0" && s.cfg.Option("civilian_reveal") == "0");
	KT1_CHECK(!s.cfg.options.contains("civilian_alliance"));
	for (const auto& row : SkirmishOptions(false)) if (row.key == "civilian_alliance")
		KT1_CHECK(MatchValue(row, {{"opt_civilians", "0"}}) == "removed");
}

KT1_CASE("FRONT-SCRIPT", "a skirmish's start script") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	s.cfg.title = "A [b]=c;";
	s.cfg.slots[1].faction = "Random";
	s.cfg.slots[1].difficulty = "cheating";
	s.cfg.slots[1].level = "tech";
	s.cfg.slots[1].start = 4;
	s.cfg.options["restrict_kinds"] = Value("air,land vehicles");
	KT1_CHECK(s.cfg.Option("disconnect_delay") == "90");
	s.cfg.options["disconnect_delay"] = Value(10);
	ScriptFacts facts{"Game 1", {{"rng_seed", "42"}, {"setup_writedir", "C:/w"}, {"ai_levels", "1:x"}, {"mp_mock", "1"}, {"mp_x_kt1_a", "2"}, {"mpx", "1"}}, {"\t\tkt1_a=1;"}};
	const auto text = MatchScript::Text(Resolve(ForStart(s.cfg, c), c, [](int n) { return n - 1; }), facts);
	for (const char* part: {"\tGameType=Game 1;", "\tMapName=Flat 0.0.3;", "\tHostIP=127.0.0.1;", "\tFixedRNGSeed=42;", "\t\topt_game_title=A  b  c ;",
			"\t\tunit_cap=1000;", "\t\topt_spawn=fixed;", "\t\tstart_mode=fixed;", "\t\tstart_spots=0:0,1:3;", "\t\trestrict_categories=air,land;",
			"\t\tai_cheat_teams=1;", "\t\tai_levels=1:style_tech,1:x;", "\t\tsetup_writedir=C:/w;", "\t\tkt1_a=1;", "\t[MAPOPTIONS]\n\t{\n\t\tprops=dense;",
			"\t\tShortName=KardashevAI;\n\t\tTeam=1;", "\t\tSide=The Grey;", "\t\tRGBColor=0.84 0.37 0.00;", "\t[ALLYTEAM1]"})
		KT1_CHECK_MSG(Has(text, part), part);
	KT1_CHECK(Has(text, "disconnect_delay=10;"));
	KT1_CHECK(!Has(text, "[ALLYTEAM2]") && !Has(text, "Version="));
	KT1_CHECK(Has(text, "\t\tmp_mock=1;") && !Has(text, "mpx=") && !Has(text, "mp_x_"));
	KT1_CHECK(text.rfind("\t\tkt1_a=2;") != std::string::npos && text.rfind("\t\tkt1_a=2;") > text.rfind("\t\tkt1_a=1;"));   // the last one wins
	s.cfg.options["spawn"] = Value("balanced");   // only fixed spawn keeps the slots' spots
	KT1_CHECK(!Has(MatchScript::Text(Resolve(ForStart(s.cfg, c), c, [](int n) { return n - 1; }), facts), "start_spots="));
	s.cfg.options["spawn"] = Value("random_reveal");   // PARITY:15-087 a revealed spawn draws as its plain mode, starts shown
	{
		const auto t = MatchScript::Text(Resolve(ForStart(s.cfg, c), c, [](int n) { return n - 1; }), facts);
		KT1_CHECK(Has(t, "start_mode=random;") && Has(t, "start_revealed=1;") && Has(t, "random_starts=1;") && !Has(t, "start_spots="));
	}
	KT1_CHECK(SpawnMode("balanced_flex_reveal") == "balanced_flex" && !Revealed("balanced") && !Revealed("_reveal"));
	s.cfg.options["spawn"] = Value("balanced_reveal_mirrored");
	s.cfg.options["auto_teams"] = Value("left vs right");
	{
		const auto t = MatchScript::Text(Resolve(ForStart(s.cfg, c), c, [](int n) { return n - 1; }), facts);
		KT1_CHECK(Has(t, "start_mode=balanced;") && Has(t, "opt_spawn=balanced_reveal_mirrored;"));
		KT1_CHECK(Has(t, "start_revealed=1;") && Has(t, "opt_auto_team=left_right;"));
		KT1_CHECK(Has(t, "opt_start_group_points=0:0,1:3;") && !Has(t, "start_spots="));
	}
	s.cfg.options["spawn"] = Value("fixed");
	s.cfg.slots[1].name = "Practice";
	const auto lesson = MatchScript::Text(s.cfg, facts, {{"unit_cap", "tutorial"}, "NullAI", "0.1"});
	KT1_CHECK(Has(lesson, "ShortName=NullAI;\n\t\tVersion=0.1;") && Has(lesson, "Name=Practice;"));
}

KT1_CASE("FRONT-WATCH-SCRIPT", "a watched match: the local player observes, every army has a computer player") {
	Config cfg;
	cfg.map = "Flat 0.0.3";
	cfg.watch = true;
	cfg.slots.resize(4);
	cfg.slots[0] = {"open", "Human", "normal", "", "Anvil", "", 1, 1, 1};
	cfg.slots[1] = {"ai", "Arachnid", "normal", "tech", "Beacon", "", 1, 2, 2};
	cfg.slots[2] = {"ai", "Human", "cheating", "", "Cairn", "", 2, 3, 3};
	cfg.slots[3] = {"ai", "Human", "normal", "", "Drift", "", 2, 4, 4};
	const auto text = MatchScript::Text(cfg, {"G 1", {}, {}});
	KT1_CHECK(Has(text, "[PLAYER0]\n\t{\n\t\tName=Observer;\n\t\tTeam=0;\n\t\tSpectator=1;") && !Has(text, "[PLAYER1]") && !Has(text, "Spectator=0;"));
	KT1_CHECK(Has(text, "MyPlayerName=Observer;"));
	KT1_CHECK(Has(text, "[AI0]\n\t{\n\t\tName=Beacon;\n\t\tShortName=KardashevAI;\n\t\tTeam=0;") && Has(text, "Name=Cairn;") && Has(text, "[AI2]"));
	KT1_CHECK(Has(text, "[TEAM2]") && !Has(text, "[TEAM3]") && Has(text, "[ALLYTEAM1]") && !Has(text, "[ALLYTEAM2]"));
	KT1_CHECK(Has(text, "ai_levels=0:style_tech;") && Has(text, "ai_cheat_teams=1;"));
	KT1_CHECK(RestartScript(text, false, 1) == text);
	// a room's host may observe: its own name, and the first player leads the first army
	cfg.port = 9000;
	cfg.slots = {{"human", "Human", "normal", "", "Ann", "pa", 1, 1, 1}, {"human", "Human", "normal", "", "Ben", "pb", 2, 2, 2}, {"observer", "", "normal", "", "Host", "", 0, 0, 0}};
	const auto room = MatchScript::Text(cfg, {"G 1", {}, {}});
	KT1_CHECK(Has(room, "[PLAYER0]\n\t{\n\t\tName=Host;\n\t\tTeam=0;\n\t\tSpectator=1;") && Has(room, "[PLAYER1]\n\t{\n\t\tName=Ann;"));
	KT1_CHECK(Has(room, "[TEAM0]\n\t{\n\t\tTeamLeader=1;") && Has(room, "[TEAM1]\n\t{\n\t\tTeamLeader=2;") && !Has(room, "[PLAYER3]"));
}

KT1_CASE("FRONT-SCRIPT-REMATCH", "18-047: a saved lobby setup cannot rehost through the menu") {
	Config cfg;
	cfg.map = "Flat 0.0.3";
	cfg.slots.resize(2);
	cfg.slots[0].kind = "me";
	cfg.slots[1].kind = "ai";
	const auto script = [&cfg] { return MatchScript::Text(cfg, {"G 1", {}, {}}); };
	KT1_CHECK(RestartScript(script(), false, 1) == script());
	KT1_CHECK(!RestartScript(script(), true, 1) && !RestartScript(script(), false, 2) && !RestartScript("", false, 1));
	cfg.slots[1].faction = "Random";
	const auto catalog = Maps();
	const auto first = Resolve(cfg, catalog, [](int) { return 0; });
	const auto restart = Resolve(Config::FromValue(first.ToValue()), catalog, [](int n) { return n - 1; });
	KT1_CHECK(restart.slots[1].faction == first.slots[1].faction && restart.slots[1].faction == catalog.sides[0]);
	cfg.port = 9000;
	KT1_CHECK(!RestartScript(script(), false, 1));
	cfg.port = 0;
	cfg.slots[1].kind = "human";
	cfg.slots[1].name = "Ben";
	cfg.slots[1].password = "pb";
	KT1_CHECK(!RestartScript(script(), false, 1));
	cfg.slots[1].kind = "observer";
	KT1_CHECK(!RestartScript(script(), false, 1));
}

KT1_CASE("FRONT-RESTART-LOADED", "restart-loaded-match: a loaded game starts again with its own setup, not the one started last, and not from its save") {
	Config a;
	a.map = "Flat 0.0.3";
	a.slots.resize(2);
	a.slots[0] = {"me", "Grey", "normal", "", "Me", "", 1, 1, 1};
	a.slots[1] = {"ai", "Human", "normal", "", "Foe", "", 2, 2, 2};
	Config b = a;                       // started later: one computer army's faction differs
	b.slots[1].faction = "Arachnid";
	const auto own = MatchScript::Text(a, {"G 1", {}, {}}), last = MatchScript::Text(b, {"G 1", {}, {}});
	const auto again = RestartScript(own, false, 1);
	KT1_CHECK(again == own && again != last && Has(*again, "Side=Human;") && !Has(*again, "Arachnid"));
	// a loaded game's script as the engine prints it (PreGame LoadSaveFile, TdfParser print)
	const std::string head = "[game]\n{\n[ai0]\n{\nteam=1;\n}\n[player0]\n{\nname=Me;\n}\n[team1]\n{\nside=Human;\n}\nhostport=0;\nmapname=Flat 0.0.3;\n";
	KT1_CHECK(RestartScript(head + "savefile=Saves/a.ssf;\n}\n", false, 1) == head + "}\n");
	KT1_CHECK(!RestartScript(head + "demofile=demos/a.sdfz;\n}\n", false, 1));
}

KT1_CASE("FRONT-SAVE-LEFTOVER", "save-leftover: the work folder of a game that is gone does not refuse the name; a living writer's does") {
	namespace fs = std::filesystem;
	std::error_code ec;
	const fs::path dir = fs::temp_directory_path() / ("kt1-save-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	const fs::path save = dir / "quicksave.ssf", work = dir / "quicksave.ssf.saving";
	const auto put = [](const fs::path& p, const char* text) { std::ofstream(p) << text; };
	const auto read = [](const fs::path& p) { std::string s; std::ifstream(p) >> s; return s; };
	fs::create_directories(work);
	const auto before = fs::last_write_time(work) - std::chrono::hours(1), after = fs::last_write_time(work) + std::chrono::hours(1);
	KT1_CHECK(!SaveFolder::Claim(work, save, before));             // made while this game runs: another writer
	KT1_CHECK(SaveFolder::Claim(work, save, after) && fs::is_directory(work));
	// cut off after the interface files moved: the old save keeps its own
	put(save, "old-game");
	put(work / SaveFolder::GAME, "new-game");
	put(work / SaveFolder::OLD_UI, "old-ui");
	put(SaveFolder::UiOf(save), "new-ui");
	KT1_CHECK(SaveFolder::Claim(work, save, after) && fs::is_empty(work) && read(save) == "old-game" && read(SaveFolder::UiOf(save)) == "old-ui");
	// cut off after the new game took its place: only the clearing up was left
	put(work / SaveFolder::OLD_UI, "older-ui");
	KT1_CHECK(SaveFolder::Claim(work, save, after) && fs::is_empty(work) && read(SaveFolder::UiOf(save)) == "old-ui");
	put(work / "mine.txt", "x");                                   // not a save's file: kept, and the save is refused
	KT1_CHECK(!SaveFolder::Claim(work, save, after) && fs::exists(work / "mine.txt"));
	fs::remove_all(dir, ec);
}

KT1_CASE("FRONT-SCRIPT-TEAMS", "lobby humans: passwords, shared teams, observers") {
	Config cfg;
	cfg.map = "Flat 0.0.3";
	cfg.port = 9000;
	cfg.slots.resize(4);
	cfg.slots[0] = {"me", "Human", "normal", "", "Host", "", 1, 1, 1};
	cfg.slots[1] = {"human", "Human", "normal", "", "Guest", "pw", 1, 2, 2};
	cfg.slots[2] = {"ai", "Arachnid", "normal", "", "", "", 2, 3, 3};
	cfg.slots[3] = {"observer", "", "normal", "", "Eye", "ob", 0, 0, 0};
	cfg.options["army_control"] = Value("common");
	cfg.options["start_positions"] = Value("1:1,2:2,3:3");
	cfg.slots[2].difficulty = "cheating";
	cfg.slots[2].level = "hard";
	MatchKeys(cfg);
	KT1_CHECK(cfg.Option("start_spots") == "0:0,1:2");
	const auto text = MatchScript::Text(cfg, {"G 1", {}, {}});
	KT1_CHECK(Has(text, "HostIP=0.0.0.0;\n\tHostPort=9000;") && Has(text, "[PLAYER1]\n\t{\n\t\tName=Guest;\n\t\tPassword=pw;\n\t\tTeam=0;"));
	KT1_CHECK(Has(text, "[PLAYER2]\n\t{\n\t\tName=Eye;\n\t\tPassword=ob;\n\t\tTeam=0;\n\t\tSpectator=1;") && Has(text, "Name=Opponent2;"));
	KT1_CHECK(Has(text, "[TEAM1]") && !Has(text, "[TEAM2]") && Has(text, "host_name=Host;"));
	KT1_CHECK(Has(text, "ai_cheat_teams=1;") && Has(text, "ai_levels=1:level_hard;"));
	cfg.options["army_control"] = Value("separate");
	KT1_CHECK(Has(MatchScript::Text(cfg, {"G 1", {}, {}}), "[TEAM2]"));
	KT1_CHECK(JoinScript("1.2.3.4", "9000", "Me", "pw") == "[GAME]\n{\n\tHostIP=1.2.3.4;\n\tHostPort=9000;\n\tIsHost=0;\n\tMyPlayerName=Me;\n\tMyPasswd=pw;\n}\n");
	KT1_CHECK(Has(MenuScript("M", "Human", "w", "", {"G 1", {{"ai_log", "1"}}, {}}), "\t\tfrontend=1;\n\t\tsetup_writedir=w;\n\t\tsetup_config=;\n\t\tai_log=1;"));
	// the marker of the look question goes from menu to menu and never into a match
	KT1_CHECK(Has(MenuScript("M", "Human", "w", "", {"G 1", {{"ask_look", "1"}}, {}}), "\t\task_look=1;"));
	KT1_CHECK(!Has(MenuScript("M", "Human", "w", "", {"G 1", {}, {}}), "ask_look") && !Has(MatchScript::Text(cfg, {"G 1", {{"ask_look", "1"}}, {}}), "ask_look"));
}

KT1_CASE("FRONT-FACTS", "switch lines, the build stamp, a game to rejoin") {
	const std::map<std::string, std::string> defaults = {{"kt1_a", "1"}, {"kt1_b", "0"}};
	const auto lines = SwitchLines(defaults, {{"kt1_b", "1"}, {"kt1_hudquick", "0"}, {"kt1_hudrangefilters", ""}}, false);
	KT1_CHECK(lines == std::vector<std::string>({"\t\tkt1_a=1;", "\t\tkt1_b=1;", "\t\tkt1_hudquick=0;"}));
	KT1_CHECK(SwitchLines({{"kt1_intel", "1"}, {"kt1_showcase", "0"}}, {{"kt1_showcase", "1"}, {"kt1_hudquick", "1"}}, true)
		== std::vector<std::string>({"\t\tkt1_hudquick=1;", "\t\tkt1_intel=1;", "\t\tkt1_showcase=0;"}));
	KT1_CHECK(BuildStamp::Read("game: 0.2-1\r\nengine: e 1\r\n", "x").Short() == "0.2-1");
	KT1_CHECK(BuildStamp::Read("game: 0.2 1\nengine: e 1", "").Machine("e 2") == "[BUILD] game=0.21 engine=e 2" && BuildStamp::Read("", "").Machine("e") == "[BUILD] game=unknown engine=e");
	KT1_CHECK(BuildStamp::Read("game: 1\nengine: e 1", "").Fits("e 1") && !BuildStamp::Read("game: 1\nengine: e 1", "").Fits("e") && BuildStamp::Read("", "d").Fits("e"));
	const auto pinned = BuildStamp::Read("game: 1\nengine: 2026.11.09-3559-gad69a6b", "");
	KT1_CHECK(pinned.Fits("2026.11.09-3559-gad69a6b (Headless)") && pinned.Fits("2026.11.09-3559-gad69a6b gs10") && pinned.Fits("2026.11.09-3559-gad69a6b"));
	KT1_CHECK(!pinned.Fits("2026.11.09-3560-gad69a6c (Headless)") && BuildStamp::PlainVersion("e (Debug) x") == "e (Debug) x");
	KT1_CHECK(BuildStamp::Read("0.2.0\n", "d").Short() == "d (dev)" && BuildStamp::Read("", "").Short() == "dev build");
	const auto join = LuaReader::Read("return { hostIP = 'h', password = 'p', at = 1000 }").value();
	KT1_CHECK(CanRejoin(join, 2000.0f) && !CanRejoin(join, 1000.0f + 7 * 3600.0f) && !CanRejoin(Value(false), 0.0f));
}

KT1_CASE("FRONT-AI-LEVELS", "the room's AI levels are settings the AI knows, each once") {
	const std::set<std::string> known = {"level_low", "level_hard", "style_mixed", "style_early_attack", "style_defensive", "style_tech", "level_adaptive", "level_random"};
	std::set<std::string> settings, rooms;
	for (const auto& l: AI_LEVELS) {
		KT1_CHECK(known.contains(l.setting));
		settings.insert(l.setting);
		rooms.insert(l.room);
	}
	KT1_CHECK(settings == known && rooms.size() == known.size());
	auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh(c.maps[0].name);
	s.SetOption("ai_level", Value("adaptive"));
	s.SetOccupant(2, "AI Cheating");
	KT1_CHECK(s.cfg.slots[1].level == "adaptive" && s.cfg.slots[2].level == "adaptive");
	KT1_CHECK(Has(MatchScript::Text(s.cfg, {}), "ai_levels=1:level_adaptive,2:level_adaptive;"));
}

KT1_CASE("FRONT-LOBBY-PARITY-DEFAULTS", "score hidden by default; the no-rush list is the original's 17 choices") {
	bool sawScore = false, sawRush = false;
	for (const auto& row : SkirmishOptions(false)) {
		if (row.key == "score") { sawScore = true; KT1_CHECK(row.def.n == 0); }
		if (row.key == "protect_time") {
			sawRush = true;
			KT1_CHECK(row.choices.size() == 17);
			KT1_CHECK(row.choices.size() == 17 && row.choices[3].value.n == 3 && row.choices[16].value.n == 60);
		}
	}
	KT1_CHECK(sawScore && sawRush);
}

KT1_CASE("FRONT-AUTOTEAMS-SIDES", "auto teams split the armies by their start's side of the map's middle, or by odd and even slots") {
	Catalog c = Maps();
	Map& four = c.maps[0];                           // starts: north-west, south-east, north-east, south-west
	four.starts = {{1000, 1000}, {7000, 7000}, {7000, 1000}, {1000, 7000}};
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	for (auto& slot: s.cfg.slots) if (slot.kind == "open") slot.kind = "ai";
	s.SetOption("auto_teams", Value("top vs bottom"));
	KT1_CHECK(s.cfg.slots[0].team == 1 && s.cfg.slots[2].team == 1 && s.cfg.slots[1].team == 2 && s.cfg.slots[3].team == 2);
	s.SetOption("auto_teams", Value("left vs right"));
	KT1_CHECK(s.cfg.slots[0].team == 1 && s.cfg.slots[3].team == 1 && s.cfg.slots[1].team == 2 && s.cfg.slots[2].team == 2);
	s.Place(0, 2);                                   // slot 1 now starts south-east: the right side
	KT1_CHECK(s.cfg.slots[0].team == 2 && s.cfg.slots[1].team == 1);
	s.SetOption("auto_teams", Value("odd vs even"));
	KT1_CHECK(s.cfg.slots[0].team == 1 && s.cfg.slots[1].team == 2 && s.cfg.slots[2].team == 1 && s.cfg.slots[3].team == 2);
	s.cfg.slots[3].kind = "closed";
	s.cfg.slots[3].team = 9;
	s.AutoTeams("top vs bottom");
	KT1_CHECK(s.cfg.slots[3].team == 9);             // a closed slot keeps its team
	s.SetOccupant(3, "AI Normal");                   // odd vs even is the selected option
	KT1_CHECK(s.cfg.slots[3].team == 2);
	s.cfg.slots[0].team = 3;
	s.SetOption("auto_teams", Value("off"));
	KT1_CHECK(s.cfg.slots[0].team == 3);
	bool listed = false;
	for (const auto& row: SkirmishOptions(false))
		if (row.key == "auto_teams") for (const auto& ch: row.choices) listed = listed || ch.text == "skirmish.opt.auto_teams.v.odd_even";
	KT1_CHECK(listed);
}

KT1_CASE("FRONT-SHOWCASE", "The gallery uses the current map, a full-view observer and a passive display team") {
	Catalog catalog;
	catalog.AddRevision("Showcase Tundra 0.0.1", "Showcase Tundra 0.0.4", {});
	const auto defaults = SwitchLines({{"kt1_showcase", "0"}, {"kt1_unitanim", "1"}}, {}, false);
	const auto s = ShowcaseScript(catalog, "Human", {"Game 1", {}, defaults});
	KT1_CHECK(!Has(s, "kt1_showcase=0;") && Has(s, "kt1_unitanim=1;"));
	KT1_CHECK(Has(s, "MapName=Showcase Tundra 0.0.4;"));
	KT1_CHECK(Has(s, "Spectator=1;") && !Has(s, "Spectator=0;"));
	KT1_CHECK(Has(s, "ShortName=NullAI;") && !Has(s, "[TEAM1]"));
	KT1_CHECK(Has(s, "fog=0;") && Has(s, "m1_victory=sandbox;") && Has(s, "kt1_showcase=1;"));
}

KT1_CASE("FRONT-SETUP-UNIT-CAP", "1,000 is the standard match; 2,000 stays a choice, and a saved choice is kept") {
	const auto c = Maps();
	Setup s(c, SkirmishOptions(false));
	s.cfg = s.Fresh("Flat 0.0.3");
	KT1_CHECK(s.cfg.Option("unit_cap") == "1000");
	const auto restored = [&](const char* cap, bool marked) {
		auto cfg = s.cfg;
		cfg.options["unit_cap"] = Value(cap);
		auto saved = cfg.ToValue();
		if (!marked) saved.Set("cap1000", false);   // a setup saved before this default
		const auto back = s.Restore(saved);
		return back ? back->Option("unit_cap") : std::string();
	};
	KT1_CHECK(restored("2000", true) == "2000");
	KT1_CHECK(restored("2000", false) == "1000");
	KT1_CHECK(restored("1500", false) == "1500");
	KT1_CHECK(restored("500", true) == "500");
}

KT1_CASE("FRONT-SCRIPT-SAFE", "a value from another PC adds no key to the start script") {
	KT1_CHECK(JoinScript("1.2.3.4", "8452;\nDemoFile=x", "Me", "").find("HostPort=8452DemoFile=x;") != std::string::npos);
	KT1_CHECK(JoinScript("h", "1\r\nIsHost=1", "a", "").find("\nIsHost=1") == std::string::npos);
}
