/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The key map: actions with their keys and the player's changes, the engine binds they need, and what a key press means
// (code/LuaUI/Widgets/ui_input.lua). No engine include.

#ifndef KT1_CORE_HUD_ACTIONS_KEYS_H
#define KT1_CORE_HUD_ACTIONS_KEYS_H

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::HudActions {

using Specs = std::vector<std::string>;   // "ctrl+shift+a"
struct Action { std::string id, cat, engine, desc; Specs keys; };
struct Mods {
	bool ctrl = false, shift = false, alt = false;
	bool operator==(const Mods&) const = default;
};

constexpr int ESCAPE = 27;                // DESIGN: SDL's key codes and scancodes from here on
constexpr int SCANCODE_KEY = 0x40000000;  // DESIGN: a key code without a character is this plus its scancode
constexpr int SCAN_F1 = 58, SCAN_F13 = 104, SCAN_PAUSE = 72, SCAN_HOME = 74, SCAN_PAGEUP = 75, SCAN_PAGEDOWN = 78;   // DESIGN
constexpr int FIRST_MOD = 0x400000E0, LAST_MOD = 0x400000E6, NO_MOD = 0x400000E3;                                     // DESIGN: left ctrl to right alt, without left gui
constexpr int PRINT_FROM = 33, PRINT_TO = 126;                                                                        // DESIGN: ASCII with a glyph
constexpr int ROW = 12, KEYS_F = 24;                                                                                  // DESIGN: F keys in a block, and all

inline const std::vector<std::pair<std::string, int>>& Named() {
	static const std::vector<std::pair<std::string, int>> names{{"enter", 13}, {"tab", 9}, {"backspace", 8}, {"space", 32}, {"delete", 127}, {"escape", ESCAPE},   // DESIGN
		{"home", SCANCODE_KEY + SCAN_HOME}, {"pause", SCANCODE_KEY + SCAN_PAUSE}, {"pageup", SCANCODE_KEY + SCAN_PAGEUP}, {"pagedown", SCANCODE_KEY + SCAN_PAGEDOWN}};
	return names;
}
inline int KeyOfF(int n) { return SCANCODE_KEY + (n <= ROW ? SCAN_F1 + n - 1 : SCAN_F13 + n - ROW - 1); }
inline bool ModKey(int key) { return key >= FIRST_MOD && key <= LAST_MOD && key != NO_MOD; }

// 0: a key with no code
inline int KeyCode(const std::string& name) {
	for (const auto& [n, code]: Named()) if (n == name) return code;
	if (name.size() > 1 && name[0] == 'f' && std::all_of(name.begin() + 1, name.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
		return KeyOfF(std::stoi(name.substr(1)));
	return name.size() == 1 ? static_cast<unsigned char>(name[0]) : 0;
}
struct Parsed { int code = 0; Mods mods; std::string name; };
inline Parsed Parse(const std::string& spec) {
	Parsed out;
	std::string part;
	const auto take = [&] {
		if (part == "ctrl") out.mods.ctrl = true;
		else if (part == "shift") out.mods.shift = true;
		else if (part == "alt") out.mods.alt = true;
		else if (!part.empty()) out.name = part;
		part.clear();
	};
	for (const char c: spec) {
		if (c == '+') take();
		else part += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	take();
	if (!out.name.empty()) out.code = KeyCode(out.name);
	return out;
}
// the name a press has by its scancode: the keys without a character
inline std::string ScanName(int scan) {
	for (const auto& [n, code]: Named()) if (code == SCANCODE_KEY + scan) return n;
	for (int n = 1; n <= KEYS_F; ++n) if (KeyOfF(n) == SCANCODE_KEY + scan) return "f" + std::to_string(n);
	return {};
}
// empty: a key that has no name
inline std::string Spec(int key, Mods mods, int scan) {
	std::string name = key >= SCANCODE_KEY ? ScanName(scan) : std::string();
	if (name.empty()) for (const auto& [n, code]: Named()) if (code == key) name = n;
	if (name.empty() && key >= SCANCODE_KEY) name = ScanName(key - SCANCODE_KEY);
	if (name.empty() && key >= PRINT_FROM && key <= PRINT_TO) name = std::string(1, static_cast<char>(std::tolower(key)));
	if (name.empty()) return {};
	return std::string(mods.ctrl ? "ctrl+" : "") + (mods.shift ? "shift+" : "") + (mods.alt ? "alt+" : "") + name;
}
inline std::string EngineSpec(std::string spec) {
	for (const char* mod: {"ctrl+", "shift+", "alt+"}) {
		for (size_t at = spec.find(mod); at != std::string::npos; at = spec.find(mod, at + 1)) spec[at] = static_cast<char>(std::toupper(spec[at]));
	}
	return spec;
}
// INT-30: the queued twin of an engine action's key
inline std::string Twin(const std::string& spec) {
	const std::string ctrl = "ctrl+";
	return spec.starts_with(ctrl) ? "ctrl+shift+" + spec.substr(ctrl.size()) : "shift+" + spec;
}

struct Duplicate { std::string spec; Specs ids; };
struct TwinConflict { std::string spec, twinOf, owner; };

class KeyMap {
public:
	std::vector<Action> actions;
	std::map<std::string, Specs> overrides;   // the player's changes

	const Action* Find(const std::string& id) const {
		const auto at = std::find_if(actions.begin(), actions.end(), [&](const Action& a) { return a.id == id; });
		return at == actions.end() ? nullptr : &*at;
	}
	const Specs& KeysOf(const Action& a) const {
		const auto at = overrides.find(a.id);
		return at == overrides.end() ? a.keys : at->second;
	}
	Specs Keys(const std::string& id) const {
		const auto* a = Find(id);
		return a == nullptr ? Specs() : KeysOf(*a);
	}
	const Action* Owner(const std::string& spec, const std::string& except = {}) const {
		for (const auto& a: actions) if (a.id != except && std::ranges::find(KeysOf(a), spec) != KeysOf(a).end()) return &a;
		return nullptr;
	}
	// UI-GAP-018 R2, R4: keys bound to more than one action
	std::vector<Duplicate> Duplicates() const {
		std::map<std::string, Specs> owners;
		for (const auto& a: actions) for (const auto& k: KeysOf(a)) owners[k].push_back(a.id);
		std::vector<Duplicate> out;
		for (const auto& [spec, ids]: owners) if (ids.size() > 1) out.push_back({spec, ids});
		return out;
	}
	// a key used elsewhere is taken away there
	void SetKeys(const std::string& id, const Specs& keys) {
		for (const auto& spec: keys) {
			const auto* other = Owner(spec, id);
			if (other == nullptr) continue;
			Specs rest;
			for (const auto& k: KeysOf(*other)) if (k != spec) rest.push_back(k);
			overrides[other->id] = rest;
		}
		overrides[id] = keys;
	}
	void Swap(const std::string& a, const std::string& b) {
		const auto ka = Keys(a), kb = Keys(b);
		overrides[a] = kb;
		overrides[b] = ka;
	}

	// the engine commands that put the map in force; fills what Pressed reads
	Specs Build() {
		Specs out;
		for (const auto& spec: engineBound) out.push_back("unbindkeyset " + EngineSpec(spec));
		engineBound.clear();
		bound.clear();
		twins.clear();
		const auto bind = [&](const std::string& spec, const std::string& action) {
			out.push_back("unbindkeyset " + EngineSpec(spec));
			out.push_back("bind " + EngineSpec(spec) + " " + action);
			engineBound.push_back(spec);
		};
		for (const auto& a: actions) {
			for (const auto& spec: KeysOf(a)) {
				const auto p = Parse(spec);
				if (a.engine.empty()) {
					if (p.code == 0) continue;
					bound.push_back({p.code, p.mods, p.name, a.id});
					out.push_back("unbindkeyset " + EngineSpec(spec));                       // no engine default on it
					continue;
				}
				bind(spec, a.engine);
				if (p.mods.shift) continue;
				const auto twin = Twin(spec);
				const Action* owner = nullptr;
				for (const auto& b: actions) if (std::ranges::find(KeysOf(b), twin) != KeysOf(b).end()) owner = &b;
				if (owner == nullptr) bind(twin, a.engine);
				else twins.push_back({twin, a.id, owner->id});                               // UI-GAP-018 R1
			}
		}
		return out;
	}
	// the actions of a press, in map order; scan 0: none given
	Specs Pressed(int key, Mods mods, int scan) const {
		const auto name = key >= SCANCODE_KEY && scan != 0 ? ScanName(scan) : std::string();
		Specs out;
		for (const auto& b: bound) if (b.mods == mods && (name.empty() ? b.code == key : b.name == name)) out.push_back(b.action);
		return out;
	}
	int BoundAt(int key) const { return static_cast<int>(std::ranges::count_if(bound, [&](const Bound& b) { return b.code == key; })); }
	const std::vector<TwinConflict>& TwinConflicts() const { return twins; }

private:
	struct Bound { int code = 0; Mods mods; std::string name, action; };
	std::vector<Bound> bound;
	Specs engineBound;
	std::vector<TwinConflict> twins;
};

} // namespace KT1::Core::HudActions

#endif
