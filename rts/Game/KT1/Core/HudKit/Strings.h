/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The HUD's localisation lookup (code/LuaUI/lib/i18n.lua) without its pseudo-locale. No engine include.

#ifndef KT1_CORE_HUD_KIT_STRINGS_H
#define KT1_CORE_HUD_KIT_STRINGS_H

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>

namespace KT1::Core::HudKit {

struct TextEntry {                        // one text, or one a plural category
	std::string text, by;                 // by: the argument that counts
	std::map<std::string, std::string> forms;
};
using TextTable = std::map<std::string, TextEntry>;
using TextArgs = std::map<std::string, std::string>;   // named or "1", "2", ...

// CLDR plural category of a number that is not negative
inline std::string PluralCategory(const std::string& lang, float n) {
	if (!std::isfinite(n)) return "other";
	n = std::fabs(n);
	const auto l = lang.substr(0, lang.find_first_not_of("abcdefghijklmnopqrstuvwxyz"));
	const bool whole = n == std::floor(n);
	const int m10 = static_cast<int>(std::fmod(n, 10.0f)), m100 = static_cast<int>(std::fmod(n, 100.0f));   // DESIGN: plural digits
	if (l == "ja" || l == "zh" || l == "ko") return "other";
	if (l == "pt") return n == 0.0f || n == 1.0f ? "one" : "other";
	if (l == "fr") return n >= 0.0f && n < 2.0f ? "one" : "other";   // DESIGN: CLDR
	if (l == "ru" || l == "pl") {
		const bool few = m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14);   // DESIGN: CLDR
		if (l == "pl" && n == 1.0f) return "one";
		if (!whole) return "other";
		if (l == "ru" && m10 == 1 && m100 != 11) return "one";   // DESIGN: CLDR
		return few ? "few" : "many";
	}
	return n == 1.0f ? "one" : "other";
}

class Strings {
public:
	Strings() = default;
	Strings(std::string language, TextTable now, TextTable base, bool developer)
		: lang(std::move(language)), current(std::move(now)), english(std::move(base)), dev(developer) {}

	// the language's text, else the English one, else the key (marked for developers)
	std::string T(const std::string& key, const TextArgs& args = {}) const {
		auto found = current.find(key);
		std::string used = lang;
		if (found == current.end()) {
			found = english.find(key);
			if (found == english.end()) return dev ? "[!" + key + "]" : key;
			used = "en";
		}
		return Fill(Pick(found->second, used, args), args);
	}
	bool Has(const std::string& key) const { return current.contains(key) || english.contains(key); }
	std::string Plain(const std::string& key) const {   // the text as it is, empty: none
		if (const auto found = current.find(key); found != current.end()) return found->second.text;
		if (const auto found = english.find(key); found != english.end()) return found->second.text;
		return {};
	}

private:
	static std::string Pick(const TextEntry& entry, const std::string& used, const TextArgs& args) {
		if (entry.forms.empty()) return entry.text;
		auto count = args.find(entry.by.empty() ? "n" : entry.by);
		if (count == args.end()) count = args.find("count");
		const auto category = PluralCategory(used, count == args.end() ? 0.0f : std::strtof(count->second.c_str(), nullptr));
		for (const auto& name: {category, std::string("other"), std::string("one"), std::string("many"), std::string("few")})
			if (const auto form = entry.forms.find(name); form != entry.forms.end()) return form->second;
		return {};
	}
	static std::string Fill(const std::string& text, const TextArgs& args) {
		std::string out;
		for (size_t i = 0; i < text.size(); ++i) {
			if (text[i] == '{') {
				size_t end = i + 1;
				while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '_')) ++end;
				if (end < text.size() && end > i + 1 && text[end] == '}') {
					const auto arg = args.find(text.substr(i + 1, end - i - 1));
					if (arg != args.end()) {
						out += arg->second;
						i = end;
						continue;
					}
				}
			}
			out += text[i];
		}
		return out;
	}

	std::string lang = "en";
	TextTable current, english;
	bool dev = false;
};

} // namespace KT1::Core::HudKit

#endif
