/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudActions/KeyFile.h"
#include "Game/KT1/Core/HudActions/StockKeys.h"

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

KT1_CASE("HUD-KEYS-BULKHEAD", "Escape belongs to the panel editor and the selected-types dialog blocks mapped and native orders") {
	for (const std::string preset: {"default", "hotbuild", "alternative"}) {
		auto m = Sample();
		m.actions.push_back({"stop", "Orders", "", "Stop", {"s"}});
		m.actions.push_back({"softstop", "Orders", "", "Soft stop", {}});
		if (preset != "default") {
			m.SetKeys("stop", {"escape"});
			m.SetKeys("softstop", {"shift+escape"});
		}
		m.Build();
		const auto esc = m.Pressed(ESCAPE, {}, 41);
		const auto shiftEsc = m.Pressed(ESCAPE, {false, true, false}, 41);
		const auto s = m.Pressed('s', {}, 22);
		const auto menu = m.Pressed(291, {}, 67);
		KT1_CHECK((preset == "default" ? s : esc) == Specs({"stop"}));
		KT1_CHECK(preset == "default" || shiftEsc == Specs({"softstop"}));
		KT1_CHECK(menu == Specs({"menu"}));
		KT1_CHECK(Route(ESCAPE, false, {}, esc, true) == KeyRoute::Places);
		KT1_CHECK(Route(ESCAPE, false, {}, shiftEsc, true) == KeyRoute::Places);
		KT1_CHECK(Route(ESCAPE, true, {}, esc, true) == KeyRoute::CancelText);
		KT1_CHECK(Route(ESCAPE, false, "options", esc, true) == KeyRoute::CloseModal);
		KT1_CHECK(Route(ESCAPE, false, "ss-modal", esc) == KeyRoute::CloseModal);
		KT1_CHECK(Route('s', false, "ss-modal", s) == KeyRoute::Consume);
		KT1_CHECK(Route(291, false, "ss-modal", menu) == KeyRoute::Consume);
		KT1_CHECK(Route('m', false, "ss-modal", m.Pressed('m', {}, 16)) == KeyRoute::Consume);
		// Outside edit/chooser, including Glass, the bindings still work.
		KT1_CHECK(Route(ESCAPE, false, {}, esc) == KeyRoute::Actions);
		KT1_CHECK(Route('s', false, {}, s) == KeyRoute::Actions);
		KT1_CHECK(Route(291, false, {}, menu) == KeyRoute::Actions);
	}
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

KT1_CASE("HUD-KEYS-GIVE-WAY", "an action that got its key later leaves it to the action a player has put it on, and takes it when it is free") {
	KeyMap m;
	m.actions = {{"minimap", "Interface", "", "", {"f9"}}, {"bars", "Interface", "", "", {"alt+l"}}};
	m.GiveWay("minimap");
	KT1_CHECK(m.overrides.empty() && m.Keys("minimap") == Specs({"f9"}));
	m.overrides["bars"] = {"alt+l", "f9"};
	m.GiveWay("minimap");
	KT1_CHECK(m.Keys("minimap").empty() && m.Keys("bars") == Specs({"alt+l", "f9"}) && m.Duplicates().empty());
	m.overrides = {{"minimap", {"f9"}}, {"bars", {"f9"}}};   // the player's own choice for both
	m.GiveWay("minimap");
	KT1_CHECK(m.Keys("minimap") == Specs({"f9"}));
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

// the engine's table as CKeyBindings keeps it: a key with its exact modifiers, then its "Any+" lines
struct EngineTable {
	std::map<std::string, Specs> lines;   // "ctrl+shift+a" or "any+a"
	static std::string Name(std::string spec) {
		std::ranges::transform(spec, spec.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (spec.starts_with("any+")) return spec;
		std::string mods;
		for (const std::string mod: {"ctrl+", "shift+", "alt+", "meta+"})
			if (const auto at = spec.find(mod); at != std::string::npos && at + mod.size() < spec.size()) {
				spec.erase(at, mod.size());
				mods += mod;
			}
		return mods + spec;
	}
	void Run(const std::string& line) {
		const auto a = line.find(' '), b = line.find(' ', a + 1);
		const auto key = Name(line.substr(a + 1, b == std::string::npos ? b : b - a - 1));
		if (line.starts_with("unbindkeyset ")) lines.erase(key);
		else lines[key].push_back(line.substr(b + 1));
	}
	Specs At(const std::string& mods, const std::string& key) const {
		Specs out;
		for (const auto& k: {mods + key, "any+" + key})
			if (const auto at = lines.find(k); at != lines.end()) out.insert(out.end(), at->second.begin(), at->second.end());
		return out;
	}
};

KT1_CASE("HUD-KEYS-STOCK", "no engine action but the kept ones answers a key, with any modifier (RR-1)") {
	EngineTable stock;
	for (const auto& k: STOCK_KEYS) {
		KT1_CHECK(std::string(k.why).size() > 0);
		stock.Run(std::string("bind ") + k.key + " " + k.action);
	}
	Specs keys{"ctrl", "shift", "alt", "up", "down", "left", "right", "esc", "\xc2\xa7"};
	for (const auto& [name, code]: Named()) keys.push_back(name);
	for (int n = 1; n <= KEYS_F; ++n) keys.push_back("f" + std::to_string(n));
	for (int c = PRINT_FROM; c <= PRINT_TO; ++c) if (c < 'A' || c > 'Z') keys.push_back(std::string(1, static_cast<char>(c)));
	const std::map<std::string, Specs> held{{"up", {"moveforward"}}, {"down", {"moveback"}}, {"left", {"moveleft"}}, {"right", {"moveright"}},
		{"ctrl", {"moveslow", "movetilt"}}, {"shift", {"movefast"}}, {"alt", {"moverotate"}}};
	const auto text = [](const std::string& action) { return action.starts_with("edit_") || action == "pastetext"; };   // only in the text line
	const auto check = [&](const EngineTable& table, const auto& own) {
		for (int m = 0; m < 16; ++m) {
			const std::string mods = std::string(m & 1 ? "ctrl+" : "") + (m & 2 ? "shift+" : "") + (m & 4 ? "alt+" : "") + (m & 8 ? "meta+" : "");
			for (const auto& key: keys) {
				auto got = table.At(mods, key);
				std::erase_if(got, text);
				Specs want;
				if (const auto at = held.find(key); at != held.end()) want = at->second;
				own(mods + key, want);
				KT1_CHECK(got == want);
			}
		}
	};
	check(stock, [](const std::string& press, Specs& want) {
		if (press == "enter") want = {"chat"};
		if (press == "pause") want = {"pause"};
	});
	// with a HUD: its keys are its own, and the engine has only the orders the map gave it
	auto m = Sample();
	m.actions.push_back({"chat", "Interface", "", "Chat", {"enter"}});
	m.actions.push_back({"pausegame", "Interface", "", "Pause", {"pause"}});
	for (const auto& line: m.Build()) stock.Run(line);
	check(stock, [](const std::string& press, Specs& want) { if (press == "m") want = {"move"}; });
	KT1_CHECK(stock.At("", "enter") == Specs({"edit_return"}));   // the line can still be sent
}
