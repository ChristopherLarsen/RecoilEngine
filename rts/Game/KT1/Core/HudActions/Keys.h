/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The key map: actions with their keys and the player's changes, the engine binds they need, and what a key press means
// (code/LuaUI/Widgets/ui_input.lua). No engine include.

#pragma once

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
struct Action { std::string id, cat, engine, desc; Specs keys; bool appendWithShift = false; };   // appendWithShift: a HUD action that also takes its key with Shift held
struct Mods {
	bool ctrl = false, shift = false, alt = false;
	bool operator==(const Mods&) const = default;
};

constexpr int ESCAPE = 27;                // DESIGN: SDL's key codes and scancodes from here on
constexpr int SCANCODE_KEY = 0x40000000;  // DESIGN: a key code without a character is this plus its scancode
constexpr int SCAN_F1 = 58, SCAN_F13 = 104;         // DESIGN
constexpr int FIRST_MOD = 0x400000E0, LAST_MOD = 0x400000E6, NO_MOD = 0x400000E3;                                     // DESIGN: left ctrl to right alt, without left gui
constexpr int PRINT_FROM = 33, PRINT_TO = 126;                                                                        // DESIGN: ASCII with a glyph
constexpr int ROW = 12, KEYS_F = 24;                                                                                  // DESIGN: F keys in a block, and all

inline const std::vector<std::pair<std::string, int>>& Named() {
	static const std::vector<std::pair<std::string, int>> names{{"enter", 13}, {"tab", 9}, {"backspace", 8}, {"space", 32}, {"delete", 127}, {"escape", ESCAPE},   // DESIGN
		// DESIGN: SDL scancodes with the names accepted by CKeyCodes (UI-SPEC 10.1).
		{"pause", SCANCODE_KEY + 72}, {"insert", SCANCODE_KEY + 73}, {"home", SCANCODE_KEY + 74}, {"pageup", SCANCODE_KEY + 75},
		{"end", SCANCODE_KEY + 77}, {"pagedown", SCANCODE_KEY + 78}, {"right", SCANCODE_KEY + 79}, {"left", SCANCODE_KEY + 80},
		{"down", SCANCODE_KEY + 81}, {"up", SCANCODE_KEY + 82}, {"numpad/", SCANCODE_KEY + 84}, {"numpad*", SCANCODE_KEY + 85},
		{"numpad-", SCANCODE_KEY + 86}, {"numpad+", SCANCODE_KEY + 87}, {"numpad_enter", SCANCODE_KEY + 88},
		{"numpad1", SCANCODE_KEY + 89}, {"numpad2", SCANCODE_KEY + 90}, {"numpad3", SCANCODE_KEY + 91},
		{"numpad4", SCANCODE_KEY + 92}, {"numpad5", SCANCODE_KEY + 93}, {"numpad6", SCANCODE_KEY + 94},
		{"numpad7", SCANCODE_KEY + 95}, {"numpad8", SCANCODE_KEY + 96}, {"numpad9", SCANCODE_KEY + 97},
		{"numpad0", SCANCODE_KEY + 98}, {"numpad.", SCANCODE_KEY + 99}, {"numpad=", SCANCODE_KEY + 103}};
	return names;
}
inline int KeyOfF(int n) { return SCANCODE_KEY + (n <= ROW ? SCAN_F1 + n - 1 : SCAN_F13 + n - ROW - 1); }
// CLuaHandle::KeyPress sends an SDL1 keysym and an SDL2 scancode. Keep layout-dependent characters,
// but recover non-character keys (including Pause and keys without an SDL1 equivalent) from the scan.
inline int PressCode(int key, int scan) {
	constexpr int PAUSE = 19, DELETE_KEY = 127;   // DESIGN: SDL1 keysyms
	if (scan > 0 && scan < SCANCODE_KEY && (key == 0 || key == PAUSE || key > DELETE_KEY)) return SCANCODE_KEY + scan;
	return key;
}
inline bool ModKey(int key, int scan = 0) {
	const int code = PressCode(key, scan);
	return code >= FIRST_MOD && code <= LAST_MOD && code != NO_MOD;
}

