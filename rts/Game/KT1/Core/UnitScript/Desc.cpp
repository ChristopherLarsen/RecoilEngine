/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: Desc.h.

#include "Game/KT1/Core/UnitScript/Desc.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace KT1::Core::UnitScript {

namespace {
bool Word(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }
bool Alpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
bool Digits(std::string_view s) {
	return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}
bool Bool(const std::string& v) { float n; return ToNumber(v, n) && n == 1; }

// every <word><mid><value up to end> of a text (string.gmatch "([%w_]+)=([^;]*)")
template <typename F> void Pairs(std::string_view s, char mid, char end, F&& each) {
	size_t at = 0;
	while (at < s.size()) {
		while (at < s.size() && !Word(s[at])) ++at;
		const size_t from = at;
		while (at < s.size() && Word(s[at])) ++at;
		if (at >= s.size() || s[at] != mid) continue;
		const size_t stop = std::min(s.find(end, at), s.size());
		each(std::string(s.substr(from, at - from)), std::string(s.substr(at + 1, stop - at - 1)));
		at = stop;
	}
}

TurretRow Row(const std::string& text) {
	TurretRow t;
	Pairs(text, ':', ',', [&](const std::string& k, const std::string& v) {
		float n = 0;
		const bool number = ToNumber(v, n);
		if (k == "aim") t.aim = v;
		else if (k == "barrel_order") t.order = v;
		else if (k == "recoil") t.recoil = v;
		else if (k == "mount" && number) t.mount = static_cast<int>(n);
		else if (k == "barrels" && number) t.barrels = std::max(1, static_cast<int>(n));
		else if (k == "dual") t.dual = Bool(v);
		else if (k == "unpack") t.unpack = Bool(v);
		else if (k == "unpack_locks_motion") t.unpackLocks = Bool(v);
		else if (k == "beam") t.beam = Bool(v);
	});
	return t;
}

std::vector<std::string> Items(const std::string& v) {
	std::vector<std::string> out;
	size_t at = 0;
	while (at <= v.size()) {
		const size_t bar = std::min(v.find('|', at), v.size());
		const std::string item = v.substr(at, bar - at);
		if (!item.empty() && item != "-") out.push_back(item);
		at = bar + 1;
	}
	return out;
}
} // namespace

bool ToNumber(std::string_view s, float& out) {
	const std::string text(s);
	char* end = nullptr;
	const float v = std::strtof(text.c_str(), &end);
	if (end == text.c_str()) return false;
	while (std::isspace(static_cast<unsigned char>(*end))) ++end;
	if (*end != '\0') return false;
	out = v;
	return true;
}

std::string Desc::Str(const std::string& key, const char* fallback) const {
	const auto it = values.find(key);
	return it != values.end() ? it->second : std::string(fallback);
}

float Desc::Num(const std::string& key, float fallback) const {
	const auto it = values.find(key);
	float v = 0;
	return (it != values.end() && ToNumber(it->second, v)) ? v : fallback;
}

Desc Parse(std::string_view text) {
	constexpr std::string_view SPIN = "spin", ROW = "a_t";
	Desc d;
	Pairs(text, '=', ';', [&](const std::string& k, const std::string& v) {
		const bool spinKey = k.size() > SPIN.size() && k.starts_with(SPIN) && Digits(std::string_view(k).substr(SPIN.size()));
		if (spinKey && v.size() > 2 && Alpha(v[0]) && v[1] == ':') {   // "<axis>:" comes before the number DESIGN: 2 characters
			const std::string_view n = std::string_view(v).substr(2);   // DESIGN: two-character prefix, axis index
			if (Digits(n.starts_with('-') ? n.substr(1) : n)) {
				Spinner s;
				s.name = k;
				s.axis = v[0] == 'x' ? 0 : (v[0] == 'z' ? 2 : 1);   // DESIGN: two-character prefix, axis index
				ToNumber(n, s.dps);
				d.spins.push_back(std::move(s));
				return;
			}
		}
		if (k.starts_with(ROW) && Digits(std::string_view(k).substr(ROW.size()))) {
			d.turrets[std::atoi(k.c_str() + ROW.size())] = Row(v);
			return;
		}
		if (k == "a_trail") d.trail = Items(v);
		else if (k == "a_wl") d.wl = Items(v);
		d.values[k] = v;
	});
	std::sort(d.spins.begin(), d.spins.end(), [](const Spinner& a, const Spinner& b) { return a.name < b.name; });
	return d;
}

} // namespace KT1::Core::UnitScript
