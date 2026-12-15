/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudActions/KeyFile.h"

using namespace KT1::Core::HudActions;

static KeyMap Sample() {
	KeyMap m;
	m.actions = {{"move", "Orders", "move", "Move", {"m"}}, {"menu", "Interface", "", "Menu", {"f10"}}, {"bars", "Interface", "", "Bars", {"ctrl+b", "shift+m"}}};
	return m;
}

KT1_CASE("HUD-KEYS-SPEC", "key names, codes and what a press is called") {
	KT1_CHECK(Parse("Ctrl+Shift+A").code == 'a' && Parse("ctrl+shift+a").mods.shift);
	KT1_CHECK(KeyCode("f12") == 0x40000045 && KeyCode("f13") == 0x40000068 && KeyCode("pause") == 0x40000048 && KeyCode("nokey") == 0);
	KT1_CHECK(Spec('A', {true, false, true}, 0) == "ctrl+alt+a" && Spec(0x40000000, {}, 74) == "home" && Spec(13, {}, 40) == "enter" && Spec(7, {}, 0).empty());
	KT1_CHECK(EngineSpec("ctrl+shift+a") == "Ctrl+Shift+a" && Twin("ctrl+b") == "ctrl+shift+b" && Twin("m") == "shift+m");
	KT1_CHECK(ModKey(0x400000E0) && !ModKey(0x400000E3) && !ModKey('a'));
}

KT1_CASE("HUD-KEYS-MAP", "engine binds with their twins, a twin that meets a key stays away, presses in map order") {
	auto m = Sample();
	const auto c = m.Build();
	KT1_CHECK(c.size() == 5 && c[0] == "unbindkeyset m" && c[1] == "bind m move" && c[4] == "unbindkeyset Shift+m");
	KT1_CHECK(m.TwinConflicts().size() == 1 && m.TwinConflicts()[0].owner == "bars");
	KT1_CHECK(m.Pressed('b', {true, false, false}, 5) == Specs({"bars"}) && m.Pressed('b', {}, 5).empty());
	KT1_CHECK(m.Pressed(0x40000000, {}, 67) == Specs({"menu"}));
	m.SetKeys("menu", {"m"});
	KT1_CHECK(m.Keys("move").empty() && m.Owner("m")->id == "menu" && m.Owner("m", "menu") == nullptr);
	m.Swap("menu", "bars");
	KT1_CHECK(m.Keys("bars") == Specs({"m"}) && m.Keys("menu").size() == 2);
	m.overrides = {{"menu", {"ctrl+b"}}};
	KT1_CHECK(m.Duplicates().size() == 1 && m.Duplicates()[0].ids == Specs({"menu", "bars"}));
	KT1_CHECK(m.Build()[0] == "unbindkeyset m");
}

KT1_CASE("HUD-KEYS-CALLIN", "SDL1 keysyms and SDL2 scans reach menu, editor and capture with their modifiers") {
	auto m = Sample();
	m.actions.push_back({"keyeditor", "Interface", "", "Key bindings", {"ctrl+f10"}});
	m.actions.push_back({"pausegame", "Interface", "", "Pause", {"pause"}});
	m.actions.push_back({"gocomm", "Selection", "", "Go to commander", {"home"}});
	m.Build();
	const Mods ctrl{true, false, false};
	KT1_CHECK(m.Pressed(291, {}, 67) == Specs({"menu"}));
	KT1_CHECK(m.Pressed(291, ctrl, 67) == Specs({"keyeditor"}));
	KT1_CHECK(m.Pressed(19, {}, 72) == Specs({"pausegame"}) && m.Pressed(278, {}, 74) == Specs({"gocomm"}));
	KT1_CHECK(ModKey(306, 224) && ModKey(303, 229) && ModKey(307, 230) && !ModKey(291, 67));
	KT1_CHECK(Spec(291, ctrl, 67) == "ctrl+f10" && Spec(0, {}, 115) == "f24");
	KT1_CHECK(Spec('q', {}, 4) == "q" && Spec(127, {}, 76) == "delete");
	KT1_CHECK(KeyCode("f0") == 0 && KeyCode("f25") == 0 && KeyCode("f99999999999999") == 0);
}

