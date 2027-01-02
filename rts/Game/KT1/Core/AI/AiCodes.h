/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: what the Lua read out of texts: a roster code's tier and family (gamedata/ai_classes.lua), the test options' lists. Engine-free.

#ifndef KT1_CORE_AI_CODES_H
#define KT1_CORE_AI_CODES_H

#include <cctype>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::AI {

inline bool WORD_TEXT(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }
inline bool NUMBER_TEXT(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '.'; }
inline bool DIGIT_TEXT(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }

// gmatch("(%w+)<sep>(value+)"); with ':' the key is digits
inline std::vector<std::pair<std::string, std::string>> OptionPairs(const std::string& text, char sep, bool (*value)(char)) {
	std::vector<std::pair<std::string, std::string>> out;
	const auto Key = sep == ':' ? DIGIT_TEXT : WORD_TEXT;
	size_t i = 0;
	while (i < text.size()) {
		size_t k = i;
		while (k < text.size() && Key(text[k])) ++k;
		size_t v = k + 1;
		while (k > i && k < text.size() && text[k] == sep && v < text.size() && value(text[v])) ++v;
		if (k > i && k < text.size() && text[k] == sep && v > k + 1) {
			out.emplace_back(text.substr(i, k - i), text.substr(k + 1, v - k - 1));
			i = v;
		} else {
			i = k > i ? k : i + 1;
		}
	}
	return out;
}
inline std::vector<int> OptionNumbers(const std::string& text) {   // gmatch("%d+")
	std::vector<int> out;
	for (size_t i = 0; i < text.size();) {
		size_t k = i;
		while (k < text.size() && DIGIT_TEXT(text[k])) ++k;
		if (k > i) out.push_back(std::atoi(text.substr(i, k - i).c_str()));
		i = k > i ? k : i + 1;
	}
	return out;
}

} // namespace KT1::Core::AI

#endif
