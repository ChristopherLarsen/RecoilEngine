/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Zero Lua in a running game (game-build game/docs/decisions/zero-lua-ingame.md): is this a player's game or a dev run? The same
// rule as the game's LuaRules/kt1/dev_run.lua Classify, with its lists from the game's kt1_dev_run.json. Engine-free.
//   dev run: the menu shell; fx_sandbox=1; dev_mode=1; m0_autotest set and not 0; a key outside the player list and the catalog
//   with a value; a catalog test knob (a pattern of the list) away from its default. Else a player's game ("player").
// A knob pattern is a Lua pattern of one form only: "^x" (starts with), "x$" (ends with) or "x" (contains).

#ifndef KT1_CORE_LUAGATE_LUAGATERULE_H
#define KT1_CORE_LUAGATE_LUAGATERULE_H

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::LuaGate {

struct Lists {
	std::set<std::string> player;    // keys a player's game sets (front-end rows, run keys)
	std::vector<std::string> knobs;  // catalog test knobs, as patterns
};

struct Verdict {
	bool dev = true;
	std::string why;                 // the first key that made it a dev run, or "player"
};

// as dev_run.lua Norm on a string: "true"/"false" to 1/0, a whole number without a point, else the text
inline std::string Norm(std::string_view v) {
	std::string s(v);
	if (s == "true") return "1";
	if (s == "false") return "0";
	if (s.empty()) return s;
	char* end = nullptr;
	const double n = std::strtod(s.c_str(), &end);
	if (end == nullptr || *end != '\0' || std::isnan(n)) return s;
	char buf[64];
	if (n == std::floor(n) && std::fabs(n) < 1e15) {
		std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(n));
		return buf;
	}
	std::snprintf(buf, sizeof(buf), "%.14g", n);
	std::string t(buf);
	while (!t.empty() && t.back() == '0') t.pop_back();
	return t;
}

inline bool Knob(const Lists& lists, std::string_view key) {
	for (const auto& p: lists.knobs) {
		if (p.size() > 1 && p.front() == '^') { if (key.substr(0, p.size() - 1) == std::string_view(p).substr(1)) return true; }
		else if (p.size() > 1 && p.back() == '$') { const auto s = std::string_view(p).substr(0, p.size() - 1); if (key.size() >= s.size() && key.substr(key.size() - s.size()) == s) return true; }
		else if (!p.empty() && key.find(p) != std::string_view::npos) return true;
	}
	return false;
}

// options: the match's mod options (sorted by key, as std::map is); defaults: the catalog's key -> default (already Norm'd)
inline Verdict Classify(const std::map<std::string, std::string>& options, const std::map<std::string, std::string>& defaults,
	const Lists& lists, bool shell) {
	if (shell) return {true, "shell"};
	const auto get = [&](const char* k) { const auto it = options.find(k); return it == options.end() ? std::string() : Norm(it->second); };
	if (get("fx_sandbox") == "1") return {true, "fx_sandbox"};
	if (get("dev_mode") == "1") return {true, "dev_mode"};
	if (const auto a = get("m0_autotest"); !a.empty() && a != "0") return {true, "m0_autotest"};
	for (const auto& [k, raw]: options) {
		const auto v = Norm(raw);
		if (lists.player.contains(k) || k == "dev_mode" || (k == "opt_dev_mode" && v == "0")) continue;
		const auto d = defaults.find(k);
		if (d == defaults.end()) {
			if (!v.empty()) return {true, k + "=" + v + " (not in the catalog)"};
		} else if (Knob(lists, k) && v != d->second) {
			return {true, k + "=" + v + " (default " + d->second + ")"};
		}
	}
	return {false, "player"};
}

} // namespace KT1::Core::LuaGate

#endif