// 0: a key with no code
inline int KeyCode(const std::string& name) {
	for (const auto& [n, code]: Named()) if (n == name) return code;
	if (name.size() > 1 && name[0] == 'f') {
		for (int n = 1; n <= KEYS_F; ++n) if (name == "f" + std::to_string(n)) return KeyOfF(n);
	}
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
		if (c == '+' && (part == "ctrl" || part == "shift" || part == "alt")) take();   // '+' and 'numpad+' are base keys too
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
	key = PressCode(key, scan);
	std::string name;
	if (key >= SCANCODE_KEY) name = ScanName(key - SCANCODE_KEY);
	else for (const auto& [n, code]: Named()) if (code == key) name = n;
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
struct KeyConflict { std::string spec; const Action* owner; };

// Rml has already received the key and will receive text independently. A focused field must consume
// the key even when it did not stop Rml propagation, or CGameInputReceiver can still issue an order.
enum class KeyRoute { Actions, Consume, CancelText, CloseModal, Places };
inline KeyRoute Route(int key, bool focused, const std::string& modal, const Specs& actions, bool editing = false) {
	constexpr int ENTER = 13;   // DESIGN: SDL return
	if (modal == "keyeditor") {
		if (key == ESCAPE || key == ENTER || std::ranges::find(actions, "keyeditor") != actions.end()) return KeyRoute::CloseModal;
		return KeyRoute::Consume;
	}
	if (focused) return key == ESCAPE ? KeyRoute::CancelText : KeyRoute::Consume;
	if (key == ESCAPE && !modal.empty()) return KeyRoute::CloseModal;
	// The selection chooser owns the keyboard as well as the backdrop.
	// Even an unmapped press may reach a native order if it falls through.
	if (modal == "ss-modal") return KeyRoute::Consume;
	if (editing && key == ESCAPE) return KeyRoute::Places;
	return KeyRoute::Actions;
}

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
	std::vector<KeyConflict> Conflicts(const std::string& id, const Specs& keys) const {
		std::vector<KeyConflict> out;
		for (const auto& a: actions) {
			if (a.id == id) continue;
			for (const auto& spec: keys)
				if (std::ranges::find(KeysOf(a), spec) != KeysOf(a).end()) out.push_back({spec, &a});
		}
		return out;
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
	void SetKeys(const std::string& id, Specs keys) {
		for (const auto& a: actions) {
			if (a.id == id) continue;
			const auto& current = KeysOf(a);
			const auto claimed = [&](const auto& k) { return std::ranges::find(keys, k) != keys.end(); };
			if (std::ranges::none_of(current, claimed)) continue;
			auto rest = current;
			std::erase_if(rest, claimed);
			overrides[a.id] = std::move(rest);
		}
		overrides[id] = std::move(keys);
	}
	// an action that got its key later: a key the player has put on another action stays there
	void GiveWay(const std::string& id) {
		const auto* a = Find(id);
		if (a == nullptr || overrides.contains(id)) return;
		const auto taken = [&](const std::string& spec) {
			return std::ranges::any_of(overrides, [&](const auto& o) { return std::ranges::find(o.second, spec) != o.second.end(); });
		};
		if (std::ranges::none_of(a->keys, taken)) return;
		auto rest = a->keys;
		std::erase_if(rest, taken);
		overrides[id] = std::move(rest);
	}
	void GiveWay() {                          // every action: a default key that came with an update
		for (const auto& a: actions) GiveWay(a.id);
	}
	void ResetKeys(const std::string& id) {
		if (const auto* a = Find(id)) SetKeys(id, a->keys);
		overrides.erase(id);
	}
	void Swap(const std::string& a, const std::string& b) {
		const auto ka = Keys(a), kb = Keys(b);
		SetKeys(a, kb);                       // a third action on one of these keys loses it: it would answer first
		SetKeys(b, ka);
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
				auto p = Parse(spec);
				if (a.engine.empty()) {
					if (p.code == 0) continue;
					bound.push_back({p.code, p.mods, a.id});
					out.push_back("unbindkeyset " + EngineSpec(spec));                       // no engine default on it
					if (!a.appendWithShift) continue;
				} else {
					bind(spec, a.engine);
				}
				if (p.mods.shift) continue;
				const auto twin = Twin(spec);
				const Action* owner = nullptr;
				for (const auto& b: actions) if (std::ranges::find(KeysOf(b), twin) != KeysOf(b).end()) owner = &b;
				if (owner == nullptr && a.engine.empty()) {
					p.mods.shift = true;
					bound.push_back({p.code, p.mods, a.id});
					out.push_back("unbindkeyset " + EngineSpec(twin));
				}
				else if (owner == nullptr) bind(twin, a.engine);
				else twins.push_back({twin, a.id, owner->id});                               // UI-GAP-018 R1
			}
		}
		return out;
	}
	// the actions of a press, in map order; scan 0: none given
	Specs Pressed(int key, Mods mods, int scan) const {
		const int code = PressCode(key, scan);
		Specs out;
		for (const auto& b: bound) if (b.mods == mods && b.code == code) out.push_back(b.action);
		return out;
	}
	int BoundAt(int key) const { return static_cast<int>(std::ranges::count_if(bound, [&](const Bound& b) { return b.code == key; })); }
	const std::vector<TwinConflict>& TwinConflicts() const { return twins; }

private:
	struct Bound { int code = 0; Mods mods; std::string action; };
	std::vector<Bound> bound;
	Specs engineBound;
	std::vector<TwinConflict> twins;
};

} // namespace KT1::Core::HudActions
