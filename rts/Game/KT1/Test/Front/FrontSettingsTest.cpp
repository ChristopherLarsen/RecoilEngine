/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/Demo.h"
#include "Game/KT1/Core/Front/Displays.h"
#include "Game/KT1/Core/Front/Presets.h"

using namespace KT1::Core::Front;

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
	KT1_CHECK(p.Load("high").size() == 3 && p.Load("ultra").empty() && !p.Apply("ultra", nv));
	KT1_CHECK(p.Apply("High", nv) && cfg["GrassDetail"] == "7" && cfg["KardashevGfxChosen"] == "1" && p.Current(nv) == "high");
	KT1_CHECK(commands.size() == 1 && commands[0] == "shadows 1 2048");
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
	KT1_CHECK(d.Sizes(1, {1600, 900})[0] == "1600x900" && d.Sizes(1, {1600, 900}).size() == 3 && d.Sizes(2, {1600, 900}).size() == 5);
}

namespace {
void Put(std::string& s, size_t at, int v) {
	for (int i = 0; i < 4; ++i) s[at + i] = static_cast<char>(v >> (8 * i));
}
std::string Demo(int gameTime, int winners) {
	const std::string script = "[game]\n{\ngametype=K 1;\nmapname=Flat 0.0.3;\n[player0]\n{\nname=Me;\nteam=0;\n}\n[player1]{\nname=Eye;\nspectator=1;\n}\n[ai0]\n{\nname=Bot;\nteam=1;\n}\n"
		"[team0]{\nallyteam=0;\n}\n[team1]{\nallyteam=1;\n}\n}\n";
	std::string s(352, '\0');
	s.replace(0, 15, "spring demofile");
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

KT1_CASE("FRONT-DEMO", "a recording's start script, length and result") {
	const auto won = DemoReader::Read(Demo(90, 1));
	KT1_CHECK(won && won->game == "K 1" && won->map == "Flat 0.0.3" && won->players.size() == 2 && won->length == 90 && won->startTime == 1000);
	KT1_CHECK(won && won->Result() == "won:Bot");
	const auto cut = DemoReader::Read(Demo(0, 0));
	KT1_CHECK(cut && cut->length == 13 && cut->Result() == "unfinished" && DemoReader::Read(Demo(5, 0))->Result() == "none");
	KT1_CHECK(!DemoReader::Read("x") && DemoReader::Read(std::string_view("spring demofile")).has_value());
	const auto n = DemoName::Read("2026-11-30_12-34-56-789_Iron_Badlands 0.0.4_2026.09.01-5-gabc supcom.sdfz");
	KT1_CHECK(n.date == "2026-11-30 12:34:56" && n.map == "Iron_Badlands 0.0.4" && n.version == "2026.09.01-5-gabc supcom");
	KT1_CHECK(DemoName::Read("odd.sdfz").date == "odd.sdfz" && DemoName::Read("odd.sdfz").version == "?");
}