KT1_CASE("HUD-KEYS-FOCUS", "text input blocks both native orders and HUD actions, Escape cancels chat and the editor owns its close keys") {
	KT1_CHECK(Route('s', true, {}, {}) == KeyRoute::Consume);
	KT1_CHECK(Route('b', true, {}, {"bars"}) == KeyRoute::Consume);
	KT1_CHECK(Route(ESCAPE, true, {}, {}) == KeyRoute::CancelText);
	KT1_CHECK(Route(ESCAPE, false, "options", {}) == KeyRoute::CloseModal);
	KT1_CHECK(Route(291, true, "keyeditor", {"keyeditor"}) == KeyRoute::CloseModal);
	KT1_CHECK(Route(13, true, "keyeditor", {"chat"}) == KeyRoute::CloseModal);
	KT1_CHECK(Route(ESCAPE, true, "keyeditor", {}) == KeyRoute::CloseModal);
	KT1_CHECK(Route('s', false, "keyeditor", {}) == KeyRoute::Consume);
	KT1_CHECK(Route('s', false, {}, {}) == KeyRoute::Actions);
}

KT1_CASE("HUD-KEYS-REBIND", "navigation, keypad and plus binds survive the key file, engine twins follow changes and reset removes all other owners") {
	auto m = Sample();
	const Mods ctrl{true, false, false};
	m.SetKeys("bars", {Spec(276, {}, 80), Spec(270, ctrl, 87), Spec('+', {}, 0)});
	m.SetKeys("move", {Spec(257, {}, 89)});
	auto saved = Sample();
	saved.overrides = ReadKeys(WriteKeys(m.overrides)).keys;
	KT1_CHECK(saved.Keys("bars") == Specs({"left", "ctrl+numpad+", "+"}));
	const auto commands = saved.Build();
	KT1_CHECK(saved.Pressed(276, {}, 80) == Specs({"bars"}) && saved.Pressed(270, ctrl, 87) == Specs({"bars"}));
	KT1_CHECK(saved.Pressed('+', {}, 0) == Specs({"bars"}));
	KT1_CHECK(std::ranges::find(commands, "bind Shift+numpad1 move") != commands.end());
	saved.overrides["menu"] = {"m", "f10"};
	saved.overrides["bars"] = {"m", "left"};
	const auto clashes = saved.Conflicts("move", saved.Find("move")->keys);
	KT1_CHECK(clashes.size() == 2 && clashes.front().owner->id == "menu" && clashes.back().owner->id == "bars");
	KT1_CHECK(saved.Keys("move") == Specs({"numpad1"}) && saved.Duplicates().size() == 1);
	saved.ResetKeys("move");
	const auto rebuilt = saved.Build();
	KT1_CHECK(std::ranges::find(rebuilt, "unbindkeyset Shift+numpad1") != rebuilt.end());
	KT1_CHECK(std::ranges::find(rebuilt, "bind Shift+m move") != rebuilt.end());
	KT1_CHECK(!saved.overrides.contains("move") && saved.Keys("menu") == Specs({"f10"}) && saved.Keys("bars") == Specs({"left"}));
	KT1_CHECK(saved.Duplicates().empty() && saved.Pressed('m', {}, 16).empty());
	KT1_CHECK(ReadKeys(WriteKeys(saved.overrides)).keys == saved.overrides);
}

KT1_CASE("HUD-KEYS-FILE", "the key file: read, migrated, kept when newer or broken, written the same") {
	const auto f = ReadKeys("-- keys\nreturn {\n\t[\"_v\"] = 1,\n\t[\"bars\"] = {\n\t\t[1] = \"ctrl+b\",\n\t\t[2] = 'x',\n\t},\n\tmenu = {},\n}\n");
	KT1_CHECK(f.state == FileState::CURRENT && f.keys.at("bars") == Specs({"ctrl+b", "x"}) && f.keys.at("menu").empty());
	const auto old = ReadKeys("return { bars = \"b\", menu = { \"m\", \"n\" }, odd = 3 }");
	KT1_CHECK(old.state == FileState::MIGRATED && old.keys.at("bars") == Specs({"b"}) && old.keys.at("menu").size() == 2 && !old.keys.contains("odd"));
	KT1_CHECK(ReadKeys("return { _v = 2 }").state == FileState::NEWER && ReadKeys("return {").state == FileState::INVALID && ReadKeys("os.exit()").state == FileState::INVALID);
	const auto text = WriteKeys(f.keys);
	KT1_CHECK(text == "return {\n\t[\"_v\"] = 1,\n\t[\"bars\"] = {\n\t\t[1] = \"ctrl+b\",\n\t\t[2] = \"x\",\n\t},\n\t[\"menu\"] = {},\n}\n" && ReadKeys(text).keys == f.keys);
}
