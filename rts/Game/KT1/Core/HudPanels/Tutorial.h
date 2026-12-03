/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HUD panels: the tutorial panel's words and place. No engine include.

#ifndef KT1_CORE_HUD_PANELS_TUTORIAL_H
#define KT1_CORE_HUD_PANELS_TUTORIAL_H

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::HudPanels {

// "shift+f1" -> "Shift+F1"
inline std::string KeyWords(std::string_view spec) {
	std::string out(spec);
	bool start = true;
	for (char& c: out) {
		if (start) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
		start = c == '+';
	}
	return out;
}
// "{key:<action>}" in a text; key(action) is what stands for it
template<class Fn> std::string FillKeys(const std::string& text, Fn key) {
	constexpr std::string_view OPEN = "{key:";
	std::string out;
	size_t from = 0;
	for (;;) {
		const auto at = text.find(OPEN, from);
		const auto end = at == std::string::npos ? at : text.find('}', at);
		if (end == std::string::npos) return out + text.substr(from);
		out += text.substr(from, at - from) + key(text.substr(at + OPEN.size(), end - at - OPEN.size()));
		from = end + 1;
	}
}
// lines of at most width; measure(text) is a text's width
template<class Fn> std::vector<std::string> WrapWords(const std::string& text, float width, Fn measure) {
	std::vector<std::string> lines;
	std::string line;
	size_t at = 0;
	const std::string_view SPACE = " \t\n\r\f\v";
	while ((at = text.find_first_not_of(SPACE, at)) != std::string::npos) {
		const auto end = text.find_first_of(SPACE, at);
		const auto word = text.substr(at, end == std::string::npos ? end : end - at);
		const auto longer = line.empty() ? word : line + " " + word;
		if (!line.empty() && measure(longer) > width) {
			lines.push_back(line);
			line = word;
		} else line = longer;
		if (end == std::string::npos) break;
		at = end;
	}
	if (!line.empty()) lines.push_back(line);
	return lines;
}

struct Area { float x = 0, y = 0, w = 0, h = 0; };   // from the bottom left
inline bool Overlap(const Area& a, const Area& b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

} // namespace KT1::Core::HudPanels

#endif
