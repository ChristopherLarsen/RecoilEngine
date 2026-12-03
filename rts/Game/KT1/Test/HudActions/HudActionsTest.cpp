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

KT1_CASE("HUD-KEYS-FILE", "the key file: read, migrated, kept when newer or broken, written the same") {
	const auto f = ReadKeys("-- keys\nreturn {\n\t[\"_v\"] = 1,\n\t[\"bars\"] = {\n\t\t[1] = \"ctrl+b\",\n\t\t[2] = 'x',\n\t},\n\tmenu = {},\n}\n");
	KT1_CHECK(f.state == FileState::CURRENT && f.keys.at("bars") == Specs({"ctrl+b", "x"}) && f.keys.at("menu").empty());
	const auto old = ReadKeys("return { bars = \"b\", menu = { \"m\", \"n\" }, odd = 3 }");
	KT1_CHECK(old.state == FileState::MIGRATED && old.keys.at("bars") == Specs({"b"}) && old.keys.at("menu").size() == 2 && !old.keys.contains("odd"));
	KT1_CHECK(ReadKeys("return { _v = 2 }").state == FileState::NEWER && ReadKeys("return {").state == FileState::INVALID && ReadKeys("os.exit()").state == FileState::INVALID);
	const auto text = WriteKeys(f.keys);
	KT1_CHECK(text == "return {\n\t[\"_v\"] = 1,\n\t[\"bars\"] = {\n\t\t[1] = \"ctrl+b\",\n\t\t[2] = \"x\",\n\t},\n\t[\"menu\"] = {},\n}\n" && ReadKeys(text).keys == f.keys);
}
