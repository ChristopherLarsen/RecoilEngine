/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rules: the customParams of a unit, weapon or feature def, read as the gadgets read them.

#ifndef KT1_RULES_COMMON_DEF_PARAMS_H
#define KT1_RULES_COMMON_DEF_PARAMS_H

#include <cctype>
#include <cstdlib>
#include <optional>
#include <string>

namespace KT1::DefParams {

template<class Def> const std::string* Find(const Def& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it == def.customParams.end() ? nullptr : &it->second;
}
template<class Def> bool Has(const Def& def, const char* key) { return Find(def, key) != nullptr; }
template<class Def> bool Is(const Def& def, const char* key, const char* value) {
	const std::string* s = Find(def, key);
	return s != nullptr && *s == value;
}
template<class Def> std::string Text(const Def& def, const char* key) {
	const std::string* s = Find(def, key);
	return s != nullptr ? *s : std::string();
}
// Lua's tonumber: the whole string, else none
template<class Def> std::optional<float> Num(const Def& def, const char* key) {
	const std::string* s = Find(def, key);
	if (s == nullptr) return std::nullopt;
	char* end = nullptr;
	const float v = std::strtof(s->c_str(), &end);
	while (end != s->c_str() && std::isspace(static_cast<unsigned char>(*end))) ++end;
	if (end == s->c_str() || *end != '\0') return std::nullopt;
	return v;
}

} // namespace KT1::DefParams

#endif
