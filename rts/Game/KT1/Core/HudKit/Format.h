/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HUD panels (LUA-FREE U02 to U08): the small text helpers hud_core.lua gave every panel. No engine include.

#ifndef KT1_CORE_HUDKIT_FORMAT_H
#define KT1_CORE_HUDKIT_FORMAT_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::HudKit {

// hud.esc
inline std::string Esc(std::string_view text) {
	std::string out;
	out.reserve(text.size());
	for (const char c: text) {
		switch (c) {
			case '&': out += "&amp;"; break;
			case '<': out += "&lt;"; break;
			case '>': out += "&gt;"; break;
			default: out += c; break;
		}
	}
	return out;
}

// printf into a string. Floats: only for widths Lua's formatter renders the same way.
[[gnu::format(gnu_printf, 1, 2)]] inline std::string Fmt(const char* format, ...) {
	va_list args;
	va_start(args, format);
	va_list again;
	va_copy(again, args);
	const int size = std::vsnprintf(nullptr, 0, format, args);
	va_end(args);
	std::string out(size > 0 ? size : 0, '\0');
	if (size > 0) std::vsnprintf(out.data(), out.size() + 1, format, again);
	va_end(again);
	return out;
}

// the game clock of the score board, the chat stamps and the replay bar: mm:ss of whole seconds
inline std::string Clock(int seconds) { return Fmt("%02d:%02d", seconds / 60, seconds % 60); }   // DESIGN: minutes and seconds

// whole digits with a comma at every thousand: "1000" -> "1,000", "-1000" -> "-1,000"
inline std::string Separated(std::string digits) {
	constexpr int GROUP = 3;             // DESIGN: digits
	for (int at = static_cast<int>(digits.size()) - GROUP; at > (digits.starts_with("-") ? 1 : 0); at -= GROUP) digits.insert(at, ",");
	return digits;
}
inline std::string Thousands(int value) { return Separated(std::to_string(value)); }

inline bool Space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
inline std::string Trim(std::string_view s) {
	while (!s.empty() && Space(s.front())) s.remove_prefix(1);
	while (!s.empty() && Space(s.back())) s.remove_suffix(1);
	return std::string(s);
}
inline std::string Lower(std::string_view s) {
	std::string out(s);
	for (char& c: out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return out;
}
inline bool StartsWith(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }

// "#rrggbb" of a team colour, as the Lua's floor(channel * 255)
inline std::string Hex(const unsigned (&rgb)[3]) { return Fmt("#%02x%02x%02x", rgb[0], rgb[1], rgb[2]); }

// a key name as the tooltips and help write it: "ctrl+f" -> "Ctrl+F" (first letter of each word)
inline std::string PrettyKey(std::string_view spec) {
	std::string out(spec);
	bool word = false;
	for (char& c: out) {
		const bool alpha = std::isalpha(static_cast<unsigned char>(c)) != 0;
		if (alpha && !word) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
		word = alpha;
	}
	return out;
}

} // namespace KT1::Core::HudKit

#endif
