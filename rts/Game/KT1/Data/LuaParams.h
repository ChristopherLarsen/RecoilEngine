/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data: customParams read the way Lua reads them: tonumber of the whole string, kept as the Lua number (float).

#ifndef KT1_DATA_LUAPARAMS_H
#define KT1_DATA_LUAPARAMS_H

#include <cctype>
#include <cstdlib>
#include <string>

namespace KT1::Data {

template<class Params> const std::string* Param(const Params& cp, const char* key) {
	const auto it = cp.find(key);
	return it == cp.end() ? nullptr : &it->second;
}

template<class Params> bool ParamIs(const Params& cp, const char* key, const char* value) {
	const std::string* s = Param(cp, key);
	return s != nullptr && *s == value;
}

// Lua's tonumber: false where it gives nil
inline bool LuaNumber(const std::string& s, float& out) {
	char* end = nullptr;
	const double v = std::strtod(s.c_str(), &end);   // KT1 lint: allow double Lua's tonumber, then the float it stores
	if (end == s.c_str()) return false;
	while (std::isspace(static_cast<unsigned char>(*end)) != 0) ++end;
	if (*end != '\0') return false;
	out = static_cast<float>(v);
	return true;
}

// tonumber(cp[key] or fallback) or fallback
template<class Params> float ParamNumber(const Params& cp, const char* key, float fallback) {
	const std::string* s = Param(cp, key);
	float v = fallback;
	return (s != nullptr && LuaNumber(*s, v)) ? v : fallback;
}

} // namespace KT1::Data

#endif
